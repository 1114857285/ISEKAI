#pragma once
#include "CompanyFormat.h"
#include "Direction.h"
namespace isekai::dawn {
struct Company : Geometry {
    // The two ensembles share one vertex buffer, one palette per in-flight
    // frame and the exact same transforms in both light and beauty passes.
    struct Sequence {
        CueInfo take;
        std::vector<Matrix> keys;
        void sample(float seconds,Matrix* dst,FXMMATRIX stage)const{
            float t=std::clamp(seconds*take.hz,0.f,float(take.frames-1));
            UINT k=UINT(t),l=std::min(k+1,take.frames-1);
            for(UINT i=0;i<take.joints;++i){
                auto a=XMLoadFloat4x4(&keys[k*take.joints+i]);
                auto b=XMLoadFloat4x4(&keys[l*take.joints+i]);
                for(int n=0;n<4;++n)a.r[n]=XMVectorLerp(a.r[n],b.r[n],t-k);
                XMStoreFloat4x4(dst+i,a*stage);
            }
        }
    } pair,leap,cast,react;
    Response response;
    V3 blastOrigin{};
    std::array<bool,190> archer{};
    PixelMap atlas;
    std::vector<Influence> weights;
    std::array<V3,3> contact{};
    // Solve the final translation from the actual weighted costume so the
    // pose lands on the same plane as the shadow. This is done once at load.
    static constexpr float settleAngle=-1.812f;
    static constexpr float restKey=56.f;
    float floorOffset=0;
    // Blend the authored world-space corrections onto the same rig in the
    // colour and shadow passes. All children (including the prop) follow.
    void redirect(float clock,Matrix* bones)const{
        Matrix channels[3];
        react.sample(clock,channels,XMMatrixIdentity());
        for(unsigned j=0;j<pair.take.joints;j++){
            auto tag=unsigned(response.part[j]);
            if(tag)XMStoreFloat4x4(&bones[j],XMLoadFloat4x4(&bones[j])*XMLoadFloat4x4(&channels[tag-1]));
        }
    }
    V3 mark(const Matrix* b)const{
        return position(XMVector3TransformCoord(point(broochPosition),XMLoadFloat4x4(&b[response.brooch])));
    }
    V3 pin{};
    std::array<bool,190> arrow{};
    void landing(){
        std::array<Matrix,190> pose;
        auto fall=XMMatrixTranslation(-2.42f,-1.14f,0)*XMMatrixRotationZ(settleAngle)*
            XMMatrixTranslation(2.42f,1.14f,0);
        pair.sample((restKey-1)/24,pose.data(),fall);
        float minHeight=100;
        for(size_t i=0;i<vertices.size();++i){
            const auto& v=vertices[i];
            if(v.extra.w!=2)continue;
            const auto& w=weights[i];
            auto height=0.f;
            for(int j=0;j<4;++j)if(w.weight[j]>0){
                auto vec=XMVector3TransformCoord(point(v.pos),XMLoadFloat4x4(&pose[w.joint[j]]));
                height+=XMVectorGetY(vec)*w.weight[j];
            }
            minHeight=std::min(minHeight,height);
        }
        reel::require(minHeight>0&&minHeight<1.5f,"Bad landing pose");
        floorOffset=.021f-minHeight;
    }
    void load(const fs::path& path){
        using reel::require;
        std::ifstream stream(path,std::ios::binary);
        auto read=[&](auto* out,size_t n=1){
            require(bool(stream.read(reinterpret_cast<char*>(out),sizeof(*out)*n)),"Truncated cast data");
        };
        CompanyHeader h;
        read(&h);
        require(h.version==CompanyHeader{}.version&&h.clips==unsigned(ReelRole::Count)&&h.vertices>0&&h.vertices<=400000&&
            h.indices>0&&h.indices<=1600000&&h.indices%3==0&&h.images<=16,"Invalid star cast");
        read(contact.data(),contact.size());
        read(&response);
        for(auto& c:contact)c.z=-c.z;
        vertices.resize(h.vertices);indices.resize(h.indices);weights.resize(h.vertices);
        read(vertices.data(),h.vertices);read(indices.data(),h.indices);read(weights.data(),h.vertices);
        for(auto* sequence:{&pair,&leap,&cast,&react}){
            auto& q=sequence->take;
            read(&q);
            require(q.hz>0&&q.hz<=240&&q.frames>=2&&q.frames<=600&&q.joints>=3&&
                q.joints<=(sequence==&pair?190:CostumeJoints-190)&&q.first<=h.indices&&q.count<=h.indices-q.first,
                "Bad actor sequence");
            sequence->keys.resize(q.frames*q.joints);
            read(sequence->keys.data(),sequence->keys.size());
        }
        require(leap.take.first==cast.take.first&&leap.take.count==cast.take.count&&
            leap.take.joints==cast.take.joints&&pair.take.first==0&&pair.take.count==cast.take.first&&
            cast.take.count+cast.take.first==h.indices,"Incompatible actors");
        require(react.take.joints==3&&response.brooch<pair.take.joints,"Bad reaction stream");
        for(auto r:response.part)require(unsigned(r)<unsigned(Region::Count),"Unknown reaction layer");
        for(auto i:indices)require(i<h.vertices,"Invalid star vertex");
        std::array<bool,16> faceCharts{};
        for(unsigned i=0;i<h.vertices;++i){
            auto& v=vertices[i];
            const auto& seq=v.extra.w==3?cast:pair;
            for(auto b:weights[i].joint)require(b<seq.take.joints,"Bad actor pose link");
            if(v.extra.w==1)for(int j=0;j<4;++j)if(weights[i].weight[j]>0)
                archer[weights[i].joint[j]]=true;
            if(v.extra.z==5&&v.extra.w!=3)for(int j=0;j<4;++j)if(weights[i].weight[j]>0)
                arrow[weights[i].joint[j]]=true;
            require(v.extra.y>=-1&&v.extra.y<float(h.images),"Invalid garment");
            if(v.extra.z==1&&v.extra.y>=0&&v.extra.w<2){
                faceCharts[UINT(v.extra.y)]=true;
                v.uv={4*v.uv.x,2*v.uv.y-1};
            }
        }
        arrow[pair.take.joints-1]=true;
        auto pinAt=[&](float cue){
            std::array<Matrix,190> pose;
            pair.sample((source(cue)-1)/24,pose.data(),XMMatrixIdentity());
            redirect(screenTime(cue),pose.data());
            return mark(pose.data());
        };
        pin=pinAt(4.82f);
        blastOrigin=pinAt(9.18f);
        landing();
        constexpr UINT width=4096,side=1024;
        atlas.w=atlas.h=width;atlas.rgba.resize(width*width);
        ComPtr<IWICImagingFactory> wic;
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&wic)),"Windows decoder");
        for(UINT i=0;i<h.images;i++){
            UINT bytes;
            read(&bytes);
            require(bytes&&bytes<=8192*1024,"Invalid costume image");
            std::vector<BYTE> image(bytes);
            read(image.data(),bytes);
            auto* row=atlas.rgba.data()+(i/4)*side*width+(i%4)*side;
            decodePage(wic.Get(),image.data(),bytes,row,width,side,faceCharts[i]);
        }
        require(stream.peek()==std::char_traits<char>::eof(),"Trailing actor data");
    }
    static float source(float t){
        // Source animation is still in 24 Hz frame numbers, the take clock
        // never stops. Retain the plant and two fast transfers of momentum.
        constexpr V2 knots[]={{0,1},{.56f,7},{1.09f,12},{1.36f,14},
            {1.77f,20},{2,25},{2.09f,25.19f},{2.35f,28},{2.68f,30},
            {3.14f,35},{3.52f,38},{4.16f,40.9f},{4.45f,42},{4.82f,49},
            {5.33f,49.8f},{8.55f,50},{9.18f,50.6f},{9.28f,51.1f},
            {9.70f,60},{10.34f,70},{12.5f,84}};
        for(UINT i=1;i<std::size(knots);++i)if(t<=knots[i].x){
            auto a=knots[i-1],b=knots[i];
            return a.y+(b.y-a.y)*sat((t-a.x)/(b.x-a.x));
        }
        return 84;
    }
    // The cut catches the approach. Keep the grounded step and jump in one
    // world, then let the same take resolve onto the other foot in the wide.
    static V3 course(float age){
        const float u=age;
        float rise=sat((u-.095f)/1.458f);
        float height=4.36f*rise*(1-rise);
        float follow=std::max(u-1.04f,0.f);
        float run=std::min(1.04f,u)*1.79f+.34f*gate(.76f,1.04f,u);
        float brake=.19f*(1-expf(-follow*9));
        float support=.02f+.017f*gate(-.22f,-.05f,u)-.014f*gate(1.63f,1.82f,u);
        return {-4.31f+run+brake,height+support,.56f-.32f*std::min(u,1.32f)};
    }
    static XMMATRIX magePose(float age,bool group){
        V3 pos=group?V3{-.54f,0,-3.06f}:course(age);
        float yaw=group?-1.87f:-1.36f+.43f*gate(-.08f,.67f,age)
            -.72f*gate(.69f,1.035f,age)+.17f*gate(1.03f,1.4f,age);
        float tilt=group?0:-.18f*gate(-.2f,.18f,age)+.42f*gate(.12f,.76f,age)
            -.49f*gate(.76f,1.015f,age)+.44f*gate(1.03f,1.25f,age)-.23f*gate(1.25f,1.5f,age);
        return XMMatrixScaling(-1,1,1)*XMMatrixRotationY(yaw)*
            XMMatrixTranslation(0,-.81f,0)*XMMatrixRotationZ(tilt)*
            XMMatrixTranslation(pos.x,pos.y+.81f,pos.z);
    }
    V3 recoil(float t)const{
        float u=sat((t-9.225f)/.875f);
        float k=1-(1-u)*(1-u);
        // Fire, fall, brief compression. Keep the landing in the frame for
        // six display frames, with a low dust accent instead of a new attack.
        float bounce=gate(10.10f,10.17f,t)*(1-gate(10.17f,10.29f,t));
        return {3.04f*k,2.92f*u*(1-u)+floorOffset*u*u+.037f*bounce,-.57f*k};
    }
    void place(Frame& f)const{
        const float t=f.theatre.x,original=source(t);
        float recovery=t>=10.34f?75.24f+8.76f*sat((t-10.34f)/2.16f):std::min(restKey,original);
        pair.sample((recovery-1)/24,f.bones.data(),XMMatrixIdentity());
        if(t>=10.34f){
            // Coda: reset marks on the cut, not while a foot is planted.
            // Nia finishes the same release at her own screen right mark.
            // Use the actor weights collected at load so her tail, bow and
            // morphing string never acquire a second independent transform.
            auto mark=XMMatrixTranslation(1.29f,0,-1.26f)*XMMatrixRotationY(.24f)*
                XMMatrixTranslation(-.48f,0,-.63f);
            std::array<Matrix,190> finish;
            float key=52+18*sat((t-10.34f)/2.16f);
            pair.sample((key-1)/24,finish.data(),mark);
            for(unsigned i=0;i<pair.take.joints;++i)if(archer[i])f.bones[i]=finish[i];
        }
        bool returning=t>=10.34f;
        float age=std::clamp(screenTime(t)-footPlant,-.30f,1.90f);
        float phase=returning?.65f+.48f*sat((t-10.34f)/2.16f):age+.30f;
        auto& mageClip=returning?cast:leap;
        mageClip.sample(phase,&f.bones[190],magePose(age,returning));
        auto socket=[&](unsigned index){
            auto& b=f.bones[index];
            return V3{b._41,b._42,b._43};
        };
        V3 jewel=pin;
        if(t<10.34f){
            redirect(screenTime(t),f.bones.data());
            jewel=mark(f.bones.data());
            if(original>=42&&original<51){
                auto& projectile=f.bones[pair.take.joints-1];
                auto from=position(XMVector3TransformCoord(point({0,0,-.59f}),XMLoadFloat4x4(&projectile)));
                auto correction=original<49?(pin-contact[0])*sat((original-42)/7.f):jewel-from;
                for(unsigned j=0;j<pair.take.joints;j++)if(arrow[j]){
                    auto& m=f.bones[j];
                    m._41+=correction.x;m._42+=correction.y;m._43+=correction.z;
                }
            }
        }
        auto tip=socket(pair.take.joints-1);
        f.theatre.y=original;
        f.theatre.z=gate(.16f,1.44f,t)*(1-gate(10.4f,12.68f,t));
        f.steel=vec(socket(pair.take.joints-2),t-2);
        f.nock=vec(tip,t-4.45f);
        // Once the fireball goes off, leave the blast at the contact site
        // instead of chasing the airborne receiver and reversing screen flow.
        if(t>9.18f)jewel=blastOrigin;
        f.strike=vec(jewel,t-9.18f);
        f.palm=vec(socket(190+mageClip.take.joints-1),t-7.9f);
        f.edge=vec(contact[2],t-4.82f);
        // Resample the actual socket before release. Past markers are
        // reprojected by this frame's lens, never screen-space history.
        auto palmAt=[&](float u){
            float key=std::max(0.f,(u+.3f)*leap.take.hz);
            auto sample=[&](unsigned k){
                const Matrix& m=leap.keys[(k+1)*leap.take.joints-1];
                return V3{m._41,m._42,m._43};
            };
            auto a=sample(unsigned(key)),b=sample(unsigned(key)+1);
            return position(XMVector3TransformCoord(point(a+(b-a)*(key-unsigned(key))),magePose(u,false)));
        };
        f.flare=vec(palmAt(1.02f),sat((screenTime(t)-sendOff)/(catchLight-sendOff)));
        if(t>=5.33f&&t<8.55f)for(unsigned j=0;j<f.sweep.size();j++)
            f.sweep[j]=vec(palmAt(std::min(age,1.02f)-.039f*j),1.f-j/6.f);
        const auto& prop=f.bones[pair.take.joints-1];
        auto axis=unit(V3{-prop._31,-prop._32,-prop._33});
        f.vector=vec(original>=39&&original<=51?axis:contact[1],0);
        f.drift=vec(recoil(t),settleAngle*gate(9.22f,10.095f,t));
    }
};

// One cause at a time: collapse the ward, pin the opening, ignite the pin.
inline Camera directCompany(float t,int hold){
    Lens l{};
    int shot=0;
    auto swing=[&](float a,float b,Lens s,Lens m,Lens e){
        return dolly(s,m,e,sat((t-a)/(b-a)));
    };
    if(t<1.36f){
        // Pan through the path of the shield. The actor overtakes the pan as
        // he catches his step; the last lens is already looking toward contact.
        l=swing(0,1.36f,
            {{-4.24f,.55f,-3.69f},{-3.68f,1.01f,-1.28f},43,-5},
            {{-1.39f,1.06f,-2.06f},{-3.43f,.97f,-1.05f},38,-2},
            {{-.99f,1.25f,-1.68f},{-2.12f,1.16f,-.58f},30,4});
    }else if(t<2.68f){
        // Open the angle just enough to see the seal, shield and recoil.
        shot=1;
        l=swing(1.36f,2,{{-1.6f,.48f,-3.27f},{-1.14f,1.02f,-.31f},46,-4},
            {{-.52f,.77f,-4.23f},{-.83f,1.25f,-.24f},38,-1},
            {{.14f,1.06f,-3.55f},{-.23f,1.28f,-.28f},36,3});
        if(t>=2){
            l=swing(2,2.68f,l,{{.31f,1.01f,-3.84f},{.15f,1.24f,-.27f},42,5},
                {{.17f,.83f,-4.9f},{.95f,1.24f,.12f},35,1});
            float w=t-2;
            l.center.x+=.125f*sinf(w*63)*expf(-w*16);
            l.center.y+=.14f*sinf(w*77)*expf(-w*19);
        }
    }else if(t<4.82f){
        shot=2;
        // The follow-through belongs to her, not the insert of the flying mark.
        l=swing(2.68f,3.42f,{{-1.38f,.62f,-2.37f},{-2.78f,1.06f,1.77f},31,4},
            {{-.71f,1.03f,-2.18f},{-1.55f,1.27f,1.61f},30,1},
            {{-.28f,1.29f,-1.14f},{-1.08f,1.23f,1.33f},26,-2});
        if(t>=3.42f)l=swing(3.42f,4.45f,l,
            {{.15f,1.4f,-.47f},{-1.04f,1.31f,1.38f},22,-3},
            {{.08f,1.2f,-.31f},{-.96f,1.32f,1.26f},24,-1});
        if(t>=4.24f)l=swing(4.24f,4.82f,
            {{-1.19f,1.12f,-3.41f},{-.06f,1.18f,.61f},36,-2},
            {{-.98f,1.02f,-3.3f},{-.08f,1.18f,.58f},36,0},
            {{-.83f,.99f,-3.33f},{.03f,1.21f,.59f},36,2});
    }else if(t<5.33f){
        shot=3;
        // The receiver now turns into Nia instead of presenting to camera.
        // Push in along her sightline so the raised arm never hides the pin.
        l=swing(4.82f,5.33f,{{-.82f,1.31f,-1.36f},{1.29f,1.72f,.58f},28,3},
            {{-.86f,1.21f,-.87f},{1.43f,1.83f,.51f},28,1},
            {{-.81f,1.24f,-.49f},{1.4f,1.73f,.47f},29,-2});
    }else if(t<8.55f){
        shot=4;
        float u=screenTime(t)-footPlant;
        auto travel=[&](float a,float b,Lens s,Lens m,Lens e){
            return dolly(s,m,e,sat((u-a)/(b-a)));
        };
        // Stage a two-shot down the line of action: see the blue pin in depth
        // *before* the red mage ever leaves the ground. Drift past her shoulder
        // on the jump while keeping the receiver on the right of the screen.
        Lens push={{-6.42f,.85f,-2.91f},{-2.1f,1.08f,.38f},35,0};
        Lens crest={{-5.38f,.76f,-3.74f},{-1.35f,1.93f,.19f},40,-3};
        Lens release={{-4.55f,1.32f,-2.67f},{-.57f,2.02f,.36f},36,1};
        if(u<.18f)l=travel(-.21f,.18f,
            {{-7.14f,1.41f,-2.93f},{-2.58f,1.06f,.42f},35,2},
            {{-6.93f,1.06f,-2.89f},{-2.32f,1.05f,.42f},34,1},push);
        else if(u<.64f)l=travel(.18f,.64f,push,
            {{-5.9f,.58f,-3.39f},{-1.73f,1.36f,.29f},37,-3},crest);
        else if(u<1.02f)l=travel(.64f,1.02f,crest,
            {{-5.04f,1.17f,-3.1f},{-1.14f,2.27f,.30f},36,-4},release);
        else if(u<1.10f)l=travel(1.02f,1.10f,release,
            {{-4.47f,1.31f,-2.38f},{-.32f,1.84f,.12f},34,1},
            {{-4.55f,1.31f,-2.5f},{-.28f,1.82f,.12f},35,1});
        else{
            // Cut on the outgoing streak, not on impact. See the caster
            // come down on screen left *and* the marked chest on the right.
            l=travel(1.10f,catchLight-footPlant,
                {{-.45f,.69f,-5.72f},{-.07f,1.25f,.13f},38,1},
                {{-.91f,.92f,-5.34f},{.04f,1.28f,.08f},39,-2},
                {{-1.11f,1.10f,-5.25f},{.30f,1.16f,.04f},38,-1});
        }
        // A half-second insert between two established silhouettes. The
        // palm winds left to right. Cut out *before* extension so the launch
        // and full transit are always seen together with the marked knight.
        if(u>=.39f&&u<.94f)
            l=travel(.39f,.94f,
                {{-2.49f,1.29f,-1.14f},{-3.48f,1.78f,.27f},38,4},
                {{-2.19f,2.36f,-1.09f},{-3.13f,2.37f,.24f},33,-6},
                {{-1.93f,2.13f,-1.38f},{-2.28f,2.37f,.17f},36,-2});
    }else if(t<9.18f){
        shot=5;
        l=swing(8.55f,9.18f,{{-.85f,1.25f,-1.11f},{1.31f,1.64f,.46f},28,-2},
            {{-.46f,1.15f,-1.54f},{1.44f,1.58f,.38f},30,1},
            {{-.14f,1.03f,-1.88f},{1.44f,1.56f,.39f},33,3});
    }else if(t<10.34f){
        shot=6;
        float w=t-9.18f;
        l=swing(9.18f,10.34f,{{-.14f,1.03f,-1.88f},{1.44f,1.56f,.39f},33,3},
            {{3.27f,.36f,-5.88f},{3.41f,1.63f,0},51,-8},
            {{3.19f,1.65f,-7.32f},{4.72f,.92f,-.37f},34,-2});
        l.center.y+=.21f*sinf(w*71)*expf(-w*13);
        l.center.x+=.25f*sinf(w*64)*expf(-w*16);
        float weight=std::max(0.f,t-10.10f);
        l.center.y-=.11f*expf(-weight*18)*sinf(weight*53);
    }else{
        shot=7;
        l=swing(10.34f,12.5f,{{4.42f,2.19f,-.59f},{-.16f,1.27f,-1.75f},28,-1},
            {{4.63f,1.48f,-1.93f},{-.17f,1.23f,-1.87f},32,-1},
            {{5.05f,.98f,-2.37f},{-.19f,1.14f,-1.91f},31,1});
    }
    if(hold>=0){
        // Preserve the edit's subjects for all four alternate gallery angles.
        auto aim=l.center;
        l.eye=aim+(l.eye-aim)*1.23f;
        l.eye.y+=hold==3?1.5f:hold==0?.65f:0;
        l.eye.x+=hold==1?-.78f:hold==2?.78f:0;
        l.bank=0;
    }
    return {l,21+shot,35.34f,false,t};
}
} // namespace isekai::dawn
