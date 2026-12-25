// Same ABI whether populated on CPU (hybrid) or in MakeSnapshot (resident).
struct Actor {
    float3 position; uint id;
    uint generation, faction, flags, squad;
    float health; float2 front; uint targetSquad;
    float2 slot; float radius, depth;
    float3 medic; float priority;
    uint preferred, preferredGen, unused0, unused1;
};
struct Decision {
    uint id, generation, epoch, flags;
    uint target, targetGen, contacts, awareness;
    float2 push; float contactScale, score;
};
static const uint Eligible = 1, OnGround = 2, HasTactic = 4, Ranged = 8, Backline = 16,
    Breaker = 32, Shield = 64, EliteSword = 128, Threatened = 256, Scan = 512, Steer = 1024;
