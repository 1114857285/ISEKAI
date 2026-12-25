// Read-only diagnostic for a sealed small-assist clip. Does not alter the
// full-wave cue verifier or upgrade a diagnostic to overall audio approval.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { execFileSync, spawnSync } from 'node:child_process';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const MIN_PREFIX_MS = 24; // At least ten periods of the authored pluck's onset.
const IMPACT_GUARD_MS = 2; // More than whole-ms onset rounding and resampling.
const MIN_MATCH = .95;
const MIN_RMS = 20; // Same 16-bit noise floor as the complete-wave check.

function fit(raw, reference, sampleRate, first, last, beforeImpact) {
  let best = null;
  const minimum = Math.ceil(sampleRate*MIN_PREFIX_MS/1000);
  for (let start = Math.max(0,first); start <= last; ++start) {
    const count = Math.min(reference.length,raw.length-start,beforeImpact-start);
    if (count < minimum) continue;
    let cross=0, power=0, referencePower=0;
    for (let i=0; i<count; ++i) {
      const a=raw[start+i], b=reference[i];
      cross+=a*b; power+=a*a; referencePower+=b*b;
    }
    if (power < count*MIN_RMS**2 || referencePower < count*MIN_RMS**2) continue;
    const correlation = cross/Math.sqrt(power*referencePower);
    if (!best || correlation > best.correlation) best={start,count,correlation};
  }
  return best?.correlation >= MIN_MATCH ? best : null;
}

if (process.argv[2] === '--self-check') {
  const ref = Array.from({length:110},(_,i)=>700*Math.sin(i*i*.037));
  const mixed = Array(270).fill(0);
  for (let i=0; i<ref.length; ++i) mixed[59+i]=.7*ref[i]+(i>=39 ? 2000*Math.cos(i) : 0);
  assert.equal(fit(mixed,ref,1000,50,80,98).start,59);
  assert.equal(fit(mixed,ref,1000,50,80,98).count,39);
  assert.equal(fit(mixed,ref,1000,50,58,98),null);
  assert.equal(fit(mixed,ref,1000,59,80,80),null);
  assert.equal(fit(new Float64Array(270),ref,1000,50,80,98),null);
  console.log('Near-release PCM checks: matching pre-impact cue, wrong timing, short prefix, silence.');
  process.exit(0);
}

const [dir,bank] = process.argv.slice(2);
const evidence = {status:'unverified', diagnosticOnly:true};
const requireThat = (value,message)=> { if (!value) throw Error(message); };
const bytes = name => readFileSync(join(dir,name));
const json = name => JSON.parse(bytes(name).toString('utf8').replace(/^\uFEFF/,''));
const invoke = (name,args) => {
  const result = spawnSync(process.execPath,[fileURLToPath(new URL(name,import.meta.url)),...args],{encoding:'utf8'});
  return {exit:result.status, proof:JSON.parse(result.stdout || '{}')};
};
try {
  requireThat(dir && bank,'Usage: review-arena-near-release.mjs <owned-arena-run> <DumpCompanionCuePcm.exe>');
  const source = invoke('./review-arena-followup-source.mjs',[dir]);
  requireThat(source.exit===0 && source.proof.status==='small_source_window_covered' &&
    source.proof.recordingScope==='small' && source.proof.recordingAcceptedByLauncher,'A sealed small-only native source window is required.');
  const hitCase = source.proof.cases.find(r=>r.tier===1 && r.status==='source_covered');
  const report = json('adventurer-boss-auto.json');
  const rounds = report.rounds.filter(r=>r.video?.captureTier==='small' && r.video.witnesses?.smallHit>0 &&
    r.video.finishSignal?.returnFrame>0 && r.terminal.hierarchyResidual===0 && r.terminal.projectileResidual===0);
  requireThat(rounds.length===1 && hitCase,'The small source must bind one returned round.');
  const round = rounds[0];
  // This also verifies WAV+source hashes, PID, build, clock and archive layout.
  const mix = invoke('./review-arena-cue-onsets.mjs',[dir,bank]).proof;
  requireThat(mix.status==='audio_beats_incomplete' && !mix.reason,'The existing raw-audio review rejected this source or did not find the near-contact diagnostic case.');
  const hit = mix.cues.filter(c=>c.round===round.round && c.cue==='impact' && c.status==='matched_on_beat' && c.expectedCoverage===1 &&
    c.matchedCoverage===1 && c.frame<=hitCase.hitFrame && hitCase.hitFrame-c.frame<=8);
  requireThat(hit.length===1,'An independently matched impact at the selected native hit is required.');
  const release = mix.cues.filter(c=>c.round===round.round && c.opening===hit[0].opening && c.cue==='release' &&
    c.status==='not_audibly_matched' && c.frame<hit[0].frame && c.expectedCoverage===1 && c.engineStartMs>0);
  requireThat(release.length===1,'No earlier release with intact source coverage was found in this opening.');
  const log = bytes('stdout.log').toString('utf8');
  const acts = Array.from(log.matchAll(/^\[NiaFollowup\] stage=(released|hit) round=(\d+) player=(\d+:\d+) nia=(\d+:\d+) target=(\d+:\d+) serial=(\d+) hpBefore=([-\d.]+) hpAfter=([-\d.]+) openingSerial=(\d+) projectile=(\d+) tier=followup\b/gm))
    .filter(a=>+a[2]===round.round && +a[9]===hit[0].opening);
  requireThat(acts.length===2 && acts[0][1]==='released' && acts[1][1]==='hit' &&
    [3,4,5,6,10].every(i=>acts[0][i]===acts[1][i]) && +acts[1][10]>0 && +acts[1][7]>+acts[1][8],
    'Release and contact do not bind one actor/action/target/real projectile with damage.');
  requireThat(acts[1][3]===`${round.actor}:${round.actorGeneration}` &&
    acts[1][4]===`${round.companion?.id}:${round.companion?.generation}` &&
    acts[1][5]===`${round.boss?.id}:${round.boss?.generation}`,'Those actors are not the selected native round.');
  const clock = (id,frame) => {
    const ar = Array.from(log.matchAll(new RegExp(`audio_cue=${id} submitted=1 round=${round.round} opening=${hit[0].opening} frame=${frame} qpc100ns=(\\d+)\\b`,'g')));
    requireThat(ar.length===1,'Missing or non-unique native audio QPC.');
    return BigInt(ar[0][1]);
  };
  const releaseQpc = clock(4,release[0].frame), hitQpc = clock(5,hit[0].frame);
  const gapMs = Number(hitQpc-releaseQpc)/10000;
  requireThat(gapMs>=MIN_PREFIX_MS && gapMs<60,'Native event spacing is outside the close-contact diagnostic.');
  const wave = bytes('link-exchange.process-audio.wav'), capture=json('link-exchange.process-audio.json');
  requireThat(!capture.discontinuities,'The original process PCM must be continuous.');
  const sourceStart = BigInt(capture.firstWgc100ns), rate=wave.readUInt32LE(24), hop=4, stride=rate/hop;
  const limitsMs = {release:Number(releaseQpc-sourceStart)/10000, impact:Number(hitQpc-sourceStart)/10000+hit[0].delayMs};
  const raw = Float64Array.from({length:Math.floor(capture.wavFrames/hop)},(_,i)=>
    (wave.readInt16LE(44+i*4*hop)+wave.readInt16LE(46+i*4*hop))*.5);
  const b=execFileSync(bank,['4']), bRate=b.readUInt32LE(24);
  requireThat(b.toString('ascii',36,40)==='data' && b.readUInt16LE(22)===1 && b.readUInt16LE(34)===16 && bRate>0,
    'The authored pluck must be a mono 16-bit PCM reference.');
  const ref=Float64Array.from({length:Math.floor(((b.length-44)/2-1)*stride/bRate)},(_,i)=>{
    const t=i*bRate/stride, k=Math.floor(t), f=t-k;
    return b.readInt16LE(44+2*k)*(1-f)+b.readInt16LE(46+2*k)*f;
  });
  const proof=fit(raw,ref,stride,Math.ceil(limitsMs.release*stride/1000),
    Math.floor((limitsMs.release+mix.maxCueLagMs)*stride/1000),Math.floor((limitsMs.impact-IMPACT_GUARD_MS)*stride/1000));
  requireThat(proof,'No strong match in the independently bounded pre-impact window.');
  const beginFrame=proof.start*hop, stopFrame=(proof.start+proof.count)*hop;
  const packets=bytes('link-exchange.source-timeline.jsonl').toString('utf8').trim().split(/\r?\n/).map(JSON.parse)
    .filter(row=>row.type==='process_audio_packet' && row.wavFrame<stopFrame && row.wavFrame+row.writtenFrames>beginFrame)
    .sort((a,b)=>a.wavFrame-b.wavFrame);
  let coveredUntil=beginFrame;
  for (const p of packets) {
    if (p.wavFrame>coveredUntil) break;
    coveredUntil=Math.max(coveredUntil,p.wavFrame+p.writtenFrames);
  }
  requireThat(coveredUntil>=stopFrame,'The matched prefix must be covered by original contiguous process packets.');
  Object.assign(evidence,{status:'pre_impact_release_onset_present',round:round.round,opening:hit[0].opening,
    projectile:+acts[1][10],gapMs,correlation:proof.correlation,prefixMs:proof.count*1000/stride,
    onsetMs:proof.start*1000/stride-limitsMs.release,impactDelayMs:hit[0].delayMs,fullMixStatus:mix.status});
} catch (error) { evidence.reason=error.message; }
console.log(JSON.stringify(evidence,null,2));
process.exitCode = evidence.status==='pre_impact_release_onset_present' ? 0 : 1;
