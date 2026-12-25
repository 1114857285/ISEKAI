import { readFileSync } from 'node:fs';
import { join } from 'node:path';

// Called after the ordinary arena test and its continuous-source check.
// Compare independent submitted render rows, not a precomputed pair summary.
const [session] = process.argv.slice(2);
if (!session) throw new Error('Usage: review-in-world-paired-take.mjs <arena session>');
const log = readFileSync(join(session, 'stdout.log'), 'utf8');
const events = [...log.matchAll(/^\[NiaFollowup\] stage=(performance_start|performance_return) round=(\d+)\b.*?\bopeningSerial=(\d+)/gm)];
const groups = new Map();
const source = /^\[PairedTakeTrack\] frame=(\d+) round=(\d+) visit=(\d+) opening=(\d+) take=([a-z_0-9]+) seconds=([0-9.]+) actor=(\d+:\d+) role=(lead|partner) clip=([a-zA-Z0-9_-]+)$/gm;
let rows = 0;
for (const row of log.replaceAll('\r','').matchAll(source)) {
    const [, frame, round, visit, opening, take, seconds, actor, role, clip] = row;
    const key = [frame, round, visit, opening, take, seconds].join('/');
    if (!groups.has(key)) groups.set(key, { frame, round, visit, opening, take, seconds, roles: {} });
    const roles = groups.get(key).roles;
    if (roles[role] && (roles[role].actor !== actor || roles[role].clip !== clip)) {
        throw new Error(`Different actor tracks submitted for the same frame and role: ${key}/${role}`);
    }
    roles[role] = { actor, clip };
    ++rows;
}
const overlap = [...groups.values()].filter(({ round, opening, roles }) => {
    if (!roles.lead || !roles.partner || roles.lead.actor === roles.partner.actor) return false;
    return events.some(([, stage, r, o]) => stage === 'performance_start' && r === round && o === opening) &&
           events.some(([, stage, r, o]) => stage === 'performance_return' && r === round && o === opening);
});
console.log(JSON.stringify({ status: overlap.length ? 'coauthored_tracks_evaluated_in_same_render_frame' : 'same_frame_overlap_not_proven',
    sourceRows: rows, matchingFrames: overlap.length, first: overlap[0] ?? null, last: overlap.at(-1) ?? null,
    scope: 'two authored tracks evaluated in the same accepted take and render frame, not a visibility, damage or artistic verdict' }, null, 2));
if (!overlap.length) process.exitCode = 1;
