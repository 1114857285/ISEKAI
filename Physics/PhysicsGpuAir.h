#pragma once
// AI_NAV_PHYSICS_AIR. The air near whatever burns, boils, freezes or blows, on
// the GPU (Res/physics_air.hlsl): 128 x 72 x 128 cells in one window that goes
// where the heat is and sleeps when there is none. It is told what the ground
// and burning things give off (Add), the streams that leave a hand (Blow) and
// where stone is (Walls); it tells how warm it is anywhere (Kelvin), some three
// frames old, and how much gas went off (Burnt).
//
// Nothing waits for the GPU: the CPU acts on what was last read.
#include <cstdint>
#include <d3d12.h>
#include <functional>
#include <vector>
#include <wrl/client.h>

struct RenderFrameContext;
struct D3D12PhaseTrace;

namespace Phys {
class GpuAir {
public:
    static constexpr unsigned kX=128,kY=72,kZ=128,kPool=4;
    struct Source {float x,y,z,spread;float gas,vapour,steam,soot,heat;};          // m^3 each; MJ
    struct Stream {float x,y,z,radius;float wx,wy,wz,reach;float push,kelvin,vapour,lift;float bottom,top,pad[2];};
    struct Burn {float energy,x,y,z;};                                              // MJ
    ~GpuAir(){Release();}
    bool Init();
    void Release();
    void Clear();
    bool Ready() const {return root_!=nullptr;}
    bool Live() const {return live_;}
    // Where the window should be: `x`, `z` in the middle, `floor` near its
    // foot. A larger hand gets larger cells (when the window opens).
    void Centre(float x,float floor,float z,float cell=.6f);
    void Add(const Source& s){sources_.push_back(s);}
    void Blow(const Stream* first,unsigned count){streams_.assign(first,first+(count<8?count:8));}
    // Is there stone, soil or water at a point? Asked for a sixteenth of the
    // window per step, from several threads.
    // column(x, z, y0, dy, out): 255 for each of the kY heights that is taken.
    void Walls(std::function<void(float,float,float,float,std::uint8_t*)> column){walls_=std::move(column);}
    // AI_NAV_PHYSICS_AIR_COLD. How much colder than the weather the ground, the
    // water or the ice there is (K, below zero; 0: it is not). The air that lies
    // on it cools down to that, sinks, and what water it held shows as mist.
    // Asked together with Walls. Keep: there is some of it, stay awake.
    void Chill(std::function<float(float,float)> below){chill_=std::move(below);}
    void Keep(){kept_=true;}
    void Step(ID3D12GraphicsCommandList*,float dt,const float sun[3],D3D12PhaseTrace* =nullptr);
    float Kelvin(float x,float y,float z) const;                                     // over the weather
    void Wind(float x,float y,float z,float out[3]) const;
    // Columns under air that is hotter than `kelvin`.
    template<class F> void Hot(float kelvin,F f) const {
        if(!live_||pool_.empty())return;
        const float side=cell_*kPool;
        for(unsigned k=0;k<kZ/kPool;++k)for(unsigned i=0;i<kX/kPool;++i){
            float most=0;
            for(unsigned j=0;j<8;++j)most=most>Warmth(i,j,k)?most:Warmth(i,j,k);
            if(most>kelvin)f(seen_[0]+side*(i+.5f),seen_[2]+side*(k+.5f));
        }
    }
    // The hottest places, for lights: x, y, z, how much of the block glows.
    unsigned Glow(float* out,unsigned most) const;
    bool Burnt(Burn& out);
    // AI_NAV_PHYSICS_AIR_HAZE. Hot air bends light: how far each pixel of the scene is
    // displaced, added to `to` (shares of the picture; distance times weight; weight).
    // Weather that is hotter in a circle than around it is air too, though not in the
    // window: x, z, how wide, K over the rest, the ground there. `depth` is readable.
    struct Season {float x=0,z=0,radius=0,kelvin=0,ground=0;};
    bool Hazy(const Season&) const;
    bool Haze(const RenderFrameContext& ctx,ID3D12Resource* depth,D3D12_CPU_DESCRIPTOR_HANDLE to,unsigned toW,unsigned toH,
              unsigned width,unsigned height,const Season&,float clock);
    // Over the scene, whose depth is `depth` (in its write state).
    bool Draw(const RenderFrameContext& ctx,ID3D12Resource* depth,unsigned width,unsigned height,const float sun[3],float clock,D3D12PhaseTrace* =nullptr);
private:
    using Resource=Microsoft::WRL::ComPtr<ID3D12Resource>;
    enum Texture:unsigned {Speed,Mix=2,Spin=4,Solid,Press,Swell=8,Div,Shade,Most,Noise,TextureCount};
    enum Kernel:unsigned {KOpen,KAdvect,KFeed,KDiverge,KRelax,KProject,KCurl,KPool,KShade,KGrain,KernelCount};
    struct Constants {
        float origin[3],dx;int shift[3];float dt;unsigned n[3],sources;unsigned streams;float clock;unsigned flags,sweep;float sun[4];
    };
    static_assert(sizeof(Constants)==80);
    static constexpr unsigned kCells=(kX/kPool)*(kY/kPool)*(kZ/kPool),kReport=16+8*kCells,kFrames=3;
    static constexpr unsigned kHeap=2*TextureCount+4*8;
    float Warmth(unsigned i,unsigned j,unsigned k) const {return ((pool_[2*(i+kX/kPool*(j+kY/kPool*k))+1]>>16&2047u)-64.f)*2.f;}
    void Collect();
    void Turn(ID3D12GraphicsCommandList*,unsigned texture,D3D12_RESOURCE_STATES to);
    void Table(ID3D12GraphicsCommandList*,unsigned root,unsigned texture,bool write);
    void FillWalls(ID3D12GraphicsCommandList*);
    bool Targets(unsigned w,unsigned h);
    void Grain(ID3D12GraphicsCommandList*);
    bool Aim(const RenderFrameContext&,ID3D12Resource* depth,unsigned width,unsigned height,const float sun[3],float clock,const Season&);
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_,view_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[KernelCount],march_,lay_,haze_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_,rtv_;
    Resource texture_[TextureCount],report_,wallBytes_,half_[2];
    D3D12_RESOURCE_STATES state_[TextureCount]{};
    unsigned step_=0,halfW_=0,halfH_=0;
    struct Back {Resource buffer;const unsigned* mapped=nullptr;std::uint64_t serial=0;unsigned slot=0;float origin[3]{};float cell=0;};
    Back back_[kFrames];
    std::vector<unsigned> pool_;
    std::vector<Burn> burnt_;
    std::vector<Source> sources_;
    std::vector<Stream> streams_;
    std::function<void(float,float,float,float,std::uint8_t*)> walls_;
    std::vector<std::uint8_t> stone_;
    std::function<float(float,float)> chill_;
    std::vector<float> cold_;                    // for each column of the window: K, the lowest free cell
    bool kept_=false;
    float origin_[3]{},seen_[3]{},want_[3]{},cell_=.6f,asked_=.6f,idle_=0,clock_=0;
    int shift_[3]{};
    unsigned at_=0,air_=0,press_=0,serial_=0,slice_=0,filled_=0;
    bool live_=false,begin_=true,grained_=false;
};
} // namespace Phys
