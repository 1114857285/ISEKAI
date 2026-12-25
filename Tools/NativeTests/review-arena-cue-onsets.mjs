// Audio evidence only: compare game QPC submission to matching samples in the
// unshifted, process-only WASAPI archive. No re-muxing, samples or auto-pass.
import { existsSync, readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const [dir, bankExe, mode] = process.argv.slice(2);
const focusedJoint = mode === '--focused-joint';
const compareRate = mode === '--diagnostic-rate-48000';
const label = 'link-exchange';
const diagnosticPartial = mode === '--diagnostic-partial' ||
  (compareRate && dir && !existsSync(join(dir,`${label}.video-receipt.json`)));
const audioStem = `${label}.process-audio${compareRate?'-48000':''}`;
const bytes = (name) => readFileSync(join(dir, name));
const json = (name) => JSON.parse(bytes(name).toString('utf8').replace(/^\uFEFF/, ''));
const sha = (b) => createHash('sha256').update(b).digest('hex').toUpperCase();
const evidence = { status:'not_verified', maxCueLagMs:80, cues:[] };
const names = ['none', 'acknowledge', 'pull', 'interrupt', 'release', 'impact', 'joint_impact'];
try {
  if (!dir || !bankExe || (mode && !diagnosticPartial && !compareRate && !focusedJoint))
    throw Error('Usage: review-arena-cue-onsets.mjs <owned-arena-run> <DumpCompanionCuePcm.exe> [--focused-joint|--diagnostic-partial|--diagnostic-rate-48000]');
  const identity = json('arena-build-identity.json');
  const report = json('adventurer-boss-auto.json');
  let focus = null;
  if (focusedJoint) {
    const armed = (report.rounds ?? []).filter((r)=>r.video?.label === label &&
      ['joint','ranged_joint'].includes(r.video.captureTier) && r.video.status === 'supplemental_window_clip' &&
      r.round > 0 && r.video.witnesses?.jointOpening > 0 && r.video.finishSignal?.returnFrame > 0);
    if (armed.length !== 1) throw Error('Focused audio requires exactly one sealed native joint-only recording.');
    const verifier = fileURLToPath(new URL('./review-arena-followup-source.mjs',import.meta.url));
    let sourceProof;
    try { sourceProof=JSON.parse(execFileSync(process.execPath,[verifier,dir], {encoding:'utf8'})); }
    catch { throw Error('The corresponding joint camera/source window did not pass native coverage.'); }
    const run=armed[0], window=sourceProof.cases?.find((c)=>c.tier === 2 && c.status === 'source_covered');
    if (!window || !sourceProof.recordingAcceptedByLauncher || sourceProof.recordingScope !== run.video.captureTier ||
        (run.video.captureTier === 'ranged_joint' && (sourceProof.rangedNative?.round !== run.round ||
            sourceProof.rangedNative.opening !== run.video.witnesses.jointOpening)))
      throw Error('The sealed window does not attest the selected joint opening.');
    focus = {round:run.round,opening:run.video.witnesses.jointOpening,
      scope:sourceProof.recordingScope,viewFrame:window.jointViewFrame,hitFrame:window.hitFrame,returnFrame:window.returnReadFrame};
    evidence.focus=focus;
  }
  const waveReport = json(`${audioStem}.json`);
  const wave = bytes(`${audioStem}.wav`), timeline = bytes(`${label}.source-timeline.jsonl`);
  const rows = timeline.toString('utf8').trim().split(/\r?\n/).map(JSON.parse);
  if (!identity.buildUnchanged || !identity.motionUnchanged || !identity.saveUnchanged ||
    report.executableSha256 !== identity.executableSha256 ||
    waveReport.mode !== 'include_target_process_tree' || waveReport.clock !== 'QPC_100ns' ||
    waveReport.pid !== report.pid) {
    throw Error('Audio, clock, build or owned-session identity differs from the recorded receipt.');
  }
  if (diagnosticPartial) {
    const inspect = json('inspection.json'), ready = json(`${label}.video-ready.json`), header = rows[0];
    const sink = rows.filter((r)=>r.type==='sink_input_sample');
    const birthUtcMs = Number((BigInt(header.creationFileTime)-116444736000000000n)/10000n);
    if (!bytes(`${label}.video.stderr.log`).includes('continuous coverage insufficient') || !report.weaponAndLinkRequested ||
      !inspect.arenaBossTrial || inspect.sha256 !== identity.executableSha256 || inspect.pid !== report.pid ||
      !ready.ready || ready.pid !== report.pid || header.type !== 'source_timeline' || header.pid !== report.pid ||
      ready.hwnd !== header.hwnd || header.creationFileTime !== waveReport.creationFileTime ||
      new Date(inspect.startTime).getTime() !== birthUtcMs || waveReport.status !== 'captured_nonzero_pcm' ||
      !waveReport.wavWritten || waveReport.discontinuities || ready.firstSystem100ns !== waveReport.firstWgc100ns ||
      sink[0]?.sourceQpc100ns !== waveReport.firstWgc100ns || sink.at(-1)?.sourceQpc100ns !== waveReport.lastWgc100ns) {
      throw Error('Failed clip not eligible for lossless owned-process audio diagnostics.');
    }
    evidence.source = { scope:'audio_only_from_rejected_video', pid:report.pid, executableSha256:identity.executableSha256,
      wavSha256:sha(wave), sourceTimelineSha256:sha(timeline) };
  } else {
    const receipt = json(`${label}.video-receipt.json`);
    if (receipt.gameBuildSha256 !== identity.executableSha256 || waveReport.pid !== receipt.windowProof.pid ||
      waveReport.creationFileTime !== receipt.windowProof.runCreatedFileTime ||
      waveReport.firstWgc100ns !== receipt.windowProof.firstSystem100ns ||
      waveReport.lastWgc100ns !== receipt.windowProof.lastSystem100ns ||
      receipt.processAudio.wavSha256 !== sha(compareRate?bytes(`${label}.process-audio.wav`):wave) ||
      receipt.processAudio.reportSha256 !== sha(bytes(`${label}.process-audio.json`)) ||
      receipt.sourceTimeline.sha256 !== sha(timeline))
      throw Error('Accepted video does not attest the original audio and source timeline.');
  }
  const rate = wave.readUInt32LE(24), channels = wave.readUInt16LE(22), hop = 8;
  if (wave.toString('ascii', 0, 4) !== 'RIFF' || wave.toString('ascii', 36, 40) !== 'data' ||
    channels !== 2 || rate !== waveReport.sampleRate || wave.readUInt16LE(34) !== 16 ||
    wave.length !== 44 + waveReport.wavFrames*4) throw Error('Unexpected process PCM layout.');
  const firstQpc100ns = BigInt(waveReport.firstWgc100ns);
  const observed = rows.filter((r) => r.type === (compareRate?'process_audio_packet_48000':'process_audio_packet'));
  if (compareRate) {
    if (rate!==48000 || !observed.length || waveReport.status!=='captured_nonzero_pcm' || waveReport.discontinuities)
      throw Error('The comparison is missing reliable, non-silent 48 kHz PID-owned source packets.');
    const originalReport = json(`${label}.process-audio.json`);
    if (originalReport.sampleRate!==44100 || originalReport.pid!==waveReport.pid ||
      originalReport.creationFileTime!==waveReport.creationFileTime || originalReport.firstWgc100ns!==waveReport.firstWgc100ns ||
      originalReport.lastWgc100ns!==waveReport.lastWgc100ns) throw Error('PCM rates do not share the same source window.');
    evidence.source = {scope:'parallel_process_loopback_rate_diagnostic',pid:report.pid,executableSha256:identity.executableSha256,
      rate,wavSha256:sha(wave),sourceTimelineSha256:sha(timeline)};
  }
  const coverage = (start, end) => observed.reduce((n, r) =>
    n + Math.max(0, Math.min(end,r.wavFrame+r.writtenFrames)-Math.max(start,r.wavFrame)), 0)/Math.max(1,end-start);
  const pcm = new Float64Array(Math.floor(waveReport.wavFrames/hop));
  for (let i=0;i<pcm.length;i++) pcm[i] = (wave.readInt16LE(44+i*hop*4)+wave.readInt16LE(46+i*hop*4))*.5;
  const references = {};
  const log = bytes('stdout.log').toString('utf8');
  const engineStarts = new Map();
  for (const [, serial, counter] of log.matchAll(/audio_start=(\d+) qpc100ns=(\d+)/g)) {
    engineStarts.set(serial, engineStarts.has(serial) ? null : BigInt(counter));
  }
  const endpointClocks = new Map();
  for (const [,serial,streamFrame,lower,upper] of log.matchAll(/audio_endpoint=(\d+) streamFrame=(\d+) lower100ns=(\d+) upper100ns=(\d+)/g)) {
    endpointClocks.set(serial, endpointClocks.has(serial) ? null : {lower:BigInt(lower),upper:BigInt(upper),streamFrame:Number(streamFrame)});
  }
  for (const match of log.matchAll(/audio_cue=(\d+) submitted=(\d+) round=(\d+) opening=(\d+) frame=(\d+) qpc100ns=(\d+) call100ns=(\d+)(?: backend=(\w+))?(?: driverLatencySamples=(\d+) timingSerial=(\d+))?(?: sharedHr=(0x[0-9A-F]+) sharedPeriod=(\d+)(?: sharedRaw=([01]) rawHr=(0x[0-9A-F]+))?)?/gi)) {
    const [id,submitted,round,opening,frame] = match.slice(1,6).map(Number);
    if (id < 1 || id > 6 || match[6] === '0') continue;
    const submit = Number(BigInt(match[6])-firstQpc100ns)/1e7;
    if (submit < 0 || submit >= waveReport.wavFrames/rate) {
      evidence.cues.push({cue:names[id],round,opening,frame,status:'outside_selected_recording_window'});
      continue;
    }
    if (!references[id]) {
      const original = execFileSync(bankExe,[String(id)]), refRate = original.readUInt32LE(24);
      if (original.toString('ascii',36,40) !== 'data' || original.readUInt16LE(22) !== 1 || original.readUInt16LE(34) !== 16)
        throw Error('The authored PCM reference has a different format.');
      const length = Math.floor((original.length-46)/2 * rate/refRate/hop);
      const a = Float64Array.from({length}, (_, i) => {
        const t = i*hop*refRate/rate, k = Math.floor(t), f = t-k;
        return original.readInt16LE(44+2*k)*(1-f)+original.readInt16LE(46+2*k)*f;
      });
      const early = id === 4 ? Math.min(a.length,Math.floor(.060*rate/hop)) : a.length;
      references[id] = { a, early, energy:a.reduce((n,x) => n+x*x,0),
        earlyEnergy:a.subarray(0,early).reduce((n,x) => n+x*x,0) };
    }
    const {a,early,energy,earlyEnergy} = references[id];
    const i0 = Math.max(0,Math.floor((submit-.08)*rate/hop));
    const i1 = Math.min(pcm.length-a.length,Math.floor((submit+.66)*rate/hop));
    const expectedStart = Math.max(0,Math.round(submit*rate));
    const expectedCoverage = Math.min(1,coverage(expectedStart,expectedStart+Math.round(.08*rate)));
    let best = { score:0, i:0 }, bestEarly = {score:0,i:0};
    if (submitted) for (let i=i0;i<i1;i++) {
      let dot=0, e=0, earlyDot=0, earlyE=0;
      for (let k=0;k<a.length;k++) { const v=pcm[i+k]; dot+=v*a[k];e+=v*v;
        if (k+1===early) { earlyDot=dot; earlyE=e; } }
      if (e < a.length*20*20) continue; // dither or silence does not prove sound
      const score = dot/Math.sqrt(energy*e);
      if (score > best.score) best = {score,i};
      if (earlyE >= early*20*20) {
        const earlyScore = earlyDot/Math.sqrt(earlyEnergy*earlyE);
        if (earlyScore > bestEarly.score) bestEarly={score:earlyScore,i};
      }
    }
    // Only a launch pluck can overlap its immediate hit. Require a stronger
    // match on the first, audible 60 ms plus agreement with the whole reference;
    // an isolated peak or dither cannot complete the cue.
    const overlappedRelease = id===4 && best.score >= .50 && bestEarly.score >= .82 &&
      Math.abs(best.i-bestEarly.i)*hop/rate <= .010;
    const observedCue = best.score >= .70 || overlappedRelease;
    const onset = overlappedRelease ? bestEarly.i : best.i;
    const delay = observedCue ? Math.round((onset*hop/rate-submit)*1000) : null;
    const startCounter = engineStarts.get(match[10]);
    const engineDelay = startCounter == null ? null : Number(startCounter-BigInt(match[6]))/1e4;
    const engineStartMs = engineDelay != null && engineDelay >= 0 && engineDelay <= 660 ? +engineDelay.toFixed(3) : null;
    const bounds = endpointClocks.get(match[10]);
    const endpoint = bounds && match[8] === 'wasapi_shared' && bounds.lower >= BigInt(match[6]) && bounds.upper > bounds.lower &&
      bounds.upper-bounds.lower <= 250000n && bounds.upper-BigInt(match[6]) < 6600000n
      ? {streamFrame:bounds.streamFrame,afterSubmitMs:[bounds.lower,bounds.upper].map((q)=>+(Number(q-BigInt(match[6]))/1e4).toFixed(2))} : null;
    const matchedCoverage = observedCue ? Math.min(1,coverage(onset*hop,(onset+(overlappedRelease?early:a.length))*hop)) : null;
    const onsetPacket = observedCue && observed.find((p)=>onset*hop>=p.wavFrame && onset*hop<p.wavFrame+p.writtenFrames);
    const packetReadLag = onsetPacket?.dequeuedQpc100ns && Number(BigInt(onsetPacket.dequeuedQpc100ns)-BigInt(onsetPacket.qpc100ns))/1e4;
    evidence.cues.push({ cue:names[id],round,opening,frame,backend:match[8]??'legacy_trace',
      ...(match[10] ? {engineStartMs, engineStartToLoopbackMs:engineStartMs==null || delay==null?null:+(delay-engineStartMs).toFixed(1),
        driverLatencySamples:Number(match[9])} : {}),
      ...(match[11] ? { sharedResult:match[11], sharedPeriodFrames:Number(match[12]) } : {}),
      ...(match[13] !== undefined ? { sharedRawActive:match[8]==='wasapi_shared' && match[13]==='1',rawAttemptResult:match[14] } : {}),
      ...(endpoint ? {endpoint} : {}),
      ...(typeof packetReadLag==='number' ? {packetFirstFrameToGetBufferMs:+packetReadLag.toFixed(2)} : {}),
      callMs:Number(match[7])/1e4, correlation:+best.score.toFixed(3),earlyCorrelation:id===4?+bestEarly.score.toFixed(3):null,
      matchBasis:overlappedRelease?'strong_onset_with_overlapping_tail':'full_shape',delayMs:delay,
      expectedCoverage:+expectedCoverage.toFixed(3),matchedCoverage:matchedCoverage===null?null:+matchedCoverage.toFixed(3),
      status:!submitted?'no_submission':!observedCue?(expectedCoverage<.95?'missing_recording_coverage':'not_audibly_matched'):
        matchedCoverage<.95?'matched_partial_recording':delay < -10?'clock_inconsistent':delay>evidence.maxCueLagMs?'matched_late':'matched_on_beat' });
  }
  const completeType = (trigger, required) => {
    const openings = evidence.cues.filter((c)=>c.cue===trigger);
    return openings.some((root)=>required.every((cue)=>evidence.cues.some((c)=>c.round===root.round && c.opening===root.opening &&
      c.cue===cue && c.status==='matched_on_beat')));
  };
  const smallAudioMatched = completeType('impact',['acknowledge','pull','release','impact']);
  const jointAudioMatched = completeType('joint_impact',['joint_impact']);
  evidence.beatsWithinLag = {small:smallAudioMatched, joint:jointAudioMatched};
  if (focus) {
    const matched = evidence.cues.filter((c)=>c.cue==='joint_impact' && c.round===focus.round && c.opening===focus.opening);
    const correct = matched.length === 1 && matched[0].frame >= focus.viewFrame && matched[0].frame < focus.returnFrame &&
      matched[0].status === 'matched_on_beat';
    evidence.beatsWithinLag = {small:null, joint:correct}; // small was not in this clip
    evidence.status = correct ? 'focused_joint_audio_matched' : 'focused_joint_audio_unverified';
  } else evidence.status = compareRate ? 'capture_sample_rate_diagnostic' : diagnosticPartial ? 'partial_window_audio_diagnostic' :
    smallAudioMatched && jointAudioMatched ? 'both_audio_beats_matched' : 'audio_beats_incomplete';
} catch(error) { evidence.reason=error.message; }
console.log(JSON.stringify(evidence, null, 2));
process.exitCode = ['both_audio_beats_matched','focused_joint_audio_matched'].includes(evidence.status) ? 0 : 1;
