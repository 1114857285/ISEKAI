// AI_NAV_FRACTURE_DYNAMICS. Topology changes occur between updates. Jolt
// workers only report contacts, never alter the playing world's structures.
#include "FractureDynamics.h"
#include <cstdio>

#if defined(DX12_ENABLE_JOLT_BACKEND) && __has_include(<Jolt/Jolt.h>)
#include "FractureTopology.h"
#include <Jolt/Jolt.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/ContactConstraintManager.h>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory_resource>
#include <mutex>
#include <thread>
#include <unordered_map>

// Shared with JoltPhysicsBackend.cpp. The factory and dispatch tables belong
// to the process, while bodies, workers and callbacks belong to this world.
void AcquireJoltPhysicsLibrary();
void ReleaseJoltPhysicsLibrary();

namespace Fracture {
namespace {
using U=std::uint32_t;
// Crown Fall can have ~31k fixed sites plus ~30k fragments before a
// second strike. Contact manifolds (including compounds) outnumber bodies.
// Scratch::contacts follows this same limit; never resume a failed update.
constexpr U bodyLimit=131072, pairLimit=262144, constraintLimit=196608;
static_assert(constraintLimit<=JPH::ContactConstraintManager::cMaxContactConstraintsLimit);
static_assert(pairLimit<=JPH::ContactConstraintManager::cMaxBodyPairsLimit);
constexpr JPH::ObjectLayer fixedLayer=0, movingLayer=1;
constexpr JPH::BroadPhaseLayer movingTree(1);
bool IsActor(U id){return id-Dynamics::actorBase<Dynamics::actorLimit;}

struct LibraryRef {
    LibraryRef() { AcquireJoltPhysicsLibrary(); }
    ~LibraryRef() { ReleaseJoltPhysicsLibrary(); }
};

JPH::Vec3 Vec(V p) { return {p.x,p.y,p.z}; }
JPH::RVec3 Pos(V p) { return {p.x,p.y,p.z}; }
template<class T> V From(const T& p) { return {float(p.GetX()),float(p.GetY()),float(p.GetZ())}; }
float EdgeRadius(V half) { return std::min(.02f,.1f*std::min({half.x,half.y,half.z})); }

struct Layers final : JPH::BroadPhaseLayerInterface, JPH::ObjectVsBroadPhaseLayerFilter,
                      JPH::ObjectLayerPairFilter {
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(JPH::uint8(layer));
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer==movingTree ? "Falling" : "Supported";
    }
#endif
    bool ShouldCollide(JPH::ObjectLayer a,JPH::BroadPhaseLayer b) const override {
        return a==movingLayer || b==movingTree;
    }
    bool ShouldCollide(JPH::ObjectLayer a,JPH::ObjectLayer b) const override {
        return a==movingLayer || b==movingLayer;
    }
};

#include "FracturePairs.inl"

struct ContactTotals {
    std::uint64_t added=0,persisted=0,ground=0,estimated=0;
};
struct Contacts final : JPH::ContactListener {
    float interval=float(Dynamics::tick);
    // The caller helps execute jobs while waiting at the barrier. Its slot
    // is 0. Each pool thread owns a different slot for the life of the pool.
    static constexpr U maxWorkers=12;
    inline static thread_local const Contacts* pool=nullptr;
    inline static thread_local U worker=0;
    struct Hit {
        TouchEvent event;
        std::uint64_t first;
    };
    struct Bearing { JPH::BodyID top,base; float vertical; V foot; };
    using Pairs=std::pmr::map<std::uint64_t,Hit>;
    struct alignas(64) Lane {
        std::pmr::unsynchronized_pool_resource nodes;
        Pairs pairs{&nodes};
        ContactTotals totals;
        DebrisContact::Totals narrow;
        std::vector<Bearing> supports;
        std::bitset<bodyLimit> touched;
        std::bitset<Dynamics::actorLimit> supported;
        bool overflow=false;
    };
    std::array<Lane,maxWorkers+1> lanes;
    bool observeFalls=false;
    U count=1;
    // Jolt serializes callbacks for one pair, even when CCD reports it
    // again on another thread. Only hits for the same key need comparable
    // timestamps, so avoid one shared counter for the whole collapse.
    struct Order { std::atomic<std::uint64_t> next{0}; };
    std::array<Order,256> sequence;

    void Start(JPH::JobSystemThreadPool& jobs) {
        const U logical=std::thread::hardware_concurrency();
        // The render thread also solves jobs. Leave hardware threads for
        // submission and audio on machines running other workloads.
        const U threads=std::clamp(logical*2u/3u,1u,maxWorkers);
        jobs.SetThreadInitFunction([this](int index){ pool=this; worker=U(index)+1; });
        jobs.SetThreadExitFunction([](int){ pool=nullptr; worker=0; });
        jobs.Init(JPH::cMaxPhysicsJobs,JPH::cMaxPhysicsBarriers,int(threads));
        count=U(jobs.GetMaxConcurrency());
    }
    void Clear() {
        for (U i=0;i<count;++i) {
            lanes[i].pairs.clear();
            lanes[i].supports.clear();
            lanes[i].supported.reset();
            if(observeFalls)lanes[i].touched.reset();
            lanes[i].overflow=false;
        }
    }
    static bool Stronger(const TouchEvent& a,const TouchEvent& b) {
        return a.impulse>b.impulse || (a.impulse==b.impulse && a.speed>b.speed);
    }
    void Keep(Lane& lane,const TouchEvent& e) {
        const auto key=(std::uint64_t(e.a)<<32)|e.b;
        const auto stamp=[&] {
            auto& order=sequence[Hash(e.a ^ (e.b*0x9e3779b9u)) % sequence.size()];
            return Hit{e,order.next.fetch_add(1,std::memory_order_relaxed)};
        };
        auto found=lane.pairs.lower_bound(key);
        if (found==lane.pairs.end() || found->first!=key) {
            // Do not divide the limit by thread count. A single worker
            // can legitimately encounter every pair in an island.
            if (lane.pairs.size()>=pairLimit) { lane.overflow=true; return; }
            lane.pairs.emplace_hint(found,key,stamp());
        } else if (Stronger(e,found->second.event)) {
            found->second=stamp();
        }
    }
    // Only after PhysicsSystem::Update has joined all contact writers.
    // Merge in canonical pair order, charging the world limit once per key.
    bool Collect(std::vector<TouchEvent>& out) const {
        std::array<Pairs::const_iterator,maxWorkers+1> cursor;
        for (U i=0;i<count;++i) {
            if (lanes[i].overflow) return false;
            cursor[i]=lanes[i].pairs.begin();
        }
        for (;;) {
            const Pairs::value_type* best=nullptr;
            for (U i=0;i<count;++i) {
                if (cursor[i]==lanes[i].pairs.end()) continue;
                const auto& entry=*cursor[i];
                if (!best || entry.first<best->first) best=&entry;
                else if (entry.first==best->first) {
                    const auto& a=entry.second;
                    const auto& b=best->second;
                    if (Stronger(a.event,b.event) ||
                        (a.first<b.first && !Stronger(b.event,a.event))) best=&entry;
                }
            }
            if (!best) return true;
            if (out.size()>=pairLimit) { out.clear(); return false; }
            out.push_back(best->second.event);
            for (U i=0;i<count;++i)
                if (cursor[i]!=lanes[i].pairs.end() && cursor[i]->first==best->first) ++cursor[i];
        }
    }

    void OnContactAdded(const JPH::Body& a,const JPH::Body& b,const JPH::ContactManifold& m,
                        JPH::ContactSettings& settings) override {
        auto& lane=lanes[pool==this?worker:0];
        ++lane.totals.added;
        Record(lane,a,b,m,settings);
    }
    void OnContactPersisted(const JPH::Body& a,const JPH::Body& b,const JPH::ContactManifold& m,
                            JPH::ContactSettings& settings) override {
        auto& lane=lanes[pool==this?worker:0];
        ++lane.totals.persisted;
        Record(lane,a,b,m,settings);
    }
    void Record(Lane& lane,const JPH::Body& a,const JPH::Body& b,const JPH::ContactManifold& m,
                JPH::ContactSettings& settings) {
        if(observeFalls){
            // Include resting, speculative and sliding contacts, even when
            // they carry too little impulse to trigger material damage.
            if(a.IsDynamic())lane.touched[a.GetID().GetIndex()]=true;
            if(b.IsDynamic())lane.touched[b.GetID().GetIndex()]=true;
        }
        // Point velocities include the swing of a tall body around its COM.
        const auto n=m.mWorldSpaceNormal;
        const U first=U(a.GetUserData()),second=U(b.GetUserData());
        if(IsActor(first)||IsActor(second)){
            // A body brushing a vertical face or descending together with
            // a slab is not standing. Only an upward, compressive contact
            // with a stable, non-character surface may end a launch.
            if(m.mPenetrationDepth>=-.006f){
                if(IsActor(first)&&!IsActor(second)&&n.GetY()<-.48f&&
                   (b.IsStatic()||b.GetLinearVelocity().GetY()>-1.5f))
                    lane.supported.set(first-Dynamics::actorBase);
                if(IsActor(second)&&!IsActor(first)&&n.GetY()>.48f&&
                   (a.IsStatic()||a.GetLinearVelocity().GetY()>-1.5f))
                    lane.supported.set(second-Dynamics::actorBase);
            }
            return; // keep solver contacts, never promote them to masonry impacts
        }
        // Record actual downward support, not merely broad-phase overlap.
        // The contact normal points from body 1 to body 2. Do not promote
        // a speculative gap or an active neighbour to a fixed foundation.
        if(m.mPenetrationDepth>=-.004f&&!m.mRelativeContactPointsOn1.empty()&&!m.mRelativeContactPointsOn2.empty()){
            if(n.GetY()>.48f&&a.IsStatic()&&b.IsDynamic())lane.supports.push_back({b.GetID(),a.GetID(),n.GetY(),From(m.GetWorldSpaceContactPointOn1(0))});
            if(n.GetY()<-.48f&&b.IsStatic()&&a.IsDynamic())lane.supports.push_back({a.GetID(),b.GetID(),-n.GetY(),From(m.GetWorldSpaceContactPointOn2(0))});
        }
        const bool ground=!a.GetUserData()||!b.GetUserData();
        if (ground) ++lane.totals.ground;
        float speed=0,slip=0;
        JPH::RVec3 contact=JPH::RVec3::sZero();
        for (U i=0;i<m.mRelativeContactPointsOn1.size();++i) {
            const auto p=m.mBaseOffset+.5f*(m.mRelativeContactPointsOn1[i]+m.mRelativeContactPointsOn2[i]);
            const auto relative=a.GetPointVelocity(p)-b.GetPointVelocity(p);
            const float closing=relative.Dot(n);
            if (!ground) slip=std::max(slip,(relative-n*closing).LengthSq());
            if (closing>speed) { speed=closing; contact=p; }
        }
        // Polished or powdered stone can slide on an opened joint. Keep
        // normal contact and the full resting friction as motion dies away.
        // The road is rough even at speed.
        if(!ground)
            settings.mCombinedFriction*=.16f+.84f/(1.f+.82f*slip);
        // Ignore resting load, separating contacts and speculative points
        // too far away to close within this substep.
        if (speed<1.f || m.mPenetrationDepth+speed*interval<-.0001f) return;
        ++lane.totals.estimated;
        JPH::CollisionEstimationResult estimate;
        JPH::EstimateCollisionResponse(a,b,m,estimate,settings.mCombinedFriction,
                                       settings.mCombinedRestitution,1.f,4);
        float impulse=0;
        for (const auto& sample:estimate.mImpulses) impulse+=sample.mContactImpulse;
        if (!(impulse>0) || !std::isfinite(impulse) || !std::isfinite(speed)) return;
        TouchEvent e{U(a.GetUserData()),U(b.GetUserData()),From(contact),From(n),speed,impulse};
        if (!Finite(e.point) || !Finite(e.normal)) return;
        if (a.IsStatic() || (!b.IsStatic() && e.a>e.b)) {
            std::swap(e.a,e.b);
            e.normal=e.normal*-1.f;
        }
        Keep(lane,e);
    }
    ContactTotals TakeTotals() {
        ContactTotals totals;
        for (U i=0;i<count;++i) {
            auto& t=lanes[i].totals;
            totals.added+=t.added; totals.persisted+=t.persisted;
            totals.ground+=t.ground; totals.estimated+=t.estimated;
            t={};
        }
        return totals;
    }
};

// Same LIFO pool and fallback as Jolt's TempAllocatorImplWithMallocFallback.
// The job dependencies serialize accesses, even across different workers.
struct Scratch final : JPH::TempAllocator {
    // ContactConstraintManager reserves its worst-case constraint block
    // every tick, independently of the number of contact points in use.
    static constexpr size_t contacts=size_t(constraintLimit)*JPH::ContactConstraintManager::cMaxConstraintSize;
    static constexpr size_t capacity=32u*1024u*1024u+contacts;
    JPH::TempAllocatorImpl pool{capacity};
    JPH::TempAllocatorMalloc fallback;
    size_t peak=0;
    U spills=0;
    void* Allocate(JPH::uint bytes) override {
        if (!pool.CanAllocate(bytes)) { ++spills; return fallback.Allocate(bytes); }
        void* result=pool.Allocate(bytes);
        peak=std::max(peak,pool.GetUsage());
        return result;
    }
    void Free(void* p,JPH::uint bytes) override {
        if (!p || pool.OwnsMemory(p)) pool.Free(p,bytes);
        else fallback.Free(p,bytes);
    }
};
struct Activations final : JPH::BodyActivationListener {
    std::atomic<U> activated{0},deactivated{0};
    void OnBodyActivated(const JPH::BodyID&,JPH::uint64) override {
        activated.fetch_add(1,std::memory_order_relaxed);
    }
    void OnBodyDeactivated(const JPH::BodyID&,JPH::uint64) override {
        deactivated.fetch_add(1,std::memory_order_relaxed);
    }
};

struct MovingFilter final : JPH::BodyFilter {
    float minimum;
    explicit MovingFilter(float mass):minimum(mass) {}
    bool ShouldCollideLocked(const JPH::Body& body) const override {
        // A buried piece still has mass, collision and a targetable face.
        const auto* m=body.GetMotionPropertiesUnchecked();
        return body.GetObjectLayer()==movingLayer&&!IsActor(U(body.GetUserData()))&&
               m&&m->GetInverseMassUnchecked()*minimum<=1.000001f;
    }
};

// Reject start overlap before shrinking the query interval. Discarding the
// closest hit afterwards would lose any other bodies along the same ray.
template<class Collector>
struct PositiveHit final : JPH::ClosestHitCollisionCollector<Collector> {
    void AddHit(const typename Collector::ResultType& hit) override {
        if (hit.mFraction>0.f && hit.mFraction<=1.f)
            JPH::ClosestHitCollisionCollector<Collector>::AddHit(hit);
    }
};

// Sampling only. Jolt's own pool still allocates, schedules and releases
// every job and barrier. The span of a phase includes overlap with other
// phases. Sum of worker durations is NOT elapsed time.
struct JobSample final : JPH::JobSystem {
    using Clock=std::chrono::steady_clock;
    JPH::JobSystemThreadPool& pool;
    enum Kind : U { Pairs,Velocity,Position,Sweep,Other,Count };
    struct Times { double sum=0,first=1.e9,last=0;U count=0; };
    struct alignas(64) Lane { Times kind[Count]; };
    Lane lanes[Contacts::maxWorkers+1]{};
    Clock::time_point start;
    explicit JobSample(JPH::JobSystemThreadPool& p):pool(p){}
    static bool Enabled(const char* name="DX12_GPU_PASS_TIMING"){
#if defined(_MSC_VER)
        char* flag=nullptr;
        const bool enabled=_dupenv_s(&flag,nullptr,name)==0&&flag&&flag[0]=='1';
        std::free(flag);
        return enabled;
#else
        return false;
#endif
    }
    int GetMaxConcurrency() const override{return pool.GetMaxConcurrency();}
    Barrier* CreateBarrier() override{return pool.CreateBarrier();}
    void DestroyBarrier(Barrier* b) override{pool.DestroyBarrier(b);}
    void WaitForJobs(Barrier* b) override{pool.WaitForJobs(b);}
    JobHandle CreateJob(const char* name,JPH::ColorArg color,const JobFunction& job,JPH::uint32 deps) override {
        Kind k=!std::strcmp(name,"FindCollisions")?Pairs:!std::strcmp(name,"SolveVelocityConstraints")?Velocity:
            !std::strcmp(name,"SolvePositionConstraints")?Position:std::strstr(name,"CCD")?Sweep:Other;
        return pool.CreateJob(name,color,[this,k,job]{
            const auto a=Clock::now();
            job();
            const auto b=Clock::now();
            auto& t=lanes[Contacts::worker].kind[k];
            if(!t.count++)t.first=std::chrono::duration<double,std::milli>(a-start).count();
            t.last=std::chrono::duration<double,std::milli>(b-start).count();
            t.sum+=std::chrono::duration<double,std::milli>(b-a).count();
        },deps);
    }
    void Begin(){
        for(auto& lane:lanes)lane={};
        start=Clock::now();
    }
    void Report(U tick,double wall){
        Times t[Count]{};
        double high=0,sum=0;
        U threads=0;
        for(const auto& lane:lanes){
            double busy=0;
            for(U i=0;i<Count;++i){
                const auto& part=lane.kind[i];
                t[i].first=std::min(t[i].first,part.first);
                t[i].last=std::max(t[i].last,part.last);
                t[i].sum+=part.sum;
                busy+=part.sum;
            }
            sum+=busy;high=std::max(high,busy);
            if(busy>0)++threads;
        }
        auto span=[&](Kind k){return std::max(0.,t[k].last-t[k].first);};
        std::printf("[JoltJobs] tick=%u wall=%.3f lanes=%u peak=%.3f sum=%.3f collision=%.3f velocity=%.3f position=%.3f ccd=%.3f other=%.3f "
                    "collisionSpan=%.3f velocitySpan=%.3f positionSpan=%.3f ccdSpan=%.3f\n",tick,wall,threads,high,sum,
                    t[Pairs].sum,t[Velocity].sum,t[Position].sum,t[Sweep].sum,t[Other].sum,
                    span(Pairs),span(Velocity),span(Position),span(Sweep));
    }
private:
    // A job allocated by pool has pool as its owner. The observer does
    // not own any queue or job storage.
    void QueueJob(Job*) override{std::terminate();}
    void QueueJobs(Job**,JPH::uint) override{std::terminate();}
    void FreeJob(Job*) override{std::terminate();}
};

struct World {
    LibraryRef library; // Registered before Jolt allocations, released last.
    Layers layers;
    Contacts contacts;
    Scratch temporary;
    Activations activations;
    JPH::JobSystemThreadPool workers;
    JobSample jobs{workers};
    const bool traceJobs=JobSample::Enabled();
    JPH::PhysicsSystem physics;
    struct Entry {
        JPH::BodyID body;
        float mass;
        V pivotToShape{};
        bool direct=false;
        std::vector<U> links{};
    };
    using Clock=std::chrono::steady_clock;
    static double Ms(Clock::time_point start,Clock::time_point end) {
        return std::chrono::duration<double,std::milli>(end-start).count();
    }
    struct Profile {
        double prepare=0,update=0,collect=0,read=0,terrain=0,maxUpdate=0;
        U births=0,terrainCalls=0,replaced=0,candidates=0,activeNear=0,resets=0,wakes=0,readMisses=0,reads=0;
        std::uint64_t pairs=0,footprint=0,written=0;
    } profile;
    U movingCount=0,singles=0,tick=0;
    U packedCount=0,packedNow=0,releasedNow=0;
    struct Rest {
        JPH::BodyID base;
        std::vector<JPH::BodyID> above;
        V origin{},foot{};
        float quiet=0;
        U seen=~0u,choice=0;
    };
    std::vector<Rest> rests;
    std::vector<Contacts::Bearing> bearings;
    std::vector<JPH::BodyID> wakeStack;
    U resting=0,settledNow=0,resumedNow=0,propagatedNow=0,impactWake=0,terrainWake=0,loadWake=0;
    static constexpr size_t registered=std::numeric_limits<size_t>::max();
    struct Joint {
        JPH::Ref<JPH::PointConstraint> point;
        U a,b;
        size_t atA,atB,pending;
        bool solving=false;
    };
    std::unordered_map<U,Joint> joints;
    std::vector<JPH::Constraint*> pendingJoints;
    struct Load {
        U id; V force,offset; float remaining,delay,ramp;
        float impulse=0, delta=0;
        U steps=0;
    };
    std::vector<Load> loading;
    std::unordered_map<U,Entry> entries;
    std::vector<JPH::BodyID> removed;
    std::vector<JPH::BodyID> adding[2];
    std::vector<V> previousCentres;
    JPH::BodyIDVector surfaceCandidates;
    U caught=0,embedded=0;
    U addDepth=0;
    void PublishBodies(){
        auto& bodies=physics.GetBodyInterface();
        for(U i=0;i<2;++i){
            auto& list=adding[i];
            if(list.empty())continue;
            const auto mode=i?JPH::EActivation::Activate:JPH::EActivation::DontActivate;
            const int n=int(list.size());
            if(n==1)bodies.AddBody(list.front(),mode);
            else {
                // Jolt reorders this array. Do not derive gameplay IDs
                // from broad-phase order or mutate it between calls.
                const auto prepared=bodies.AddBodiesPrepare(list.data(),n);
                bodies.AddBodiesFinalize(list.data(),n,prepared,mode);
            }
            list.clear();
        }
    }
    struct Surface {
        JPH::Ref<JPH::HeightFieldShape> shape;
        V lower{};
        float pitch=0;
        unsigned nx=0,nz=0,stride=0;
        // World heights. Block alignment must not publish neighbouring edits
        // outside the requested rectangle, or resample quantized vertices.
        std::vector<float> samples;
        // The narrow phase sees the quantized field. Cache those exact
        // vertices, including recompressed neighbours, not the input floats.
        std::vector<float> decoded;
        U width=0,height=0;
        void Rebuild(){
            const U b=shape->GetBlockSize();
            width=(nx+b-1)/b*b;height=(nz+b-1)/b*b;
            decoded.resize(size_t(width)*height);
            shape->GetHeights(0,0,width,height,decoded.data(),width);
        }
        void Refresh(U x,U z,U w,U h,const float* rows){
            if(x>=width||z>=height)return;
            const U sx=std::min(w,width-x),sz=std::min(h,height-z);
            for(U row=0;row<sz;++row)
                std::copy_n(rows+row*w,sx,decoded.data()+(row+z)*width+x);
        }
        bool Above(const JPH::AABox& box,float margin) const {
            const float padding=margin+.008f;
            const float lo=box.mMin.GetY()-padding;
            const auto first=[&](float f,float origin){return int(std::floor((f-padding-origin)/pitch));};
            const auto last=[&](float f,float origin){return int(std::floor((f+padding-origin)/pitch))+1;};
            const int x0=first(box.mMin.GetX(),lower.x),x1=last(box.mMax.GetX(),lower.x);
            const int z0=first(box.mMin.GetZ(),lower.z),z1=last(box.mMax.GetZ(),lower.z);
            if(x0<0||z0<0||x1>=int(nx)||z1>=int(nz)||x1-x0>7||z1-z0>7)return false;
            // Triangle heights are affine. Their maximum over a full
            // cell cannot exceed its highest decoded vertex.
            for(int z=z0;z<=z1;++z){
                const auto row=decoded.data()+z*width;
                for(int x=x0;x<=x1;++x)if(!(row[x]<lo))return false;
            }
            return true;
        }
    } surface;
    bool checkPairs=false;
    void Narrow(const JPH::Body& a,const JPH::Body& b,JPH::Mat44Arg ma,JPH::Mat44Arg mb,
                JPH::CollideShapeSettings& settings,JPH::CollideShapeCollector& out,const JPH::ShapeFilter& filter){
        using namespace DebrisContact;
        auto& stats=contacts.lanes[Contacts::pool==&contacts?Contacts::worker:0].narrow;
        const auto* first=a.GetShape();
        const auto* second=b.GetShape();
        if(second==surface.shape.GetPtr()){
            ++stats.terrain;
            if(surface.Above(a.GetWorldSpaceBounds(),settings.mMaxSeparationDistance)){
                if(checkPairs)Compare(a,b,ma,mb,settings,filter,nullptr,stats);
                ++stats.above;
                return;
            }
        }else if(first->GetSubType()==JPH::EShapeSubType::Box&&second->GetSubType()==JPH::EShapeSubType::Box){
            ++stats.boxes;
            const auto& left=*static_cast<const JPH::BoxShape*>(first);
            const auto& right=*static_cast<const JPH::BoxShape*>(second);
            Witness hit;
            const auto answer=Boxes(left,right,ma,mb,settings,hit);
            if(answer!=Answer::General){
                const bool success=answer==Answer::Face;
                if(checkPairs)Compare(a,b,ma,mb,settings,filter,success?&hit:nullptr,stats);
                if(success){++stats.face;Emit(left,right,ma,mb,settings,out,filter,hit);}
                else ++stats.apart;
                return;
            }
        }else ++stats.other;
        JPH::PhysicsSystem::sDefaultSimCollideBodyVsBody(a,b,ma,mb,settings,out,filter);
    }
    void PairResults(){
        DebrisContact::Totals sum;
        for(U i=0;i<contacts.count;++i){
            auto& lane=contacts.lanes[i].narrow;
            sum.Merge(lane);lane={};
        }
        if(traceJobs)std::printf("[DebrisPairs] tick=%u boxes=%u apart=%u face=%u terrain=%u above=%u other=%u checked=%u missed=%u extra=%u normal=%u depth=%u outsideSlop=%u worstMm=%.4f gapMm=%.3f halfSpan=%.4f align=%.8f\n",
            tick,sum.boxes,sum.apart,sum.face,sum.terrain,sum.above,sum.other,sum.tests,sum.missed,sum.extra,sum.normal,sum.depth,
            sum.outsideSlop,1000.f*sum.worst,1000.f*sum.worstGap,sum.worstSpan,sum.worstAlignment);
    }
    // Keep buried rubble in the debris broad phase. A sleeping dynamic
    // would get reactivated on every collision with the rest of the pile.
    // The supporting soil instead carries the load until excavation or a
    // fresh impulse. No ID, shape, inertia, mass or pose is discarded.
    void Pack(JPH::BodyID id,bool pack){
        auto& bodies=physics.GetBodyInterface();
        if(pack){
            bodies.SetMotionType(id,JPH::EMotionType::Static,JPH::EActivation::DontActivate);
            ++packedCount;++packedNow;
        }else{
            bodies.SetMotionType(id,JPH::EMotionType::Dynamic,JPH::EActivation::Activate);
            --packedCount;++releasedNow;
            // Rebuild the binding's principal inertia basis if the body
            // was already supported on the first snapshot.
            const auto* b=physics.GetBodyLockInterfaceNoLock().TryGetBody(id);
            if(b)bindings[U(b->GetUserData())%bodyLimit]={};
        }
        bodies.InvalidateContactCache(id);
    }
    // A held stone can support other held stones. Only a static contact
    // can become the base of a new one, so these edges cannot form cycles.
    // Wake the whole dependent stack before changing or erasing its base.
    void WakeStack(JPH::BodyID root,bool includeRoot){
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        wakeStack.clear();
        wakeStack.push_back(root);
        for(size_t i=0;i<wakeStack.size();++i){
            const auto id=wakeStack[i];
            auto& r=rests[id.GetIndex()];
            for(auto next:r.above)wakeStack.push_back(next);
            r.above.clear();
            r.quiet=0;
            if(!r.base.IsInvalid()){
                if(i==0){
                    auto& list=rests[r.base.GetIndex()].above;
                    list.erase(std::remove(list.begin(),list.end(),id),list.end());
                }
                r.base=JPH::BodyID();
                --resting;
                ++resumedNow;
            }
            if(i==0&&!includeRoot)continue;
            const auto* b=locks.TryGetBody(id);
            if(b&&b->GetObjectLayer()==movingLayer&&b->IsStatic()){
                Pack(id,false);
                if(i)++propagatedNow;
            }
        }
    }
    void RestSupported(const std::vector<TouchEvent>& hits){
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        // Wake before the next solve, including neighbours of a stone
        // struck by falling masonry. Subgrade material remains in soil.
        if(resting)for(const auto& hit:hits){
            const auto* b=Find(hit.b);
            if(!b||!b->IsStatic()||rests[b->GetID().GetIndex()].base.IsInvalid())continue;
            if(hit.impulse>.09f*entries.at(hit.b).mass){
                ++impactWake;
                WakeStack(b->GetID(),true);
            }
        }
        if(movingCount<760)return;
        // Pick the most vertical support independently of worker order.
        bearings.clear();
        for(U lane=0;lane<contacts.count;++lane)for(const auto& pair:contacts.lanes[lane].supports){
            auto& r=rests[pair.top.GetIndex()];
            if(r.seen!=tick){
                if(r.seen+1u!=tick)r.quiet=0;
                r.seen=tick;
                r.choice=U(bearings.size());
                bearings.push_back(pair);
            }else{
                auto& best=bearings[r.choice];
                if(pair.vertical>best.vertical||(pair.vertical==best.vertical&&pair.base<best.base))best=pair;
            }
        }
        for(const auto& pair:bearings){
            auto& r=rests[pair.top.GetIndex()];
            if(!r.base.IsInvalid())continue;
            const auto* top=locks.TryGetBody(pair.top);
            const auto* base=locks.TryGetBody(pair.base);
            if(!top||!top->IsDynamic()||!top->IsActive()||!base||!base->IsStatic())continue;
            const float radiusSq=top->GetWorldSpaceBounds().GetExtent().LengthSq();
            const float linear=top->GetLinearVelocity().LengthSq();
            const float spin=top->GetAngularVelocity().LengthSq()*radiusSq;
            if(linear+spin>.16f*.16f||radiusSq>100.f){
                r.quiet=0;
                continue;
            }
            const auto p=From(top->GetCenterOfMassPosition());
            if(!r.quiet||Vec(p-r.origin).LengthSq()>.022f*.022f){r.origin=p;r.quiet=0;}
            r.quiet+=contacts.interval;
            if(r.quiet<.25f||!entries.at(U(top->GetUserData())).links.empty())continue;
            r.base=pair.base;
            r.foot=base->GetUserData()?p:pair.foot;
            JPH::Vec3 point;
            JPH::SubShapeID face;
            if(surface.shape&&surface.shape->ProjectOntoSurface(Vec(r.foot),point,face))r.foot=From(point);
            if(base->GetUserData())rests[pair.base.GetIndex()].above.push_back(pair.top);
            Pack(pair.top,true);
            ++resting;++settledNow;
        }
    }
    // Jolt's triangles are one-sided. Releasing a foundation inside the
    // bank, or replacing a surface above a stone, can start the next sweep
    // on the back side. Never let that become a free fall through the map.
    // Run after Update's barrier, before reading poses or measuring flight.
    void SupportBelowGrade(){
        const auto& s=surface;
        if(!s.shape||!movingCount)return;
        const auto ground=entries.at(0).body;
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        auto& bodies=physics.GetBodyInterface();
        // The active list can change when buried rubble goes to sleep.
        physics.GetActiveBodies(JPH::EBodyType::RigidBody,surfaceCandidates);
        const U before=caught+embedded;
        U below=0;
        float cover=0;
        for(const auto id:surfaceCandidates){
            const auto* body=locks.TryGetBody(id);
            if(!body)continue;
            const U slot=id.GetIndex();
            const auto p=From(body->GetCenterOfMassPosition());
            const V old=previousCentres[slot];
            previousCentres[slot]=p;
            const float x=(p.x-s.lower.x)/s.pitch,z=(p.z-s.lower.z)/s.pitch;
            if(!(x>=0&&z>=0&&x<s.nx-1&&z<s.nz-1))continue;
            // Most active bodies are entirely above these four samples.
            const auto* a=s.samples.data()+U(x)+U(z)*s.stride;
            if(p.y>=std::max(std::max(a[0],a[1]),std::max(a[s.stride],a[s.stride+1]))+.04f)continue;
            JPH::SubShapeID face,priorFace;
            JPH::Vec3 at,prior;
            if(!s.shape->ProjectOntoSurface(Vec(p),at,face)||p.y>=at.GetY()-.035f)continue;
            ++below;
            cover=std::max(cover,at.GetY()-p.y);
            // Leave normal contact manifolds and anchored islands to Jolt.
            if(physics.WereBodiesInContact(id,ground)||!entries.at(U(body->GetUserData())).links.empty())continue;
            if(!s.shape->ProjectOntoSurface(Vec(old),prior,priorFace))continue;
            const float gap=old.y-prior.GetY();
            if(p.y-at.GetY()>=gap)continue; // travelling out of the bank
            const bool buried=gap<-.035f;
            V supported=old;
            auto velocity=JPH::Vec3::sZero(),spin=velocity;
            if(!buried){
                // Return to the last exterior point of this step. Cancel
                // inward momentum without restitution and apply friction.
                float lo=0,hi=1;
                for(int j=0;j<7;++j){
                    const float u=.5f*(lo+hi);
                    const V q=old+(p-old)*u;
                    if(s.shape->ProjectOntoSurface(Vec(q),at,face)&&q.y>=at.GetY())lo=u;
                    else hi=u;
                }
                supported=old+(p-old)*lo;
                if(!s.shape->ProjectOntoSurface(Vec(supported),at,face))continue;
                supported.y=at.GetY()+.006f;
                const auto n=s.shape->GetSurfaceNormal(face,at);
                const auto v=body->GetLinearVelocity();
                const float closing=std::max(0.f,-v.Dot(n));
                velocity=v+n*closing;
                velocity*=std::max(0.f,1.f-body->GetFriction()*closing/std::max(.001f,velocity.Length()));
                spin=body->GetAngularVelocity();
                ++caught;
            }else ++embedded;
            if(IsActor(U(body->GetUserData()))){
                // Restore exterior support after a rising bank. A character
                // cannot be packed into static earth as a buried stone.
                if(!s.shape->ProjectOntoSurface(Vec(supported),at,face))continue;
                supported.y=at.GetY()+Dynamics::actorHeight+.006f;
            }
            const auto origin=body->GetPosition()+Pos(supported-p);
            const auto rotation=body->GetRotation();
            bodies.SetPositionRotationAndVelocity(id,origin,rotation,velocity,spin);
            if(contacts.observeFalls)contacts.lanes[0].touched[slot]=true;
            previousCentres[slot]=supported;
            // Keep the shape, mass and material ID in the soil. Excavation
            // calls WakeSurface when the changed face reaches it again.
            if(buried&&!IsActor(U(body->GetUserData())))Pack(id,true);
        }
        if(contacts.observeFalls&&((!before&&caught+embedded)||tick%60==0))
            std::printf("[Subgrade] tick=%u crossed=%u embedded=%u below=%u cover=%.3f\n",
                        tick+1,caught,embedded,below,cover);
    }
    // The game submits the bounding rectangle of all the separate changes
    // on this frame. Keep the old and new *encoded* support heights too:
    // SetHeights requantizes an extra block along each negative edge.
    struct SupportEdit {
        enum : unsigned char { edge=1, rising=2, falling=4, abrupt=8 };
        U x=0,z=0,w=0,d=0;
        std::vector<float> before,after;
        std::vector<unsigned char> changed;
        // A long sweep can touch dozens of small, distant patches. Updating
        // the enclosing rectangle recompresses intact streets and visits
        // every rigid body between the craters. Build aligned horizontal
        // runs. The full halo still participates in the before/after test.
        struct Run { U x0,z0,x1,z1; };
        std::vector<Run> runs;
        std::vector<unsigned char> occupied;
        std::bitset<bodyLimit> visited;
        static constexpr U span=16; // a multiple of our two-sample Jolt block
        U columns=0;
        void Group(U left,U top,U right,U bottom) {
            runs.clear();
            const U rows=(d+span-1)/span;
            U area=0;
            for(U j=0;j<rows;++j){
                const U y=z+j*span;
                for(U i=0;i<columns;){
                    if(!occupied[j*columns+i]){++i;continue;}
                    const U first=i++;
                    while(i<columns&&occupied[j*columns+i])++i;
                    Run patch{std::max(left,x+first*span),std::max(top,y),
                              std::min(right,x+i*span),std::min(bottom,y+span)};
                    area+=(patch.x1-patch.x0)*(patch.z1-patch.z0);
                    if(!runs.empty()){
                        auto& prev=runs.back();
                        if(prev.x0==patch.x0&&prev.x1==patch.x1&&prev.z1==patch.z0){
                            prev.z1=patch.z1;
                            continue;
                        }
                    }
                    runs.push_back(patch);
                }
            }
            // Keep dense, small, or highly fragmented edits on the cheap
            // single-call path. Include the cost of the recompressed border.
            const U box=(right-left)*(bottom-top);
            if(runs.empty() || runs.size()>128 || area+runs.size()*192u>=box*3u/4u)
                runs.assign(1,{left,top,right,bottom});
        }
        JPH::AllHitCollisionCollector<JPH::CollideShapeBodyCollector> query;
        void Begin(const Surface& s,U x0,U z0,U x1,U z1) {
            const U b=s.shape->GetBlockSize();
            x=x0/b*b; z=z0/b*b;
            x-=std::min(x,2*b); z-=std::min(z,2*b);
            w=std::min(s.stride,((x1+b-1)/b+2)*b)-x;
            d=std::min(s.stride,((z1+b-1)/b+2)*b)-z;
            const size_t n=size_t(w)*d;
            before.resize(n); after.resize(n); changed.assign(n,0);
            columns=(w+span-1)/span;
            occupied.assign(columns*((d+span-1)/span),0);
            s.shape->GetHeights(x,z,w,d,before.data(),w);
        }
        void Touch(U u,U v,unsigned char motion=0) {
            // Mark the faces using this vertex and their edge neighbours.
            // The latter can change their active-edge collision normals.
            u-=x; v-=z;
            if(!motion)occupied[u/span+(v/span)*columns]=1;
            for (U j=v-std::min(v,2u);j<std::min(d-1,v+2);++j)
                for (U i=u-std::min(u,2u);i<std::min(w-1,u+2);++i) changed[j*w+i]|=edge;
            // Only the four cells using this vertex can gain or lose height.
            if (motion)
                for (U j=v-std::min(v,1u);j<std::min(d-1,v+1);++j)
                    for (U i=u-std::min(u,1u);i<std::min(w-1,u+1);++i) changed[j*w+i]|=motion;
        }
        U Overlap(const Surface& s,JPH::AABox box) const {
            // Only test surface cells covered by this body's bounds. A
            // high ridge elsewhere inside the edit must not wake a tower.
            box.ExpandBy(JPH::Vec3::sReplicate(.04f));
            const auto at=[&](float p,float base,U origin,U end){
                const float coord=std::floor((p-base)/s.pitch)-float(origin);
                return U(std::clamp(coord,0.f,float(end)));
            };
            const U xmax=std::min(w-1,s.nx-1-x),zmax=std::min(d-1,s.nz-1-z);
            const U x0=at(box.mMin.GetX(),s.lower.x,x,xmax),z0=at(box.mMin.GetZ(),s.lower.z,z,zmax);
            const U x1=std::min(xmax,1+at(box.mMax.GetX(),s.lower.x,x,xmax));
            const U z1=std::min(zmax,1+at(box.mMax.GetZ(),s.lower.z,z,zmax));
            U mask=0;
            for (U v=z0;v<z1;++v) for (U u=x0;u<x1;++u) {
                const U i=v*w+u;
                if (!changed[i]) continue;
                float low=before[i],high=low;
                for (U j:{i,i+1,i+w,i+w+1}) {
                    low=std::min(low,std::min(before[j],after[j]));
                    high=std::max(high,std::max(before[j],after[j]));
                }
                if (box.mMin.GetY()<=high && box.mMax.GetY()>=low) {
                    mask|=changed[i];
                    if ((mask&(rising|abrupt))==(rising|abrupt)) return mask;
                }
            }
            return mask;
        }
    } edit;
    void WakeSurface() {
        auto& e=edit;
        const auto& s=surface;
        s.shape->GetHeights(e.x,e.z,e.w,e.d,e.after.data(),e.w);
        surface.Refresh(e.x,e.z,e.w,e.d,e.after.data());
        for (U v=0;v<e.d;++v) for (U u=0;u<e.w;++u) {
            const U i=v*e.w+u;
            if (e.before[i]!=e.after[i])
                e.Touch(e.x+u,e.z+v,(e.after[i]>e.before[i]?SupportEdit::rising:SupportEdit::falling)|
                    (std::abs(e.after[i]-e.before[i])>.04f?SupportEdit::abrupt:0));
        }
        // SetHeights also recompresses one block on the negative sides.
        // Cover the active edge ring and both states of the surface. A body
        // crossing several rectangles must be tested and activated once.
        e.query.Reset();
        const U halo=2u*s.shape->GetBlockSize();
        for(const auto& run:e.runs){
            const U x0=std::max(e.x,run.x0-std::min(halo,run.x0))-e.x;
            const U z0=std::max(e.z,run.z0-std::min(halo,run.z0))-e.z;
            const U x1=std::min(e.w-1,run.x1+halo-e.x);
            const U z1=std::min(e.d-1,run.z1+halo-e.z);
            float lo=std::numeric_limits<float>::max(),hi=-lo;
            for(U z=z0;z<=z1;++z)for(U x=x0;x<=x1;++x){
                const auto i=z*e.w+x;
                lo=std::min(lo,std::min(e.before[i],e.after[i]));
                hi=std::max(hi,std::max(e.before[i],e.after[i]));
            }
            JPH::AABox region(JPH::Vec3(s.lower.x+(e.x+x0)*s.pitch,lo,s.lower.z+(e.z+z0)*s.pitch),
                              JPH::Vec3(s.lower.x+(e.x+x1)*s.pitch,hi,s.lower.z+(e.z+z1)*s.pitch));
            region.ExpandBy(JPH::Vec3::sReplicate(.04f));
            physics.GetBroadPhaseQuery().CollideAABox(region,e.query,JPH::SpecifiedBroadPhaseLayerFilter(movingTree),{});
        }
        e.visited.reset();
        auto& ids=e.query.mHits;
        profile.candidates+=U(ids.size());
        size_t n=0;
        const auto ground=entries.at(0).body;
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        for (const auto id:ids) {
            if (e.visited[id.GetIndex()])continue;
            e.visited[id.GetIndex()]=true;
            const auto* body=locks.TryGetBody(id);
            if (!body) continue;
            const U affected=e.Overlap(s,body->GetWorldSpaceBounds());
            if (!affected) continue;
            if(body->IsStatic()){
                if(!rests[id.GetIndex()].base.IsInvalid()){
                    if(affected&(SupportEdit::rising|SupportEdit::falling)){
                        // Compare to the support height at rest, never to the
                        // last edit. Tiny slips accumulate; abrupt undercuts
                        // on any part of the footprint wake immediately.
                        JPH::Vec3 current;
                        JPH::SubShapeID sub;
                        const auto foot=rests[id.GetIndex()].foot;
                        if(!(affected&SupportEdit::abrupt)&&s.shape->ProjectOntoSurface(Vec(foot),current,sub)&&
                           std::abs(current.GetY()-foot.y)<.022f)continue;
                        WakeStack(id,true);
                        ++terrainWake;
                    }
                    continue;
                }
                if(!(affected&SupportEdit::falling))continue;
                JPH::SubShapeID face;
                JPH::Vec3 at;
                const auto com=body->GetCenterOfMassPosition();
                if(!s.shape->ProjectOntoSurface(com,at,face)||com.GetY()>=at.GetY()-.008f)
                    WakeStack(id,true);
                continue;
            }
            // Keep the conservative edge ring for sleepers. Active bodies
            // already solve the new surface. Reset their timer for a rising
            // face or an actual prior terrain contact losing support.
            if (body->IsActive()) {
                ++profile.activeNear;
                if (!(affected&SupportEdit::rising)
                    && (!(affected&SupportEdit::falling) || !physics.WereBodiesInContact(id,ground))) continue;
                ++profile.resets;
            } else ++profile.wakes;
            ids[n++]=id;
        }
        if (n) physics.GetBodyInterface().ActivateBodies(ids.data(),int(n));
    }
    bool optimize=true;

    World() {
        contacts.observeFalls=JobSample::Enabled("DX12_CROWN_FALL_TRACE");
        if(contacts.observeFalls)flights.resize(bodyLimit);
        contacts.Start(workers);
        bindings.resize(bodyLimit);
        previousCentres.resize(bodyLimit);
        rests.resize(bodyLimit);
        entries.reserve(40960);
        joints.reserve(12288);
        pendingJoints.reserve(12288);
        removed.reserve(bodyLimit);
        physics.Init(bodyLimit,0,pairLimit,constraintLimit,layers,layers,layers);
        physics.SetGravity({0,-standardGravity,0});
        physics.SetContactListener(&contacts);
        physics.SetSimCollideBodyVsBody([this](const JPH::Body& a,const JPH::Body& b,
            JPH::Mat44Arg ma,JPH::Mat44Arg mb,JPH::CollideShapeSettings& settings,
            JPH::CollideShapeCollector& out,const JPH::ShapeFilter& filter){
            Narrow(a,b,ma,mb,settings,out,filter);
        });
        physics.SetBodyActivationListener(&activations);
        auto settings=physics.GetPhysicsSettings();
        settings.mPenetrationSlop=.006f;
        settings.mSpeculativeContactDistance=.012f;
        settings.mLinearCastThreshold=.5f;
        settings.mLinearCastMaxPenetration=.1f;
        // Stay inside the 6 mm slop. Jolt compares the accumulated relative
        // change with the last freshly computed manifold, not the last tick.
        settings.mBodyPairCacheMaxDeltaPositionSq=.003f*.003f;
        settings.mNumVelocitySteps=8;
        settings.mNumPositionSteps=2;
        // Three points on the body must all remain inside a small
        // neighbourhood. A rocking tower still travels far at its tip.
        settings.mTimeBeforeSleep=.4f;
        settings.mPointVelocitySleepThreshold=.064f;
        physics.SetPhysicsSettings(settings);
    }
    ~World() {
        physics.SetContactListener(nullptr);
        physics.SetBodyActivationListener(nullptr);
        Clear(true);
    }
    // Validate IDs, reverse edges, mass and joint exclusions at teardown
    // of a diagnostic capture, outside the measured interval.
    void AuditRests(){
        U held=0,children=0,missing=0,stale=0;
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        for(const auto& item:entries){
            const auto id=item.second.body;
            const auto& r=rests[id.GetIndex()];
            for(const auto child:r.above){
                ++children;
                if(!locks.TryGetBody(child)||rests[child.GetIndex()].base!=id)++stale;
            }
            if(r.base.IsInvalid())continue;
            ++held;
            const auto* stone=locks.TryGetBody(id);
            const auto* base=locks.TryGetBody(r.base);
            if(!stone||!base||!base->IsStatic()||!stone->IsStatic()||!item.second.links.empty()||
                !(item.second.mass>0.f)||!stone->GetMotionPropertiesUnchecked())++stale;
            else if(base->GetUserData()){
                const auto& list=rests[r.base.GetIndex()].above;
                if(std::count(list.begin(),list.end(),id)!=1)++missing;
            }
        }
        std::printf("[RestAudit] held=%u expected=%u dependents=%u missing=%u stale=%u\n",held,resting,children,missing,stale);
    }
    void Clear(bool includeGround=false) {
        PublishBodies();
        if(traceJobs&&tick)AuditRests();
        // A two-body constraint holds pointers into the body pool. Retire
        // every reference, including unsubmitted joints, before the bodies.
        for (auto& pair:joints) if (pair.second.pending==registered)
            physics.RemoveConstraint(pair.second.point.GetPtr());
        pendingJoints.clear();
        joints.clear();
        auto& bodies=physics.GetBodyInterface();
        removed.clear();
        for (auto i=entries.begin();i!=entries.end();) {
            if (!includeGround && !i->first) { i->second.links.clear(); ++i; continue; }
            rests[i->second.body.GetIndex()]={};
            removed.push_back(i->second.body);
            i=entries.erase(i);
        }
        if (!removed.empty()) {
            const int count=int(removed.size());
            bodies.RemoveBodies(removed.data(),count);
            bodies.DestroyBodies(removed.data(),count);
            removed.clear();
            // A pristine city has no moving bodies and may never call
            // Update between restarts. Reclaim the dirty, empty tree here,
            // before another whole-city AddBodiesPrepare needs its nodes.
            // Final teardown destroys the entire world instead.
            if(!includeGround)physics.OptimizeBroadPhase();
        }
        contacts.Clear();
        contacts.TakeTotals();
        if(tick)PairResults();
        if (!includeGround) std::fill(bindings.begin(),bindings.end(),Binding{});
        activations.activated=activations.deactivated=0;
        temporary.peak=temporary.spills=0;
        movingCount=singles=tick=0; profile={};
        caught=embedded=0;
        packedCount=packedNow=releasedNow=0;
        resting=settledNow=resumedNow=propagatedNow=impactWake=terrainWake=loadWake=0;
        wakeStack.clear();
        if(contacts.observeFalls)std::fill(flights.begin(),flights.end(),FallTrace{});
        loading.clear();
        optimize=true;
    }
    bool Launch(U row,V foot,V impulse,float mass){
        if(row>=Dynamics::actorLimit||!Finite(foot)||!Finite(impulse)||!std::isfinite(mass)||mass<=0)return false;
        const U id=Dynamics::actorBase+row;
        auto& bodies=physics.GetBodyInterface();
        auto found=entries.find(id);
        JPH::BodyID handle;
        if(found==entries.end()){
            if(entries.size()>=bodyLimit)return false;
            constexpr float radius=.32f;
            const auto centre=foot+V{0,Dynamics::actorHeight+.009f,0};
            JPH::BodyCreationSettings desc(new JPH::CapsuleShape(Dynamics::actorHeight-radius,radius),
                Pos(centre),JPH::Quat::sIdentity(),JPH::EMotionType::Dynamic,movingLayer);
            desc.mUserData=id;
            desc.mMotionQuality=JPH::EMotionQuality::LinearCast;
            desc.mAllowedDOFs=JPH::EAllowedDOFs::TranslationX|JPH::EAllowedDOFs::TranslationY|JPH::EAllowedDOFs::TranslationZ;
            desc.mOverrideMassProperties=JPH::EOverrideMassProperties::CalculateInertia;
            desc.mMassPropertiesOverride.mMass=mass;
            desc.mFriction=.72f;desc.mRestitution=0;desc.mLinearDamping=0;
            desc.mAllowSleeping=false;
            const auto* body=bodies.CreateBody(desc);
            if(!body)return false;
            handle=body->GetID();
            previousCentres[handle.GetIndex()]=centre;
            entries.emplace(id,Entry{handle,mass,{},false});
            ++movingCount;
            bodies.AddBody(handle,JPH::EActivation::Activate);
        }else handle=found->second.body;
        for(U lane=0;lane<contacts.count;++lane)contacts.lanes[lane].supported.reset(row);
        if(impulse.x||impulse.y||impulse.z)bodies.AddImpulse(handle,Vec(impulse));
        return true;
    }
    bool Flight(U row,V& foot,V& speed,bool& supported)const{
        if(row>=Dynamics::actorLimit)return false;
        const auto* actor=Find(Dynamics::actorBase+row);
        if(!actor)return false;
        foot=From(actor->GetCenterOfMassPosition())-V{0,Dynamics::actorHeight,0};
        speed=From(actor->GetLinearVelocity());
        supported=false;
        for(U lane=0;lane<contacts.count;++lane)supported|=contacts.lanes[lane].supported.test(row);
        return Finite(foot)&&Finite(speed);
    }
    bool Add(U id,const std::vector<Box>& boxes,V pivot,const RigidPose& pose,bool moving,const std::vector<float>& densities) {
        if (IsActor(id)||entries.size()>=bodyLimit || entries.count(id) || boxes.empty() ||
            !Finite(pivot) || !Finite(pose.at) || !Finite(pose.velocity) || !Finite(pose.angular) ||
            (!densities.empty()&&densities.size()!=boxes.size())) return false;
        const Q q=pose.rotation;
        const JPH::Quat rotation(q.x,q.y,q.z,q.w);
        if (!std::isfinite(rotation.LengthSq()) || rotation.LengthSq()<1.e-10f) return false;
        // An unrotated single box can carry its own body at its COM.
        // Keep ground 0's original origin through SetShape(height field).
        const bool direct=id!=0 && boxes.size()==1;
        JPH::StaticCompoundShapeSettings compound;
        JPH::RefConst<JPH::Shape> selected;
        V pivotToShape{};
        if (!direct) compound.mSubShapes.reserve(boxes.size());
        size_t part=0;
        for (auto box:boxes) {
            const float density=densities.empty()?1.f:densities[part++];
            if(!std::isfinite(density)||density<=0)return false;
            const V offset=box.Center()-pivot;
            if (!box.Valid() || !Finite(offset)) return false;
            const V extent=box.Span()*.5f;
            // A released block loses the mortar at each joint. Keep the
            // silhouette and mass, with a small clearance in the contact
            // proxy. Otherwise all faces of a fitted puzzle are friction
            // constraints before any one piece can move away from the cut.
            const float gap=moving?std::min(.032f,.09f*std::min({extent.x,extent.y,extent.z})):0.f;
            const V half=extent-V{gap,gap,gap};
            JPH::Ref<JPH::BoxShape> shape=new JPH::BoxShape(Vec(half),EdgeRadius(half));
            shape->SetDensity(density*(extent.x*extent.y*extent.z)/(half.x*half.y*half.z));
            if (direct) {
                selected=shape.GetPtr();
                pivotToShape=offset;
            } else compound.AddShape(Vec(offset),JPH::Quat::sIdentity(),shape.GetPtr());
        }
        if (!direct) {
            const auto shape=compound.Create(temporary);
            if (!shape.IsValid()) {
                std::printf("[FractureDynamics] shape %u failed: %s\n",id,shape.GetError().c_str());
                return false;
            }
            selected=shape.Get().GetPtr();
        }
        const float mass=selected->GetMassProperties().mMass;
        if (!std::isfinite(mass) || mass<=0) return false;
        const auto orientation=rotation.Normalized();
        const auto origin=Pos(pose.at)+orientation*Vec(pivotToShape);
        if (!Finite(From(origin))) return false;
        JPH::BodyCreationSettings body(selected.GetPtr(),origin,orientation,
            moving?JPH::EMotionType::Dynamic:JPH::EMotionType::Static,moving?movingLayer:fixedLayer);
        body.mUserData=id;
        body.mFriction=.74f;
        body.mRestitution=0.f;
        if (moving) {
            body.mMotionQuality=JPH::EMotionQuality::LinearCast;
            body.mLinearVelocity=Vec(pose.velocity);
            body.mAngularVelocity=Vec(pose.angular);
            // Massive fragments in free flight accelerate uniformly.
            // Dissipate energy at real contacts and broken joints.
            body.mLinearDamping=0.f;
            body.mAngularDamping=.082f;
            body.mAllowSleeping=true;
        }
        auto& bodies=physics.GetBodyInterface();
        const auto* created=bodies.CreateBody(body);
        if(!created)return false;
        const auto handle=created->GetID();
        if(moving)previousCentres[handle.GetIndex()]=From(created->GetCenterOfMassPosition());
        if(addDepth)adding[U(moving)].push_back(handle);
        else bodies.AddBody(handle,moving?JPH::EActivation::Activate:JPH::EActivation::DontActivate);
        entries.emplace(id,Entry{handle,mass,pivotToShape,direct});
        if (moving) { ++movingCount; singles+=U(direct); ++profile.births; }
        return true;
    }
    // Called only under the public API lock outside PhysicsSystem::Update.
    const JPH::Body* Find(U id) const {
        const auto it=entries.find(id);
        return it==entries.end()?nullptr:physics.GetBodyLockInterfaceNoLock().TryGetBody(it->second.body);
    }
    // A split changes the caller's iteration order. Match by full external
    // id, not position. Colliding slots simply fall back to the owner map.
    struct Binding {
        U id=0;
        JPH::BodyID handle;
        float mass=0;
        JPH::Vec3 center=JPH::Vec3::sZero(),inverse=JPH::Vec3::sZero();
        JPH::Quat principal=JPH::Quat::sIdentity();
    };
    std::vector<Binding> bindings;
    bool Read(U id,RigidPose& pose,Binding& b) const {
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        const JPH::Body* body=nullptr;
        if (id && b.id==id && !b.handle.IsInvalid()) body=locks.TryGetBody(b.handle);
        if (!body) {
            const auto it=entries.find(id);
            if (it==entries.end()) return false;
            body=locks.TryGetBody(it->second.body);
            if (!body) return false;
            b.id=id; b.handle=it->second.body; b.mass=it->second.mass;
            b.center=Vec(it->second.pivotToShape)+body->GetShape()->GetCenterOfMass();
            if (body->IsDynamic()) {
                const auto* properties=body->GetMotionProperties();
                b.principal=properties->GetInertiaRotation();
                b.inverse=properties->GetInverseInertiaDiagonal();
            }
        }
        auto q=body->GetRotation();
        pose.at=From(body->GetCenterOfMassPosition()-q*b.center);
        pose.rotation={q.GetX(),q.GetY(),q.GetZ(),q.GetW()};
        pose.com=From(body->GetCenterOfMassPosition());
        pose.velocity=From(body->GetLinearVelocity());
        pose.angular=From(body->GetAngularVelocity());
        pose.mass=b.mass;
        pose.active=body->IsActive();
        pose.rotationalEnergy=0;
        if(body->IsDynamic() && (pose.angular.x!=0 || pose.angular.y!=0 || pose.angular.z!=0)){
            const auto basis=q*b.principal;
            const auto angular=basis.Conjugated()*body->GetAngularVelocity();
            const auto inverse=b.inverse;
            for(int axis=0;axis<3;++axis)if(inverse[axis]>0)
                pose.rotationalEnergy+=.5f*angular[axis]*angular[axis]/inverse[axis];
        }
        return Finite(pose.at) && Finite(pose.com) && Finite(pose.velocity) &&
               Finite(pose.angular) && std::isfinite(q.LengthSq()) && std::isfinite(pose.rotationalEnergy);
    }
    // A passive ruler for real released bodies. Do not preselect samples
    // by agreement with the expected acceleration. Track the COM, since
    // a rotating corner can accelerate even with no external force.
    struct FallTrace { U id=0,first=0,last=0;V start{};float v=0;double elapsed=0; };
    std::vector<FallTrace> flights;
    void MeasureFall(const Binding& b,const RigidPose& pose){
        const U slot=b.handle.GetIndex();
        auto& f=flights[slot];
        if(!pose.active||contacts.lanes[0].touched[slot]||!entries.at(b.id).links.empty()){
            f.id=0;
            return;
        }
        if(f.id!=b.id||f.last+1!=tick){
            f={b.id,tick,tick,pose.com,pose.velocity.y,0.};
            return;
        }
        f.last=tick;
        const double prior=f.elapsed;
        f.elapsed+=contacts.interval;
        if(int(2.*prior+1.e-5)==int(2.*f.elapsed+1.e-5))return;
        const auto floorAt=[this](V p) {
            JPH::SubShapeID triangle;
            JPH::Vec3 at;
            return surface.shape&&surface.shape->ProjectOntoSurface(Vec(p),at,triangle)?at.GetY():-1.e6f;
        };
        std::printf("[FreeFall] id=%u first=%u end=%u t=%.6f mass=%.3f y0=%.6f v0=%.6f y=%.6f v=%.6f x0=%.3f z0=%.3f x=%.3f z=%.3f floor=%.3f\n",
                    b.id,f.first,tick,f.elapsed,b.mass,f.start.y,f.v,pose.com.y,pose.velocity.y,
                    f.start.x,f.start.z,pose.com.x,pose.com.z,floorAt(pose.com));
    }
    // Diagnostics only (AI_NAV_PHYSICS_REPLAY teacher reset): put a moving body
    // in a recorded state. com and rotation as Read reports them.
    bool SetState(U id,V com,Q rotation,V velocity,V angular,bool active) {
        const auto it=entries.find(id);
        if (it==entries.end()) return false;
        auto& bodies=physics.GetBodyInterface();
        const auto handle=it->second.body;
        const JPH::Quat q(rotation.x,rotation.y,rotation.z,rotation.w);
        JPH::RVec3 position;
        {
            JPH::BodyLockRead lock(physics.GetBodyLockInterface(),handle);
            if (!lock.Succeeded() || !lock.GetBody().IsDynamic()) return false;
            position=Pos(com)-q.Normalized()*lock.GetBody().GetShape()->GetCenterOfMass();
        }
        bodies.SetPositionRotationAndVelocity(handle,position,q.Normalized(),Vec(velocity),Vec(angular));
        if (active) bodies.ActivateBody(handle); else bodies.DeactivateBody(handle);
        return true;
    }
    bool ReadMany(const std::vector<U>& ids,std::vector<RigidPose>& out) {
        const auto start=Clock::now();
        out.resize(ids.size());
        U misses=0;
        for (size_t i=0;i<ids.size();++i) {
            auto& binding=bindings[ids[i]%bodyLimit];
            misses+=U(!ids[i] || binding.id!=ids[i] || binding.handle.IsInvalid());
            if (!Read(ids[i],out[i],binding)) { out.clear(); return false; }
            if(contacts.observeFalls)MeasureFall(binding,out[i]);
        }
        profile.read+=Ms(start,Clock::now());
        profile.readMisses+=misses;
        profile.reads+=U(ids.size());
        return true;
    }
    // AI_NAV_FRACTURE_TERRAIN. One shape, owned by this world only. All
    // queries and the synchronous physics tick take the same lock as edits.
    bool Terrain(const Heightfield& h,unsigned x0,unsigned z0,unsigned x1,unsigned z1) {
        const auto* ground=Find(0);
        // Jolt uses a 32-bit bit offset per sample. A 16384^2 grid at 16
        // bits/sample would wrap the allocation size. Pad smaller grids
        // to a square quadtree with non-colliding samples at the edges.
        if (!ground || h.nx<2 || h.nz<2 || h.nx>8192 || h.nz>8192 ||
            h.heights.size()!=size_t(h.nx)*h.nz || !Finite(h.lower) ||
            !std::isfinite(h.pitch) || h.pitch<=0 || x0>=x1 || z0>=z1 ||
            x1>h.nx || z1>h.nz) return false;
        const bool full=!surface.shape || (!x0 && !z0 && x1==h.nx && z1==h.nz);
        if (full) { x0=z0=0; x1=h.nx; z1=h.nz; }
        else if (h.nx!=surface.nx || h.nz!=surface.nz || h.pitch!=surface.pitch ||
                 h.lower.x!=surface.lower.x || h.lower.y!=surface.lower.y ||
                 h.lower.z!=surface.lower.z) return false;

        // Leave room for the squared lengths used by collision queries.
        const auto safeLength=[](float v) {
            return std::isfinite(v) && double(v)*v<=std::numeric_limits<float>::max();
        };
        const auto height=[&](unsigned x,unsigned z) { return h.lower.y+h.heights[z*h.nx+x]; };
        float low=height(x0,z0),high=low;
        bool changed=full;
        for (unsigned z=z0;z<z1;++z) for (unsigned x=x0;x<x1;++x) {
            const float y=height(x,z);
            if (!safeLength(y)) return false;
            low=std::min(low,y);
            high=std::max(high,y);
            changed=changed || surface.samples[z*surface.stride+x]!=y;
        }
        if (!changed) return true;
        // SetHeights clamps silently. If a new extreme exceeds the encoding
        // range, rebuild from the committed samples plus this edit only.
        const bool replace=full || low<surface.shape->GetMinHeightValue() ||
                                   high>surface.shape->GetMaxHeightValue();
        Surface next;
        if (full) {
            next.lower=h.lower;
            next.pitch=h.pitch;
            next.nx=h.nx;
            next.nz=h.nz;
            next.stride=4;
            while (next.stride<std::max(h.nx,h.nz)) next.stride*=2;
            const float extent=h.pitch*float(next.stride-1);
            if (!safeLength(extent) || !Finite(h.lower+V{extent,0,extent})) return false;
            next.samples.assign(size_t(next.stride)*next.stride,JPH::HeightFieldShapeConstants::cNoCollisionValue);
        } else if (replace) next=surface;
        const bool local=!replace && movingCount;
        if (local) edit.Begin(surface,x0,z0,x1,z1);
        auto& target=replace?next:surface;
        for (unsigned z=z0;z<z1;++z) for (unsigned x=x0;x<x1;++x) {
            auto& sample=target.samples[z*target.stride+x];
            if (local && sample!=height(x,z)) edit.Touch(x,z);
            sample=height(x,z);
        }

        auto& bodies=physics.GetBodyInterface();
        const auto id=ground->GetID();
        const auto previous=ground->GetShape()->GetCenterOfMass();
        auto affected=ground->GetWorldSpaceBounds();
        if (replace) {
            ++profile.replaced;
            JPH::HeightFieldShapeSettings settings(next.samples.data(),{h.lower.x,0,h.lower.z},
                                                   {h.pitch,1,h.pitch},next.stride);
            settings.mBlockSize=2;
            settings.mBitsPerSample=16;
            settings.mMinHeightValue=std::min(-256.f,low-1.f);
            settings.mMaxHeightValue=std::max(768.f,high+1.f);
            const auto result=settings.Create();
            if (!result.IsValid()) return false;
            next.shape=static_cast<JPH::HeightFieldShape*>(result.Get().GetPtr());
            // Keep body 0 and its pending / live anchors. The original box
            // goes away entirely, including the underside below y = 0.
            bodies.SetShape(id,next.shape.GetPtr(),false,JPH::EActivation::DontActivate);
            bindings[0]={};
            surface=std::move(next);
            surface.Rebuild();
            entries.at(0).mass=0;
            affected.Encapsulate(ground->GetWorldSpaceBounds());
            const auto delta=surface.shape->GetCenterOfMass()-previous;
            if (!delta.IsNearZero())
                for (const U link:entries.at(0).links) joints.at(link).point->NotifyShapeChanged(id,delta);
        } else {
            const unsigned block=surface.shape->GetBlockSize();
            x0-=x0%block; z0-=z0%block;
            x1=((x1+block-1)/block)*block; z1=((z1+block-1)/block)*block;
            const auto write=[&](U l,U t,U r,U b){
                surface.shape->SetHeights(l,t,r-l,b-t,surface.samples.data()+t*surface.stride+l,
                                          surface.stride,temporary);
                profile.written+=std::uint64_t(r-l)*(b-t);
            };
            profile.footprint+=std::uint64_t(x1-x0)*(z1-z0);
            if(local){
                edit.Group(x0,z0,x1,z1);
                // Commit negative neighbours last from authoritative samples
                // rather than re-quantizing their newly written heights.
                for(auto it=edit.runs.rbegin();it!=edit.runs.rend();++it)
                    write(it->x0,it->z0,it->x1,it->z1);
            }else write(x0,z0,x1,z1);
            bodies.NotifyShapeChanged(id,previous,false,JPH::EActivation::DontActivate);
            if (local) WakeSurface();
            else {
                // With no moving bodies WakeSurface has no work, but
                // the next birth still needs current local bounds.
                const U l=x0-std::min(x0,block),t=z0-std::min(z0,block);
                surface.shape->GetHeights(l,t,x1-l,z1-t,surface.decoded.data()+t*surface.width+l,surface.width);
            }
            return true;
        }
        if(packedCount){
            for(const auto& e:entries){
                auto* b=Find(e.first);
                if(b&&b->GetObjectLayer()==movingLayer&&b->IsStatic())WakeStack(e.second.body,true);
            }
        }
        affected.ExpandBy(JPH::Vec3::sReplicate(.04f));
        bodies.ActivateBodiesInAABox(affected,JPH::SpecifiedBroadPhaseLayerFilter(movingTree),{});
        return true;
    }
    bool Connect(U joint,U a,U b,V worldPoint) {
        if (!joint || a==b || !Finite(worldPoint) || joints.count(joint)) return false;
        const auto* first=Find(a);
        const auto* second=Find(b);
        // Never pass a missing body to CreateConstraint. Jolt would interpret
        // it as fixed world. ID 0 deliberately resolves to our ground body.
        if (!first || !second || (!first->IsDynamic() && !second->IsDynamic())) return false;
        JPH::PointConstraintSettings settings;
        settings.mSpace=JPH::EConstraintSpace::WorldSpace;
        settings.mPoint1=settings.mPoint2=Pos(worldPoint);
        // The highest override applies to the entire connected island.
        // Mortar still gets more iterations than a pile of loose stones.
        settings.mNumVelocityStepsOverride=12;
        settings.mNumPositionStepsOverride=3;
        settings.mUserData=joint;
        auto& bodies=physics.GetBodyInterface();
        JPH::Ref<JPH::PointConstraint> point=static_cast<JPH::PointConstraint*>(
            bodies.CreateConstraint(&settings,first->GetID(),second->GetID()));
        if (!point) return false;
        auto& linksA=entries.at(a).links;
        auto& linksB=entries.at(b).links;
        joints.emplace(joint,Joint{point,a,b,linksA.size(),linksB.size(),pendingJoints.size()});
        linksA.push_back(joint);
        linksB.push_back(joint);
        pendingJoints.push_back(point.GetPtr());
        // Newly released groups are already active. Avoid taking the same
        // pair of write locks again for every patch on their interface.
        if((first->IsDynamic()&&!first->IsActive())||(second->IsDynamic()&&!second->IsActive()))
            bodies.ActivateConstraint(point.GetPtr());
        return true;
    }
    void Unlink(U body,size_t at) {
        auto& links=entries.at(body).links;
        if (at!=links.size()-1) {
            links[at]=links.back();
            auto& moved=joints.at(links[at]);
            (moved.a==body?moved.atA:moved.atB)=at;
        }
        links.pop_back();
    }
    void Disconnect(U joint) {
        const auto it=joints.find(joint);
        if (it==joints.end()) return;
        const Joint& j=it->second;
        if (j.pending==registered) {
            physics.RemoveConstraint(j.point.GetPtr());
        } else {
            auto* moved=pendingJoints.back();
            pendingJoints[j.pending]=moved;
            joints.at(U(moved->GetUserData())).pending=j.pending;
            pendingJoints.pop_back();
        }
        Unlink(j.a,j.atA);
        Unlink(j.b,j.atB);
        physics.GetBodyInterface().ActivateConstraint(j.point.GetPtr());
        joints.erase(it);
    }
    void PrepareJoints() {
        // ConstraintManager reserves exactly the requested increase. Insert a
        // cut's joints in one batch before the first tick that can use them.
        if (!pendingJoints.empty()) {
            physics.AddConstraints(pendingJoints.data(),int(pendingJoints.size()));
            for (auto* point:pendingJoints) joints.at(U(point->GetUserData())).pending=registered;
            pendingJoints.clear();
        }
        // A sleeping pair may be woken by a collision later in this very
        // tick. Do not read the cached impulse from before it went to sleep.
        for (auto& pair:joints) pair.second.solving=pair.second.point->IsActive();
    }
    bool Reaction(U joint,V& onB) const {
        const auto it=joints.find(joint);
        if (it==joints.end()) return false;
        const auto& j=it->second;
        if (!j.solving || !j.point->IsActive()) return true;
        // PointConstraintPart::ApplyVelocityStep subtracts lambda on body 1
        // and adds it on body 2. The accumulated value is a world impulse.
        const auto impulse=From(j.point->GetTotalLambdaPosition());
        if (!Finite(impulse)) return false;
        onB=impulse;
        return true;
    }
    void Erase(U id) {
        const auto* body=Find(id);
        if (!body) return;
        if(!body->IsInBroadPhase())PublishBodies();
        auto& links=entries.at(id).links;
        while (!links.empty()) Disconnect(links.back());
        const auto handle=body->GetID();
        auto& rest=rests[handle.GetIndex()];
        if(!rest.base.IsInvalid()||!rest.above.empty())WakeStack(handle,false);
        rest={};
        if(body->GetObjectLayer()==movingLayer){
            if(body->IsStatic())--packedCount;
            --movingCount;singles-=U(entries.at(id).direct);
        }
        auto& binding=bindings[id%bodyLimit];
        if (binding.id==id) binding={};
        auto affected=body->GetWorldSpaceBounds();
        auto& bodies=physics.GetBodyInterface();
        bodies.RemoveBody(handle);
        bodies.DestroyBody(handle);
        entries.erase(id);
        // Jolt does not automatically wake sleeping rubble when a supporting
        // body is removed. Restrict the wake-up to the vacated region.
        affected.ExpandBy(JPH::Vec3::sReplicate(.04f));
        bodies.ActivateBodiesInAABox(affected,JPH::SpecifiedBroadPhaseLayerFilter(movingTree),{});
    }
    bool Trace(V from,V direction,float length,V half,U& id,float& distance,V& normal,float minMass) const {
        const auto& query=physics.GetNarrowPhaseQuery();
        const JPH::SpecifiedBroadPhaseLayerFilter tree(movingTree);
        const MovingFilter filter(minMass);
        const auto start=Pos(from);
        const auto travel=Vec(direction)*length;
        const JPH::Body* body=nullptr;
        JPH::Vec3 n;
        float fraction=0;
        if (half.x==0 && half.y==0 && half.z==0) {
            JPH::RRayCast ray(start,travel);
            PositiveHit<JPH::CastRayCollector> hits;
            query.CastRay(ray,{},hits,tree,{},filter);
            if (!hits.HadHit()) return false;
            const auto& hit=hits.mHit;
            body=physics.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID);
            if (!body) return false;
            fraction=hit.mFraction;
            n=body->GetWorldSpaceSurfaceNormal(hit.mSubShapeID2,ray.GetPointOnRay(fraction));
        } else {
            half=Max(half,{.0001f,.0001f,.0001f});
            const JPH::BoxShape shape(Vec(half),EdgeRadius(half));
            shape.SetEmbedded();
            JPH::RShapeCast sweep(&shape,JPH::Vec3::sOne(),JPH::RMat44::sTranslation(start),travel);
            PositiveHit<JPH::CastShapeCollector> hits;
            query.CastShape(sweep,{},start,hits,tree,{},filter);
            if (!hits.HadHit()) return false;
            const auto& hit=hits.mHit;
            body=physics.GetBodyLockInterfaceNoLock().TryGetBody(hit.mBodyID2);
            if (!body) return false;
            fraction=hit.mFraction;
            n=-hit.mPenetrationAxis;
        }
        id=U(body->GetUserData());
        distance=fraction*length;
        normal=From(n.NormalizedOr(-Vec(direction)));
        if (n.Dot(travel)>0) normal=normal*-1.f;
        return true;
    }
    // The worker barrier has joined and this world's lock is still held.
    // Measure the islands that Jolt actually solved, before wake/sleep edits.
    // A CCD activation after island building need not have an index yet.
    std::vector<U> islandSize;
    void SampleIslands() {
        constexpr auto type=JPH::EBodyType::RigidBody;
        const U n=physics.GetNumActiveBodies(type);
        const auto* ids=physics.GetActiveBodiesUnsafe(type);
        const auto& locks=physics.GetBodyLockInterfaceNoLock();
        islandSize.assign(bodyLimit,0);
        U largest=0,groups=0,big=0,late=0;
        for(U i=0;i<n;++i){
            const auto* b=locks.TryGetBody(ids[i]);
            if(!b||!b->IsDynamic())continue;
            const U slot=b->GetMotionProperties()->GetIslandIndexInternal();
            if(slot>=islandSize.size()){++late;continue;}
            const U size=++islandSize[slot];
            groups+=U(size==1);
            big+=U(size==128);
            largest=std::max(largest,size);
        }
        std::printf("[IslandSample] tick=%u awake=%u n=%u largest=%u big=%u late=%u links=%zu\n",
                    tick,n,groups,largest,big,late,joints.size());
    }
    // Sample only at tick boundaries, after the preceding pose readback.
    // Callback totals and broad-phase counts are independent of strong hits.
    void Report() {
        const U active=physics.GetNumActiveBodies(JPH::EBodyType::RigidBody);
        const auto totals=contacts.TakeTotals();
        const U activated=activations.activated.exchange(0,std::memory_order_relaxed);
        const U deactivated=activations.deactivated.exchange(0,std::memory_order_relaxed);
        constexpr double inv=1./120.;
        const auto& p=profile;
        if(traceJobs){
            U moving=0,turning=0,linked=0,touching=0,slow=0;
            auto& locks=physics.GetBodyLockInterfaceNoLock();
            for(const auto id:surfaceCandidates){
                const auto* b=locks.TryGetBody(id);
                if(!b||!b->IsDynamic()||!b->IsActive())continue;
                const float v=b->GetLinearVelocity().Length();
                const float w=b->GetAngularVelocity().Length()*b->GetWorldSpaceBounds().GetExtent().Length();
                moving+=U(v>.5f);turning+=U(w>.5f);
                slow+=U(v+w<.1f);
                linked+=U(!entries.at(U(b->GetUserData())).links.empty());
                touching+=U(physics.WereBodiesInContact(id,entries.at(0).body));
            }
            std::printf("[SurfaceWork] tick=%u footprint=%llu written=%llu\n",tick,p.footprint,p.written);
            std::printf("[Pile] tick=%u active=%u moving=%u turning=%u slow=%u bonded=%u grounded=%u\n",
                        tick,active,moving,turning,slow,linked,touching);
        }
        std::printf("[JoltTime] tick=%u n=120 moving=%u active=%u asleep=%u born=%u activated=%u deactivated=%u "
                    "prepare=%.3f update=%.3f maxUpdate=%.3f collect=%.3f read=%.3f reads=%u rebind=%u "
                    "added=%llu persisted=%llu ground=%llu estimates=%llu pairs=%llu "
                    "terrainMs=%.3f edits=%u replaced=%u candidates=%u resets=%u wakes=%u poolPeak=%zu spills=%u "
                    "poolBytes=%zu contactBytes=%zu singles=%u activeNear=%u buried=%u packed=%u freed=%u\n",
                    tick,movingCount,active,movingCount-active,p.births,activated,deactivated,
                    p.prepare*inv,p.update*inv,p.maxUpdate,p.collect*inv,p.read*inv,p.reads,p.readMisses,
                    totals.added,totals.persisted,totals.ground,totals.estimated,p.pairs,
                    p.terrain,p.terrainCalls,p.replaced,p.candidates,p.resets,p.wakes,temporary.peak,temporary.spills,
                    Scratch::capacity,Scratch::contacts,singles,p.activeNear,packedCount-resting,packedNow,releasedNow);
        if(resting||settledNow||resumedNow||loadWake)
            std::printf("[Rest] tick=%u held=%u joined=%u released=%u dependent=%u impact=%u terrain=%u load=%u\n",
                        tick,resting,settledNow,resumedNow,propagatedNow,impactWake,terrainWake,loadWake);
        settledNow=resumedNow=propagatedNow=impactWake=terrainWake=loadWake=0;
        packedNow=releasedNow=0;
        profile={};
        temporary.peak=temporary.spills=0;
    }
    bool Step(std::vector<TouchEvent>& out,U quanta) {
        const float interval=float(Dynamics::tick*quanta);
        contacts.interval=interval;
        if (tick && tick%120==0){Report();PairResults();}
        const auto started=Clock::now();
        if (optimize) {
            physics.OptimizeBroadPhase();
            optimize=false;
        }
        contacts.Clear();
        {
            for(size_t i=0;i<loading.size();) {
                auto& load=loading[i];
                const auto* body=Find(load.id);
                if(body&&body->GetObjectLayer()==movingLayer) {
                    // A scheduled pulse is not a loss of support. Resolve the
                    // generation again each tick, then release its stack only
                    // on the first interval with nonzero pressure overlap.
                    const float wait=std::min(interval,load.delay);
                    load.delay-=wait;
                    const float elapsed=std::min(interval-wait,load.remaining);
                    if(elapsed<=0){++i;continue;}
                    if(body->IsStatic()){
                        WakeStack(body->GetID(),true);
                        ++loadWake;
                    }
                    rests[body->GetID().GetIndex()].quiet=0;
                    // Integrate a steep leading edge and decaying pressure
                    // over the exact substep. Total impulse stays F_avg * T.
                    const float step=load.ramp>0?elapsed*(2.f*load.remaining-elapsed)/load.ramp:elapsed;
                    const auto p=body->GetCenterOfMassPosition()+body->GetRotation()*Vec(load.offset);
                    const auto prior=body->GetLinearVelocity();
                    if(contacts.observeFalls)contacts.lanes[0].touched[body->GetID().GetIndex()]=true;
                    physics.GetBodyInterface().AddImpulse(body->GetID(),Vec(load.force)*step,p);
                    // Isolate the contribution of this force from gravity
                    // and the constraints applied later in the same tick.
                    load.delta+=(body->GetLinearVelocity()-prior).Length();
                    load.impulse+=Vec(load.force).Length()*step;
                    ++load.steps;
                    load.remaining-=elapsed;
                    if(load.remaining<=1.e-6f){
                        const float mass=entries.at(load.id).mass;
                        if(mass>1500.f||load.id%19==0)
                            std::printf("[FractureDynamics] load=%u mass=%.3f steps=%u impulse=%.3f measuredDv=%.4f predictedDv=%.4f\n",
                                load.id,mass,load.steps,load.impulse,load.delta,load.impulse/mass);
                    }
                }
                if(body&&body->IsDynamic()&&load.remaining>1.e-6f){++i;continue;}
                load=loading.back();loading.pop_back();
            }
            PrepareJoints();
            const auto ready=Clock::now();
            const bool sample=traceJobs&&tick%12u==0;
            // Cross-check a different step from the one timed by JobSample.
            checkPairs=traceJobs&&tick%48==7;
            JPH::JobSystem* scheduler=&workers;
            if(sample){jobs.Begin();scheduler=&jobs;}
            const auto error=physics.Update(interval,1,&temporary,scheduler);
            const auto solved=Clock::now();
            if(error==JPH::EPhysicsUpdateError::None){
                if(sample)SampleIslands();
                SupportBelowGrade();
            }
            if(contacts.observeFalls)for(U i=1;i<contacts.count;++i)
                contacts.lanes[0].touched|=contacts.lanes[i].touched;
            const bool overflow=!contacts.Collect(out);
            if(!overflow&&error==JPH::EPhysicsUpdateError::None)RestSupported(out);
            profile.prepare+=Ms(started,ready);
            profile.update+=Ms(ready,solved);
            profile.maxUpdate=std::max(profile.maxUpdate,Ms(ready,solved));
            profile.collect+=Ms(solved,Clock::now());
            profile.pairs+=out.size();
            if(sample)jobs.Report(tick,Ms(ready,solved));
            if (error!=JPH::EPhysicsUpdateError::None || overflow) {
                out.clear();
                std::printf("[FractureDynamics] step error=%u overflow=%d bodies=%zu tick=%u bodyLimit=%u pairLimit=%u constraintLimit=%u\n",
                            U(error),int(overflow),entries.size(),tick,bodyLimit,pairLimit,constraintLimit);
                return false;
            }
        }
        ++tick;
        return true;
    }
};
} // namespace

// AI_NAV_PHYSICS_RECORDER. Records every call that changes the physics
// world, in order, so the same game session can be replayed headless on Jolt
// and on the GPU solver (Tests/PhysicsReplay.cpp). On only when
// DX12_PHYSICS_RECORD names a file (Play-Test.cmd record). Written under the
// Dynamics lock, so the order is the order the world saw.
// Format: "PHYREC02", then records {u32 op, u32 bytes, payload}. Version 2:
// terrain records only the rectangle of samples that changed; snapshots carry
// rotation and angular velocity, so a replay can restart from the game's state.
struct Recorder {
    enum Op : U { InitOp = 1, ClearOp, TerrainOp, GroupBeginOp, GroupEndOp, AddOp, EraseOp, ConnectOp, DisconnectOp,
                  LoadOp, LaunchOp, StepOp, SnapshotOp };
    std::FILE* file = nullptr;
    std::vector<std::uint8_t> buffer;
    U steps = 0;
    bool snapshotDue = false, terrainSeen = false;
    std::vector<float> heights;   // the grid as last recorded, to keep only changed samples
    unsigned tnx = 0, tnz = 0;
    double reactionSum = 0, reactionMax = 0;
    U reactionCount = 0;
    void Open() {
        if (file) return;
        char* path = nullptr;
        size_t n = 0;
        if (_dupenv_s(&path, &n, "DX12_PHYSICS_RECORD") != 0 || !path || !path[0]) { std::free(path); return; }
        if (fopen_s(&file, path, "wb") != 0) file = nullptr;
        if (file) { std::fwrite("PHYREC02", 1, 8, file); std::printf("[PhysicsRecorder] recording to %s\n", path); }
        std::free(path);
    }
    void Close() { if (file) { std::fclose(file); file = nullptr; } }
    template <class T> void Put(const T& v) {
        const auto* b = reinterpret_cast<const std::uint8_t*>(&v);
        buffer.insert(buffer.end(), b, b + sizeof(T));
    }
    void PutV(V v) { Put(v.x); Put(v.y); Put(v.z); }
    void Begin() { buffer.clear(); }
    void End(U op) {
        if (!file) return;
        const U bytes = U(buffer.size());
        std::fwrite(&op, 4, 1, file);
        std::fwrite(&bytes, 4, 1, file);
        if (bytes) std::fwrite(buffer.data(), 1, bytes, file);
    }
};

struct Dynamics::State {
    std::mutex lock;
    std::unique_ptr<World> world;
    mutable Recorder rec;
};

bool Dynamics::Init() {
    if (!state_) state_=std::make_unique<State>();
    std::lock_guard<std::mutex> guard(state_->lock);
    if (state_->world) return true;
    auto world=std::make_unique<World>();
    if (!world->Add(0,{{{-4096,-64,-4096},{4096,0,4096}}},{},{},false,{})) return false;
    state_->world=std::move(world);
    state_->rec.Open();
    state_->rec.Begin();
    state_->rec.End(Recorder::InitOp);
    return true;
}
void Dynamics::Shutdown() {
    if (!state_) return;
    std::lock_guard<std::mutex> guard(state_->lock);
    state_->world.reset();
    state_->rec.Close();
}
void Dynamics::Clear() {
    if (!state_) return;
    std::lock_guard<std::mutex> guard(state_->lock);
    if (state_->world) state_->world->Clear();
    if (state_->rec.file) { state_->rec.Begin(); state_->rec.End(Recorder::ClearOp); }
}
bool Dynamics::Terrain(const Heightfield& h,unsigned x0,unsigned z0,unsigned x1,unsigned z1) {
    if (!state_) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    if (!state_->world) return false;
    auto& world=*state_->world;
    const auto start=World::Clock::now();
    const bool result=world.Terrain(h,x0,z0,x1,z1);
    if (auto& r=state_->rec; r.file && result) {
        // The first call installs the whole grid (as Jolt does); later calls
        // record only the bounding rectangle of the samples that changed.
        bool any=true;
        if (!r.terrainSeen||r.tnx!=h.nx||r.tnz!=h.nz) {
            x0=z0=0; x1=h.nx; z1=h.nz;
            r.heights=h.heights; r.tnx=h.nx; r.tnz=h.nz;
        } else {
            unsigned cx0=x1,cz0=z1,cx1=x0,cz1=z0;
            for (unsigned z=z0;z<z1;++z) for (unsigned x=x0;x<x1;++x) {
                float& old=r.heights[size_t(z)*h.nx+x];
                const float now=h.heights[size_t(z)*h.nx+x];
                if (old==now) continue;
                old=now;
                cx0=std::min(cx0,x); cz0=std::min(cz0,z); cx1=std::max(cx1,x+1); cz1=std::max(cz1,z+1);
            }
            any=cx0<cx1;
            x0=cx0; z0=cz0; x1=cx1; z1=cz1;
        }
        r.terrainSeen=true;
        if (any) {
        r.Begin();
        r.Put(x0); r.Put(z0); r.Put(x1); r.Put(z1);
        r.PutV(h.lower); r.Put(h.pitch); r.Put(h.nx); r.Put(h.nz);
        for (unsigned z=z0;z<z1;++z) for (unsigned x=x0;x<x1;++x) r.Put(h.heights[size_t(z)*h.nx+x]);
        r.End(Recorder::TerrainOp);
        }
    }
    world.profile.terrain+=World::Ms(start,World::Clock::now());
    ++world.profile.terrainCalls;
    return result;
}
void Dynamics::GroupAdds(bool begin){
    if(!state_)return;
    std::lock_guard<std::mutex> guard(state_->lock);
    if (state_->rec.file) { state_->rec.Begin(); state_->rec.End(begin?Recorder::GroupBeginOp:Recorder::GroupEndOp); }
    if(auto* world=state_->world.get()){
        if(begin)++world->addDepth;
        else if(world->addDepth&&--world->addDepth==0)world->PublishBodies();
    }
}
bool Dynamics::Add(U id,const std::vector<Box>& boxes,V pivot,const RigidPose& pose,bool moving,const std::vector<float>& densities) {
    if (!state_ || !id) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    const bool ok=state_->world && state_->world->Add(id,boxes,pivot,pose,moving,densities);
    if (auto& r=state_->rec; r.file) {
        r.Begin();
        r.Put(id); r.Put(U(moving)); r.Put(U(ok)); r.Put(U(boxes.size())); r.Put(U(densities.size()));
        r.PutV(pivot); r.PutV(pose.at);
        r.Put(pose.rotation.x); r.Put(pose.rotation.y); r.Put(pose.rotation.z); r.Put(pose.rotation.w);
        r.PutV(pose.velocity); r.PutV(pose.angular);
        for (const auto& b:boxes) { r.PutV(b.lo); r.PutV(b.hi); }
        for (float d:densities) r.Put(d);
        r.End(Recorder::AddOp);
    }
    return ok;
}
void Dynamics::Erase(U id) {
    if (!id || !state_) return;
    std::lock_guard<std::mutex> guard(state_->lock);
    if (state_->world) state_->world->Erase(id);
    if (auto& r=state_->rec; r.file) { r.Begin(); r.Put(id); r.End(Recorder::EraseOp); }
}
bool Dynamics::Connect(U joint,U a,U b,V worldPoint) {
    if (!state_) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    const bool ok=state_->world && state_->world->Connect(joint,a,b,worldPoint);
    if (auto& r=state_->rec; r.file) { r.Begin(); r.Put(joint); r.Put(a); r.Put(b); r.Put(U(ok)); r.PutV(worldPoint); r.End(Recorder::ConnectOp); }
    return ok;
}
void Dynamics::Disconnect(U joint) {
    if (!state_) return;
    std::lock_guard<std::mutex> guard(state_->lock);
    if (state_->world) state_->world->Disconnect(joint);
    if (auto& r=state_->rec; r.file) { r.Begin(); r.Put(joint); r.End(Recorder::DisconnectOp); }
}
bool Dynamics::SetState(U id,V com,Q rotation,V velocity,V angular,bool active) {
    if (!state_) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    return state_->world && state_->world->SetState(id,com,rotation,velocity,angular,active);
}
bool Dynamics::Reaction(U joint,V& onB) const {
    onB={};
    if (!state_) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    const bool ok=state_->world && state_->world->Reaction(joint,onB);
    if (auto& r=state_->rec; r.file && ok) {
        const double f=std::sqrt(double(onB.x)*onB.x+double(onB.y)*onB.y+double(onB.z)*onB.z);
        r.reactionSum+=f; r.reactionMax=std::max(r.reactionMax,f); ++r.reactionCount;
    }
    return ok;
}
bool Dynamics::Launch(U index,V foot,V impulse,float mass){
    if(!state_)return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    const bool ok=state_->world&&state_->world->Launch(index,foot,impulse,mass);
    if (auto& r=state_->rec; r.file) { r.Begin(); r.Put(index); r.Put(U(ok)); r.PutV(foot); r.PutV(impulse); r.Put(mass); r.End(Recorder::LaunchOp); }
    return ok;
}
bool Dynamics::Flight(U index,V& foot,V& speed,bool& supported)const{
    if(!state_)return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    return state_->world&&state_->world->Flight(index,foot,speed,supported);
}
bool Dynamics::Read(U id,RigidPose& pose) const {
    if (!state_) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    World::Binding binding;
    return state_->world && state_->world->Read(id,pose,binding);
}
bool Dynamics::ReadMany(const std::vector<U>& ids,std::vector<RigidPose>& out) const {
    if (!state_) { out.clear(); return false; }
    std::lock_guard<std::mutex> guard(state_->lock);
    auto* world=state_->world.get();
    if (!world) { out.clear(); return false; }
    const bool ok=world->ReadMany(ids,out);
    if (auto& r=state_->rec; r.file && ok && r.snapshotDue) {
        // Every 60th step: the poses the game read, to compare trajectories in replay.
        r.snapshotDue=false;
        r.Begin();
        r.Put(r.steps); r.Put(U(ids.size()));
        for (size_t k=0;k<ids.size();++k) {
            const auto& p=out[k];
            r.Put(ids[k]); r.PutV(p.com); r.PutV(p.velocity); r.Put(U(p.active));
            r.Put(p.rotation.x); r.Put(p.rotation.y); r.Put(p.rotation.z); r.Put(p.rotation.w); r.PutV(p.angular);
        }
        r.End(Recorder::SnapshotOp);
    }
    return ok;
}
void Dynamics::Load(U id,V force,V point,float seconds,float delay,bool wave) {
    if (!state_||!Finite(force)||!Finite(point)||!(seconds>0)||!std::isfinite(seconds)||!std::isfinite(delay))return;
    std::lock_guard<std::mutex> guard(state_->lock);
    const auto* body=state_->world?state_->world->Find(id):nullptr;
    if(body&&body->GetObjectLayer()==movingLayer&&Vec(force).LengthSq()>0.f){
        const auto local=body->GetRotation().Conjugated()*(Pos(point)-body->GetCenterOfMassPosition());
        state_->world->loading.push_back({id,force,From(local),seconds,std::max(0.f,delay),wave?seconds:0.f});
        if (auto& r=state_->rec; r.file) {
            r.Begin(); r.Put(id); r.PutV(force); r.PutV(point); r.Put(seconds); r.Put(delay); r.Put(U(wave)); r.End(Recorder::LoadOp);
        }
    }
}
bool Dynamics::Trace(V from,V direction,float length,V half,U& id,float& distance,V& normal,float minMass) const {
    if (!state_ || !Finite(from) || !Finite(direction) || !Finite(half) ||
        !std::isfinite(length) || length<=0 || !std::isfinite(minMass) ||
        half.x<0 || half.y<0 || half.z<0 || Vec(direction).LengthSq()<1.e-10f) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    return state_->world && state_->world->Trace(from,direction,length,half,id,distance,normal,minMass);
}
unsigned Dynamics::ActiveCount() const {
    if(!state_)return 0;
    std::lock_guard<std::mutex> guard(state_->lock);
    return state_->world?state_->world->physics.GetNumActiveBodies(JPH::EBodyType::RigidBody):0;
}
bool Dynamics::Step(std::vector<TouchEvent>& out,U quanta) {
    out.clear();
    if (!state_||!quanta||quanta>3u) return false;
    std::lock_guard<std::mutex> guard(state_->lock);
    auto& r=state_->rec;
    const auto t0=std::chrono::steady_clock::now();
    const bool ok=state_->world && state_->world->Step(out,quanta);
    if (r.file) {
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
        double impulse=0;
        for (const auto& e:out) impulse+=e.impulse;
        const U active=state_->world?state_->world->physics.GetNumActiveBodies(JPH::EBodyType::RigidBody):0;
        r.Begin();
        r.Put(quanta); r.Put(U(ok)); r.Put(U(out.size())); r.Put(active);
        r.Put(impulse); r.Put(ms);
        r.Put(r.reactionCount); r.Put(r.reactionSum); r.Put(r.reactionMax);
        r.End(Recorder::StepOp);
        r.reactionCount=0; r.reactionSum=0; r.reactionMax=0;
        ++r.steps;
        r.snapshotDue=r.steps%60==0;
        if (r.steps%120==0) std::fflush(r.file);
    }
    return ok;
}
#else
namespace Fracture {
struct Dynamics::State {};
bool Dynamics::Init() { std::puts("[FractureDynamics] Jolt is not linked"); return false; }
void Dynamics::Shutdown() {}
void Dynamics::Clear() {}
void Dynamics::GroupAdds(bool) {}
bool Dynamics::Terrain(const Heightfield&,unsigned,unsigned,unsigned,unsigned) { return false; }
bool Dynamics::Add(std::uint32_t,const std::vector<Box>&,V,const RigidPose&,bool,const std::vector<float>&) { return false; }
void Dynamics::Erase(std::uint32_t) {}
bool Dynamics::Connect(std::uint32_t,std::uint32_t,std::uint32_t,V) { return false; }
void Dynamics::Disconnect(std::uint32_t) {}
bool Dynamics::Reaction(std::uint32_t,V& onB) const { onB={}; return false; }
bool Dynamics::SetState(std::uint32_t,V,Q,V,V,bool) { return false; }
bool Dynamics::Launch(std::uint32_t,V,V,float){return false;}
bool Dynamics::Flight(std::uint32_t,V&,V&,bool&) const{return false;}
bool Dynamics::Read(std::uint32_t,RigidPose&) const { return false; }
bool Dynamics::ReadMany(const std::vector<std::uint32_t>&,std::vector<RigidPose>& out) const { out.clear(); return false; }
void Dynamics::Load(std::uint32_t,V,V,float,float,bool) {}
bool Dynamics::Trace(V,V,float,V,std::uint32_t&,float&,V&,float) const { return false; }
unsigned Dynamics::ActiveCount() const { return 0; }
bool Dynamics::Step(std::vector<TouchEvent>& out,unsigned) { out.clear(); return false; }
#endif
Dynamics::Dynamics():state_(std::make_unique<State>()) {}
Dynamics::~Dynamics()=default;
Dynamics::Dynamics(Dynamics&&) noexcept=default;
Dynamics& Dynamics::operator=(Dynamics&&) noexcept=default;
} // namespace Fracture
