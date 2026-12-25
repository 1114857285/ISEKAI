# AI Native Consumer Rules

These rules are publisher-owned requirements for every repository consuming the
AI Native SDK. The repository root `AGENTS.md` must retain the managed pointer to
this document. Project-local instructions may specialize game content and engine
bindings, but they may not weaken these rules.

## Highest repository execution priority: complete feature delivery

When implementing an authorized feature, deliver the complete ordinary-user
workflow, including entry, shared implementation, installed consumer binding,
observable progress/failure/cancellation and proportionate verification. An
internal helper, passing static check, document, or commit is a checkpoint, not
completion. Continue meaningful in-scope work within the same turn. A vague
"continue" or inserted request does not erase unfinished goals: retain one
durable delivery ledger and resume it. End only after the feature exit, an
explicit user stop/change, or an exhausted real authority/external-state/user
choice blocker. Never inflate scope or weaken safety to manufacture completion.

## Developer-visible execution (mandatory)

Runtime and diagnostic tests must be developer-visible. This includes isolated
native physics/controller tests, construction, rendering, VFX, regressions and
playtests, not only formal showcases. A diagnostic label, faster execution or
an absent developer does not authorize silent/headless testing.

Before execution, announce the exact test and observation entry. Verify a live,
visible window bound to the current Run/Session and its real geometry/actors;
show the current case, progress, waits and failures throughout execution.
An unrelated game window, stale screenshot, placeholder wireframe, post-hoc
replay or numeric console is not a live visualization of a spatial test.
If observation disappears or freezes, stop subsequent test actions, preserve
the failure and restore observability. Keep construction in its independent
Host; visibility never permits bypassing the L0/Actor authorization gate.

A headless exception requires a specific technical reason, an explanation of
why a visible alternative cannot be used, exact command/case scope and expiry,
and a visible follow-up plan. Disclose and record these before execution and
obtain explicit developer approval or a previously approved bounded scope.
An agent cannot self-approve, retroactively justify, or grant a permanent
exception. CI/unattended runs need the same scoped exception authorization.
Exception evidence remains diagnostic, never automatic visual/playtest proof.

Documentation, syntax/contract/installation checks and compilation may show
live progress in a visible terminal because they do not simulate a scene.
They must explicitly state that no runtime/physics scenario is executing.
Do not relabel a native controller simulation as a static check.
Static editing/research does not require an engine window or a separate agent
thread. Open the matching visible Host when Runtime work starts; clean up and
close the task-owned Host when returning to static work, unless the developer
explicitly requests keeping it for observation or recording.

These defaults and exception boundaries are publisher-owned, installed in the
root managed rules and hash checked. Consumers may configure their observation
window/layout, not disable this requirement or bypass it via legacy scripts.
A policy/install check is not a per-run window attestation: an entry without a
working observation path must remain blocked unless a valid exception applies.

## Required workflow

### Static multi-level Worker binding (Canary 0.10.119)

The typed `ai.native.height_gameplay_handoff.v1` lane accepts only a cleaned,
isolated Construction Host and exact native geometry/Calibration bindings.
`pending_worker_physics` permits loading a visible isolated Test World, NOT
automatic movement. The publisher height kernel must match every reloaded part
and Collider, then execute every whole-building world probe in that process.
Only its fresh `heightNavigation.ready` result admits graph-bound known-target
movement. Do not relabel structural evidence as the legacy planar gate `passed`.
Endpoint completion requires actual height, grounding and support identity;
intermediate step tolerance cannot weaken final arrival. This bounded static
stair route does not attest general Actor intelligence or dynamic elevators.

### Human exploration versus formal evaluation (2026-09-20)

Multi-level RoomSketch v0.5 uses the same import and manual panel lane. Preserve
levels, room/door/stair identities and accepted slab openings; missing native
compiler/binding is an error, never a flat-map fallback. A layered manual worker
must accept `-LayeredExplorationRequired` and the publisher `manualStart` support
binding. Select actual ground in the authored start room and level, not the first
floor in a list. Fresh geometry restoration, calibration and native grounding
remain required; historical AI approval and height-route graph readiness are not
human-exploration prerequisites. No automatic movement is issued in this lane.

An explicit developer request to enter a draft for manual inspection uses the
publisher's `Start-AiNativePanelJob -Mode manual_play` exploration lane. It
constructs the current Plan in a visible independent Host, reads back actual
geometry, cleans that Host, and hands the geometry to the isolated Test World.
It does not require historical topology reports, executable hashes or AI route
success. Current-operation identity checks prevent a Plan changing midway;
these are not a prerequisite for the map to have passed AI evaluation.

No automatic movement/evaluation is allowed in this lane. Results retain
`unverified_preview`, `actorPlaytestAuthorized=false`, and no formal acceptance
claim. Native isolation, current calibrated spawn, save safety, unique session
ownership and cleanup still apply. Malformed/unloadable construction remains
an explicit error, never a silent fallback to an older map. This human-only
exploration exception supersedes the references to human playtest gates below;
all automatic Player Move, Actor, scoring and formal acceptance gates remain.

Construction launch/stop bindings accept an explicit unique SessionPath and
retain PID plus creation time. Never adopt, clear or kill another operation via
a global current-session file. UI waiting/stopping/closing are real lifecycle
states and must be tested by executing callbacks, not source-string searches.

Sketch-derived formal layout-position claims require the publisher's current
source-bound sketch fidelity report: original sketch revision/content, Plan
and fresh DraftInspect Session must agree. SDK panel jobs run this check
automatically; custom callers must invoke the same checker, not copy it.
Missing source/dependency, stale binding or geometry drift is unverified/failed,
never an implicit pass. This compares room centers and door tangent positions
only, not complete shape, physics or experience. It must not block explicit
human exploration. See `docs/ROOM_SKETCH_FIDELITY_V1_CN.md` for dependencies,
commands and exact limits. Rules alone do not attest runtime enforcement in
custom entry points that have not been integrated.

Structural map iterations prioritize traversable support, enclosure, elevation,
entrances, clearance and sightlines. Do not require or add decorative props to
use structure authoring. Use the published structural knowledge with explicit
plan bindings and preserve its unverified experience limits. Deterministic
batch construction is real execution, not per-part model reasoning. The
presence of Cancel does not attest interruptibility of a synchronous batch;
disclose current limits instead of promising chat-stop propagation or resume.

For an already saved RoomSketch, use the packaged deterministic import/compile/
register entry and standard panel, not an Agent-authored per-map script. See
`docs/ROOM_SKETCH_FAST_BUILD_V1_CN.md`. Do not silently redesign the supplied
layout or expand a structural import into furniture or playability work. The
local fast path makes no LLM calls, but still retains source identity, fresh
native checks and the independent visible Host. Static registration is not
runtime/physics/experience acceptance. Project configuration supplies launch/
stop bindings only; the publisher owns the import and catalog transaction.

1. Use `Tools/Use-AiNativeSdk.ps1` as the only consumer entry for install,
   activation and CI. Consumer wrappers must remain thin and contain no copied
   capability, Profile, validation, MCP or CLI semantics.
2. Select exactly one Profile published in the active immutable package. Do not
   remove its methods, rename them, or advertise project-local replacements.
3. Implement project bindings through the public Adapter `Describe / Invoke /
   Poll / Cancel` surface. Project code owns engine callbacks only; the SDK owns
   capability meaning, access class, evidence semantics and claim boundaries.
4. Run the publisher-owned sequence: governance check, static installation
   check, Release build, live Runtime canary, Runtime attestation, product
   activation. A nonzero exit or missing artifact blocks the capability claim.
5. Keep Production writes disabled by default. Session construction must be
   reversible and leave zero session/transaction residue.
6. Run formal `level_blockout` construction only inside the publisher-owned
   independent Construction Host. The Host must report
   `runtimeRole=independent_construction_host`, `authoredGameLoaded=false`,
   `editorMode=true`, and `playerEntity=0`. An authored gameplay runtime is not
   a valid construction target and must fail closed with
   `construction_host_required`.
7. For every formal `level_blockout`, run the publisher-owned Construction
   Topology Preflight before any Player Move, Actor evaluation, map score or
   human playtest. The plan must name one whole walkable-surface set and an
   explicit `open` or `closed` boundary mode. Closed boundaries must be
   synthesized from the resolved walkable union; project-local world-space
   perimeter endpoints are diagnostic only and cannot satisfy this gate.
8. After visible placement, feed the standard `applyConstructionPlan` result
   to `Test-AiNativeRuntimeConstructionTopology.ps1`. Actual Runtime Transform,
   Collider, seam support rays, bidirectional capsule clearance and boundary
   ray/sweep coverage must all pass. A failed or missing report sets
   `actorPlaytestAuthorized=false` and blocks every higher-level claim.

## Publisher-owned and immutable

Traversal intent is independent of visual color and names. Bind publisher
`support / obstacle / none` to actual Collider behavior and report the live
role match. Part-filtered floor presence is not world clearance; keep the
unfiltered seam, capsule and boundary gates. Never grant step traversal on
height or a support label alone, or remove scenery just to satisfy a center
presence ray.

The installed package, Contract, Profile catalog, required method set,
construction/spatial semantics, knowledge/workflow identities, evidence-layer
semantics, safety defaults, gate scripts and status meanings may only change in
the authoritative foundation through a new immutable version.

At a generated enclosure joint, first-hit ordering may select the adjacent wall.
This is accepted only with fresh binding-filtered evidence of the intended wall
at its expected plane AND an unfiltered native world blocker belonging to a
joined segment of the same declared ring. Its impact must lie on the intended
boundary plane and within both live wall bounds. Filtered presence is never
escape proof; unrelated props/walls, missing walls, stale bindings, initial
penetration and absent hits cannot use this rule. Capsule sweep positions are
centers at impact, not ray contact points. The publisher owns this distinction.

Whole-map topology semantics are also publisher-owned. A consumer may bind its
engine physics and supply calibration, but it may not omit floors, invent a
second weaker topology contract, widen gap/step tolerances beyond calibration,
or replace union-derived boundary evidence with a local wall-count script.

Construction Host identity and the ordering between independent construction
and gameplay testing are publisher-owned. A consumer may choose how its engine
starts the Host and how it later starts a gameplay test worker, but it may not
merge those roles, bypass the handshake, or treat a game window as an editor.
The gameplay worker canary must explicitly declare `-GameplayOnly` and consume
the exact Host report with `-ConstructionHostReportPath`. Its final attestation
must retain the Host report path, SHA-256 and delegated method evidence; merely
skipping construction without that evidence is nonconformant.

## Consumer-owned and configurable

The consumer may configure its project identity, selected published Profile,
project file/import paths, adapter implementation names, engine service
bindings, physical/camera calibration, build/canary paths, report paths, game
content and visual style. Every configuration change requires fresh activation.

## Forbidden downgrade patterns

- Do not mark placeholder, mock, report-only or file-only behavior as Ready.
- Do not omit a required capability because the project does not yet implement
  it. Keep it unbound and let CI report the exact missing method, or select a
  smaller official Profile and reduce the product claim explicitly.
- Do not edit package files, the managed root-rule block, Build Guard, lock, or
  attestation to make a failing project appear conformant.
- Do not let MCP, CLI, scripts or an AI agent reinterpret Adapter behavior.
- Do not treat a successful scaffold, static check or build as Runtime proof.
- Do not treat local pairwise relation counts, collider counts, screenshots or
  hand-authored boundary endpoints as proof that the whole map is connected or
  enclosed.
- Do not launch Actor/player testing when `actorPlaytestAuthorized` is false or
  when the current Runtime topology report is missing/stale.

## Blank project rule

Installed authoring recipes must be invoked through `Tools/Use-AiNativeSdk.ps1`
(`DescribeAuthoring` / `CompileAssembly`); their limits and configurable fields
are documented in `docs/ASSEMBLY_AUTHORING_CN.md`. Do not copy generators,
replace pinned catalogs, inject final world transforms, or reinterpret
`compiled_pending_runtime` as a passed topology gate or product activation.
The authoring call checks package/lock identity and publisher governance;
consumers must preserve its nonzero exit code and structured failure.

Bootstrap may install the complete SDK substrate and generate every integration
scaffold without manual copying. Engine-native observation, physics, rendering,
Editor and player control still require real project callbacks. Until a Release
Runtime exercises every selected Profile method, the only honest state is
`ready_for_binding`; automatic fallback to fake data is prohibited.
