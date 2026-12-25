// AI_NAV_CROWN_SEEPAGE. Included inside CrownCity by CrownMatter.cpp, after
// CrownSoil.inl. The rules are in Physics/PhysicsSeepage.h. This file applies
// them to the live ground: water soaks into a bank, the wet soil turns to mud
// and runs down (Soil::Relax), a few clods ride on it, the current takes them
// away, and what comes off makes the flood muddy.
//
// Off unless a map asks for it (Seepage) and only on columns that its author
// marked (Layer::breaches). Nothing else in the world is looked at.
namespace {
constexpr float lumpSpacing=.86f;   // no lump is wider
}
Phys::Seepage::Trade& Soil::Give(U cell,bool second){
    const auto [at,fresh]=tradeAt.try_emplace(second?~cell:cell,U(trades.size()));
    if(fresh)trades.push_back({second?-1.f-float(cell):float(cell),0,0,-1.f});
    return trades[at->second];
}
void Soil::Mud(U cell,double volume,bool wide){
    if(volume<=0)return;
    drifted+=volume;
    const float metres=float(volume/(double(pitch)*pitch));
    if(!wide){Give(cell).silt+=metres;return;}
    // A slide stirs up more water than the 3 m column that it falls into.
    static constexpr float part[5]={.0625f,.25f,.375f,.25f,.0625f};
    for(int b=0;b<5;++b)for(int a=0;a<5;++a)Give(U(int(cell)+a-2+(b-2)*int(nx))).silt+=metres*part[a]*part[b];
}
void Soil::Seepage(bool on){
    seep.Clear();lumps.clear();trades.clear();tradeAt.clear();
    cracked.clear();churn.clear();due.clear();tone.clear();slip.clear();shove.clear();mire.clear();
    // Wipe what the previous run left on the ground.
    constexpr U side=Phys::Seepage::kWindow,all=side*side;
    for(U k=0;k<U(looks.size());++k)if(looks[k])
        Give(soakX+k%side+nx*(soakZ+(k%all)/side),k>=all).look=0;
    looks.clear();
    tumbleMs=surgeMs=0;
    surge.Clear();load.clear();shown.clear();fresh.clear();borne.clear();laden.clear();skin.clear();
    if(banks.empty())return;
    U x1=0,z1=0;soakX=soakZ=~0u;
    for(U i:banks){
        soakX=std::min(soakX,i%nx);soakZ=std::min(soakZ,i/nx);
        x1=std::max(x1,i%nx);z1=std::max(z1,i/nx);
    }
    // A margin for the mud that runs out over the ground beside them.
    const U spareX=x1-soakX<side?(side-1-(x1-soakX))/2:1,spareZ=z1-soakZ<side?(side-1-(z1-soakZ))/2:1;
    soakX-=std::min(soakX,spareX);soakZ-=std::min(soakZ,spareZ);
    if(!on)return;
    if(x1-soakX>=Phys::Seepage::kWindow||z1-soakZ>=Phys::Seepage::kWindow)
        std::printf("[Seep] banks span %ux%u columns: only the first %u show it\n",x1-soakX+1,z1-soakZ+1,Phys::Seepage::kWindow);
    // The ground a bank was built on: the lowest of its feet.
    const int row=int(nx),beside[4]={-1,1,-row,row};
    for(U i:banks){
        double base=Level(i);
        for(int s:beside){
            U j=i;
            for(int n=0;n<24&&Standing(j);++n)j=U(int(j)+s);
            if(!Standing(j))base=std::min(base,Level(j));
        }
        if(Level(i)-base<.3)continue;
        Phys::Seepage::Cell c;
        c.id=i;c.base=float(base);c.kind=MaterialAt(i);
        // Banks are built in reaches: one lets much more through than the
        // next, and within each no two columns are alike.
        const float reach=.5f+.5f*std::sin(6.2831853f*(float(i%nx)*pitch/27.f+float(i/nx)*pitch/41.f+ScatterUnit(77u+U(c.kind))));
        c.grain=(.15f+1.65f*reach*reach)*(.6f+.9f*ScatterUnit(31u*i+5u));
        seep.cells.push_back(c);
    }
    seep.Link(nx,pitch);
    looks.assign(2*all,0);churn.assign(all,0.f);due.assign(all,0.f);tone.assign(all,{});slip.assign(all,{});shove.assign(all,{});
    mire.assign(heights.size(),0);
    load.assign(heights.size(),0.f);shown=fresh=load;borne.assign(heights.size(),0);
    std::printf("[Seep] columns=%zu window=%u,%u\n",seep.cells.size(),soakX,soakZ);
}
void Soil::Soak(float step,const Phys::WaterLoad::Grid& water){
    namespace S=Phys::Seepage;
    const auto level=[&](U i){return Level(i)-load[i];};
    const auto depth=[&](U i){return water.At(int(i%nx),int(i/nx)).depth;};
    seep.Step(step,level,depth,[&](U i,float metres){
        auto& t=Give(i);
        t.water+=metres*S::kExchange;
        if(metres>0)t.silt+=metres*S::kExchange*.05f; // it never runs clear
    });
    if(ticks%3)return;
    std::vector<S::Fall> falls;
    seep.Judge(3*step,level,depth,falls);
    for(const auto& f:falls){
        const U i=f.cell;
        const V way{float(f.wayX),0,float(f.wayZ)};
        const auto at=std::lower_bound(banks.begin(),banks.end(),i);
        if(at==banks.end()||*at!=i)continue;
        auto& cut=undercut[size_t(at-banks.begin())];
        const double hard=std::max(double(bedrock[i]),double(floorLevel));
        const double stands=Level(i)-load[i],floor=std::max(stands-double(f.metres),hard);
        if(stands-floor<.05||cut<0)continue;
        breached+=(stands-floor)*pitch*pitch;slid[U(MaterialAt(i))]+=(stands-floor)*pitch*pitch;
        cut=0;
        Launch(i,floor,way,f.wait,f.head);
        report=true;
    }
    if(ticks%30==0)
        std::printf("[Seep] t=%.1f held=%.0f soaked=%.0f seeped=%.0f safety=%.2f,%.2f lumps=%zu mud=%.0f tumble=%.3f ms parcels=%zu speed=%.1f,%.1f surge=%.3f ms\n",
            ticks/30.,seep.held,seep.soaked,seep.seeped,seep.least[0],seep.least[1],lumps.size(),drifted,tumbleMs,surge.parcels.size(),surge.mean/float(std::max<size_t>(1,surge.parcels.size())),surge.fastest,surgeMs);
}
// Mud that moves takes along whatever is drawn on it.
void Soil::Smear(U i,float x,float z,float stir){
    const U a=i%nx-soakX,b=i/nx-soakZ;
    constexpr U side=Phys::Seepage::kWindow;
    if(a>=side||b>=side)return;
    auto& s=shove[a+b*side];
    s.x+=x;s.z+=z;
    churn[a+b*side]=std::min(1.f,churn[a+b*side]+stir);
}
// The words of crown_soak.hlsli, and the list of patches that are drawn with
// the fine mesh.
void Soil::Show(float step){
    namespace S=Phys::Seepage;
    constexpr U side=S::kWindow,all=side*side;
    view.assign(2*all,0);cracked.clear();
    const auto part=[](float f,float most){return U(most*ClampSoil(f)+.5f);};
    for(const auto& c:seep.cells){
        const U x=c.id%nx-soakX,z=c.id/nx-soakZ;
        if(x>=side||z>=side)continue;
        const float tall=float(Level(c.id))-load[c.id]-c.base;
        const float wet=tall>.05f?c.water/tall:1.f;
        auto& look=tone[x+z*side];
        const auto ease=[&](float& f,float to,float most){f+=std::clamp(to-f,-most*step,most*step);};
        ease(look.x,tall<.3f&&c.gone?1.f:wet,.3f);
        ease(look.y,c.soft/S::kWashed,.3f);
        ease(look.z,c.flows||(c.gone&&!load[c.id])?0.f:c.crack,.9f);
        // It sags and swells a little before it lets go.
        auto& stir=churn[x+z*side];
        if(!c.flows)stir=std::max(stir,std::min(.3f*c.crack,stir+.4f*step));
        view[x+z*side]=part(look.x,63)|part(look.y,15)<<6|part(look.z,63)<<17;
    }
    // What the shader needs is the speed, not the way it has come: metres
    // that add up differ more and more between columns and tear the picture.
    for(U k=0;k<all;++k){
        auto& s=slip[k];auto& d=shove[k];
        const float keep=std::exp(-step/.22f),reach=std::sqrt(d.x*d.x+d.z*d.z)/step,cut=reach>2.2f?2.2f/reach:1.f;
        s.x=s.x*keep+d.x*cut/step*(1-keep);s.z=s.z*keep+d.z*cut/step*(1-keep);
        if(s.x*s.x+s.z*s.z<1.e-4f)s={};
        d={};
    }
    const auto even=[&](U k){
        const U x=k%side,z=k/side;
        V sum=slip[k]*2.f;
        if(x)sum=sum+slip[k-1];
        if(x+1<side)sum=sum+slip[k+1];
        if(z)sum=sum+slip[k-side];
        if(z+1<side)sum=sum+slip[k+side];
        return sum*(1.f/6.f);
    };
    for(U k=0;k<all;++k){
        const U i=soakX+k%side+nx*(soakZ+k/side);
        if(i>=mire.size())continue;
        const U brought=std::min(3u,U(mire[i]));
        if(brought&&!(view[k]&63u))view[k]|=63u|15u<<6;
        const V pace=even(k);
        if(pace.x||pace.z||brought)
            view[all+k]=U(int(std::lround(pace.x*256.f))+1024)|U(int(std::lround(pace.z*256.f))+1024)<<11|brought<<22;
        if(churn[k]<.004f)continue;
        churn[k]=std::max(0.f,churn[k]-.03f*step); // it settles, slowly
        view[k]|=part(churn[k],127)<<10;
        // Every face around a churned sample belongs to the fine mesh.
        for(int n=0;n<4;++n){
            const int a=int(i%nx)-(n&1),b=int(i/nx)-(n>>1);
            cracked.push_back(U(a&~1)|U(b&~1)<<16);
        }
    }
    for(U i:laden){
        // The tent of a column reaches over the four faces around it, and the
        // parcels reach a little beyond.
        const U x=i%nx,z=i/nx;
        if(x-soakX>=side||z-soakZ>=side)continue;
        auto& stir=churn[x-soakX+(z-soakZ)*side];
        stir=std::max(stir,std::min(.45f*ClampSoil(2.f*load[i]),stir+.18f*step));
        for(int b=-2;b<=1;++b)for(int a=-2;a<=1;++a)cracked.push_back(U((int(x)+a)&~1)|U((int(z)+b)&~1)<<16);
    }
    std::sort(cracked.begin(),cracked.end());
    cracked.erase(std::unique(cracked.begin(),cracked.end()),cracked.end());
    for(U key:cracked)for(U k=0;k<4;++k){
        const U x=(key&0xffffu)+(k&1)-soakX,z=(key>>16)+(k>>1)-soakZ;
        if(x<side&&z<side)view[x+z*side]|=1u<<23;
    }
    for(U k=0;k<2*all;++k)if(view[k]!=looks[k]){
        looks[k]=view[k];
        Give(soakX+k%side+nx*(soakZ+(k%all)/side),k>=all).look=float(view[k]);
    }
    Skin();
}
// Cut what stands above `floor` in this column into parcels. They set out
// spread like the tent that the column is in the height field, so that a row
// of them has the shape of the bank they were.
void Soil::Launch(U i,double floor,V way,float wait,float head){
    const double area=double(pitch)*pitch,tall=Level(i)-load[i]-floor;
    if(tall<=.05)return;
    const float whole=float(tall*area);
    const float crowd=1.f+ClampSoil(float(surge.parcels.size())/5000.f-.6f)*4.f;
    const U n=std::max(1u,U(std::ceil(whole/std::clamp(float(tall)*.27f,.3f,Phys::Mudflow::kParcel)/crowd)));
    const auto tent=[](float u){return u<.5f?std::sqrt(2.f*u)-1.f:1.f-std::sqrt(2.f*(1.f-u));};
    const U key=Fracture::Hash(i*131u+7u);
    const float x=lower.x+float(i%nx)*pitch,z=lower.z+float(i/nx)*pitch;
    double left=whole;
    // Soil that is dark already starts out as far on.
    const U wx=i%nx-soakX,wz=i/nx-soakZ;
    // Its pore water goes along, and comes out as the parcels break up. Let out
    // at once it would cover the whole face with a film in a single frame.
    float pore=0;
    if(const int n=seep.Find(i);n>=0){
        auto& c=seep.cells[size_t(n)];
        const float over=std::max(0.f,c.water-std::max(0.f,float(floor)-c.base));
        c.water-=over;
        pore=over/float(tall)*Phys::Seepage::Of(c.kind).porosity*Phys::Seepage::kExchange;
    }
    const float dark=wx<Phys::Seepage::kWindow&&wz<Phys::Seepage::kWindow&&!churn.empty()?
        std::max(.3f*tone[wx+wz*Phys::Seepage::kWindow].x,ClampSoil(2.f*churn[wx+wz*Phys::Seepage::kWindow])):0.f;
    for(U k=0;k<n;++k){
        Phys::Mudflow::Parcel p;
        const float u=ScatterUnit(key)+.7548777f*float(k),v=ScatterUnit(key+1)+.5698403f*float(k);
        p.offX=pitch*tent(u-std::floor(u));p.offZ=pitch*tent(v-std::floor(v));
        p.x=x+p.offX;p.z=z+p.offZ;
        p.volume=k+1<n?whole/float(n):float(left);
        left-=p.volume;
        p.wait=wait;p.push=Phys::Mudflow::Push(head,float(tall));p.wayX=way.x;p.wayZ=way.z;
        p.seed=key+k;p.kind=MaterialAt(i);p.tint=dark;p.pore=pore;
        surge.parcels.push_back(p);
    }
    if(!borne[i]){borne[i]=1;laden.push_back(i);}
    load[i]+=float(tall);
    intact[i]=std::max(bedrock[i],std::min(intact[i],SolidTop(floor)));
    surge.Splat();
}
void Soil::Surge(float step,const Phys::WaterLoad::Grid& water){
    const auto from=std::chrono::steady_clock::now();
    const double area=double(pitch)*pitch;
    const auto bed=[&](float x,float z){
        const float fx=std::clamp((x-lower.x)/pitch,0.f,float(nx)-1.001f),fz=std::clamp((z-lower.z)/pitch,0.f,float(nz)-1.001f);
        const U a=U(fx),b=U(fz),k=a+b*nx;
        const float s=fx-float(a),t=fz-float(b);
        const auto h=[&](U j){return heights[j]-load[j];};
        return t>=s?h(k)*(1-t)+h(k+nx)*(t-s)+h(k+nx+1)*s:h(k)*(1-s)+h(k+1)*(s-t)+h(k+nx+1)*t;
    };
    const auto column=[&](float x,float z){
        return U(std::clamp((x-lower.x)/pitch+.5f,3.f,float(nx-4)))+nx*U(std::clamp((z-lower.z)/pitch+.5f,3.f,float(nz-4)));
    };
    const auto flood=[&](float x,float z){
        const U i=column(x,z);
        const auto q=water.At(int(i%nx),int(i/nx));
        return Phys::Mudflow::Flow{q.depth,q.u,q.w};
    };
    const auto blocked=[&](float x,float z){
        const float a=(x-lower.x)/pitch,b=(z-lower.z)/pitch;
        return a<4||b<4||a>float(nx-5)||b>float(nz-5)||support[column(x,z)];
    };
    struct Share{U id;float metres,part;};
    static thread_local std::vector<Share> add;
    add.clear();
    const auto spread=[&](const Phys::Mudflow::Parcel& p,float part){
        const float fx=(surge.HomeX(p)-lower.x)/pitch,fz=(surge.HomeZ(p)-lower.z)/pitch;
        const U a=U(std::clamp(fx,2.f,float(nx-4))),b=U(std::clamp(fz,2.f,float(nz-4))),k=a+b*nx;
        const float s=std::clamp(fx-float(a),0.f,1.f),t=std::clamp(fz-float(b),0.f,1.f),h=float(p.volume/area);
        const float w[4]{(1-s)*(1-t),s*(1-t),(1-s)*t,s*t};
        const U id[4]{k,k+1,k+nx,k+nx+1};
        for(int n=0;n<4;++n)if(w[n]>0)add.push_back({id[n],h*w[n],part});
    };
    surge.Step(step,bed,flood,blocked,
        [&](const Phys::Mudflow::Parcel& p,float volume){
            const U i=column(p.x,p.z);
            Mud(i,volume);
            if(p.pore>0)Give(i).water+=float(volume*p.pore/area);
        },
        [&](const Phys::Mudflow::Parcel& p){
            // It is ground again, and lies there as mud.
            spread(p,-1);
            if(p.pore>0)Give(column(p.x,p.z)).water+=float(p.volume*p.pore/area);
            const U i=column(p.x,p.z);
            if(!mire[i])mire[i]=std::uint8_t(1+U(p.kind));
            Smear(i,0,0,.4f);Expose(i%nx,i/nx);
        });
    // The ground follows its load: what one column loses, others or the
    // flood have gained.
    for(U i:laden)fresh[i]=shown[i]=0;
    for(const auto& p:surge.parcels)spread(p,surge.Ripe(p));
    for(const auto& s:add){
        if(!borne[s.id]){borne[s.id]=1;fresh[s.id]=shown[s.id]=0;laden.push_back(s.id);}
        if(s.part<0)continue;
        fresh[s.id]+=s.metres;shown[s.id]+=s.metres*s.part;
    }
    for(U i:laden){
        const double gain=double(fresh[i])-load[i];
        load[i]=fresh[i];
        if(gain==0)continue;
        (gain<0?removed:deposited)+=std::fabs(gain)*area;
        Change(i,gain);
    }
    for(const auto& s:add)if(s.part<0){deposited+=s.metres*area;Change(s.id,s.metres);}
    laden.erase(std::remove_if(laden.begin(),laden.end(),[&](U i){
        if(load[i]>0)return false;
        shown[i]=0;borne[i]=0;
        return true;
    }),laden.end());
    surgeMs=std::max(.98f*surgeMs,std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-from).count());
}
void Soil::Skin(){
    constexpr U side=Phys::Seepage::kWindow;
    const auto word=[](float f){U u;std::memcpy(&u,&f,4);return u;};
    skin.assign(8,0);
    skin[3]=soakX|soakZ<<16;skin[7]=side;
    if(surge.nx&&!surge.parcels.empty()){
        skin[1]=U(surge.nx);skin[2]=U(surge.nz);skin[4]=word(surge.x0);skin[5]=word(surge.z0);
        for(U k=0;k<side*side;++k){
            const U x=soakX+k%side,z=soakZ+k/side,i=x+z*nx;
            skin.push_back(word(x<nx&&z<nz?heights[i]-shown[i]:0.f));
        }
        const auto part=[](float f,float most){return U(most*ClampSoil(f)+.5f);};
        for(const auto& n:surge.nodes){
            skin.push_back(word(n.ripe));
            if(n.thick<1.e-4f){skin.push_back(512u|512u<<10);continue;}
            const float inv=1.f/n.thick;
            skin.push_back(part(.05f*n.mx*inv+.5f,1023)|part(.05f*n.mz*inv+.5f,1023)<<10|part(n.clay*inv,15)<<20|part(n.tint*inv,255)<<24);
        }
    }
    skin[0]=U(4*skin.size());
    skin.insert(skin.end(),cracked.begin(),cracked.end());
}
// A column that has lost its footing goes down by `metres`. The flood takes
// most of it as mud. The few clods in it take shape inside, below the surface:
// the first part of each layer pays for them, the rest runs off around them.
void Soil::Sink(Block& b,double metres){
    const double area=double(pitch)*pitch;
    const U i=b.cell,kind=U(MaterialAt(i));
    while(metres>1.e-7){
        if(b.layer<=0){
            const double left=Level(i)-b.floor;
            b.layer=left<1.5?left:1.1;
            if(b.layer<=0)return;
            const float crowd=1.f-ClampSoil((float(lumps.size())/float(maxLumps)-.5f)*2.f);
            b.sunk=0;b.want=b.layer*area*b.lumps*crowd;
        }
        const double part=std::min(metres,b.layer-b.sunk),volume=part*area,kept=std::min(volume,b.want);
        intact[i]=std::max(bedrock[i],std::min(intact[i],SolidTop(Level(i)-part)));
        Change(i,-part);
        removed+=volume;b.sunk+=part;metres-=part;
        b.want-=kept;b.store+=kept;b.rest+=volume-kept;inAir+=volume;launched+=volume;
        while(b.store>0&&lumps.size()<maxLumps){
            const U key=Fracture::Hash(i*31u+U(lumps.size())*0x9e3779b9u+ticks*7919u);
            const float size=ClodSize(kind,ScatterUnit(key));
            const double full=double(size)*size*size;
            if(b.store<full)break;
            const float x=lower.x+(float(i%nx)+ScatterUnit(key+1)-.5f)*pitch,z=lower.z+(float(i/nx)+ScatterUnit(key+2)-.5f)*pitch;
            const float deep=.05f+.6f*ScatterUnit(key+3)*float(b.layer-b.sunk);
            const V drift=b.way*(.3f+.22f*b.speed)*(.6f+.8f*ScatterUnit(key+4));
            const V spin{ScatterUnit(key+5)*6.f-3.f,ScatterUnit(key+6)*6.f-3.f,ScatterUnit(key+7)*6.f-3.f};
            lumps.push_back({{x,Sample(x,z)-deep-.5f*size,z},drift,spin,size,size,0,0,
                             LumpSeed(kind,1.f,key>>9),ScatterUnit(key+8)<.12f,false,true});
            b.store-=full;
        }
        const bool done=b.sunk>=b.layer-1.e-7;
        if(done){
            b.layer=0;
            b.rest+=b.store;b.store=0;
        }
        if(!done&&b.rest<.25*area)continue;
        const double rest=b.rest;
        b.rest=0;inAir-=rest;launched-=rest;
        if(b.foot!=~0u){
            // The crumbs run down to the foot of the face, unless water
            // takes them.
            const bool heap=Level(b.foot)<original[b.foot]+.9&&Level(b.foot)<Level(i)-.3;
            const double lies=heap?.55*rest:0.;
            if(lies>0){deposited+=lies;Change(b.foot,lies/area);}
            Mud(b.foot,rest-lies,true);
        }else{
            // The flood carries most of the fines away in suspension
            // (Zhu 2006, 4.8). The rest makes the fan below the breach.
            const U key=Fracture::Hash(i+101*ticks);
            const float far=6.f+26.f*ScatterUnit(key),off=12.f*(ScatterUnit(key+1)-.5f);
            const V p{lower.x+(i%nx)*pitch+b.way.x*far+b.way.z*off,0,lower.z+(i/nx)*pitch+b.way.z*far-b.way.x*off};
            const U j=U(std::clamp((p.x-lower.x)/pitch+.5f,3.f,float(nx-4)))+nx*U(std::clamp((p.z-lower.z)/pitch+.5f,3.f,float(nz-4)));
            const double lies=Level(j)<original[j]+.6?.35:0.;
            if(lies>0)Deposit(p,rest*lies/area);
            Mud(i,rest*(1-lies),true);
        }
    }
}
// Lumps are round for their contacts. They lie on the ground and on each
// other, water carries part of their weight and drags them along, and the
// faster it runs the faster they fall apart.
void Soil::Tumble(float step,const Matter& world,const Phys::WaterLoad::Grid& water){
    if(lumps.empty())return;
    const auto began=std::chrono::steady_clock::now();
    constexpr U table=4096;
    const auto place=[](float x,float z){
        const int a=int(std::floor(x/lumpSpacing)),b=int(std::floor(z/lumpSpacing));
        return std::pair<int,int>{a,b};
    };
    const auto bin=[](int a,int b){return (U(a)*73856093u^U(b)*19349663u)&(table-1);};
    // Depth and flow between the samples of the last readback.
    const auto stream=[&](V p,float ground,V& flow){
        const float fx=(p.x-lower.x)/pitch,fz=(p.z-lower.z)/pitch;
        const int x=int(fx),z=int(fz);
        const float a=fx-x,b=fz-z;
        float depth=0,top=0,wet=0;flow={};
        for(int k=0;k<4;++k){
            const int xx=x+(k&1),zz=z+(k>>1);
            if(xx<0||zz<0||xx>=int(nx)||zz>=int(nz))continue;
            const auto q=water.At(xx,zz);
            if(q.depth<.03f)continue;
            const float w=((k&1)?a:1-a)*((k>>1)?b:1-b);
            wet+=w;depth+=w*q.depth;top+=w*(float(Level(U(xx)+nx*U(zz)))+lower.y+q.depth);
            flow=flow+V{q.u,0,q.w}*w;
        }
        if(wet<.05f)return -1.e6f;
        flow=flow*(1.f/wet);
        return std::min(top/wet,ground+depth/wet*1.3f+.3f);
    };
    const float g=Fracture::standardGravity;
    for(auto& b:lumps){
        const float r=.29f*b.size,ground=Sample(b.p.x,b.p.z);
        b.age+=step;
        if(b.buried){
            // It stays where it was until the soil has run off around it.
            if(ground>b.p.y-.2f*b.size)continue;
            b.buried=false;
        }
        if(b.asleep){
            // Look again now and then, or when the ground has gone.
            if(b.p.y-r-ground<.12f&&(U(b.seed)+ticks)%8)continue;
        }
        V flow;
        const float level=stream(b.p,ground,flow);
        const float under=ClampSoil((level-(b.p.y-r))/(2*r));
        const float pace=std::sqrt(flow.x*flow.x+flow.z*flow.z);
        if(b.asleep){
            if(b.p.y-r-ground<.12f&&under*pace<1.4f)continue;
            b.asleep=false;b.still=0;
        }
        // Wet soil weighs 1.85 times water. Quadratic drag, implicit.
        b.v.y-=g*(1.f-.54f*under)*step;
        const V rel=flow-b.v;
        const float fast=std::sqrt(Distance2(rel)),drag=under*.26f/b.size*fast*step;
        const float take=drag/(1.f+drag);
        b.v.x+=take*rel.x;b.v.z+=take*rel.z;b.v.y+=(take+.6f*under*step)/(1.f+.6f*under*step)*(0.f-b.v.y);
        const bool grounded=b.p.y-r<ground+.05f;
        if(grounded&&under>.4f&&pace>1.2f){
            // Eddies lift it off the bed again: it goes in hops.
            const U key=Fracture::Hash(b.seed*31u+ticks);
            if(ScatterUnit(key)<.16f)b.v.y+=std::min(3.4f,.42f*pace)*(.3f+.7f*ScatterUnit(key+1));
        }
        // Water takes it apart within seconds, sand at once. A few are tougher.
        const float soft=((b.seed>>18)&3u)==0?4.f:1.8f;
        b.size-=step*soft*(b.tough?.35f:1.f)*(.016f*under+.022f*under*pace);
    }
    // Contacts: two sweeps over the lumps in the nine columns around each.
    starts.assign(table+1,0);order.resize(lumps.size());
    for(const auto& b:lumps){const auto [a,c]=place(b.p.x,b.p.z);++starts[bin(a,c)+1];}
    for(U k=0;k<table;++k)starts[k+1]+=starts[k];
    {
        auto next=starts;
        for(U n=0;n<lumps.size();++n){const auto [a,c]=place(lumps[n].p.x,lumps[n].p.z);order[next[bin(a,c)]++]=n;}
    }
    for(int sweep=0;sweep<2;++sweep)for(U n=0;n<lumps.size();++n){
        auto& b=lumps[n];
        if(b.asleep||b.buried)continue;
        const auto [a,c]=place(b.p.x,b.p.z);
        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
            const U k=bin(a+dx,c+dz);
            for(U m=starts[k];m<starts[k+1];++m){
                const U o=order[m];
                auto& q=lumps[o];
                if(o==n||q.buried||(o<n&&!q.asleep))continue; // each pair once
                const V d=b.p-q.p;
                const float room=.40f*(b.size+q.size),d2=Distance2(d);
                if(d2>=room*room||d2<1.e-6f)continue;
                const float dist=std::sqrt(d2);
                const V normal=d*(1.f/dist);
                const float mine=q.asleep?1.f:q.size*q.size*q.size/(b.size*b.size*b.size+q.size*q.size*q.size);
                // Take the overlap out gently, it must not become speed.
                const float push=std::min(.05f,.3f*(room-dist));
                b.p=b.p+normal*(push*mine);
                if(!q.asleep)q.p=q.p-normal*(push*(1-mine));
                const V rel=b.v-q.v;
                const float into=rel.x*normal.x+rel.y*normal.y+rel.z*normal.z;
                if(into>=0)continue;
                const V along=rel-normal*into;
                const V change=normal*(-into)-along*.18f;
                b.v=b.v+change*mine;
                if(!q.asleep)q.v=q.v-change*(1-mine);
            }
        }
    }
    const double area=double(pitch)*pitch;
    for(size_t n=0;n<lumps.size();){
        auto& b=lumps[n];
        if(b.buried){
            if(b.age<2.5f){++n;continue;}
            // The soil around it has come to rest first: it is a part of it.
            const double whole=double(b.first)*b.first*b.first;
            inAir-=whole;landed+=whole;Deposit(b.p,whole/area);
            lumps[n]=lumps.back();lumps.pop_back();continue;
        }
        const auto cell=[&]{
            return U(std::clamp((b.p.x-lower.x)/pitch+.5f,3.f,float(nx-4)))+nx*U(std::clamp((b.p.z-lower.z)/pitch+.5f,3.f,float(nz-4)));
        };
        const auto volume=[](float s){return double(s)*s*s;};
        const float r=.29f*b.size;
        bool gone=false;
        if(!b.asleep){
            const V old=b.p;
            b.p=b.p+b.v*step;
            if(world.Obstructed(b.p)){b.p.x=old.x;b.p.z=old.z;b.v.x*=-.15f;b.v.z*=-.15f;}
            const float edge=3*pitch;
            b.p.x=std::clamp(b.p.x,lower.x+edge,lower.x+float(nx-4)*pitch);
            b.p.z=std::clamp(b.p.z,lower.z+edge,lower.z+float(nz-4)*pitch);
            const float ground=Sample(b.p.x,b.p.z);
            const float roll=b.size>.01f?step/(.5f*b.size):0.f;
            b.turn.x+=b.v.z*roll;b.turn.z-=b.v.x*roll;
            if(b.p.y-r<ground){
                const V normal=SurfaceNormal(b.p.x,b.p.z);
                // One that was half in the ground comes out of it by and by.
                b.p.y=b.age<4.f&&old.y-r<ground-.06f?std::min(ground+r,old.y+1.2f*step):ground+r;
                const float into=b.v.x*normal.x+b.v.y*normal.y+b.v.z*normal.z;
                if(into<0){
                    // Wet soil does not bounce. It rolls, against friction.
                    b.v=b.v-normal*into;
                    const float speed=std::sqrt(Distance2(b.v)),grip=.34f*(g*step*normal.y-.5f*into);
                    b.v=b.v*(speed>grip?1.f-grip/speed:0.f);
                }
            }
            b.still=Distance2(b.v)<.07f?b.still+step:0.f;
            if(b.still>.6f){b.asleep=true;b.v={};}
        }else{
            // What lies still for a while sinks into the mud around it.
            b.still+=step;
            if(b.still>7.f+9.f*ScatterUnit(b.seed)){
                b.size-=.09f*step;
                if(b.size<.1f){
                    const double whole=volume(b.first);
                    inAir-=whole;landed+=whole;Deposit(b.p,whole/area);
                    lumps[n]=lumps.back();lumps.pop_back();continue;
                }
                ++n;continue;
            }
        }
        // `first` is what the ledger still holds. The current takes the rest.
        if(b.size<.12f)gone=true;
        const double before=volume(b.first),after=gone?0.:volume(b.size);
        if(gone||before-after>.004){
            inAir-=before-after;launched-=before-after;
            Mud(cell(),before-after);
            b.first=b.size;
        }
        if(gone){lumps[n]=lumps.back();lumps.pop_back();}
        else ++n;
    }
    tumbleMs=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-began).count();
}
void Soil::DrawLumps(){
    // Each is a cluster of three: a clod has no plain outline.
    for(const auto& b:lumps){
        if(drawing.size()+3>Fracture::maxGrains)break;
        const V p=b.asleep||b.buried?b.p:b.p+b.v*clock;
        drawing.push_back({p,.84f*b.size,b.turn,b.seed});
        const float angle=std::sqrt(Distance2(b.turn)),s=std::sin(angle),c=std::cos(angle);
        const V axis=angle>1.e-4f?b.turn*(1.f/angle):V{0,1,0};
        for(U k=0;k<2;++k){
            const U key=Fracture::Hash(b.seed+k*977u);
            const float round=6.2831853f*ScatterUnit(key),y=.8f*ScatterUnit(key+1)-.4f,r=std::sqrt(1.f-y*y);
            const V a=V{r*std::cos(round),y,r*std::sin(round)}*(.44f*b.size);
            const float along=axis.x*a.x+axis.y*a.y+axis.z*a.z;
            const V side{axis.y*a.z-axis.z*a.y,axis.z*a.x-axis.x*a.z,axis.x*a.y-axis.y*a.x};
            drawing.push_back({p+a*c+side*s+axis*(along*(1-c)),(.46f+.18f*ScatterUnit(key+2))*b.size,
                               b.turn+V{1.7f*float(k)+.6f,2.1f*float(k),.9f},(b.seed&~0x3fffu)|(key&0x3fffu)});
        }
    }
}
