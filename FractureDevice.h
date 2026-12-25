#pragma once
#include "FracturePhysicsReport.h"
#include "D3D12PhaseTrace.h"
#include "FractureSkin.h"
#include "Physics/PhysicsForceField.h"
#include "Physics/PhysicsAfloat.h"
#include "Physics/PhysicsWaterLoad.h"
#include "Physics/PhysicsFrameClock.h"
#include <cstring>
#include <memory>
#include <vector>

struct ID3D12GraphicsCommandList;
struct ID3D12PipelineState;
struct ID3D12Resource;
struct ID3D12DescriptorHeap;
struct D3D12_CPU_DESCRIPTOR_HANDLE;
class PrimitiveRenderer;
struct RenderFrameContext;
struct ShadowRenderContext;
namespace Phys { class GpuWater; }

namespace Fracture {
struct RigidTransform;
struct RigidPose;
struct Facing;
struct Finish;
using WaterEntry=void(*)(void* user,V surface,V velocity,float radius,float speed);
struct Impact {
    Carve carve;
    V contact, normal;
    std::uint32_t sequence=0;
    // Zero addresses standing material. A detached assembly is only addressed
    // by its current generation (it can have fractured again since aiming).
    std::uint32_t body=0;
    V travel{};
    bool collision=false;
    bool radial=false;
    float impulse=0,closing=0;
    bool settlement=false;
    // Encoded topology ID + 1. Zero means no release. Topology already
    // uses one-based plan IDs and can also contain an unnamed structure 0.
    std::uint32_t flooded=0;
    void ReleaseSupport(std::uint32_t topologyID){settlement=true;flooded=topologyID+1u;}
    std::uint32_t ReleasedSite()const{return flooded-1u;}
    // Standing tile contact retains Topology's site ID. Zero = no site filter.
    std::uint32_t struck=0;
    // A solid moving through standing material, without an air blast.
    // carve describes its swept core. The wider band covers its shoulders.
    bool squeeze=false,expanding=false;
    bool breach=false; // pressure across a damaged web, not an explosive hit
    float overhang=0;
    // Only for settlement. Indexed by one-based structure ID, 0 excludes
    // unchanged sites, other values encode original bearing area + 1.
    std::vector<std::uint32_t> failedBearings;
    // AI_NAV_CROWN_ELEMENTS_SWAY. Stems that broke, any number in one edit:
    // their structures carry `parted` and the height of the break above their
    // base in millimetres in failedBearings, and here where they part, how far
    // each leaned there (rad, about that axis) and how it turns on (rad/s), in
    // the order of the structures.
    static constexpr std::uint32_t parted=0x80000000u;
    struct Stem {std::uint32_t structure=0;V foot{},tilt{},spin{};};
    std::vector<Stem> stems;
    // AI_NAV_FRACTURE_SLICE. A blade through the structure `struck`: no material
    // is lost, every joint across the plane is. `contact` lies on it, `travel` is
    // its normal, upwards. What was held only by those joints is a body, and it
    // meets what is below on the plane and not on the steps of the lattice.
    bool slice=false;
    // AI_NAV_FRACTURE_HOLE. With `hole` > 0 not a plane but all that is nearer than
    // that to `contact` (travel 0: a ball), or to the line from it along `travel`
    // for `length` m: gone, no rubble. What it carried comes down.
    float hole=0,length=0;
    // AI_NAV_CROWN_STRIKES. More blows for the same edit, each `struck` on a
    // structure of its own: they share no cell, so the GPU works them all out
    // at once and each is then released by its own momentum.
    std::vector<Impact> rest;
};
struct FloodState {
    struct Reading {
        // site is the one-based structure in Topology, never a palette slot.
        unsigned site=0;
        float shear=0,tip=0,force=0,weight=0,damage=0;
        V centre{},action{};
        float Ratio() const {return std::max(shear,tip);}
    };
    struct Break {
        // Ground, standing site, moving body. 0 keeps other causes unclassified.
        unsigned kind=0,other=0,pieces=0;
        float speed=0,impulse=0;
    };
    struct Motion {
        unsigned site=0,id=0;
        bool lost=false;
        V centre{},roof{};
        float tilt=0,travel=0,speed=0;
        Break fracture{};
    } motion;
    Impact yield{};
    Reading peak{},giving{};
    std::vector<Reading> readings;
    unsigned wet=0,submitted=0,buildings=0;
    std::vector<Phys::WaterLoad::Sweep> sweeps;
    std::vector<Phys::WaterLoad::Aperture> openings;
    std::vector<Phys::WaterLoad::Throat> throats;
    std::vector<Phys::WaterLoad::Screen> screens;
    Impact tear{};
    float localHead=0,localDamage=0,localArea=0,localLoad=0;
    unsigned localSite=0;
};
// Borrowed for the current fence-completed hit, until its next submission.
// Density integral is device-authored. Both terrain and rigid bodies sample
// the identical field before another edit can overwrite the staging buffer.
struct PressureField {
    const std::uint32_t* samples=nullptr;
    float reach=0;
    float Sample(V offset) const {
        if(!samples||!(reach>0))return 0.f;
        const float q=(offset.x*offset.x+offset.y*offset.y+offset.z*offset.z)/(reach*reach);
        if(!(q<1.f))return 0.f;
        const auto bin=[&](float x){return unsigned(std::clamp(int(std::floor(x*(32.f/reach)+32.f)),0,63));};
        const unsigned i=bin(offset.x)+64u*bin(offset.y)+4096u*bin(offset.z);
        float t;
        std::memcpy(&t,samples+i,sizeof(t));
        return std::isfinite(t)?std::clamp(t,0.f,1.f)*(1.f-q)*(1.f-q)/(1.f+2.f*q):0.f;
    }
};
// Airborne soil shares the indirect spall bins. A packet has a measurable
// bulk volume, remains off the ground until deposition and is never counted
// as a structural cell.
struct Grain {
    V centre;
    float span;
    V spin;
    std::uint32_t seed;
};
inline constexpr unsigned maxGrains=32768;
// One-time transfer of airborne fines. The two high bits distinguish
// masonry, rock, dry soil and timber. Size is the cube root of m^3.
struct Fines {
    V p;
    float size;
    V v;
    std::uint32_t seed;
};
static_assert(sizeof(Fines)==32);
// Negative radii describe an optical plume attached to a fracture or
// impact. No mass is removed a second time from the physical grain.
inline Fines DustCloud(V position,float radius,V velocity,std::uint32_t seed,std::uint32_t kind) {
    return {position,-radius,velocity,(seed&0x3fffffffu)|((kind&3u)<<30)};
}
inline constexpr float looseSoilSift=.45f, splinterSift=.08f;
inline constexpr float splinterSpan=.14f;
inline bool IsPowder(float volume,float longest) {
    return longest<=splinterSpan&&volume<=splinterSift*splinterSift*splinterSift;
}
enum class Poll { None, Waiting, Ready, Error };
enum class Start { Submitted, Retry, Unavailable };

using PhaseTrace=D3D12PhaseTrace;
// The volume owns no game entities. A render list is borrowed for one
// recording serial only. CPU proxies consume completed change records.
class Device {
    struct State;
    std::unique_ptr<State> state_;
    unsigned groundRevision_=0;
    float physicsMs_=0,gpuStepMs_=0;
public:
    Device();
    ~Device();
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    bool Init(const Topology&,const Heightfield&,V origin,const Skin* surface=nullptr);
    void Trace(PhaseTrace*);
    void TakeFalls(std::vector<FallEvent>& out);
    // Character bodies join only while separated from their footing.
    bool LaunchActor(std::uint32_t row,V foot,V impulse,float tonnes);
    bool ActorFlight(std::uint32_t row,V& foot,V& velocity,bool& supported) const;
    void LandActor(std::uint32_t row);
    // AI_NAV_CROWN_ELEMENTS: loose blocks of ice (Assembly::AddPiece). kN, tonnes.
    bool AddPiece(std::uint32_t id,V half,const RigidPose& pose,float density,float friction=.09f);
    bool PiecePose(std::uint32_t id,RigidPose& pose) const;
    // AI_NAV_FRACTURE_FOLLOW (Assembly): the cell of a tile at a point as built; where that is now. 0 in its place, 1 loose, 2 gone.
    std::uint32_t CellAt(std::uint32_t tile,V p) const;
    std::uint32_t Follow(std::uint32_t cell,V& p,V& n) const;
    void PushPiece(std::uint32_t id,V force,V at,float seconds);
    // Another look for one of the skin's decorations, from the next frame on.
    void Decorate(const std::vector<std::pair<std::uint32_t,Facing>>&);
    // A stem of wood that is not cut: its foot and its top drawn this far off (x, z; z, x of the top). Null: upright.
    void Lean(std::uint32_t tile,const Finish& asBuilt,const float* offsets);
    void Fields(const Phys::ForceField* list,unsigned count);
    void Float(const Phys::Afloat* list,unsigned count);   // pieces in water (AI_NAV_PHYSICS_AFLOAT)
    void DropPiece(std::uint32_t id);
    void TakeDepartures(std::vector<std::uint32_t>& tileIds);
    // AI_NAV_PHYSICS_LOAD_GRAPH: tiles found overloaded since the last call.
    struct Crush { V centre,half; float ratio,load; std::uint32_t tile; };
    void TakeCrushing(std::vector<Crush>& out);
    void TakeFines(std::vector<Fines>& out);
    void Bury(V eye,float seconds,std::vector<Burial>& out);   // AI_NAV_CROWN_RUIN_WRITEBACK
    bool CastDebris(V from,V unit,V half,float& distance,V& normal,std::uint32_t& id,float minMass=0) const;
    void PushDebris(V from,V unit,V half,float distance,float speed);
    // Provide pristine ground for a repeatable trial with a new physics world.
    void Restart(const Heightfield* initial=nullptr);
    // The shared candidate stream must cover the actual viewing camera
    // on every frame. Cache fills can additionally request offscreen casters.
    void Sight(V camera,V forward,float cosHalfDiagonal,bool allCasters);
    void Reset();
    bool Available() const;
    PressureField PublishedPressure() const;
    bool Terrain(const Heightfield&,unsigned x0,unsigned z0,unsigned x1,unsigned z1,const SoilState* soil=nullptr);
    std::uint64_t GroundAddress() const;
    ID3D12Resource* GroundBuffer() const;
    void Sediment(const std::vector<Grain>&);
    void BeginFrame(ID3D12GraphicsCommandList*);
    Start Submit(const Impact&,bool retirePanel);
    // True only when all the referenced GPU readbacks have retired
    // and publishing cannot require recording an extra copy.
    bool CanPublishAfterDraw() const;
    Poll Read(Publication&);
    void Tick(float dt);
    Phys::FrameTime PlanFrame(float wall);
    // After submission, the assembly can finish on a compute fence.
    // Join before any more reads or edits, normally after the frame fence.
    void AdvanceSubmitted(float dt);
    void FinishSubmitted();
    PhysicsReport Physics() const;
    void LoadView(bool visible);
    // Supplying this frame's camera requests deferred facade surfaces.
    // In that case, call CullCamera before the main color pass.
    bool PrepareDraw(ID3D12GraphicsCommandList*,PrimitiveRenderer&,const RenderFrameContext* cullCamera=nullptr);
    enum class Casters : unsigned { All, Fixed, Moving };
    // Monotone until Restart: detached material never becomes structural again.
    unsigned ReleasedCells() const;
    // AI_NAV_CROWN_SHADOW_R2. With `resting`, Fixed also holds the bodies in
    // Assembly::restBits and Moving leaves them out; RestEpoch changes with
    // that set. A cache fill needs every static caster.
    unsigned RestEpoch() const;
    unsigned GroundRevision() const { return groundRevision_; }   // changes with every Terrain()
    // AI_NAV_PHYSICS_WATER: raster the standing cells into the water bed.
    bool WaterFootprint(Phys::GpuWater&);
    void WaterLoads(const Phys::WaterLoad::Grid&,float seconds,FloodState&);
    // Drag and buoyancy on the rubble (Assembly::Flow); sample as there.
    struct Wader {V centre,half;float turn[4];V velocity,spin;float weight;};
    void Waders(bool(*sample)(void* user,V p,float& surface,V& flow),void* user,V eye,size_t limit,std::vector<Wader>& out)const;
    void WaterFlow(bool(*sample)(void* user,V p,float& surface,V& flow),void* user,float seconds,WaterEntry entry,
                   bool(*plane)(void* user,V p,float& level,V& flow,V& slope)=nullptr);
    // Optional observer. Uses the same completed physical centre as the water load.
    void VisitBodies(void(*visit)(void*,unsigned,V,float),void* user) const;
    unsigned RestingBodies() const;
    std::vector<unsigned> bakedRest_;   // AI_NAV_CROWN_SHADOW_R2: restBits when the cache was last saved
    bool Shadow(const ShadowRenderContext&,PrimitiveRenderer&,Casters casters=Casters::All,bool resting=false);
    bool Occluders(const RenderFrameContext&,PrimitiveRenderer&,ID3D12PipelineState* depth);
    // After the last shadow pass and opaque terrain, before Main.
    bool CullCamera(const RenderFrameContext&,ID3D12DescriptorHeap* depthSrv);
    // Instances the camera cull kept, from a readback a few frames old (~0u before the first).
    unsigned KeptInstances() const;
    // AI_NAV_CROWN_FRONT_FACES: the camera passes draw three cube faces (the
    // vertex program picks those facing the eye); set with the program.
    void SetFrontFaces(bool on){frontFaces_=on;}
    bool frontFaces_=false;
    // Depth of exactly the instances Main will draw (after CullCamera).
    bool Prepass(const RenderFrameContext&,PrimitiveRenderer&,ID3D12PipelineState* depth);
    // AI_NAV_CROWN_DEFERRED: the instances of Main into explicit targets (the G-buffer).
    bool MainTargets(const RenderFrameContext&,PrimitiveRenderer&,ID3D12PipelineState* pso,
                     const D3D12_CPU_DESCRIPTOR_HANDLE* targets,unsigned count);
    bool Main(const RenderFrameContext&,PrimitiveRenderer&,ID3D12PipelineState* opaque=nullptr,
              std::size_t ownerRtv=0);
    // Borrowed between PrepareDraw and submission; includes visual interpolation.
    const std::vector<RigidTransform>& DrawingTransforms() const;
    // GPU world: the draw palette is built on the GPU (AI_NAV_FRACTURE_POSE_GATHER);
    // DrawingTransforms then holds the CPU display poses only while this is on.
    void KeepCpuPoses(bool on);
};
} // namespace Fracture
