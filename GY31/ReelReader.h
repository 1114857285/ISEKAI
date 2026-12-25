#pragma once
#include "Reel.h"
#include <fstream>

namespace isekai::dawn::reel {
// Also used to verify the encoded file with the real title decoder.
struct Data {
    struct Reader {
        std::ifstream file;
        DECOMPRESSOR_HANDLE handle{};
        Reader(const fs::path& path):file(path,std::ios::binary){
            reel::require(file.is_open(),"Missing Warfront.ibf");
            reel::require(CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF,nullptr,&handle)!=FALSE,"Cannot load decoder");
        }
        ~Reader(){CloseDecompressor(handle);}
        template<class T> void read(T* p,size_t n=1){
            if(n)reel::require(bool(file.read(reinterpret_cast<char*>(p),n*sizeof(T))),"Truncated battle");
        }
    };
    std::vector<reel::Track> tracks;
    std::array<uint8_t,65536> identity{};
    std::vector<reel::Sample> samples;
    void decode(const fs::path& path,unsigned roster,unsigned shapeLimit){
        using reel::require;
        Reader in(path);
        reel::Header h{};
        in.read(&h);
        require(h.signature==reel::Signature&&h.roster==roster&&h.fps==15&&h.frames<=900&&h.frames>=155&&
            h.tracks>0&&h.tracks<250000,"Wrong battle data version");
        tracks.resize(h.tracks);
        std::vector<reel::Pose> prior(h.tracks);
        std::vector<uint8_t> buf,delta;
        size_t budget=0;
        samples.resize(h.frames);
        float last=0;
        unsigned number=0;
        for(auto& sample:samples){
            if(number&&number%FramesPerVolume==0) {
                require(in.file.peek()==EOF,"Trailing battle volume data");
                in.file.close();
                in.file.open(volume(path,number/FramesPerVolume),std::ios::binary);
                require(in.file.is_open(),"Missing continuation of battle");
            }
            ++number;
            reel::Packet p{};
            in.read(&p);
            const size_t n=p.count;
            require(n>0&&n<=h.tracks&&p.time>last&&p.time<=120&&p.shots<=8192&&p.hits<=4096&&
                p.bytes&&p.bytes<=n*sizeof(reel::Record)*2+4096,"Bad sample bounds");
            budget+=n*sizeof(reel::Record)+p.shots*sizeof(DawnSource::Arrow)+p.hits*sizeof(DawnSource::Contact);
            require(budget<=512u*1024*1024,"Battle memory budget exceeded");
            last=sample.time=p.time;
            buf.resize(p.bytes);
            in.read(buf.data(),buf.size());
            delta.resize(n*sizeof(reel::Record));
            SIZE_T wrote=0;
            require(Decompress(in.handle,buf.data(),buf.size(),delta.data(),delta.size(),&wrote)&&wrote==delta.size(),
                "Bad compressed sample");
            sample.parts.resize(n);
            unsigned key=0;
            for(size_t i=0;i<n;++i){
                auto value=[&](unsigned lane){return delta[n*lane*2+i]|int(delta[n*(lane*2+1)+i])<<8;};
                auto jump=uint32_t(value(0))|(uint32_t(value(13))<<16);
                require(jump<h.tracks,"Oversized primitive jump");
                key+=jump;
                require((i==0||jump>0)&&key<h.tracks,"Bad primitive reference");
                auto& pose=prior[key];
                for(int j=0;j<12;++j)pose.m[j]=int16_t(uint16_t(pose.m[j]+value(1+j)));
                sample.parts[i]={key,pose};
            }
            sample.shots.resize(p.shots);
            in.read(sample.shots.data(),p.shots);
            sample.hits.resize(p.hits);
            in.read(sample.hits.data(),p.hits);
        }
        in.read(tracks.data(),h.tracks);
        require(in.file.peek()==EOF&&samples.front().time==h.begin&&last==h.end&&h.end-h.begin>10.f,"Incomplete battle");
        for(const auto& track:tracks){
            require(track.shape<shapeLimit&&track.actor<identity.size()&&track.role<=10u&&track.side<=1u,"Unknown primitive");
            identity[track.actor]=uint8_t(track.role|(track.side<<4));
        }
    }

};
} // namespace isekai::dawn::reel
