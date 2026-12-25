// Production-only sampler of the approved glTF rigs. Transforms, not footage,
// are the deliverable. cgltf is provided by the production repository.
#include "CompanyFormat.h"
#include <sstream>
#include <fstream>
namespace isekai::dawn::bake {
struct CastBuilder : Geometry {
    struct Joint {
        cgltf_node* node{};
        Matrix inverse{};
        cgltf_primitive* stringMesh{};
        size_t vertex=0;
    };
    struct Clip {
        CueInfo info;
        std::vector<Matrix> palette;
    };
    using Asset=std::unique_ptr<cgltf_data,decltype(&cgltf_free)>;
    std::vector<Joint> rig;
    std::vector<Influence> links;
    std::vector<Set::Image> paintings;
    std::vector<Clip> clips;
    CompanyHeader h;
    unsigned chest=CostumeJoints;
    std::array<V3,3> contact{};
#include "Crest.inl"
    static Asset read(const fs::path& file) {
        cgltf_data* raw=nullptr;
        cgltf_options options{};
        auto name=file.u8string();
        require(cgltf_parse_file(&options,name.c_str(),&raw)==cgltf_result_success,"Company parse");
        Asset data(raw,cgltf_free);
        require(raw->buffers_count==1&&!raw->buffers->uri&&
            cgltf_load_buffers(&options,raw,name.c_str())==cgltf_result_success&&
            cgltf_validate(raw)==cgltf_result_success,"Invalid company asset");
        return data;
    }
    static Matrix world(const cgltf_node* node){
        Matrix m;
        cgltf_node_transform_world(node,&m._11);
        return m;
    }
    void mesh(cgltf_node& item,bool mage){
        auto& obj=*item.mesh;
        const auto firstJoint=unsigned(rig.size());
        if(auto skin=item.skin){
            for(size_t i=0;i<skin->joints_count;i++){
                Matrix inv;
                require(cgltf_accessor_read_float(skin->inverse_bind_matrices,i,&inv._11,16),"Unbound costume");
                rig.push_back({skin->joints[i],inv});
            }
        }else{
            Joint part{&item};
            XMStoreFloat4x4(&part.inverse,XMMatrixIdentity());
            rig.push_back(part);
        }
        for(size_t j=0;j<obj.primitives_count;++j){
            auto& p=obj.primitives[j];
            auto attr=[&](cgltf_attribute_type kind){return cgltf_find_accessor(&p,kind,0);};
            auto pos=attr(cgltf_attribute_type_position),normal=attr(cgltf_attribute_type_normal);
            auto joint=attr(cgltf_attribute_type_joints);
            auto weights=attr(cgltf_attribute_type_weights);
            require(pos&&normal&&p.material&&p.type==cgltf_primitive_type_triangles,"Unsupported wardrobe surface");
            auto& m=p.material->pbr_metallic_roughness;
            auto& dye=m.base_color_texture;
            require(!dye.has_transform,"Bake the material UV transform before export");
            auto uv=cgltf_find_accessor(&p,cgltf_attribute_type_texcoord,dye.texture?dye.texcoord:0);
            float paint=-1;
            if(m.base_color_texture.texture){
                auto raw=Set::source(m.base_color_texture);
                require(!raw.empty()&&uv,"Missing portrait");
                auto it=std::find(paintings.begin(),paintings.end(),raw);
                paint=float(it-paintings.begin());
                if(it==paintings.end())paintings.push_back(std::move(raw));
            }
            std::string material=p.material->name?p.material->name:"";
            std::string name=item.name?item.name:"";
            std::string all=material+" "+name;
            std::transform(all.begin(),all.end(),all.begin(),[](char c){return char(tolower((unsigned char)c));});
            auto has=[&](const char* k){return all.find(k)!=std::string::npos;};
            const bool faceAtlas=has(".face.painted");
            bool opponent=name.find("V4 Target / Copperback native actor skin")==0;
            if(opponent){
                uint32_t ids[4]{};
                require(joint&&cgltf_accessor_read_uint(joint,0,ids,4),"Unbound costume");
                if(dressOpponent(material,Influence{{ids[0]+firstJoint},{1}}))continue;
            }
            if(faceAtlas)require(dye.texture&&dye.texcoord==1&&uv,"Missing FaceAtlas UV channel");
            float finish=has("face")?1.f:has("hair")?2.f:has("skin")?3.f:
                has("arrow")||has("shaft")||has("nock")||has("bowstring")?5.f:m.metallic_factor>.35f?4.f:0.f;
            if(has("oak stave"))finish=6;
            if(has("inset")||has("bowstring"))finish=7;
            if(has("shield boss")||has("metal brace"))finish=9;
            auto factor=m.base_color_factor;
            const unsigned start=unsigned(vertices.size());
            for(size_t i=0;i<pos->count;++i){
                Vertex v{};
                require(cgltf_accessor_read_float(pos,i,&v.pos.x,3)&&cgltf_accessor_read_float(normal,i,&v.normal.x,3)&&
                    (!uv||cgltf_accessor_read_float(uv,i,&v.uv.x,2)),"Bad cast vertex");
                v.color={factor[0],factor[1],factor[2],factor[3]};
                if(finish==6)v.uv={v.pos.x+item.translation[0],v.pos.y};
                if(opponent)v.color={.041f,.033f,.066f,1};
                if(has("swordblade"))v.color={.124f,.145f,.214f,1};
                if(has("swordfurniture"))v.color={.48f,.185f,.033f,1};
                if(faceAtlas)require(v.uv.x>=0&&v.uv.x<.25f&&v.uv.y>=.5f&&v.uv.y<=1,
                    "Face UV escaped the neutral expression cell");
                v.extra={12,paint,finish,mage?3.f:has("copperback")?2.f:(has("nia")||finish==7)?1.f:0.f};
                Influence skin{{firstJoint},{1}};
                if(item.skin){
                    require(joint&&weights&&cgltf_accessor_read_uint(joint,i,skin.joint,4)&&
                        cgltf_accessor_read_float(weights,i,skin.weight,4),"No cast weights");
                    for(auto& b:skin.joint){b+=firstJoint;require(b<rig.size(),"Unbound joint");}
                }else if(p.targets_count){
                    require(p.targets_count==83,"Expected baked bowstring");
                    skin.joint[0]=unsigned(rig.size());
                    rig.push_back({&item,rig[firstJoint].inverse,&p,i});
                }
                vertices.push_back(v);links.push_back(skin);
            }
            size_t total=p.indices?p.indices->count:pos->count;
            for(size_t i=0;i<total;i++)indices.push_back(start+uint32_t(p.indices?cgltf_accessor_read_index(p.indices,i):i));
        }
    }

    static std::vector<float> evaluate(cgltf_data* stage,cgltf_data* data,cgltf_animation& take,float t,bool recovery=false){
        std::vector<float> morph;
        for(size_t k=0;k<take.channels_count;++k){
            auto& c=take.channels[k];
            auto id=c.target_node-data->nodes;
            require(id>=0&&size_t(id)<stage->nodes_count,"Wrong actor channel");
            auto& node=stage->nodes[id];
            require(std::string(node.name)==c.target_node->name&&!node.has_matrix,"Mismatched rig names");
            auto& s=*c.sampler;
            require(s.interpolation==cgltf_interpolation_type_linear&&s.input->count,"Bad take interpolation");
            auto value=[&](size_t f){float v;require(cgltf_accessor_read_float(s.input,f,&v,1),"Key time");return v;};
            size_t a=0,b=s.input->count-1;
            while(a+1<b){auto mid=(a+b)/2;if(value(mid)<=t)a=mid;else b=mid;}
            float u=a==b?0:sat((t-value(a))/(value(b)-value(a)));
            // Copperback's prior swing crossed the runner's temple. Match-cut
            // an existing high guard (21) to the low recovery (26) in local
            // spine space: the pelvis, stance and weight transfer stay on the take.
            // The facing and torso recovery are now the Blender pass. Don't
            // replace them again when sampling the arm-specific clearance.
            if(recovery&&stage==data&&id>=68&&id<=82&&t>=20.f/24&&t<25.f/24){
                require(s.input->count==84&&stage->nodes_count>105&&
                    !strcmp(stage->nodes[82].name,"RightClavicle"),"Check opponent arm");
                a=20;b=25;
                u=gate(22.2f,25.f,t*24);
            }
            if(c.target_path==cgltf_animation_path_type_weights){
                auto count=s.output->count/s.input->count;
                morph.resize(count);
                for(size_t i=0;i<count;++i){
                    float x{},y{};
                    require(cgltf_accessor_read_float(s.output,a*count+i,&x,1)&&
                        cgltf_accessor_read_float(s.output,b*count+i,&y,1),"Bad draw string key");
                    morph[i]=x+(y-x)*u;
                }
                continue;
            }
            V4 x{},y{};
            require(cgltf_accessor_read_float(s.output,a,&x.x,4)&&cgltf_accessor_read_float(s.output,b,&y.x,4),"Actor key");
            auto from=XMLoadFloat4(&x),to=XMLoadFloat4(&y);
            if(c.target_path==cgltf_animation_path_type_rotation){
                auto q=XMQuaternionSlerp(from,to,u);
                XMStoreFloat4(&x,q);
                memcpy(node.rotation,&x,sizeof(V4));node.has_rotation=true;
            } else{
                XMStoreFloat4(&x,XMVectorLerp(from,to,u));
                if(c.target_path==cgltf_animation_path_type_translation){
                    memcpy(node.translation,&x,sizeof(V3));node.has_translation=true;
                }else{
                    require(c.target_path==cgltf_animation_path_type_scale,"Unknown actor channel");
                    memcpy(node.scale,&x,sizeof(V3));node.has_scale=true;
                }
            }
        }
        return morph;
    }
    // Read the current actor's bind-facing and the take's existing head key.
    // Correct only its look direction around the true joint. Use the parent's
    // motion for all translation. Keep a little of the original shoulder lean.
    static Matrix lookAtPivot(const Matrix& skinned,const Matrix& joint,bool nia,float frame){
        auto pivot=V3{joint._41,joint._42,-joint._43};
        auto m=XMLoadFloat4x4(&skinned);
        auto zero=XMVectorZero();
        auto face=XMVector3TransformNormal(point(nia?V3{.94f,0,.342f}:V3{.956f,0,.292f}),m);
        auto up=XMVector3TransformNormal(point({0,1,0}),m);
        V3 focus=nia?V3{1.68f,1.61f,.35f}:V3{.94f,1.61f,-.08f};
        if(!nia&&frame>=23)focus=V3{.94f,1.61f,-.08f}+V3{1.07f,-.04f,.31f}*gate(23,36,frame);
        if(frame>=60)focus=focus+V3{4.12f,-.03f,-.28f}*gate(60,79,frame);
        auto aim=unit(focus-pivot);
        // Do not transfer the entire turn into the neck while passing the target.
        aim.y=std::clamp(aim.y,-.145f,.16f);
        auto relative=XMMatrixLookToLH(zero,face,up)*
            XMMatrixTranspose(XMMatrixLookToLH(zero,point(aim),point({0,1,0})));
        auto rot=XMQuaternionNormalize(XMQuaternionRotationMatrix(relative));
        float arc=2*acosf(std::clamp(fabsf(XMVectorGetW(rot)),0.f,1.f));
        float share=std::min(.91f,XMConvertToRadians(46.f)/std::max(arc,.0001f));
        auto adjust=XMMatrixRotationQuaternion(XMQuaternionSlerp(XMQuaternionIdentity(),rot,share));
        Matrix out;
        XMStoreFloat4x4(&out,m*XMMatrixTranslation(-pivot.x,-pivot.y,-pivot.z)*
            adjust*XMMatrixTranslation(pivot.x,pivot.y,pivot.z));
        return out;
    }
#include "Flare.inl"
    // The paired source framed the reaction from the waist up. In the new
    // full-height reverse the dangling prop crosses the floor. Rotate the
    // complete grip about the actual wrist; don't shorten the prop or float
    // the actor to compensate for a pose that was designed for a close-up.
    XMMATRIX reactionGrip(cgltf_data* stage,float key){
        if(key<=24||key>=65)return XMMatrixIdentity();
        auto w=world(stage->nodes+79),m=world(stage->nodes+104);
        V3 pivot{w._41,w._42,w._43};
        float distalSq=0;
        V3 axis{};
        auto mesh=stage->nodes[104].mesh;
        require(mesh!=nullptr,"Lost Copperback prop");
        for(size_t i=0;i<mesh->primitives_count;i++){
            const auto& part=mesh->primitives[i];
            for(size_t j=0;j<part.attributes_count;j++){
                auto a=part.attributes[j];
                if(a.type!=cgltf_attribute_type_position)continue;
                for(size_t k=0;k<a.data->count;k++){
                    V3 p{};
                    require(cgltf_accessor_read_float(a.data,k,&p.x,3),"Missing prop point");
                    auto dir=position(XMVector3TransformCoord(point(p),XMLoadFloat4x4(&m)))-pivot;
                    if(dot(dir,dir)>distalSq){distalSq=dot(dir,dir);axis=dir;}
                }
            }
        }
        require(distalSq>.1f,"No distal prop point");
        auto original=unit(axis);
        float wide=gate(42,48,key)*(1-gate(50,55,key));
        float sweep=1.64f*gate(48,54,key);
        auto horizontal=unit(V3{original.x,0,original.z}*(1-wide)+V3{cosf(sweep),0,sinf(sweep)}*wide);
        auto y=std::max(original.y,std::clamp((.155f-pivot.y)/sqrtf(distalSq),-.92f,0.f));
        auto fixed=horizontal*sqrtf(1-y*y)+V3{0,y,0};
        float angle=acosf(std::clamp(dot(original,fixed),-1.f,1.f));
        auto spin=cross(original,fixed);
        if(dot(spin,spin)<.0000001f)return XMMatrixIdentity();
        return XMMatrixTranslation(-pivot.x,-pivot.y,-pivot.z)*
            XMMatrixRotationAxis(point(spin),angle*gate(24,26,key)*(1-gate(58,65,key)))*
            XMMatrixTranslation(pivot.x,pivot.y,pivot.z);
    }
    void action(cgltf_data* stage,cgltf_data* source,const char* name,float hz,unsigned count,unsigned first){
        auto anim=std::find_if(source->animations,source->animations+source->animations_count,
            [&](auto& a){return a.name&&std::string(a.name)==name;});
        require(anim!=source->animations+source->animations_count&&rig.size()<=CostumeJoints,"Missing take or joints");
        auto& clip=clips.emplace_back();
        clip.info={count,uint32_t(rig.size()),first,uint32_t(indices.size())-first,hz};
        printf("%s: %u joint channels, %u source samples, %u triangles\n",name,clip.info.joints,count,clip.info.count/3);
        for(unsigned f=0;f<count;++f){
            auto morph=evaluate(stage,source,*anim,f/hz);
            if(stage!=source&&std::string(name)=="TntTurn")cabriole(stage,source,f/hz-.30f);
            auto arm=stage==source&&f>=80&&f<=100;
            XMMATRIX transfer=XMMatrixIdentity();
            if(arm){
                // Carry the original prop along with its wrist, including any
                // keyed twist. Its source transform is an independent track.
                auto prior=world(stage->nodes+79);
                evaluate(stage,source,*anim,f/hz,true);
                auto next=world(stage->nodes+79);
                transfer=XMMatrixInverse(nullptr,XMLoadFloat4x4(&prior))*XMLoadFloat4x4(&next);
            }
            auto grip=stage==source?reactionGrip(stage,1+24*f/hz):XMMatrixIdentity();
            for(auto& bone:rig){
                auto pose=world(bone.node);
                auto x=XMLoadFloat4x4(&pose);
                if(arm&&bone.node==stage->nodes+104)x=x*transfer;
                if(stage==source&&(bone.node==stage->nodes+79||bone.node==stage->nodes+104))x=x*grip;
                if(bone.stringMesh){
                    auto& p=*bone.stringMesh;
                    require(p.targets_count==morph.size(),"Wrong string morph");
                    V3 offset{};
                    for(size_t k=0;k<p.targets_count;++k)if(morph[k]>0){
                        auto& target=p.targets[k];
                        auto attr=std::find_if(target.attributes,target.attributes+target.attributes_count,
                            [](auto& a){return a.type==cgltf_attribute_type_position;});
                        V3 d{};
                        require(attr!=target.attributes+target.attributes_count&&
                            cgltf_accessor_read_float(attr->data,bone.vertex,&d.x,3),"Bad string delta");
                        offset=offset+d*morph[k];
                    }
                    x=XMMatrixTranslationFromVector(point(offset))*x;
                }
                XMStoreFloat4x4(&clip.palette.emplace_back(),XMLoadFloat4x4(&bone.inverse)*x*XMMatrixScaling(1,1,-1));
                if(stage==source&&(bone.node==stage->nodes||bone.node==stage->nodes+32)){
                    auto& key=clip.palette.back();
                    key=lookAtPivot(key,pose,bone.node!=stage->nodes,1+24*f/hz);
                }
            }
            // Animation and camera use the same right -> left handed conversion.
            if(f%int(hz/4)==0||f==count-1){
                printf("t=%.3f ",f/hz);
                for(auto id:stage==source?std::vector<int>{0,32,67,84,106,123}:std::vector<int>{}){
                    auto w=world(stage->nodes+id);printf("%d(%.2f %.2f %.2f) ",id,w._41,w._42,-w._43);
                }
                if(stage!=source)for(size_t i=0;i<stage->nodes_count;i++){
                    auto& n=stage->nodes[i];
                    if(strcmp(n.name,"RightHandSocket")&&strcmp(n.name,"Head"))continue;
                    auto w=world(&n);printf("%s(%.2f %.2f %.2f) ",n.name,w._41,w._42,-w._43);
                }
                printf("\n");
            }
        }
    }

    // The title costume has a raised gemstone, not the tunic from the motion
    // source. After release, pin the whole rigid prop to that moving feature.
    // Never edit the archer's rig, her draw, or the contact in the game.
    void followGem(){
        auto& take=clips.front();
        auto n=take.info.joints;
        require(chest<n&&take.info.hz==96&&take.info.frames>=220,"Missing gem pose");
        std::vector<bool> moves(n);
        for(size_t i=0;i<vertices.size();i++)if(vertices[i].extra.z==5){
            auto id=links[i].joint[0];
            require(id<n&&links[i].weight[0]>.999f,"Invalid flight rig");
            moves[id]=true;
        }
        moves[n-1]=true;
        auto apply=[](const Matrix& m,V3 local){
            V3 v;XMStoreFloat3(&v,XMVector3TransformCoord(point(local),XMLoadFloat4x4(&m)));
            return v;
        };
        auto gem=[&](unsigned i){return apply(take.palette[i*n+chest],broochPosition);};
        constexpr unsigned launch=4*41,arrive=4*48;
        for(unsigned i=launch;i<4*53;i++){
            const unsigned base=i*n;
            auto tip=apply(take.palette[base+n-1],{0,0,-.59f});
            auto ideal=gem(std::max(i,arrive));
            float flight=sat((i-float(launch))/(arrive-launch));
            auto at=apply(take.palette[launch*n+n-1],{0,0,-.59f});
            auto d=at+(ideal-at)*flight-tip;
            for(unsigned j=0;j<n;++j)if(moves[j]){
                auto& b=take.palette[base+j];b._41+=d.x;b._42+=d.y;b._43+=d.z;
            }
        }
        auto p=gem(arrive);contact[0]={p.x,p.y,-p.z};
    }
    Response response;
    void markReceiver(cgltf_data* data){
        require(rig.size()<=response.part.size()&&chest<rig.size(),"Receiver skin incomplete");
        response.brooch=chest;
        for(unsigned j=0;j<rig.size();j++){
            auto* node=rig[j].node;
            auto has=[&](const char* name){
                for(auto p=node;p;p=p->parent)if(p->name&&!strcmp(p->name,name))return true;
                return false;
            };
            if(has("V4 Target / Copperback battlefield sword"))response.part[j]=Region::Chest;
            else if(has("Player.TurnaroundRig.001"))
                response.part[j]=has("Neck")?Region::Visor:has("Spine")?Region::Chest:Region::Stance;
        }
        require(response.part[chest]==Region::Chest&&data->skins_count==3,"Receiver turned into a different actor");
    }
    // Blender has authored world-space correction tracks. Each node may be
    // exported in its own action. Sample all of them at the same wall time.
    void readReaction(){
        auto a=read(L"GY31/Authoring/Receiver.glb");
        require(a->nodes_count==3&&a->animations_count,"Missing reaction take");
        cgltf_node* channels[3]{};
        constexpr const char* labels[]={"Relay.Stance","Relay.Chest","Relay.Visor"};
        for(size_t n=0;n<3;++n){
            auto& node=a->nodes[n];
            for(int k=0;k<3;k++)if(node.name&&!strcmp(node.name,labels[k]))channels[k]=&node;
        }
        Clip clip;
        clip.info={196,3,0,0,30};
        auto flip=XMMatrixScaling(1,1,-1);
        for(unsigned f=0;f<clip.info.frames;f++){
            for(size_t i=0;i<a->animations_count;i++)
                evaluate(a.get(),a.get(),a->animations[i],f/clip.info.hz);
            for(auto* node:channels){
                require(node,"Missing reaction layer");
                auto m=world(node);
                XMStoreFloat4x4(&clip.palette.emplace_back(),flip*XMLoadFloat4x4(&m)*flip);
            }
        }
        clips.push_back(std::move(clip));
    }
    void write(const fs::path& dir){
        fs::path source=L"Res/Model/Character";
        auto set=source/L"AdventurerBefore/WayfarerNiaV4Stage";
        auto pair=read(set/L"Wayfarer-Nia-V4-Copperback.glb");
        auto mage=read(source/L"Tnt/tnt-packed-game.glb");
        auto motion=read(source/L"Tnt/tnt-motion.glb");
        auto dress=[&](cgltf_data* asset,bool isMage){
            rig.clear();
            for(size_t k=0;k<asset->nodes_count;k++){
                auto& n=asset->nodes[k];if(!n.mesh)continue;
                std::string id=n.name;
                if(id=="Stage floor"||id.find("Dim floor edge")==0)continue;
                mesh(n,isMage);
            }
            // World-space cue tracks share the animation sample and coordinate
            // conversion with the skinned surface. No inferred screen points.
            auto marker=[&](const char* name){
                auto end=asset->nodes+asset->nodes_count;
                auto at=std::find_if(asset->nodes,end,[&](auto& n){return n.name&&!strcmp(n.name,name);});
                require(at!=end,"Missing company cue");
                Joint j{at};
                XMStoreFloat4x4(&j.inverse,XMMatrixIdentity());
                rig.push_back(j);
            };
            if(isMage)marker("RightHandSocket");
            else {marker("Brass shield boss");marker("Aether arrow / nock - flight - Warden");}
        };
        dress(pair.get(),false);
        markReceiver(pair.get());
        action(pair.get(),pair.get(),"Scene",96,333,0);
        auto first=uint32_t(indices.size());
        dress(mage.get(),true);
        action(mage.get(),motion.get(),"TntTurn",120,265,first);
        action(mage.get(),motion.get(),"TntCast",60,70,first);
        std::ifstream impacts(set/L"Wayfarer-Nia-V4-Copperback.impact.txt");
        std::string tag;
        impacts>>tag;
        require(tag=="ISEKAI_V4_NATIVE_RIG_ARROW_IMPACT_V2","Unknown cast contact version");
        for(auto& p:contact)require(bool(impacts>>p.x>>p.y>>p.z),"Missing contact");
        followGem();
        readReaction();
        auto dst=dir/L"Company.ibf";
        require(!fs::exists(dst)||!(GetFileAttributesW(dst.c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"Unexpected redirect");
        Stream out(dst.c_str(),L"wb");
        h.vertices=unsigned(vertices.size());h.indices=unsigned(indices.size());h.images=unsigned(paintings.size());h.clips=unsigned(clips.size());
        require(h.images<=16&&h.clips==unsigned(ReelRole::Count),"Wrong costume or cast");
        out.push(&h);
        out.push(contact.data(),contact.size());
        out.push(&response);
        out.push(vertices.data(),vertices.size());out.push(indices.data(),indices.size());
        out.push(links.data(),links.size());
        for(auto& clip:clips){
            out.push(&clip.info);out.push(clip.palette.data(),clip.palette.size());
        }
        for(auto& p:paintings){auto size=unsigned(p.size());out.push(&size);out.push(p.data(),p.size());}
        printf("Company: %u vertices, %u textures; %lld bytes\n",h.vertices,h.images,_ftelli64(out.f));
        out.close();
    }
};
} // namespace isekai::dawn::bake
