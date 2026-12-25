#pragma once
// AI_NAV_WATER_FILM. The water film on solids that have been in the water:
// how long each height of them has been out, how much runs off, and where the
// solid was while the drops now in the air left it. Res/crown_film.hlsli has
// the formulas and draws it.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace CrownCity {
class Films {
public:
    static constexpr unsigned kHeights=16,kPath=32,kDrops=7000;
    static constexpr float kSpacing=1.f/30.f;
    struct Solid {
        std::uint64_t id;
        float centre[3],half[3],turn[4];
        float level;            // of the pool around it
    };
    struct Header {unsigned count,drops;float now,spacing;float eye[4];float spare[4];};
    struct Record {
        float centre[3],kind;
        float half[3],tall;     // tall: half of its height as it lies
        float turn[4];
        float since,fall,spare,slide; // since: seconds since path[1]
        // fall: vertical speed, m/s; slide: how far the film has run, m
        float age[kHeights];    // seconds out of the water, lowest first
        float path[kPath][4];   // where it was, newest first; share of drops that leave
        float pad[4];
    };
    static_assert(sizeof(Header)==48&&sizeof(Record)==656);
    void Clear(){solids_.clear();now_=0;}
    bool Empty() const {return solids_.empty();}
    unsigned Count() const {return unsigned(solids_.size());}
    void Step(float dt,const Solid* first,unsigned n){
        if(dt<=0)return;
        now_+=dt;
        for(auto& s:solids_)s.seen=false;
        for(unsigned k=0;k<n;++k)Touch(first[k],dt);
        solids_.erase(std::remove_if(solids_.begin(),solids_.end(),[](const State& s){return !s.seen;}),solids_.end());
    }
    std::size_t Bytes() const {return sizeof(Header)+solids_.size()*sizeof(Record);}
    void Write(void* out,const float eye[3]) const {
        Header h{Count(),kDrops,now_,kSpacing,{eye[0],eye[1],eye[2],0},{}};
        std::memcpy(out,&h,sizeof(h));
        auto* to=static_cast<unsigned char*>(out)+sizeof(h);
        for(const auto& s:solids_){std::memcpy(to,&s.record,sizeof(Record));to+=sizeof(Record);}
    }
private:
    struct State {std::uint64_t id;Record record;bool seen;};
    std::vector<State> solids_;
    float now_=0;
    void Touch(const Solid& b,float dt){
        auto at=std::find_if(solids_.begin(),solids_.end(),[&](const State& s){return s.id==b.id;});
        if(at==solids_.end()){
            State s{};
            s.id=b.id;std::copy_n(b.centre,3,s.record.centre);
            for(float& a:s.record.age)a=1.e3f;          // dry
            for(auto& p:s.record.path){std::copy_n(b.centre,3,p);p[3]=0;}
            solids_.push_back(s);at=solids_.end()-1;
        }
        auto& r=at->record;
        at->seen=true;
        r.fall=(b.centre[1]-r.centre[1])/dt;
        std::copy_n(b.centre,3,r.centre);std::copy_n(b.half,3,r.half);std::copy_n(b.turn,4,r.turn);
        const float x=b.turn[0],y=b.turn[1],z=b.turn[2],w=b.turn[3];
        const float up[3]={2*(x*y+w*z),1-2*(x*x+z*z),2*(y*z-w*x)};
        r.tall=std::sqrt(up[0]*up[0]*b.half[0]*b.half[0]+up[1]*up[1]*b.half[1]*b.half[1]+up[2]*up[2]*b.half[2]*b.half[2]);
        // Water leaves in proportion to what the film still loses.
        float leaves=0,young=60;
        for(unsigned k=0;k<kHeights;++k){
            const float height=b.centre[1]+r.tall*(-1+2*(k+.5f)/kHeights);
            r.age[k]=height<b.level?0:std::min(1.e3f,r.age[k]+dt);
            if(height<b.level)continue;
            young=std::min(young,r.age[k]);
            leaves+=std::exp(-r.age[k]/.30f)+.05f*std::sqrt(.25f/(.25f+r.age[k]))*(r.age[k]<12?1.f:0.f);
        }
        r.slide+=dt*(.12f+1.5f*std::exp(-young/.4f));
        const float rate=std::clamp(2.2f*leaves/kHeights,0.f,1.f);
        r.since+=dt;
        std::copy_n(b.centre,3,r.path[0]);r.path[0][3]=rate;
        if(r.since>=kSpacing){
            r.since=std::fmod(r.since,kSpacing);
            std::memmove(r.path+1,r.path,sizeof(r.path)-sizeof(r.path[0]));
        }
    }
};
} // namespace CrownCity
