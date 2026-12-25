#pragma once
#include "Image.h"
#include "SetFormat.h"
#include "Reel.h"
#include "Breach.h"
#include <fstream>

namespace isekai::dawn {
inline void decodePage(IWICImagingFactory* wic,BYTE* data,UINT bytes,uint32_t* row,UINT width,UINT side,bool portrait=false){
    ComPtr<IWICStream> memory;
    check(wic->CreateStream(&memory),"Set stream");
    check(memory->InitializeFromMemory(data,bytes),"Set data");
    ComPtr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoderFromStream(memory.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder),"Decode image");
    ComPtr<IWICBitmapFrameDecode> image;
    check(decoder->GetFrame(0,&image),"Surface");
    ComPtr<IWICBitmapClipper> tile;
    if(portrait){
        UINT w,h;
        check(image->GetSize(&w,&h),"Face size");
        reel::require(w==3136&&h==1568,"Invalid expression chart size");
        WICRect neutral{0,784,784,784};
        check(wic->CreateBitmapClipper(&tile),"Portrait");
        check(tile->Initialize(image.Get(),&neutral),"Neutral expression");
    }
    ComPtr<IWICBitmapScaler> scaler;
    check(wic->CreateBitmapScaler(&scaler),"Tile");
    IWICBitmapSource* src=image.Get();
    if(tile)src=tile.Get();
    check(scaler->Initialize(src,side,side,WICBitmapInterpolationModeFant),"Tile size");
    ComPtr<IWICBitmapSource> pixels;
    check(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA,scaler.Get(),&pixels),"Tile format");
    check(pixels->CopyPixels(nullptr,width*4,((side-1)*width+side)*4,
        reinterpret_cast<BYTE*>(row)),"Tile pixels");
}
struct Scenery {
    Breach breach;
    std::vector<float> times;
    std::vector<FixturePose> keys;
    void place(float t,std::array<Matrix,MaxFixtures>& out)const{
        const size_t n=times.size();
        const size_t next=std::clamp<size_t>(std::upper_bound(times.begin(),times.end(),t)-times.begin(),1,n-1);
        const float ratio=sat((t-times[next-1])/(times[next]-times[next-1]));
        for(size_t i=0;i<keys.size()/n;++i){
            const auto& a=keys[n*i+next-1];
            const auto& b=keys[n*i+next];
            auto q=XMLoadFloat4(&a.rotation),r=XMLoadFloat4(&b.rotation);
            // Step a break/removal. Never slide an unrelated replacement into a gap.
            bool presentA=!XMVector4Equal(q,XMVectorZero()),presentB=!XMVector4Equal(r,XMVectorZero());
            if(!(ratio<.5f?presentA:presentB)){out[i]=Matrix{};continue;}
            auto orientation=presentA&&presentB?XMQuaternionSlerp(q,r,ratio):presentA?q:r;
            V3 location=presentA&&presentB?a.origin+(b.origin-a.origin)*ratio:presentA?a.origin:b.origin;
            XMStoreFloat4x4(&out[i],XMMatrixRotationQuaternion(orientation)*XMMatrixTranslationFromVector(point(location)));
        }
    }
};
struct City:Geometry {
    Scenery scenery;
    std::array<PixelMap,setLayers> pages;
    void load(const fs::path& path){
        using reel::require;
        std::ifstream stream(path,std::ios::binary);
        auto read=[&](auto* out,size_t n=1){
            if(n)require(bool(stream.read(reinterpret_cast<char*>(out),sizeof(*out)*n)),"Truncated set");
        };
        SetHeader meta;
        read(&meta);
        require(meta.version==SetHeader{}.version&&meta.verts>0&&meta.verts<=1500000&&meta.indices>0&&
                meta.indices<=6500000&&meta.indices%3==0&&meta.images<=setCols*setCols,"Invalid city data");
        vertices.resize(meta.verts);indices.resize(meta.indices);
        read(vertices.data(),meta.verts);
        read(indices.data(),meta.indices);
        for(auto i:indices)require(i<meta.verts,"Bad set geometry");
        constexpr UINT width=setCols*setSide;
        for(auto& p:pages){
            p.w=p.h=width;p.rgba.resize(width*width);
        }
        ComPtr<IWICImagingFactory> wic;
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&wic)),"Windows decoder");
        for(UINT i=0;i<meta.images;i++)for(UINT layer=0;layer<setLayers;layer++){
            UINT bytes;
            read(&bytes);
            require(bytes<=8192*1024,"Invalid surface");
            std::vector<BYTE> buffer(bytes);
            read(buffer.data(),bytes);
            UINT off=(i/setCols)*setSide*width+(i%setCols)*setSide;
            auto* row=pages[layer].rgba.data()+off;
            if(!bytes){
                uint32_t fill=layer==0?0xffffffff:layer==1?0xffff8080:0xff00caff;
                for(UINT y=0;y<setSide;y++)std::fill_n(row+y*width,setSide,fill);
                continue;
            }
            decodePage(wic.Get(),buffer.data(),bytes,row,width,setSide);
        }
        require(meta.samples>=2&&meta.samples<=128&&meta.moving&&meta.moving<=MaxFixtures,"Invalid fixture table");
        scenery.times.resize(meta.samples);scenery.keys.resize(meta.samples*meta.moving);
        read(scenery.times.data(),scenery.times.size());read(scenery.keys.data(),scenery.keys.size());
        float last=0;
        for(float t:scenery.times){
            require(t>last&&t<120,"Bad fixture time");last=t;
        }
        for(auto& key:scenery.keys) {
            float n=XMVectorGetX(XMVector4LengthSq(XMLoadFloat4(&key.rotation)));
            require((n==0||fabsf(n-1)<.001f)&&dot(key.origin,key.origin)<1e8f,"Bad fixture pose");
        }
        for(auto& v:vertices)require(v.extra.x>=0&&v.extra.x<16+2*meta.moving,"Bad fixture reference");
        require(stream.peek()==EOF,"Trailing stage data");
        scenery.breach.build(*this,meta);
    }
};
} // namespace isekai::dawn
