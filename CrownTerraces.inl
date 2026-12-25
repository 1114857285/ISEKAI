// AI_NAV_CROWN_CLIFF_STREETS. Survey each ledge before grading anything.
// A street bends in plan and section. Plots share the same arcade but the
// houses, rotundas and turns in the path occupy different offsets.
#include "CrownCorniche.inl"
U rows=0,terraced=0;
bool Quarter(float x,float z,float w,int profile){
    auto& ground=p.terrain;
    const bool prominent=z<-473&&std::abs(x)<560;
    const float d=profile==2?23.f:20.f;
    const float run=d+20.f;
    const auto boundary=Plot(x,z-3,w+6,run+15);
    if(!Lot(boundary,false))return false;
    const float l=ground.Sample(x-.41f*w,z+6),r=ground.Sample(x+.41f*w,z+6);
    const float m=ground.Sample(x,z+6);
    if(std::abs(l-r)>57||std::abs(m-(l+r)*.5f)>26)return false;
    const float rim=z-.5f*run;
    const float toe=std::min({ground.Sample(x-w*.32f,rim),ground.Sample(x,rim),ground.Sample(x+w*.32f,rim)});
    if(m-toe<2.5f||m-toe>76)return false;
    Lot(boundary,true);
    const auto site=p.SiteAt(Use::Span,{x,toe,rim},Gilding::Residence);
    const U seed=Fracture::Hash(rng+731*rows);
    const auto houses=homes;
    const int vaults=std::clamp(int(std::round(w/(16.4f+4.75f*Pick(seed)))),3,9);
    const int mainBay=std::clamp(int(vaults*Pick(seed+26)),0,vaults-1);
    const bool palace=prominent||Pick(seed+27)>.52f;
    const float swing=2.4f+5.6f*Pick(seed+31);
    const float curve=Pick(seed+13)*.61f+.187f;
    const float grade=std::clamp((r-l)/(vaults-1),-3.11f,3.11f);
    float edge=x-.5f*w;
    float lastY=m,lastZ=rim;
    for(int k=0;k<vaults;++k){
        float at=x+w*((k+1.f)/vaults-.5f);
        if(k!=vaults-1)at+=w/vaults*.228f*(2*Pick(seed+89+713*k)-1.f);
        const float u=.5f*(at+edge);
        const float f=(u-x)/w+.5f;
        const float drift=std::min(1.f,2.31f*std::abs(f-curve));
        const float retreat=swing*(drift*drift-.62f)+1.4f*(Pick(seed+62*k)-.5f);
        const float az=rim+retreat+6;
        const float zHome=z+6+retreat*.83f;
        // Dwellings may share an elevation in pairs. Break the grade at
        // landings and connect the steps along the street, not up a cliff.
        const float axis=m+grade*(k-(vaults-1)*.5f)+1.13f;
        const float proposed=axis*.62f+.38f*ground.Sample(u,zHome);
        const float surveyed=k?std::clamp(proposed,lastY-2.89f,lastY+2.89f):proposed;
        const float y=std::round(surveyed/1.39f)*1.39f;
        const float diff=std::abs(lastY-y);
        const float flight=k&&diff>.19f?std::min(5.35f,1.67f*diff):0.f;
        const float L=edge+flight;
        const float W=at-L;
        const float centre=.5f*(L+at);
        Basin::Pad(p,centre,zHome,W+.66f,d+6.4f,y,5.4f);
        const float floor=std::min(y-3.f,ground.Sample(u,az-2.5f)-2.7f);
        const float h=y-floor-1.65f;
        const float walk=az-6.f;
        const float back=zHome-d*.5f+2.7f;
        const float start=k?std::max(lastZ,walk)+.65f:walk;
        U cap=Block(p,site,{centre,y-1.65f,(walk+back)*.5f},W,1.65f,back-walk,limestone,3.46f);
        if(flight){
            const bool uphill=y>lastY;
            const int count=std::max(3,int(std::round(diff/.373f)));
            for(int j=0;j<count;++j){
                const float progress=(j+.5f)/count;
                const float xx=edge+flight*progress;
                const float top=std::min(y,lastY)+diff*((uphill?j+1:count-j)/float(count));
                const float length=std::max(5.3f,back-start);
                const float bottom=std::min(ground.Sample(xx,start+.25f*length)-.68f,std::min(y,lastY)-1.43f);
                U tread=Block(p,site,{xx,bottom,start+length*.5f},flight/count,top-bottom,length,plaster,3.f);
                p.Trim(tread,{xx,top-.095f,start+length*.5f},{flight/count+.01f,.19f,length+.29f},electrum);
                p.Trim(tread,{xx,top+.36f,start+.19f},{flight/count+.02f,.78f,.58f},gold);
            }
            ++links;
        }
        for(float s:{-1.f,1.f}){
            const float a=centre+.5f*s*(W-1.84f);
            const float base=std::min(floor,ground.Sample(a,az-3.6f)-1.2f);
            const float rise=y-base-1.65f;
            U pier=Block(p,site,{a,base,az-2.53f},1.84f,rise,5.54f,plaster,3.59f);
            p.Trim(pier,{a,base+.48f*rise,az-5.34f},{1.09f,rise*.96f,.84f},blue);
            p.Trim(pier,{a,base+.53f*rise,az-5.82f},{.39f,rise*.89f,.33f},electrum);
            p.Trim(pier,{a,y-2.27f,az-3.32f},{1.72f,1.57f,6.f},limestone);
            if(h>3.6f){
                const float riseArch=std::min(W*.294f,h*.6f);
                const float half=.5f*(W-1.47f);
                for(int j=0;j<3;++j){
                    const float a0=1.57f*j/3.f,a1=1.57f*(j+1)/3.f;
                    const float dx=half*(std::sin(a1)-std::sin(a0));
                    const float dy=riseArch*(std::cos(a0)-std::cos(a1));
                    const float b=.5f*half*(std::sin(a0)+std::sin(a1));
                    const float crownY=y-1.89f-riseArch*(1.f-.5f*(std::cos(a0)+std::cos(a1)));
                    p.Trim(pier,{centre+s*b,crownY,az-3.04f},{std::hypot(dx,dy)+.07f,1.01f,4.89f},
                           limestone,{0,0,-s*std::atan2(dy,dx)});
                }
            }
        }
        p.Trim(cap,{centre,y-.79f,az-6.18f},{W,1.16f,.69f},brass);
        p.Trim(cap,{centre,y-.35f,az-6.56f},{W,.61f,.81f},electrum);
        const bool belvedere=W>=11.2f&&(k==mainBay||(prominent&&vaults>4&&std::abs(k-mainBay)>=3&&(k==0||k==vaults-1)));
        if(!belvedere){
            p.Trim(cap,{centre,y+1.09f,az-5.57f},{W,.46f,.65f},gold);
            int count=std::max(5,int(W*.68f));
            for(int j=0;j<count;++j){
                const float a=centre+W*((j+.5f)/count-.5f);
                p.Trim(cap,{a,y+.57f,az-5.61f},{.49f,1.22f,.53f},limestone);
            }
        }
        if((k==0||k==vaults-1)&&h>4.f){
            U id=Block(p,site,{centre,floor,az+2.82f},W,h,2.5f,limestone,3.55f);
            p.Trim(id,{centre,floor+h*.55f,az+1.45f},{W*.641f,h*.62f,.52f},blue);
        }
        const float radius=std::clamp(W*.408f,4.1f,10.3f);
        if(belvedere){
            const auto mark=Plot(centre,walk-radius*.94f,2.24f*radius,1.94f*radius);
            Belvedere(site,centre,y,walk,radius,seed+3173*k,k==mainBay&&palace);
            Lot(mark,true);
        }else if(Pick(seed+k+264)>.23f){
            Ivy(cap,{centre+W*(Pick(seed+k+4)-.5f)*.52f,y+.98f,walk-.21f},.59f*W,
                std::clamp(h*.45f,1.5f,7.5f),seed+1241*k);
        }
        // Inner courts are wider at the junctions. An open gap with a
        // cypress marks a way out to the next shelf.
        if(W>=10.64f&&(vaults<5||k==mainBay||Pick(seed+19+k*7)>.126f)){
            const float depth=std::clamp(d-1.f-6.1f*Pick(seed+156*k),12.f,21.f);
            const float sideRoom=std::max(0.f,W-14.5f);
            const float widthHome=std::min(25.5f,W-2.73f-std::min(4.9f,sideRoom*Pick(seed+k)));
            const float a=centre+(W-2.64f-widthHome)*(Pick(seed+5*k)-.5f);
            const float b=zHome-(d-depth)*.39f+Pick(seed+103*k);
            Pick01();
            Dwelling(p,{a,y,b},widthHome,depth,0,rng,x<0);
            Pave(a,b,widthHome+4.42f,depth+4.1f,.989f);
            ++homes;
        }else if(W>4.f){
            Gardens::Tree(p,{centre,y,zHome},9+Pick(seed+23)*8.5f,seed+311*k,true);
        }
        Pave(centre,az+.5f,W,11.52f);
        // Buttress the exposed end of the lower landing with an actual
        // return to the hillside. Keep the uphill end free at every turn.
        if(k==0||k==vaults-1){
            const float end=centre+(k?1.f:-1.f)*(W*.5f-1.49f);
            const float foot=ground.Sample(end,walk-6.23f);
            const float drop=y-foot;
            if(!belvedere&&drop>2.35f&&drop<18.f){
                const int count=std::clamp(int(std::ceil(drop/.42f)),5,35);
                const float depth=std::min(.704f*count,12.f);
                const float fall=y-ground.Sample(end,walk-depth);
                if(fall>0&&fall<18.f){
                    for(int j=0;j<count;++j){
                        const float t=(j+.5f)/count;
                        float zStep=walk-depth*t;
                        float top=y-fall*t;
                        const float lo=std::min(top-.55f,ground.Sample(end,zStep)-.62f);
                        U id=Block(p,site,{end,lo,zStep},3.15f,top-lo,depth/count,limestone,2.44f);
                        p.Trim(id,{end,top-.09f,zStep-.5f*depth/count},{3.23f,.185f,.146f},gold);
                    }
                    ++links;
                }
            }
        }
        edge=at;lastZ=walk;lastY=y;
    }
    ++rows;terraced+=homes-houses;
    return true;
}
void CliffStreets(){
    // Continuous rising fronts around the west academy, then the east courts.
    for(auto seed:std::array<V,19>{{
        {-292,139,-717},{-339,104,-661},{-286,112,-598},{-280,108,-539},
        {-136,128,-511},{-504,131,-480},{-493,115,-412},{-626,90,-302},
        {338,128,-698},{353,97,-622},{121,99,-530},{284,131,-493},
        {307,115,-421},{-702,127,-43},{-664,95,251},{-506,156,328},
        {482,104,292},{272,108,133},{110,93,74}}}){
        Quarter(seed.x,seed.z,seed.y,1);
    }
    for(int k=0;k<938&&rows<98;++k){
        float a=Pick01(),z=-705+1462*Pick01();
        float x=(a<.5f?-1.f:1.f)*(99+643*Pick01());
        if(std::abs(x)>579&&std::abs(z)>497)continue;
        if(std::abs(z+230)<63)continue;
        Quarter(x,z,56+66*Pick01(),int(Pick01()*2.99f));
    }
    std::printf("[StreetWorks] rows=%u shared=%u belvedere=%u covered=%u stairs=%u\n",rows,terraced,terraces,loggias,links);
}
