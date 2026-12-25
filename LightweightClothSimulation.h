#pragma once

// Rubber strings extended into cloth. Portable solver used by the game and tests.
// SI units, Y-up. Hooke springs + damping, semi-implicit Euler, bounded stretch.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace LightweightCloth {
struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec3 operator*(float s) const { return {x*s,y*s,z*s}; }
    Vec3& operator+=(Vec3 b) { x+=b.x; y+=b.y; z+=b.z; return *this; }
};
inline float Dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline float Length(Vec3 a) { return std::sqrt(Dot(a,a)); }
inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline Vec3 Unit(Vec3 a, Vec3 fallback = {0,0,1}) {
    const float l=Length(a); return l>1.e-6f ? a*(1.f/l) : fallback;
}
enum class PinMode { LeftEdge, TopEdge, RopeEnds };
struct Config {
    uint32_t columns=13, rows=9;
    float widthMeters=2.8f, heightMeters=1.7f;
    PinMode pins=PinMode::LeftEdge;
    float particleMassKg=0.07f, stiffness=100.f, damping=0.7f;
    float drag=1.5f, maxStretch=1.12f;
};
struct Particle { Vec3 rest, position, previous, velocity, force; bool pinned=false; };
struct Spring { uint32_t a=0,b=0; float rest=0,weight=1; uint8_t kind=0; };
class Simulation {
public:
    static constexpr float StepSeconds=1.f/120.f;
    void Initialize(Config config) {
        config.columns=std::clamp(config.columns,2u,20u);
        config.rows=std::clamp(config.rows,1u,20u);
        config.widthMeters=std::clamp(config.widthMeters,0.2f,5.f);
        config.heightMeters=std::clamp(config.heightMeters,0.2f,5.f);
        config.particleMassKg=std::clamp(config.particleMassKg,0.02f,1.f);
        mConfig=config; mParticles.clear(); mSprings.clear();
        mParticles.reserve(config.columns*config.rows);
        for(uint32_t y=0;y<config.rows;++y) for(uint32_t x=0;x<config.columns;++x) {
            Particle p;
            p.rest={config.widthMeters*x/(config.columns-1),
                config.rows>1 ? -config.heightMeters*y/(config.rows-1) : 0.f,0};
            p.pinned=config.pins==PinMode::LeftEdge ? x==0 :
                config.pins==PinMode::TopEdge ? y==0 : x==0||x==config.columns-1;
            mParticles.push_back(p);
        }
        auto spring=[&](uint32_t a,uint32_t b,float weight,uint8_t kind) {
            mSprings.push_back({a,b,Length(mParticles[b].rest-mParticles[a].rest),weight,kind});
        };
        for(uint32_t y=0;y<config.rows;++y) for(uint32_t x=0;x<config.columns;++x) {
            uint32_t i=y*config.columns+x;
            if(x+1<config.columns) spring(i,i+1,1,0);
            if(y+1<config.rows) spring(i,i+config.columns,1,0);
            if(x+1<config.columns&&y+1<config.rows) {
                spring(i,i+config.columns+1,0.65f,1);
                spring(i+1,i+config.columns,0.65f,1);
            }
            if(x+2<config.columns) spring(i,i+2,0.12f,2);
            if(y+2<config.rows) spring(i,i+config.columns*2,0.12f,2);
        }
        Reset();
    }
    void Reset() {
        for(auto& p:mParticles) { p.position=p.previous=p.rest; p.velocity=p.force={}; }
        mAccumulator=0; mTime=0; mLastSteps=0; mDroppedSeconds=0;
    }
    void SetStiffness(float value) { mConfig.stiffness=std::clamp(value,25.f,200.f); }
    void Impulse(Vec3 deltaVelocity) {
        for(auto& p:mParticles) if(!p.pinned) p.velocity+=deltaVelocity;
    }
    void Advance(float dt, bool windEnabled, float windAcceleration, float phase=0.f) {
        mLastSteps=0;
        if(!std::isfinite(dt)||dt<=0.f) return;
        const float available=mAccumulator+dt;
        const float budget=8*StepSeconds;
        mDroppedSeconds+=std::max(0.f,available-budget);
        mAccumulator=std::min(available,budget);
        while(mAccumulator+1.e-7f>=StepSeconds&&mLastSteps<8) {
            Step(windEnabled,std::clamp(windAcceleration,0.f,18.f),phase);
            mAccumulator=std::max(0.f,mAccumulator-StepSeconds); ++mLastSteps;
        }
    }
    Vec3 PresentationPosition(uint32_t i) const {
        const auto& p=mParticles[i];
        const float alpha=std::clamp(mAccumulator/StepSeconds,0.f,1.f);
        return p.previous*(1-alpha)+p.position*alpha;
    }
    const std::vector<Particle>& Particles() const { return mParticles; }
    const std::vector<Spring>& Springs() const { return mSprings; }
    const Config& Settings() const { return mConfig; }
    uint32_t LastSteps() const { return mLastSteps; }
    float DroppedSeconds() const { return mDroppedSeconds; }
    float MaxStretchRatio() const {
        float ratio=1;
        for(const auto& s:mSprings) if(s.kind<2) ratio=std::max(ratio,Length(mParticles[s.b].position-mParticles[s.a].position)/s.rest);
        return ratio;
    }
private:
    void Step(bool wind,float strength,float phase) {
        const float mass=mConfig.particleMassKg, h=StepSeconds;
        mTime+=h;
        for(auto& p:mParticles) {
            p.previous=p.position;
            // Vary external force, not vertex position: free motion remains physical.
            const float gust=0.7f+0.25f*std::sin(mTime*2.4f+phase+p.rest.x*1.8f)
                +0.15f*std::sin(mTime*6.7f+p.rest.y*2.2f);
            p.force=Vec3{wind ? 0.9f*strength : 0.f,-9.81f,
                wind ? strength*gust : 0.f}*mass-p.velocity*(mConfig.drag*mass);
        }
        for(const auto& s:mSprings) {
            auto& a=mParticles[s.a]; auto& b=mParticles[s.b];
            Vec3 d=b.position-a.position; const float len=Length(d);
            if(len<1.e-6f) continue;
            Vec3 direction=d*(1.f/len);
            const float force=mConfig.stiffness*s.weight*(len-s.rest)
                +mConfig.damping*s.weight*Dot(b.velocity-a.velocity,direction);
            a.force+=direction*force; b.force+=direction*(-force);
        }
        for(auto& p:mParticles) {
            if(p.pinned) { p.position=p.rest; p.velocity={}; continue; }
            p.velocity+=p.force*(h/mass);
            p.position+=p.velocity*h;
        }
        // A cheap Provot-style safety guard, not a replacement for Hooke forces.
        for(int iteration=0;iteration<6;++iteration) for(const auto& s:mSprings) {
            if(s.kind==2) continue;
            auto& a=mParticles[s.a]; auto& b=mParticles[s.b];
            Vec3 d=b.position-a.position; float len=Length(d), limit=s.rest*mConfig.maxStretch;
            if(len<=limit||len<1.e-6f) continue;
            float freeCount=static_cast<float>(!a.pinned)+static_cast<float>(!b.pinned);
            if(freeCount==0) continue;
            Vec3 correction=d*((len-limit)/(len*freeCount));
            if(!a.pinned) a.position+=correction;
            if(!b.pinned) b.position+=correction*(-1.f);
        }
        for(auto& p:mParticles) if(!p.pinned) p.velocity=(p.position-p.previous)*(1.f/h);
    }
    Config mConfig;
    std::vector<Particle> mParticles;
    std::vector<Spring> mSprings;
    float mAccumulator=0,mTime=0,mDroppedSeconds=0;
    uint32_t mLastSteps=0;
};
}
