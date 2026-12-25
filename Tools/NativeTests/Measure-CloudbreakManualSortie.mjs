// Read a closed StartGame.cmd observe archive. No input, capture or game launch.
import { readSortieCohorts } from "./CloudbreakSortieCohorts.mjs";
import { openCloudbreakManualArchive } from "./CloudbreakManualArchive.mjs";

const [input, visit] = process.argv.slice(2);
if (!input || !/^[1-9]\d*$/.test(visit ?? "")) throw new Error("Usage: node Measure-CloudbreakManualSortie.mjs <closed manual observation folder> <visitId>");
const { info, log } = openCloudbreakManualArchive(input);
const kickoff = [...log.matchAll(/^\[CloudbreakVisit\] fighting=(\d+) step=(\d+) attack=144 defense=96\b/gm)]
    .filter(m => m[1] === visit);
if (kickoff.length !== 1) throw new Error("No unique ordinary 144/96 engagement for that visit.");
const cohorts = readSortieCohorts(log, visit);
const status = cohorts.some(c => c.sameOpeningWitnesses.length) ? "same_opening_sortie_chain_observed" :
    cohorts.some(c => c.reroutedWitnesses.length) ? "rerouted_sortie_chain_observed" :
    cohorts.some(c => c.intactWitnesses.length) ? "individual_sortie_chain_observed" :
    cohorts.length ? "partial_or_inconsistent_trace" : "no_sortie_cohort_trace";
console.log(JSON.stringify({ status, ...info, visit, engagementStep:+kickoff[0][2], cohorts }, null, 2));
