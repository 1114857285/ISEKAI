// Offline only: consumes a closed StartGame.cmd observe run, never controls it.
import { createReadStream } from "node:fs";
import { createHash } from "node:crypto";
import { createInterface } from "node:readline";
import { openCloudbreakManualArchive } from "./CloudbreakManualArchive.mjs";
import { finishVisitAudit, observeVisitFrame, readVisitLog } from "./CloudbreakManualLifecycle.mjs";

const [input, expectedBuild] = process.argv.slice(2);
if (!input || (expectedBuild && !/^[\da-f]{64}$/i.test(expectedBuild))) {
    throw new Error("Usage: node Measure-CloudbreakManualLifecycle.mjs <closed manual archive> [expected SHA-256]");
}
const { info, log, snapshotPath } = openCloudbreakManualArchive(input, { expectedBuild, includeSnapshots:true });
const parsed = readVisitLog(log);
const sha = createHash("sha256");
const inputFile = createReadStream(snapshotPath);
inputFile.on("data", chunk => sha.update(chunk));
let session = null, lastFrame = -1, sampleCount = 0;
for await (const line of createInterface({ input:inputFile, crlfDelay:Infinity })) {
    if (!line.trim()) continue;
    const row = JSON.parse(line.replace(/^\uFEFF/, ""));
    session ??= row.sessionId;
    if (row.type !== "snapshot" || !Number.isSafeInteger(session) || session <= 0 || row.sessionId !== session ||
        !Number.isSafeInteger(row.frameId) || row.frameId <= lastFrame) {
        throw new Error(`Non-fresh frame or crossed runtime session at row ${sampleCount + 1}.`);
    }
    lastFrame = row.frameId;
    ++sampleCount;
    observeVisitFrame(parsed, row);
}
if (!sampleCount) throw new Error("No native snapshots in the bound manual archive.");
const report = finishVisitAudit(parsed);
console.log(JSON.stringify({ ...info, snapshotsSha256:sha.digest("hex"), session, sampleCount, ...report }, null, 2));
if (report.status === "inconsistent_archive") process.exitCode = 1;
