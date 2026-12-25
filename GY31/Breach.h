#pragma once
#include "SetFormat.h"
#include "Direction.h"
#include "Reel.h"

namespace isekai::dawn {
// The visual cache lives in the city mesh. All transforms are absolute, so
// seeking, replaying and shadow rendering see exactly the same broken wall.
struct Breach {
    unsigned panel=0,arm=0,rock=0;
    struct Brick {
        V3 center,spin;float variation,side;bool edge;
        std::array<V3,8> local;
    };
    std::vector<Brick> bricks;
    void build(Geometry& geo,const SetHeader& h){
        panel=h.westPanel;arm=h.throwArm;rock=h.moving;
        constexpr int nx=5,ny=8,nz=3;
        reel::require(panel<rock&&arm<rock&&rock+1+nx*ny*nz<=MaxFixtures,"Bad breach set");
        // Recover the actual curtain material, not an assumed atlas slot.
        float paint=-1;
        for(auto& v:geo.vertices)if(v.extra.x==16+2.f*panel&&v.pos.y<5.6f){
            paint=v.extra.y;break;
        }
        reel::require(paint>=0,"Missing curtain material");
        Seed random{4046};
        auto triangle=[&](V3 a,V3 b,V3 c,V3 center,V4 color,unsigned index,float layer){
            auto n=unit(cross(b-a,c-a));
            if(dot(n,a-center)<0)n=n*(-1);
            for(auto p:{a,b,c}){
                V2 uv{(fabsf(n.x)>.7f?p.z:p.x)/6,(fabsf(n.y)>.7f?p.z:p.y-2.4f)/6};
                geo.indices.push_back(Index(geo.vertices.size()));
                geo.vertices.push_back({p-center,n,uv,color,{16+2.f*index,layer,.9f,0}});
            }
        };
        // Shared, staggered corners form closed pieces, with actual internal
        // faces. World-projected UVs match the six-metre repeat on the GLB.
        V3 nodes[nz+1][ny+1][nx+1];
        for(int z=0;z<=nz;++z)for(int y=0;y<=ny;++y)for(int x=0;x<=nx;++x){
            nodes[z][y][x]={
                -11.2f+x*(3.8f/nx)+(x&&x<nx?random(-.15f,.15f)+((y&1)?.11f:-.11f):0),
                2.4f+y*(6.f/ny)+(y&&y<ny?random(-.18f,.18f):0),
                -2.85f+z*(3.7f/nz)+(z&&z<nz?random(-.26f,.26f):0)};
        }
        // Use the same diagonal on both sides of each partition.
        constexpr int faces[][4]={{0,1,3,2},{4,5,7,6},{0,1,5,4},{2,3,7,6},{0,2,6,4},{1,3,7,5}};
        for(int z=0;z<nz;++z)for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){
            V3 corner[8],c{};
            for(int i=0;i<8;++i){
                corner[i]=nodes[z+(i>>2)][y+((i>>1)&1)][x+(i&1)];
                c=c+corner[i]*.125f;
            }
            auto index=rock+1+unsigned(bricks.size());
            float bias=x<2?-1.f:x>2?1.f:random()>.5f?1.f:-1.f;
            bool edge=(x==0||x==nx-1)&&(y==0||y<3+int(random()*5));
            bricks.push_back({c,unit({random(-1,1),random(-1,1),random(-1,1)}),random(),bias,edge,{}});
            for(int i=0;i<8;i++)bricks.back().local[i]=corner[i]-c;
            for(auto& f:faces){
                float tint=random(.69f,.96f);
                V4 dye{tint,tint,tint,1};
                if((f[0]==0&&f[2]==3&&z==0)||(f[0]==4&&z==nz-1))dye={1,1,1,1};
                triangle(corner[f[0]],corner[f[1]],corner[f[2]],c,dye,index,paint);
                triangle(corner[f[0]],corner[f[2]],corner[f[3]],c,dye,index,paint);
            }
        }
        // A faceted, solid silhouette in the middle of the luminous wake.
        auto stonePoint=[](int i,int j){
            float phi=XM_2PI*i/11+(j&1)*.23f,lat=XM_PI*(j/7.f-.5f);
            return V3{cosf(phi)*cosf(lat),sinf(lat),sinf(phi)*cosf(lat)}*.39f;
        };
        for(int j=0;j<7;++j)for(int i=0;i<11;++i){
            float tint=random(.09f,.26f);
            V4 dye{tint*1.12f,tint,tint*.92f,1};
            auto a=stonePoint(i,j),b=stonePoint(i+1,j);
            auto c=stonePoint(i+1,j+1),d=stonePoint(i,j+1);
            if(j)triangle(a,b,c,{},dye,rock,-2);
            if(j<6)triangle(a,c,d,{},dye,rock,-2);
        }
    }
    void animate(Frame& frame)const{
        auto& slots=frame.fixtures;
        auto place=[&](unsigned object,XMMATRIX orientation,V3 where){
            XMStoreFloat4x4(&slots[object],orientation*XMMatrixTranslationFromVector(point(where)));
        };
        float age=frame.contact.w;
        // The panel's two raw keys are a whole second apart. Keep the last
        // solid pose until the recorded contact instead of rounding down.
        if(age<0)place(panel,XMMatrixIdentity(),{0,2.4f,-2.85f});
        else slots[panel]={};
        float release=frame.stone.w;
        slots[rock]={};
        if(release>=-1.05f&&release<.68f){
            // Fill the sub-second gap between set keys at the filmed launch.
            auto& mount=slots[arm];
            V3 base{mount._41,mount._42,mount._43};
            float yaw=atan2f(-mount._13,mount._11);
            float pitch=1.55f*gate(-.38f,.032f,release)*(1-gate(.07f,.62f,release));
            place(arm,XMMatrixRotationX(pitch)*XMMatrixRotationY(yaw),base);
            if(release<0){
                auto socket=position(XMVector3TransformCoord(point({0,.5f,-1.14f}),XMLoadFloat4x4(&mount)));
                auto p=socket+(xyz(frame.stone)-socket)*gate(-.072f,0,release);
                frame.stone=vec(p,release);
            }
        }
        if(age<0&&release>=-1.05f)
            place(rock,XMMatrixRotationRollPitchYaw(8*release,3*release,0),xyz(frame.stone));
        if(age>=0&&age<.68f)
            frame.fires.back()=vec(xyz(frame.contact)+V3{0,0,-1.06f},3.7f*expf(-8*age));
        else if(release>-.7f&&age<0)
            frame.fires.back()=vec(xyz(frame.stone),.095f*gate(-.7f,-.15f,release));
        for(size_t j=0;j<bricks.size();++j){
            auto& chip=bricks[j];
            unsigned slot=rock+1+unsigned(j);
            if(age<0){slots[slot]={};continue;}
            V3 c=chip.center;
            float k=chip.variation;
            V3 radial=c-xyz(frame.contact);
            float radius=sqrtf(dot(radial,radial));
            float t=std::max(0.f,age-.058f*radius-.078f*k);
            float weight=std::max(0.f,1-radius*.19f);
            V3 axis=chip.spin;
            if(chip.edge){
                float dislodge=gate(0,.34f,t);
                c.y-=dislodge*(c.y<3?.015f:.12f*k);
                c.x+=dislodge*chip.side*.21f*k;
                place(slot,XMMatrixRotationAxis(point(axis),dislodge*k*.24f),c);
                continue;
            }
            // Short ballistic interval, then settle once; no sliding rubble.
            const float floor=2.37f+.37f*k;
            float lift=1.7f*k+weight*3.f;
            float fall=(lift+sqrtf(lift*lift+25.f*(c.y-floor)))/12.5f;
            float phase=sat(t/fall),clock=fall*phase;
            float sign=c.z<-1.4f?-1.f:1.f;
            c.y+=clock*(lift-6.25f*clock);
            c.z+=sign*(.84f+2.42f*k+weight)*phase;
            c.x+=chip.side*(.61f+1.54f*k)*phase;
            float bounce=sat((t-fall)/.27f);
            float shrink=1-(.32f+.38f*k)*gate(.42f,1,phase);
            auto motion=XMMatrixScaling(shrink,shrink,shrink)*
                XMMatrixRotationAxis(point(axis),(2.3f+5.4f*k)*(clock+.085f*bounce));
            if(phase>.62f){
                float low=0;
                for(auto v:chip.local)low=std::min(low,XMVectorGetY(XMVector3TransformNormal(point(v),motion)));
                c.y+=gate(.62f,1,phase)*(2.39f-low-floor)+.18f*k*sinf(XM_PI*bounce);
            }
            place(slot,motion,c);
        }
    }
};
} // namespace isekai::dawn
