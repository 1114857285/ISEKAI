#pragma once
#include <d3d12.h>

// Authoring build only. Reads the final title backbuffer, never the desktop,
// another application's audio, or the developer overlay. Present is required.
namespace isekai::dawn {
class Film {
    HANDLE channel=INVALID_HANDLE_VALUE;
    ComPtr<ID3D12Resource> readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 length=0;
    UINT w=0,h=0;
public:
    static constexpr unsigned rate=30;
    unsigned index=0,start=0,total=0;
    Film()=default;
    Film(const Film&)=delete;
    ~Film(){if(channel!=INVALID_HANDLE_VALUE)CloseHandle(channel);}
    void open(UINT width, UINT height){
        w=width;h=height;
        wchar_t id[64]{};
        auto n=GetEnvironmentVariableW(L"GY31_CAPTURE_ID",id,DWORD(std::size(id)));
        requireToken(id,n);
        std::wstring pipe=L"\\\\.\\pipe\\Tabi"+std::wstring(id);
        start=setting(L"GY31_CAPTURE_FIRST",2699);
        total=setting(L"GY31_CAPTURE_COUNT",2700);
        if(!total||start+total>2700)throw std::runtime_error("Invalid take interval");
        if(w!=setting(L"GY31_CAPTURE_W",8192)||h!=setting(L"GY31_CAPTURE_H",8192))
            throw std::runtime_error("Need full physical client");
        channel=CreateNamedPipeW(pipe.c_str(),PIPE_ACCESS_OUTBOUND|FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,4u<<20,0,4000,nullptr);
        if(channel==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open the capture stream");
    }
    void connect(){
        if(!ConnectNamedPipe(channel,nullptr)&&GetLastError()!=ERROR_PIPE_CONNECTED)
            throw std::runtime_error("Cannot connect the capture stream");
    }
    void copy(ID3D12Device* device, ID3D12GraphicsCommandList* commands, ID3D12Resource* image) {
        auto surface=image->GetDesc();
        if(w!=surface.Width||h!=surface.Height||surface.Format!=DXGI_FORMAT_R8G8B8A8_UNORM)
            throw std::runtime_error("Size changed during recording");
        if(!readback){
            device->GetCopyableFootprints(&surface,0,1,0,&footprint,nullptr,nullptr,&length);
            D3D12_HEAP_PROPERTIES props{};
            props.Type=D3D12_HEAP_TYPE_READBACK;
            props.CreationNodeMask=props.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width=length;
            desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;
            desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            check(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)),"Capture staging");
        }
        D3D12_TEXTURE_COPY_LOCATION to{},from{};
        to.pResource=readback.Get();
        to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint=footprint;
        from.pResource=image;
        commands->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    }
    void send() {
        D3D12_RANGE range{0,SIZE_T(length)};
        void* p=nullptr;
        check(readback->Map(0,&range,&p),"Frame map");
        auto row=static_cast<BYTE*>(p)+footprint.Offset;
        const auto stride=footprint.Footprint.RowPitch;
        bool ok=true;
        for(UINT y=0;y<h&&ok;){
            UINT lines=stride==4*w?h:1;
            DWORD bytes=w*4*lines;
            while(bytes){
                DWORD written{};
                if(!WriteFile(channel,row,bytes,&written,nullptr)||!written){ok=false;break;}
                row+=written;bytes-=written;
            }
            row+=stride-4*w;y+=lines;
        }
        D3D12_RANGE none{};
        readback->Unmap(0,&none);
        if(!ok)throw std::runtime_error("Encoder stopped accepting frames");
        ++index;
        if(index==total)FlushFileBuffers(channel);
    }
private:
    static void requireToken(const wchar_t* token,DWORD n){
        if(n!=32||wcsspn(token,L"0123456789abcdef")!=32)throw std::runtime_error("Invalid take ID");
    }
    static UINT setting(const wchar_t* name,UINT maxValue){
        wchar_t value[24]{};
        auto n=GetEnvironmentVariableW(name,value,DWORD(std::size(value)));
        if(!n||n>=6||wcsspn(value,L"0123456789")!=n)throw std::runtime_error("Missing take parameter");
        auto v=wcstoul(value,nullptr,10);
        if(v>maxValue)throw std::runtime_error("Invalid take parameter");
        return v;
    }
};
} // namespace isekai::dawn
