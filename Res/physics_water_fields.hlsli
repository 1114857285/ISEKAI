#include "../Physics/PhysicsWaterPools.h"
// Shared field indices in the simulation and both surface draws.
// Field 0/1, 2/3 and 4/5 are depth and the two centre velocities. The
// Footprint borrows UPPER_FLOOR and the three reconstruction fields
// as four probe accumulators. CloseSeams resolves them before simulation.
static const uint RAW_LO=11, RAW_HI=12, UPPER_FLOOR=13;
static const uint OVER=14, OVER_X=16, OVER_Z=17;
static const uint SILT=18, RESERVE=20, LEVEL=21, FOAM=22;
static const uint CONTACT_MASK=23, UPPER_MASK=24;
// The first 64 words beyond the dense grid hold the discrete pour weights.
// Two ping-pong pools follow the weights. Only the
// 48-byte spray and 64-byte free-flight headers join the delayed summary.
static const uint RETURN=25, SILT_OVER=26, SHEET_LINKS=28;
static const uint SLOPE_LOW=29,SLOPE_HIGH=30,TOP_U=31,TOP_W=33,WAVE_MAP=35;
// Last lower-bed contact (quarter seconds + 1), lower coverage, upper coverage.
static const uint SHORE_HISTORY=37,RETURN_TOP=38;
float bankCover(uint history,bool roof){
    return float((history>>(roof?26u:20u))&63u)*(1./63.);
}
// A retreating skin lies on the local support. It has no velocity, water
// mass, hydraulic head, sediment or contact impulse of its own.
float bankFilm(float phase){return .026*phase*phase;}
static const uint EDGE_X0=UPPER_FLOOR,EDGE_X1=SHEET_LINKS,EDGE_Z0=SLOPE_LOW,EDGE_Z1=SLOPE_HIGH;
static const uint SILLS=10,ADVECTED=SHEET_LINKS;
// Fluxes live until Depth. Reuse the same memory for the filtered stage,
// side geometry and normals only after that pass has retired.
static const uint VIS_LOW=6,VIS_HIGH=7;
static const uint MOM_X=RAW_LO,MOM_Z=RAW_HI,TOP_MOM_X=SLOPE_LOW,TOP_MOM_Z=SLOPE_HIGH;
static const uint RIM_X=RAW_LO,RIM_Z=RAW_HI; // used only from Reconstruct to draw
uint packValues(float2 v){return f32tof16(v.x)|(f32tof16(v.y)<<16u);}
float2 unpackValues(uint b){return f16tof32(uint2(b&65535u,b>>16u));}
#if defined(CROWN_WAVE_LIVELY)||defined(CROWN_NEAR_WAVES)
// AI_NAV_WATER_WIND. How much the light wind shows on water of this speed
// (m/s). It is all there is to see on a still pool, and nothing on a
// current above 2.5 m/s, whose own motion covers it. The wave solver and
// the shading table below its cell size take the same share.
static const float2 windWay=float2(.9468,-.3218);
float windShare(float speed){return 1.-smoothstep(.3,2.5,speed);}
#endif
static const uint dropBytes=32u,headerBytes=48u;
// The compute stream is also the indirect draw. Select its topology with
// the raster shaders so earlier executables can still draw triangle lists.
#if defined(CROWN_WATER_STRIP)
static const uint waterQuadVertices=4u;
float2 waterQuadCorner(uint id){return float2((id&1u)?1:-1,(id&2u)?1:-1);}
#else
static const uint waterQuadVertices=6u;
float2 waterQuadCorner(uint id){
    return float2((id==1||id==4||id==5)?1:-1,(id==2||id==3||id==5)?1:-1);
}
#endif
static const float dropVolume=.001f; // m^3 per airborne parcel
uint dropBase(uint n,uint layer){
    return (n*WATER_FIELDS+64u)*4u+layer*(headerBytes+dropsMax*dropBytes);
}
static const uint fallBytes=64u,fallHeaderBytes=64u;
static const float fallUnit=1./4096.; // m^3
uint fallBase(uint n,uint ping){
    return dropBase(n,2u)+ping*(fallHeaderBytes+fallsMax*fallBytes);
}
// High nibble 0 = free edge (bit 26 terrain, bits 2..25 cell, 0..1 normal),
// 1 = pressure
// column, 2 = cavity closure, 3 reserved for through-flow. Higher values
// are crests. Column IDs keep 24 source bits, 3 lane bits, 1 deck bit.
bool isColumn(uint edge){uint kind=edge>>28u;return kind==1u||kind==2u;}
struct Fall {
    float3 p; uint units;
    float3 v; float age;
    float concentration,initialY,period; uint edge;
    // Free outlets only: a negative span means a wall has broken the
    // stream. Then -1-span is age at contact and head is fan speed.
    float span,agitation,head,dye;
    uint birth;
};
uint binBase(uint n){return fallBase(n,2u);}
uint linkBase(uint n){return binBase(n)+binCount*4u;}
uint cohortBase(uint n){return linkBase(n)+fallsMax*4u;}
uint statsBase(uint n){return cohortBase(n)+cohortCount*4u;}
// Eight samples per coarse interval. Keep these offsets identical to
// kWaveBytes in PhysicsGpuWater.cpp. Page zero in WAVE_MAP means dry.
uint waveCounter(uint n){return statsBase(n)+16u;}
// A spare word in the 16-byte header. BeginDrops clears it before
// MoveFalls reserves extra slots for the current substep only.
uint splitCounter(uint n){return waveCounter(n)+4u;}
// Cumulative denied requests (ambient, local contact) in the two spare
// words. Unlike the per-pass wave counters these reset only with the flood.
uint sprayReject(uint n){return waveCounter(n)+8u;}
uint waveOwner(uint n,uint ping,uint page){return waveCounter(n)+16u+4u*(ping*wavePages+page);}
uint waveState(uint n,uint ping,uint index){return waveOwner(n,2u,0u)+4u*(ping*64u*wavePages+index);}
uint waveForce(uint n,uint index){return waveState(n,2u,index);}
uint waveNormal(uint n,uint index){return waveState(n,3u,index);}
#if defined(CROWN_WAVE_LINKS)
uint waveLinks(uint n,uint page){return waveState(n,4u,0u)+16u*page;}
#endif
#if defined(CROWN_WAVE_LINKS)||defined(CROWN_NEAR_WAVES)
// AI_NAV_WATER_NEAR_WAVES. A camera-centred 512虏 ripple grid (5 cm) after
// the page links: a 32-byte header (active, origin cell xz, cell size),
// then two pings of packed (height, vertical velocity) and one integer
// impulse word per cell. Storage wraps, so the window scrolls in place.
static const uint nearSide=512u;
uint nearBase(uint n){return waveState(n,4u,0u)+16u*wavePages;}
uint nearCell(uint n,uint ping,uint slot){return nearBase(n)+32u+4u*(ping*nearSide*nearSide+slot);}
uint nearSlot(int2 w){
    const int side=int(nearSide);
    int2 s=(w%side+side)%side;
    return uint(s.x)+nearSide*uint(s.y);
}
#endif
#if defined(CROWN_FLIP)
// AI_NAV_WATER_FLIP. The near-camera 3-D particle water follows the 5 cm
// ripple grid: a header (indirect arguments, window, meters), 144 column
// records, then two pings of 32-byte particles. PhysicsGpuFlip.cpp and
// the surface shaders read the same offsets.
static const uint flipCapacity=1179648u,flipHeader=256u,flipRecord=144u,flipParcel=32u,
    flipSide=12u,flipSlots=144u; // most columns along a side, and in all
static const uint FLIP_MOVE=0u,FLIP_SPAWN=24u,FLIP_RELAX=36u,FLIP_DRAW=60u,FLIP_COUNT=76u,
    FLIP_LISTS=84u,FLIP_SPAWNS=92u,FLIP_LOST=96u,FLIP_WINDOW=100u,FLIP_EXITS=120u,
    FLIP_KILLED=124u,FLIP_BORN=128u,FLIP_FULL=132u,FLIP_WET=136u,FLIP_PING=140u,FLIP_AIR=144u,
    FLIP_SCOUT=160u,FLIP_CAUSES=176u,FLIP_RIM=192u,FLIP_SHOW=208u,FLIP_IDLE=212u,
    FLIP_LOFT=216u,FLIP_LANDED=220u,FLIP_PUSH=224u,FLIP_LINGER=232u,
    FLIP_WANTED=240u; // columns with a cause; refused: roof or depth; seen but not taken; steep and without a cause
static const uint COL_OWNER=0u,COL_COUNT=4u,COL_NEXT=8u,COL_EXIT=12u,COL_GATE=16u,COL_SKIM=20u,
    COL_SPAWN=24u,COL_PREFIX=28u,COL_REST=32u,COL_MX=36u,COL_MZ=40u,COL_SIDES=44u,COL_FILL=48u,COL_AIR=52u,COL_BULK=56u,COL_SILT=60u,COL_INFLOW=64u,
    COL_VY=68u,COL_VV=72u,COL_CALM=76u,COL_FOAM=80u,COL_TOPS=84u,COL_ORPHAN=88u,
    COL_PRESS=92u,COL_PUSH=96u,COL_SHOWN=100u,COL_LAST=104u,COL_FLY=108u,
    COL_LOWN=112u,COL_LOWX=116u,COL_LOWZ=120u, // the lowest third: number, momentum
    COL_SHARE=124u,                            // how freely its particles move (Seal)
    COL_AGE=128u;                              // seconds since it was filled (Select)
uint flipBase(uint n){return nearBase(n)+32u+12u*nearSide*nearSide;}
uint flipColumn(uint n,uint slot){return flipBase(n)+flipHeader+flipRecord*slot;}
uint flipParticle(uint n,uint ping,uint k){
    return flipBase(n)+flipHeader+flipSlots*flipRecord+flipParcel*(ping*flipCapacity+k);
}
uint flipSlot(int2 s){return uint(s.x)%flipSide+flipSide*(uint(s.y)%flipSide);}
// Which water the depth field gets wrong (Scout, Spread): 64 x 64 columns
// ahead of the camera, two words each: column + 1, then
// bits 0-3 cause, 4-7 ring (0 cause, 1-3 margin, 15 none), 8-15 hold,
// 16-17 margin in columns, 18 too deep or roofed, 19 too far, 20-29 size/16 m,
// 30 a burst: the surface falls steeper than 30 degrees, as when a dam goes,
// 31 wider cells: a stream over a bank, or a burst deeper than 3.5 m. A wall, a fall and a bank go to the particles:
// at the first two the water is no longer one height per place, behind the
// third it turns over in an eddy that a mean speed cannot hold. A bore or a
// jump on level ground stays in the depth field, which carries it as a
// shock, with foam. They are found for the map alone.
static const uint WHY_WALL=1u,WHY_RISE=2u,WHY_JUMP=4u,WHY_FALL=8u,WHY_BURST=0x40000000u,WHY_BANK=0x80000000u,
    WHY_ANY=0xc000000fu,WHY_PARTICLES=0xc0000009u;
uint flipMap(uint n,int2 s){return flipParticle(n,2u,0u)+8u*(uint(s.x&63)+64u*uint(s.y&63));}
// Parcels that flew out of the window and came down in this column in the
// current step, on the bed or on the storey above: number, momentum x and z
// (1/1024 m/s), square of the vertical speed (1/16). Scout hands them over.
uint flipLand(uint n,int2 s,bool roof){return flipParticle(n,2u,0u)+32768u+32u*(uint(s.x&63)+64u*uint(s.y&63))+(roof?16u:0u);}
// AI_NAV_WATER_SOAK. The state of the columns of a bank that water soaks
// into, for the ground shader: window origin and a flag, then a word each
// with how full, how soft and how cracked (three bytes). PhysicsSeepage.h.
static const uint soakSide=64u;
uint soakBase(uint n){return flipParticle(n,2u,0u)+163840u;}
uint soakWord(uint n,uint2 p){return soakBase(n)+16u+4u*(p.x+soakSide*p.y);}
uint soakFlow(uint n,uint2 p){return soakWord(n,p)+4u*soakSide*soakSide;}
// AI_NAV_WATER_PLUNGE. What the free falls of the depth field bring down in
// a column in one step, for the 64 x 64 columns of flipMap: units of
// fallUnit, their place x and z in the column (1/64 pitch), momentum x, y, z
// (1/16 m/s), how many of them the particles took, and what it was over the
// last fifth of a second: discharge per metre and speed (two half floats).
uint flipRain(uint n,int2 s){return soakBase(n)+16u+8u*soakSide*soakSide+32u*(uint(s.x&63)+64u*uint(s.y&63));}
// AI_NAV_WATER_BASE. The surface near the view, one field for everything that
// moves it: 1024 x 1024 cells of 6.25 cm (physics_swell.hlsl). A header (live,
// first cell x and z, cell), then per cell: height and rise; the transform;
// the bodies in it; the kicks and the froth of this frame; two pings of foam;
// and what is drawn at five sizes: height and foam, slope x and z, half floats.
static const uint swellSide=1024u,swellCells=1048576u,swellLevels=5u;
uint swellBase(uint n){return flipRain(n,int2(0,0))+131072u;}
uint swellWave(uint n,uint c){return swellBase(n)+64u+8u*c;}
uint swellWork(uint n,uint c){return swellBase(n)+64u+8u*(swellCells+c);}
uint swellHull(uint n,uint c){return swellBase(n)+64u+16u*swellCells+4u*c;}
uint swellKick(uint n,uint c){return swellBase(n)+64u+20u*swellCells+4u*c;}
uint swellFroth(uint n,uint c){return swellBase(n)+64u+24u*swellCells+4u*c;}
uint swellFoam(uint n,uint ping,uint c){return swellBase(n)+64u+(28u+4u*ping)*swellCells+4u*c;}
// Lumps of froth: how many were born, then 32 bytes each: x, z, height over
// the calm level, age; life, seed, own velocity x and z.
static const uint frothCapacity=196608u;
uint frothBase(uint n){return swellBase(n)+64u+47u*swellCells;}
uint frothLump(uint n,uint k){return frothBase(n)+64u+32u*k;}
uint swellShown(uint n,uint level,uint2 s){
    uint side=swellSide>>level,first=(4u*(swellCells-side*side))/3u; // cells of the larger levels
    // On a multiple of 512, so that it can be copied into a texture (GpuSwell::Picture).
    return ((swellBase(n)+64u+36u*swellCells+511u)&~511u)+8u*(first+s.x+side*s.y);
}
// AI_NAV_WATER_BRINK. Water over an edge near the view (physics_nappe.hlsl).
// A header: arguments of the dispatch and, at 16, of the draw. Then a word for
// each sixteenth of the two faces of 64 x 64 columns, the tops of the stones
// on 1024 x 1024 cells of 19 cm, and the streams: place and m^3; velocity and
// seconds in the air; the point of the edge that it left, its half axes, how
// much air is in it; silt. PhysicsGpuNappe.h has the same numbers.
static const uint brinkSide=64u,crestSide=1024u,shedCapacity=65536u;
uint brinkBase(uint n){return frothLump(n,frothCapacity);}
uint brinkSlot(uint n,uint2 s,uint axis,uint k){return brinkBase(n)+64u+4u*(k+16u*(axis+2u*(s.x+brinkSide*s.y)));}
uint crestCell(uint n,uint2 f){return brinkBase(n)+64u+128u*brinkSide*brinkSide+4u*(f.x+crestSide*f.y);}
uint shedParcel(uint n,uint k){return brinkBase(n)+64u+128u*brinkSide*brinkSide+4u*crestSide*crestSide+64u*k;}
// AI_NAV_WATER_PUFF. A parcel of spray used to be one litre for all its life,
// so half a hundred tons of torn water were fifty thousand parcels. Now it is
// a puff: whatever flies alike within a metre or two of it joins it, and it
// gets heavier and wider (PuffGather, PuffStore in physics_nappe.hlsl). The
// litres and the spread stand in the middle of its seed; a parcel that has
// joined another leaves a free slot behind, which the next step closes.
static const uint puffSlots=16384u,puffBytes=48u;
static const float puffStep=.05,puffGone=1.e9;
static const uint puffGrains=4u;        // as many wisps of mist does a puff have, at most
uint puffLitres(uint seed){return ((seed>>18u)&1023u)+1u;}
float puffReach(uint seed){return float((seed>>12u)&63u)*puffStep;} // rms distance from its centre
uint puffPack(uint seed,uint litres,float reach){
    return (seed&0xf0000fffu)|((min(litres,1024u)-1u)<<18u)|(min(63u,uint(reach/puffStep+.5))<<12u);
}
uint puffSlot(uint n,uint k){return shedParcel(n,shedCapacity)+puffBytes*k;}
// Share of a falling packet that is drawn as its streams, by its distance.
// All of it, as far as one can see; how finely it is divided follows the
// distance (Shed).
float nappeNear(float d){return smoothstep(3000.,2600.,d);}
// Where a stream ends and a body of water begins, by its flow for each metre of
// the edge: below half a cubic metre per second it is threads and drops, above
// two it is the lake itself that bends over the edge. holds: the metres that
// such a flow stays in one piece, 6 q^.32: 4.8 and 7.5.
float nappeBody(float holds){return smoothstep(4.8,7.5,holds);}
// AI_NAV_WATER_DRAPE. Bodies of water that fall: one surface through all that
// left the edge in the last four seconds (Hang, Pick, Drape in
// physics_nappe.hlsl). A header with the arguments of the draw at 16; a head
// for each of 4096 stretches of edge: its key, when it last had water, what
// stone juts out before it, its height; 64 rows for each, one for each
// sixteenth of a second: place, moment; velocity and flow; depth, silt, moment
// of leaving. Then the stretches that are shown, their pieces of eight rows,
// and the knots of the surface, three to a row.
static const uint drapeFaces=4096u,drapeRows=64u,drapeShown=1536u,drapeStrips=12288u,drapeKnot=48u,drapeTall=65u,
    footGrains=7u,footDrops=48u, // wisps and drops at the foot of each of its stretches (AI_NAV_WATER_FOOT)
    drapeAcross=6u,drapeDown=3u; // fine squares in one of the falling surface, along the edge and down
static const float drapeRate=16.;
uint drapeBase(uint n){return puffSlot(n,puffSlots);}
uint drapeHead(uint n,uint k){return drapeBase(n)+64u+16u*k;}
uint drapeRow(uint n,uint k,uint r){return drapeHead(n,drapeFaces)+32u*(r+drapeRows*k);}
uint drapeList(uint n,uint j){return drapeRow(n,drapeFaces,0u)+16u*j;}
uint drapeStrip(uint n,uint j){return drapeList(n,drapeShown)+4u*j;}
uint drapeAt(uint n,uint j,uint row,uint c){return drapeStrip(n,drapeStrips)+drapeKnot*(c+3u*(row+drapeTall*j));}
// AI_NAV_WATER_STAIN. How high the water has stood in each column, and how high
// it has thrown drops: metres + 1024, 0 where it never was.
uint stainAt(uint n,uint i){return drapeAt(n,drapeShown,0u,0u)+8u*i;}
// AI_NAV_WATER_AIR. The power of what came down on each column in the last half
// second, W/m^2, on the ground and on a deck (half floats).
uint stirAt(uint n,uint i){return stainAt(n,n)+4u*i;}
static const float stirMemory=.5;
// AI_NAV_WATER_CREST. Lumps that a wave has thrown up, listed for each frame:
// the draw arguments (32 bytes), then which of the falls they are.
static const uint crestCapacity=fallsMax,crestDrops=40u;
uint crestArgs(uint n){return stirAt(n,n);}
uint crestLump(uint n,uint k){return crestArgs(n)+32u+4u*k;}
// AI_NAV_WATER_DROPS. The parcels of the solver that have come off, listed in
// each step (Blend in physics_flip.hlsl): the draw arguments of their drops,
// those of the puffs, then which particles they are. How many drops each is
// drawn as, at most, with three corners each. AI_NAV_WATER_ROULETTE: an entry
// stands for two of the drops of a parcel (21 bits which one, 2 bits which of
// its drops, 5 bits for how many like it it stands, in sixths of a doubling,
// 3 bits for how close they are together, and whether white water that flies
// here is rough with drops all over).
static const uint loftCapacity=131072u,dropsTorn=8u,dropsPuff=64u,FLIP_KEEP=152u;
// Of these eight bits the lowest three say how muddy the parcel is. It takes
// that along: clear water that falls past a muddy river stays clear.
float loftMud(uint word){return float((word>>8u)&7u)*(1./7.);}
float loftThread(uint word){return smoothstep(.30,.70,float((word>>8u)&255u)*(1./255.));} // AI_NAV_WATER_RAGS
uint loftArgs(uint n){return crestLump(n,crestCapacity);}
uint loftItem(uint n,uint k){return loftArgs(n)+32u+4u*k;}
// AI_NAV_WATER_FLYING. Puffs and thrown lumps used to be drawn as 64 and 40
// drops each, wherever they were, and most of these found only in the vertex
// shader that they were not needed: 20 million vertices with a quarter of the
// city under water. Now each frame lists the ones in view, in blocks of eight
// drops: which one, which of its blocks, for how many like it it stands (in
// sixths of a doubling). Where they are finer than the pixels, or more than
// flyBudget in all, some are left out, each by a number of its own.
// Ahead of the list of the puffs: draw arguments of their drops, of the mist
// of the lumps, and the share that is kept.
static const uint flyCapacity=131072u,flyBudget=65536u,blockDrops=8u;
uint flyArgs(uint n){return loftItem(n,loftCapacity);}
uint flyItem(uint n,uint k){return flyArgs(n)+64u+4u*k;}
// AI_NAV_WATER_CROWDED. How many falling parcels are in each bin (mixFalls).
uint crowdAt(uint n,uint bin){return flyItem(n,flyCapacity+bin);}
uint flyCode(float part){return min(31u,uint(-6*log2(part)+.5));}
float flyStands(uint code){return exp2(float(code&31u)*(1./6.));}
// A particle outside every column of its own, in free flight.
static const uint flipAloft=0x01000000u;
#endif
uint randomBits(uint n){
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;return n^(n>>16);
}
float randomDrop(uint seed) {return (randomBits(seed)&0xffffffu)*(1./16777216.);}
static const uint waterTileTop=0x80000000u;
static const uint sheetHeader=40u,sheetIndex=0xffffffu;  // 2 draws and up to 4096² columns
static const float waterDryLevel=-8192.f;
// Flight laboratory. A separate allocation exists only during inspection.
// The optional bench record is an ordered set of observations, independent
// of the render camera. Keep in sync with PhysicsWaterLab.inl.
static const uint sampleSide=128u,hitSlots=2048u,trackSlots=49152u;
static const uint sprayMeters=544u,hydroMeters=sprayMeters+64u;
static const uint hydroKinds=7u,landingMeters=hydroMeters+32u*hydroKinds;
static const uint hitOffset=landingMeters+48u,airOffset=hitOffset+48u*hitSlots;
static const uint gridOffset=airOffset+48u*trackSlots;
static const uint probeBytes=gridOffset+48u*sampleSide*sampleSide;
uint sprayTag(uint ping,uint id){return probeBytes+(ping*dropsMax+id)*4u;}
uint dyeField(uint n,uint field,uint i){return probeBytes+4u*(2u*dropsMax+field*n+i);}
static const uint dyeDebug=0x1000000u;
