// Offline converter. This target has no graphics or gameplay entry point.
// Run at the repository root. All output stays in the title work directory.
#include "ReelReader.h"
#include "../IsekaiSiegeTestMaps.h"
#include "../PrimitiveMeshFactory.h"
#include <unordered_map>
#include <unordered_set>
#include <numeric>
#include <cstdio>

using namespace isekai::dawn::reel;
using namespace DawnSource;
struct Stream {
    FILE* f;
    Stream(const wchar_t* name,const wchar_t* mode) :f(_wfopen(name,mode)){require(f!=nullptr,"Cannot open take");}
    ~Stream(){if(f)fclose(f);}
    void close(){auto rc=fclose(f);f=nullptr;require(rc==0,"Close capture");}
    template<typename T> void pull(std::vector<T>& v,size_t n) {
        v.resize(n);
        require(!n||fread(v.data(),sizeof(T),n,f)==n,"Truncated source");
    }
    template<typename T> void push(const T* v,size_t n=1) {
        require(!n||fwrite(v,sizeof(T),n,f)==n,"Write failed");
    }
};
#include "BuildSet.inl"
#include "BuildCompany.inl"
struct Raw {
    DawnSource::Sample h;
    std::vector<Actor> soldiers;
    std::vector<Part> parts;
    std::vector<Arrow> shots;
    std::vector<Contact> hits;
    // Filled by the title baker, never written back to the simulation.
    std::vector<Contact> landingMarks;
    std::unordered_map<unsigned,unsigned> life;
    struct Remnant {Part part; unsigned life;};
    std::vector<Remnant> retained;
    bool read(Stream& in,bool city){
        if(fread(&h,sizeof(h),1,in.f)!=1)return false;
        require(h.version==DawnSource::Sample{}.version&&h.allies==(city?144:Army)&&h.enemies==(city?96:Army)
            &&h.parts<=180000&&h.shots<=8192&&h.contacts<=4096,"Not the expected battle");
        in.pull(soldiers,h.allies+h.enemies);in.pull(parts,h.parts);
        in.pull(shots,h.shots);in.pull(hits,h.contacts);return true;
    }
};
#include "Aftermath.inl"
struct Compressor {
    COMPRESSOR_HANDLE handle{};
    Compressor(){require(CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&handle)!=FALSE,"Compressor unavailable");}
    ~Compressor(){CloseCompressor(handle);}
    std::vector<uint8_t> compress(std::vector<uint8_t>& src) {
        SIZE_T bytes=0;
        std::vector<uint8_t> dst(src.size()*2+4096);
        require(Compress(handle,src.data(),src.size(),dst.data(),dst.size(),&bytes)!=FALSE,"Compression failed");
        dst.resize(bytes);
        return dst;
    }
};

// Stable identity = ECS id + authored part + primitive + occurrence. Several
// faces repeat the same part number: never interpolate two unrelated surfaces.
static Pose pack(const Part& p,float center){
    Pose out{};
    const auto& m=p.world;
    auto shortValue=[](float n) {
        require(std::isfinite(n)&&fabsf(n)<32767.f,"Out of position range");
        return int16_t(std::lround(n));
    };
    for(int r=0;r<3;r++)for(int s=0;s<3;s++)
        out.m[r*3+s]=shortValue(m.m[r][s]*4096);
    out.m[9]=shortValue((m._41-center)*128);
    out.m[10]=shortValue(m._42*512);
    out.m[11]=shortValue(m._43*128);
    return out;
}
struct Stats {
    unsigned missing=0,recovered=0,falls=0,grounded=0;
    std::unordered_map<unsigned,bool> alive;
    void track(const Actor& actor,size_t visible){
        auto prev=alive.find(actor.id);
        bool up=actor.hp>0.f;
        if(prev!=alive.end()&&up!=prev->second){
            if(up)++recovered;else ++falls;
        }
        alive[actor.id]=up;
        if(!visible)++missing;
        if(visible&&!up)++grounded;
    }
};
struct Cut {
    Header header;
    float origin;
    Cut(bool city):origin(city?8120.f:1040.f){header.roster=city?240:1000;}
    Compressor codec;
    Stats stats;
    std::unordered_map<uint64_t,uint32_t> lookup;
    std::vector<Track> tracks;
    std::vector<Pose> prev;
    unsigned highWater{}, projectiles{}, contacts{};
    uint32_t index(uint64_t key, const Part& p,unsigned category) {
        auto found=lookup.find(key);
        if(found!=lookup.end())return found->second;
        require(tracks.size()<250000&&p.shape<kPrimitiveMeshKindCount,"Unknown model or too many tracks");
        auto id=uint32_t(tracks.size());
        tracks.push_back({p.actor,p.shape,p.color,p.surface,p.roughness,p.metallic,p.id,category&255u,category>>8u});
        prev.push_back({});
        lookup.emplace(key,id);
        return id;
    }
    void add(const Raw& raw,Stream& out){
        std::unordered_map<uint64_t,unsigned> seen;
        std::unordered_map<unsigned,unsigned> roster;
        std::unordered_map<unsigned,unsigned> category;
        for(auto& actor:raw.soldiers){
            category[actor.id]=actor.role|(roster.size()<raw.h.allies?0u:256u);
            roster[actor.id]=0;
        }
        std::vector<Record> parts;
        parts.reserve(raw.parts.size());
        auto append=[&](const Part& p,unsigned life){
            auto it=roster.find(p.actor);
            if(it==roster.end())return;
            ++it->second;
            require(life<65536&&p.id<65536,"Track identity overflow");
            uint64_t base=uint64_t(p.actor)<<48|uint64_t(life)<<32|uint64_t(p.id)<<16|p.shape<<8;
            unsigned ordinal=seen[base]++;
            require(p.actor<65536&&ordinal<256&&p.shape<256,"Unstable primitive key");
            parts.push_back({index(base|ordinal,p,category[p.actor]),pack(p,origin)});
        };
        for(auto& p:raw.parts)append(p,raw.life.at(p.actor));
        for(auto& r:raw.retained)append(r.part,r.life);
        // Footprint/decal cues are distinct from hit events. Include those
        // already fallen at cut-in without replaying a lethal hit or launch.
        std::vector<Contact> traces=raw.hits;
        traces.insert(traces.end(),raw.landingMarks.begin(),raw.landingMarks.end());
        for(auto& actor:raw.soldiers){
            if(header.roster==240&&actor.hp<=0&&roster[actor.id]==0)continue;
            stats.track(actor,roster[actor.id]);
        }
        std::sort(parts.begin(),parts.end(),[](Record a,Record b){return a.index<b.index;});

        // Delta across time for each primitive, planes across models. Long runs
        // of zeros survive the packing without special playback cases.
        const auto n=parts.size();
        std::vector<uint8_t> delta(n*sizeof(Record));
        uint32_t last=0;
        for(size_t i=0;i<n;i++){
            auto& r=parts[i];
            auto put=[&](unsigned lane,uint16_t v){
                delta[n*lane*2+i]=uint8_t(v);
                delta[n*(lane*2+1)+i]=uint8_t(v>>8);
            };
            put(0,uint16_t(r.index-last));
            put(13,uint16_t((r.index-last)>>16)); last=r.index;
            auto& old=prev[r.index];
            for(unsigned c=0;c<12;c++)put(c+1,uint16_t(r.data.m[c]-old.m[c]));
            old=r.data;
        }
        auto compressed=codec.compress(delta);
        Packet packet{raw.h.seconds,uint32_t(n),raw.h.shots,uint32_t(traces.size()),uint32_t(compressed.size())};
        out.push(&packet);
        out.push(compressed.data(),compressed.size());
        auto project=[&](auto list) {
            for(auto& point:list)point.position.x-=origin;
            out.push(list.data(),list.size());
        };
        project(raw.shots); project(traces);
        if(!header.frames)header.begin=packet.time;
        header.end=packet.time;
        ++header.frames;
        highWater=std::max(highWater,uint32_t(n));
        projectiles+=packet.shots;
        contacts+=packet.hits;
    }
    void verify(const std::filesystem::path& path,const Aftermath& cast) const {
        Data result;
        result.decode(path,header.roster,kPrimitiveMeshKindCount);
        size_t bodies=0,checks=0,nearBlasts=0;
        for(auto& f:cast.remains){
            std::vector<Record> locked;
            for(auto& p:f.rest){
                const uint64_t key=uint64_t(p.actor)<<48|uint64_t(f.life)<<32|uint64_t(p.id)<<16|p.shape<<8;
                auto track=lookup.find(key);
                if(track!=lookup.end())locked.push_back({track->second,pack(p,origin)});
            }
            require(locked.size()==f.rest.size()&&!locked.empty(),"Missing frozen tracks");
            for(auto& s:result.samples){
                if(s.time-f.since<f.duration)continue;
                ++bodies;
                for(auto& r:locked){
                    auto it=std::lower_bound(s.parts.begin(),s.parts.end(),r.index,
                        [](const Record& k,unsigned id){return k.index<id;});
                    require(it!=s.parts.end()&&it->index==r.index&&
                        !memcmp(it->data.m,r.data.m,sizeof(r.data.m)),"Retained pose drift");
                    ++checks;
                }
                for(auto& hit:s.hits)if(hit.kind==10&&hit.range>.5f){
                    float x=f.anchor.x-origin-hit.position.x,z=f.anchor.z-hit.position.z;
                    if(x*x+z*z<=hit.range*hit.range)++nearBlasts;
                }
            }
        }
        if(bodies!=cast.frozen)printf("Checked %zu / %u locked frames\n",bodies,cast.frozen);
        require(bodies==cast.frozen&&checks>0,"Incomplete locked pose verification");
        printf("Decoded frames: %zu; locked model frames: %zu; immutable transforms: %zu; blast overlaps in XZ: %zu\n",
            result.samples.size(),bodies,checks,nearBlasts);
    }
    void finish(Stream& out,const std::filesystem::path& path) {
        require(header.frames>=155&&stats.missing==0,"Source missing real battle parts or samples");
        header.tracks=uint32_t(tracks.size());
        out.push(tracks.data(),tracks.size());
        auto length=_ftelli64(out.f);
        out.close();
        Stream indexFile(path.c_str(),L"rb+");
        indexFile.push(&header);
        indexFile.close();
        printf("%.3fs..%.3fs; frames=%u tracks=%u peak=%u shot samples=%u contacts=%u\n"
            "falls=%u recoveries=%u down model frames=%u missing=%u final volume bytes=%lld\n",
            header.begin,header.end,header.frames,header.tracks,highWater,projectiles,
            contacts,stats.falls,stats.recovered,stats.grounded,stats.missing,length);
    }
};
int main(int argc,char** argv) try {
    const bool city=argc==2&&std::string(argv[1])=="city";
    namespace fs=std::filesystem;
    auto dir=fs::current_path()/L".codex-work"/L"gy31-dawn";
    require(fs::exists("GY31/BuildTake.cpp")&&_wcsicmp(dir.root_name().c_str(),L"C:")!=0,"Run in project");
    for(auto p=dir;p!=p.root_path();p=p.parent_path())
        require(!(GetFileAttributesW(p.c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"Unsafe folder");
    if(argc==2&&std::string(argv[1])=="company"){
        isekai::dawn::bake::CastBuilder{}.write(dir);
        return 0;
    }
    if(argc==2&&std::string(argv[1])=="set"){
        isekai::dawn::bake::Set{}.write(dir);
        return 0;
    }
    auto path=dir/(city?L"Mistbank.ibf":L"Warfront.ibf");
    require(!fs::exists(path)||!(GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"Unsafe output");
    Stream in((dir/L"field"/(city?L"city-v1.source":L"front-v3.source")).c_str(),L"rb");
    Stream out(path.c_str(),L"wb");
    Cut cut(city);
    out.push(&cut.header);
    Raw raw;
    Aftermath rest;
    rest.learn(dir/L"field"/L"front-v3.source");
    while(raw.read(in,city)){
        if(raw.h.seconds>(city?61.2f:52.f))break;
        const bool emit=raw.h.seconds>=(city?20.f:29.7f);
        rest.visit(raw,city,emit);
        if(!emit)continue;
        if(cut.header.frames&&cut.header.frames%FramesPerVolume==0) {
            auto next=volume(path,cut.header.frames/FramesPerVolume);
            require(!fs::exists(next)||!(GetFileAttributesW(next.c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"Unsafe output");
            out.close();
            out.f=_wfopen(next.c_str(),L"wb");
            require(out.f!=nullptr,"Cannot create next battle volume");
        }
        cut.add(raw,out);
    }
    if(city){
        printf("No recorded pose before first sample: %zu; references: %zu\n",rest.unavailable.size(),rest.poses.size());
        require(rest.unavailable.size()==3,"Check siege recording");
    }
    printf("Retained %zu lifetimes; %u re-entries (%u same-sample); %u locked body frames\n",
        rest.remains.size(),rest.exchanges,rest.between,rest.frozen);
    cut.finish(out,path);
    cut.verify(path,rest);
    return 0;
} catch(const std::exception& ex) {
    fprintf(stderr,"Not installed: %s\n",ex.what());
    return 1;
}
