// AI_NAV_CROWN_BENCH. Optional full client snapshots on the normal draw
// command list, after the HUD. No desktop pixels, focus changes or extra
// fence waits. Full-resolution PNGs are encoded at shutdown.
struct BenchCapture {
    struct Sample {
        float time;
        Microsoft::WRL::ComPtr<ID3D12Resource> memory;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT copy{};
    };
    std::vector<Sample> samples;
    size_t next=0;
    // AI_NAV_CROWN_LAB_FILM. One reusable GPU readback, serviced at
    // PreviousSubmission. Timestamps are simulation ticks, not wall time.
    // The JPEG stream is a visual diagnostic only, never a timing sample.
    struct Film {
        bool failed=false,initialized=false,full=false;
        unsigned pending=0,written=0;
        FILE* out=nullptr;
        Sample image{};
        std::vector<BYTE> rgb,encoded;
        Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
        void Begin(){
            if(!GetEnvironmentFlag(L"DX12_CROWN_LAB_FILM",false))return;
            if(!GetEnvironmentFlag(L"DX12_CROWN_LAB_RECORD",false)||!ProjectShots()){failed=true;return;}
            initialized=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
            if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&wic)))){failed=true;return;}
            wchar_t path[152]{};
            swprintf_s(path,L".codex-work\\shots\\crown-film-%lu-%llu.clf",GetCurrentProcessId(),GetTickCount64());
            if(_wfopen_s(&out,path,L"wbx")||!out){failed=true;return;}
            failed=std::fwrite("CLF1",1,4,out)!=4;
            full=GetEnvironmentFlag(L"DX12_CROWN_FILM_FULL",false);
            std::printf("[LabFilm] recording=%ls\n",path);
        }
        void Submit(Cmd cmd,unsigned tick){
            if(!out||failed||tick%3!=1)return;
            if(pending||!Readback(cmd,image)){failed=true;return;}
            pending=tick;
        }
        bool Write(){
            using Microsoft::WRL::ComPtr;
            const auto& p=image.copy.Footprint;
            // DX12_CROWN_FILM_FULL keeps every pixel (about 1.5 MB a frame): short takes only.
            const UINT scale=full?1u:std::max(1u,(p.Width+1279u)/1280u);
            const UINT w=p.Width/scale,h=p.Height/scale;
            if(!w||!h||!wic)return false;
            rgb.resize(size_t(w)*h*3);
            void* pixels=nullptr;
            if(FAILED(image.memory->Map(0,nullptr,&pixels)))return false;
            // Sample the four central texels of each reduced pixel.
            const UINT tap=scale>1?1:0,inset=(scale-1)/2;
            for(UINT y=0;y<h;++y){
                const BYTE* a=static_cast<const BYTE*>(pixels)+image.copy.Offset+size_t(y*scale+inset)*p.RowPitch;
                const BYTE* b=a+tap*p.RowPitch;
                BYTE* dst=rgb.data()+size_t(y)*w*3;
                for(UINT x=0;x<w;++x){
                    const UINT start=4*(x*scale+inset);
                    for(UINT c=0;c<3;++c){
                        const UINT i=start+c,j=i+4*tap;
                        dst[3*x+2-c]=BYTE((a[i]+a[j]+b[i]+b[j]+2)/4);
                    }
                }
            }
            D3D12_RANGE range{};image.memory->Unmap(0,&range);
            encoded.resize(rgb.size()+65536);
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapEncoder> encoder;
            ComPtr<IWICBitmapFrameEncode> frame;
            WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;
            ULARGE_INTEGER size{};
            if(FAILED(wic->CreateStream(&stream))||
               FAILED(stream->InitializeFromMemory(encoded.data(),DWORD(encoded.size())))||
               FAILED(wic->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&encoder))||
               FAILED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache))||
               FAILED(encoder->CreateNewFrame(&frame,nullptr))||FAILED(frame->Initialize(nullptr))||
               FAILED(frame->SetSize(w,h))||FAILED(frame->SetPixelFormat(&format))||
               !IsEqualGUID(format,GUID_WICPixelFormat24bppBGR)||
               FAILED(frame->WritePixels(h,w*3,UINT(rgb.size()),rgb.data()))||
               FAILED(frame->Commit())||FAILED(encoder->Commit())||
               FAILED(stream->Seek({},STREAM_SEEK_CUR,&size))||size.QuadPart<4||size.QuadPart>encoded.size())return false;
            const UINT fields[]={pending,w,h,size.LowPart};
            return std::fwrite(fields,sizeof(fields),1,out)==1&&std::fwrite(encoded.data(),1,size.LowPart,out)==size.LowPart;
        }
        void Collect(){
            if(!pending)return;
            if(!failed&&Write())++written;
            else failed=true;
            pending=0;
        }
        void Finish(){
            Collect();
            if(image.memory){UnregisterGpuResource(image.memory.Get());image.memory.Reset();}
            wic.Reset();
            if(initialized)CoUninitialize();
            if(out){
                failed=std::fclose(out)!=0||failed;
                std::printf("[LabFilm] end frames=%u closed=%u\n",written,UINT(!failed&&written));
            }
            if(failed)std::puts("[LabFilm] capture failed");
            *this=Film{};
        }
    } film;
    static bool ProjectShots(){
        wchar_t path[MAX_PATH]{};
        const auto n=GetCurrentDirectoryW(MAX_PATH,path);
        if(n<3||n>=MAX_PATH||path[1]!=L':'||path[0]==L'C'||path[0]==L'c')return false;
        for(wchar_t* p=path+3;;++p){
            if(*p&&*p!=L'\\')continue;
            auto end=*p;*p=0;
            const auto attr=GetFileAttributesW(path);
            if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
            *p=end;if(!end)break;
        }
        for(auto dir:{L".codex-work",L".codex-work\\shots"}){
            if(!CreateDirectoryW(dir,nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
            auto attr=GetFileAttributesW(dir);
            if(attr==INVALID_FILE_ATTRIBUTES||!(attr&FILE_ATTRIBUTE_DIRECTORY)||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
        }
        return true;
    }
    void Begin(bool lab) {
        if(lab)film.Begin();
        wchar_t list[512]{};
        const auto n=GetEnvironmentVariableW(L"DX12_CROWN_BENCH_SHOTS",list,512);
        if(!n||n>=512)return;
        wchar_t* at=list;
        while(*at&&samples.size()<12){
            wchar_t* end=nullptr;
            const float t=std::wcstof(at,&end);
            if(at==end||!(t>=0))break;
            samples.push_back({t,{},{}});
            if(*end!=L',')break;
            at=end+1;
        }
    }
    static bool Readback(Cmd cmd,Sample& shot){
        auto* src=GetCurrentBackBufferResource();
        const auto desc=src->GetDesc();
        if(desc.Format!=DXGI_FORMAT_R8G8B8A8_UNORM)return false;
        if(!shot.memory){
            UINT64 bytes=0;
            GetDirect3DDevice()->GetCopyableFootprints(&desc,0,1,0,&shot.copy,nullptr,nullptr,&bytes);
            shot.memory.Attach(D3D12CreateReadbackBuffer(bytes,GpuResourceOwnerKind::FeatureOwned,
                "Crown.BenchShot",L"Crown.BenchShot"));
        }
        if(!shot.memory||shot.copy.Footprint.Width!=desc.Width||shot.copy.Footprint.Height!=desc.Height)return false;
        D3D12_TEXTURE_COPY_LOCATION from{},to{};
        from.pResource=src;from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource=shot.memory.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;to.PlacedFootprint=shot.copy;
        auto barrier=InitResourceBarrier(src,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->ResourceBarrier(1,&barrier);
        cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        cmd->ResourceBarrier(1,&barrier);
        return true;
    }
    void Copy(Cmd cmd,float time) {
        if(next>=samples.size()||time<samples[next].time)return;
        auto& shot=samples[next++];
        if(Readback(cmd,shot))std::printf("[CrownShot] frame t=%.3f %ux%u\n",time,
            shot.copy.Footprint.Width,shot.copy.Footprint.Height);
    }
    void Finish() {
        film.Finish();
        if(samples.empty())return;
        using Microsoft::WRL::ComPtr;
        const auto init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        ComPtr<IWICImagingFactory> factory;
        CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
        const bool local=ProjectShots();
        for(auto& shot:samples)if(shot.memory){
            const auto& p=shot.copy.Footprint;
            wchar_t name[128]{};
            swprintf_s(name,L".codex-work\\shots\\crown-%lu-%llu-%ums.png",
                GetCurrentProcessId(),GetTickCount64(),UINT(shot.time*1000.f+.5f));
            void* data=nullptr;
            if(local&&factory&&SUCCEEDED(shot.memory->Map(0,nullptr,&data))){
                ComPtr<IWICStream> stream;
                ComPtr<IWICBitmapEncoder> encoder;
                ComPtr<IWICBitmapFrameEncode> frame;
                WICPixelFormatGUID bgra=GUID_WICPixelFormat32bppBGRA;
                // The swap chain alpha is not coverage; save opaque RGB.
                std::vector<BYTE> rgba8(size_t(p.Width)*p.Height*4);
                for(UINT y=0;y<p.Height;++y){
                    auto* dst=rgba8.data()+size_t(y)*p.Width*4;
                    std::memcpy(dst,static_cast<const BYTE*>(data)+size_t(y)*p.RowPitch,p.Width*4);
                    for(UINT x=0;x<p.Width;++x){std::swap(dst[4*x],dst[4*x+2]);dst[4*x+3]=255;}
                }
                D3D12_RANGE written{};shot.memory->Unmap(0,&written);
                if(SUCCEEDED(factory->CreateStream(&stream))&&SUCCEEDED(stream->InitializeFromFilename(name,GENERIC_WRITE))&&
                   SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder))&&
                   SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache))&&
                   SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr))&&SUCCEEDED(frame->Initialize(nullptr))&&
                   SUCCEEDED(frame->SetSize(p.Width,p.Height))&&SUCCEEDED(frame->SetPixelFormat(&bgra))&&
                   IsEqualGUID(bgra,GUID_WICPixelFormat32bppBGRA)&&
                   SUCCEEDED(frame->WritePixels(p.Height,p.Width*4,UINT(rgba8.size()),rgba8.data()))&&
                   SUCCEEDED(frame->Commit())&&SUCCEEDED(encoder->Commit()))
                    std::printf("[CrownShot] saved %ls\n",name);
                else std::printf("[CrownShot] PNG encode failed %ls\n",name);
            }
            UnregisterGpuResource(shot.memory.Get());
        }
        samples.clear();next=0;factory.Reset();
        if(SUCCEEDED(init))CoUninitialize();
    }
} benchCapture;
