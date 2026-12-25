#pragma once
#include "ReelReader.h"
#include "Costume.h"
#include "Direction.h"
#include "../PrimitiveMeshFactory.h"
#include <fstream>

namespace isekai::dawn {
struct Instance {V4 x,y,z,color,finish;};
struct Effect {V4 pointAge,vectorType,details;};
static_assert(sizeof(Instance)==80);
struct Group {
    uint32_t start=0, length=0, base=0, count=0;
};
struct ArmyFrame {
    std::array<Group,wardrobe::Meshes> groups{};
    std::vector<Instance> instances;
    std::vector<Effect> fx;
    // Each group expands into a different number of quads.
    std::array<unsigned,4> ends{};
};
class Playback : private reel::Data {
    std::array<std::vector<Instance>,wardrobe::Meshes> staging;
    std::array<Group,wardrobe::Meshes> shapes{};
    // The blade, guard and pommel have separate draw calls, but share one
    // moving grip. Interpolating their positions separately shortens the
    // sword precisely where the camera gets closest to the swing.
    struct Trace {
        float time; V3 root,palm; V4 rotation;
        XMMATRIX grip()const{
            return XMMatrixRotationQuaternion(XMLoadFloat4(&rotation))*XMMatrixTranslationFromVector(point(palm));
        }
    };
    struct PropPiece {unsigned key;Matrix local;};
    std::vector<PropPiece> prop;
    V3 bladeEnd{};
    float crest=0;
    static constexpr unsigned champion=4275;
    static bool inHand(const reel::Track& tr){
        return tr.actor==champion&&tr.part>=28&&tr.part<=30;
    }
    static XMMATRIX unpack(const reel::Pose& p){
        const auto& v=p.m;
        auto row=[&](int offset){return XMVectorSet(v[offset]/4096.f,v[offset+1]/4096.f,v[offset+2]/4096.f,0);};
        return XMMATRIX(row(0),row(3),row(6),XMVectorSet(v[9]/128.f,v[10]/512.f,v[11]/128.f,1));
    }
    std::vector<Trace> runner;
    // Only the final stone has a follow shot. Keep the original positions
    // and the actual wall contact; the 1 Hz set track isn't a hit clock.
    struct FlightMark {float t; V3 p;};
    std::vector<FlightMark> flight;
    static constexpr uint32_t westStone=4046;
    void traceStone(){
        for(auto& s:samples){
            for(auto& a:s.shots)if(a.id==westStone&&a.kind==6)flight.push_back({s.time,a.position});
            if(flight.empty()||s.time<=flight.back().t||s.time>flight.back().t+.10f)continue;
            for(auto& e:s.hits)if(e.kind==0&&fabsf(e.position.z+2.85f)<.01f&&
                e.position.x>-11.2f&&e.position.x<-7.4f&&e.position.y>2.4f&&e.position.y<8.4f){
                reel::require(flight.size()>=2,"Missing stone trajectory");
                flight.push_back({s.time,e.position});
                return;
            }
        }
        reel::require(false,"Missing west curtain contact");
    }
    V3 flightAt(float t)const{
        auto i=std::lower_bound(flight.begin()+1,flight.end()-1,t,[](auto& a,float v){return a.t<v;});
        auto& a=i[-1];auto& b=*i;
        return a.p+(b.p-a.p)*sat((t-a.t)/(b.t-a.t));
    }
    void traceRun(){
        float peak=0;
        for(const auto& s:samples){
            if(s.time<49.f||s.time>50.86f)continue;
            Trace mark{s.time,{},{},{}};
            V3 tip{};
            for(const auto& key:s.parts){
                auto& part=tracks[key.index];
                if(part.actor!=champion)continue;
                auto m=unpack(key.data);
                if(part.part==1)mark.root=position(m.r[3]);
                if(part.part==29&&part.shape==8)tip=position(m.r[3]);
                if(part.part==28&&part.shape==3){
                    XMVECTOR scale,orient,origin;
                    reel::require(XMMatrixDecompose(&scale,&orient,&origin,m),"Invalid prop basis");
                    XMStoreFloat4(&mark.rotation,XMQuaternionNormalize(orient));
                    mark.palm=position(origin);
                }
            }
            reel::require(mark.root.y>.1f&&mark.palm.y>0&&dot(tip,tip)>1,"Missing champion");
            if(runner.empty()){
                auto inverse=XMMatrixInverse(nullptr,mark.grip());
                bladeEnd=position(XMVector3TransformCoord(point(tip),inverse));
                for(const auto& key:s.parts)if(inHand(tracks[key.index])){
                    PropPiece piece{key.index,{}};
                    XMStoreFloat4x4(&piece.local,unpack(key.data)*inverse);
                    prop.push_back(piece);
                }
            }
            if(s.time>=runFirst&&s.time<runLast&&tip.y>peak){peak=tip.y;crest=s.time;}
            runner.push_back(mark);
        }
        reel::require(runner.size()>=2&&runner.front().time<=runFirst-.25f&&runner.back().time>=runLast,
            "Incomplete champion trajectory");
    }
    Trace runnerAt(float t)const{
        auto i=std::lower_bound(runner.begin()+1,runner.end()-1,t,[](auto& a,float v){return a.time<v;});
        auto& a=i[-1];auto& b=*i;
        float w=sat((t-a.time)/(b.time-a.time));
        V4 rotation;
        XMStoreFloat4(&rotation,XMQuaternionSlerp(XMLoadFloat4(&a.rotation),XMLoadFloat4(&b.rotation),w));
        return {t,a.root+(b.root-a.root)*w,a.palm+(b.palm-a.palm)*w,rotation};
    }

    static Instance blend(const reel::Pose& a,const reel::Pose& b,float t,const reel::Track& track){
        auto row=[&](int j){
            const auto base=j*3;
            auto basis=[&](const auto& v){return V3{float(v[base]),float(v[base+1]),float(v[base+2])}*(1.f/4096);};
            V3 u=basis(a.m),v=basis(b.m);
            // A flip at impact must not collapse a limb through zero scale.
            V3 r=dot(u,v)>0.f?u+(v-u)*t:(t<.5f?u:v);
            return vec(r,(a.m[9+j]+(b.m[9+j]-a.m[9+j])*t)/(j==1?512.f:128.f));
        };
        return {row(0),row(1),row(2),track.color,
            {float(track.surface),track.roughness,track.metallic,float(track.role+track.side*16)}};
    }
public:
    void frameRun(Camera& camera,int hold)const{
        // Source time can round to a neighbouring cut's endpoint.
        // Only the authored local lens needs the runner's translation.
        if(hold>=0||camera.theatre>=0||!edit[camera.shot].followRunner)return;
        V3 p=runnerAt(camera.elapsed).root;
        // Remove small vertical run-cycle bob from the carriage, not the actor.
        p.y=1.f;
        camera.lens.eye=camera.lens.eye+p;
        camera.lens.center=camera.lens.center+p;
    }
    Geometry load(const fs::path& path,unsigned roster){
        decode(path,roster,wardrobe::Base);
        if(roster==1000)traceRun();else traceStone();
        for(const auto& shot:edit)if(shot.city==(roster==240))
            reel::require(samples.front().time<=shot.first&&samples.back().time>=shot.last,
                "Battle data does not cover the camera edit");
        Geometry geo;
        for(auto& track:tracks){
            auto& group=shapes[track.shape];
            if(group.length)continue;
            PrimitiveMeshBuildDesc desc{};
            desc.kind=PrimitiveMeshKind(track.shape);
            desc.segments=32;
            if(desc.kind==PrimitiveMeshKind::Capsule)desc.height=2;
            auto part=PrimitiveMeshFactory::Build(desc);
            group.start=uint32_t(geo.indices.size());
            group.length=uint32_t(part.indices.size());
            reel::require(group.length!=0,"Empty mesh");
            for(auto idx:part.indices)geo.indices.push_back(idx+uint32_t(geo.vertices.size()));
            for(const auto& v:part.vertices)geo.vertices.push_back({v.position,v.normal,v.texcoord,{},v.tangent});
        }
        for(unsigned i=0;i<wardrobe::Count;i++){
            wardrobe::Tailor piece;
            piece.make(wardrobe::Style(i));
            auto& group=shapes[wardrobe::Base+i];
            group.start=uint32_t(geo.indices.size());group.length=uint32_t(piece.indices.size());
            for(auto k:piece.indices)geo.indices.push_back(k+uint32_t(geo.vertices.size()));
            geo.vertices.insert(geo.vertices.end(),piece.vertices.begin(),piece.vertices.end());
        }
        return geo;
    }

    void play(ArmyFrame& army,Frame& frame,float time) {
        const auto it=std::upper_bound(samples.begin(),samples.end(),time,
            [](float t,const reel::Sample& s){return t<s.time;});
        size_t next=std::clamp(size_t(it-samples.begin()),size_t(1),samples.size()-1);
        const auto& a=samples[next-1];
        const auto& b=samples[next];
        const float mix=sat((time-a.time)/(b.time-a.time));
        const bool portrait=!runner.empty()&&time>=runFirst&&time<runLast;
        const auto grip=portrait?runnerAt(time).grip():XMMatrixIdentity();
        for(auto& group:staging)group.clear();
        auto put=[&](uint32_t id,const reel::Pose& x,const reel::Pose& y,float weight){
            const auto& track=tracks[id];
            // Cull only off-camera parts outside the current light rectangle.
            auto pos=[](const reel::Pose& m){
                return V3{m.m[9]/128.f,m.m[10]/512.f,m.m[11]/128.f};
            };
            V3 p=pos(x)+(pos(y)-pos(x))*weight;
            if(!inView(frame,p,4.f)&&!castsShadow(frame,p))return;
            if(track.part==5 && wardrobe::extra(4,track.role,track.actor)!=wardrobe::Base+wardrobe::Scout)return;
            auto bone=blend(x,y,weight,track);
            if(portrait&&inHand(track)){
                for(const auto& piece:prop)if(piece.key==id){
                    auto world=XMLoadFloat4x4(&piece.local)*grip;
                    XMStoreFloat4(&bone.x,XMVectorSetW(world.r[0],XMVectorGetX(world.r[3])));
                    XMStoreFloat4(&bone.y,XMVectorSetW(world.r[1],XMVectorGetY(world.r[3])));
                    XMStoreFloat4(&bone.z,XMVectorSetW(world.r[2],XMVectorGetZ(world.r[3])));
                    break;
                }
            }
            if(track.role==7&&(track.part==61||track.part==62)){
                bone.color={.28f,.27f,.33f,1};
                bone.finish.z=.47f;
            }
            staging[track.shape].push_back(bone);
            unsigned detail=wardrobe::extra(track.part,track.role,track.actor);
            if(detail) {
                // Reuse the exact bone basis even if a detail is in shadow only.
                // Disable dangling cloth once a body is horizontal.
                if(detail==wardrobe::Base+wardrobe::Mantle&&fabsf(bone.y.y)<.35f)
                    detail=wardrobe::Base+wardrobe::Collar;
                bone.finish.x=-1;
                bone.finish.y=float(track.actor%19);
                bone.finish.z=frame.controls.y;
                staging[detail].push_back(bone);
            }
        };
        auto u=a.parts.begin(),v=b.parts.begin();
        while(u!=a.parts.end()||v!=b.parts.end()){
            if(v==b.parts.end()||(u!=a.parts.end()&&u->index<v->index)){
                if(mix<.5f) put(u->index,u->data,u->data,0);
                ++u;
            } else if(u==a.parts.end()||v->index<u->index){
                if(mix>=.5f) put(v->index,v->data,v->data,0);
                ++v;
            } else {
                put(u->index,u->data,v->data,mix);
                ++u;++v;
            }
        }
        army.groups=shapes;
        army.instances.clear();
        for(size_t k=0;k<shapes.size();k++){
            auto& group=army.groups[k];
            auto& parts=staging[k];
            group.base=uint32_t(army.instances.size());
            group.count=uint32_t(parts.size());
            army.instances.insert(army.instances.end(),parts.begin(),parts.end());
        }
        cues(army,frame,time,next);
    }
private:

    void cues(ArmyFrame& army,Frame& frame,float t,size_t next){
        frame.contact={0,0,0,-100};
        if(!flight.empty()){
            frame.contact=vec(flight.back().p,t-flight.back().t);
            frame.stone=vec(flightAt(t),t-flight.front().t);
            for(size_t i=0;i<frame.wake.size();++i)
                frame.wake[i]=vec(flightAt(t-i*.032f),frame.stone.w-i*.032f);
        }
        frame.dash[0].w=0;
        if(!runner.empty()&&t>=runFirst&&t<runLast){
            for(size_t i=0;i<frame.dash.size();++i){
                auto sample=runnerAt(t-i*.03125f);
                frame.dash[i]=vec(sample.root,t-runFirst);
            }
            // Don't connect the upswing to the downswing with a V.
            // Spend all 24 segments on just the sweep so far, even at onset.
            const float span=std::clamp(t-crest,0.f,.12f);
            for(size_t i=0;i<frame.blade.size();++i){
                auto edge=runnerAt(t-span*float(i)/float(frame.blade.size()-1));
                frame.blade[i]=vec(position(XMVector3TransformCoord(point(bladeEnd),edge.grip())),t-crest);
                frame.hilt[i]=vec(edge.palm,0);
            }
        }
        auto& fx=army.fx;
        fx.clear();
        // First: flight. Real sample + tangential lead up to one observation.
        const auto& prev=samples[next-1];
        for(auto& a:prev.shots) {
            if(!flight.empty()&&a.kind==6&&a.id==westStone)continue;
            float dt=std::max(0.f,t-prev.time);
            V3 p=a.position+a.velocity*dt;
            if(inView(frame,p,7.f))
                fx.push_back({vec(p,dt),vec(a.velocity,float(a.kind)),{a.size,float(a.id),0,0}});
        }
        army.ends[0]=unsigned(fx.size());
        frame.fires={};
        std::array<float,8> priorities{};
        auto collect=[&](unsigned group,float life){
            for(size_t n=next;n>0;--n){
                auto& s=samples[n-1];
                float age=t-s.time;
                if(age>life)break;
                if(age<0)continue;
                for(auto& e:s.hits) {
                    if(group==1&&(e.kind>1&&e.kind!=11))continue;
                    bool stain=e.kind==99;
                    if(group>=2&&!(group==3&&stain)&&(e.kind!=10||e.range<.5f))continue;
                    if(group==3&&!stain&&age>8)continue;
                    if(group==1&&age>.44f&&e.kind!=11&&identity[e.actor&65535u]%16<7)continue;
                    if(!inView(frame,e.position,e.range+8))continue;
                    V3 p=e.position;
                    auto owner=e.actor<identity.size()?identity[e.actor]:0u;
                    fx.push_back({vec(p,age+(stain?e.value:0.f)),vec(e.direction,float(e.kind)),
                        {e.range,float((n*61+e.actor*3+e.target*131)%10007),e.value,float(owner)}});
                    if(group!=2||age>.8f)continue;
                    V3 d=p-eye(frame);
                    float flame=sat(e.range*.18f)*expf(-5*age);
                    float score=flame/(18.f+dot(d,d));
                    auto min=std::min_element(priorities.begin(),priorities.end());
                    if(score>*min){
                        frame.fires[size_t(min-priorities.begin())]=vec(p+V3{0,.9f,0},flame);
                        *min=score;
                    }
                }
            }
            army.ends[group]=unsigned(fx.size());
        };
        collect(1,.76f); // metallic flashes / shields
        collect(2,1.35f); // blooms
        collect(3,21.f); // scars / ash
    }
};
} // namespace isekai::dawn
