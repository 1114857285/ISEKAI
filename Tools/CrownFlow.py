"""Compile asynchronous Crown water-lab captures into a local, offline replay.

Launch with Invoke-IsekaiLocalTool.ps1. Only writes below the checkout's
.codex-work on the project drive. The capture format lives in PhysicsWaterLab.inl.
"""
from __future__ import annotations

import argparse
import base64
import csv
import json
import math
import os
from pathlib import Path
import re
import stat
import struct
import subprocess
import sys
import zlib

import numpy as np

ROOT = Path(__file__).absolute().parents[1]
WORK = ROOT / ".codex-work"
TITLE = ("原地图", "三跨桥", "直沟", "山谷汇流", "街区绕流", "爆破放水", "洪水冲城","海崖拍岸","落石入水","魔弹入水","土坝对照")
HEAD = struct.Struct("<5I6f4I14f")
FRAME = struct.Struct("<If8Q4I")
PACKET = np.dtype([("edge","<u4"),("birth","<u4"),("xyz","<f4",3),("time","<f4"),("dye","<f4"),
                   ("volume","<f4"),("v","<f4",3),("initial","<f4")])
OBJECT = np.dtype([("id","<u4"),("kind","<u4"),("xyz","<f4",3),("volume","<f4")])
NODE = np.dtype([("edge","<u4"),("birth","<u4"),("xyz","<i2",3),("dye","<u2"),("volume","<f2"),
                 ("kind","u1"),("speed","u1"),("time","<f4")])
assert HEAD.size == 116 and FRAME.size == 88 and PACKET.itemsize == 48 and NODE.itemsize == 24


def local(path, *, output=False):
    candidate = Path(os.path.abspath(path))
    if not candidate.is_relative_to(WORK) or candidate.drive.upper() == "C:" or candidate.drive != ROOT.drive:
        raise ValueError(f"Expected a path in {WORK} on the project drive")
    for p in [candidate, *candidate.parents]:
        try:
            data = p.lstat()
        except FileNotFoundError:
            continue
        if stat.S_ISLNK(data.st_mode) or getattr(data, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f"Refusing redirected path {p}")
        if output and p == candidate and p.is_file() and data.st_nlink > 1:
            raise ValueError(f"Refusing linked output {p}")
    if candidate.resolve().drive.upper() == "C:":
        raise ValueError("Output redirected to system drive")
    return candidate


def read_exact(f, size):
    b = f.read(size)
    if len(b) != size:
        raise ValueError(f"Truncated capture at byte {f.tell()} ({len(b)}/{size})")
    return b


def numbers(line):
    return {k: float(v) for k, v in re.findall(r"(\w+)=([-+]?\d+(?:\.\d+)?)", line)}


STREAMS=("spill","leak","crest","plunge","deflect","meeting","cascade")
EXITS={"spill","leak","cascade"}


def stream_rows(txt,arrivals=False):
    """Integrated moments in solver time, per accepted emission type."""
    rows={}
    channel,fields=("JetLand",("vol","forward","back")) if arrivals else ("Hydro",("vol","normal","axis","extent"))
    for line in re.findall(rf"^\[{channel}\] (.*)",txt,re.M):
        p=numbers(line)
        kind,step=int(p["kind"]),int(p["step"])
        if not 0<=kind<len(STREAMS) or (arrivals and kind not in (0,6)) or step in rows.get(kind,{}):
            raise ValueError(f"Unknown stream or repeated {channel} sample")
        rows.setdefault(kind,{})[step]=[p[name] for name in fields]
    return rows


def stream_series(frames,rows,arrivals=False):
    """Discharge, normal velocity, area or lift, ballistic extent and total.

    The numerator and denominator of each mean carry the same accepted
    volume. A camera sample with zero solver time contributes no flow.
    """
    keys=[]
    for kind,samples in sorted(rows.items()):
        key=STREAMS[kind]
        keys.append(key)
        last=[0.]*(3 if arrivals else 4)
        age=0.
        for frame in frames:
            step=frame["step"]
            now=samples.pop(step,None)
            if now is None:
                if last[0]>0:
                    raise ValueError(f"Missing {key} discharge sample at {step}")
                now=last
            dt=frame["sim"]-age
            delta=[a-b for a,b in zip(now,last)]
            volume=delta[0]
            if dt<0 or min(delta)<0 or (volume and dt==0):
                raise ValueError(f"Invalid {key} discharge at {step}")
            if arrivals:
                # Arrival and departure need not occur in the same interval.
                # A quiet interval has no measured distance, even if the
                # emitter still has a nonzero speed.
                distance=round((delta[1]-delta[2])/volume,6) if volume else None
                frame.setdefault("arrivals",{})[key]=[round(volume,6),distance,round(now[0],6)]
            else:
                values=[0.,0.,0.,0.,now[0]]
                if volume>0:
                    _,momentum,axis,extent=delta
                    values[:4]=[volume/dt,momentum/volume,axis/(dt if key in EXITS else volume),extent/volume]
                frame.setdefault("streams",{})[key]=[round(v,6) for v in values]
            last,age=now,frame["sim"]
        if samples:
            raise ValueError(f"Unmatched {key} discharge frames")
    return keys


class CrestFlights:
    """Follow marked packets from an upward observation through first landing.

    The existing trace contains origin height, vertical speed and a stable
    (emitter, birth) key. Keep only the previous sample in memory. The two
    reported heights use the same water, assigned to its first visible frame.
    """
    keys = ("crest", "meeting")
    track = np.dtype([("id","<u8"), ("frame","<i4"), ("predicted","<f8"), ("rise","<f8")])

    def __init__(self):
        self.previous = np.empty(0, self.track)
        self.results = []

    def sample(self, packets, live, ids, gap):
        self.results.append(np.zeros((2,5), dtype=np.float64))
        prev = self.previous
        self.previous = np.empty(0, self.track)
        if gap or not len(packets):
            return
        # throwLayer encodes 8/A for a crest and 9/B for meeting fronts.
        # High nibble 4..7/C..F belongs to impact sheets, not wall spray.
        pos = np.flatnonzero((packets["edge"] >> 30) == 2)
        if not len(pos):
            return
        level = packets["xyz"][pos,1].astype(np.float64) - packets["initial"][pos]
        vy = packets["v"][pos,1].astype(np.float64)
        if not (np.isfinite(level).all() and np.isfinite(vy).all() and np.isfinite(packets["volume"][pos]).all()):
            raise ValueError("Nonfinite wave packet")
        cur = np.empty(len(pos), self.track)
        cur["id"] = ids[pos]
        cur["frame"] = len(self.results)-1
        # Same gravity as GpuWater::Settings in the lab. This is a forecast
        # from the first observed state, not a reconstruction of launch speed.
        cur["predicted"] = np.maximum(0., level + vy*vy/(2*9.81))
        cur["rise"] = np.maximum(0., level)
        seen = np.zeros(len(pos), dtype=bool)
        if len(prev):
            match = np.minimum(np.searchsorted(prev["id"], cur["id"]), len(prev)-1)
            seen = prev["id"][match] == cur["id"]
            cur[seen] = prev[match[seen]]
            np.maximum(cur["rise"],level,out=cur["rise"])
        airborne = pos < live
        tracked = cur[airborne & (seen | (vy > 0))]
        self.previous = tracked[np.argsort(tracked["id"])]
        # Count a trajectory once. A fall-only sample or a trace cut off by
        # the end of the film cannot demonstrate the height of a complete arc.
        done = seen & ~airborne
        if not done.any():
            return
        q = cur[done]
        index = pos[done]
        kind = ((packets["edge"][index] >> 28) & 1).astype(np.int64)
        weight = packets["volume"][index].astype(np.float64)
        if np.any(weight <= 0):
            raise ValueError("Empty wave packet")
        # Group by first observation, not by arrival. The landing may be
        # seconds later and many different launches can arrive together.
        groups, inverse = np.unique(2*q["frame"]+kind, return_inverse=True)
        # A rising stage or a wet face can capture a still ascending parcel.
        # Keep it in the denominator. Reporting only descents hides this loss.
        sums = np.zeros((len(groups),5),dtype=np.float64)
        np.add.at(sums,inverse,np.column_stack((np.ones(len(q)),weight,weight*q["predicted"],
                                                weight*q["rise"],weight*(vy[done]>0))))
        for g, values in zip(groups,sums):
            self.results[g//2][g%2] += values

    def publish(self, data):
        if len(self.results) != len(data["frames"]):
            raise ValueError("Unaligned wave samples")
        data["riseKinds"] = []
        for col,key in enumerate(self.keys):
            if key not in data["streamKinds"] or not any(a[col,0] for a in self.results):
                continue
            data["riseKinds"].append(key)
            for f,a in zip(data["frames"],self.results):
                n,m,p,h,up = a[col]
                f.setdefault("rises",{})[key] = ([int(n),round(m,6),round(p/m,6),round(h/m,6),round(up,6)]
                                                if m else [0,0.,None,None,0.])


def landed_range(contacts,ox,oz,nx,pitch,code=0):
    """Distance along the original outward normal, from lip to first hit.

    Only the tagged free-edge packets reaching the receiver NOW are
    included. Their source ID contains the actual world cell and face.
    """
    packets=contacts[(contacts["edge"]>>26)==code]
    if not len(packets):
        return None
    edge=packets["edge"]
    cell=(edge>>2)&0xffffff
    dx=packets["xyz"][:,0]-ox-(cell%nx)*pitch
    dz=packets["xyz"][:,2]-oz-(cell//nx)*pitch
    shift=np.where((edge&1)==0,dx,dz)*np.where(edge&2,-1.,1.)-.501*pitch
    return round(float(np.average(shift,weights=packets["volume"])),5)


def log_meta(path):
    txt = local(path).read_text(encoding="utf-8-sig", errors="replace")
    def one(pattern):
        match = re.search(pattern, txt, re.M)
        if not match:
            raise ValueError(f"{path.name} missing {pattern}")
        return match[1].strip()
    if "[CrownBench] end " not in txt or "[Crown] FAILED" in txt or "missed strike" in txt:
        raise ValueError(f"Incomplete or failed experiment in {path.name}")
    match = re.findall(r"^\[Dye\] recording=(.*)$", txt, re.M)
    if len(match) != 1:
        raise ValueError(f"Expected one pulse per run in {path.name}, found {len(match)}")
    raw = local(ROOT / match[0].strip())
    perf = numbers(one(r"^\[CrownBench\] (after=.*)"))
    solver = one(r"^\[FracturePhysics\] backend=(.*)$")
    mode = solver.split()[0]
    if mode == "gpu" and "one step per call" in solver:
        mode = "gpu60"
    screen = one(r"^\[CrownSR\].*raster=(\d+x\d+)")
    live = [numbers(x) for x in re.findall(r"^\[LabFrame\] (.*)", txt, re.M)]
    yields = [numbers(x) for x in re.findall(r"^\[Hydraulic\] yield (.*)", txt, re.M)]
    breach={label:[numbers(x) for x in re.findall(r"^\[Breach\] "+label+r" (.*)",txt,re.M)]
            for label in ("load","release","moved","plug","meter")}
    # The three grid counters are cumulative exit volumes in m³. The
    # orifice counter measures water leaving the inlet, including its mist.
    for p in breach["plug"]:
        if not (0<=p["blocked"]<=p["wet"]+.0001):
            raise ValueError("Invalid wet plug area")
        if "internal" in p and not (0<=p["internal"]<=p["faces"]):
            raise ValueError("Invalid internal breach face count")
    prev=None
    for sample in breach["meter"]:
        if not (0<=sample["admitted"]<=sample["filtered"]+.0001<=sample["raw"]+.0002):
            raise ValueError("Invalid integrated breach discharge")
        if prev and (sample["step"]<=prev["step"] or any(
                sample[k]<prev[k] for k in ("raw","filtered","admitted","seep"))):
            raise ValueError("Non-monotonic breach meter")
        prev=sample
    for event,line in zip(breach["release"],re.findall(r"^\[Breach\] release (.*)",txt,re.M)):
        for name,values in re.findall(r"(point|direction)=([-0-9.,]+)",line):
            event[name]=[float(v) for v in values.split(",")]
    if live and "wetHouses" in live[0] and any(b["tick"]-a["tick"]!=9 for a,b in zip(live,live[1:])):
        raise ValueError("Incomplete 10 Hz building load trace")
    events = [x.strip() for x in re.findall(r"^\[Lab\] ((?:source|reservoir|strike|control).*)", txt,re.M)]
    cuts = [numbers(x) for x in re.findall(r"^\[Lab\] cut (.*)",txt,re.M)]
    falls = [numbers(x) for x in re.findall(r"^\[Fall\] (.*)",txt,re.M)]
    spray = [numbers(x) for x in re.findall(r"^\[SprayMeter\] (.*)",txt,re.M)]
    # Independently sampled high-water marks and cumulative requests.
    # Older logs without meters must stay distinguishable from measured zero.
    pools={}
    for source,keys in ((falls,("peakFalls","peakDrops","blocked")),
                        (spray,("contactFull","bulkFull"))):
        for key in keys:
            values=[int(row[key]) for row in source if key in row]
            if values:
                pools[key]=max(values)
    last = numbers(one(r"^\[Dye\] (end .*?)$"))
    if not last.get("closed"):
        raise ValueError(f"Unclean file close {path.name}")
    passes = {}
    for name, ms in re.findall(r'^\[IsekaiGpuPassTiming\].*?name="(Water|Flood)".*?gpuMs=([.\d]+)',txt,re.M):
        passes.setdefault(name,[]).append(float(ms))
    gpu = {k:np.round(np.percentile(v,[50,95]),4).tolist() for k,v in passes.items()}
    eye=re.search(r"^\[Lab\] observer (.*)",txt,re.M)
    clip=re.search(r"^\[LabFilm\] recording=(.*)",txt,re.M)
    if "[LabFilm]" in txt and (not clip or not re.search(r"^\[LabFilm\] end frames=\d+ closed=1",txt,re.M)):
        raise ValueError("Incomplete film capture")
    end=numbers(one(r"^\[CrownBench\] (end .*?)$"))
    if live and (live[0]["tick"]!=1 or any(v["edited"] or v["run"]!=1 for v in live)):
        raise ValueError("Only unedited single-run experiments are comparable")
    return raw, dict(log=path.name,raw=raw.name,hardware=mode,resolution=screen,perf=perf,events=events,meters=stream_rows(txt),
                     landingMeters=stream_rows(txt,True),pools=pools,
                     observer=numbers(eye[1]) if eye else None,clip=clip[1].strip() if clip else None,seconds=end["t"],
                     actual=live,yields=yields,breach=breach,cuts=cuts,gpu=gpu,end=last,waterResidual=max([abs(v["residualUnits"]) for v in falls] or [0]),
                     blocked=max([v.get("blocked",0) for v in falls] or [0]))


def quant_grid(grid):
    """Signed centimetres, velocity 1/4 m/s, sqrt concentration, impact. 16 B per cell."""
    n = len(grid)
    q = np.zeros((n,16),dtype=np.uint8)
    heights = grid[:,[0,1,4,5]]
    if not np.isfinite(grid[:,:11]).all():
        raise ValueError("Nonfinite terrain/water field")
    q[:,:8] = np.rint(heights*100).clip(-32768,32767).astype("<i2",order="C").view("u1")
    q[:,8:12] = np.rint(grid[:,[2,3,6,7]]*4).clip(-127,127).astype("i1").view("u1")
    mass = grid[:,8:10]
    depth = grid[:,[10,5]]
    if np.min(mass) < -.00001 or np.max(mass-depth) > .0001:
        raise ValueError("Out of bounds labelled depth")
    concentration = (mass/np.maximum(depth,1.e-10)).clip(0,1)
    q[:,12:14] = np.rint(255*np.sqrt(concentration)).astype("u1")
    q[:,14:16] = np.rint(255*grid.view("<f2")[:,22:24].clip(0,1)).astype("u1")
    return q.tobytes()


def quant_nodes(water, objects, live, origin, now):
    nodes = np.zeros(len(water)+len(objects),dtype=NODE)
    if len(water):
        a = nodes[:len(water)]
        for field in ("edge","birth","time","volume"):
            a[field] = water[field]
        a["kind"][live:] = 1
        a["speed"] = np.rint(2*np.linalg.norm(water["v"],axis=1)).clip(0,255).astype("u1")
        a["dye"] = np.rint(water["dye"].clip(0,1)*65535).astype("<u2")
    if len(objects):
        a = nodes[len(water):]
        a["edge"] = objects["id"]
        a["kind"] = objects["kind"]+1
        a["birth"] = np.where(objects["kind"]==3,0xffffffff,0xfffffffe)
        a["time"] = now
        a["volume"] = objects["volume"]
    for records, off in ((water,0),(objects,len(water))):
        if not len(records):
            continue
        p = records["xyz"]-origin
        if not np.isfinite(p).all() or not np.isfinite(records["volume"]).all():
            raise ValueError("Nonfinite observed position or volume")
        if np.max(np.abs(p))>327.67:
            raise ValueError("Position exceeds replay quantization range")
        nodes["xyz"][off:off+len(p)] = np.rint(p*100).astype("<i2")
    return nodes.tobytes()


def arrival(series, level, after=0):
    for t, v in series:
        if t>=after and v>=level:
            return t
    return None


def metrics(meta):
    frames=meta["frames"]
    summary=meta.get("pools",{}).copy()
    def peak(name, values):
        q=max(range(len(values)),key=values.__getitem__)
        summary[name]=round(values[q],7)
        summary[name+"T"]=frames[q]["t"]
    peak("air",[r["v"][6] for r in frames])
    peak("error",[abs(r["res"]) for r in frames])
    peak("flightError",[abs(r["flight"]) for r in frames])
    peak("nodeCount",[r["live"] for r in frames])
    summary["dose"]=max(x["v"][0] for x in frames)
    summary["last"]=frames[-1]["v"]
    summary["flightFirst"]=arrival(((x["t"],x["v"][2]) for x in frames),.001)
    summary["landFirst"]=arrival(((x["t"],x["v"][3]) for x in frames),.001)
    summary["wetGauges"]=[]
    for k in range(6):
        g=[(x["t"],x["g"][k]) for x in frames]
        summary["wetGauges"].append(dict(
            wet=arrival(((t,max(p[2],p[6])) for t,p in g),.05),
            dyed=arrival(((t,max(p[9],p[10])) for t,p in g),.001),
            height=max(max(p[2],p[6]) for _,p in g),
            speed=max([math.hypot(p[7],p[8]) if p[6]>.015 else math.hypot(p[3],p[4])
                       for _,p in g if max(p[2],p[6])>.05] or [0])))
    for k in ("active","bodies","silt","airborne","removed","fallen","released","ruin","load"):
        summary[k]=max([x[k] for x in meta["actual"]] or [0])
    live=meta["actual"]
    if meta["station"]==10:
        if not live or any(k not in live[-1] for k in ("slideL","slideR","cutL","cutR")):
            raise ValueError("Missing soil survey")
        full=meta["fillEnd"]
        steady=[a["volume"] for a in live if a["sensor"]/90>=full]
        if not steady:
            raise ValueError("No closed-basin measurement after inflow")
        summary["volumeError"]=max(abs(v-meta["sourceVolume"]) for v in steady)
        summary["soilError"]=max(abs(a["netSoil"]+a["airborne"]-a["buried"]) for a in live)
        for side in ("L","R"):
            for k in ("drop","cut","slide"):
                summary[k+side]=live[-1][k+side]
    if live and "wetHouses" in live[0]:
        for k in ("wetHouses","freed","waterKN","shear","tip","damage","scour","tilt","travel","speed"):
            summary[k]=max(row[k] for row in live)
        summary["firstYield"]=next((row["tick"]/90 for row in live if row["freed"]),None)
        sample=next((row for row in live if row["bodyKey"]),None)
        if sample:
            meta["house"]={"site":int(sample["house"]), "key":int(sample["bodyKey"]),
                           "first":sample["tick"]/90,
                           "end":next((row["tick"]/90 for row in live if row["lost"]),None)}
            # Keep the event from the same generation. The first absent
            # telemetry sample bounds the time, it is not the contact time.
            hit=next((r for r in live if r["bodyKey"]==sample["bodyKey"] and
                      r["lost"] and r.get("breakKind",0)),None)
            if hit:
                meta["house"]["hit"]={k:hit[k] for k in ("breakKind","receiver","pieces","hitSpeed","hitKNs")}
    summary["missed"]=sum(x["lost"] for x in frames)
    gaps=0
    if meta["station"]:
        # Both ends matter. The film can start before a legacy dye trace.
        ticks=round(90*meta["seconds"])-meta["start"]+1
        expected=range(1,ticks+1,3)
        gaps=int(frames[0]["step"]!=1)+sum(1 for a,b in zip(frames,frames[1:]) if b["step"]-a["step"]!=3)
        gaps+=int(not expected or frames[-1]["step"]!=expected[-1])
    summary["gaps"]=gaps
    meta["stats"]=summary

def decode(log, pack=True):
    path,m=log_meta(log)
    zipstream=zlib.compressobj(4,zlib.DEFLATED,31)
    compressed=bytearray()
    with path.open("rb") as f:
        header=HEAD.unpack(read_exact(f,HEAD.size))
        magic,version,nx,nz,side,pitch,ox,oz,x,z,radius,recipe,station,start,tag,cx,cz,*points=header
        if (version not in (3,4,5) or magic != (0x30574643+(version<<24)) or
                station>=len(TITLE) or not(8<=side<=128 and pitch>0 and nx>0 and nz>0)):
            raise ValueError(f"Unsupported capture header {path.name}")
        centre=np.array([round((cx-ox)/pitch)*pitch+ox,0,round((cz-oz)/pitch)*pitch+oz])
        gauges=np.asarray(points).reshape(6,2)-centre[[0,2]]
        title="双弹入水" if station==9 and recipe==2 else TITLE[station]
        if station==2 and recipe==2:
            title="直沟 · 薄水进退与干燥"
        if station==5 and recipe==3:
            title="完整墙对照"
        if station==10:
            title=("掏坡脚" if recipe>=3 else TITLE[station])+(" · 左右互换" if recipe%2==0 else "")
            feeds=[numbers(v) for v in m["events"] if v.startswith("source ")]
            if (len(feeds)!=2 or feeds[0]["x"]+feeds[1]["x"]!=2*cx or
                any(feeds[0][k]!=feeds[1][k] for k in ("tick","z","r","m3","seconds"))):
                raise ValueError("Two simultaneous equal water sources required for the bank comparison")
            cuts=m["cuts"]
            if (len(cuts)!=(4 if recipe>=3 else 0) or
                any(a["tick"]!=b["tick"] or a["floor"]!=b["floor"] or a["x"]!=-b["x"]
                    for a,b in zip(cuts[::2],cuts[1::2]))):
                raise ValueError("Incomplete paired excavation")
            m["bankEvents"]=[a["tick"]/90 for a in cuts[::2]]+[(feeds[0]["tick"]-1)/90]
            m["sourceVolume"]=sum(v["m3"] for v in feeds)
            m["fillEnd"]=m["bankEvents"][-1]+feeds[0]["seconds"]
        m.update(title=title,station=station,schema=recipe,nx=nx,nz=nz,origin=[ox,oz],
                 centre=centre.tolist(),pitch=pitch,side=side,format=version,start=start,
                 doseAt=round((tag+start)/90,5) if station else 0,
                 dose=[x-centre[0],z-centre[2],radius],probes=gauges.tolist(),frames=[])
        last=0
        previous={}
        contacts=jumps=0
        largest=0.
        worst=None
        best,featured=0,None
        crests={}
        flights=CrestFlights()
        rubble={}
        columns={}
        types={1:"pressure",2:"return",3:"seep"}
        rise=0.;high=None;peak_path=None
        while head:=f.read(FRAME.size):
            step,age,*raw=FRAME.unpack(head)
            hits,total,saved,live=raw[-4:]
            if saved>hits-last or live>total or live>49152 or saved>2048:
                raise ValueError(f"Invalid node counts at {step}")
            lost=total-live+hits-last-saved
            last=hits
            v=np.array(raw[:8],dtype=np.float64)/67108864
            res=v[0]-v[1]-sum(v[4:])
            flight=v[2]-v[3]-v[6]
            n=struct.unpack("<I",read_exact(f,4))[0] if version>=4 else 0
            if n>1000000:
                raise ValueError("Invalid soil/rigid record")
            objects=np.frombuffer(read_exact(f,n*24),dtype=OBJECT)
            if station==5 and recipe==2 and n:
                # Follow a real brick from the primary shot. Keep the whole
                # cohort, including anything that never left its bearings.
                for obj in objects[objects["kind"]==3]:
                    gid=int(obj["id"])
                    p=obj["xyz"]-centre
                    if age<=1. and max(abs(p[0]),abs(p[2]))<pitch and gid not in rubble:
                        rubble[gid]=dict(key=gid,first=float(age),z0=float(p[2]))
                    if gid in rubble:
                        rubble[gid].update(last=float(age),dz=float(p[2])-rubble[gid]["z0"])
            g=np.frombuffer(read_exact(f,6*64),dtype="<f4").reshape(6,16).astype(float)
            fine={}
            if version>=5:
                wave=np.frombuffer(read_exact(f,48),dtype="<f4").reshape(6,2)
                if not np.isfinite(wave).all():
                    raise ValueError(f"Nonfinite ripple observation at step {step}")
                fine=dict(wave=wave.astype(float).round(6).tolist(),returns=list(struct.unpack("<II",read_exact(f,8))))
            grid=np.frombuffer(read_exact(f,side*side*48),dtype="<f4").reshape(-1,12)
            w=np.frombuffer(read_exact(f,(saved+live)*48),dtype=PACKET)
            if m["frames"] and m["frames"][-1]["step"]>=step:
                raise ValueError("Duplicate or reversed sample")
            if not (np.isfinite(g).all() and np.isfinite(grid).all() and np.isfinite(w["xyz"]).all()):
                bad=np.argwhere(~np.isfinite(grid[:,:11]))
                where=f" cell=({bad[0,0]%side},{bad[0,0]//side}) field={bad[0,1]}" if bad.size else " gauge or packet"
                raise ValueError(f"Nonfinite water measurement at step {step}{where}")
            gap=bool(m["frames"] and step-m["frames"][-1]["step"]!=3)
            if gap:
                previous.clear()
            ids=(w["edge"].astype("u8")<<32)|w["birth"]
            flights.sample(w,live,ids,gap or lost)
            if len(w):
                if not np.isfinite(w["v"]).all() or np.any(w["dye"]>1.000001) or np.any(w["dye"]<.0009999):
                    raise ValueError("Unexpected airborne state")
                if len(np.unique(ids))!=len(ids):
                    raise ValueError("Repeated flight ID at the same sample")
                # Only a complete arc can be selected. Keep tracking when
                # another emitter happens to be directly underneath it.
                # Reserved sub-grid flows have disjoint ID prefixes.
                # Count only the tagged samples in this recording. Solid
                # objects use a separate array and are never flow IDs.
                kind_tag=w["edge"]>>28
                for code,key in types.items():
                    mask=kind_tag==code
                    if not mask.any():
                        continue
                    series=columns.setdefault(key,dict(first=None,last=None,landed=0,volume=0.,peak=-1.))
                    start_time=float(w["time"][mask].min())
                    series["first"]=min(series["first"],start_time) if series["first"] is not None else start_time
                    series["last"]=max(series["last"] or 0.,float(w["time"][mask].max()))
                    # A single late droplet can outlive the continuous
                    # column. Find the frame carrying the most elevated
                    # water still on its upward leg (m^3 times m).
                    if station in (8,9) and key!="seep":
                        ascending=w[:live][mask[:live] & (w["v"][:live,1]>0)]
                        above=np.maximum(0.,ascending["xyz"][:,1]-ascending["initial"])
                        moment=float(np.sum(ascending["volume"]*above,dtype=np.float64))
                        if moment>series.get("riseMoment",0.):
                            series.update(riseMoment=moment,risingTime=(step+start-1)/90)
                    a=w[live:][mask[live:]]
                    series["landed"]+=len(a)
                    series["volume"]+=float(a["volume"].sum(dtype=np.float64))
                if station in (5,7,8,9):
                    for ident,node in zip(ids[:live],w[:live]):
                        y=float(node["xyz"][1])
                        dy=y-float(node["initial"])
                        # A low, horizontal leak can have no rise. Its
                        # trace is still useful right through first contact.
                        if int(node["edge"])>>28==3:
                            dy=max(.00001,dy)
                        if dy>crests.get(ident,(0.,))[0]:
                            crests[ident]=(dy,y,float(node["time"]))
                    for ident,node in zip(ids[live:],w[live:]):
                        apex=crests.pop(ident,None)
                        key=types.get(int(node["edge"])>>28)
                        if key and apex and node["v"][1]<0:
                            series=columns[key]
                            # The first established stream, before the web
                            # opens, is the legible path. Do not pick a jet
                            # emitted behind an already departing brick.
                            if key=="seep":
                                tear=m["breach"]["release"]
                                if tear and apex[2]>=tear[0]["t"]:continue
                            score=float(node["volume"]) if key=="seep" else apex[1]
                            if score>series["peak"]:
                                series.update(track=[int(node["edge"]),int(node["birth"])],
                                              peak=score,apexTime=apex[2],rise=apex[0],arrival=float(node["time"]))
                        if station!=5 and apex and apex[0]>rise and float(node["xyz"][1])<apex[1]-.25 and node["v"][1]<0:
                            rise=apex[0]
                            high=[int(node["edge"]),int(node["birth"])]
                            peak_path=[round(q,4) for q in (*apex,node["time"].item(),float(node["xyz"][1]))]
                if saved:
                    impact=w[live:]
                    # Compare each recorded contact with the preceding live
                    # point of that very packet. A skipped ID proves nothing.
                    for ident,point in zip(ids[live:],impact):
                        if ident not in previous or point["v"][1]>0:
                            continue
                        contacts+=1
                        dy=float(point["xyz"][1]-previous[ident])
                        if dy>largest:
                            largest=dy
                            worst=[int(point["edge"]),int(point["birth"]),int(step+start-1)]
                        jumps+=int(dy>.20)
                    score=impact["dye"]*impact["volume"]*np.maximum(0,impact["initial"]-impact["xyz"][:,1])
                    k=int(score.argmax())
                    if score[k]>best:
                        best=float(score[k])
                        featured=[int(impact["edge"][k]),int(impact["birth"][k])]
            previous=dict(zip(ids[:live],w["xyz"][:live,1])) if live else {}
            if 0 in m["meters"] and saved:
                fine["range"]=landed_range(w[live:],ox,oz,nx,pitch)
            if 6 in m["meters"] and saved:
                fine["cascadeRange"]=landed_range(w[live:],ox,oz,nx,pitch,1)
            step_time=(step+start-1)/90 if station else age
            m["frames"].append(dict(t=round(step_time,5),step=step,sim=round(age,7),v=v.round(8).tolist(),
                res=round(res,9),flight=round(flight,9),g=np.round(g,6).tolist(),
                live=live,hits=saved,solid=n,lost=lost,**fine))
            if pack:
                compressed+=zipstream.compress(quant_grid(grid))
                compressed+=zipstream.compress(quant_nodes(w,objects,live,centre,age))
        compressed+=zipstream.flush()
    if not m["frames"] or len(m["frames"])!=int(m["end"]["frames"]):
        raise ValueError("Frame count mismatch")
    m["streamKinds"]=stream_series(m["frames"],m.pop("meters"))
    m["arrivalKinds"]=stream_series(m["frames"],m.pop("landingMeters"),True)
    flights.publish(m)
    if columns:
        for key,series in columns.items():
            code=next(k for k,v in types.items() if v==key)
            series["inAir"]=int(((w["edge"][:live]>>28)==code).sum())
            series["volume"]=round(series["volume"],6)
        m["columns"]=columns
    if rubble:
        m["rubble"]=sorted(rubble.values(),key=lambda r:(-r["dz"],r["key"]))
    m["featured"]=high or featured
    if high:m["crest"]=peak_path
    metrics(m)
    m["stats"].update(contacts=contacts,jumps=jumps,jumpMax=round(largest,5),worst=worst)
    if version>=5:
        m["stats"].update(returns=m["frames"][-1]["returns"],
            amplitude=max(abs(pair[0]) for f in m["frames"] for pair in f["wave"]))
    return m,compressed


def compare(m,ref):
    key=("schema","station","side","pitch","nx","nz","origin","centre","dose","doseAt","probes",
         "hardware","resolution","events")
    changes=[k for k in key if m[k]!=ref[k]]
    if m["station"]==10 and m.get("bankEvents")!=ref.get("bankEvents"):
        changes.append("bankEvents")
    if m["station"] and (not ref.get("frames") or abs(m["frames"][-1]["t"]-ref["frames"][-1]["t"])>.00001):
        changes.append("duration")
    for run in (m,ref):
        if run["stats"]["gaps"] or run["stats"]["missed"]:
            changes.append("gaps")
            break
    if changes:
        return {"invalid":changes}
    indexed={r["step"]+ref["start"]-1:r for r in ref["frames"]}
    pairs=[(r,indexed[r["step"]+m["start"]-1]) for r in m["frames"]
            if r["step"]+m["start"]-1 in indexed]
    if not pairs:
        return {"invalid":["time"]}
    def delta(key):
        return np.abs(np.asarray([a[key] for a,b in pairs])-np.asarray([b[key] for a,b in pairs]))
    err=delta("g")
    volume=delta("v")
    heights=np.maximum(err[:,:,2],err[:,:,6])
    i,j=np.unravel_index(heights.argmax(),heights.shape)
    timed=bool(m.get("observer")) and not (m.get("clip") or ref.get("clip")) and m.get("observer")==ref.get("observer") and m.get("seconds")==ref.get("seconds")
    return dict(timed=timed,overlap=len(pairs),time=pairs[i][0]["t"],gauge=int(j)+1,maxH=float(heights[i,j]),
                maxSpeed=float(err[:,:,[3,4,7,8]].max()),maxWater=float(volume.max()),
                stats=ref["stats"],perf=ref["perf"],log=ref["log"],solid=ref["actual"],
                wave=[[pair[0] for pair in r["wave"]] for r in ref["frames"]] if ref["frames"][0].get("wave") else None,
                series=[[r["t"],*r["v"][4:7],*[max(g[2],g[6]) for g in r["g"]]] for r in ref["frames"]])


def baseline_track(m,ref,station):
    """Recover a specific recorded trajectory without evaluating local script content."""
    stats=ref["stats"]
    edge,birth,tick=stats.get("worst") or (None,None,None)
    if not stats["jumps"] or not station.is_file() or tick is None:
        return
    archive=local(station).read_bytes()
    if not archive.startswith(b"window.registerBasin("):
        raise ValueError("Unrecognized baseline file")
    packed=archive.rpartition(b",'")[2].split(b"'",1)[0]
    raw=zlib.decompress(base64.b64decode(packed,validate=True),31)
    pos=0
    trace=[]
    for f in ref["frames"]:
        pos+=ref["side"]**2*16
        water=f["live"]+f["hits"]
        q=np.frombuffer(raw,NODE,water,pos)
        stamp=ref["start"]-1+f["step"]
        if tick-270<=stamp<=tick:
            subset=q[(q["edge"]==edge)&(q["birth"]==birth)]
            if len(subset)==1:
                trace.append([stamp,*(subset[0]["xyz"]*.01).round(2).tolist(),int(subset[0]["kind"])])
        pos+=(water+f["solid"])*NODE.itemsize
    if pos!=len(raw):
        raise ValueError("Baseline metadata does not match its archive")
    if len(trace)>1 and trace[-1][0]==tick and trace[-1][-1]==1:
        m["comparison"]["track"]=dict(edge=edge,birth=birth,tick=tick,points=trace)


def read_film(m):
    """Yield only complete JPEGs at verified water steps, including the dry prelude."""
    path=local(ROOT/m["clip"])
    img=struct.Struct("<4I")
    with path.open("rb") as f:
        if read_exact(f,4)!=b"CLF1":
            raise ValueError("Unsupported framebuffer archive")
        for i,r in enumerate(m["frames"]):
            t=r["step"]+m["start"]-1
            tick,w,h,n=img.unpack(read_exact(f,16))
            if tick!=t or n<4 or n>16*1024*1024 or not w or not h or i and [w,h]!=m["film"]:
                raise ValueError(f"Film sample {tick}/{w}x{h} does not match the water record at step {t}")
            m["film"]=[w,h]
            jpeg=read_exact(f,n)
            if not jpeg.startswith(b"\xff\xd8") or not jpeg.endswith(b"\xff\xd9"):
                raise ValueError(f"Damaged JPEG frame at {tick}")
            yield jpeg
        if f.read(1):
            raise ValueError("Unexpected frames after the last water sample")


def pack_film(m,directory,record,ffmpeg):
    if ffmpeg and not m["stats"]["gaps"]:
        # Stream from the validated capture. No intermediate image directory.
        output=local(directory/(record+".mp4"),output=True)
        cmd=[str(ffmpeg.resolve(strict=True)),"-v","error","-nostdin","-nostats","-y","-f","image2pipe",
             "-framerate","30","-vcodec","mjpeg","-i","pipe:0","-an","-vf","pad=ceil(iw/2)*2:ceil(ih/2)*2",
             "-c:v","libx264","-crf","16","-preset","veryfast","-threads","4","-g","10","-bf","0",
             "-pix_fmt","yuv420p","-movflags","+faststart","-progress","pipe:1",str(output)]
        with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,creationflags=subprocess.CREATE_NO_WINDOW) as writer:
            try:
                for jpeg in read_film(m):
                    writer.stdin.write(jpeg)
                writer.stdin.close()
                status=writer.stdout.read().decode("ascii",errors="replace")
                counts=re.findall(r"^frame=(\d+)",status,re.M)
                if writer.wait() or not counts or int(counts[-1])!=len(m["frames"]):
                    raise ValueError("Encoder dropped frames, review the raw capture")
            except BaseException:
                writer.kill()
                raise
        m["mp4"]=True
        return
    name=local(directory/(record+".film.js"),output=True)
    with name.open("wb") as out:
        out.write(f'window.registerFilm({m["station"]},['.encode("ascii"))
        for i,jpeg in enumerate(read_film(m)):
            if i:
                out.write(b',')
            out.write(b'"'+base64.b64encode(jpeg)+b'"')
        out.write(b']);\n')


def write_csv(p,m):
    with local(p,output=True).open("w",encoding="utf-8-sig",newline="") as f:
        writer=csv.writer(f)
        fields=["bed","eta","low_h","u","w","deck","high_h","upper_u","upper_w","low_hC","high_hC",
                "silt","upper_silt","hit","upper_hit","reserve"]
        kinds=m.get("streamKinds",[])
        columns=[key+"_"+x for key in kinds for x in
                 ("Q_m3s","normal_ms","area_m2" if key in EXITS else "up_ms",
                  "range_m" if key in EXITS else "rise_m","total_m3")]
        arrivals=m.get("arrivalKinds",[])
        columns+=[key+"_"+x for key in arrivals for x in ("arrival_m3","actual_range_m","landed_m3")]
        rises=m.get("riseKinds",[])
        columns+=[key+"_"+x for key in rises for x in ("sample_count","sample_m3","sample_forecast_m","sample_rise_m","sample_rising_contact_m3")]
        writer.writerow(["time_s","step","dose_m3","drain_m3","emitted_m3","landed_m3","low_m3","high_m3",
                         "flying_m3","spray_m3","residual_m3","air_residual_m3","live_ids","hit_ids","solid_ids","missing"]+
                        [f"G{i+1}_{x}" for i in range(6) for x in fields]+
                        ([f"G{i+1}_{x}" for i in range(6) for x in ["fine_y","fine_slope"]]+["bounce_1","bounce_2"] if m["format"]>=5 else [])+
                        ["sim_s","tagged_lip_arrival_range_m","tagged_cascade_arrival_range_m"]+columns)
        for r in m["frames"]:
            writer.writerow([r["t"],r["step"],*r["v"],r["res"],r["flight"],r["live"],r["hits"],r["solid"],r["lost"]]+
                            [x for g in r["g"] for x in g]+[x for q in r.get("wave",[]) for x in q]+r.get("returns",[])+
                            [r.get("sim"),r.get("range"),r.get("cascadeRange")]+[x for key in kinds for x in r["streams"][key]]+
                            [x for key in arrivals for x in r["arrivals"][key]]+
                            [x for key in rises for x in r["rises"][key]])


def write_loads(path, rows, station):
    if not rows or "wetHouses" not in rows[0]:
        return
    with local(path,output=True).open("w",encoding="utf-8-sig",newline="") as f:
        writer=csv.writer(f)
        keys="tick sensor wetHouses freed wetSites yields pressureSite weightKN waterKN shear tip damage px py pz dx dz scour house bodyKey lost bx by bz travel tilt speed fallen bodies".split()
        if station==10:
            keys+="dropL dropR cutL cutR fillL fillR deepL deepR netSoil relief slideL slideR".split()
        if "breakKind" in rows[0]:
            keys.extend(["breakKind","receiver","pieces","hitSpeed","hitKNs"])
        writer.writerow(["time_s",*keys])
        for row in rows:
            writer.writerow([round(row["tick"]/90,6),*(row[k] for k in keys)])


def dump(obj):
    return json.dumps(obj,separators=(",",":"),ensure_ascii=False,allow_nan=False)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--logs",nargs="+",type=Path,required=True)
    ap.add_argument("--out",type=Path,required=True)
    ap.add_argument("--baseline",type=Path)
    ap.add_argument("--metrics",action="store_true")
    ap.add_argument("--backend", choices=("gpu","gpu60","jolt"))
    ap.add_argument("--append-station", type=int, choices=range(1,len(TITLE)))
    ap.add_argument("--ffmpeg",type=Path,help="Optional installed encoder for compact, seekable MP4")
    args=ap.parse_args()
    directory=local(args.out,output=True)
    directory.mkdir(parents=True,exist_ok=True)
    if args.baseline and local(args.baseline)==directory:
        raise ValueError("Keep the baseline separate from the output directory")
    results=[]
    summary_keys=("station","title","schema","stats","perf","log","hardware","resolution","gpu")
    if args.append_station:
        if args.metrics or len(args.logs)!=1:
            raise ValueError("Append one full recording at a time")
        for prior in sorted(directory.glob("station-[0-9]*.json")):
            a=json.loads(local(prior).read_text(encoding="utf-8"))
            if prior.name!=f"station-{a['station']}.json" or not local(prior.with_suffix(".js")).is_file():
                raise ValueError("Missing previous station archive")
            results.append({i:a[i] for i in summary_keys})
    elif any(directory.glob("station-*")) or (directory/"index.html").exists():
        raise ValueError("Use an empty output folder. Existing recordings are not overwritten.")
    for log in args.logs:
        m,blob=decode(log,not args.metrics)
        k=m["station"]
        if args.backend and m["hardware"]!=args.backend:
            raise ValueError(f"Expected {args.backend} but recorded {m['hardware']}")
        if args.append_station and (args.append_station!=k or any(directory.glob(f"station-{k}.*"))):
            raise ValueError("Station mismatch or duplicate recording")
        if any(q["station"]==k for q in results):
            raise ValueError("Supply only one recording per basin")
        record=f"station-{k}"
        if m.get("clip") and not args.metrics:
            pack_film(m,directory,record,args.ffmpeg)
        if args.baseline and (args.baseline/(record+".json")).is_file():
            baseline=local(args.baseline/(record+".json"))
            if baseline.parent==directory:
                raise ValueError("Keep baseline and current output separate")
            ref=json.loads(baseline.read_text(encoding="utf-8"))
            m["comparison"]=compare(m,ref)
            if "invalid" not in m["comparison"] and not args.metrics:
                baseline_track(m,ref,baseline.with_suffix(".js"))
        local(directory/(record+".json"),output=True).write_text(dump({k:v for k,v in m.items() if k!="comparison"}),encoding="utf-8")
        write_csv(directory/(record+".csv"),m)
        write_loads(directory/(record+"-loads.csv"),m["actual"],m["station"])
        if not args.metrics:
            code="window.registerBasin("+dump(m)+",'"+base64.b64encode(blob).decode("ascii")+"');\n"
            local(directory/(record+".js"),output=True).write_text(code,encoding="utf-8")
        s=m["stats"]
        print(f"{k}  {m['title']}  n={len(m['frames'])} dose={s['dose']:.3f} residual<={s['error']:.7f} air<={s['air']:.3f} m3"
              f" firstHit={s['landFirst']} missed={s['missed']} gaps={s['gaps']} nodes<={s['nodeCount']}"
              f" jumps={s['jumps']}/{s['contacts']} top={s['jumpMax']:.3f} bodies={s['bodies']:.0f} silt={s['silt']:.2f} archive={len(blob)/1048576:.2f} MiB")
        results.append({i:m[i] for i in summary_keys})
    results.sort(key=lambda e:e["station"])
    if not args.metrics:
        source=Path(__file__).with_name("CrownFlow.html").read_text(encoding="utf-8")
        content=source.replace("/*STATIONS*/[]",dump(results))
        local(directory/"index.html",output=True).write_text(content,encoding="utf-8")
    print(directory)
    if any(r["stats"]["missed"] or r["stats"]["gaps"] for r in results):
        print("Warning: telemetry gaps are marked in the playback",file=sys.stderr)


if __name__=="__main__":
    main()
