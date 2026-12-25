// Read-only offline scenery baker. It has no dependency on the engine renderer.
#define CGLTF_IMPLEMENTATION
#pragma warning(push,0)
#include "../Res/cgltf.h"
#pragma warning(pop)
#include "../IsekaiSiegeTestMaps.h"
#include "../IsekaiCastleLadderArt.h"
#include "SetFormat.h"
#include <map>

namespace isekai::dawn::bake {
static_assert(sizeof(SetPiece)==624);
struct Set:Geometry {
    using Image=std::vector<unsigned char>;
    std::vector<std::array<Image,setLayers>> materials;
    std::map<std::wstring,std::shared_ptr<cgltf_data>> cache;
    std::size_t gltfCount=0,primCount=0;
    SetHeader h;
    static Image source(cgltf_texture_view v){
        if(!v.texture||!v.texture->image||!v.texture->image->buffer_view)return {};
        auto buf=v.texture->image->buffer_view;
        auto bytes=cgltf_buffer_view_data(buf);
        require(bytes&&buf->size<=8192*1024,"Bad set paint");
        return {bytes,bytes+buf->size};
    }
    float layer(const cgltf_material* p){
        if(!p)return -1;
        const auto& m=p->pbr_metallic_roughness;
        auto diffuse=source(m.base_color_texture);
        if(diffuse.empty())return -1;
        std::array<Image,setLayers> dyes={std::move(diffuse),source(p->normal_texture),source(m.metallic_roughness_texture)};
        for(size_t n=0;n<materials.size();++n)if(materials[n]==dyes)return float(n);
        require(materials.size()<setCols*setCols,"Set atlas full");
        materials.push_back(std::move(dyes));
        return float(materials.size()-1);
    }
    void exhibit(const SetPiece& entry,XMMATRIX world) {
        auto full=fs::path(entry.source).lexically_normal();
        require(full.is_relative()&&*full.begin()==L"Res"&&full.extension()==L".glb","Unexpected set asset");
        auto& object=cache[full.wstring()];
        if(!object){
            cgltf_options o{};
            cgltf_data* data=nullptr;
            auto name=full.u8string();
            require(cgltf_parse_file(&o,name.c_str(),&data)==cgltf_result_success,"Cannot open set asset");
            object.reset(data,cgltf_free);
            require(data->buffers_count==1&&data->buffers[0].uri==nullptr&&
                cgltf_load_buffers(&o,data,name.c_str())==cgltf_result_success&&
                cgltf_validate(data)==cgltf_result_success,"Not a self-contained city mesh");
        }
        ++gltfCount;
        for(cgltf_size i=0;i<object->nodes_count;i++){
            const auto& node=object->nodes[i];
            if(!node.mesh)continue;
            Matrix pose;
            cgltf_node_transform_world(&node,&pose._11);
            const auto xform=XMLoadFloat4x4(&pose)*world;
            const auto inv=XMMatrixTranspose(XMMatrixInverse(nullptr,xform));
            for(size_t j=0;j<node.mesh->primitives_count;j++){
                auto& mesh=node.mesh->primitives[j];
                auto pos=cgltf_find_accessor(&mesh,cgltf_attribute_type_position,0);
                auto n=cgltf_find_accessor(&mesh,cgltf_attribute_type_normal,0);
                auto uv=cgltf_find_accessor(&mesh,cgltf_attribute_type_texcoord,0);
                require(mesh.type==cgltf_primitive_type_triangles&&pos&&n&&mesh.material,"Unsupported building surface");
                const auto& m=mesh.material->pbr_metallic_roughness;
                const auto base=uint32_t(vertices.size());
                const auto id=layer(mesh.material);
                auto& dye=m.base_color_factor;
                for(cgltf_size k=0;k<pos->count;k++){
                    V3 p{},normal{};
                    V2 tex{};
                    require(cgltf_accessor_read_float(pos,k,&p.x,3)&&cgltf_accessor_read_float(n,k,&normal.x,3)&&
                        (!uv||cgltf_accessor_read_float(uv,k,&tex.x,2)),"Invalid city vertex");
                    vertices.push_back({position(XMVector3TransformCoord(point(p),xform)),
                        unit(position(XMVector3TransformNormal(point(normal),inv))),tex,
                        {dye[0],dye[1],dye[2],dye[3]},{7,id,m.roughness_factor,m.metallic_factor}});
                }
                auto total=mesh.indices?mesh.indices->count:pos->count;
                for(cgltf_size k=0;k<total;k++)
                    indices.push_back(base+uint32_t(mesh.indices?cgltf_accessor_read_index(mesh.indices,k):k));
            }
        }
    }
    void structure(const SetPiece& p,XMMATRIX world) {
        ++primCount;
        PrimitiveMeshBuildDesc d;
        d.kind=PrimitiveMeshKind(p.shape);
        auto shape=PrimitiveMeshFactory::Build(d);
        auto inv=XMMatrixTranspose(XMMatrixInverse(nullptr,world));
        auto base=uint32_t(vertices.size());
        for(auto& v:shape.vertices){
            auto pt=position(XMVector3TransformCoord(point(v.position),world));
            vertices.push_back({pt,unit(position(XMVector3TransformNormal(point(v.normal),inv))),
                v.texcoord,p.color,{8,float(p.shape),0,0}});
        }
        for(auto i:shape.indices)indices.push_back(base+i);
    }
    void land(){
        using namespace IsekaiSiegeTestMaps;
        constexpr float pitch=IsekaiCastleMap::kFieldSpacing;
        const auto base=uint32_t(vertices.size());
        constexpr int nx=420,nz=432;
        for(int j=0;j<nz;j++)for(int i=0;i<nx;i++){
            float x=(i-210)*pitch,z=(j-156)*pitch;
            const auto height=[](float u,float v){return Height(Map::City,u,v);};
            const auto slopes=V3{height(x-.5f,z)-height(x+.5f,z),1,height(x,z-.5f)-height(x,z+.5f)};
            auto w=Weights(Map::City,x,z);
            vertices.push_back({{x,height(x,z),z},unit(slopes),{x,z},
                {w.grass,w.compactedTrack,w.exposedStone,w.courtSetts},{9,0,0,0}});
            if(i&&j){
                uint32_t k=base+j*nx+i;
                indices.insert(indices.end(),{k-nx-1,k-1,k,k-nx-1,k,k-nx});
            }
        }
    }
    // A ladder is one rotating object, not 18 independently identified cubes.
    // A packet may flip a symmetric beam end-for-end on even a tiny slope.
    // The ordered crosspieces always run from foot to head, unlike that axis.
    struct Assembly {
        std::vector<SetPiece> bind;
        std::vector<FixturePose> poses;
        void sample(const SetPiece* parts,size_t count,int nearBar,int farBar,float offset){
            auto center=[&](int i){
                auto& m=parts[i].world;
                return V3{m._41-IsekaiCastleMap::kWorldOriginX,m._42,m._43};
            };
            V3 step=center(farBar)-center(nearBar);
            V3 foot=center(nearBar)-step*offset;
            auto q=XMQuaternionRotationAxis(XMVectorSet(1,0,0,0),atan2f(step.y,-step.z));
            FixturePose pose{};
            XMStoreFloat4(&pose.rotation,q);pose.origin=foot;
            poses.push_back(pose);
            auto world=XMMatrixRotationQuaternion(q)*XMMatrixTranslationFromVector(point(foot));
            const auto inverse=XMMatrixInverse(nullptr,world);
            const bool first=bind.empty();
            for(size_t i=0;i<count;++i){
                const auto& part=parts[i];
                auto m=XMLoadFloat4x4(&part.world)*XMMatrixTranslation(-IsekaiCastleMap::kWorldOriginX,0,0);
                if(first){
                    bind.push_back(part);
                    XMStoreFloat4x4(&bind.back().world,m*inverse);
                }
                auto expected=XMLoadFloat4x4(&bind[i].world)*world;
                require(XMVector3NearEqual(expected.r[3],m.r[3],XMVectorReplicate(.002f)),
                    "Ladder part separated from its root");
            }
        }
    };
    void write(const fs::path& dir){
        Stream input((dir/L"field/city-v1.placements").c_str(),L"rb");
        struct Track { SetPiece model; std::vector<Matrix> worlds; };
        std::vector<Track> objects;
        std::map<std::pair<std::string,unsigned>,size_t> ids;
        std::vector<float> times;
        std::vector<SetPiece> entries;
        std::array<Assembly,2> ladders,racks;
        // Recover each source assembly before the fallback anonymous matcher.
        for(float second;fread(&second,4,1,input.f)==1;){
            uint32_t count{};
            require(fread(&count,4,1,input.f)&&count<5000&&
                (times.empty()||second>times.back())&&times.size()<128,"Invalid city timeline");
            input.pull(entries,count);
            times.push_back(second);
            for(unsigned wing=0;wing<ladders.size();++wing){
                const auto& route=IsekaiCastleMap::kClimbingRoutes[wing];
                const auto span=IsekaiCastleMap::LadderArtTipDelta(wing,0);
                auto start=std::find_if(entries.begin(),entries.end(),[&](auto& e){
                    return e.shape==0&&!e.instance&&fabsf(e.world._41-IsekaiCastleMap::kWorldOriginX-
                        route.foot.x+1.11f)<.002f&&fabsf(e.size.y+span.z)<.002f;
                });
                require(entries.end()-start>=18,"Missing ladder");
                // VisitLadderTimber: three rails, then bars 1..15 of 16.
                for(int j=0;j<18;++j)require(!start[j].instance&&start[j].shape==0&&
                    fabsf(start[j].size.x-(j<3?.11f:.075f))<.001f,"Unexpected ladder topology");
                ladders[wing].sample(&*start,18,3,17,1.f/14);
                auto end=start+18;
                if(entries.end()-end>=6&&fabsf(end->size.y-2.28f)<.001f){
                    // The transport rack stays level while the ladder pivots.
                    racks[wing].sample(&*end,6,1,0,0);
                    end+=6;
                }else racks[wing].poses.push_back({});
                entries.erase(start,end);
            }
            std::map<std::string,unsigned> occurrences;
            for(const auto& entry:entries){
                std::string key;
                if(entry.instance){
                    key="mesh:"+std::to_string(entry.instance);
                    key.append(reinterpret_cast<const char*>(entry.source),sizeof(entry.source));
                }else{
                    key.append(reinterpret_cast<const char*>(&entry.color),sizeof(entry.color));
                    key.append(reinterpret_cast<const char*>(&entry.size),sizeof(entry.size));
                    key.append(reinterpret_cast<const char*>(&entry.shape),sizeof(entry.shape));
                }
                auto [it,added]=ids.emplace(std::make_pair(key,occurrences[key]++),objects.size());
                if(added)objects.push_back({entry,{}});
                auto& track=objects[it->second];
                track.worlds.resize(times.size());
                track.worlds.back()=entry.world;
            }
        }
        require(!times.empty()&&times.front()<=20.4f&&times.back()>=60.92f,"Incomplete siege");
        h.samples=uint32_t(times.size());h.sampleTime=times.front();
        std::vector<FixturePose> keys;
        auto bakeAssembly=[&](const Assembly& group){
            require(!group.bind.empty()&&group.poses.size()==times.size(),"Incomplete assembly");
            auto first=vertices.size();
            for(auto& timber:group.bind)structure(timber,XMLoadFloat4x4(&timber.world));
            for(auto i=first;i<vertices.size();++i)vertices[i].extra.x=17+float(h.moving*2);
            keys.insert(keys.end(),group.poses.begin(),group.poses.end());
            ++h.moving;
        };
        for(const auto& ladder:ladders)bakeAssembly(ladder);
        for(const auto& rack:racks)bakeAssembly(rack);
        for(auto& track:objects){
            auto& entry=track.model;
            track.worlds.resize(times.size());
            const bool moving=std::any_of(track.worlds.begin(),track.worlds.end(),[&](auto& m){
                return memcmp(&m,&entry.world,sizeof(Matrix))!=0;
            });
            auto world=XMLoadFloat4x4(&entry.world)*XMMatrixTranslation(-IsekaiCastleMap::kWorldOriginX,0,0);
            if(moving){
                require(h.moving<MaxFixtures,"Too many moving fixtures");
                auto name=fs::path(entry.source).filename();
                if(name==L"cloudbreak_curtain_breach_intact.glb")h.westPanel=h.moving;
                if(name==L"arc_catapult_arm.glb"&&entry.world._43<0)h.throwArm=h.moving;
                XMVECTOR scale,rotation,origin;
                require(XMMatrixDecompose(&scale,&rotation,&origin,world),"Invalid fixture bind pose");
                world=XMMatrixScalingFromVector(scale);
                for(const auto& key:track.worlds){
                    FixturePose pose{};
                    if(key._44!=0){
                        auto location=XMLoadFloat4x4(&key)*XMMatrixTranslation(-IsekaiCastleMap::kWorldOriginX,0,0);
                        XMVECTOR current;
                        require(XMMatrixDecompose(&current,&rotation,&origin,location)&&
                            XMVector3NearEqual(scale,current,XMVectorReplicate(.001f)),"Non-rigid fixture");
                        XMStoreFloat4(&pose.rotation,rotation);
                        XMStoreFloat3(&pose.origin,origin);
                    }
                    keys.push_back(pose);
                }
            }
            size_t first=vertices.size();
            if(entry.shape==UINT32_MAX)exhibit(entry,world);
            else structure(entry,world);
            if(moving){
                for(auto i=first;i<vertices.size();++i)vertices[i].extra.x+=9+float(h.moving*2);
                ++h.moving;
            }
        }
        require(h.westPanel<h.moving&&h.throwArm<h.moving,"Missing siege cues");
        land();
        h.verts=uint32_t(vertices.size());h.indices=uint32_t(indices.size());h.images=uint32_t(materials.size());
        auto path=dir/L"MistbankSet.ibf";
        require(!fs::exists(path)||!(GetFileAttributesW(path.c_str())&FILE_ATTRIBUTE_REPARSE_POINT),"Unsafe output");
        Stream out(path.c_str(),L"wb");
        out.push(&h);
        out.push(vertices.data(),vertices.size());
        out.push(indices.data(),indices.size());
        for(auto& m:materials)for(auto& bytes:m){
            uint32_t length=uint32_t(bytes.size());out.push(&length);
            out.push(bytes.data(),bytes.size());
        }
        out.push(times.data(),times.size());
        out.push(keys.data(),keys.size());
        printf("Moving fixtures: %u, %u keys from %.2f to %.2f s\n",h.moving,h.samples,times.front(),times.back());
        printf("Set @ %.2f: %zu buildings/%zu distinct, %zu fixtures; %u paints; %u verts, %u tris; %lld bytes\n",
            h.sampleTime,gltfCount,cache.size(),primCount,h.images,h.verts,h.indices/3,_ftelli64(out.f));
    }
};
} // namespace isekai::dawn::bake
