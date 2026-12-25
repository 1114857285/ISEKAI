import { readFileSync, realpathSync } from "node:fs";
import { isAbsolute, join, relative, sep } from "node:path";
import { createHash } from "node:crypto";

const hash = bytes => createHash("sha256").update(bytes).digest("hex");
const text = bytes => bytes.toString("utf8").replace(/^\uFEFF/, "");

// Accept only a closed, ordinary human archive. A diagnostic replay or a
// copied snapshot from a second run must not stand in for same-process play.
export function openCloudbreakManualArchive(input, { expectedBuild, includeSnapshots = false } = {}) {
    const folder = realpathSync(input);
    const launch = JSON.parse(text(readFileSync(join(folder, "launch.json"))));
    if (launch.mode !== "ordinary_human_play_with_native_archive" || launch.ordinaryPresentation !== true ||
        launch.campaignSavingEnabled !== false || launch.bridgeEnabled !== false ||
        !/^[\da-f]{64}$/i.test(launch.executableSha256 ?? "") || !Number.isSafeInteger(launch.pid) || launch.pid <= 0) {
        throw new Error("Not a bound, no-write ordinary manual archive.");
    }
    if (expectedBuild && launch.executableSha256.toLowerCase() !== expectedBuild.toLowerCase()) {
        throw new Error("Manual archive is not from the requested build.");
    }
    try {
        process.kill(launch.pid, 0);
        throw new Error("The launch PID is still present; inspect only after the owner closes it.");
    } catch (e) {
        if (e.code !== "ESRCH") throw e;
    }
    const boundPath = (leaf, declared) => {
        const path = realpathSync(join(folder, leaf));
        const within = relative(folder, path);
        if (!within || within === ".." || within.startsWith(`..${sep}`) || isAbsolute(within) || path !== realpathSync(declared)) {
            throw new Error(`Evidence path does not match the launch archive: ${leaf}`);
        }
        return path;
    };
    const log = readFileSync(boundPath("stdout.log", launch.stdout));
    const info = { pid:launch.pid, startedUtc:launch.startedUtc, executableSha256:launch.executableSha256, stdoutSha256:hash(log) };
    if (!includeSnapshots) return { info, log:text(log) };
    return { info, log:text(log), snapshotPath:boundPath("runtime/snapshots.jsonl", launch.snapshotArchive) };
}
