// AI_NAV_PHYSICS_GPU_RIGID
// GPU rigid-body solver for released debris: Augmented Vertex Block Descent
// (Giles, Diaz, Yuksel, SIGGRAPH 2025). Equations and constants follow the
// MIT reference avbd-demo3d (Copyright (c) 2025 Chris Giles): per-body 6-DOF
// Newton step, contact C = C0(1-alpha) + J_A dq_A + J_B dq_B, compressive
// normal, friction cone, dual update lambda <- F, penalty ramp k += beta|C|,
// warm start lambda <- alpha*gamma*lambda, k <- gamma*k, box-box SAT with
// reference-face clipping. Parallel: speculative graph colouring per step.
// Design and parity list: Docs/IsekaiSandbox/CrownCity/GPU_RIGID_CN.md.
//
// Units: metres, tonnes, seconds (kN). Same as the Fracture world.

#define THREADS 64
// AI_NAV_PHYSICS_GPU_PAIR_LIST. An executable that says PAIR_PAGE has room for
// the list of pairs at the end of gridHead; an older one says EVENT_PAGE.
// One that says GRIP_PAGE keeps the kind of the surface in the lowest two bits
// of the ground's heights (AI_NAV_CROWN_ELEMENTS); before that they are just bits.
// One that says REST_PAGE understands events that are not impacts but what
// rests on what (AI_NAV_FRACTURE_REST).
// One that says FLOAT_PAGE has room behind the loads for the water that each
// body is in (AI_NAV_PHYSICS_AFLOAT).
// Those that say it with a 6 have room for six levels of the grid and not four
// (GRID_LEVELS): a mountain of 24 m stones is wider than the old top level.
#ifdef RIGID_LANES6_PAGE
#define RIGID_LANES RIGID_LANES6_PAGE
#define RIGID_SIX_LEVELS
#endif
#ifdef RIGID_AUDIT6_PAGE
#define RIGID_AUDIT RIGID_AUDIT6_PAGE
#define RIGID_SIX_LEVELS
#endif
#ifdef RIGID_REST6_PAGE
#define RIGID_REST_PAGE RIGID_REST6_PAGE
#define RIGID_SIX_LEVELS
#endif
#ifdef RIGID_LANES
#define RIGID_FLOAT_PAGE RIGID_LANES
#endif
#ifdef RIGID_FLOAT6_PAGE
#define RIGID_FLOAT_PAGE RIGID_FLOAT6_PAGE
#define RIGID_SIX_LEVELS
#endif
#ifdef RIGID_FLOAT_PAGE
#define RIGID_REST_PAGE RIGID_FLOAT_PAGE
#define RIGID_FLOATS
#define RIGID_SLICE          // AI_NAV_FRACTURE_SLICE
#endif
#ifdef RIGID_REST_PAGE
#define RIGID_GRIP_PAGE RIGID_REST_PAGE
#define RIGID_REST_LOADS
#endif
#ifdef RIGID_GRIP_PAGE
#define RIGID_PAIR_PAGE RIGID_GRIP_PAGE
#define RIGID_GROUND_GRIP
#endif
#ifdef RIGID_AUDIT
#define RIGID_GROUND_GRIP
#endif
#ifdef RIGID_PAIR_PAGE
#define RIGID_EVENT_PAGE RIGID_PAIR_PAGE
#define RIGID_PAIR_LIST
#endif
#ifdef RIGID_AUDIT
#define RIGID_PAIR_LIST
#define RIGID_EVENT_PAGE RIGID_AUDIT
#define STAT_AUDIT (COLOR_META + 100u)
// Replay only. Biggest measurement in the high 15 bits, then body
// slot for --watch. 131072 slots and centimetres up to 327.67 m.
uint auditKey(uint v, uint i) { return (min(v,32767u)<<17u) | min(i,131071u); }
#endif
#define PAIRS_PER_BODY 32      // owned contacts, one slot reserved for terrain
#define CONTACTS_PER_PAIR 8      // per body pair, gathered over all sub-box pairs (compound bodies)
#define BOX_CONTACTS 4           // per sub-box pair
#define INLINE_EDGES 16u
#define MAX_COLORS 24
#define COLOR_ROUNDS 12
#define BUCKETS 262144u
#define EMPTY 0xffffffffu
#define GROUND 0xfffffffeu
#define UNCOLORED 0xffffffffu

cbuffer Params : register(b0) {
    uint bodyCount; uint colorLimit; float h; float gravity; // gravity is negative y; colorLimit <= MAX_COLORS
    float alpha; float gamma; float betaLin; float kMin;    // betaLin / kMin scale with effective mass
    float kMax; float slop; float speculative; float angularDamping;
    float cellSize; float stickThreshold; uint debugFlags; uint contactCapacity;  // debugFlags: 1 no box-box, 2 no warm start, 4 no edge case
    float sleepTime; float sleepSpeed; float wakeSpeed; float kStart; // AI_NAV_PHYSICS_GPU_SLEEP; kStart x meff/h^2 for new contacts
    uint packing;   // AI_NAV_PHYSICS_GPU_PACK: 1 = rest packing on (FractureDynamics: 760 or more moving bodies)
};
cbuffer ColorPass : register(b1) { uint activeColor; uint stepIndex; uint slotCapacity; uint primalGroups; };   // primalGroups: Primal's grid (0 = one group per 8 slots)   // stepIndex: solver step count (force fields)

struct Body {
    float4 x;        // position, w = mass (0 = static)
    float4 q;        // orientation (x y z w)
    float4 v;        // linear velocity, w = friction
    float4 w;        // angular velocity, w = time at rest (asleep once >= sleepTime)
    float4 x0;       // position at step start
    float4 q0;       // orientation at step start
    float4 y;        // inertial target position
    float4 qy;       // inertial target orientation
    float4 half;     // collision half extents, w = bounding radius
    float4 inertia;  // body-frame principal inertia, w = accel weight (adaptive warm start)
    float4 rest;     // sleep reference position (AI_NAV_PHYSICS_GPU_SLEEP)
    float4 restQ;    // sleep reference orientation
    // AI_NAV_PHYSICS_GPU_COMPOUND. A body is one or more shapes in its own
    // frame (origin = centre of mass). x = first shape, y = shape count
    // (0 = free slot, AI_NAV_PHYSICS_GPU_EDITS), z = flags (FLAG_*), w = generation.
    uint4 shape;
    float4 inertiaOff;  // off-diagonal body-frame inertia: xy, xz, yz
};
struct Pair {
    uint b; uint count; uint start;   // contacts[start, start+count) in the step's contact pool
    uint slide;                        // friction scale (float bits) for sliding stone, see Narrow
};
struct Contact {
    float4 rA;       // anchor on A, A-local; w = asfloat(feature key)
    float4 rB;       // anchor on B, B-local (world for ground); w = stick (0/1)
    float4 C0;       // constraint value at step start
    float4 lambda;
    float4 k;        // penalty stiffness per row
    float4 n;        // contact normal, from B toward A (each contact has its own: compound bodies)
};

RWStructuredBuffer<Body> bodies : register(u0);
// Root UAVs cost 2 of the 64 root-signature DWORDs each, so buffers indexed
// by body share one where they can (slotCapacity = body buffer capacity):
// gridHead: [0, 2 BUCKETS) bucket heads (all, awake), then the two next-links.
RWStructuredBuffer<uint> gridHead : register(u1);
RWStructuredBuffer<Pair> pairs : register(u2);
RWStructuredBuffer<Contact> contacts : register(u3);
RWStructuredBuffer<Pair> pairsPrev : register(u4);
RWStructuredBuffer<Contact> contactsPrev : register(u5);
// Load counts, push-out, pair counts, then scratch used first by
// external forces and later by constraint assembly (never concurrently).
RWStructuredBuffer<uint> incoming : register(u6);
// colorData: [0, cap) colour, [cap, 2 cap) tentative colour, [2 cap, 3 cap) bodies by colour.
RWStructuredBuffer<uint> colorData : register(u7);
// AI_NAV_PHYSICS_GPU_GRID. A hierarchical grid: level L has cells of
// cellSize * 3^L and holds the bodies whose bounding radius fits half a cell,
// each in one cell (the game's debris runs from 0.2 m to 90 m, and the city's
// static parts reach 100 m). heads: [(2 L + awake) BUCKETS, ...), then the
// per-body next links (a body lives in one level): all, then awake.
#ifdef RIGID_SIX_LEVELS
#define GRID_LEVELS 6u
#else
#define GRID_LEVELS 4u
#endif
#define HUGE_LEVEL GRID_LEVELS   // beyond the top level: the large list
// AI_NAV_PHYSICS_GPU_RIGID. The grid is a counting sort, rebuilt each step:
// Insert counts each (level, grid, bucket) and keeps each body's index in its
// cell; GridScanBlocks / GridScanPartials turn the counts into starts;
// GridScatter writes the body and its centre + reach (radius plus this step's
// travel) contiguously. FindPairs then reads a cell as one run instead of
// chasing a list, one dependent load per candidate.
#define GRID_CELLS (2u * BUCKETS * GRID_LEVELS)   // counts, one per (level, grid, bucket)
#define GRID_START GRID_CELLS                      // start within its block of 1024 cells
#define GRID_BLOCKS (GRID_CELLS / 1024u)
#define GRID_PARTIAL (2u * GRID_CELLS)             // start of each block
#define GRID_BODY (GRID_PARTIAL + GRID_BLOCKS)     // per body: key and index in cell, all grid then awake grid
#define GRID_ID (GRID_BODY + 4u * slotCapacity)    // sorted bodies (at most two entries per body)
#define GRID_REC (GRID_ID + 2u * slotCapacity)     // sorted centre and reach, four per entry
#ifdef RIGID_PAIR_LIST
// Every pair of this step, one word each: those between two bodies, then in a
// space of their own those with the ground (one for each body at most). Each
// owner used to take 32 lanes, one for each slot it might have used, and had
// work for two or three of them: 27 000 waves ran for 60 000 pairs. Now
// neighbours in a wave all have a pair, and all of the same kind.
#define PAIR_ITEMS (GRID_REC + 8u * slotCapacity)  // two counts, 64 words apart from the items
#define PAIR_MAX (8u * slotCapacity)
#define PAIR_GROUND (PAIR_ITEMS + 64u + PAIR_MAX)
#define PAIR_KEPT (PAIR_GROUND + slotCapacity)     // those that Sift kept: one box each from the front, the others from the back
#define PAIR_LANES 4u                              // lanes started for each body of the stride
#endif
#define INCOMING_COUNT 0u
// After the counts: per body, the position-only push-out of this step (3 ints, 1e-5 m).
#define INCOMING_PUSH slotCapacity
#define PUSH_UNIT 1e-5f
// Then per body the number of pairs FindPairs wrote this step (including the
// ground). Only those slots and one EMPTY terminator are written: the rest of
// the 32 slots is left from older steps, so slot readers check this count.
#define INCOMING_PAIRS (slotCapacity * 4u)
#define EDGE_SCRATCH (slotCapacity * 5u)
uint pairCount(uint i) { return min(incoming[INCOMING_PAIRS + i], (uint)PAIRS_PER_BODY); }
#define TENTATIVE slotCapacity
#define COLOR_LIST (2u * slotCapacity)
#define WEIGHT (3u * slotCapacity)   // contacts and connectors of a body this step (RIGID_PAIR_LIST)
// Root UAVs cost 2 of the 64 root-signature DWORDs each: small buffers share one.
// stats[0,16) statistics (see the list below), stats[16 + k] colour metadata:
// [0,32) counts, [32,64) offsets, [64,96) cursors.
RWStructuredBuffer<uint> stats : register(u8);
#define COLOR_META 16u
// AI_NAV_PHYSICS_GPU_SPARSE. Reuse the insert indices after GridScatter.
// Neither the sorted cell contents (GRID_ID) nor last step's pairs move.
// Two counters occupy unused words after the 32 per-colour cursors.
#define PAIR_OWNERS (COLOR_META + 97u)
#define AWAKE_SLOTS (COLOR_META + 98u)
#define SOLVE_SLOTS (COLOR_META + 99u)
#define SOLVE_LIST (GRID_BODY + 2u * slotCapacity)
#define PAIR_LIST GRID_BODY
#define AWAKE_LIST (GRID_BODY + slotCapacity)
// Until Primal, activeColor is the stride, in bodies. It is only a hint
// about how many lanes to start, never a limit on contact count.
uint workStride() { return activeColor != 0u ? activeColor : max(1u,bodyCount); }
// AI_NAV_PHYSICS_GPU_ACTORS. Bodies wider than a grid cell (a giant's bones,
// big fragments) cannot be found through the 3 x 3 x 3 cells around their
// neighbours. They skip the grid and go in this list; every owner tests them
// directly. stats[LARGE_BASE] = count, then up to LARGE_MAX slots.
#define LARGE_BASE (COLOR_META + 128u)
#define LARGE_MAX 1024u
// Diagnostics (debugFlags 256, set by the kernel profiler): contacts per solved
// body in log2 bins, and the largest per colour (this step).
#define STAT_HIST (LARGE_BASE + 1u + LARGE_MAX)
#define STAT_HIST_BINS 16u
#define STAT_COLOR_MAX (STAT_HIST + STAT_HIST_BINS)
// Largest reach (radius plus this step's travel) per (level, grid), from Insert:
// FindPairs skips a neighbour cell farther than its own reach plus this.
#define STAT_REACH (STAT_COLOR_MAX + MAX_COLORS)
// Diagnostics (debugFlags 256): FindPairs candidates scanned, the most by one
// owner, candidates in range, owners that searched the full grid.
#define STAT_SCAN (STAT_REACH + 2u * GRID_LEVELS)
// AI_NAV_PHYSICS_GPU_TRACE. Fracture::Dynamics::Trace on the GPU: up to
// TRACE_MAX queries per frame, TRACE_STRIDE uints each: [0..2] from, [3] minimum
// mass, [4..6] unit direction, [7] length, [8..10] box half extents (0 = ray),
// [12] closest fraction (bits), [13] its body (lowest slot on a tie),
// [14] hit body (EMPTY = none), [15] distance, [16..18] normal.
#define STAT_TRACE (STAT_SCAN + 4u)
#define TRACE_MAX 64u
#define TRACE_STRIDE 20u
#ifdef RIGID_AUDIT
#define STAT_SOLVED (STAT_TRACE + TRACE_MAX * TRACE_STRIDE)
#endif
// AI_NAV_PHYSICS_GPU_LANES (profiler build only). How well a pass fills its
// threads: each says how many units of work it did, and the wave took as long
// as its busiest. Per pass: the work, the busiest times the lanes, the calls,
// and what came of it (pairs that touch, of pairs looked at).
#define STAT_BUSY (STAT_TRACE + TRACE_MAX * TRACE_STRIDE + 32u)
#define BUSY_PASSES 16u
// AI_NAV_PHYSICS_GPU_BINS. The bodies of a colour lie in its list by how much
// there is to do for each, the heaviest first. Half of them have four contacts
// or less: given eight threads apiece, seven of eight had nothing to do.
// Bin 0, over 32, has a whole group for each body, 1 and 2 (over 8) have eight
// threads, the others one.
// BINS words a list: how many (then where the next goes), then where each bin
// starts, then the groups that the list takes (read back, sizes the dispatch).
#define BINS 8u
#define BIN_LISTS 32u
#define BIN_COUNT (STAT_BUSY + 4u * BUSY_PASSES)
#define BIN_START (BIN_COUNT + BINS * BIN_LISTS)
#define BIN_GROUPS (BIN_START + BINS * BIN_LISTS)
#define BIN_SHARED 1u
#define BIN_ALONE 3u
// Read back with the groups, to size the next dispatches: pairs of two bodies,
// with the ground, kept by Sift (one box each, then the others), awake bodies.
#define BACK_PAIRS (BIN_GROUPS + 24u)
uint weightBin(uint w) { return w > 32u ? 0u : w > 16u ? 1u : w > 8u ? 2u : w > 4u ? 3u : w > 2u ? 4u : 5u; }
// The later colours share one list and one dispatch (mergeColorsFrom).
uint listOf(uint colour) { const uint tail = debugFlags >> 24u; return tail != 0u ? min(colour, tail) : colour; }
#ifdef RIGID_LANES
static uint units = 0u, useful = 0u, asked = 0u;
void busy(uint pass) {
    const uint most = WaveActiveMax(units), all = WaveActiveSum(units), good = WaveActiveSum(useful), of = WaveActiveSum(asked);
    if (WaveIsFirstLane()) {
        InterlockedAdd(stats[STAT_BUSY + 4u * pass], all);
        InterlockedAdd(stats[STAT_BUSY + 4u * pass + 1u], most * WaveGetLaneCount());
        InterlockedAdd(stats[STAT_BUSY + 4u * pass + 2u], good);
        InterlockedAdd(stats[STAT_BUSY + 4u * pass + 3u], of);
    }
    units = useful = asked = 0u;
}
#define WORK(n) units += (n)
#define ASKED(n) asked += (n)
#define USEFUL(n) useful += (n)
#define BUSY(pass) busy(pass)
#else
#define WORK(n)
#define ASKED(n)
#define USEFUL(n)
#define BUSY(pass)
#endif
#ifdef RIGID_SIX_LEVELS
float levelCell(uint L) { return cellSize * (L < 3u ? (L == 0u ? 1.f : (L == 1u ? 3.f : 9.f)) : (L == 3u ? 27.f : (L == 4u ? 81.f : 243.f))); }
#else
float levelCell(uint L) { return cellSize * (L == 0u ? 1.f : (L == 1u ? 3.f : (L == 2u ? 9.f : 27.f))); }
#endif
uint gridLevel(Body b) {
    uint L = 0;
    [unroll] for (uint k = 0; k < GRID_LEVELS; ++k) if (b.half.w > 0.5f * levelCell(k)) L = k + 1u;
    return L;
}
bool large(Body b) { return gridLevel(b) == HUGE_LEVEL; }
uint cellKey(uint L, uint grid, uint bucket) { return (2u * L + grid) * BUCKETS + bucket; }
uint cellStart(uint key) { return gridHead[GRID_START + key] + gridHead[GRID_PARTIAL + (key >> 10)]; }
// Shapes: shapes[2s] = centre in body frame (xyz), w = type (SHAPE_*);
// shapes[2s+1] = box half extents, or capsule (radius, half segment length, 0):
// a capsule's segment runs along the body's own y axis through the centre.
RWStructuredBuffer<float4> shapes : register(u9);
#define SHAPE_BOX 0.f
#define SHAPE_CAPSULE 1.f
float shapeReach(float4 hs, float type) { return type == SHAPE_CAPSULE ? hs.x + hs.y : length(hs.xyz); }
// AI_NAV_PHYSICS_GPU_TERRAIN. Ground heightfield, the same samples Jolt gets
// from Fracture::Dynamics::Terrain. terrain[0..15] is a header:
// 0-2 lower corner, 3 pitch, 4 nx (uint), 5 nz (uint), 6 enabled (uint),
// 8-11 wake rect (min x, min z, max x, max z, world), 12 wake request (uint),
// 13 edit serial (uint; 0 = wake the whole rect). After the heights come the
// per-sample stamps: the serial of the last edit that changed each sample.
// Heights follow from TERRAIN_HEADER, row-major in z. Disabled = plane y = 0.
RWStructuredBuffer<float> terrain : register(u10);
// AI_NAV_PHYSICS_GPU_EDITS. Add / erase records applied between steps.
struct Edit {
    uint4 op;    // x = slot, y = 1 add / 2 erase, z = first staged shape of an add, w = parent slot + 1 (RebaseAdds)
    Body body;   // the new body for an add
};
RWStructuredBuffer<Edit> edits : register(u11);
// Shapes of the adds, packed in record order; each add copies its own.
RWStructuredBuffer<float4> editShapes : register(u12);
// AI_NAV_PHYSICS_GPU_FORCES. forces[0] header: x = load records in use, y = field count.
// forces[1, 1 + 4 * MAX_FIELDS) force fields (4 float4 each), then load records (6 float4 each):
//   r0 = (slot, flags, generation, -)   flags: 1 active, 2 point still in world space
//   r1 = (force kN, remaining s)  r2 = (point / local offset, delay s)  r3 = (ramp s, -, -, -)
//   r4 = impulse this step (scratch), r5 = arm from the centre of mass (scratch)
RWStructuredBuffer<float4> forces : register(u13);
#define MAX_FIELDS 32u
#define LOAD_BASE (1u + 4u * MAX_FIELDS)
#define LOADS_PER_BODY 32u   // per-step list per body, in incoming / incomingCount (free before Predict)
// AI_NAV_PHYSICS_GPU_EVENTS. Impacts for fracture, audio and effects, kept
// on the GPU (no per-contact CPU work). Same filter as FractureDynamics'
// contact listener: closing speed >= 1 m/s at the fastest contact point, and
// the gap closes within this step. Impulse = closing speed / normal
// compliance (restitution 0, rotation included), the single-point form of
// Jolt's EstimateCollisionResponse. One event per body pair per step.
struct Event {
    uint4 ab;      // x = body a (owner slot), y = body b (slot, or GROUND), z = step index, w = 1: rests on it
    float4 where;  // contact point, w = closing speed (m/s)
    float4 normal; // from a toward b, w = impulse (kN s = t m/s)
};
RWStructuredBuffer<Event> events : register(u14);
// impact[0] event count, [1] events dropped (full), [2] dirty bodies, [3] event capacity;
// [4 + i] strongest impulse on body i since the last reset (float bits);
// [4 + slotCapacity + k] dirty list: bodies hit since the last reset, each once.
RWStructuredBuffer<uint> impact : register(u15);
#ifdef RIGID_EVENT_PAGE
// Two aligned uint64 predicates after the dirty list. The ticket for
// an event is unique, so only one invocation writes each low word.
#define EVENT_PREDICATES (4u + 2u * slotCapacity)
#endif
#define EVENT_SPEED 1.f
#define MAX_LINEAR_SPEED 500.f
// A constraint may not change the relative velocity of its two bodies by more
// than this within one step: |F| <= m_eff * CONSTRAINT_SPEED / h. Two hard
// constraints that fight (a joint to the ground and a deep overlap) otherwise
// raise lambda without bound and fling bodies at hundreds of m/s (found
// replaying a real session). Ordinary loads stay far below it: the foot joint
// of a 30-block tower needs ~2000 kN, the cap there is ~16000 kN.
// A contact may also remove its share of the closing speed (Contact.C0.w over
// the pair's contacts): a piece arriving at 200 m/s must stop at a thin wall,
// not lose 50 m/s and pass through. The whole closing speed per contact let a
// pair of 8 contacts push back many times harder than the impact.
// AI_NAV_PHYSICS_GPU_CCD; Jolt moves debris with LinearCast.
#define CONSTRAINT_SPEED 50.f
// LinearCast (Finish): a body that moved more than half its bounding radius is
// held at the first contact it reached, if it went past it by more than this.
#define LINEAR_CAST_SLOP 0.01f
// Jolt: mBaumgarte 0.2 of the overlap beyond the slop per step, by position only.
#define DEPEN_FRACTION 0.2f
#define DEPEN_MAX 0.05f   // m per step
#define JOINT_PLASTIC 0.02f   // m: a connector stretched further is held, not pulled back
#define MAX_ANGULAR_SPEED 47.1238898f   // 0.25 pi 60
// AI_NAV_PHYSICS_GPU_JOINTS. Point joints, as Fracture::Dynamics::Connect
// (Jolt PointConstraint): body a and body b (or ground) share one material
// point; three bilateral rows (world x, y, z), hard (penalty ramps to kMax).
// joints[0] header: x = records in use. Record e at 1 + 6 e:
//   j0 = (a, b, generation a, generation b)
//   j1 = (anchor in a's frame from its centre of mass, flags)  flags: 1 active, 2 anchors still a world point,
//        4 solved this step (both ends resting: lambda is kept, and the reaction reads as 0, as in Jolt)
//   j2 = (anchor in b's frame, or world point for ground, joint id)
//   j3 = force lambda (kN, onto b; a gets the opposite)   j4 = penalty k   j5 = C0 (anchor gap at step start)
// Two adjacency rows per body: incoming contact groups, then joints.
RWStructuredBuffer<float4> joints : register(u16);
RWStructuredBuffer<uint> edges : register(u17);
// AI_NAV_PHYSICS_GPU_PACK. FractureDynamics' rest packing (RestSupported,
// SupportBelowGrade) per body, PACK_STRIDE uints: [0] this step's best static
// support (key, 0 = none), [1] base when packed (0 ground, slot + 1, or
// PACK_EMBEDDED), [2] base generation, [3] quiet time (s), [4..6] quiet
// origin, [7] ground height under the body when packed.
RWStructuredBuffer<uint> packs : register(u18);
#define PACK_STRIDE 8u
#define PACK_EMBEDDED 0xfffffffdu
#define PACK_FROZEN 0xfffffffcu   // AI_NAV_CROWN_ELEMENTS_ICE: caught in ice, see iceDepth
#define PACK_QUIET 0.25f      // s resting before it is packed
#define PACK_SPEED 0.16f      // m/s, linear plus spin at the bounding radius
#define PACK_DRIFT 0.022f     // m from the quiet origin
#define PACK_RADIUS 10.f      // m, larger bodies are never packed
#define PACK_IMPACT 0.09f     // an impulse above 0.09 x mass releases it
#define PACK_SHIFT 0.022f     // m of ground movement under it that releases it
#define ACTOR_HEIGHT 0.89f    // Fracture::Dynamics::actorHeight
#define EDGE_CURSOR (COLOR_META + 124u)
uint contactRow(uint i) { return i * 4u; }
uint jointRow(uint i) { return i * 4u + 2u; }
uint jointCount(uint i) { return edges[jointRow(i)]; }
uint neighbourCount(uint i) { return edges[contactRow(i)]; }
uint inlineBase(uint row) { return 4u * slotCapacity + (row >> 1u) * INLINE_EDGES; }
uint edgeBase(uint row) { return edges[row + 1u]; }

// The small, common rows never contend for a global allocation. Each
// overflow node already has a unique address: first point of its contact
// manifold, or (joint, end). A UAV barrier precedes traversal and sorting.
void appendEdge(uint row, uint value, uint node) {
    uint k;
    InterlockedAdd(edges[row], 1u, k);
    if (k < INLINE_EDGES) {
        edges[inlineBase(row) + k] = value;
    } else {
        uint prev;
        uint addr = EDGE_SCRATCH + 2u * node;
        InterlockedExchange(edges[row + 1u], addr, prev);
        incoming[addr] = value;
        incoming[addr + 1u] = prev;
    }
}

// Temporary heads become offsets for all readers, so the primal and
// dual iterations see contiguous rows, including the dense cases.
uint sortEdges(uint row) {
    uint n = edges[row];
    if (!n) return 0u;
    uint base = inlineBase(row);
    if (n > INLINE_EDGES) {
        uint first;
        InterlockedAdd(stats[EDGE_CURSOR], n, first);
        uint dst = (4u + 2u * INLINE_EDGES) * slotCapacity + first;
        [loop] for (uint j = 0; j < INLINE_EDGES; ++j) edges[dst + j] = edges[base + j];
        uint addr = edges[row + 1u];
        [loop] for (uint k = INLINE_EDGES; k < n; ++k) {
            edges[dst + k] = incoming[addr];
            addr = incoming[addr + 1u];
        }
        base = dst;
    }
    edges[row + 1u] = base;
    [loop] for (uint a = 1; a < n; ++a) {
        uint v = edges[base + a];
        uint b = a;
        [loop] for (; b > 0 && edges[base + b - 1u] > v; --b) edges[base + b] = edges[base + b - 1u];
        edges[base + b] = v;
    }
#ifdef RIGID_AUDIT
    // Verify the actual row used for colouring, solve and CCD. A missing
    // or duplicate link could leave a correct count but omit an impulse.
    uint owner = row >> 2u;
    bool isJoint = (row & 2u) != 0u;
    [loop] for (uint k=0;k<n;k++) {
        uint value = edges[base+k];
        bool ok = (k==0 || edges[base+k-1u] < value);
        if (isJoint) {
            uint2 ends=asuint(joints[1u+6u*value].xy);
            ok = ok && (ends.x==owner || ends.y==owner);
        } else {
            Pair pair=pairs[value];
            ok = ok && pair.count>0 && pair.b==owner;
        }
        if(!ok)InterlockedAdd(stats[isJoint?13u:1u],1u);
    }
#endif
    return n;
}
// stats: 0 pair overflow, 1 incoming row errors (audit), 2 uncoloured fallbacks, 3 colours used,
//        4 contacts, 5 deepest penetration (float bits), 6 pairs with contacts, 7 contacts deeper than 5 cm,
//        8 awake bodies after the step, 9 bodies woken this step, 10 contact pool cursor, 11 contact pool overflow,
//        12 event impulse (0.1 t m/s), 13 joint row errors (audit, low) / resets (high), 14 large list overflow,
//        15 large bodies this step

// ---------------------------------------------------------------- math
float4 qmul(float4 a, float4 b) {
    return float4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz));
}
float4 qconj(float4 q) { return float4(-q.xyz, q.w); }
float3 qrot(float4 q, float3 v) { float3 t = 2.f * cross(q.xyz, v); return v + q.w * t + cross(q.xyz, t); }
// World-frame rotation vector taking b to a (small-angle), shortest arc.
float3 qdelta(float4 a, float4 b) {
    float4 d = qmul(a, qconj(b));
    return (d.w < 0.f ? -2.f : 2.f) * d.xyz;
}
float4 qadd(float4 q, float3 dtheta) { return normalize(q + 0.5f * qmul(float4(dtheta, 0.f), q)); }
void axes(float4 q, out float3 a0, out float3 a1, out float3 a2) {
    a0 = qrot(q, float3(1, 0, 0)); a1 = qrot(q, float3(0, 1, 0)); a2 = qrot(q, float3(0, 0, 1));
}
float3 axisOf(float3 a0, float3 a1, float3 a2, uint i) { return i == 0 ? a0 : (i == 1 ? a1 : a2); }
float comp(float3 v, uint i) { return i == 0 ? v.x : (i == 1 ? v.y : v.z); }
void orthonormal(float3 n, out float3 t1, out float3 t2) {
    t1 = abs(n.x) > abs(n.z) ? float3(-n.y, n.x, 0) : float3(0, -n.z, n.y);
    t1 = normalize(t1);
    t2 = cross(n, t1);
}
// AI_NAV_PHYSICS_GPU_SLEEP. Body-level sleep, Jolt-like thresholds: a body
// whose point speed stays under sleepSpeed for sleepTime falls asleep and is
// treated as a fixed obstacle; a moving awake neighbour in contact wakes it.
bool asleep(Body b) { return b.w.w >= sleepTime; }
bool still(Body b) { return b.x.w <= 0.f || b.w.w >= sleepTime; }
// Resting state frozen at step start (x0.w). A body woken mid-step has no
// contacts with its other sleeping neighbours yet (pairs were found before
// Wake), so it stays fixed for the rest of this step and moves from the next.
bool frozen(Body b) { return b.x0.w > 0.5f; }
bool dead(Body b) { return b.shape.y == 0u; }
// Body.shape.z flags. AI_NAV_PHYSICS_GPU_ACTORS
#define FLAG_FRESH 1u          // added since the last step: no warm start from the slot's previous body
#define FLAG_KINEMATIC 2u      // moved by the game (animation), not by forces; infinite mass
#define FLAG_NO_ROTATION 4u    // translation only (Jolt actors: soldiers in flight)
#define FLAG_AWAKE 8u          // never sleeps
#define FLAG_SUPPORTED 16u     // output: standing on something this step (actors)
#define FLAG_PACKED 32u        // AI_NAV_PHYSICS_GPU_PACK: resting rubble held as static until released
#define FLAG_GROUND_TOUCH 64u  // had a terrain contact this step (cleared in Predict)
#define FLAG_SUPPORT_REMOVED 128u  // request from pre-edit pass, before island sleep and Predict
#define FLAG_CUT 256u          // AI_NAV_FRACTURE_SLICE: behind its shapes stands the plane of its cut
#define FLAG_GROUPS 512u       // AI_NAV_PHYSICS_GPU_GROUPS: behind those stand the bounds of its groups of boxes
// AI_NAV_PHYSICS_GPU_GROUPS. A peak sawn off a mountain is one body of 2300 boxes,
// and all that lies around it was tested against every one of them: 60 ms a step.
// The host sorts the boxes of a large body so that neighbours stand together
// (GpuRigidSolver::Add). Each 16 have a bound, and each 256.
uint groupsAt(Body b) { return b.shape.x + b.shape.y + ((b.shape.z & FLAG_CUT) ? 1u : 0u); }
uint wideAt(Body b) { return groupsAt(b) + ((b.shape.y + 15u) >> 4u); }
// The first box from s on that can touch the box at c with half size e (in the
// frame of b), or shape.y.
uint nextBox(Body b, uint s, float3 c, float3 e) {
    if ((b.shape.z & FLAG_GROUPS) == 0u) return s;
    [loop] while (s < b.shape.y && (s & 15u) == 0u) {
        if ((s & 255u) == 0u) {
            uint w = wideAt(b) + (s >> 8u);
            if (any(abs(shapes[2u * w].xyz - c) > shapes[2u * w + 1u].xyz + e)) { s += 256u; continue; }
        }
        uint k = groupsAt(b) + (s >> 4u);
        if (all(abs(shapes[2u * k].xyz - c) <= shapes[2u * k + 1u].xyz + e)) break;
        s += 16u;
    }
    return min(s, b.shape.y);
}
bool packed(Body b) { return (b.shape.z & FLAG_PACKED) != 0u; }
bool kinematic(Body b) { return (b.shape.z & FLAG_KINEMATIC) != 0u; }
#define KINEMATIC_STIFFNESS 100.f   // new-contact stiffness against a kinematic body, x kStart m / h^2
// Moving for the purpose of waking others: awake dynamic, or a moving kinematic body.
bool mover(Body b) { return (b.x.w > 0.f && !asleep(b)) || kinematic(b); }

// M^-1 b for a 3 x 3 inertia tensor (cofactors; columns of the inverse).
float3 solveSym3(float3x3 m, float3 b) {
    float3 c0 = cross(m[1], m[2]), c1 = cross(m[2], m[0]), c2 = cross(m[0], m[1]);
    float det = dot(m[0], c0);
    if (abs(det) < 1e-12f) return 0;
    return (c0 * b.x + c1 * b.y + c2 * b.z) / det;   // symmetric: inverse rows = cofactor rows / det
}

#define TERRAIN_HEADER 16u
bool terrainOn() { return asuint(terrain[6]) != 0u; }
float terrainSample(uint x, uint z, uint nx) { return terrain[TERRAIN_HEADER + z * nx + x]; }
// AI_NAV_CROWN_ELEMENTS. Friction of the nearest sample over that of the ground:
// ice, and ice with soil strewn on it (Heightfield::grip in the lowest bits).
float groundGrip(float2 xz) {
    uint nx = asuint(terrain[4]), nz = asuint(terrain[5]);
    uint2 c = uint2(clamp(round((xz - float2(terrain[0], terrain[2])) / terrain[3]), 0, float2(nx, nz) - 1));
#ifdef RIGID_GROUND_GRIP
    uint grip = asuint(terrainSample(c.x, c.y, nx)) & 3u;
#else
    uint grip = 0;               // an older executable: those bits are just bits
#endif
    return grip == 0u ? 1.f : grip == 1u ? 0.11f : grip == 2u ? 0.45f : 0.8f;
}
// Height and normal at world xz. Same triangle split as Heightfield::Sample
// and Jolt's HeightFieldShape. Outside the grid there is no ground, like the
// no-collision padding FractureDynamics gives Jolt.
bool groundAt(float2 xz, out float y, out float3 n) {
    y = 0; n = float3(0, 1, 0);
    if (!terrainOn()) return true;
    float pitch = terrain[3];
    uint nx = asuint(terrain[4]), nz = asuint(terrain[5]);
    float fx = (xz.x - terrain[0]) / pitch, fz = (xz.y - terrain[2]) / pitch;
    if (fx < 0 || fz < 0 || fx > float(nx - 1u) || fz > float(nz - 1u)) return false;
    uint u = min(uint(fx), nx - 2u), v = min(uint(fz), nz - 2u);
    float a = fx - u, b = fz - v;
    float p0 = terrainSample(u, v, nx), p1 = terrainSample(u + 1u, v, nx);
    float p2 = terrainSample(u, v + 1u, nx), p3 = terrainSample(u + 1u, v + 1u, nx);
    float dx = b >= a ? p3 - p2 : p1 - p0;
    float dz = b >= a ? p2 - p0 : p3 - p1;
    y = terrain[1] + p0 + dx * a + dz * b;
    n = normalize(float3(-dx / pitch, 1, -dz / pitch));
    return true;
}
// AI_NAV_CROWN_ELEMENTS_ICE. How deep the lowest point of a body is in ice; not
// above 0 without ice. Ice that grows comes up a decimetre at least at a time
// (Elements::Cover): what was there before is in it, and it holds. A body that
// lies on ice never is that deep in it. As the ice melts from the top, what is
// out of it but for the last few centimetres is loose again.
#define ICE_HOLDS 0.08f
#define ICE_FREES 0.06f
float iceDepth(Body b, out float top) {
    float3 n;
    top = 0;
#ifdef RIGID_GROUND_GRIP
    if (!terrainOn() || !groundAt(b.x.xz, top, n)) return -1.f;
    uint nx = asuint(terrain[4]), nz = asuint(terrain[5]);
    uint2 c = uint2(clamp(round((b.x.xz - float2(terrain[0], terrain[2])) / terrain[3]), 0, float2(nx, nz) - 1));
    if ((asuint(terrainSample(c.x, c.y, nx)) & 3u) == 0u) return -1.f;
    float reach = .6f * b.half.w;
    if (all(b.half.xyz > 0.f)) {
        float3 x, y, z;
        axes(b.q, x, y, z);
        reach = abs(x.y) * b.half.x + abs(y.y) * b.half.y + abs(z.y) * b.half.z;
    }
    return top - (b.x.y - reach);
#else
    return -1.f;
#endif
}
// Grid footprint [g0, g1] of a world xz rectangle, at most 8 samples per axis
// (larger footprints are strided). False when it misses the grid.
bool terrainSpan(float2 lo, float2 hi, out uint2 g0, out uint2 g1, out uint2 stride) {
    g0 = 0; g1 = 0; stride = 1;
    float pitch = terrain[3];
    uint nx = asuint(terrain[4]), nz = asuint(terrain[5]);
    float2 a = (lo - float2(terrain[0], terrain[2])) / pitch, b = (hi - float2(terrain[0], terrain[2])) / pitch;
    if (b.x < 0 || b.y < 0 || a.x > float(nx - 1u) || a.y > float(nz - 1u)) return false;
    g0 = uint2(max(ceil(a), 0));
    g1 = uint2(min(floor(b), float2(nx - 1u, nz - 1u)));
    if (g0.x > g1.x || g0.y > g1.y) return false;
    stride = max(1u, (g1 - g0 + 8u) / 8u);
    return true;
}
float3 terrainPoint(uint x, uint z, uint nx) {
    return float3(terrain[0] + x * terrain[3], terrain[1] + terrainSample(x, z, nx), terrain[2] + z * terrain[3]);
}
// Closest point on triangle abc (Ericson, Real-Time Collision Detection 5.1.5).
float3 closestOnTriangle(float3 p, float3 a, float3 b, float3 c) {
    float3 ab = b - a, ac = c - a, ap = p - a;
    float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    float3 bp = p - b;
    float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    float3 cp = p - c;
    float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    float inv = 1.f / (va + vb + vc);
    return a + ab * (vb * inv) + ac * (vc * inv);
}
// Nearest ground surface point to a point below it, over the 3 x 3 cells
// around it. At a pit wall this is on the wall, not on the rim above.
float3 nearestGround(float3 p) {
    float pitch = terrain[3];
    uint nx = asuint(terrain[4]), nz = asuint(terrain[5]);
    int cu = int(floor((p.x - terrain[0]) / pitch)), cv = int(floor((p.z - terrain[2]) / pitch));
    float best = 1e30f;
    float3 q = p;
    [loop] for (int dv = -1; dv <= 1; ++dv)
    [loop] for (int du = -1; du <= 1; ++du) {
        int u = cu + du, v = cv + dv;
        if (u < 0 || v < 0 || u > int(nx) - 2 || v > int(nz) - 2) continue;
        float3 a = terrainPoint(u, v, nx), b = terrainPoint(u + 1, v, nx);
        float3 c = terrainPoint(u, v + 1, nx), d = terrainPoint(u + 1, v + 1, nx);
        float3 t0 = closestOnTriangle(p, a, c, d);   // b >= a half (see groundAt)
        float3 t1 = closestOnTriangle(p, a, b, d);
        float l0 = dot(t0 - p, t0 - p), l1 = dot(t1 - p, t1 - p);
        if (l0 < best) { best = l0; q = t0; }
        if (l1 < best) { best = l1; q = t1; }
    }
    return q;
}

// Highest ground under a body's bounding square (ground pair test).
float groundTop(float3 c, float r) {
    if (!terrainOn()) return 0;
    float y; float3 n;
    float top = groundAt(c.xz, y, n) ? y : -1e30f;
    uint2 g0, g1, st;
    if (terrainSpan(c.xz - r, c.xz + r, g0, g1, st)) {
        uint nx = asuint(terrain[4]);
        [loop] for (uint z = g0.y; z <= g1.y; z += st.y)
        [loop] for (uint x = g0.x; x <= g1.x; x += st.x) top = max(top, terrain[1] + terrainSample(x, z, nx));
    }
    // The corners of the square interpolate between samples: test them too.
    [unroll] for (uint k = 0; k < 4; ++k) {
        float2 q = c.xz + float2((k & 1u) ? r : -r, (k & 2u) ? r : -r);
        if (groundAt(q, y, n)) top = max(top, y);
    }
    return top;
}

uint cellHash(int3 c) {
    uint hsh = (uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u);
    return hsh & (BUCKETS - 1u);
}

// ---------------------------------------------------------------- step start
[numthreads(THREADS, 1, 1)]
void Predict(uint i : SV_DispatchThreadID) {
#ifdef RIGID_AUDIT
    if (i < 28u && STAT_AUDIT + i != EDGE_CURSOR) stats[STAT_AUDIT + i] = 0;
    if (i < 32u) stats[STAT_SOLVED + i] = 0;
#endif
    if (i < 32) stats[COLOR_META + i] = 0;
    if (i < STAT_HIST_BINS + MAX_COLORS) stats[STAT_HIST + i] = 0;
    if (i < 16) stats[i] = 0;
#ifdef RIGID_LANES
    if (i < 4u * BUSY_PASSES) stats[STAT_BUSY + i] = 0;
#endif
    if (i >= bodyCount) return;
    Body b = bodies[i];
    if ((b.shape.z & FLAG_SUPPORT_REMOVED) && !packed(b)) b.w.w = 0.f;
    b.shape.z &= ~FLAG_SUPPORT_REMOVED;
    b.x0 = float4(b.x.xyz, still(b) ? 1.f : 0.f); b.q0 = b.q;
    incoming[INCOMING_COUNT + i] = 0;
    incoming[INCOMING_PUSH + 3u * i] = 0; incoming[INCOMING_PUSH + 3u * i + 1u] = 0; incoming[INCOMING_PUSH + 3u * i + 2u] = 0;
    if (i == 0) stats[EDGE_CURSOR] = 0;
    edges[contactRow(i)] = 0;
    edges[contactRow(i) + 1u] = 0;
    edges[jointRow(i)] = 0;
    edges[jointRow(i) + 1u] = 0;
    colorData[0u + i] = UNCOLORED;
    colorData[TENTATIVE + i] = UNCOLORED;   // frozen neighbours skip the colour rounds
#ifdef RIGID_PAIR_LIST
    colorData[WEIGHT + i] = 0u;
#endif
    b.shape.z &= ~(FLAG_SUPPORTED | FLAG_GROUND_TOUCH);
    packs[PACK_STRIDE * i] = 0u;
    if (kinematic(b) && !dead(b)) {
        // Follows its velocity; frozen for the solver (x0.w = 1), so contacts
        // see its whole motion this step and it is never pushed back.
        b.x0 = float4(b.x.xyz, 1.f); b.q0 = b.q;
        b.x.xyz += b.v.xyz * h;
        b.q = qadd(b.q, b.w.xyz * h);
        b.y = b.x; b.qy = b.q;
        bodies[i] = b;
        return;
    }
    if (still(b)) {
        b.y = b.x; b.qy = b.q;
        if (b.x.w > 0.f) { b.v.xyz = 0; b.w.xyz = 0; }
        bodies[i] = b;
        return;
    }
    if (b.shape.z & FLAG_NO_ROTATION) b.w.xyz = 0;
    float3 g = float3(0, gravity, 0);
    b.y = float4(b.x.xyz + b.v.xyz * h + g * h * h, 0);
    b.qy = qadd(b.q, b.w.xyz * h);
    b.x.xyz += b.v.xyz * h + g * (b.inertia.w * h * h);
    b.q = b.qy;
    bodies[i] = b;
}

// Both pair buffers start empty: GPU memory is not guaranteed to be zero.
[numthreads(THREADS, 1, 1)]
void InitPairs(uint slot : SV_DispatchThreadID) {
    if (slot >= bodyCount * PAIRS_PER_BODY) return;
    Pair p = (Pair)0;
    p.b = EMPTY;
    pairs[slot] = p;
    pairsPrev[slot] = p;  // start = count = 0
}

[numthreads(THREADS, 1, 1)]
void ClearGrid(uint i : SV_DispatchThreadID) {
    if (i < GRID_CELLS) gridHead[i] = 0u;   // counts
    if (i < 2u * GRID_LEVELS + 4u) stats[STAT_REACH + i] = 0u;
#ifdef RIGID_PAIR_LIST
    if (i < 4u) gridHead[PAIR_ITEMS + i] = 0u;
#endif
    if (i == 0) { stats[LARGE_BASE] = 0; stats[PAIR_OWNERS] = 0; stats[AWAKE_SLOTS] = 0; stats[SOLVE_SLOTS] = 0; }
}
// Exclusive scan of the cell counts: 1024 cells per group, then the 2048 block sums.
groupshared uint scanShared[256];
uint scanGroup(uint t, uint sum) {   // inclusive scan of one value per thread over 256 threads
    scanShared[t] = sum;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint off = 1u; off < 256u; off <<= 1u) {
        uint v = t >= off ? scanShared[t - off] : 0u;
        GroupMemoryBarrierWithGroupSync();
        scanShared[t] += v;
        GroupMemoryBarrierWithGroupSync();
    }
    return scanShared[t];
}
[numthreads(256, 1, 1)]
void GridScanBlocks(uint3 g : SV_GroupID, uint t : SV_GroupIndex) {
    uint base = g.x * 1024u + t * 4u;
    uint c0 = gridHead[base], c1 = gridHead[base + 1u], c2 = gridHead[base + 2u], c3 = gridHead[base + 3u];
    uint sum = c0 + c1 + c2 + c3;
    uint run = scanGroup(t, sum) - sum;
    gridHead[GRID_START + base] = run;
    gridHead[GRID_START + base + 1u] = run + c0;
    gridHead[GRID_START + base + 2u] = run + c0 + c1;
    gridHead[GRID_START + base + 3u] = run + c0 + c1 + c2;
    if (t == 255u) gridHead[GRID_PARTIAL + g.x] = scanShared[255];
}
[numthreads(256, 1, 1)]
void GridScanPartials(uint t : SV_GroupIndex) {
    const uint run_ = GRID_BLOCKS / 256u;   // 8, or 12 with six levels
    uint base = GRID_PARTIAL + t * run_;
    uint v[GRID_BLOCKS / 256u];
    uint sum = 0;
    [unroll] for (uint k = 0; k < run_; ++k) { v[k] = gridHead[base + k]; sum += v[k]; }
    uint run = scanGroup(t, sum) - sum;
    [unroll] for (uint k2 = 0; k2 < run_; ++k2) { gridHead[base + k2] = run; run += v[k2]; }
}
void gridEntry(uint key, uint local, uint i, float4 rec) {
    uint at = cellStart(key) + local;
    gridHead[GRID_ID + at] = i;
    gridHead[GRID_REC + 4u * at] = asuint(rec.x); gridHead[GRID_REC + 4u * at + 1u] = asuint(rec.y);
    gridHead[GRID_REC + 4u * at + 2u] = asuint(rec.z); gridHead[GRID_REC + 4u * at + 3u] = asuint(rec.w);
}
[numthreads(THREADS, 1, 1)]
void GridScatter(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    uint key0 = gridHead[GRID_BODY + 4u * i];
    if (key0 == EMPTY) return;
    Body b = bodies[i];
    float4 rec = float4(b.x0.xyz, b.half.w + length(b.v.xyz) * h);
    gridEntry(key0, gridHead[GRID_BODY + 4u * i + 1u], i, rec);
    uint key1 = gridHead[GRID_BODY + 4u * i + 2u];
    if (key1 != EMPTY) gridEntry(key1, gridHead[GRID_BODY + 4u * i + 3u], i, rec);
}
// After Insert: report how many large bodies there were (stats[15]).
[numthreads(1, 1, 1)]
void LargeCount(uint i : SV_DispatchThreadID) {
    stats[15] = stats[LARGE_BASE];
#ifdef RIGID_PAIR_LIST
    [loop] for (uint k = 0; k < BINS * BIN_LISTS; ++k) stats[BIN_COUNT + k] = 0u;
#endif
}

[numthreads(THREADS, 1, 1)]
void Insert(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    gridHead[GRID_BODY + 4u * i] = EMPTY;
    gridHead[GRID_BODY + 4u * i + 2u] = EMPTY;
    Body b = bodies[i];
    if (dead(b)) return;   // free slot: not in either grid
#ifdef RIGID_AUDIT
    // Independently rebuild bounds from live shapes. Reused shape ranges
    // must never become visible to an erased owner in the same batch.
    if (all(b.half.xyz > 0.f)) {
        float3 bound = 0;
        [loop] for (uint j = 0; j < b.shape.y; ++j) {
            uint ix = (b.shape.x + j) * 2u;
            float4 o = shapes[ix];
            float3 part = shapes[ix + 1u].xyz;
            if (o.w == SHAPE_CAPSULE) part = float3(part.x, part.x + part.y, part.x);
            bound = max(bound, abs(o.xyz) + part);
        }
        if (any(abs(bound - b.half.xyz) > .001f)) InterlockedMax(stats[STAT_AUDIT + 26u], i + 1u);
    }
#endif
    if (large(b)) {
        uint k;
        InterlockedAdd(stats[LARGE_BASE], 1u, k);
        if (k < LARGE_MAX) stats[LARGE_BASE + 1u + k] = i;
        else InterlockedAdd(stats[14], 1u);   // large list full: this body has no pairs this step
        return;
    }
    uint L = gridLevel(b);
    int3 c = int3(floor(b.x0.xyz / levelCell(L)));
    uint bucket = cellHash(c), local;
    uint key = cellKey(L, 0u, bucket);
    InterlockedAdd(gridHead[key], 1u, local);
    uint reachBits = asuint(b.half.w + length(b.v.xyz) * h);   // positive floats order as uints
    InterlockedMax(stats[STAT_REACH + 2u * L], reachBits);
    gridHead[GRID_BODY + 4u * i] = key; gridHead[GRID_BODY + 4u * i + 1u] = local;
    if (!still(b) || kinematic(b)) {  // second grid: awake bodies and moving kinematic ones
        key = cellKey(L, 1u, bucket);
        InterlockedAdd(gridHead[key], 1u, local);
        InterlockedMax(stats[STAT_REACH + 2u * L + 1u], reachBits);
        gridHead[GRID_BODY + 4u * i + 2u] = key; gridHead[GRID_BODY + 4u * i + 3u] = local;
    }
}

// A compound hull can surround an arch or include an empty courtyard.
// When the row fills, test the same face axes per sub-box. They share
// the two rotations, so all three projections can be reused.
bool overlapParts(Body a, Body b) {
    if (a.shape.y==1u && b.shape.y==1u) return true;
    float4 qa=qconj(a.q0);
    float3 x,y,z;
    axes(qmul(qa,b.q0),x,y,z);
    float3 u=abs(x),v=abs(y),w=abs(z);
    float3 d=qrot(qa,b.x0.xyz-a.x0.xyz);
    float pad=speculative+length(a.v.xyz-b.v.xyz)*h+.002f;
    const float3 whole=all(a.half.xyz>0.f)?a.half.xyz:1e9f;
    const float3 inB=-float3(dot(x,d),dot(y,d),dot(z,d)),wide=float3(dot(u,whole),dot(v,whole),dot(w,whole))+pad;
    [loop] for(uint j=nextBox(b,0u,inB,wide);j<b.shape.y;j=nextBox(b,j+1u,inB,wide)){
        float4 cb=shapes[2u*(b.shape.x+j)];
        if(cb.w!=SHAPE_BOX)return true;
        float3 hb=shapes[2u*(b.shape.x+j)+1u].xyz;
        float3 centre=d+x*cb.x+y*cb.y+z*cb.z;
        float3 extent=u*hb.x+v*hb.y+w*hb.z+pad;
        if(all(a.half.xyz>0.f)&&any(abs(centre)>extent+a.half.xyz))continue;
        [loop] for(uint k=nextBox(a,0u,centre,extent);k<a.shape.y;k=nextBox(a,k+1u,centre,extent)){
            float4 ca=shapes[2u*(a.shape.x+k)];
            if(ca.w!=SHAPE_BOX)return true;
            float3 ha=shapes[2u*(a.shape.x+k)+1u].xyz;
            float3 delta=centre-ca.xyz;
            if(any(abs(delta)>ha+extent))continue;
            float3 bSpace=abs(float3(dot(x,delta),dot(y,delta),dot(z,delta)));
            if(all(bSpace<=hb+float3(dot(u,ha),dot(v,ha),dot(w,ha))+pad))return true;
        }
    }
    return false;
}

// In an audit replay also run the original sphere-only selection. Test
// both culls against the manifolds it actually generates in solveNarrow.
bool auditSphereOnly() {
#ifdef RIGID_AUDIT
    if (debugFlags & 1024u) return true;
#endif
    return false;
}

// One candidate partner: keep up to PAIRS_PER_BODY - 1 (one slot stays for
// the ground); when full, keep the nearest (ties by index), so the kept set
// does not depend on the order candidates arrive in. Sorted by index.
void addCandidate(Body owner,uint j, float dd, inout uint found[PAIRS_PER_BODY], inout float near[PAIRS_PER_BODY],
                  inout uint n, inout uint overflow, inout bool tight) {
    // Refine the entire row once, then every subsequent arrival. Doing
    // it only to late arrivals would make admission order dependent.
    [branch] if (!tight && n == PAIRS_PER_BODY - 1u && !auditSphereOnly()) {
        uint kept=0;
        [loop] for(uint k=0;k<n;k++){
            uint partner=found[k];
            if(overlapParts(owner,bodies[partner])){
                found[kept]=partner;
                near[kept]=near[k];
                ++kept;
            }
        }
        n=kept;
        tight=true;
    }
    [branch] if(tight && !overlapParts(owner,bodies[j]))return;
    bool insert = n < PAIRS_PER_BODY - 1u;
    if (!insert) {
        // Full: keep the nearest partners (ties by index). The kept
        // set does not depend on grid order, so the step stays
        // deterministic even when a body has too many neighbours.
        ++overflow;
        uint far = 0;
        [unroll] for (uint q = 1; q < PAIRS_PER_BODY - 1u; ++q)
            if (near[q] > near[far] || (near[q] == near[far] && found[q] > found[far])) far = q;
        float farD = 0; uint farJ = 0;
        [unroll] for (uint q2 = 0; q2 < PAIRS_PER_BODY - 1u; ++q2)
            if (q2 == far) { farD = near[q2]; farJ = found[q2]; }
        if (dd < farD || (dd == farD && j < farJ)) {
            [unroll] for (uint q3 = 0; q3 + 1u < PAIRS_PER_BODY - 1u; ++q3)
                if (q3 >= far) { found[q3] = found[q3 + 1u]; near[q3] = near[q3 + 1u]; }
            --n;
            insert = true;
        }
    }
    if (insert) {
        [unroll] for (uint w = 0; w < PAIRS_PER_BODY - 1u; ++w)
            if (w == n) { found[w] = j; near[w] = dd; }
        ++n;
        // One descending pass moves the new partner into
        // ascending order (stable warm-start lookup).
        [unroll] for (uint q = PAIRS_PER_BODY - 2u; q > 0; --q) {
            if (q < n && found[q - 1] > found[q]) {
                uint tmp = found[q]; found[q] = found[q - 1]; found[q - 1] = tmp;
                float tn = near[q]; near[q] = near[q - 1]; near[q - 1] = tn;
            }
        }
    }
}

// Every sub-box of a body uses the same rest axes. A separation on
// any one of the six aggregate face axes also separates *all* its
// sub-boxes. Use at least the narrow phase's relative travel band.
// A missing bound (legacy body upload) cannot reject a candidate.
bool overlapBounds(Body a, Body b) {
    float3 ha=a.half.xyz, hb=b.half.xyz;
    if (any(min(ha,hb)<=0.f)) return true;
    float3 d=b.x0.xyz-a.x0.xyz;
    float3 x,y,z;
    axes(qmul(qconj(a.q0),b.q0),x,y,z);
    x=abs(x);y=abs(y);z=abs(z);
    float pad = speculative + length(a.v.xyz-b.v.xyz)*h + .002f;
    float3 da = abs(qrot(qconj(a.q0),d)) - ha - (x*hb.x+y*hb.y+z*hb.z);
    float3 db = abs(qrot(qconj(b.q0),d)) - hb - float3(dot(x,ha),dot(y,ha),dot(z,ha));
    return all(max(da,db)<=pad);
}

// Measure a mover's swept centre against a single fixed box. A large
// facade must not lose its pair slot to smaller, passing neighbours simply
// because its centre is far from the contact. The box-frame segment AABB
// gives a conservative lower bound, including the mover's full reach.
float pairRank(Body a, uint j, float dd) {
    Body b = bodies[j];
    if (a.x.w > 0.f && b.x.w > 0.f) return dd;
    bool fixedA = a.x.w <= 0.f;
    uint2 part = fixedA ? a.shape.xy : b.shape.xy;
    if (part.y != 1u) return dd;
    float4 box = shapes[2u * part.x];
    if (box.w != SHAPE_BOX) return dd;
    float4 q = qconj(fixedA ? a.q0 : b.q0);
    float3 separation = b.x0.xyz - a.x0.xyz;
    float3 velocity = b.v.xyz - a.v.xyz;
    float3 halfStep = qrot(q, velocity * ((fixedA ? .5f : -.5f) * h));
    float3 p = qrot(q, fixedA ? separation : -separation) - box.xyz;
    float3 extent = shapes[2u * part.x + 1u].xyz;
    float3 gap = max(0.f, abs(p + halfStep) - abs(halfStep) - extent);
    return dot(gap, gap);
}

// AI_NAV_PHYSICS_GPU_CONTACTS. The finer level owns cross-level
// contacts even if that side is a fixed wall. For equal levels prefer a
// movable owner, then the lower slot. Never allocate fixed/fixed pairs.
// A fixed owner needs only the coarser awake grids. When B is moving,
// Primal solves its incoming constraint and performs the dual update.
[numthreads(THREADS, 1, 1)]
void FindPairs(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    Body a = bodies[i];
    uint found[PAIRS_PER_BODY];
    float near[PAIRS_PER_BODY];   // squared distance proxy for each partner
    uint n = 0, overflow = 0;
    bool tight=false;
    [unroll] for (uint s = 0; s < PAIRS_PER_BODY; ++s) { found[s] = EMPTY; near[s] = 0; }
    if (!dead(a)) {
        const bool fixedOwner = a.x.w <= 0.f;
        const bool resting = fixedOwner ? !kinematic(a) : asleep(a);
        const uint level = gridLevel(a);
        const float aReach = a.half.w + length(a.v.xyz) * h;
        uint scanned = 0, inRange = 0;
        [loop] for (uint L = level + (fixedOwner ? 1u : 0u); L < GRID_LEVELS; ++L) {
            const uint reachBits = stats[STAT_REACH + 2u * L + (resting ? 1u : 0u)];
            if (!reachBits) continue;
            int3 base = int3(floor(a.x0.xyz / levelCell(L)));
            // Every candidate in a cell has its centre inside the cell: a cell
            // farther than both reaches plus the band can hold no partner.
            const float cell = levelCell(L);
            const float cull = aReach + asfloat(reachBits) + speculative;
            uint seen[27];
            uint seenCount = 0;
            [loop] for (int dz = -1; dz <= 1; ++dz)
            [loop] for (int dy = -1; dy <= 1; ++dy)
            [loop] for (int dx = -1; dx <= 1; ++dx) {
                float3 lo = float3(base + int3(dx, dy, dz)) * cell;
                float3 gap = max(0.f, max(lo - a.x0.xyz, a.x0.xyz - (lo + cell)));
                if (dot(gap, gap) > cull * cull) continue;
                uint bucket = cellHash(base + int3(dx, dy, dz));
                uint key = cellKey(L, resting ? 1u : 0u, bucket);
                uint cnt = gridHead[key];
                if (cnt == 0u) continue;   // most cells of the awake grid are empty: no dedup work
                bool dup = false;
                [loop] for (uint k = 0; k < seenCount; ++k) if (seen[k] == bucket) dup = true;
                if (dup) continue;
                seen[seenCount] = bucket;
                ++seenCount;
                uint first = cellStart(key);
                // Counting sort reserves every entry. Capping before
                // the actual distance test misses even isolated pairs.
                scanned += cnt; WORK(cnt);
                [loop] for (uint hop = 0; hop < cnt; ++hop) {
#ifdef RIGID_PAIR_LIST
                    // Reach first, from the record in the grid: of fifty
                    // candidates one is near enough to read more of it.
                    const uint at = GRID_REC + 4u * (first + hop);
                    const float4 rec = asfloat(uint4(gridHead[at], gridHead[at + 1u], gridHead[at + 2u], gridHead[at + 3u]));
                    const float3 to = rec.xyz - a.x0.xyz;
                    const float band = aReach + rec.w + speculative, apart = dot(to, to);
                    if (apart >= band * band) continue;
                    const uint j = gridHead[GRID_ID + first + hop];
                    if (!fixedOwner && L == level && j == i) continue;
                    const Body o = bodies[j];
                    if (fixedOwner ? o.x.w <= 0.f : !(L > level || j > i || o.x.w <= 0.f)) continue;
                    if (auditSphereOnly() || overlapBounds(a, o)) {
                        addCandidate(a, j, pairRank(a, j, apart), found, near, n, overflow, tight); ++inRange;
                    }
                }
#else
                    uint j = gridHead[GRID_ID + first + hop];
                    // Reject fixed/fixed and self. Read mass only where
                    // level and slot alone do not settle ownership.
                    if (fixedOwner ? (bodies[j].x.w > 0.f) : (L > level || j > i || (j < i && bodies[j].x.w <= 0.f))) {
                        uint at = GRID_REC + 4u * (first + hop);
                        float3 d = float3(asfloat(gridHead[at]), asfloat(gridHead[at + 1u]), asfloat(gridHead[at + 2u])) - a.x0.xyz;
                        // Speculative band grows with closing speed (no tunnelling in one step).
                        float r = aReach + asfloat(gridHead[at + 3u]) + speculative;
                        float dd = dot(d, d);
                        if (dd < r * r && (auditSphereOnly() || overlapBounds(a,bodies[j]))) {
                            addCandidate(a,j, pairRank(a,j,dd), found, near, n, overflow,tight); ++inRange;
                        }
                    }
                }
#endif
            }
        }
        if ((debugFlags & 256u) != 0u && scanned) {
            InterlockedAdd(stats[STAT_SCAN], scanned);
            InterlockedMax(stats[STAT_SCAN + 1u], scanned);
            InterlockedAdd(stats[STAT_SCAN + 2u], inRange);
            if (!resting) InterlockedAdd(stats[STAT_SCAN + 3u], 1u);
        }
        // Large bodies: a small owner pairs with every one it overlaps (whatever
        // the index); a large owner only with larger-index large ones.
        const bool selfLarge = large(a);
        uint nLarge = min(stats[LARGE_BASE], LARGE_MAX);
        [loop] for (uint q = 0; q < nLarge; ++q) {
            uint j = stats[LARGE_BASE + 1u + q];
            if (j == i || (selfLarge && fixedOwner)) continue;
            Body o = bodies[j];
            if (fixedOwner ? (o.x.w <= 0.f) : (selfLarge && j < i && o.x.w > 0.f)) continue;
            if (resting && !mover(o)) continue;   // a sleeping owner only needs moving partners
            float3 d = o.x0.xyz - a.x0.xyz;
            float r = a.half.w + o.half.w + speculative + (length(a.v.xyz) + length(o.v.xyz)) * h;
            float dd = dot(d, d);
            if (dd < r * r && (auditSphereOnly() || overlapBounds(a,o))) addCandidate(a,j, pairRank(a,j,dd), found, near, n, overflow,tight);
        }
        // Ground plane y = 0: lowest corner within the speculative band.
        float reach = a.half.w;   // bounding radius of all sub-boxes (compound bodies)
        if (!fixedOwner && !asleep(a) && a.x0.y - reach < groundTop(a.x0.xyz, reach) + speculative + max(0.f, -a.v.y) * h) {
            [unroll] for (uint w = 0; w < PAIRS_PER_BODY; ++w) if (w == n) found[w] = GROUND;
            ++n;
        }
    }
#ifdef RIGID_AUDIT
    if (n) InterlockedMax(stats[STAT_AUDIT+16u],auditKey(n+overflow,i));
    if (overflow) InterlockedAdd(stats[STAT_AUDIT+17u],1u);
#endif
    if (overflow) InterlockedAdd(stats[0], overflow);
    // The found pairs and one terminator (31 MB a step for 60 000 bodies when
    // all 32 slots were written, almost all of it EMPTY).
    incoming[INCOMING_PAIRS + i] = n;
#ifdef RIGID_PAIR_LIST
    if (n) {
        uint onGround = 0u, at;
        [unroll] for (uint w = 0; w < PAIRS_PER_BODY; ++w) if (w + 1u == n && found[w] == GROUND) onGround = 1u;
        const uint others = n - onGround;
        [branch] if (onGround) {
            InterlockedAdd(gridHead[PAIR_ITEMS + 1u], 1u, at);
            gridHead[PAIR_GROUND + at] = i * PAIRS_PER_BODY + others;
        }
        [branch] if (others) {
            InterlockedAdd(gridHead[PAIR_ITEMS], others, at);
            [loop] for (uint k = 0; k < others; ++k) {
                if (at + k < PAIR_MAX) gridHead[PAIR_ITEMS + 64u + at + k] = i * PAIRS_PER_BODY + k;
                else InterlockedAdd(stats[0], 1u);   // counted with the partners that found no slot
            }
        }
    }
#else
    if (n) {
        uint index;
        InterlockedAdd(stats[PAIR_OWNERS], 1u, index);
        gridHead[PAIR_LIST + index] = i;
    }
#endif
    if (!frozen(a)) {
        uint index;
        InterlockedAdd(stats[AWAKE_SLOTS], 1u, index);
        gridHead[AWAKE_LIST + index] = i;
    }
    [unroll] for (uint t = 0; t < PAIRS_PER_BODY; ++t) {
        if (t > n) break;
        Pair p = (Pair)0;
        p.b = t<n ? found[t] : EMPTY; // compaction can leave an old partner past the end
        pairs[i * PAIRS_PER_BODY + t] = p;
    }
    USEFUL(n); ASKED(units);
    BUSY(0u);
}

// ---------------------------------------------------------------- narrow phase
struct Manifold {
    float3 xA[BOX_CONTACTS];
    float3 xB[BOX_CONTACTS];
    uint key[BOX_CONTACTS];
    float depth[BOX_CONTACTS];
    uint count;
    float3 normalAB;  // from A toward B
};

float sepOnAxis(float3 d, float3 n, float3 hA, float3 A0, float3 A1, float3 A2,
                float3 hB, float3 B0, float3 B1, float3 B2) {
    float rA = hA.x * abs(dot(n, A0)) + hA.y * abs(dot(n, A1)) + hA.z * abs(dot(n, A2));
    float rB = hB.x * abs(dot(n, B0)) + hB.y * abs(dot(n, B1)) + hB.z * abs(dot(n, B2));
    return abs(dot(d, n)) - rA - rB;
}

void keepDeepest4(inout float3 pa[8], inout float3 pb[8], inout float dist[8], inout uint idx[8], uint count,
                  float3 normal, inout Manifold m, uint keyBase, bool refIsA) {
    // Pick: deepest, farthest from it, then the two that span the most area.
    uint chosen[4] = {0, 1, 2, 3};
    uint picked = min(count, 4u);
    if (count > 4) {
        uint d0 = 0;
        [unroll] for (uint c0 = 1; c0 < 8; ++c0) if (c0 < count && dist[c0] < dist[d0]) d0 = c0;
        uint d1 = d0; float far = -1;
        [unroll] for (uint c1 = 0; c1 < 8; ++c1) {
            if (c1 < count) { float3 e = pb[c1] - pb[d0]; float l = dot(e, e); if (l > far) { far = l; d1 = c1; } }
        }
        uint d2 = d0, d3 = d0; float best = 0, worst = 0;
        float3 e01 = pb[d1] - pb[d0];
        [unroll] for (uint c2 = 0; c2 < 8; ++c2) {
            if (c2 < count) {
                float area = dot(cross(e01, pb[c2] - pb[d0]), normal);
                if (area > best) { best = area; d2 = c2; }
                if (area < worst) { worst = area; d3 = c2; }
            }
        }
        picked = 0;
        chosen[0] = d0; picked = 1;
        if (d1 != d0) { chosen[picked] = d1; ++picked; }
        if (d2 != d0 && d2 != d1) { chosen[picked] = d2; ++picked; }
        if (d3 != d0 && d3 != d1 && d3 != d2) { chosen[picked] = d3; ++picked; }
    }
    m.count = picked;
    [unroll] for (uint c3 = 0; c3 < 4; ++c3) {
        uint s = chosen[c3];
        // pa: point on the reference face, pb: incident point
        m.xA[c3] = refIsA ? pa[s] : pb[s];
        m.xB[c3] = refIsA ? pb[s] : pa[s];
        m.depth[c3] = c3 < picked ? -dist[s] : 0.f;
        m.key[c3] = keyBase | idx[s];
    }
}

void clipPlane(inout float3 poly[8], inout uint ids[8], inout uint count, float3 n, float off, uint planeId) {
    // keep dot(p, n) <= off
    float3 outP[8]; uint outI[8]; uint outC = 0;
    [unroll] for (uint z = 0; z < 8; ++z) { outP[z] = 0; outI[z] = 0; }
    [unroll] for (uint c = 0; c < 8; ++c) {
        if (c < count) {
            float3 p = poly[c]; float3 q = poly[(c + 1) % count];
            float dp = dot(p, n) - off, dq = dot(q, n) - off;
            if (dp <= 1e-5f && outC < 8) { outP[outC] = p; outI[outC] = ids[c]; ++outC; }
            if ((dp <= 1e-5f) != (dq <= 1e-5f) && outC < 8) {
                // Classification includes a tolerance. Two positive distances
                // can therefore straddle it. Extrapolating past the segment
                // generates impossible contact depths along near-parallel edges.
                float t = saturate(dp / (dp - dq));
                outP[outC] = lerp(p, q, t); outI[outC] = 16u + planeId * 4u + c; ++outC;
            }
        }
    }
    count = outC;
    [unroll] for (uint k = 0; k < 8; ++k) { poly[k] = outP[k]; ids[k] = outI[k]; }
}

void closestOnSegments(float3 p1, float3 q1, float3 p2, float3 q2, out float3 c1, out float3 c2) {
    float3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
    float a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
    float s = 0, t = 0;
    float cc = dot(d1, r), bb = dot(d1, d2), den = a * e - bb * bb;
    if (den > 1e-8f) s = saturate((bb * f - cc * e) / den);
    t = (bb * s + f) / max(e, 1e-8f);
    if (t < 0) { t = 0; s = saturate(-cc / max(a, 1e-8f)); }
    else if (t > 1) { t = 1; s = saturate((bb - cc) / max(a, 1e-8f)); }
    c1 = p1 + d1 * s; c2 = p2 + d2 * t;
}

bool boxBox(float3 cA, float4 qA, float3 hA, float3 cB, float4 qB, float3 hB, float speculative, out Manifold m) {
    m = (Manifold)0;
    float3 A0, A1, A2, B0, B1, B2;
    axes(qA, A0, A1, A2); axes(qB, B0, B1, B2);
    float3 d = cB - cA;
    float sepFace = -1e30f; uint faceAxis = 0; uint faceOwner = 0; float3 nFace = 0;
    [unroll] for (uint i = 0; i < 3; ++i) {
        float3 n = axisOf(A0, A1, A2, i);
        float s = sepOnAxis(d, n, hA, A0, A1, A2, hB, B0, B1, B2);
        if (s > speculative) return false;
        if (s > sepFace) { sepFace = s; faceAxis = i; faceOwner = 0; nFace = dot(d, n) >= 0 ? n : -n; }
    }
    [unroll] for (uint i2 = 0; i2 < 3; ++i2) {
        float3 n = axisOf(B0, B1, B2, i2);
        float s = sepOnAxis(d, n, hA, A0, A1, A2, hB, B0, B1, B2);
        if (s > speculative) return false;
        if (s > sepFace) { sepFace = s; faceAxis = i2; faceOwner = 1; nFace = dot(d, n) >= 0 ? n : -n; }
    }
    float sepEdge = -1e30f; uint ea = 0, eb = 0; float3 nEdge = 0;
    [unroll] for (uint ia = 0; ia < 3; ++ia)
    [unroll] for (uint ib = 0; ib < 3; ++ib) {
        float3 n = cross(axisOf(A0, A1, A2, ia), axisOf(B0, B1, B2, ib));
        float len = length(n);
        if (len < 1e-6f) continue;
        n /= len;
        float s = sepOnAxis(d, n, hA, A0, A1, A2, hB, B0, B1, B2);
        if (s > speculative) return false;
        if (s > sepEdge) { sepEdge = s; ea = ia; eb = ib; nEdge = dot(d, n) >= 0 ? n : -n; }
    }
    if ((debugFlags & 4u) == 0u && 0.95f * sepEdge > sepFace + 0.01f) {
        // Edge-edge: one contact between the support edges.
        float3 ax = axisOf(A0, A1, A2, ea), bx = axisOf(B0, B1, B2, eb);
        float3 pA = cA, pB = cB;
        [unroll] for (uint k = 0; k < 3; ++k) {
            float3 ak = axisOf(A0, A1, A2, k), bk = axisOf(B0, B1, B2, k);
            if (k != ea) pA += ak * (comp(hA, k) * (dot(ak, nEdge) >= 0 ? 1.f : -1.f));
            if (k != eb) pB += bk * (comp(hB, k) * (dot(bk, -nEdge) >= 0 ? 1.f : -1.f));
        }
        float3 c1, c2;
        closestOnSegments(pA - ax * comp(hA, ea), pA + ax * comp(hA, ea),
                          pB - bx * comp(hB, eb), pB + bx * comp(hB, eb), c1, c2);
        m.count = 1; m.xA[0] = c1; m.xB[0] = c2; m.key[0] = (2u << 24) | (ea << 8) | eb;
        m.depth[0] = -sepEdge; m.normalAB = nEdge;
        return true;
    }
    // Face: reference box owns the best face, incident box is clipped onto it.
    bool refIsA = faceOwner == 0;
    float3 R0 = refIsA ? A0 : B0, R1 = refIsA ? A1 : B1, R2 = refIsA ? A2 : B2;
    float3 I0 = refIsA ? B0 : A0, I1 = refIsA ? B1 : A1, I2 = refIsA ? B2 : A2;
    float3 hR = refIsA ? hA : hB, hI = refIsA ? hB : hA;
    float3 cR = refIsA ? cA : cB, cI = refIsA ? cB : cA;
    float3 refN = refIsA ? nFace : -nFace;   // outward from the reference box toward the other
    uint incAxis = 0; float bestDot = -1;
    [unroll] for (uint k2 = 0; k2 < 3; ++k2) {
        float dd = abs(dot(axisOf(I0, I1, I2, k2), refN));
        if (dd > bestDot) { bestDot = dd; incAxis = k2; }
    }
    float3 ia3 = axisOf(I0, I1, I2, incAxis);
    float3 incN = dot(ia3, refN) > 0 ? -ia3 : ia3;
    float3 incC = cI + incN * comp(hI, incAxis);
    uint u = (incAxis + 1) % 3, v = (incAxis + 2) % 3;
    float3 iu = axisOf(I0, I1, I2, u) * comp(hI, u), iv = axisOf(I0, I1, I2, v) * comp(hI, v);
    float3 poly[8]; uint ids[8];
    poly[0] = incC + iu + iv; poly[1] = incC - iu + iv; poly[2] = incC - iu - iv; poly[3] = incC + iu - iv;
    ids[0] = 0; ids[1] = 1; ids[2] = 2; ids[3] = 3;
    [unroll] for (uint z = 4; z < 8; ++z) { poly[z] = 0; ids[z] = 0; }
    uint count = 4;
    uint ru = (faceAxis + 1) % 3, rv = (faceAxis + 2) % 3;
    float3 su = axisOf(R0, R1, R2, ru), sv = axisOf(R0, R1, R2, rv);
    float eu = comp(hR, ru), ev = comp(hR, rv);
    clipPlane(poly, ids, count,  su, dot(cR,  su) + eu, 0);
    if (count) clipPlane(poly, ids, count, -su, dot(cR, -su) + eu, 1);
    if (count) clipPlane(poly, ids, count,  sv, dot(cR,  sv) + ev, 2);
    if (count) clipPlane(poly, ids, count, -sv, dot(cR, -sv) + ev, 3);
    if (!count) return false;
    float3 refC = cR + refN * comp(hR, faceAxis);
    float3 pa[8], pb[8]; float dist[8]; uint kept[8]; uint keptCount = 0;
    [loop] for (uint c = 0; c < count; ++c) {
        float dd = dot(poly[c] - refC, refN);
        if (dd <= speculative) {
            pb[keptCount] = poly[c];
            pa[keptCount] = poly[c] - refN * dd;
            dist[keptCount] = dd;
            kept[keptCount] = ids[c];
            ++keptCount;
        }
    }
    if (!keptCount) return false;
    uint keyBase = ((refIsA ? 0u : 1u) << 24) | (faceAxis << 16) | (incAxis << 8);
    keepDeepest4(pa, pb, dist, kept, keptCount, refN, m, keyBase, refIsA);
    m.normalAB = nFace;
    return m.count > 0;
}

bool boxGround(float3 cA, float4 qA, float3 hA, float speculative, out Manifold m) {
    m = (Manifold)0;
    float3 A0, A1, A2;
    axes(qA, A0, A1, A2);
    float3 pa[8], pb[8]; float dist[8]; uint ids[8]; uint n = 0;
    [unroll] for (uint c = 0; c < 8; ++c) {
        float3 s = float3((c & 1u) ? 1 : -1, (c & 2u) ? 1 : -1, (c & 4u) ? 1 : -1);
        float3 p = cA + A0 * (s.x * hA.x) + A1 * (s.y * hA.y) + A2 * (s.z * hA.z);
        if (p.y < speculative) {
            pb[n] = float3(p.x, 0, p.z);     // reference (ground) point
            pa[n] = p;                       // incident (box) point
            dist[n] = p.y; ids[n] = c; ++n;
        }
    }
    if (!n) return false;
    // keepDeepest4 treats pa as the reference-face point; here the ground is the reference.
    keepDeepest4(pb, pa, dist, ids, n, float3(0, 1, 0), m, 3u << 24, false);
    m.normalAB = float3(0, -1, 0);   // from A (box) toward B (ground)
    return true;
}

float effectiveMass(Body A, uint b) {
    // Root UAVs have no bounds check: never load bodies[GROUND], even in a select.
    float ma = still(A) ? 0.f : A.x.w, mb = 0.f;
    if (b != GROUND) { Body o = bodies[b]; if (!still(o)) mb = o.x.w; }
    return (ma > 0.f && mb > 0.f) ? ma * mb / (ma + mb) : max(max(ma, mb), A.x.w);
}

// Candidate contacts of one body pair, gathered over every sub-box pair.
struct Gathered {
    float3 xA[CONTACTS_PER_PAIR];
    float3 xB[CONTACTS_PER_PAIR];
    float3 n[CONTACTS_PER_PAIR];      // from B toward A
    float depth[CONTACTS_PER_PAIR];
    uint key[CONTACTS_PER_PAIR];
    uint count;
};
// Keep the deepest CONTACTS_PER_PAIR candidates.
void gather(inout Gathered g, Manifold m, uint subKey) {
    [unroll] for (uint c = 0; c < BOX_CONTACTS; ++c) {
        uint at = g.count;
        bool take = c < m.count;
        if (take && g.count >= CONTACTS_PER_PAIR) {
            at = 0;
            [unroll] for (uint q = 1; q < CONTACTS_PER_PAIR; ++q) if (g.depth[q] < g.depth[at]) at = q;
            take = g.depth[at] < m.depth[c];
        } else if (take) {
            ++g.count;
        }
        // Write through a select so every array index stays compile-time.
        [unroll] for (uint w = 0; w < CONTACTS_PER_PAIR; ++w) {
            if (take && w == at) {
                g.xA[w] = m.xA[c]; g.xB[w] = m.xB[c]; g.n[w] = -m.normalAB;
                g.depth[w] = m.depth[c]; g.key[w] = m.key[c] ^ subKey;
            }
        }
    }
}
uint subPairKey(uint sa, uint sb) { return ((sa * 73856093u) ^ (sb * 19349663u)) & 0x00ffffffu; }

// AI_NAV_PHYSICS_GPU_TERRAIN. Box against the heightfield: every corner
// against the ground under it (its own normal), then every grid vertex that
// pokes into the box (ridges and crater rims narrower than the box).
void gatherOne(inout Gathered g, float3 onBox, float3 onGround, float3 upNormal, float depth, uint key) {
    Manifold m = (Manifold)0;
    m.count = 1; m.xA[0] = onBox; m.xB[0] = onGround; m.depth[0] = depth; m.key[0] = key;
    m.normalAB = -upNormal;
    gather(g, m, 0u);
}
// A corner beside a ledge can see a plateau whose back faces the box.
// In that case look for a point of the original front triangle inside
// the actual oriented box. Use a supporting box face, never a lift to
// the far side of the ledge. Grid vertices alone miss thin beams.
bool bankFace(float2 xz, float3 c, float3 x, float3 y, float3 z, float3 hBox, float3 normal,
              out float3 contact, out float3 push, out float pen, out uint face) {
    float2 f = (xz - float2(terrain[0], terrain[2])) / terrain[3];
    uint nx = asuint(terrain[4]);
    uint2 cell = min((uint2)f, uint2(nx, asuint(terrain[5])) - 2u);
    uint2 side = f.y - cell.y >= f.x - cell.x ? uint2(0, 1) : uint2(1, 0);
    float3 a = terrainPoint(cell.x, cell.y, nx);
    float3 b = terrainPoint(cell.x + side.x, cell.y + side.y, nx);
    float3 d = terrainPoint(cell.x + 1u, cell.y + 1u, nx);
    contact = closestOnTriangle(c, a, b, d);
    float3 delta = contact - c;
    float3 local = float3(dot(delta, x), dot(delta, y), dot(delta, z));
    pen = 1e30f;
    push = 0;
    face = 0u;
    if (any(abs(local) >= hBox)) return false;
    [unroll] for (uint k = 0; k < 3; ++k) {
        float3 axis = axisOf(x, y, z, k);
        float3 away = comp(local, k) > 0.f ? -axis : axis;
        float depth = comp(hBox, k) - abs(comp(local, k));
        // The triangle must be entirely on the far side of the
        // separating plane after the move. Exclude tangential axes.
        if (away.y <= -.2f || dot(away, normal) <= 1e-5f || depth >= pen) continue;
        float far = max(dot(a-contact,away), max(dot(b-contact,away),dot(d-contact,away)));
        if (far > .001f) continue;
        pen = depth;
        push = away;
        face = 2u*k + (comp(local,k) > 0.f ? 1u : 0u);
    }
    return pen < 1e29f;
}
void boxTerrain(float3 cA, float4 qA, float3 hA, float spec, uint subKey, inout Gathered g) {
    float3 A0, A1, A2;
    axes(qA, A0, A1, A2);
    // The heightfield is a surface, as Jolt's HeightFieldShape: a box wholly
    // below it (a building inside the mountain, under an overhang the grid
    // cannot show) does not touch it. Only a box that crosses it gets contacts.
    float highest = -1e30f;
    [unroll] for (uint c0 = 0; c0 < 8; ++c0) {
        float3 s0 = float3((c0 & 1u) ? 1 : -1, (c0 & 2u) ? 1 : -1, (c0 & 4u) ? 1 : -1);
        float3 p0 = cA + A0 * (s0.x * hA.x) + A1 * (s0.y * hA.y) + A2 * (s0.z * hA.z);
        float y0; float3 n0;
        if (groundAt(p0.xz, y0, n0)) highest = max(highest, (p0.y - y0) * n0.y);
        else highest = 1e30f;   // off the grid: no ground there, keep testing the rest
    }
    if (highest < -spec) return;
    [loop] for (uint c = 0; c < 8; ++c) {
        float3 s = float3((c & 1u) ? 1 : -1, (c & 2u) ? 1 : -1, (c & 4u) ? 1 : -1);
        float3 p = cA + A0 * (s.x * hA.x) + A1 * (s.y * hA.y) + A2 * (s.z * hA.z);
        float y; float3 n;
        if (!groundAt(p.xz, y, n)) continue;
        float dist = (p.y - y) * n.y;   // distance to the triangle's plane
        if (dist >= spec) continue;
        // One-sided, as Jolt's heightfield (back faces ignored): a box whose
        // centre is behind this triangle does not collide with it. A piece
        // set into the mountain is held by its joints, not pushed out.
        if (dot(cA - float3(p.x, y, p.z), n) < 0.f) continue;
        float3 onGround = p - n * dist, up = n;
        float depth = -dist;
        uint feature = 3u;
        if (dist < -0.3f * terrain[3] || n.y < 0.7f) {
            // Deep or steep: the corner may be beside a wall, not under the
            // rim. Push it out to the nearest surface point instead.
            float3 q = nearestGround(p);
            float3 e = q - p;
            float l = length(e);
            if (p.y < y && l > 1e-5f) {
                // The closest point can be on another triangle. Repeat
                // the sidedness test with the actual separating direction.
                [branch] if (dot(cA - q, e) < 0.f) {
                    uint face;
                    if (!bankFace(p.xz, cA, A0, A1, A2, hA, n, onGround, up, depth, face)) continue;
                    p = onGround - up * depth;
                    feature = 8u + face; // do not reuse the old corner's friction anchor
                } else { up = e / l; onGround = q; depth = l; }
            }
        }
        gatherOne(g, p, onGround, up, depth, ((feature << 24) | c) ^ subKey);
    }
    float3 ext = abs(A0) * hA.x + abs(A1) * hA.y + abs(A2) * hA.z;
    uint2 g0, g1, st;
    if (!terrainSpan(cA.xz - ext.xz, cA.xz + ext.xz, g0, g1, st)) return;
    uint nx = asuint(terrain[4]);
    float pitch = terrain[3];
    [loop] for (uint z = g0.y; z <= g1.y; z += st.y)
    [loop] for (uint x = g0.x; x <= g1.x; x += st.x) {
        float3 v = float3(terrain[0] + x * pitch, terrain[1] + terrainSample(x, z, nx), terrain[2] + z * pitch);
        float3 d = v - cA;
        if (abs(dot(d, A0)) >= hA.x || abs(dot(d, A1)) >= hA.y || abs(dot(d, A2)) >= hA.z) continue;
        // A ground vertex inside the box: push the box out through its
        // shallowest face, never one that would drive it into the ground.
        // Not if the box centre is behind the ground there (one-sided, as above).
        float yv; float3 nv;
        groundAt(v.xz, yv, nv);
        if (dot(cA - v, nv) < 0.f) continue;
        float3 l = float3(dot(d, A0), dot(d, A1), dot(d, A2));
        float pen = 1e30f;
        float3 n = float3(0, 1, 0);
        [unroll] for (uint k = 0; k < 3; ++k) {
            float3 ax = axisOf(A0, A1, A2, k);
            float3 away = comp(l, k) > 0 ? -ax : ax;   // box moves this way to clear the vertex
            float depthK = comp(hA, k) - abs(comp(l, k));
            if (away.y > -0.2f && depthK < pen) { pen = depthK; n = away; }
        }
        if (pen < 1e29f) gatherOne(g, v - n * pen, v, n, pen, ((4u << 24) | ((z * nx + x) & 0xffffffu)) ^ subKey);
    }
}

// AI_NAV_PHYSICS_GPU_ACTORS. Capsules: soldiers (Jolt's actor capsule) and
// the bone-fitted body of a giant. Each contact is a sphere on the segment
// against the other shape: both ends, plus the segment point nearest to it,
// so a capsule lying on a face rests on two points.
float3 capsuleAxis(float4 q) { return qrot(q, float3(0, 1, 0)); }
// Sphere (s, r) against a box: point on the box, normal box -> sphere, depth (> 0 overlap).
float sphereBox(float3 s, float r, float3 c, float4 q, float3 hb, out float3 onBox, out float3 n) {
    float3 A0, A1, A2;
    axes(q, A0, A1, A2);
    float3 d = s - c;
    float3 l = float3(dot(d, A0), dot(d, A1), dot(d, A2));
    float3 cl = clamp(l, -hb, hb);
    float3 nl;
    float depth;
    if (all(cl == l)) {   // centre inside: leave through the nearest face
        float3 gap = hb - abs(l);
        uint k = gap.x < gap.y ? (gap.x < gap.z ? 0u : 2u) : (gap.y < gap.z ? 1u : 2u);
        float sgn = comp(l, k) >= 0 ? 1.f : -1.f;
        nl = float3(k == 0 ? sgn : 0, k == 1 ? sgn : 0, k == 2 ? sgn : 0);
        cl = l + nl * comp(gap, k);
        depth = comp(gap, k) + r;
    } else {
        float3 dl = l - cl;
        float dist = length(dl);
        nl = dl / max(dist, 1e-9f);
        depth = r - dist;
    }
    n = A0 * nl.x + A1 * nl.y + A2 * nl.z;
    onBox = c + A0 * cl.x + A1 * cl.y + A2 * cl.z;
    return depth;
}
float3 clampToBox(float3 p, float3 c, float4 q, float3 hb) {
    float3 A0, A1, A2;
    axes(q, A0, A1, A2);
    float3 d = p - c;
    float3 l = clamp(float3(dot(d, A0), dot(d, A1), dot(d, A2)), -hb, hb);
    return c + A0 * l.x + A1 * l.y + A2 * l.z;
}
// capsuleIsA: the capsule is body A of the pair (normals in g point from B to A).
void capsuleBox(float3 cc, float4 qc, float r, float hl, float3 cb, float4 qb, float3 hb, float spec,
                bool capsuleIsA, uint subKey, inout Gathered g) {
    float3 ax = capsuleAxis(qc);
    float3 p0 = cc - ax * hl, p1 = cc + ax * hl;
    // Segment point nearest the box: a few alternating projections (convex, converges fast).
    float t = 0.5f;
    [unroll] for (uint it = 0; it < 4; ++it) {
        float3 q = clampToBox(lerp(p0, p1, t), cb, qb, hb);
        t = hl > 1e-6f ? saturate(dot(q - p0, p1 - p0) / dot(p1 - p0, p1 - p0)) : 0.5f;
    }
    float ts[3] = {0.f, 1.f, t};
    [unroll] for (uint k = 0; k < 3; ++k) {
        if (k == 2 && (t < 0.02f || t > 0.98f)) continue;   // same as an end
        float3 s = lerp(p0, p1, ts[k]);
        float3 onBox, n;
        float depth = sphereBox(s, r, cb, qb, hb, onBox, n);
        if (depth <= -spec) continue;
        float3 onSphere = s - n * r;
        uint key = ((5u << 24) | k) ^ subKey;
        if (capsuleIsA) gatherOne(g, onSphere, onBox, n, depth, key);
        else gatherOne(g, onBox, onSphere, -n, depth, key);
    }
}
void capsuleCapsule(float3 ca, float4 qa, float ra, float la, float3 cb, float4 qb, float rb, float lb, float spec,
                    uint subKey, inout Gathered g) {
    float3 axA = capsuleAxis(qa), axB = capsuleAxis(qb);
    float3 a0 = ca - axA * la, a1 = ca + axA * la, b0 = cb - axB * lb, b1 = cb + axB * lb;
    float3 sa[3], sb[3];
    closestOnSegments(a0, a1, b0, b1, sa[0], sb[0]);
    // The ends of A against B's segment: two points when they lie side by side.
    float3 eb = b1 - b0;
    float ebl = max(dot(eb, eb), 1e-12f);
    sa[1] = a0; sb[1] = b0 + eb * saturate(dot(a0 - b0, eb) / ebl);
    sa[2] = a1; sb[2] = b0 + eb * saturate(dot(a1 - b0, eb) / ebl);
    [unroll] for (uint k = 0; k < 3; ++k) {
        float3 d = sa[k] - sb[k];
        float dist = length(d);
        float depth = ra + rb - dist;
        if (depth <= -spec) continue;
        float3 n = dist > 1e-6f ? d / dist : float3(0, 1, 0);   // from B toward A
        gatherOne(g, sa[k] - n * ra, sb[k] + n * rb, n, depth, ((6u << 24) | k) ^ subKey);
    }
}
void capsuleGround(float3 cc, float4 qc, float r, float hl, float spec, uint subKey, inout Gathered g) {
    float3 ax = capsuleAxis(qc);
    if (terrainOn()) {   // a capsule wholly below the surface does not touch it (see boxTerrain)
        float highest = -1e30f;
        [unroll] for (uint k0 = 0; k0 < 2; ++k0) {
            float3 p0 = cc + ax * (k0 == 0 ? -hl : hl);
            float y0; float3 n0;
            highest = max(highest, groundAt(p0.xz, y0, n0) ? (p0.y - y0) * n0.y + r : 1e30f);
        }
        if (highest < -spec) return;
    }
    [unroll] for (uint k = 0; k < 2; ++k) {
        float3 p = cc + ax * (k == 0 ? -hl : hl);
        float y; float3 n;
        if (!groundAt(p.xz, y, n)) continue;
        float dist = (p.y - y) * n.y;
        float depth = r - dist;
        if (depth <= -spec) continue;
        if (terrainOn() && dist < 0.f) continue;   // sphere centre behind the ground: one-sided, as boxTerrain
        gatherOne(g, p - n * r, p - n * dist, n, depth, ((7u << 24) | k) ^ subKey);
    }
}

#ifdef RIGID_SLICE
// AI_NAV_FRACTURE_SLICE. Two parts of one cut meet on its plane. Their boxes are
// those of the lattice, steps that catch in each other; the stone was cut clean.
// So the boxes of the one that the plane runs through give the corners of its
// face, and those that have the other part behind them carry.
bool inBody(Body b, float3 p) {
    float3 l = qrot(qconj(b.q0), p - b.x0.xyz);
    [loop] for (uint s = nextBox(b, 0u, l, .03f); s < b.shape.y; s = nextBox(b, s + 1u, l, .03f)) {
        uint i = b.shape.x + s;
        if (all(abs(l - shapes[2 * i].xyz) < shapes[2 * i + 1].xyz + .03f)) return true;
    }
    return false;
}
// up: the normal of the face of O in the world; side +1: F lies above it.
void cutFace(Body F, float4 plane, Body O, float3 up, float3 on, float side, float behind, bool firstIsA, float spec,
             uint sub, inout Gathered g, inout float far[CONTACTS_PER_PAIR]) {
    float reach = O.half.w + behind;
    const float3 toO = qrot(qconj(F.q0), O.x0.xyz - F.x0.xyz);
    [loop] for (uint s = nextBox(F, 0u, toO, reach); s < F.shape.y; s = nextBox(F, s + 1u, toO, reach)) {
        [branch] if ((F.shape.z & FLAG_GROUPS) && (s & 15u) == 0u) {   // sixteen that the plane does not run through
            uint gi = groupsAt(F) + (s >> 4u);
            if (abs(dot(plane.xyz, shapes[2 * gi].xyz) - plane.w) > dot(abs(plane.xyz), shapes[2 * gi + 1].xyz) + .001f) { s += 15u; continue; }
        }
        uint i = F.shape.x + s;
        float3 c = shapes[2 * i].xyz, e = shapes[2 * i + 1].xyz;
        if (abs(dot(plane.xyz, c) - plane.w) > dot(abs(plane.xyz), e) + .001f) continue;
        float3 cw = F.x0.xyz + qrot(F.q0, c) - O.x0.xyz;
        if (dot(cw, cw) > (reach + length(e)) * (reach + length(e))) continue;
        [loop] for (uint k = 0; k < 12u; ++k) {
            // Edge k: along axis k / 4, at one of the four corners across it.
            uint a = k >> 2u;
            float3 along = float3(a == 0u, a == 1u, a == 2u), w1 = float3(a != 0u, a == 0u, 0), w2 = 1 - along - w1;
            float3 base = c + e * (w1 * ((k & 1u) ? 1.f : -1.f) + w2 * ((k & 2u) ? 1.f : -1.f));
            float s0 = dot(plane.xyz, base - along * e) - plane.w, s1 = dot(plane.xyz, base + along * e) - plane.w;
            if ((s0 < 0) == (s1 < 0)) continue;
            float3 q = F.x0.xyz + qrot(F.q0, base + along * e * (2 * s0 / (s0 - s1) - 1));
            float gap = side * dot(q - on, up);
            if (gap > spec || gap < -1.5f) continue;
            float3 foot = q - up * (side * gap);
            if (!inBody(O, foot - up * (side * behind))) continue;
            // The farthest apart, so that it does not rock.
            float want = -gap + .02f * length(q - O.x0.xyz);
            uint at = g.count;
            if (at < CONTACTS_PER_PAIR) ++g.count;
            else {
                at = 0;
                [unroll] for (uint m = 1; m < CONTACTS_PER_PAIR; ++m) if (far[m] < far[at]) at = m;
                if (far[at] >= want) continue;
            }
            [unroll] for (uint w = 0; w < CONTACTS_PER_PAIR; ++w) if (w == at) {
                far[w] = want;
                g.xA[w] = firstIsA ? q : foot; g.xB[w] = firstIsA ? foot : q;
                g.n[w] = up * (firstIsA ? side : -side);
                g.depth[w] = -gap;
                g.key[w] = (((9u + (firstIsA ? 1u : 0u)) << 24) | k) ^ subPairKey(s, sub);
            }
        }
    }
}
bool cutPair(Body A, Body B, float spec, inout Gathered g) {
    if ((A.shape.z & B.shape.z & FLAG_CUT) == 0u) return false;
    uint a = A.shape.x + A.shape.y, b = B.shape.x + B.shape.y;
    float4 pa = shapes[2 * a], pb = shapes[2 * b], ma = shapes[2 * a + 1], mb = shapes[2 * b + 1];
    if (asuint(ma.x) != asuint(mb.x) || (A.x.w <= 0.f && B.x.w <= 0.f)) return false;
    float3 na = qrot(A.q0, pa.xyz), nb = qrot(B.q0, pb.xyz);
    // Once it tips over the edge it is a body like any other.
    if (dot(na, nb) < .975f) return false;
    float3 onA = A.x0.xyz + na * pa.w, onB = B.x0.xyz + nb * pb.w;
    // Which is above: the one that moves; of two that do, by where they lie.
    float side = dot(A.x0.xyz - onA, na) > dot(B.x0.xyz - onB, nb) ? 1.f : -1.f;
    float far[CONTACTS_PER_PAIR];
    [unroll] for (uint z = 0; z < CONTACTS_PER_PAIR; ++z) far[z] = -1e9f;
    cutFace(A, pa, B, nb, onB, side, mb.y, true, spec, 1u, g, far);
    cutFace(B, pb, A, na, onA, -side, ma.y, false, spec, 2u, g, far);
    return true;
}
#endif
void solveNarrow(uint slot) {
    if (slot >= bodyCount * PAIRS_PER_BODY || slot % PAIRS_PER_BODY >= pairCount(slot / PAIRS_PER_BODY)) return;
    Pair p = pairs[slot];
    if (p.b == EMPTY) return;
    uint i = slot / PAIRS_PER_BODY;
    Body A = bodies[i];
    Body B = (Body)0;
    bool ground = p.b == GROUND;
    if (!ground) B = bodies[p.b];
#ifdef RIGID_AUDIT
    bool solved = (activeColor & 0x80000000u) != 0;
    if (solved) {
        A.x0.xyz = A.x.xyz; A.q0 = A.q;
        B.x0.xyz = B.x.xyz; B.q0 = B.q;
    }
#endif
    ASKED(1u); WORK(2u);
    float smooth = 1.f;      // sawn stone on sawn stone: some 30 degrees (Barton & Choubey 1977)
    Gathered g = (Gathered)0;
    if (ground) {
        float spec = speculative + max(0.f, -A.v.y) * h;
        [loop] for (uint sa = 0; sa < A.shape.y; ++sa) {
            [branch] if ((A.shape.z & FLAG_GROUPS) && (sa & 15u) == 0u && terrainOn()) {
                // Sixteen that are all above the ground, if every sample below them was read.
                uint ga = groupsAt(A) + (sa >> 4u);
                float3 cg = A.x0.xyz + qrot(A.q0, shapes[2 * ga].xyz);
                float rg = length(shapes[2 * ga + 1].xyz);
                uint2 g0, g1, st;
                if (terrainSpan(cg.xz - rg, cg.xz + rg, g0, g1, st) && all(st == 1u) && cg.y - rg > groundTop(cg, rg) + spec) { sa += 15u; continue; }
            }
            uint ia = A.shape.x + sa;
            float4 sa4 = shapes[2 * ia];
            float3 ca = A.x0.xyz + qrot(A.q0, sa4.xyz);
            float3 ha = shapes[2 * ia + 1].xyz;
            if (sa4.w == SHAPE_CAPSULE) {
                if (ca.y - ha.x - ha.y > groundTop(ca, ha.x + ha.y) + spec) continue;
                capsuleGround(ca, A.q0, ha.x, ha.y, spec, subPairKey(sa, 0), g);
                continue;
            }
            WORK(4u);
            if (terrainOn()) {
                if (ca.y - length(ha) > groundTop(ca, length(ha)) + spec) continue;
                boxTerrain(ca, A.q0, ha, spec, subPairKey(sa, 0), g);
                continue;
            }
            if (ca.y - length(ha) > spec) continue;
            Manifold m;
            if (boxGround(ca, A.q0, ha, spec, m)) gather(g, m, subPairKey(sa, 0));
        }
    } else if ((debugFlags & 1u) == 0u) {
        float spec = speculative + length(A.v.xyz - B.v.xyz) * h;
        uint parts = A.shape.y;
#ifdef RIGID_SLICE
        if (cutPair(A, B, spec, g)) { parts = 0u; smooth = .8f; }
#endif
        const float3 toB0 = qrot(qconj(A.q0), B.x0.xyz - A.x0.xyz);
        [loop] for (uint sa = nextBox(A, 0u, toB0, B.half.w + spec); sa < parts; sa = nextBox(A, sa + 1u, toB0, B.half.w + spec)) {
            uint ia = A.shape.x + sa;
            float4 sa4 = shapes[2 * ia];
            float3 ca = A.x0.xyz + qrot(A.q0, sa4.xyz);
            float3 ha = shapes[2 * ia + 1].xyz;
            float ra = shapeReach(float4(ha, 0), sa4.w);
            // This sub-shape against B's bounding sphere first: a city part of
            // dozens of boxes would otherwise test every pair of sub-shapes.
            float3 toB = B.x0.xyz - ca;
            float rb = ra + B.half.w + spec;
            if (dot(toB, toB) > rb * rb) continue;
            const float3 inB = qrot(qconj(B.q0), -toB);
            [loop] for (uint sb = nextBox(B, 0u, inB, ra + spec); sb < B.shape.y; sb = nextBox(B, sb + 1u, inB, ra + spec)) {
                uint ib = B.shape.x + sb;
                float4 sb4 = shapes[2 * ib];
                float3 cb = B.x0.xyz + qrot(B.q0, sb4.xyz);
                float3 hb = shapes[2 * ib + 1].xyz;
                float r = ra + shapeReach(float4(hb, 0), sb4.w) + spec;
                float3 dd = cb - ca;
                if (dot(dd, dd) > r * r) continue;   // bounding-sphere reject before the narrow test
                uint key = subPairKey(sa, sb);
                WORK(6u);
                bool capA = sa4.w == SHAPE_CAPSULE, capB = sb4.w == SHAPE_CAPSULE;
                if (capA && capB) capsuleCapsule(ca, A.q0, ha.x, ha.y, cb, B.q0, hb.x, hb.y, spec, key, g);
                else if (capA) capsuleBox(ca, A.q0, ha.x, ha.y, cb, B.q0, hb, spec, true, key, g);
                else if (capB) capsuleBox(cb, B.q0, hb.x, hb.y, ca, A.q0, ha, spec, false, key, g);
                else {
                    Manifold m;
                    if (boxBox(ca, A.q0, ha, cb, B.q0, hb, spec, m)) gather(g, m, key);
                }
            }
        }
    }
#ifdef RIGID_AUDIT
    // Rebuild the manifold at the solved pose. A projected anchor may
    // have slid off an edge, changed sub-box or crossed a terrain seam.
    // Compare the deepest point per *pair*, even for an empty manifold.
    // Return before touching support, warm start, velocity or contact state.
    if (solved) {
        uint kind = ground ? 0u : (kinematic(A)||kinematic(B)) ? 1u :
                    (A.x.w<=0.f || B.x.w<=0.f) ? 2u : 3u;
        uint base = STAT_SOLVED + kind;
        float before = 0, after = 0;
        [loop]for(uint j=0;j<p.count;++j)before=max(before,contacts[p.start+j].n.w);
        [loop]for(uint k=0;k<g.count;++k)after=max(after,g.depth[k]);
        if(p.count)InterlockedAdd(stats[base],1u);
        if(before>.05f)InterlockedAdd(stats[base+4u],1u);
        if(after>.05f){
            uint who=(ground||A.x.w>0.f)?i:p.b;
            uint peak=auditKey(uint(round(after*100.f)),who);
            InterlockedAdd(stats[base+8u],1u);
            InterlockedMax(stats[base+20u],peak);
            if(before<=.05f){
                InterlockedAdd(stats[base+12u],1u);
                InterlockedMax(stats[base+28u],peak);
            }else if(after>before+.01f)InterlockedAdd(stats[base+16u],1u);
            if(after>before)InterlockedMax(stats[base+24u],auditKey(uint(round((after-before)*100.f)),who));
        }
        return;
    }
#endif
    if (g.count && ground) InterlockedOr(bodies[i].shape.z, FLAG_GROUND_TOUCH);
    // AI_NAV_PHYSICS_GPU_PACK: the most vertical static support of each moving
    // body (FractureDynamics contact listener: normal up > 0.48 against a static
    // body; ties go to the lower base). Static: terrain, city parts, packed rubble.
    if (g.count && packing != 0u) {
        float upA = -1, upB = -1;
        [loop] for (uint c = 0; c < g.count; ++c) { upA = max(upA, g.n[c].y); upB = max(upB, -g.n[c].y); }
        bool staticA = A.x.w <= 0.f || packed(A), staticB = ground || B.x.w <= 0.f || packed(B);
        if (upA > 0.48f && staticB && !staticA && !kinematic(A)) {
            uint code = ground ? 0u : p.b + 1u;
            InterlockedMax(packs[PACK_STRIDE * i], (uint(saturate(upA) * 1023.f) << 22) | (0x3fffffu - min(code, 0x3fffffu)));
        }
        if (!ground && upB > 0.48f && staticA && !staticB && !kinematic(B)) {
            uint code = i + 1u;
            InterlockedMax(packs[PACK_STRIDE * p.b], (uint(saturate(upB) * 1023.f) << 22) | (0x3fffffu - min(code, 0x3fffffu)));
        }
    }
    // Actors standing on something (Jolt: normal up > 0.48, the other static or not falling fast).
    if (g.count && ((A.shape.z | B.shape.z) & FLAG_NO_ROTATION)) {
        float upA = -1, upB = -1;
        [loop] for (uint c = 0; c < g.count; ++c) { upA = max(upA, g.n[c].y); upB = max(upB, -g.n[c].y); }
        if ((A.shape.z & FLAG_NO_ROTATION) && upA > 0.48f && (ground || still(B) || kinematic(B) || B.v.y > -1.5f))
            InterlockedOr(bodies[i].shape.z, FLAG_SUPPORTED);
        if (!ground && (B.shape.z & FLAG_NO_ROTATION) && upB > 0.48f && (still(A) || A.v.y > -1.5f))
            InterlockedOr(bodies[p.b].shape.z, FLAG_SUPPORTED);
    }
    if (!g.count) { p.count = 0; pairs[slot] = p; return; }
    USEFUL(1u); WORK(4u + 2u * g.count);
#ifdef RIGID_AUDIT
    if (auditSphereOnly() && !ground) {
        InterlockedAdd(stats[STAT_AUDIT+25u],1u);
        if (!overlapBounds(A,B) || !overlapParts(A,B)) InterlockedAdd(stats[STAT_AUDIT+27u],1u);
    }
#endif
    uint start;
    InterlockedAdd(stats[10], g.count, start);
    if (start + g.count > contactCapacity) { InterlockedAdd(stats[11], 1u); p.count = 0; pairs[slot] = p; return; }
    p.start = start;
    p.count = g.count;
    float meff = effectiveMass(A, p.b);
    float kFloor = kMin * meff;
    // A new contact starts stiff enough to stop the closing motion within this
    // step (comparable to the inertia term m/h^2), instead of ramping from ~0.
    float kNew = max(kFloor, kStart * meff / (h * h));
    // A kinematic body never gives way: a contact with it has to stop the
    // other body within this step on its own (the giant pushes, debris
    // caught between it and a pile must not end up inside it).
    if (!ground && (kinematic(A) || kinematic(B))) kNew *= KINEMATIC_STIFFNESS;
    // Warm start from the same partner in the previous step.
    uint prev = EMPTY;
    [loop] for (uint s = 0; s < PAIRS_PER_BODY; ++s) {
        uint pb = pairsPrev[i * PAIRS_PER_BODY + s].b;
        if (pb == p.b) { prev = i * PAIRS_PER_BODY + s; break; }
        if (pb == EMPTY) break;
    }
    uint prevCount = 0, prevStart = 0;
    // Clamp: a stale or uninitialised count or start must never drive a loop or an access.
    // A body added since the last step may sit in a reused slot: the previous
    // contacts under that slot belong to the old body (AI_NAV_PHYSICS_GPU_EDITS).
    bool fresh = (A.shape.z & FLAG_FRESH) != 0u || (!ground && (B.shape.z & FLAG_FRESH) != 0u);
    if (prev != EMPTY && (debugFlags & 2u) == 0u && !fresh) {
        Pair old = pairsPrev[prev];
        prevCount = min(old.count, (uint)CONTACTS_PER_PAIR);
        prevStart = old.start;
        if (prevStart + prevCount > contactCapacity) prevCount = 0;
    }
    float4 qAc = qconj(A.q0), qBc = qconj(B.q0);
    float deepest = 0;
    float3 deepestN = 0;   // normal of the deepest contact, for the push-out below
#ifdef RIGID_REST_LOADS
    float press = 0, spread = 0;
    float3 force = 0, centre = 0;
#endif
    [loop] for (uint c = 0; c < g.count; ++c) {
        Contact k = (Contact)0;
        float3 n = g.n[c], t1, t2;
        if (g.depth[c] > deepest) deepestN = n;
        orthonormal(n, t1, t2);
        float3 rA = qrot(qAc, g.xA[c] - A.x0.xyz);
        float3 rB = ground ? g.xB[c] : qrot(qBc, g.xB[c] - B.x0.xyz);
        float3 lambda = 0, kk = float3(kNew, kFloor, kFloor);
        bool stick = false;
        [loop] for (uint e = 0; e < prevCount; ++e) {
            Contact old = contactsPrev[prevStart + e];
            if (asuint(old.rA.w) == g.key[c]) {
                lambda = alpha * gamma * old.lambda.xyz;
                kk = clamp(gamma * old.k.xyz, kFloor, kMax);
                stick = old.rB.w > 0.5f;
                if (stick) { rA = old.rA.xyz; rB = old.rB.xyz; }
                break;
            }
        }
        float3 wA = A.x0.xyz + qrot(A.q0, rA);
        float3 wB = ground ? rB : B.x0.xyz + qrot(B.q0, rB);
        float3 dpos = wA - wB;
        k.rA = float4(rA, asfloat(g.key[c]));
        k.rB = float4(rB, stick ? 1.f : 0.f);
        // Closing speed at the contact at the step start (n points from B to A).
        float3 pc = 0.5f * (g.xA[c] + g.xB[c]);
#ifdef RIGID_REST_LOADS
        {
            float w = max(0.f, -lambda.x);
            float3 d = pc - g.xA[0];
            press += w; centre += w * d; spread += w * dot(d, d);
            force += lambda.x * n + lambda.y * t1 + lambda.z * t2;   // on B
        }
#endif
        float3 va = A.v.xyz + cross(A.w.xyz, pc - A.x0.xyz);
        float3 vb = ground ? (float3)0 : B.v.xyz + cross(B.w.xyz, pc - B.x0.xyz);
        // A stuck ground anchor stores a world point. Keep its tangential
        // displacement for static friction, but an edited heightfield can
        // move through that point. Normal clearance belongs to the current
        // triangle. Otherwise gravity keeps solving toward the old floor
        // while position-only depenetration pushes toward the new one.
        float separation = ground && stick && terrainOn() ? -g.depth[c] : dot(n, dpos);
        k.C0 = float4(separation + slop, dot(t1, dpos), dot(t2, dpos), max(0.f, -dot(va - vb, n)));
        k.lambda = float4(lambda, 0);
        k.k = float4(kk, 0);
        k.n = float4(n, 0);
#ifdef RIGID_AUDIT
        k.n.w = g.depth[c]; // normal math uses xyz, w holds the original geometric depth
#endif
        contacts[start + c] = k;
        deepest = max(deepest, g.depth[c]);
        if (g.depth[c] > 0.05f) InterlockedAdd(stats[7], 1u);
    }
#ifdef RIGID_AUDIT
    // Contacts seen by the narrow phase before a solve, including
    // initial overlap and only the last substep of each readback.
    uint kind = ground ? 0u : (kinematic(A)||kinematic(B)) ? 1u :
                (A.x.w<=0.f || B.x.w<=0.f) ? 2u : 3u;
    InterlockedAdd(stats[STAT_AUDIT+kind],g.count);
    if (deepest>.05f) {
        uint deep=0;
        [loop]for(uint d=0;d<g.count;d++)deep+=g.depth[d]>.05f?1u:0u;
        uint who=(ground||A.x.w>0.f)?i:p.b;
        uint other=who==i?p.b:i;
        uint key=auditKey(uint(round(deepest*100.f)),who);
        InterlockedAdd(stats[STAT_AUDIT+4u+kind],deep);
        InterlockedMax(stats[STAT_AUDIT+8u+kind],key);
        if(fresh)InterlockedAdd(stats[STAT_AUDIT+12u],deep);
        if(jointCount(i) || (!ground && jointCount(p.b)))InterlockedAdd(stats[STAT_AUDIT+13u],deep);
        if(packed(A)||(!ground&&packed(B)))InterlockedAdd(stats[STAT_AUDIT+14u],deep);
        if(prevCount)InterlockedAdd(stats[STAT_AUDIT+15u],deep);
        if(!ground)InterlockedMax(stats[STAT_AUDIT+19u+kind],auditKey(key>>17u,other));
        bool direct=false;
        uint head = edges[jointRow(who)+1u];
        [loop]for(uint j=0;j<jointCount(who);++j){
            uint e;
            if(j<INLINE_EDGES)e=edges[inlineBase(jointRow(who))+j];
            else {e=incoming[head];head=incoming[head+1u];}
            uint2 ab=asuint(joints[1u+6u*e].xy);
            if ((ab.x==who?ab.y:ab.x)==other)direct=true;
        }
        if(direct)InterlockedAdd(stats[STAT_AUDIT+23u],deep);
    }
#endif
    // Position-only depenetration (AI_NAV_PHYSICS_GPU_RIGID): Jolt's Baumgarte
    // fraction of the deepest overlap beyond the allowed slop, split by inverse
    // mass, applied in Finish after the velocity is taken. Integer atomics: the
    // sum does not depend on order.
    {
        float corr = (debugFlags & 16u) != 0u ? 0.f : min(DEPEN_FRACTION * (deepest - slop), DEPEN_MAX);
        if (corr > 0.f) {
            float wa = frozen(A) || A.x.w <= 0.f ? 0.f : 1.f / A.x.w;
            float wb = (ground || frozen(B) || B.x.w <= 0.f) ? 0.f : 1.f / B.x.w;
            // A body held by connectors keeps its overlap: the connector holds it
            // (Jolt balances both in one position solve). Pushed here alone, the
            // connector pulls back with its full force and the glued group creeps.
            if (jointCount(i) != 0u || (!ground && jointCount(p.b) != 0u)) wa = wb = 0.f;
            if (wa + wb > 0.f) {
                float3 push = deepestN * (corr / (wa + wb));   // from B toward A
                if (wa > 0.f) {
                    int3 q = int3(round(push * wa / PUSH_UNIT));
                    InterlockedAdd(incoming[INCOMING_PUSH + 3u * i], asuint(q.x));
                    InterlockedAdd(incoming[INCOMING_PUSH + 3u * i + 1u], asuint(q.y));
                    InterlockedAdd(incoming[INCOMING_PUSH + 3u * i + 2u], asuint(q.z));
                }
                if (wb > 0.f) {
                    int3 q = int3(round(-push * wb / PUSH_UNIT));
                    InterlockedAdd(incoming[INCOMING_PUSH + 3u * p.b], asuint(q.x));
                    InterlockedAdd(incoming[INCOMING_PUSH + 3u * p.b + 1u], asuint(q.y));
                    InterlockedAdd(incoming[INCOMING_PUSH + 3u * p.b + 2u], asuint(q.z));
                }
            }
        }
    }
    // AI_NAV_PHYSICS_GPU_EVENTS: the impact of this pair, if any.
    {
        float best = 0, slip = 0;
        uint hit = 0;
        [loop] for (uint c = 0; c < g.count; ++c) {
            float3 pt = 0.5f * (g.xA[c] + g.xB[c]);
            float3 va = A.v.xyz + cross(A.w.xyz, pt - A.x0.xyz);
            float3 vb = ground ? 0 : B.v.xyz + cross(B.w.xyz, pt - B.x0.xyz);
            float closing = dot(va - vb, -g.n[c]);   // g.n points from B toward A
            float3 tangential = (va - vb) + g.n[c] * closing;
            slip = max(slip, dot(tangential, tangential));
            if (closing > best && g.depth[c] + closing * h >= -1e-4f) { best = closing; hit = c; }
        }
        // FractureDynamics' contact listener: polished or powdered stone slides
        // on an opened joint; friction falls with the slip speed squared. The
        // ground stays rough at any speed.
        p.slide = asuint(ground ? groundGrip(g.xB[0].xz) : smooth * (0.16f + 0.84f / (1.f + 0.82f * slip)));
        if (best >= EVENT_SPEED) {
            float3 pt = 0.5f * (g.xA[hit] + g.xB[hit]), nAB = -g.n[hit];
            float k = 0;
            [unroll] for (uint side = 0; side < 2; ++side) {
                if (side == 1 && ground) continue;
                Body o = B;
                if (side == 0) o = A;
                if (o.x.w <= 0.f) continue;
                float3 u = cross(pt - o.x0.xyz, nAB);
                float3x3 Ib = float3x3(o.inertia.x, o.inertiaOff.x, o.inertiaOff.y,
                                       o.inertiaOff.x, o.inertia.y, o.inertiaOff.z,
                                       o.inertiaOff.y, o.inertiaOff.z, o.inertia.z);
                float3 iu = qrot(o.q0, solveSym3(Ib, qrot(qconj(o.q0), u)));
                k += 1.f / o.x.w + dot(u, iu);
            }
            float J = k > 0 ? best / k : 0;
            if (J > 0) {
                uint e;
                InterlockedAdd(impact[0], 1u, e);
                InterlockedAdd(stats[12], uint(min(J * 10.f, 1e8f)));   // diagnostics: impulse this step, 0.1 t m/s
                if (e < impact[3]) {
                    Event ev;
                    ev.ab = uint4(i, p.b, stepIndex, 0);
                    ev.where = float4(pt, best);
                    ev.normal = float4(nAB, J);
                    events[e] = ev;
#ifdef RIGID_EVENT_PAGE
                    if (e == RIGID_EVENT_PAGE) impact[EVENT_PREDICATES] = 1u;
                    if (e == RIGID_EVENT_PAGE * 16u) impact[EVENT_PREDICATES + 2u] = 1u;
#endif
                } else InterlockedAdd(impact[1], 1u);
                // Dirty nodes: strongest impulse per body; the first hit lists the body once.
                [unroll] for (uint side2 = 0; side2 < 2; ++side2) {
                    uint who = side2 == 0 ? i : p.b;
                    if (who == GROUND) continue;
                    uint prior;
                    InterlockedMax(impact[4 + who], asuint(J), prior);
                    if (prior == 0u) {
                        uint d;
                        InterlockedAdd(impact[2], 1u, d);
                        impact[4 + slotCapacity + d] = who;
                    }
                }
            }
        }
    }
#ifdef RIGID_REST_LOADS
    // AI_NAV_FRACTURE_REST: the force between them in the last step, one step
    // in four. Whatever lies on a building, and all that a heavy body touches.
    // Not on the face of a cut: the few corners that carry there stand for all of it.
    if ((stepIndex & 3u) == 0u && press > 20.f && smooth == 1.f && !kinematic(A) && (ground || !kinematic(B))) {
        float ma = A.x.w, mb = ground ? 0.f : B.x.w;
        if (max(ma, mb) >= 60.f || (!ground && (ma <= 0.f) != (mb <= 0.f))) {
            uint e;
            InterlockedAdd(impact[0], 1u, e);
            if (e < impact[3]) {
                float total = max(length(force), 1.e-3f);
                centre /= press;
                Event ev;
                ev.ab = uint4(i, p.b, stepIndex, 1);
                ev.where = float4(g.xA[0] + centre, sqrt(max(0.f, spread / press - dot(centre, centre))));   // w: half its width
                ev.normal = float4(force / total, total / (alpha * gamma));                                  // kN
                events[e] = ev;
                if (e == RIGID_EVENT_PAGE) impact[EVENT_PREDICATES] = 1u;
                if (e == RIGID_EVENT_PAGE * 16u) impact[EVENT_PREDICATES + 2u] = 1u;
            } else InterlockedAdd(impact[1], 1u);
        }
    }
#endif
    pairs[slot] = p;
    InterlockedAdd(stats[4], g.count);
    InterlockedAdd(stats[6], 1u);
    InterlockedMax(stats[5], asuint(max(deepest, 0.f)));
    // Only a body solved this step needs its incoming list (colouring, solve).
    // A static or frozen partner (a city part under hundreds of fragments)
    // would overflow it, and which entries survive would depend on timing.
    if (!ground && !frozen(B)) appendEdge(contactRow(p.b),slot,start);
#ifdef RIGID_PAIR_LIST
    InterlockedAdd(colorData[WEIGHT + i], g.count);
    if (!ground && !frozen(B)) InterlockedAdd(colorData[WEIGHT + p.b], g.count);
#endif
}
#ifdef RIGID_PAIR_LIST
// AI_NAV_PHYSICS_GPU_SIFT. Half of the pairs have no contact: their boxes pass
// each other at an edge, or only the bounds of a body of many boxes meet. Test
// that first, by the fifteen axes of each two boxes; Narrow then clips faces
// for those that are left, all of them with work to do.
bool boxesMeet(Body A, Body B) {
    const float pad = speculative + length(A.v.xyz - B.v.xyz) * h + .002f;
    const float4 qa = qconj(A.q0);
    float3 x, y, z;   // B's axes as A sees them
    axes(qmul(qa, B.q0), x, y, z);
    const float3 u = abs(x), v = abs(y), w = abs(z), d = qrot(qa, B.x0.xyz - A.x0.xyz);
    const float3 lx = pad * sqrt(max(0.f, 1.f - x * x)), ly = pad * sqrt(max(0.f, 1.f - y * y)), lz = pad * sqrt(max(0.f, 1.f - z * z));
    const float3 all3 = u * B.half.x + v * B.half.y + w * B.half.z + pad;
    const bool bound = all(B.half.xyz > 0.f);
    const float3 whole = bound ? all3 : 1e9f;
    [loop] for (uint j = nextBox(A, 0u, d, whole); j < A.shape.y; j = nextBox(A, j + 1u, d, whole)) {
        const float4 ca = shapes[2u * (A.shape.x + j)];
        if (ca.w != SHAPE_BOX) return true;
        const float3 ha = shapes[2u * (A.shape.x + j) + 1u].xyz, to = d - ca.xyz;
        WORK(1u);
        if (bound && any(abs(to) > ha + all3)) continue;
        const float3 inB = -float3(dot(x, to), dot(y, to), dot(z, to)), wide = float3(dot(u, ha), dot(v, ha), dot(w, ha)) + pad;
        [loop] for (uint k = nextBox(B, 0u, inB, wide); k < B.shape.y; k = nextBox(B, k + 1u, inB, wide)) {
            const float4 cb = shapes[2u * (B.shape.x + k)];
            if (cb.w != SHAPE_BOX) return true;
            const float3 hb = shapes[2u * (B.shape.x + k) + 1u].xyz;
            const float3 t = to + x * cb.x + y * cb.y + z * cb.z;
            WORK(1u);
            if (any(abs(t) > ha + u * hb.x + v * hb.y + w * hb.z + pad)) continue;
            if (any(abs(float3(dot(x, t), dot(y, t), dot(z, t))) > hb + float3(dot(u, ha), dot(v, ha), dot(w, ha)) + pad)) continue;
            // Each axis of B with the three of A.
            if (any(abs(t.zxy * x.yzx - t.yzx * x.zxy) > ha.yzx * u.zxy + ha.zxy * u.yzx + hb.y * w + hb.z * v + lx + 1e-5f)) continue;
            if (any(abs(t.zxy * y.yzx - t.yzx * y.zxy) > ha.yzx * v.zxy + ha.zxy * v.yzx + hb.x * w + hb.z * u + ly + 1e-5f)) continue;
            if (any(abs(t.zxy * z.yzx - t.yzx * z.zxy) > ha.yzx * w.zxy + ha.zxy * w.yzx + hb.x * v + hb.y * u + lz + 1e-5f)) continue;
            return true;
        }
    }
    return false;
}
// The places of the list, group after group of one kind: pairs of single
// boxes, those with more, those with the ground. EMPTY fills up a group.
uint3 pairPlaces() {
    const uint one = (gridHead[PAIR_ITEMS + 2u] + THREADS - 1u) & ~(THREADS - 1u);
    const uint more = one + ((gridHead[PAIR_ITEMS + 3u] + THREADS - 1u) & ~(THREADS - 1u));
    return uint3(one, more, more + min(gridHead[PAIR_ITEMS + 1u], slotCapacity));
}
uint pairPlace(uint p, uint2 first) {
    if (p >= first.y) return gridHead[PAIR_GROUND + p - first.y];
    if (p >= first.x) return p - first.x < gridHead[PAIR_ITEMS + 3u] ? gridHead[PAIR_KEPT + PAIR_MAX - 1u - (p - first.x)] : EMPTY;
    return p < gridHead[PAIR_ITEMS + 2u] ? gridHead[PAIR_KEPT + p] : EMPTY;
}
uint pairStride() { return ((workStride() & 0x7fffffffu) * PAIR_LANES + THREADS - 1u) & ~(THREADS - 1u); }
#endif
[numthreads(THREADS, 1, 1)]
void Sift(uint tid : SV_DispatchThreadID) {
#ifdef RIGID_PAIR_LIST
    const uint others = min(gridHead[PAIR_ITEMS], PAIR_MAX), lanes = pairStride();
    [loop] for (uint at = tid; at < others; at += lanes) {
        const uint slot = gridHead[PAIR_ITEMS + 64u + at];
        const Body A = bodies[slot / PAIRS_PER_BODY], B = bodies[pairs[slot].b];
        const bool meet = boxesMeet(A, B), single = A.shape.y == 1u && B.shape.y == 1u;
        const uint one = meet && single ? 1u : 0u, more = meet && !single ? 1u : 0u;
        uint place;
        if (one) { InterlockedAdd(gridHead[PAIR_ITEMS + 2u], 1u, place); gridHead[PAIR_KEPT + place] = slot; }
        if (more) { InterlockedAdd(gridHead[PAIR_ITEMS + 3u], 1u, place); gridHead[PAIR_KEPT + PAIR_MAX - 1u - place] = slot; }
        USEFUL(one + more); ASKED(1u);
        BUSY(6u);
    }
#endif
}
[numthreads(THREADS, 1, 1)]
void Narrow(uint tid : SV_DispatchThreadID) {
#ifdef RIGID_PAIR_LIST
    const uint3 places = pairPlaces();
    const uint lanes = pairStride();
    [loop] for (uint at = tid; at < places.z; at += lanes) {
        const uint slot = pairPlace(at, places.xy);
        [branch] if (slot != EMPTY) solveNarrow(slot);
        BUSY(1u);
    }
    return;
#endif
#ifdef RIGID_AUDIT
    const uint stride = workStride() & 0x7fffffffu;
#else
    const uint stride = workStride();
#endif
    const uint owner = tid / PAIRS_PER_BODY;
    if (owner >= stride) return;
    const uint end = stats[PAIR_OWNERS];
    [loop] for (uint p = owner; p < end; p += stride) {
        uint i = gridHead[PAIR_LIST + p];
        solveNarrow(i * PAIRS_PER_BODY + tid % PAIRS_PER_BODY);
    }
}

// Determinism: incoming pairs arrive in atomic order. Sort each body's list
// so the solver always sums its contacts in the same order (same seed, same
// result, bit for bit).
void solveSortIncoming(uint i) {
    if (i >= bodyCount) return;
#ifdef RIGID_AUDIT
    uint totalIn=neighbourCount(i),totalJ=jointCount(i);
    if(totalIn)InterlockedMax(stats[STAT_AUDIT+18u],auditKey(totalIn,i));
    if(totalJ)InterlockedMax(stats[STAT_AUDIT+19u],auditKey(totalJ,i));
#endif
    uint n = sortEdges(contactRow(i));
    uint nj = sortEdges(jointRow(i));
    // The unconstrained AVBD minimum is the complete inertial target.
    // Predict intentionally warm-starts y using last step's support, so
    // commit y here even for a body which has only just lost its footing.
    if (n == 0 && nj == 0) {
        bool freeFlight = true;
        const uint pc = pairCount(i);
        [loop] for (uint s = 0; s < pc; ++s) {
            if (pairs[i * PAIRS_PER_BODY + s].count != 0u) { freeFlight = false; break; }
        }
        if (freeFlight) {
            bodies[i].x.xyz = bodies[i].y.xyz;
            return;
        }
    }
    uint index;
    InterlockedAdd(stats[SOLVE_SLOTS], 1u, index);
    gridHead[SOLVE_LIST + index] = i;
}
[numthreads(THREADS, 1, 1)]
void SortIncoming(uint tid : SV_DispatchThreadID) {
    const uint stride = workStride();
    if (tid >= stride) return;
    const uint end = stats[AWAKE_SLOTS];
    [loop] for (uint p = tid; p < end; p += stride) solveSortIncoming(gridHead[AWAKE_LIST + p]);
}

// Predict cleared the load counts. The next Loads is after Finish,
// so this word can collect wake requests without touching the poses that
// the other contact threads are still reading. x0.w is fixed this step.
void requestImpactWake(uint i) {
    uint previous;
    InterlockedOr(incoming[INCOMING_COUNT + i],1u,previous);
    if (previous == 0u) InterlockedAdd(stats[9],1u);
}
void solveWake(uint slot) {
    if (slot >= bodyCount * PAIRS_PER_BODY || slot % PAIRS_PER_BODY >= pairCount(slot / PAIRS_PER_BODY)) return;
    Pair p = pairs[slot];
    if (p.b == EMPTY || p.b == GROUND || !p.count) return;
    uint a = slot / PAIRS_PER_BODY;
    Body A = bodies[a], B = bodies[p.b];
    if (asleep(A) && !packed(A) && A.x.w > 0.f && mover(B) && length(B.v.xyz) > wakeSpeed) requestImpactWake(a);
    if (asleep(B) && !packed(B) && B.x.w > 0.f && mover(A) && length(A.v.xyz) > wakeSpeed) requestImpactWake(p.b);
}
[numthreads(THREADS, 1, 1)]
void Wake(uint tid : SV_DispatchThreadID) {
#ifdef RIGID_PAIR_LIST
    // Only a pair of two bodies can wake one.
    const uint others = min(gridHead[PAIR_ITEMS], PAIR_MAX), lanes = pairStride();
    [loop] for (uint at = tid; at < others; at += lanes) solveWake(gridHead[PAIR_ITEMS + 64u + at]);
    return;
#endif
    const uint stride = workStride();
    const uint owner = tid / PAIRS_PER_BODY;
    if (owner >= stride) return;
    const uint end = stats[PAIR_OWNERS];
    [loop] for (uint p = owner; p < end; p += stride) {
        uint i = gridHead[PAIR_LIST + p];
        solveWake(i * PAIRS_PER_BODY + tid % PAIRS_PER_BODY);
    }
}

// ---------------------------------------------------------------- colouring
// Speculative greedy colouring: pick the lowest colour no coloured neighbour
// uses, then the lower index wins a tie with an uncoloured neighbour.
// Jones-Plassmann priority: a hash of the index, not the index itself. With
// "lower index wins", a chain (a jointed tower) gets one more body per round
// and runs out of rounds; random priorities colour it in O(log n) rounds.
uint colourPriority(uint i) {
    uint x = i * 0x9E3779B1u;
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x;
}
bool beats(uint a, uint b) {   // does a keep its tentative colour against b?
    uint pa = colourPriority(a), pb = colourPriority(b);
    return pa < pb || (pa == pb && a < b);
}

void solveColorPick(uint i) {
    if (i >= bodyCount) return;
    if (colorData[0u + i] != UNCOLORED || frozen(bodies[i])) { colorData[TENTATIVE + i] = UNCOLORED; return; }
    uint used = 0;
    [loop] for (uint s = 0; s < PAIRS_PER_BODY; ++s) {
        Pair p = pairs[i * PAIRS_PER_BODY + s];
        if (p.b == EMPTY) break;
        if (p.b == GROUND || !p.count) continue;
        uint c = colorData[0u + p.b];
        if (c < 32) used |= 1u << c;
    }
    uint inCount = neighbourCount(i);
    [loop] for (uint e = 0; e < inCount; ++e) {
        uint c = colorData[0u + edges[edgeBase(contactRow(i)) + e] / PAIRS_PER_BODY];
        if (c < 32) used |= 1u << c;
    }
    uint nj = jointCount(i);
    [loop] for (uint q = 0; q < nj; ++q) {
        uint e = edges[edgeBase(jointRow(i)) + q];
        uint4 j0 = asuint(joints[1u + 6u * e]);
        uint other = j0.x == i ? j0.y : j0.x;
        if (other == GROUND) continue;
        uint c = colorData[0u + other];
        if (c < 32) used |= 1u << c;
    }
    uint pick = firstbitlow(~used);
    // Colour colorLimit-1 is reserved for bodies no round could colour.
    colorData[TENTATIVE + i] = pick < colorLimit - 1u ? pick : UNCOLORED;
}
[numthreads(THREADS, 1, 1)]
void ColorPick(uint tid : SV_DispatchThreadID) {
    const uint stride = workStride();
    if (tid >= stride) return;
    const uint end = stats[SOLVE_SLOTS];
    [loop] for (uint p = tid; p < end; p += stride) solveColorPick(gridHead[SOLVE_LIST + p]);
}

void solveColorCommit(uint i) {
    if (i >= bodyCount) return;
    uint t = colorData[TENTATIVE + i];
    if (t == UNCOLORED) return;
    bool conflict = false;
    [loop] for (uint s = 0; s < PAIRS_PER_BODY && !conflict; ++s) {
        Pair p = pairs[i * PAIRS_PER_BODY + s];
        if (p.b == EMPTY) break;
        if (p.b == GROUND || !p.count) continue;
        conflict = colorData[TENTATIVE + p.b] == t && beats(p.b, i);
    }
    uint inCount = neighbourCount(i);
    [loop] for (uint e = 0; e < inCount && !conflict; ++e) {
        uint a = edges[edgeBase(contactRow(i)) + e] / PAIRS_PER_BODY;
        conflict = colorData[TENTATIVE + a] == t && beats(a, i);
    }
    uint nj = jointCount(i);
    [loop] for (uint q = 0; q < nj && !conflict; ++q) {
        uint4 j0 = asuint(joints[1u + 6u * edges[edgeBase(jointRow(i)) + q]]);
        uint other = j0.x == i ? j0.y : j0.x;
        if (other == GROUND) continue;
        conflict = colorData[TENTATIVE + other] == t && beats(other, i);
    }
    if (!conflict) colorData[0u + i] = t;
}
[numthreads(THREADS, 1, 1)]
void ColorCommit(uint tid : SV_DispatchThreadID) {
    const uint stride = workStride();
    if (tid >= stride) return;
    const uint end = stats[SOLVE_SLOTS];
    [loop] for (uint p = tid; p < end; p += stride) solveColorCommit(gridHead[SOLVE_LIST + p]);
}

void solveColorHistogram(uint i) {
    if (i >= bodyCount || frozen(bodies[i])) return;
    uint c = colorData[0u + i];
    if (c == UNCOLORED) { c = colorLimit - 1u; colorData[0u + i] = c; InterlockedAdd(stats[2], 1u); }
    else InterlockedMax(stats[3], c + 1u);
    InterlockedAdd(stats[COLOR_META + c], 1u);
#ifdef RIGID_PAIR_LIST
    InterlockedAdd(stats[BIN_COUNT + BINS * listOf(c) + weightBin(colorData[WEIGHT + i] + jointCount(i))], 1u);
#endif
}
[numthreads(THREADS, 1, 1)]
void ColorHistogram(uint tid : SV_DispatchThreadID) {
    const uint stride = workStride();
    if (tid >= stride) return;
    const uint end = stats[SOLVE_SLOTS];
    [loop] for (uint p = tid; p < end; p += stride) solveColorHistogram(gridHead[SOLVE_LIST + p]);
}

// Groups for the heavy bodies, those with eight threads, those with one.
uint3 binGroups(uint l) {
    const uint at = BIN_START + BINS * l;
    const uint medium = stats[at + BIN_SHARED], alone = stats[at + BIN_ALONE];
    return uint3(medium - stats[at], (alone - medium + THREADS / 8u - 1u) / (THREADS / 8u), (stats[at + BINS - 1u] - alone + THREADS - 1u) / THREADS);
}
[numthreads(1, 1, 1)]
void ColorPrefix(uint i : SV_DispatchThreadID) {
    uint offset = 0;
    [loop] for (uint c = 0; c < MAX_COLORS; ++c) {
        uint count = stats[COLOR_META + c];
        stats[COLOR_META + 32 + c] = offset;
        stats[COLOR_META + 64 + c] = 0;
        offset += count;
    }
    stats[COLOR_META + 96] = offset;   // all coloured bodies: the end of the last list (merged tail, Primal)
#ifdef RIGID_PAIR_LIST
    uint start = 0u;
    [loop] for (uint l = 0; l < 24u; ++l) {   // mergeColorsFrom keeps the lists few
        [loop] for (uint k = 0; k < BINS; ++k) {
            const uint n = stats[BIN_COUNT + BINS * l + k];
            stats[BIN_START + BINS * l + k] = start;
            stats[BIN_COUNT + BINS * l + k] = 0u;
            start += n;   // the last bin is always empty: its start is the end of the list
        }
        const uint3 groups = binGroups(l);
        stats[BIN_GROUPS + l] = groups.x + groups.y + groups.z;
    }
    [unroll] for (uint q = 0; q < 4u; ++q) stats[BACK_PAIRS + q] = gridHead[PAIR_ITEMS + q];
    stats[BACK_PAIRS + 4u] = stats[AWAKE_SLOTS];
#endif
}

void solveColorScatter(uint i) {
    if (i >= bodyCount || frozen(bodies[i])) return;
    uint c = colorData[0u + i], at;
#ifdef RIGID_PAIR_LIST
    const uint bin = BINS * listOf(c) + weightBin(colorData[WEIGHT + i] + jointCount(i));
    InterlockedAdd(stats[BIN_COUNT + bin], 1u, at);
    colorData[COLOR_LIST + stats[BIN_START + bin] + at] = i;
#else
    InterlockedAdd(stats[COLOR_META + 64 + c], 1u, at);
    colorData[COLOR_LIST + stats[COLOR_META + 32 + c] + at] = i;
#endif
    if ((debugFlags & 256u) != 0u) {
        uint n = 0;
        [loop] for (uint s = 0; s < PAIRS_PER_BODY; ++s) {
            Pair p = pairs[i * PAIRS_PER_BODY + s];
            if (p.b == EMPTY) break;
            n += p.count;
        }
        uint inCount = neighbourCount(i);
        [loop] for (uint e = 0; e < inCount; ++e) n += pairs[edges[edgeBase(contactRow(i)) + e]].count;
        n += jointCount(i);
        uint log2 = n == 0u ? 0u : min(firstbithigh(n) + 1u, STAT_HIST_BINS - 1u);
        InterlockedAdd(stats[STAT_HIST + log2], 1u);
        InterlockedMax(stats[STAT_COLOR_MAX + c], n);
    }
}
[numthreads(THREADS, 1, 1)]
void ColorScatter(uint tid : SV_DispatchThreadID) {
    const uint stride = workStride();
    if (tid >= stride) return;
    const uint end = stats[SOLVE_SLOTS];
    [loop] for (uint p = tid; p < end; p += stride) solveColorScatter(gridHead[SOLVE_LIST + p]);
}

// ---------------------------------------------------------------- solve
// Kinematic state the contact maths needs, loaded once per pair (not per
// contact): a body under a resting pile has up to ~200 contacts, and the
// dispatch lasts as long as its slowest thread.
struct Kin { float3 x; float3 x0; float4 q; float4 q0; float mass; float mu; bool ground; bool rest; };
Kin kinOf(uint i) {
    Kin k;
    float4 x = bodies[i].x;
    k.x = x.xyz; k.mass = x.w; k.x0 = bodies[i].x0.xyz; k.q = bodies[i].q; k.q0 = bodies[i].q0;
    k.mu = bodies[i].v.w; k.ground = false; k.rest = bodies[i].x0.w > 0.5f;
    return k;
}
Kin kinOfBody(Body b) {
    Kin k;
    k.x = b.x.xyz; k.mass = b.x.w; k.x0 = b.x0.xyz; k.q = b.q; k.q0 = b.q0;
    k.mu = b.v.w; k.ground = false; k.rest = frozen(b);
    return k;
}
Kin groundKin() {
    Kin k;
    k.x = 0; k.x0 = 0; k.q = float4(0, 0, 0, 1); k.q0 = k.q; k.mass = 0; k.mu = 1; k.ground = true; k.rest = true;
    return k;
}
Kin otherOf(uint b) {
    Kin k = groundKin();
    if (b != GROUND) k = kinOf(b);   // never load bodies[GROUND]
    return k;
}
float pairMass(Kin A, Kin B) {
    float ma = A.rest ? 0.f : A.mass, mb = B.rest ? 0.f : B.mass;
    return (ma > 0.f && mb > 0.f) ? ma * mb / (ma + mb) : max(max(ma, mb), A.mass);
}
float pairMu(Kin A, Kin B) { return B.ground ? A.mu : sqrt(A.mu * B.mu); }

// Current constraint value and clamped force of one contact.
float contactCap(Contact k, Pair p, Kin A, Kin B) {
    return pairMass(A, B) * (CONSTRAINT_SPEED + k.C0.w / float(max(p.count, 1u))) / h;
}
void evaluate(Contact k, Pair p, Kin A, Kin B, float mu, out float3 C, out float3 F,
              out float3 rAw, out float3 rBw) {
    float3 dxA = A.x - A.x0, dtA = qdelta(A.q, A.q0);
    rAw = qrot(A.q, k.rA.xyz);
    float3 dxB = 0, dtB = 0;
    rBw = 0;
    if (!B.ground) {
        dxB = B.x - B.x0; dtB = qdelta(B.q, B.q0);
        rBw = qrot(B.q, k.rB.xyz);
    }
    float3 n = k.n.xyz, t1, t2;
    orthonormal(n, t1, t2);
    // An existing overlap is not corrected here (that would turn into velocity:
    // a piece placed into another flies off). The contact only stops it getting
    // deeper; Finish pushes it out by position alone, as Jolt's position solve.
    // debugFlags 16: the earlier AVBD rule (alpha keeps 1 - alpha of the overlap as a target, by velocity).
    float c0 = k.C0.x > 0.f ? k.C0.x : ((debugFlags & 16u) != 0u ? k.C0.x * (1.f - alpha) : 0.f);
    // dot(cross(r,axis),da) == dot(axis,cross(da,r)).
    // Form the relative displacement once at the contact, then project
    // that one vector into the normal and the two friction directions.
    float3 delta = (dxA - dxB) + cross(dtA, rAw) - cross(dtB, rBw);
    C = float3(c0, k.C0.yz * (1.f - alpha)) + float3(dot(n, delta), dot(t1, delta), dot(t2, delta));
    F = k.k.xyz * C + k.lambda.xyz;
    F.x = clamp(F.x, -contactCap(k, p, A, B), 0.f);
    float bound = mu * abs(F.x), s = length(F.yz);
    if (s > bound) F.yz *= bound / max(s, 1e-12f);
}

void stamp(Contact k, Pair p, Kin A, Kin B, float mu, bool selfIsA,
           inout float3x3 lin, inout float3x3 ang, inout float3x3 crs, inout float3 rl, inout float3 ra) {
    float3 C, F, rAw, rBw;
    evaluate(k, p, A, B, mu, C, F, rAw, rBw);
    float sgn = selfIsA ? 1.f : -1.f;
    float3 r = selfIsA ? rAw : rBw;
    float3 t1, t2;
    orthonormal(k.n.xyz, t1, t2);
    float3 rows[3] = {k.n.xyz, t1, t2};
    float kk[3] = {k.k.x, k.k.y, k.k.z};
    float ff[3] = {F.x, F.y, F.z};

    [unroll] for (uint j = 0; j < 3; ++j) {
        float3 jl = rows[j], ja = cross(r, rows[j]);
        lin += kk[j] * float3x3(jl * jl.x, jl * jl.y, jl * jl.z);
        ang += kk[j] * float3x3(ja * ja.x, ja * ja.y, ja * ja.z);
        crs += kk[j] * float3x3(jl * ja.x, jl * ja.y, jl * ja.z);  // row = angular, column = linear
        rl += sgn * ff[j] * jl;
        ra += sgn * ff[j] * ja;
    }
}

// Unpivoted LDL^T of the symmetric 6x6 [[lin, crs^T],[crs, ang]] (as maths.h).
void solve6(float3x3 lin, float3x3 ang, float3x3 crs, float3 bl, float3 ba, out float3 xl, out float3 xa) {
    float A[6][6];
    [unroll] for (uint r = 0; r < 3; ++r)
    [unroll] for (uint c = 0; c < 3; ++c) {
        A[r][c] = lin[r][c];
        A[r + 3][c + 3] = ang[r][c];
        A[r + 3][c] = crs[r][c];
        A[c][r + 3] = crs[r][c];
    }
    float b[6] = {bl.x, bl.y, bl.z, ba.x, ba.y, ba.z};
    float L[6][6]; float D[6];
    [unroll] for (uint j = 0; j < 6; ++j) {
        float dj = A[j][j];
        [unroll] for (uint k = 0; k < j; ++k) dj -= L[j][k] * L[j][k] * D[k];
        D[j] = max(dj, 1e-12f);
        [unroll] for (uint i = j + 1; i < 6; ++i) {
            float lij = A[i][j];
            [unroll] for (uint k2 = 0; k2 < j; ++k2) lij -= L[i][k2] * L[j][k2] * D[k2];
            L[i][j] = lij / D[j];
        }
    }
    float y[6];
    [unroll] for (uint i2 = 0; i2 < 6; ++i2) {
        float s = b[i2];
        [unroll] for (uint k3 = 0; k3 < i2; ++k3) s -= L[i2][k3] * y[k3];
        y[i2] = s;
    }
    float x[6];
    [unroll] for (int i3 = 5; i3 >= 0; --i3) {
        float s = y[i3] / D[i3];
        [unroll] for (int k4 = i3 + 1; k4 < 6; ++k4) s -= L[k4][i3] * x[k4];
        x[i3] = s;
    }
    xl = float3(x[0], x[1], x[2]); xa = float3(x[3], x[4], x[5]);
}

// Dual update of one pair (lambda <- F, penalty ramp k += beta|C|).
void dualRange(Pair p, Kin A, Kin B, uint from, uint to) {
    float beta = betaLin * pairMass(A, B);
    float mu = pairMu(A, B) * asfloat(p.slide);
    [loop] for (uint c = from; c < to; ++c) {
        uint at = p.start + c;
        Contact k = contacts[at];
        float3 C, F, rAw, rBw;
        evaluate(k, p, A, B, mu, C, F, rAw, rBw);
        k.lambda.xyz = F;
        if (F.x < 0.f) k.k.x = min(k.k.x + beta * abs(C.x), kMax);
        if (length(F.yz) <= mu * abs(F.x)) {
            k.k.y = min(k.k.y + beta * abs(C.y), kMax);
            k.k.z = min(k.k.z + beta * abs(C.z), kMax);
            k.rB.w = length(C.yz) < stickThreshold ? 1.f : 0.f;
        } else k.rB.w = 0.f;
        // Positions, basis and the initial constraint are immutable for
        // this step. Only the multipliers, stiffness and stick state change.
        contacts[at].lambda = k.lambda;
        contacts[at].k = k.k;
        contacts[at].rB.w = k.rB.w;
    }
}
void dualPair(uint slot, Pair p, Kin A, Kin B) { dualRange(p, A, B, 0u, p.count); }

// One plain dispatch per colour. Each body is solved by LANES threads: they
// split its pairs, add their Jacobian stamps in groupshared memory, and lane 0
// solves the 6x6 step. A body under a resting pile has ~200 contacts; one
// thread per body made every dispatch wait for that one thread.
// The dual update is fused: right after the step the same lanes update the
// pairs the body owns, plus pairs whose owner is resting (it never runs).
// Both sides of a pair have different colours: no other dispatch thread
// touches those contacts. AI_NAV_PHYSICS_GPU_RIGID.
// AI_NAV_PHYSICS_GPU_JOINTS. C = (1 - alpha) C0 + J dq on all three rows
// (bilateral, no clamp), F = k C + lambda, as the AVBD reference joint.
Kin jointKin(uint b) {
    Kin k = groundKin();
    if (b != GROUND) k = kinOf(b);
    return k;
}
void evaluateJoint(uint e, Kin A, Kin B, out float3 C, out float3 F, out float3 rAw, out float3 rBw) {
    uint at = 1u + 6u * e;
    float3 rA = joints[at + 1].xyz, rB = joints[at + 2].xyz, C0 = joints[at + 5].xyz;
    rAw = qrot(A.q, rA);
    float3 pA = A.x + rAw, pB = rB;
    rBw = 0;
    if (!B.ground) { rBw = qrot(B.q, rB); pB = B.x + rBw; }
    // Linearised like the contacts: dq about the step-start pose.
    float3 dxA = A.x - A.x0, dtA = qdelta(A.q, A.q0);
    float3 dxB = 0, dtB = 0;
    if (!B.ground) { dxB = B.x - B.x0; dtB = qdelta(B.q, B.q0); }
    // A connector stretched past JOINT_PLASTIC is held where it is (no worse), not
    // pulled back by velocity: blocked by a contact the pull only grows its
    // multiplier to the force cap (Jolt corrects it in its position solve, where
    // the contact answers and no reaction is reported). debugFlags 32: always pull.
    float3 keep = C0 * (1.f - alpha);
    if (length(C0) > JOINT_PLASTIC && (debugFlags & 32u) == 0u) keep = 0;
    C = keep + dxA + cross(dtA, rAw) - dxB - (B.ground ? 0 : cross(dtB, rBw));
    F = joints[at + 4].xyz * C + joints[at + 3].xyz;
    const float cap = pairMass(A, B) * CONSTRAINT_SPEED / h;
    float fl = length(F);
    if (fl > cap) F *= cap / fl;
}
void stampJoint(uint e, Kin A, Kin B, bool selfIsA,
                inout float3x3 lin, inout float3x3 ang, inout float3x3 crs, inout float3 rl, inout float3 ra) {
    float3 C, F, rAw, rBw;
    evaluateJoint(e, A, B, C, F, rAw, rBw);
    float sgn = selfIsA ? 1.f : -1.f;
    float3 r = selfIsA ? rAw : rBw;
    float3 kk = joints[1u + 6u * e + 4].xyz;
    float3 rows[3] = {float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1)};
    float kr[3] = {kk.x, kk.y, kk.z};
    float ff[3] = {F.x, F.y, F.z};
    [unroll] for (uint j = 0; j < 3; ++j) {
        float3 jl = rows[j], ja = cross(r, rows[j]);
        lin += kr[j] * float3x3(jl * jl.x, jl * jl.y, jl * jl.z);
        ang += kr[j] * float3x3(ja * ja.x, ja * ja.y, ja * ja.z);
        crs += kr[j] * float3x3(jl * ja.x, jl * ja.y, jl * ja.z);
        rl += sgn * ff[j] * jl;
        ra += sgn * ff[j] * ja;
    }
}
void dualJoint(uint e, Kin A, Kin B) {
    float3 C, F, rAw, rBw;
    evaluateJoint(e, A, B, C, F, rAw, rBw);
    uint at = 1u + 6u * e;
    float beta = betaLin * pairMass(A, B);
    joints[at + 3] = float4(F, 0);
    joints[at + 4] = float4(min(joints[at + 4].xyz + beta * abs(C), kMax), 0);
}

#define LANES 8
#define BODIES_PER_GROUP (THREADS / LANES)
#define TERMS 27   // lin 6, ang 6, crs 9, rl 3, ra 3
groupshared float partial[THREADS][TERMS];
groupshared float4 solved[BODIES_PER_GROUP][2];

#ifndef RIGID_PAIR_LIST
// One body of the active colour (t: index in its list, which starts at first).
// Every thread of the group calls it together: it has group barriers.
void primalBody(uint t, uint first, uint count, uint tid, uint local, uint lane) {
    bool valid = t < count;
    // Explicit branches: a thread past this colour's list reads nothing.
    uint i = 0;
    if (valid) i = colorData[COLOR_LIST + first + t];
    Body b = (Body)0;
    if (valid) b = bodies[i];
    Kin self = kinOfBody(b);
    float3x3 lin = (float3x3)0, ang = (float3x3)0, crs = (float3x3)0;
    float3 rl = 0, ra = 0;
    uint inCount = 0, inBase = 0, nj = 0, jointBase = 0;
    if (valid) {
        inCount = neighbourCount(i);
        inBase = edgeBase(contactRow(i));
        nj = jointCount(i);
        jointBase = edgeBase(jointRow(i));
    }
    if (valid) {
        if (lane == 0) {
            float m = b.x.w;
            float3 a0, a1, a2;
            axes(b.q, a0, a1, a2);
            // World inertia R diag(I) R^T.
            float3x3 R = transpose(float3x3(a0, a1, a2));
            float3x3 Ib = float3x3(b.inertia.x, b.inertiaOff.x, b.inertiaOff.y,
                                   b.inertiaOff.x, b.inertia.y, b.inertiaOff.z,
                                   b.inertiaOff.y, b.inertiaOff.z, b.inertia.z);
            float3x3 Iw = mul(mul(R, Ib), transpose(R));
            float ih2 = 1.f / (h * h);
            lin = float3x3(m * ih2, 0, 0, 0, m * ih2, 0, 0, 0, m * ih2);
            ang = Iw * ih2;
            if (b.shape.z & FLAG_NO_ROTATION) ang = float3x3(1e14f, 0, 0, 0, 1e14f, 0, 0, 0, 1e14f);   // translation only
            rl = m * ih2 * (b.x.xyz - b.y.xyz);
            ra = mul(ang, qdelta(b.q, b.qy));
        }
        uint pc = pairCount(i);
        [loop] for (uint s = lane; s < pc; s += LANES) {
            uint slot = i * PAIRS_PER_BODY + s;
            Pair p = pairs[slot];
            if (p.b == EMPTY || !p.count) continue;
            Kin other = otherOf(p.b);
            float mu = pairMu(self, other) * asfloat(p.slide);
            [loop] for (uint c = 0; c < p.count; ++c)
                stamp(contacts[p.start + c], p, self, other, mu, true, lin, ang, crs, rl, ra);
        }
        [loop] for (uint e = lane; e < inCount; e += LANES) {
            uint slot = edges[inBase + e];
            Pair p = pairs[slot];
            Kin owner = kinOf(slot / PAIRS_PER_BODY);
            float mu = pairMu(owner, self) * asfloat(p.slide);
            [loop] for (uint c = 0; c < p.count; ++c)
                stamp(contacts[p.start + c], p, owner, self, mu, false, lin, ang, crs, rl, ra);
        }
        [loop] for (uint q = lane; q < nj; q += LANES) {
            uint e = edges[jointBase + q];
            uint4 j0 = asuint(joints[1u + 6u * e]);
            if (j0.x == i) stampJoint(e, self, jointKin(j0.y), true, lin, ang, crs, rl, ra);
            else stampJoint(e, kinOf(j0.x), self, false, lin, ang, crs, rl, ra);
        }
    }
    // solve6 consumes the diagonal and lower triangle of the two
    // symmetric blocks, every element of the coupling block and both
    // residuals. Lay these out at an odd stride across shared banks.
    [unroll] for (uint r = 0; r < 3; ++r) {
        [unroll] for (uint c2 = 0; c2 <= r; ++c2) {
            uint k = r * (r + 1) / 2 + c2;
            partial[tid][k] = lin[r][c2];
            partial[tid][6 + k] = ang[r][c2];
        }
        [unroll] for (uint d = 0; d < 3; ++d)
            partial[tid][12 + r * 3 + d] = crs[r][d];
        partial[tid][21 + r] = rl[r];
        partial[tid][24 + r] = ra[r];
    }
    GroupMemoryBarrierWithGroupSync();
    // Each lane owns disjoint columns in the group's eight partials.
    // Preserve summation order. This also works for non-32-wide waves.
    uint head = tid - lane;
    [unroll] for (uint j = 0; j < TERMS; j += LANES) {
        uint col = j + lane;
        if (col >= TERMS) continue;
        float v = partial[head][col];
        [unroll] for (uint l = 1; l < LANES; ++l) v += partial[head + l][col];
        partial[head][col] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    if (valid && lane == 0) {
        [unroll] for (uint r2 = 0; r2 < 3; ++r2) {
            [unroll] for (uint c3 = 0; c3 <= r2; ++c3) {
                uint k = r2 * (r2 + 1) / 2 + c3;
                lin[r2][c3] = partial[tid][k];
                ang[r2][c3] = partial[tid][6 + k];
            }
            [unroll] for (uint d = 0; d < 3; ++d)
                crs[r2][d] = partial[tid][12 + r2 * 3 + d];
            rl[r2] = partial[tid][21 + r2];
            ra[r2] = partial[tid][24 + r2];
        }
        float3 dl, da;
        solve6(lin, ang, crs, -rl, -ra, dl, da);
        // A non-finite step (degenerate system) is dropped, never written.
        if (all(isfinite(dl)) && all(isfinite(da))) {
            b.x.xyz += dl;
            b.q = qadd(b.q, da);
        }
        bodies[i].x = b.x;
        bodies[i].q = b.q;
        solved[local][0] = b.x;
        solved[local][1] = b.q;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!valid) return;
    self.x = solved[local][0].xyz; self.q = solved[local][1];
    uint pc2 = pairCount(i);
    [loop] for (uint s2 = lane; s2 < pc2; s2 += LANES) {
        uint slot = i * PAIRS_PER_BODY + s2;
        Pair p = pairs[slot];
        if (p.b == EMPTY || !p.count) continue;
        dualPair(slot, p, self, otherOf(p.b));
    }
    [loop] for (uint e2 = lane; e2 < inCount; e2 += LANES) {
        uint slot = edges[inBase + e2];
        Kin owner = kinOf(slot / PAIRS_PER_BODY);
        if (owner.rest) dualPair(slot, pairs[slot], owner, self);
    }
    // Joints: a updates after its solve; b does it when a is resting (never solved).
    [loop] for (uint q2 = lane; q2 < nj; q2 += LANES) {
        uint e = edges[jointBase + q2];
        uint4 j0 = asuint(joints[1u + 6u * e]);
        if (j0.x == i) dualJoint(e, self, jointKin(j0.y));
        else {
            Kin a = kinOf(j0.x);
            if (a.rest) dualJoint(e, a, self);
        }
    }
}
#endif
#ifdef RIGID_PAIR_LIST
// AI_NAV_PHYSICS_GPU_BINS. The parts of one body's step, shared by the ways to
// split it among N threads. With more than one, a thread takes half a pair at a
// time (four contacts), so that a few pairs with eight do not hold up the rest.
struct Sums { float3x3 lin, ang, crs; float3 rl, ra; };
Sums inertial(Body b) {
    Sums s = (Sums)0;
    const float m = b.x.w, ih2 = 1.f / (h * h);
    float3 a0, a1, a2;
    axes(b.q, a0, a1, a2);
    // World inertia R diag(I) R^T.
    const float3x3 R = transpose(float3x3(a0, a1, a2));
    const float3x3 Ib = float3x3(b.inertia.x, b.inertiaOff.x, b.inertiaOff.y,
                                 b.inertiaOff.x, b.inertia.y, b.inertiaOff.z,
                                 b.inertiaOff.y, b.inertiaOff.z, b.inertia.z);
    s.lin = float3x3(m * ih2, 0, 0, 0, m * ih2, 0, 0, 0, m * ih2);
    s.ang = mul(mul(R, Ib), transpose(R)) * ih2;
    if (b.shape.z & FLAG_NO_ROTATION) s.ang = float3x3(1e14f, 0, 0, 0, 1e14f, 0, 0, 0, 1e14f);   // translation only
    s.rl = m * ih2 * (b.x.xyz - b.y.xyz);
    s.ra = mul(s.ang, qdelta(b.q, b.qy));
    return s;
}
struct Links { uint pairs, incoming, inBase, joints, jointBase; };
Links linksOf(uint i) {
    Links k;
    k.pairs = pairCount(i);
    k.incoming = neighbourCount(i);
    k.inBase = edgeBase(contactRow(i));
    k.joints = jointCount(i);
    k.jointBase = edgeBase(jointRow(i));
    return k;
}
template<uint N> void gatherStamps(uint i, Links k, Kin self, uint lane, inout Sums s) {
    const uint parts = N > 1u ? 2u : 1u, chunk = CONTACTS_PER_PAIR / parts;
    const uint total = parts * (k.pairs + k.incoming);
    [loop] for (uint u = lane; u < total; u += N) {
        const uint e = u / parts, from = (u % parts) * chunk;
        const bool mine = e < k.pairs;
        uint slot = i * PAIRS_PER_BODY + e;
        if (!mine) slot = edges[k.inBase + e - k.pairs];
        const Pair p = pairs[slot];
        if (p.b == EMPTY || p.count <= from) continue;
        const uint to = min(p.count, from + chunk);
        WORK(1u + to - from);
        Kin A = self, B = self;
        if (mine) B = otherOf(p.b);
        else A = kinOf(slot / PAIRS_PER_BODY);
        const float mu = pairMu(A, B) * asfloat(p.slide);
        [loop] for (uint c = from; c < to; ++c)
            stamp(contacts[p.start + c], p, A, B, mu, mine, s.lin, s.ang, s.crs, s.rl, s.ra);
    }
    [loop] for (uint q = lane; q < k.joints; q += N) {
        const uint e = edges[k.jointBase + q];
        const uint4 j0 = asuint(joints[1u + 6u * e]);
        WORK(2u);
        if (j0.x == i) stampJoint(e, self, jointKin(j0.y), true, s.lin, s.ang, s.crs, s.rl, s.ra);
        else stampJoint(e, kinOf(j0.x), self, false, s.lin, s.ang, s.crs, s.rl, s.ra);
    }
}
void stepBody(uint i, inout Body b, Sums s) {
    float3 dl, da;
    solve6(s.lin, s.ang, s.crs, -s.rl, -s.ra, dl, da);
    // A non-finite step (degenerate system) is dropped, never written.
    if (all(isfinite(dl)) && all(isfinite(da))) {
        b.x.xyz += dl;
        b.q = qadd(b.q, da);
    }
    bodies[i].x = b.x;
    bodies[i].q = b.q;
}
// The dual update of the pairs the body owns, and of those whose owner rests
// (it never runs).
template<uint N> void updateDuals(uint i, Links k, Kin self, uint lane) {
    const uint parts = N > 1u ? 2u : 1u, chunk = CONTACTS_PER_PAIR / parts;
    const uint total = parts * (k.pairs + k.incoming);
    [loop] for (uint u = lane; u < total; u += N) {
        const uint e = u / parts, from = (u % parts) * chunk;
        const bool mine = e < k.pairs;
        uint slot = i * PAIRS_PER_BODY + e;
        if (!mine) slot = edges[k.inBase + e - k.pairs];
        Kin A = self, B = self;
        if (!mine) {
            A = kinOf(slot / PAIRS_PER_BODY);
            if (!A.rest) continue;
        }
        const Pair p = pairs[slot];
        if (p.b == EMPTY || p.count <= from) continue;
        if (mine) B = otherOf(p.b);
        dualRange(p, A, B, from, min(p.count, from + chunk));
    }
    // Joints: a updates after its solve; b does it when a is resting (never solved).
    [loop] for (uint q = lane; q < k.joints; q += N) {
        const uint e = edges[k.jointBase + q];
        const uint4 j0 = asuint(joints[1u + 6u * e]);
        if (j0.x == i) dualJoint(e, self, jointKin(j0.y));
        else {
            Kin a = kinOf(j0.x);
            if (a.rest) dualJoint(e, a, self);
        }
    }
}
void primalAlone(uint at) {
    const uint i = colorData[COLOR_LIST + at];
    Body b = bodies[i];
    const Links k = linksOf(i);
    Sums s = inertial(b);
    gatherStamps<1>(i, k, kinOfBody(b), 0u, s);
    stepBody(i, b, s);
    updateDuals<1>(i, k, kinOfBody(b), 0u);
}
// Every thread of the group calls it together: it has group barriers.
template<uint N> void primalShared(uint at, bool valid, uint tid) {
    const uint local = tid / N, lane = tid % N;
    // Explicit branches: a thread past the end of the list reads nothing.
    uint i = 0;
    Body b = (Body)0;
    Links k = (Links)0;
    Sums s = (Sums)0;
    if (valid) {
        i = colorData[COLOR_LIST + at];
        b = bodies[i];
        k = linksOf(i);
        if (lane == 0u) s = inertial(b);
        gatherStamps<N>(i, k, kinOfBody(b), lane, s);
    }
    // solve6 consumes the diagonal and lower triangle of the two
    // symmetric blocks, every element of the coupling block and both
    // residuals. Lay these out at an odd stride across shared banks.
    [unroll] for (uint r = 0; r < 3; ++r) {
        [unroll] for (uint c = 0; c <= r; ++c) {
            const uint t = r * (r + 1) / 2 + c;
            partial[tid][t] = s.lin[r][c];
            partial[tid][6 + t] = s.ang[r][c];
        }
        [unroll] for (uint d = 0; d < 3; ++d) partial[tid][12 + r * 3 + d] = s.crs[r][d];
        partial[tid][21 + r] = s.rl[r];
        partial[tid][24 + r] = s.ra[r];
    }
    GroupMemoryBarrierWithGroupSync();
    // Each lane sums disjoint columns of its body's rows, always in the same order.
    const uint head = tid - lane;
    [unroll] for (uint j = 0; j < TERMS; j += N) {
        const uint col = j + lane;
        if (col >= TERMS) continue;
        float v = partial[head][col];
        [unroll] for (uint l = 1; l < N; ++l) v += partial[head + l][col];
        partial[head][col] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    if (valid && lane == 0u) {
        [unroll] for (uint r2 = 0; r2 < 3; ++r2) {
            [unroll] for (uint c2 = 0; c2 <= r2; ++c2) {
                const uint t = r2 * (r2 + 1) / 2 + c2;
                s.lin[r2][c2] = partial[tid][t];
                s.ang[r2][c2] = partial[tid][6 + t];
            }
            [unroll] for (uint d2 = 0; d2 < 3; ++d2) s.crs[r2][d2] = partial[tid][12 + r2 * 3 + d2];
            s.rl[r2] = partial[tid][21 + r2];
            s.ra[r2] = partial[tid][24 + r2];
        }
        stepBody(i, b, s);
        solved[local][0] = b.x;
        solved[local][1] = b.q;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!valid) return;
    Kin self = kinOfBody(b);
    self.x = solved[local][0].xyz; self.q = solved[local][1];
    updateDuals<N>(i, k, self, lane);
}
// activeColor: the list (a colour, or all the later ones, which then update at
// the same time, asynchronous, like Jacobi: they hold about 5% of the bodies
// but each waited for its busiest). primalGroups: the groups dispatched, from
// the counts of the last readback; they stride over the list when it has grown.
[numthreads(THREADS, 1, 1)]
void Primal(uint3 group : SV_GroupID, uint tid : SV_GroupIndex) {
    const uint first = BIN_START + BINS * activeColor;
    const uint3 groups = binGroups(activeColor);
    const uint medium = stats[first + BIN_SHARED], alone = stats[first + BIN_ALONE], end = stats[first + BINS - 1u], heavy = stats[first];
    [loop] for (uint g = group.x; g < groups.x + groups.y + groups.z; g += primalGroups) {
        [branch] if (g < groups.x) primalShared<64>(heavy + g, true, tid);
        else if (g < groups.x + groups.y) {
            const uint at = medium + (g - groups.x) * (THREADS / 8u) + tid / 8u;
            primalShared<8>(at, at < alone, tid);
        } else {
            const uint at = alone + (g - groups.x - groups.y) * THREADS + tid;
            if (at < end) primalAlone(at);
        }
        BUSY(min(activeColor, 3u) + 2u);
        GroupMemoryBarrierWithGroupSync();   // partial and solved are reused by the next body
    }
}
#else
// The grid follows the number of awake bodies (primalGroups, from the last
// readback), not the slot count: a settled city of 60 000 slots with a few
// thousand awake used to launch 7500 mostly idle groups per colour. Groups
// stride over the colour's list, so a sudden wake-up is still solved, only
// in more passes.
[numthreads(THREADS, 1, 1)]
//
// activeColor >= 64: colour (activeColor - 64) and every later one in one
// dispatch. Colours 3 and up hold about 5% of the bodies but each dispatch
// waits for its busiest body, so they took ~38% of the solve. Merged, two
// neighbours in the tail update at the same time (asynchronous, like Jacobi):
// the order between them is not fixed.
void Primal(uint3 group : SV_GroupID, uint tid : SV_GroupIndex) {
    uint local = tid / LANES, lane = tid % LANES;
    uint colour = activeColor & 63u;
    uint first = stats[COLOR_META + 32 + colour];
    uint count = activeColor >= 64u ? stats[COLOR_META + 96] - first : stats[COLOR_META + colour];
    uint stride = (primalGroups != 0u ? primalGroups : (bodyCount + BODIES_PER_GROUP - 1u) / BODIES_PER_GROUP) * BODIES_PER_GROUP;
    [loop] for (uint base = group.x * BODIES_PER_GROUP; base < count; base += stride) {
        primalBody(base + local, first, count, tid, local, lane);
        GroupMemoryBarrierWithGroupSync();   // partial and solved are reused by the next body
    }
}
#endif

[numthreads(THREADS, 1, 1)]
void Dual(uint slot : SV_DispatchThreadID) {
    // Kept for diagnostics (debugFlags 8 = separate dual pass); Primal fuses it.
    if (slot >= bodyCount * PAIRS_PER_BODY || slot % PAIRS_PER_BODY >= pairCount(slot / PAIRS_PER_BODY)) return;
    Pair p = pairs[slot];
    if (p.b == EMPTY || !p.count) return;
    dualPair(slot, p, kinOf(slot / PAIRS_PER_BODY), otherOf(p.b));
}

// ---------------------------------------------------------------- queries
// AI_NAV_PHYSICS_GPU_TRACE. A box with half extents hq (world axes) moving
// from 'from' by 'travel' against an oriented box: separating axes with the
// motion (the 3 + 3 face normals and their 9 cross products). Each axis gives
// the interval of the motion where the projections overlap; the first contact
// is the latest entry. A ray is the box with hq = 0. Hits only for 0 < t <= 1:
// a start inside a body is ignored, as Jolt's PositiveHit collector does.
float3 sweepAxis(uint k, float3 b0, float3 b1, float3 b2) {
    float3 e = k % 3u == 0u ? float3(1, 0, 0) : (k % 3u == 1u ? float3(0, 1, 0) : float3(0, 0, 1));
    if (k < 3u) return e;
    if (k < 6u) return k == 3u ? b0 : (k == 4u ? b1 : b2);
    uint j = (k - 6u) / 3u;
    float3 e2 = (k - 6u) % 3u == 0u ? float3(1, 0, 0) : ((k - 6u) % 3u == 1u ? float3(0, 1, 0) : float3(0, 0, 1));
    return cross(e2, j == 0u ? b0 : (j == 1u ? b1 : b2));
}
bool sweepBox(float3 from, float3 travel, float3 hq, float3 c, float4 q, float3 hb, out float t, out float3 n) {
    t = 0; n = 0;
    float3 b0, b1, b2;
    axes(q, b0, b1, b2);
    float enter = -1e30f, leave = 1e30f;
    [loop] for (uint k = 0; k < 15u; ++k) {
        float3 L = sweepAxis(k, b0, b1, b2);
        float ll = dot(L, L);
        if (ll < 1e-10f) continue;
        L *= rsqrt(ll);
        float R = dot(hq, abs(L)) + hb.x * abs(dot(L, b0)) + hb.y * abs(dot(L, b1)) + hb.z * abs(dot(L, b2));
        float s0 = dot(L, c - from), v = dot(L, travel);
        if (abs(v) < 1e-9f) { if (abs(s0) > R) return false; continue; }
        float u1 = (s0 - R) / v, u2 = (s0 + R) / v;
        float lo = min(u1, u2), hi = max(u1, u2);
        if (lo > enter) { enter = lo; n = L; }
        leave = min(leave, hi);
        if (enter > leave) return false;
    }
    if (!(enter > 0.f && enter <= 1.f)) return false;
    t = enter;
    if (dot(n, travel) > 0.f) n = -n;   // facing the caster
    return true;
}
// Query q against body s: Jolt's moving layer (no static city parts), actors
// excluded, mass at least the query's minimum (MovingFilter). Packed and
// buried rubble keep their mass and are found.
bool traceBody(uint q, uint s, out float t, out float3 n) {
    t = 0; n = 0;
    Body b = bodies[s];
    uint at = STAT_TRACE + TRACE_STRIDE * q;
    float3 from = float3(asfloat(stats[at]), asfloat(stats[at + 1u]), asfloat(stats[at + 2u]));
    float minMass = asfloat(stats[at + 3u]);
    float3 travel = float3(asfloat(stats[at + 4u]), asfloat(stats[at + 5u]), asfloat(stats[at + 6u])) * asfloat(stats[at + 7u]);
    float3 hq = float3(asfloat(stats[at + 8u]), asfloat(stats[at + 9u]), asfloat(stats[at + 10u]));
    if (dead(b) || b.x.w <= 0.f || (b.shape.z & FLAG_NO_ROTATION) != 0u || b.x.w * 1.000001f < minMass) return false;
    float3 m = b.x.xyz - from;
    float u = saturate(dot(m, travel) / max(dot(travel, travel), 1e-12f));
    float3 cp = from + travel * u - b.x.xyz;
    float rr = b.half.w + length(hq);
    if (dot(cp, cp) > rr * rr) return false;
    bool hit = false;
    [loop] for (uint k = 0; k < b.shape.y; ++k) {
        uint ia = b.shape.x + k;
        float4 s4 = shapes[2 * ia];
        if (s4.w == SHAPE_CAPSULE) continue;
        float tk; float3 nk;
        if (sweepBox(from, travel, hq, b.x.xyz + qrot(b.q, s4.xyz), b.q, shapes[2 * ia + 1].xyz, tk, nk) && (!hit || tk < t)) {
            hit = true; t = tk; n = nk;
        }
    }
    return hit;
}
// activeColor = number of queries (ColorPass constant 0).
[numthreads(THREADS, 1, 1)]
void TraceClear(uint q : SV_DispatchThreadID) {
    if (q >= activeColor) return;
    uint at = STAT_TRACE + TRACE_STRIDE * q;
    stats[at + 12u] = 0x7f800000u;   // +inf
    stats[at + 13u] = EMPTY;
    stats[at + 14u] = EMPTY;
}
[numthreads(THREADS, 1, 1)]
void TraceFirst(uint id : SV_DispatchThreadID) {
    uint q = id / max(bodyCount, 1u), s = id - q * bodyCount;
    if (q >= activeColor) return;
    float t; float3 n;
    if (traceBody(q, s, t, n)) InterlockedMin(stats[STAT_TRACE + TRACE_STRIDE * q + 12u], asuint(t));
}
[numthreads(THREADS, 1, 1)]
void TraceWinner(uint id : SV_DispatchThreadID) {
    uint q = id / max(bodyCount, 1u), s = id - q * bodyCount;
    if (q >= activeColor) return;
    float t; float3 n;
    uint at = STAT_TRACE + TRACE_STRIDE * q;
    if (traceBody(q, s, t, n) && asuint(t) == stats[at + 12u]) InterlockedMin(stats[at + 13u], s);
}
[numthreads(THREADS, 1, 1)]
void TraceOut(uint id : SV_DispatchThreadID) {
    uint q = id / max(bodyCount, 1u), s = id - q * bodyCount;
    if (q >= activeColor) return;
    uint at = STAT_TRACE + TRACE_STRIDE * q;
    if (stats[at + 13u] != s) return;
    float t; float3 n;
    if (!traceBody(q, s, t, n)) return;
    stats[at + 14u] = s;
    stats[at + 15u] = asuint(t * asfloat(stats[at + 7u]));
    stats[at + 16u] = asuint(n.x); stats[at + 17u] = asuint(n.y); stats[at + 18u] = asuint(n.z);
}

// ---------------------------------------------------------------- rest packing
// AI_NAV_PHYSICS_GPU_PACK. FractureDynamics turns resting rubble into static
// bodies once 760 or more pieces move (RestSupported) and holds buried rubble
// in the soil (SupportBelowGrade). Here a packed body keeps its mass and pose,
// sleeps, and no touch wakes it; hits, loads, fields, excavation and the loss
// of its base release it.
void unpackBody(uint i, inout Body b) {
    b.shape.z &= ~FLAG_PACKED;
    b.w.w = 0.f;
    b.rest = float4(b.x.xyz, 0); b.restQ = b.q;
    packs[PACK_STRIDE * i + 1u] = 0u;
    packs[PACK_STRIDE * i + 3u] = 0u;
}
void packBody(uint i, inout Body b, uint code, uint generation, float footY) {
    b.shape.z |= FLAG_PACKED;
    b.v.xyz = 0; b.w.xyz = 0;
    b.w.w = max(b.w.w, sleepTime);
    packs[PACK_STRIDE * i + 1u] = code;
    packs[PACK_STRIDE * i + 2u] = generation;
    packs[PACK_STRIDE * i + 3u] = 0u;
    packs[PACK_STRIDE * i + 7u] = asuint(footY);
}
// SupportBelowGrade: a moving body whose centre ends a step under the
// one-sided terrain. Buried already at the step start: held in the soil.
// Crossed in this step: back to the last point outside, inward velocity
// removed, friction applied. Terrain contacts and connected bodies are left
// to the solver.
void belowGrade(uint i, inout Body b) {
    if (!terrainOn()) return;
    float y; float3 n;
    if (!groundAt(b.x.xz, y, n) || b.x.y >= y - 0.035f) return;
    if ((b.shape.z & FLAG_GROUND_TOUCH) != 0u || jointCount(i) != 0u) return;
    float3 old = b.x0.xyz;
    float yo; float3 no;
    if (!groundAt(old.xz, yo, no)) return;
    float gap = old.y - yo;
    if (b.x.y - y >= gap) return;   // travelling out of the bank
    bool buried = gap < -0.035f;
    bool actor = (b.shape.z & FLAG_NO_ROTATION) != 0u;
    float3 at = old;
    float ys; float3 ns;
    if (!buried) {
        float lo = 0.f, hi = 1.f;
        [loop] for (uint k = 0; k < 7u; ++k) {
            float u = 0.5f * (lo + hi);
            float3 q = old + (b.x.xyz - old) * u;
            float yq; float3 nq;
            if (groundAt(q.xz, yq, nq) && q.y >= yq) lo = u; else hi = u;
        }
        at = old + (b.x.xyz - old) * lo;
        if (!groundAt(at.xz, ys, ns)) return;
        at.y = ys + 0.006f;
        float closing = max(0.f, -dot(b.v.xyz, ns));
        float3 v = b.v.xyz + ns * closing;
        v *= max(0.f, 1.f - b.v.w * closing / max(0.001f, length(v)));
        b.v.xyz = v;
    } else {
        b.v.xyz = 0; b.w.xyz = 0;
    }
    if (actor) {
        if (!groundAt(at.xz, ys, ns)) return;
        at.y = ys + ACTOR_HEIGHT + 0.006f;
    }
    b.x.xyz = at;
    b.x0.xyz = at;   // the rest test below starts from here
    if (buried && !actor) {
        float yf; float3 nf;
        groundAt(at.xz, yf, nf);
        packBody(i, b, iceDepth(b, yf) > 0.f ? PACK_FROZEN : PACK_EMBEDDED, 0u, yf);
    }
}
// RestSupported: still for PACK_QUIET on a static support, slow, no
// connectors, not too large. Actors are never packed (they must stay launchable).
void restPack(uint i, inout Body b) {
    uint at = PACK_STRIDE * i;
    uint key = packs[at];
    if (key == 0u || (b.shape.z & (FLAG_NO_ROTATION | FLAG_AWAKE)) != 0u) { packs[at + 3u] = 0u; return; }
    float r = b.half.w;
    float spin = dot(b.w.xyz, b.w.xyz) * r * r;
    if (dot(b.v.xyz, b.v.xyz) + spin > PACK_SPEED * PACK_SPEED || r > PACK_RADIUS) { packs[at + 3u] = 0u; return; }
    float quiet = asfloat(packs[at + 3u]);
    float3 origin = float3(asfloat(packs[at + 4u]), asfloat(packs[at + 5u]), asfloat(packs[at + 6u]));
    float3 d = b.x.xyz - origin;
    if (quiet <= 0.f || dot(d, d) > PACK_DRIFT * PACK_DRIFT) {
        quiet = 0.f;
        packs[at + 4u] = asuint(b.x.x); packs[at + 5u] = asuint(b.x.y); packs[at + 6u] = asuint(b.x.z);
    }
    quiet += h;
    packs[at + 3u] = asuint(quiet);
    if (quiet < PACK_QUIET || jointCount(i) != 0u) return;
    uint code = 0x3fffffu - (key & 0x3fffffu);   // 0 ground, else base slot + 1
    uint generation = 0u;
    if (code != 0u) {
        Body base = bodies[code - 1u];
        if (dead(base) || !(base.x.w <= 0.f || packed(base))) return;
        generation = base.shape.w;
    }
    float yf; float3 nf;
    groundAt(b.x.xz, yf, nf);
    packBody(i, b, code, generation, yf);
}

// AI_NAV_PHYSICS_GPU_CCD. Jolt's LinearCast for a body that moved far this
// step: the earliest of its gap contacts (C0 > 0 at the step start) that the
// solved motion passed by more than LINEAR_CAST_SLOP gives the fraction of
// the motion it may keep. The velocity is kept, as Jolt does; the contact
// takes it in the next step.
// Speculative contacts with a stationary wall can already be touching
// when the step starts. AVBD may reduce the closing speed without stopping
// the centre before it crosses a thin wall. Clip only normal translation,
// preserving sliding and the velocity seen by the following contact solve.
void wallLimit(inout float3 motion,float3 outward,float gap){
    float allowed=max(gap,0.f);
    float extra=-dot(motion,outward)-allowed;
    if(extra>LINEAR_CAST_SLOP)motion+=extra*outward;
}
// A second impact within this step can send an initially separating
// fragment into a wall. Reuse the existing swept SAT for an otherwise
// empty speculative pair, in the fragment's initial box frame.
void lateWall(Body b, uint j, inout float3 motion) {
    Body wall=bodies[j];
    if(wall.x.w>0.f || kinematic(wall) || wall.shape.y!=1u || b.shape.y!=1u)return;
    float4 a=shapes[2u*b.shape.x],w=shapes[2u*wall.shape.x];
    if(a.w!=SHAPE_BOX||w.w!=SHAPE_BOX)return;
    float4 iq=qconj(b.q0);
    float3 c=qrot(iq,wall.x0.xyz-b.x0.xyz+qrot(wall.q0,w.xyz));
    float3 n;float time;
    if(sweepBox(a.xyz,qrot(iq,motion),shapes[2u*b.shape.x+1u].xyz,c,qmul(iq,wall.q0),
            shapes[2u*wall.shape.x+1u].xyz,time,n)){
        float3 normal=qrot(b.q0,n);
        motion-=normal*((1.f-time)*dot(motion,normal));
    }
}
float3 linearCast(uint i, Body b) {
    float3 motion=b.x.xyz-b.x0.xyz;
    Kin self = kinOfBody(b);
    float t = 1.f;
    uint pc = pairCount(i);
    [loop] for (uint s = 0; s < pc; ++s) {
        Pair p = pairs[i * PAIRS_PER_BODY + s];
        if (p.b == EMPTY) continue;
        if (!p.count) {
            if(p.b!=GROUND)lateWall(b,p.b,motion);
            continue;
        }
        Kin other = otherOf(p.b);
        bool fixedWall = other.mass<=0.f && all(other.x==other.x0);
        [loop] for (uint c = 0; c < p.count; ++c) {
            Contact k = contacts[p.start + c];
            if(fixedWall){wallLimit(motion,k.n.xyz,k.C0.x);continue;}
            if (k.C0.x <= 0.f) continue;
            float3 C, F, ra, rb;
            evaluate(k, p, self, other, 0.f, C, F, ra, rb);
            if (C.x < -LINEAR_CAST_SLOP) t = min(t, k.C0.x / (k.C0.x - C.x));
        }
    }
    uint inCount = neighbourCount(i);
    [loop] for (uint e = 0; e < inCount; ++e) {
        uint slot = edges[edgeBase(contactRow(i)) + e];
        Pair p = pairs[slot];
        Kin owner = kinOf(slot / PAIRS_PER_BODY);
        bool fixedWall=owner.mass<=0.f && all(owner.x==owner.x0);
        [loop] for (uint c = 0; c < p.count; ++c) {
            Contact k = contacts[p.start + c];
            if(fixedWall){wallLimit(motion,-k.n.xyz,k.C0.x);continue;}
            if (k.C0.x <= 0.f) continue;
            float3 C, F, ra, rb;
            evaluate(k, p, owner, self, 0.f, C, F, ra, rb);
            if (C.x < -LINEAR_CAST_SLOP) t = min(t, k.C0.x / (k.C0.x - C.x));
        }
    }
    return motion*saturate(t);
}

[numthreads(THREADS, 1, 1)]
void Finish(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    Body b = bodies[i];
    // Before the incoming list is released below.
    float3 motion=b.x.xyz-b.x0.xyz;
    bool cast=!frozen(b)&&b.x.w>0.f&&max(dot(motion,motion),dot(b.v.xyz,b.v.xyz)*h*h)>.16f*b.half.w*b.half.w;
    if(cast)motion=linearCast(i,b);
    uint impactWake = incoming[INCOMING_COUNT + i];
    incoming[INCOMING_COUNT + i] = 0;   // the next step's loads gather here (AI_NAV_PHYSICS_GPU_FORCES)
    if (b.shape.z & FLAG_FRESH) { b.shape.z &= ~FLAG_FRESH; bodies[i].shape.z = b.shape.z; }   // no longer new
    if (frozen(b)) {
        if (impactWake) bodies[i].w.w = 0.f;
        // Packed rubble resting on a base: a strong hit releases it (RestSupported).
        // Buried rubble is not released by hits, only by loads and excavation.
        if (packed(b) && packs[PACK_STRIDE * i + 1u] < PACK_FROZEN && asfloat(impact[4 + i]) > PACK_IMPACT * b.x.w) {
            unpackBody(i, b);
            bodies[i] = b;
        }
        return;
    }
    float3 vOld = b.v.xyz;
    b.v.xyz = (b.x.xyz - b.x0.xyz) / h;
    b.w.xyz = qdelta(b.q, b.q0) / h * max(0.f, 1.f - angularDamping * h);
    // Jolt's body limits (BodyCreationSettings: mMaxLinearVelocity 500 m/s,
    // mMaxAngularVelocity 0.25 pi 60 rad/s). AI_NAV_PHYSICS_GPU_RIGID
    float vl = length(b.v.xyz), wl = length(b.w.xyz);
    // The pose follows the clamped velocity: a step may not move further than the limit allows.
    if (vl > MAX_LINEAR_SPEED) { b.v.xyz *= MAX_LINEAR_SPEED / vl; b.x.xyz = b.x0.xyz + b.v.xyz * h; }
    if (wl > MAX_ANGULAR_SPEED) { b.w.xyz *= MAX_ANGULAR_SPEED / wl; b.q = qadd(b.q0, b.w.xyz * h); }
    if (!all(isfinite(b.x.xyz)) || !all(isfinite(b.q)) || !all(isfinite(b.v.xyz)) || !all(isfinite(b.w.xyz))) {
        // Last line of defence: back to the step's start, at rest. Counted in the high half of stats[13].
        b.x.xyz = b.x0.xyz; b.q = b.q0; b.v.xyz = 0; b.w.xyz = 0;
        InterlockedAdd(stats[13], 0x10000u);
    }
    if(cast&&all(isfinite(motion))&&isfinite(vl))
        b.x.xyz=b.x0.xyz+motion*min(1.f,MAX_LINEAR_SPEED/max(vl,.001f));
    // Jolt-style rest test: the body must stay inside a small neighbourhood
    // (sleepSpeed * sleepTime) of a reference pose; jitter in place counts as rest.
    float drift = length(b.x.xyz - b.rest.xyz) + length(qdelta(b.q, b.restQ)) * b.half.w;
    if (drift > sleepSpeed * sleepTime || b.w.w <= 0.f) { b.rest = float4(b.x.xyz, 0); b.restQ = b.q; b.w.w = drift > sleepSpeed * sleepTime ? 0.f : h; }
    else b.w.w += h;
    if (b.shape.z & FLAG_NO_ROTATION) { b.w.xyz = 0; b.q = b.q0; }
    {   // Position-only push-out from Narrow, after the velocity: no energy added.
        float3 push = float3(int3(asint(incoming[INCOMING_PUSH + 3u * i]), asint(incoming[INCOMING_PUSH + 3u * i + 1u]),
                                  asint(incoming[INCOMING_PUSH + 3u * i + 2u]))) * PUSH_UNIT;
        float pl = length(push);
        if (pl > DEPEN_MAX) push *= DEPEN_MAX / pl;
        b.x.xyz += push;
    }
    if (b.shape.z & FLAG_AWAKE) b.w.w = 0.f;
    if (b.w.w >= sleepTime) { b.v.xyz = 0; b.w.xyz = 0; }
    else InterlockedAdd(stats[8], 1u);
    // Adaptive warm start: how much of gravity the body actually followed.
    float accel = (vOld.y - b.v.y) / h;
    b.inertia.w = saturate(accel / max(1e-6f, -gravity));
    if (b.x.w > 0.f && !kinematic(b) && b.w.w < sleepTime) {
        belowGrade(i, b);
        if (packing != 0u && !packed(b)) restPack(i, b);
    }
    bodies[i] = b;
}

// AI_NAV_PHYSICS_GPU_PACK. A packed body whose base is gone, reused, or
// moving again is released too (FractureDynamics WakeStack): one level per step.
[numthreads(THREADS, 1, 1)]
void PackSpread(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    Body b = bodies[i];
    if (!packed(b) || dead(b)) return;
    uint code = packs[PACK_STRIDE * i + 1u];
    if (code == 0u || code >= PACK_FROZEN) return;
    uint s = code - 1u;
    bool keep = s < bodyCount;
    if (keep) {
        Body base = bodies[s];
        keep = !dead(base) && base.shape.w == packs[PACK_STRIDE * i + 2u] && (base.x.w <= 0.f || packed(base));
    }
    if (keep) return;
    unpackBody(i, b);
    bodies[i] = b;
}

// AI_NAV_PHYSICS_GPU_TERRAIN. After a terrain edit, wake every body whose
// bounding square overlaps the edited rectangle: sleeping bodies have no
// ground contact, so a crater opening under rubble must wake it to fall.
[numthreads(THREADS, 1, 1)]
void TerrainWake(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount || asuint(terrain[12]) == 0u) return;
    Body b = bodies[i];
#ifdef RIGID_GROUND_GRIP
    if (!dead(b) && b.x.w > 0.f && !kinematic(b) && (b.shape.z & FLAG_NO_ROTATION) == 0u &&
        b.x.x >= terrain[8] && b.x.x <= terrain[10] && b.x.z >= terrain[9] && b.x.z <= terrain[11]) {
        float top;
        float deep = iceDepth(b, top);
        bool held = packed(b) && packs[PACK_STRIDE * i + 1u] == PACK_FROZEN;
        if (!held && deep > ICE_HOLDS) {
            b.x0 = float4(b.x.xyz, 1.f); b.q0 = b.q;
            packBody(i, b, PACK_FROZEN, 0u, top);
            bodies[i] = b;
            return;
        }
        if (held) {
            if (deep >= ICE_FREES) return;
            unpackBody(i, b);
            bodies[i] = b;
            InterlockedAdd(stats[9], 1u);
            return;
        }
    }
#endif
    if (b.x.w <= 0.f || !asleep(b)) return;
    float r = packed(b) ? 0.f : b.half.w;   // packed: its footprint is the point under it
    if (b.x.x + r < terrain[8] || b.x.x - r > terrain[10] || b.x.z + r < terrain[9] || b.x.z - r > terrain[11]) return;
    uint serial = asuint(terrain[13]);
    if (serial != 0u) {
        // Like Jolt, only bodies over samples that really changed in this edit
        // wake: the rectangle of a soil slide can cover half the city.
        float pitch = terrain[3];
        uint nx = asuint(terrain[4]), nz = asuint(terrain[5]);
        int2 a = int2(floor((b.x.xz - r - pitch - float2(terrain[0], terrain[2])) / pitch));
        int2 c = int2(ceil((b.x.xz + r + pitch - float2(terrain[0], terrain[2])) / pitch));
        a = max(a, 0); c = min(c, int2(nx - 1u, nz - 1u));
        uint stamps = TERRAIN_HEADER + nx * nz;
        bool touched = false;
        [loop] for (int z = a.y; z <= c.y && z < a.y + 64 && !touched; ++z)
        [loop] for (int x = a.x; x <= c.x && x < a.x + 64 && !touched; ++x)
            touched = asuint(terrain[stamps + uint(z) * nx + uint(x)]) == serial;
        if (!touched) return;
    }
    if (packed(b)) {
        // AI_NAV_PHYSICS_GPU_PACK (FractureDynamics WakeSurface): buried rubble is
        // released when the dug surface reaches its centre; resting rubble when
        // the ground under it moved by PACK_SHIFT.
        float y; float3 n;
        if (!groundAt(b.x.xz, y, n)) return;
        bool release = packs[PACK_STRIDE * i + 1u] == PACK_EMBEDDED ? b.x.y >= y - 0.008f
                                                                    : abs(y - asfloat(packs[PACK_STRIDE * i + 7u])) >= PACK_SHIFT;
        if (!release) return;
        unpackBody(i, b);
        bodies[i] = b;
        InterlockedAdd(stats[9], 1u);
        return;
    }
    bodies[i].w.w = 0.f;
    InterlockedAdd(stats[9], 1u);
}

// Erase can share an edit batch with another erase, a parent rebase or
// a pose reset. Read only the old poses here. No thread replaces a Body
// until the barrier before ApplyEdits. Repeated requests are idempotent.
void requestWake(uint j, float3 origin, float reach, float3 bound) {
    if (bodies[j].x.w <= 0.f || bodies[j].w.w < sleepTime) return;
    float radius = bodies[j].half.w;
    float3 d = bodies[j].x0.xyz - origin;
    if (dot(d,d) < (reach+radius)*(reach+radius) && all(abs(d) <= bound+radius))
        InterlockedOr(bodies[j].shape.z, FLAG_SUPPORT_REMOVED);
}
void wakeSupport(uint slot) {
    if (stepIndex == 0u) return; // no previous grid after Upload
    Body o = bodies[slot];
    if (dead(o)) return;
    float3 origin = o.x0.xyz;
    float reach = o.half.w + .1f;
    float3 bound = reach;
    if (all(o.half.xyz > 0.f)) {
        float3 x,y,z;
        axes(o.q0,x,y,z);
        bound = min(bound, abs(x)*o.half.x + abs(y)*o.half.y + abs(z)*o.half.z + .1f);
    }
    // The support can span many cells of a finer level. Membership bounds
    // each neighbour radius by half its own cell width. The two prefix
    // offsets delimit the entire level, including coincident hash entries.
    [loop] for (uint L=0; L<GRID_LEVELS; ++L) {
        uint start = cellStart(cellKey(L,0u,0u)), end = cellStart(cellKey(L,1u,0u));
        if (start == end) continue;
        float cell = levelCell(L);
        float3 span = bound + .5f*cell;
        int3 lo = int3(floor((origin-span)/cell)), hi = int3(floor((origin+span)/cell));
        float3 size = float3(hi-lo+1);
        // For a sparse level or a huge support, walk the shorter list.
        if (size.x*size.y*size.z >= float(end-start)) {
            [loop] for (uint at=start; at<end; ++at)
                requestWake(gridHead[GRID_ID+at],origin,reach,bound);
            continue;
        }
        [loop] for (int z=lo.z; z<=hi.z; ++z)
        [loop] for (int y=lo.y; y<=hi.y; ++y)
        [loop] for (int x=lo.x; x<=hi.x; ++x) {
            uint key = cellKey(L,0u,cellHash(int3(x,y,z)));
            uint count = gridHead[key];
            if (!count) continue;
            uint first = cellStart(key);
            [loop] for (uint hop=0; hop<count; ++hop)
                requestWake(gridHead[GRID_ID+first+hop],origin,reach,bound);
        }
    }
    uint largeCount = min(stats[LARGE_BASE], LARGE_MAX);
    [loop] for (uint k=0; k<largeCount; ++k)
        requestWake(stats[LARGE_BASE+1u+k],origin,reach,bound);
}

// AI_NAV_FRACTURE_PHYSICS (P0-2b). A piece broken off a moving body is placed
// by the game from a snapshot one step old; the parent has moved since. Before
// the edits apply (the parent may be erased in the same batch), carry the
// child along: the parent's motion from that snapshot (body.rest = position,
// restQ = rotation, y = velocity with w = generation, qy = angular velocity)
// to its current pose is applied to the child's pose and velocity.
[numthreads(THREADS, 1, 1)]
void RebaseAdds(uint e : SV_DispatchThreadID) {
    if (e >= bodyCount) return;
    Edit r = edits[e];
    if (r.op.y == 2u) { wakeSupport(r.op.x); return; }
    if (r.op.y != 1u || r.op.w == 0u) return;
    Body P = bodies[r.op.w - 1u];
    if (dead(P) || P.x.w <= 0.f || P.shape.w != asuint(r.body.y.w)) return;
    float3 xs = r.body.rest.xyz, vs = r.body.y.xyz, ws = r.body.qy.xyz;
    float4 qd = qmul(P.q, qconj(r.body.restQ));
    float3 x = r.body.x.xyz;
    float3 xn = P.x.xyz + qrot(qd, x - xs);
    r.body.v.xyz += (P.v.xyz + cross(P.w.xyz, xn - P.x.xyz)) - (vs + cross(ws, x - xs));
    r.body.w.xyz += P.w.xyz - ws;
    r.body.x.xyz = xn;
    r.body.q = normalize(qmul(qd, r.body.q));
    edits[e] = r;
}

// AI_NAV_PHYSICS_GPU_EDITS. One thread per record (bodyCount = record count).
// Neighbours are already marked. This dispatch has exactly one writer
// per changed slot, including when two adjacent supports disappear.
[numthreads(THREADS, 1, 1)]
void ApplyEdits(uint e : SV_DispatchThreadID) {
    if (e >= bodyCount) return;
    Edit r = edits[e];
    uint slot = r.op.x;
    if (r.op.y == 1u) {
        Body b = r.body;
        b.shape.z = (b.shape.z & ~FLAG_SUPPORTED) | FLAG_FRESH;   // keep the kind flags the host set
        const uint staged = b.shape.y + ((b.shape.z & FLAG_CUT) ? 1u : 0u) +
            ((b.shape.z & FLAG_GROUPS) ? ((b.shape.y + 15u) >> 4u) + ((b.shape.y + 255u) >> 8u) : 0u);
        [loop] for (uint k = 0; k < staged; ++k) {
            shapes[2 * (b.shape.x + k)] = editShapes[2 * (r.op.z + k)];
            shapes[2 * (b.shape.x + k) + 1] = editShapes[2 * (r.op.z + k) + 1];
        }
        b.w.w = 0.f;                     // awake
        b.shape.z &= ~FLAG_PACKED;
        packs[PACK_STRIDE * slot + 1u] = 0u; packs[PACK_STRIDE * slot + 3u] = 0u;
        b.rest = float4(b.x.xyz, 0);
        b.restQ = b.q;
        b.x0 = float4(b.x.xyz, 0); b.q0 = b.q; b.y = b.x; b.qy = b.q;
        b.inertia.w = 1.f;
        bodies[slot] = b;
        return;
    }
    if (r.op.y == 3u) {
        // Move a kinematic body: start pose and the velocity that reaches the
        // game's target pose over the frame (AI_NAV_PHYSICS_GPU_ACTORS).
        Body k = bodies[slot];
        if (dead(k) || !kinematic(k)) return;
        k.x.xyz = r.body.x.xyz; k.q = r.body.q;
        k.v.xyz = r.body.v.xyz; k.w.xyz = r.body.w.xyz;
        bodies[slot] = k;
        return;
    }
    if (r.op.y == 4u) {
        // Set a moving body's state (replay starting from the game's state).
        Body k = bodies[slot];
        if (dead(k) || k.x.w <= 0.f) return;
        k.x.xyz = r.body.x.xyz; k.q = r.body.q; k.v.xyz = r.body.v.xyz; k.w.xyz = r.body.w.xyz; k.w.w = r.body.w.w;
        if (r.body.w.w < sleepTime && packed(k)) { k.shape.z &= ~FLAG_PACKED; packs[PACK_STRIDE * slot + 1u] = 0u; packs[PACK_STRIDE * slot + 3u] = 0u; }
        k.x0 = float4(k.x.xyz, 0); k.q0 = k.q; k.rest = float4(k.x.xyz, 0); k.restQ = k.q;
        // Its contacts and joints restart: forces warm-started from the old state would kick it.
        // Explicit state takes precedence over removal at the old pose.
        k.shape.z = (k.shape.z & ~FLAG_SUPPORT_REMOVED) | FLAG_FRESH;
        bodies[slot] = k;
        return;
    }
    if (r.op.y != 2u) return;
    Body o = bodies[slot];
    if (dead(o)) return;
    Body z = (Body)0;
    z.x = float4(o.x.xyz, 0);   // keep a finite position; mass 0, no shapes
    z.q = float4(0, 0, 0, 1);
    z.x0 = z.x; z.q0 = z.q; z.restQ = z.q;
    bodies[slot] = z;
}

// ---------------------------------------------------------------- external forces
// AI_NAV_PHYSICS_GPU_FORCES. Run before Predict. Point loads follow
// Fracture::Dynamics::Load exactly: kN at a material point, spread over
// `seconds` after `delay`, optionally with a decaying wave profile; the
// impulse of each tick goes to velocity before the solve (Jolt AddImpulse).
// Loads gather into per-body lists, then each body sums its own in a fixed
// order (deterministic, no float atomics). Force fields are data: one
// descriptor per spell, evaluated for every awake-or-touched body.


[numthreads(THREADS, 1, 1)]
void Loads(uint e : SV_DispatchThreadID) {
    if (e >= asuint(forces[0].x)) return;
    uint at = LOAD_BASE + 6u * e;
    uint4 r0 = asuint(forces[at]);
    if ((r0.y & 1u) == 0u) return;
    uint slot = r0.x;
    Body b = bodies[slot];
    if (dead(b) || b.x.w <= 0.f || b.shape.w != r0.z) { forces[at] = asfloat(uint4(r0.x, 0u, r0.z, 0u)); return; }
    float4 r1 = forces[at + 1], r2 = forces[at + 2], r3 = forces[at + 3];
    if (r0.y & 2u) { r2.xyz = qrot(qconj(b.q), r2.xyz - b.x.xyz); r0.y &= ~2u; }
    float wait = min(h, r2.w);
    r2.w -= wait;
    float elapsed = min(h - wait, r1.w);
    if (elapsed > 0.f) {
        // Steep leading edge and decaying pressure over the exact substep;
        // the total impulse stays force * seconds (FractureDynamics).
        float stepT = r3.x > 0.f ? elapsed * (2.f * r1.w - elapsed) / r3.x : elapsed;
        float3 arm = qrot(b.q, r2.xyz);
        forces[at + 4] = float4(r1.xyz * stepT, 0);
        forces[at + 5] = float4(arm, 0);
        r1.w -= elapsed;
        uint k;
        InterlockedAdd(incoming[INCOMING_COUNT + slot], 1u, k);
        if (k < LOADS_PER_BODY) incoming[EDGE_SCRATCH + slot * LOADS_PER_BODY + k] = e;
        if (r1.w <= 1e-6f) r0.y = 0u;
    }
    forces[at] = asfloat(r0);
    forces[at + 1] = r1;
    forces[at + 2] = r2;
}

// One field: velocity change for a body at p this step.
float3 fieldDelta(uint f, float3 p, float mass) {
    uint at = 1u + 4u * f;
    float4 f0 = forces[at], f1 = forces[at + 1], f2 = forces[at + 2];
    uint4 f3 = asuint(forces[at + 3]);   // type, mode, start step, end step
    if (stepIndex < f3.z || stepIndex >= f3.w) return 0;
    float3 d = p - f0.xyz;
    float r = length(d), R = f0.w;
    if (r >= R) return 0;
    float fall = smoothstep(R, 0.f, r);  // 1 at the centre, 0 at R
    float3 dir = 0;
    if (f3.x == 1u) dir = r > 1e-4f ? d / r : float3(0, 1, 0);           // radial (negative strength pulls in)
    else if (f3.x == 2u) dir = f1.xyz;                                   // directional push
    else if (f3.x == 3u) {                                               // planar shear: slab around the blade plane
        float off = dot(d, f2.xyz);
        if (abs(off) >= f2.w) return 0;
        dir = f1.xyz;
        fall *= 1.f - abs(off) / f2.w;
    } else if (f3.x == 4u) {                                             // vortex about axis f1
        float3 t = cross(f1.xyz, d);
        float l = length(t);
        dir = l > 1e-4f ? t / l : 0;
    }
    float a = f1.w * fall;               // mode 0: acceleration m/s^2, mode 1: force kN (t m/s^2)
    if (f3.y == 1u) a /= max(mass, 1e-6f);
    return dir * (a * h);
}

#ifdef RIGID_GRIP_PAGE
// The two that look at the speed the body has: the drag of a wind, and a hand
// that gathers (PhysicsForceField.h Stream, Gather). The hand also carries what
// it holds, so its weight comes off here and Predict puts it on again.
float3 fieldHand(uint f, Body b) {
    uint at = 1u + 4u * f;
    float4 f0 = forces[at], f1 = forces[at + 1], f2 = forces[at + 2];
    uint4 f3 = asuint(forces[at + 3]);
    if (f3.x < 5u || stepIndex < f3.z || stepIndex >= f3.w) return 0;
    float3 d = b.x.xyz - f0.xyz;
    if (f3.x == 5u) {
        float s = dot(d, f1.xyz);
        if (s < 0.f || s > f2.w) return 0;
        float3 off = d - f1.xyz * s;
        float r = .35f * f0.w + s / 7.f, k = exp(-dot(off, off) / (r * r)) * (1.f - .6f * s / f2.w);
        if (k < .02f) return 0;
        float3 u = f1.xyz * (f1.w * k) - b.v.xyz;
        float area = 1.8f * b.half.w * b.half.w;       // of a block in its bounding sphere
        return u * (1.f - exp(-.5f * .0012f * 1.1f * area / b.x.w * length(u) * h));
    }
    float r = length(d), R = f0.w;
    if (r >= R || b.half.w > .5f * R) return 0;
    float hold = 1.f - smoothstep(.6f * R, R, r);
    float3 want = f2.xyz - d * min(3.f, f1.w / max(r, .01f)) + cross(f1.xyz, d) * min(.9f, .5f * f1.w / max(r, .01f));
    float3 dv = want - b.v.xyz - float3(0, gravity * h, 0);
    return dv * min(1.f, f2.w * hold * h / max(length(dv), 1e-6f));
}
#endif

#ifdef RIGID_FLOATS
// AI_NAV_PHYSICS_AFLOAT (PhysicsAfloat.h). forces[forces[0].z + 4 slot]:
//   r0 = (generation, first step without, slope of the plane as two halves, 1 round)
//   r1 = (level at the centre of mass, flow x, flow z, drag)
//   r2 = (half extents of what displaces, m^3)  r3 = (its middle from the centre of mass, -)
// The impulse and the turn of this step: weight's other half, so `gravity * h`
// here is the one that Predict adds. Four quarters across the axis that stands
// most upright float for themselves: they right a plate, tip it with the plane
// of a wave, and what lifts sits in the middle of the part under water, which
// lays a pole down. Returns the share under water.
float afloat(uint i, Body b, out float3 J, out float3 L) {
    J = 0; L = 0;
    uint at = asuint(forces[0].z);
    if (!at) return 0;
    at += 4u * i;
    uint4 r0 = asuint(forces[at]);
    if (stepIndex >= r0.y || r0.x != b.shape.w) return 0;
    float4 r1 = forces[at + 1], r2 = forces[at + 2];
    float3 middle = qrot(b.q, forces[at + 3].xyz);
    float2 slope = float2(f16tof32(r0.z), f16tof32(r0.z >> 16));
    float3 ax[3] = { qrot(b.q, float3(1, 0, 0)), qrot(b.q, float3(0, 1, 0)), qrot(b.q, float3(0, 0, 1)) };
    float size[3] = { r2.x, r2.y, r2.z };
    uint t = 1u;
    if (abs(ax[0].y) > abs(ax[1].y) + .05f) t = 0u;
    if (abs(ax[2].y) > abs(ax[t].y) + .05f) t = 2u;
    uint one = (t + 1u) % 3u, two = (t + 2u) % 3u;
    float3 rise = float3(ax[t].y * size[t], ax[one].y * size[one], ax[two].y * size[two]);
    bool round_ = (r0.w & 1u) != 0u;
    float up = max(.01f, round_ ? .95f * length(rise) : abs(rise.x) + .5f * (abs(rise.y) + abs(rise.z)));
    // Its bobbing makes waves, which take it away again; only what cuts the surface does.
    float bob = 1.6f * sqrt(-gravity / (2.f * up));
    float mass = .25f * b.x.w, volume = .25f * r2.w, area = .25f * r1.w * pow(max(r2.w, 1e-6f), 2.f / 3.f);
    float under = 0;
    [unroll] for (uint k = 0; k < 4u; ++k) {
        float3 arm = middle + ax[one] * ((k & 1u ? .5f : -.5f) * size[one]) + ax[two] * ((k & 2u ? .5f : -.5f) * size[two]);
        float s = saturate((r1.x + dot(slope, arm.xz) - (b.x.y + arm.y - up)) / (2.f * up));
        if (s <= 0.f) continue;
        if (round_) s *= s * (3.f - 2.f * s);      // the volume below the plane, not the height
        arm -= ax[t] * ((rise.x < 0.f ? -1.f : 1.f) * (1.f - s) * size[t]);
        float3 rel = float3(r1.y, 0, r1.z) - b.v.xyz - cross(b.w.xyz, arm);
        // .5 rho Cd A u^2 for the step, never past the speed of the water.
        float3 j = rel * (mass * (1.f - exp(-.5f * area * s * length(rel) * h / mass)));
        j.y += rel.y * mass * (1.f - exp(-bob * 4.f * s * (1.f - s) * h));
        j.y -= gravity * h * volume * s;
        J += j;
        L += cross(arm, j);
        under += .25f * s;
    }
    return under;
}
#endif

[numthreads(THREADS, 1, 1)]
void ApplyForces(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    Body b = bodies[i];
    if (dead(b) || b.x.w <= 0.f) { incoming[INCOMING_COUNT + i] = 0; return; }
#ifdef RIGID_FLOATS
    float3 lift, turn;
    bool swims = afloat(i, b, lift, turn) > 0.f;
    if (swims && (asleep(b) || packed(b))) {
        // What lies on the bed stays there until the stream could move it.
        float rests = -b.x.w * gravity * h - lift.y;
        if (packs[PACK_STRIDE * i + 1u] == PACK_FROZEN && packed(b)) swims = false;
        else if (rests > .02f * b.x.w * -gravity * h && length(lift.xz) < .35f * rests) swims = false;
        else {
            b.shape.z &= ~FLAG_PACKED;
            packs[PACK_STRIDE * i + 1u] = 0u; packs[PACK_STRIDE * i + 3u] = 0u;
            b.w.w = 0.f; b.rest = float4(b.x.xyz, 0); b.restQ = b.q;
        }
    }
    if (swims) {
        float3x3 If = float3x3(b.inertia.x, b.inertiaOff.x, b.inertiaOff.y,
                               b.inertiaOff.x, b.inertia.y, b.inertiaOff.z,
                               b.inertiaOff.y, b.inertiaOff.z, b.inertia.z);
        b.v.xyz += lift / b.x.w;
        b.w.xyz += qrot(b.q, solveSym3(If, qrot(qconj(b.q), turn)));
        bodies[i] = b;
    }
#endif
    uint n = min(incoming[INCOMING_COUNT + i], LOADS_PER_BODY);
    incoming[INCOMING_COUNT + i] = 0;   // Predict also clears it before reusing the scratch space
    float3 dv = 0, dL = 0;
    if (n) packs[PACK_STRIDE * i + 3u] = 0u;   // a pulse restarts its quiet time
    if (n) {
        uint base = EDGE_SCRATCH + i * LOADS_PER_BODY;
        [loop] for (uint a = 1; a < n; ++a) {       // fixed summation order
            uint v = incoming[base + a];
            uint c = a;
            [loop] for (; c > 0 && incoming[base + c - 1] > v; --c) incoming[base + c] = incoming[base + c - 1];
            incoming[base + c] = v;
        }
        float3 J = 0;
        [loop] for (uint k = 0; k < n; ++k) {
            uint at = LOAD_BASE + 6u * incoming[base + k];
            float3 j = forces[at + 4].xyz;
            J += j;
            dL += cross(forces[at + 5].xyz, j);
        }
        dv = J / b.x.w;
    }
    uint fields = asuint(forces[0].y);
    [loop] for (uint f = 0; f < fields; ++f) dv += fieldDelta(f, b.x.xyz, b.x.w);
#ifdef RIGID_GRIP_PAGE
    [loop] for (uint e = 0; e < fields; ++e) dv += fieldHand(e, b);
#endif
    if (!n && dot(dv, dv) < 1e-12f) return;
    if (packed(b)) {
        // A load always releases it; a spell field only when it pushes noticeably.
        if (!n && dot(dv, dv) < 0.05f * 0.05f) return;
        if (packs[PACK_STRIDE * i + 1u] == PACK_FROZEN) return;   // ice is stronger than that; it breaks as a whole (Shatter)
        b.shape.z &= ~FLAG_PACKED;
        packs[PACK_STRIDE * i + 1u] = 0u;
    }
    b.v.xyz += dv;
    if (n) {
        float3x3 Ib = float3x3(b.inertia.x, b.inertiaOff.x, b.inertiaOff.y,
                               b.inertiaOff.x, b.inertia.y, b.inertiaOff.z,
                               b.inertiaOff.y, b.inertiaOff.z, b.inertia.z);
        b.w.xyz += qrot(b.q, solveSym3(Ib, qrot(qconj(b.q), dL)));
    }
    // A push wakes the body: it moves from this step.
    b.w.w = 0.f;
    b.rest = float4(b.x.xyz, 0);
    b.restQ = b.q;
    bodies[i] = b;
}

// AI_NAV_PHYSICS_GPU_EVENTS. Start a new collection window (once per frame,
// or per step): clear the counters and every body's strongest impulse.
[numthreads(THREADS, 1, 1)]
void ClearEvents(uint i : SV_DispatchThreadID) {
    if (i < slotCapacity) impact[4 + i] = 0u;
    if (i == 0) { impact[0] = 0u; impact[1] = 0u; impact[2] = 0u; impact[3] = bodyCount; }   // bodyCount = event capacity here
#ifdef RIGID_EVENT_PAGE
    if (i < 4u) impact[EVENT_PREDICATES + i] = 0u;
#endif
}

// AI_NAV_PHYSICS_GPU_JOINTS. After Predict, before colouring: drop joints whose
// bodies are gone, place new anchors, warm start, list each joint on both
// bodies. A joint spreads wakefulness: like a Jolt island, a moving body wakes
// the sleeping body it is joined to (island sleep below, SleepInit .. SleepApply).
[numthreads(THREADS, 1, 1)]
void JointPrepare(uint e : SV_DispatchThreadID) {
    if (e >= asuint(joints[0].x)) return;
    uint at = 1u + 6u * e;
    uint4 j0 = asuint(joints[at]);
    float4 j1 = joints[at + 1], j2 = joints[at + 2];
    uint flags = asuint(j1.w);
    if ((flags & 1u) == 0u) return;
    Body A = bodies[j0.x];
    Body B = (Body)0;
    bool ground = j0.y == GROUND;
    if (!ground) B = bodies[j0.y];
    if (dead(A) || A.shape.w != j0.z || (!ground && (dead(B) || B.shape.w != j0.w))) {
        joints[at + 1] = float4(j1.xyz, asfloat(0u));
        return;
    }
    if (flags & 2u) {   // world point -> body frames, from the pose this step starts at
        float3 p = j1.xyz;
        j1.xyz = qrot(qconj(A.q0), p - A.x0.xyz);
        j2.xyz = ground ? p : qrot(qconj(B.q0), p - B.x0.xyz);
        flags &= ~2u;
        joints[at + 3] = 0;
        joints[at + 4] = 0;   // k = 0 marks a new joint below
    }
    float3 pA = A.x0.xyz + qrot(A.q0, j1.xyz), pB = ground ? j2.xyz : B.x0.xyz + qrot(B.q0, j2.xyz);
    joints[at + 5] = float4(pA - pB, 0);
    bool resting = still(A) && (ground || still(B));
    flags = resting ? (flags & ~4u) : (flags | 4u);
    if (resting) {
        joints[at + 1] = float4(j1.xyz, asfloat(flags));
        joints[at + 2] = j2;
        return;   // neither end moves: not listed, lambda kept for when the pair wakes
    }
    float ma = still(A) ? 0.f : A.x.w, mb = (ground || still(B)) ? 0.f : B.x.w;
    float meff = (ma > 0.f && mb > 0.f) ? ma * mb / (ma + mb) : max(max(ma, mb), A.x.w);
    float kFloor = kMin * meff;
    float3 k = joints[at + 4].xyz;
    if (k.x <= 0.f) k = max(kFloor, kStart * meff / (h * h));
    else k = clamp(gamma * k, kFloor, kMax);
    // A body put in a new state (or new) restarts its joints too (AI_NAV_PHYSICS_GPU_EDITS).
    bool fresh = (A.shape.z & FLAG_FRESH) != 0u || (!ground && (B.shape.z & FLAG_FRESH) != 0u);
    joints[at + 3] = float4(fresh ? 0 : alpha * gamma * joints[at + 3].xyz, 0);
    joints[at + 4] = float4(fresh ? max(kFloor, kStart * meff / (h * h)) : k, 0);
    joints[at + 1] = float4(j1.xyz, asfloat(flags));
    joints[at + 2] = j2;
    // Listed only on an end that is solved this step (same reason as incoming lists).
    if (!frozen(A)) appendEdge(jointRow(j0.x), e, contactCapacity + 2u * e);
    if (!ground && !frozen(B)) appendEdge(jointRow(j0.y), e, contactCapacity + 2u * e + 1u);
}

// AI_NAV_PHYSICS_GPU_JOINTS. Island sleep, as Jolt: bodies held together by
// joints sleep together and wake together. Before Predict, every joined body
// takes the smallest rest time in its island (spread a few joints per step):
// the island falls asleep only when all of it has rested for sleepTime, and
// any moving member keeps (or makes) the whole island awake. Per-body sleep
// alone let the slow base of a toppling tower fall asleep and pin the tower.
// Deterministic: Jacobi hops between two scratch copies (TENTATIVE and
// COLOR_LIST, unused until colouring), with order-free InterlockedMin.
uint restBits(Body b) {
    if (dead(b) || b.x.w <= 0.f || packed(b)) return 0xffffffffu;
    return (b.shape.z & FLAG_SUPPORT_REMOVED) ? 0u : asuint(max(b.w.w, 0.f));
}
[numthreads(THREADS, 1, 1)]
void SleepInit(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    uint r = restBits(bodies[i]);
    colorData[TENTATIVE + i] = r;
    colorData[COLOR_LIST + i] = r;
}
[numthreads(THREADS, 1, 1)]
void SleepSpread(uint e : SV_DispatchThreadID) {
    if (e >= asuint(joints[0].x)) return;
    uint at = 1u + 6u * e;
    uint4 j0 = asuint(joints[at]);
    if ((asuint(joints[at + 1].w) & 1u) == 0u || j0.y == GROUND) return;
    uint ra = colorData[TENTATIVE + j0.x], rb = colorData[TENTATIVE + j0.y];
    if (ra == 0xffffffffu || rb == 0xffffffffu) return;   // static or gone: not part of an island
    uint m = min(ra, rb);
    InterlockedMin(colorData[COLOR_LIST + j0.x], m);
    InterlockedMin(colorData[COLOR_LIST + j0.y], m);
}
[numthreads(THREADS, 1, 1)]
void SleepCopy(uint i : SV_DispatchThreadID) {
    if (i < bodyCount) colorData[TENTATIVE + i] = colorData[COLOR_LIST + i];
}
[numthreads(THREADS, 1, 1)]
void SleepApply(uint i : SV_DispatchThreadID) {
    if (i >= bodyCount) return;
    uint r = colorData[TENTATIVE + i];
    if (r == 0xffffffffu) return;
    float t = asfloat(r);
    Body b = bodies[i];
    if (t < b.w.w) {
        if (asleep(b) && t < sleepTime) InterlockedAdd(stats[9], 1u);   // woken by its island
        bodies[i].w.w = t;
    }
}
