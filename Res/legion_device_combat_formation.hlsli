#ifndef ISEKAI_LEGION_DEVICE_FORMATION
#define ISEKAI_LEGION_DEVICE_FORMATION
// Squads writes this UAV once. The same dispatch-barrier snapshot drives
// both formation steering and elite skill utility.
struct Formation {
    float3 medic; uint hasMedic;
    float2 center; float morale, pressure;
    uint state; float elapsed, rallyCooldown, routeCooldown;
    float rallyBoost; uint strength; float2 slotCenter;
};
static const uint Advancing=0,Engaged=1,Pressing=2,UnderPressure=3,BackThreat=4,
    Wavering=5,FallingBack=6,Rallying=7;
RWStructuredBuffer<Formation> team : register(u6);

// Charge and lunge are motor commands, not prescribed action displacements.
static const uint ChargeTravel=0x2000u, LungeTravel=0x4000u;
#endif
