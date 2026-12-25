// AI_NAV_CROWN_MOUNTAIN. A mountain that is a building: solid rock on the lattice of
// a wall, so all that breaks a wall breaks it. Large blocks inside, one stone for each
// column on top: that one carries how far its four upper corners are off
// (fracture_skin.hlsl, topCorners), so the slope is whole and not steps.
// top: heights at the corners of nx by nz columns of w metres, from x0,z0 (all from base);
// -1e9: none there. foot: the level that each four by four of them go down to.
void Pile(Plan& p,V base,float x0,float z0,int nx,int nz,const std::vector<float>& top,const std::vector<float>& foot,float w,float warm,const std::function<U(int,int)>& siteOf,const std::vector<unsigned char>* where=nullptr){
    const auto StepUp=[](float a,float b,float x){const float t=std::clamp((x-a)/(b-a),0.f,1.f);return t*t*(3-2*t);};
    struct Cap {float at=-1.e9f,high=0;U bits=0;};      // the stone on top: its upper face, its height
    std::vector<Cap> caps(size_t(nx)*nz);
    for(int k=0;k<nz;++k)for(int i=0;i<nx;++i){
        if(where&&!(*where)[i+size_t(nx)*k])continue;
        const float h[4]={top[i+size_t(nx+1)*k],top[i+1+size_t(nx+1)*k],top[i+size_t(nx+1)*(k+1)],top[i+1+size_t(nx+1)*(k+1)]};
        const float hi=std::max({h[0],h[1],h[2],h[3]}),lo=std::min({h[0],h[1],h[2],h[3]});
        const float bottom=foot[i/4+size_t((nx+3)/4)*(k/4)];
        if(lo<bottom+2.5f)continue;
        auto& c=caps[i+size_t(nx)*k];
        c.high=std::max(1.2f*w,(hi-lo)/.58f);
        c.at=hi-7.f/24.f*c.high;
        if(c.at-c.high<bottom){c.high=c.at-bottom;}
        for(int q=0;q<4;++q)c.bits|=U(std::clamp(int(std::lround((h[q]-c.at)*24.f/c.high))+8,0,15))<<(4*q);
    }
    U blocks=0,tops=0,site=0;
    std::vector<U> cap(caps.size(),~0u);
    const auto pick=[&](unsigned k){return float(Fracture::Hash(k*2654435761u+977u)&65535u)/65535.f;};
    const auto rock=[&](float y,unsigned seed){
        const float bed=.5f+.5f*std::sin(.19f*y+1.3f*std::sin(.043f*y)),light=.30f+.34f*bed+.20f*pick(seed)+warm;
        const V slate{.092f,.087f,.083f},ochre{.318f,.247f,.176f};
        return Material{slate*(1-light)+ochre*light,-float(1u+0x8888u),.92f,2.f,2.71f};
    };
    const auto lift=[&](auto&& self,int i0,int k0,int n,float y)->void{
        if(i0>=nx||k0>=nz)return;
        float low=1.e9f;
        for(int k=k0;k<k0+n;++k)for(int i=i0;i<i0+n;++i)
            low=std::min(low,i<nx&&k<nz?caps[i+size_t(nx)*k].at-caps[i+size_t(nx)*k].high:-1.e9f);
        const V mid{x0+w*(i0+.5f*n),0,z0+w*(k0+.5f*n)};
        if(n>1){
            for(;y+w*n<=low;y+=w*n){
                p.Add(site,base+V{mid.x,y+.5f*w*n,mid.z},{w*n,w*n,w*n},rock(y+.5f*w*n,++blocks),w);
            }
            for(int q=0;q<4;++q)self(self,i0+(q&1)*n/2,k0+(q>>1)*n/2,n/2,y);
            return;
        }
        auto c=caps[i0+size_t(nx)*k0];
        if(c.at<-1.e8f)return;
        const float gap=c.at-c.high-y;
        if(gap>.53f*w){
            p.Add(site,base+V{mid.x,y+.5f*gap,mid.z},{w,gap,w},rock(y+.5f*gap,++blocks),w);
        }else{                              // down to what it stands on, with the same corners
            const float high=c.at-y;
            U bits=0;
            for(int q=0;q<4;++q)bits|=U(std::clamp(int(std::lround((float((c.bits>>(4*q))&15u)-8.f)*c.high/high))+8,0,15))<<(4*q);
            c.high=high;c.bits=bits;
        }
        auto m=rock(c.at,++blocks);
        const float steep=std::abs(top[i0+size_t(nx+1)*k0]-top[i0+1+size_t(nx+1)*(k0+1)])+std::abs(top[i0+1+size_t(nx+1)*k0]-top[i0+size_t(nx+1)*(k0+1)]);
        const float green=1-StepUp(3.4f,6.8f,steep+1.6f*pick(blocks+7u));
        m.rgb=m.rgb*(1-green)+V{.105f,.150f,.045f}*green;
        m.metal=-float(1u+c.bits);
        cap[i0+size_t(nx)*k0]=p.Add(site,base+V{mid.x,c.at-.5f*c.high,mid.z},{w,c.high,w},m,w>=12?.5f*w:std::max(w,c.high)*1.01f);   // the big ones break into smaller
        ++tops;
    };
    for(int k=0;k<nz;k+=4)for(int i=0;i<nx;i+=4){
        bool any=false;
        for(int b=k;b<std::min(nz,k+4);++b)for(int a=i;a<std::min(nx,i+4);++a)any|=caps[a+size_t(nx)*b].at>-1.e8f;
        if(!any)continue;
        site=siteOf(i/4,k/4);
        lift(lift,i,k,4,foot[i/4+size_t((nx+3)/4)*(k/4)]);
    }
    // What a hole leaves of a stone on top goes with the one that it leans on, uphill
    // (fracture_skin.hlsl, topHeir). Its roughness carries the number of that one.
    for(int k=0;k<nz;++k)for(int i=0;i<nx;++i){
        const U own=cap[i+size_t(nx)*k];
        if(own==~0u)continue;
        U heir=own;float best=caps[i+size_t(nx)*k].at;
        for(int q=0;q<4;++q){
            const int a=i+(q==0)-(q==1),b=k+(q==2)-(q==3);
            if(a<0||b<0||a>=nx||b>=nz||cap[a+size_t(nx)*b]==~0u)continue;
            if(caps[a+size_t(nx)*b].at>best){best=caps[a+size_t(nx)*b].at;heir=cap[a+size_t(nx)*b];}
        }
        p.masses[own].material.rough=2.f+float(heir);
    }
    std::printf("[Mountain] stones=%u of %.0f m, of them on top=%u\n",blocks,w,tops);
}
// The ranges on both sides of the city, wherever it is steep and nothing is built: a
// mantle of blocks some 150 m thick, with the shape that the ground had. The ground
// goes down to the foot of it.
void Ranges(Plan& p){
    auto& t=p.terrain;
    const int vx=int(t.nx),vz=int(t.nz);
    const auto old=t.heights;
    float w=3.f*std::clamp(std::round(GetEnvironmentFloat(L"DX12_CROWN_PEAK_SIZE",24)/3.f),2.f,16.f);
    int s,nx,nz;
    std::vector<unsigned char> stone;
    std::vector<float> low,high;
    for(;;w+=3){
        s=int(std::lround(w/3));nx=(vx-1)/s;nz=(vz-1)/s;
        std::vector<unsigned char> used(size_t(nx)*nz);
        const auto mark=[&](float x0,float z0,float x1,float z1){
            const auto a=std::max(0,int((x0-4-t.lower.x)/w)),b=std::min(nx-1,int((x1+4-t.lower.x)/w));
            const auto c=std::max(0,int((z0-4-t.lower.z)/w)),d=std::min(nz-1,int((z1+4-t.lower.z)/w));
            for(int k=c;k<=d;++k)for(int i=a;i<=b;++i)used[i+size_t(nx)*k]=1;
        };
        for(const auto& m:p.masses){
            const auto use=p.sites[m.site].use;
            if(use!=Use::Garden&&use!=Use::Rock)mark(m.shape.lo.x,m.shape.lo.z,m.shape.hi.x,m.shape.hi.z);
        }
        for(int k=0;k<vz;++k)for(int i=0;i<vx;++i)if(p.paving[i+size_t(vx)*k]>0){
            const float x=t.lower.x+3.f*i,z=t.lower.z+3.f*k;
            mark(x,z,x,z);
        }
        std::vector<float> least(size_t(nx)*nz,1.e9f);
        high.assign(size_t(nx)*nz,-1.e9f);
        for(int k=0;k<nz;++k)for(int i=0;i<nx;++i)for(int b=0;b<=s;++b)for(int a=0;a<=s;++a){
            const float h=old[i*s+a+size_t(vx)*(k*s+b)];
            auto& l=least[i+size_t(nx)*k];auto& u=high[i+size_t(nx)*k];
            l=std::min(l,h);u=std::max(u,h);
        }
        const int reach=std::max(2,int(std::lround(150/w)));
        std::vector<float> row(least.size(),1.e9f);
        low.assign(least.size(),1.e9f);
        for(int k=0;k<nz;++k)for(int i=0;i<nx;++i)for(int a=std::max(0,i-reach);a<=std::min(nx-1,i+reach);++a)
            row[i+size_t(nx)*k]=std::min(row[i+size_t(nx)*k],least[a+size_t(nx)*k]);
        for(int k=0;k<nz;++k)for(int i=0;i<nx;++i)for(int b=std::max(0,k-reach);b<=std::min(nz-1,k+reach);++b)
            low[i+size_t(nx)*k]=std::min(low[i+size_t(nx)*k],row[i+size_t(nx)*b]);
        stone.assign(least.size(),0);
        for(size_t c=0;c<stone.size();++c)stone[c]=!used[c]&&high[c]-low[c]>45&&least[c]>8;
        // No single stones among the houses.
        std::vector<int> open,seen(stone.size());
        size_t all=0;
        for(size_t c=0;c<stone.size();++c)if(stone[c]&&!seen[c]){
            open.assign(1,int(c));seen[c]=1;
            for(size_t q=0;q<open.size();++q){
                const int i=open[q]%nx,k=open[q]/nx;
                for(int d=0;d<4;++d){
                    const int a=i+(d==0)-(d==1),b=k+(d==2)-(d==3);
                    if(a<0||b<0||a>=nx||b>=nz)continue;
                    const size_t e=a+size_t(nx)*b;
                    if(stone[e]&&!seen[e]){seen[e]=1;open.push_back(int(e));}
                }
            }
            if(open.size()*w*w<9000)for(int e:open)stone[e]=0;
            else all+=open.size();
        }
        if(p.masses.size()+all*5/2<64000)break;      // tiles have the numbers up to 65535 (Assembly::firstRigid)
    }
    // What stood on the slopes: trees, and the ledges that were there to be broken.
    const auto under=[&](float x,float z){
        const int i=int((x-t.lower.x)/w),k=int((z-t.lower.z)/w);
        return i>=0&&k>=0&&i<nx&&k<nz&&stone[i+size_t(nx)*k];
    };
    std::vector<unsigned char> gone(p.sites.size());
    for(const auto& m:p.masses){
        const auto use=p.sites[m.site].use;
        const V c=m.shape.Center();
        if((use==Use::Garden||use==Use::Rock)&&under(c.x,c.z))gone[m.site]=1;
    }
    std::vector<U> sites(p.sites.size()),masses(p.masses.size(),~0u);
    U n=0;
    for(size_t i=0;i<p.sites.size();++i){sites[i]=n;if(!gone[i])p.sites[n++]=p.sites[i];}
    const size_t cleared=p.sites.size()-n;
    p.sites.resize(n);n=0;
    for(size_t i=0;i<p.masses.size();++i)if(!gone[p.masses[i].site]){
        auto m=p.masses[i];m.site=sites[m.site];
        masses[i]=n;p.masses[n++]=m;
    }
    p.masses.erase(p.masses.begin()+n,p.masses.end());
    size_t kept=0;
    for(size_t i=0;i<p.detail.size();++i){
        const U host=masses[p.detail[i].host];
        if(host==~0u)continue;
        p.detail[kept]=p.detail[i];p.detail[kept++].host=host;
    }
    p.detail.erase(p.detail.begin()+kept,p.detail.end());

    const int gx=(nx+3)/4,gz=(nz+3)/4;
    std::vector<float> foot(size_t(gx)*gz,1.e9f),top(size_t(nx+1)*(nz+1),-1.e9f);
    for(int k=0;k<nz;++k)for(int i=0;i<nx;++i)if(stone[i+size_t(nx)*k]){
        auto& f=foot[i/4+size_t(gx)*(k/4)];
        f=std::min(f,low[i+size_t(nx)*k]-1.6f*w);
        for(int q=0;q<4;++q)top[i+(q&1)+size_t(nx+1)*(k+(q>>1))]=old[(i+(q&1))*s+size_t(vx)*((k+(q>>1))*s)];
    }
    for(int k=0;k<vz;++k)for(int i=0;i<vx;++i){
        float level=1.e9f;bool in=true;
        // Two samples in from the rim: the corners of the stones there lean in by some metres.
        for(int b=(k+s-2)/s-1;b<=(k+2)/s&&in;++b)for(int a=(i+s-2)/s-1;a<=(i+2)/s&&in;++a){
            in=a>=0&&b>=0&&a<nx&&b<nz&&stone[a+size_t(nx)*b];
            if(in)level=std::min(level,foot[a/4+size_t(gx)*(b/4)]+1.5f);
        }
        if(in)t.heights[i+size_t(vx)*k]=level;
    }
    std::array<U,16> parts;parts.fill(~0u);
    const float x0=t.lower.x,z0=t.lower.z;
    Pile(p,{},x0,z0,nx,nz,top,foot,w,.42f,[&](int a,int b){
        const float x=x0+4*w*(a+.5f),z=z0+4*w*(b+.5f);
        auto& site=parts[(x<0?0:8)+std::clamp(int((z-z0)/768.f),0,7)];
        if(site==~0u)site=p.SiteAt(Use::Rock,{x,foot[a+size_t(gx)*b],z});
        return site;
    },&stone);
    // One summit of each part, for the benches: high over its foot, near the city.
    std::array<float,16> best;best.fill(-1.e9f);
    std::array<Plan::Peak,16> peak{};
    const int round5=std::max(2,int(120/w));
    for(int k=round5;k<nz-round5;++k)for(int i=round5;i<nx-round5;++i){
        const size_t c=i+size_t(nx)*k;
        if(!stone[c])continue;
        bool summit=true;
        for(int b=-round5;b<=round5&&summit;++b)for(int a=-round5;a<=round5&&summit;++a)summit=high[c+a+std::ptrdiff_t(nx)*b]<=high[c];
        if(!summit||std::abs(x0+w*(i+.5f))<760)continue;
        const float x=x0+w*(i+.5f),z=z0+w*(k+.5f),score=std::min(260.f,high[c]-low[c])-.22f*std::sqrt(x*x+(z-200)*(z-200));
        const size_t part=(x0+4*w*(i/4+.5f)<0?0:8)+std::clamp(int((4*w*(k/4+.5f))/768.f),0,7);
        if(score<=best[part]||parts[part]==~0u)continue;
        best[part]=score;
        peak[part]={{{x-130,high[c]-170,z-130},{x+130,high[c],z+130}},parts[part]};
    }
    for(int q=0;q<16;++q){
        int at=-1;
        for(int k=0;k<16;++k)if(best[k]>-1.e8f&&(at<0||best[k]>best[at]))at=k;
        if(at<0)break;
        const auto& b=peak[at].box;
        if(q<3)std::printf("[Mountain] summit site=%u at %.0f,%.0f,%.0f\n",peak[at].site,b.lo.x+130,b.hi.y,b.lo.z+130);
        p.peaks.push_back(peak[at]);best[at]=-1.e9f;
    }
    std::printf("[Mountain] ranges: %.0f m a stone, %.2f km2, cleared %zu sites, masses=%zu\n",w,
        std::count(stone.begin(),stone.end(),1)*w*w*1.e-6f,cleared,p.masses.size());
}
