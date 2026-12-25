"""Pair real, complete lab runs; never retime the physics or copy a recording."""
import argparse
import json
import math
import os
import re
from pathlib import Path
from urllib.parse import quote

from CrownFlow import WORK, dump, local

FPS = 30


def read(folder, station, schema):
    base = folder / f'station-{station}'
    m = json.loads(local(base.with_suffix('.json')).read_bytes())
    s = m["stats"]
    frames = m['frames']
    if (m["station"] != station or m["schema"] != schema or not m.get("mp4")
            or not local(base.with_suffix(".mp4")).is_file()
            or not local(folder / "index.html").is_file()
            or not local(base.with_suffix(".js")).is_file()):
        raise ValueError(f"{base}: wrong recipe or missing MP4/report")
    if (s["missed"] or s["gaps"] or s["jumps"] or not frames or
            len(frames) != FPS * m["seconds"] or m["start"] != 1 or
            any(abs(r["t"]-i/FPS-1/90) > .0001 for i,r in enumerate(frames))):
        raise ValueError(f"{base}: expected an unbroken 30 Hz recording")
    return m


def conditions(a,b,side_view=False):
    for k in ('hardware','resolution','pitch','side','film','centre','probes'):
        if a[k]!=b[k]:
            raise ValueError(f"Incompatible recordings ({k})")
    if side_view:
        first,second=dict(a['observer'] or {}),dict(b['observer'] or {})
        if first.pop('view',None)!=4 or second.pop('view',None)!=2 or first!=second:
            raise ValueError("Expected matching main and side cameras (4 and 2)")
    elif a['observer']!=b['observer']:
        raise ValueError("Incompatible recordings (observer)")


def input_events(m, name):
    return [x for x in m["events"] if x.startswith(name+" ")]


def frame_at(m, time):
    return min(range(len(m['frames'])), key=lambda i: abs(m['frames'][i]['t']-time))


def check_sources(a,b):
    def profile(run):
        return [re.sub(r" tick=[0-9]+ ", " ", x) for x in input_events(run,"source")]
    if not profile(a) or profile(a)!=profile(b):
        raise ValueError('The water releases are different')


def generate(main, controls, side_views=None):
    main, controls = local(main), local(controls)
    if main==controls or main==WORK or controls==WORK:
        raise ValueError("Use separate recording folders")
    wall, intact = read(main,5,2), read(controls,5,3)
    stone, magic = read(main,8,2), read(main,9,1)
    plain, cut = read(main,10,1), read(controls,10,3)
    conditions(wall,intact)
    conditions(plain,cut)
    check_sources(wall,intact)
    check_sources(plain,cut)
    if (input_events(wall,'source') != input_events(intact,'source')
            or len(input_events(wall,'strike')) != 1 or input_events(intact,'strike')):
        raise ValueError("Expected a single wall strike and its intact control")
    if (plain.get('bankEvents') != [0.] or len(cut.get('bankEvents',[]))!=3
            or len(input_events(plain,"source"))!=2):
        raise ValueError("Expected the two toe cuts and matched flood")
    if (stone['hardware']!=magic['hardware'] or stone['film']!=magic['film']
            or not input_events(stone,'reservoir')
            or input_events(stone,'reservoir')!=input_events(magic,'reservoir')):
        raise ValueError("Expected the camera recordings from matching pools")

    def view(run,title,values,shift=0,source=None):
        folder=source or (controls if run is intact or run is cut else main)
        rel=quote(os.path.relpath(folder,controls).replace(os.sep,'/'))
        k=run['station']
        if len(values)!=len(run['frames']) or not all(map(math.isfinite,values)):
            raise ValueError("Missing sample")
        anchor="/gate" if k==5 and run["breach"].get("meter") else ""
        return dict(title=title,src=f"{rel}/station-{k}.mp4",url=f"{rel}/index.html#{k}{anchor}",
                    shift=shift,values=[round(v,4) for v in values])

    def wet(m):
        return [max(f['g'][3][2],f['g'][3][6]) for f in m['frames']]

    def water(m):
        return [f['v'][6] for f in m['frames']]

    def crest(m):
        # Terrain instrumentation runs at 10 Hz. Hold the previous reading.
        samples=m['actual']
        j=0
        out=[]
        for frame in m['frames']:
            while j+1<len(samples) and samples[j+1]['tick']/90<=frame['t']+.0001:
                j+=1
            out.append(samples[j]['dropL'])
        return out

    def first(m):
        return next(i for i,v in enumerate(water(m)) if v>.001)

    # The right recording is the clock. Values outside the left recording
    # hold its nearest endpoint, explicitly labelled in the viewer.
    wall_keys=[['放水',frame_at(wall,(int(re.search(r'tick=([0-9]+)',input_events(wall,'source')[0])[1]))/90)]]
    seep=wall.get("columns",{}).get("seep")
    if seep:
        wall_keys.append(['初漏',frame_at(wall,seep['first'])])
    wall_keys.extend([f'冲脱 {i+1}',frame_at(wall,e['t'])] for i,e in enumerate(wall['breach']['release']))
    # Seek to the first *recorded* frame at or after the obstruction clears.
    # A dry opening or the end of sampling is not evidence of clearance.
    plugs=wall["breach"].get("plug",[])
    last=max((k for k,p in enumerate(plugs) if p["blocked"]>0),default=-1)
    if last>=0 and last+1<len(plugs) and plugs[last+1]["wet"]>0:
        t=plugs[last+1]["t"]
        clear=next((i for i,f in enumerate(wall["frames"]) if f["t"]>=t),None)
        if clear is not None:
            wall_keys.append(["碎砖让开",clear])
            wall_keys.sort(key=lambda e:e[1])
    joint=intact['stats']['wetGauges'][3]
    delay=first(stone)-first(magic)
    jets=[['离面',first(magic)]]
    for m,label,offset in [(stone,'落石回弹',delay),(magic,'魔弹回弹',0)]:
        jet=m.get('columns',{}).get('return')
        if jet:
            jets.append([label,frame_at(m,jet['first'])-offset])
    cuts=cut['bankEvents']
    t0=round(FPS*cuts[2])
    if (len(plain['frames'])+t0!=len(cut['frames'])
            or any(int(re.search(r'tick=([0-9]+)',r)[1])!=1+3*t0 for r in input_events(cut,"source"))
            or any(int(re.search(r'tick=([0-9]+)',r)[1])!=1 for r in input_events(plain,"source"))):
        raise ValueError("Incompatible bank release times")
    # Choose useful opening stills, retaining pre-roll for the replay button.
    wall_time = wall['breach']['release'][0]['t'] + .55 if wall['breach']['release'] else (seep or {}).get('first', 0)
    data=[
      dict(id="wall",title="水压破墙",caption="两次放水的水量、起点和时长相同。右侧只在开场击中迎水面一次。",metric="墙后 G4 水深",unit="m",
           a=view(intact,"完整墙",wet(intact)),b=view(wall,"受损墙",wet(wall)),keys=wall_keys,
           zero=0,start=frame_at(wall,wall_time),review=max(0,frame_at(wall,seep['first'])-18) if seep else 0,clock="实验时间",
           note="G4 距墙体中心线 3 m。水深超过 5 cm 记为积水。"+("完整墙这一侧未达到该阈值。" if joint['wet'] is None else "")),
      dict(id="jets",title="入水回弹",caption="以各自第一帧离面标记水团超过 1 L 的时刻对齐。两者的冲击能量不同。",metric="离面标记水团",unit="m³",
           a=view(stone,"落石入水",water(stone),delay),b=view(magic,"魔弹入水",water(magic)),keys=jets,
           zero=first(magic),start=first(magic)+round(2.16*FPS),review=max(0,first(magic)-15),clock="离面前后",
           note="显示参与示踪的空中水团，飞沫单独计量。两组按同一倍速播放。"),
      dict(id="banks",title="双坝冲刷",caption="每幅画面左侧为干沙，右侧为黏土。按相同放水时刻对齐，开挖过程可单独回看。",metric="沙坝堤顶降低量",unit="m",
           a=view(plain,"直接放水",crest(plain),-t0),b=view(cut,"两次挖坡脚",crest(cut)),
           keys=[[title,round(t*FPS)] for title,t in zip(["初挖","扩挖","放水"],cuts)],
           zero=t0,start=t0+round(7.2*FPS),review=max(0,round(cuts[0]*FPS)-15),clock="放水前后",
           note="剖面每秒采样 10 次，读数保留至下一次采样。点任一录像标题可核对两种土的挖填量。")]
    if side_views is not None:
        folder=local(side_views)
        if folder in (WORK,controls,main):
            raise ValueError("Supply separate side recordings")
        for ref,slug,title in [(wall,"faces","墙的两面"),(stone,"stone","落石侧拍"),(magic,"orb","魔弹侧拍")]:
            side=read(folder,ref["station"],ref["schema"])
            conditions(ref,side,side_view=True)
            if ref["events"]!=side["events"] or ref["seconds"]!=side["seconds"]:
                raise ValueError(f"{title}: mismatched input or clock")
            masonry=ref is wall
            values=wet if masonry else water
            a,b=values(side),values(ref)
            unit="m" if masonry else "m³"
            delta=max(abs(l-r) for l,r in zip(a,b))
            delta_text="小于 0.0001" if 0<delta<.0001 else f"为 {delta:.4f}"
            if masonry:
                keys=wall_keys
                start=data[0]["start"]
                review=data[0]["review"]
            else:
                keys=[]
                for name,label in (("pressure","爆压"),("return","回填")):
                    series=ref.get("columns",{}).get(name)
                    if not series:
                        continue
                    keys.append([label+"起喷",frame_at(ref,series["first"])])
                    if "risingTime" in series:
                        keys.append([label+"水柱",frame_at(ref,series["risingTime"])])
                    if "apexTime" in series:
                        keys.append([label+"最高点",frame_at(ref,series["apexTime"])])
                if not any(t==first(ref) for _,t in keys):
                    keys.append(["离面",first(ref)])
                keys.sort(key=lambda e:e[1])
                jet=ref.get("columns",{}).get("return",{})
                start=frame_at(ref,jet["risingTime"]) if "risingTime" in jet else b.index(max(b))
                review=max(0,first(ref)-15)
            data.append(dict(id=slug,title=title,keys=keys,zero=0,start=start,review=review,
                caption="同一配方分两次录制，按实验时间对齐。事件按钮取右侧记录。",
                a=view(side,"迎水面" if masonry else "低处侧视",a,source=folder),
                b=view(ref,"背水面" if masonry else "斜俯视",b),
                clock="实验时间",metric="墙后 G4 水深" if masonry else "离面标记水团",unit=unit,
                note=f"两次实验读数最大差{delta_text} {unit}。"+
                     ("G4 在背水面，距墙中心线 3 m。" if masonry else
                      "水柱取上升水团的体积乘抬高量之和最大的一帧。最高点取该组已回落水团中的最高样本，可能只剩散滴。")))
    output=local(controls/'pairs.html',output=True)
    template=Path(__file__).with_suffix(".html").read_text(encoding="utf-8")
    output.write_text(template.replace("/*CASES*/[]",dump(data).replace("<",r"\u003c")),encoding="utf-8")
    print(output)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("main",type=Path)
    p.add_argument("controls",type=Path)
    p.add_argument("--side-views",type=Path)
    args=p.parse_args()
    generate(args.main,args.controls,args.side_views)
