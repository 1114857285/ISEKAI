#pragma once
// Source observations only. Do not infer renderers or material ownership from dependency lists.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace NiagaraT3d {
inline std::string Between(const std::string& text, const std::string& start, char end) {
    auto at = text.find(start);
    if (at == std::string::npos) return {};
    at += start.size();
    const auto to = text.find(end, at);
    return to == std::string::npos ? std::string{} : text.substr(at, to - at);
}
struct Renderer {
    std::string type, material, facing, alignment, sort;
    std::map<std::string, std::string> meshes, materialOverrides;
    int columns = 1, rows = 1;
    bool enabled = true, validGrid = true, dynamicMaterial = false, overrideMaterials = false;
    bool simpleMeshBinding = true, standardParticleColor = true, standardParticleSize = true;
    int blendFrames = -1; // absent is not evidence of an authored true/false value.
};
inline std::string Leaf(std::string value) {
    const auto pos=value.find_last_of(":.");
    return pos==value.npos ? value : value.substr(pos+1);
}
struct Version { std::string guid, rendererList, updateScript, gpuScript; bool compute=false; };
// Known scalar pins of Epic's SubUVAnimation module. Read byte offsets from this
// export, not RegisteredTypeIndex (engine-version-local) or global text order.
struct SubUV {
    std::map<std::string,uint32_t> words;
    std::map<std::string,unsigned> typeIds;
    bool conflict = false;
    void Read(const std::string& line) {
        const auto blob=line.find("ParameterData=("), sorted=line.find("SortedParameterOffsets=(");
        if (blob==line.npos || sorted==line.npos || sorted>=blob) return;
        std::vector<std::pair<std::string,size_t>> wanted;
        size_t at=sorted, need=0;
        while ((at=line.find("(Offset=",at))!=line.npos && at<blob) {
            at+=8; size_t offset=0;
            auto n=std::from_chars(line.data()+at,line.data()+blob,offset);
            if (n.ec!=std::errc{} || offset>1024*1024 || line.compare(n.ptr-line.data(),7,",Name=\"")!=0) continue;
            const size_t begin=(n.ptr-line.data())+7,end=line.find('"',begin);
            if (end==line.npos || end>=blob) break;
            auto id=line.substr(begin,end-begin); at=end;
            const auto pin=id.find(".SubUVAnimation.");
            if (pin==id.npos) {
                const auto ends=[&](std::string_view suffix){return id.size()>=suffix.size() && id.compare(id.size()-suffix.size(),suffix.size(),suffix)==0;};
                if (!(ends(".SpawnRate.SpawnRate") || ends(".SpawnBurst_Instantaneous.Spawn Count") ||
                    ends(".SpawnBurst_Instantaneous.Spawn Time") || ends(".EmitterState.Loop Duration") ||
                    ends(".SystemState.Loop Duration"))) continue;
                const auto marker=end+1;
                constexpr std::string_view fieldType=",TypeDefHandle=(RegisteredTypeIndex=";
                if (line.compare(marker,fieldType.size(),fieldType)!=0) continue;
                unsigned type=0;
                const auto rr=std::from_chars(line.data()+marker+fieldType.size(),line.data()+blob,type);
                if (rr.ec!=std::errc{} || rr.ptr==line.data()+blob || *rr.ptr!=')') continue;
                auto [ti,added]=typeIds.emplace(id,type);
                if (!added && ti->second!=type) conflict=true;
            } else {
                auto field=id.substr(pin+16);
                if (field!="Start Frame" && field!="End Frame" && field!="SubUV Loop Count") continue;
            }
            wanted.emplace_back(id,offset); need=(std::max)(need,offset+4);
        }
        if (!need) return;
        std::vector<uint8_t> bytes; bytes.reserve(need);
        const char* pos=line.data()+blob+15;
        const char* end=line.data()+line.size();
        while (pos<end && bytes.size()<need) {
            unsigned integer=0; auto b=std::from_chars(pos,end,integer);
            if (b.ec!=std::errc{} || integer>255 || b.ptr==end || (*b.ptr!=',' && *b.ptr!=')')) return;
            bytes.push_back(static_cast<uint8_t>(integer)); pos=b.ptr+1;
            if (*b.ptr==')') break;
        }
        if (bytes.size()<need) return;
        for (const auto& [id,i]:wanted) {
            const uint32_t w=bytes[i]|(uint32_t(bytes[i+1])<<8)|(uint32_t(bytes[i+2])<<16)|(uint32_t(bytes[i+3])<<24);
            const auto [it,added]=words.emplace(id,w);
            if (!added && it->second!=w) conflict=true;
        }
    }
    bool Range(const std::string& emitter,int& first,int& last,float& loops) const {
        if (conflict) return false;
        const auto base="Constants."+emitter+".SubUVAnimation.";
        auto a=words.find(base+"Start Frame"),b=words.find(base+"End Frame"),c=words.find(base+"SubUV Loop Count");
        if (a==words.end() || b==words.end() || c==words.end() || b->second>65535 || a->second>b->second) return false;
        first=static_cast<int>(a->second); last=static_cast<int>(b->second);
        std::memcpy(&loops,&c->second,4); return std::isfinite(loops) && loops>0;
    }
};
struct Pin {
    std::string id, peer, peerId;
    bool Matches(const Pin& other,const std::string& local,const std::string& remote) const {
        return !id.empty() && !other.id.empty() && peer==remote && peerId==other.id &&
            other.peer==local && other.peerId==id;
    }
};
struct GraphNode {
    std::string type, func, display, usage;
    bool unsafe=false, probabilityOff=false, disabled=false;
    std::map<std::string,std::string> literals;
    std::map<std::string,Pin> pins;
    void Read(const std::string& line) {
        if (line.rfind("FunctionScript=",0)==0) func=Between(line,"NiagaraScript'",'\'');
        else if (line.rfind("FunctionDisplayName=",0)==0) display=Between(line,"\"",'"');
        else if (line.rfind("ScriptType=",0)==0) usage=line.substr(11);
        else if (line.rfind("EnabledState=",0)==0 && line!="EnabledState=Enabled") { unsafe=true; disabled=line=="EnabledState=Disabled"; }
        else if ((line.rfind("DesiredEnabledState=",0)==0 && line!="DesiredEnabledState=Enabled") ||
                 line=="bIsNodeEnabled=False" || line=="bEnabled=False") unsafe=true;
        else if (line.rfind("CustomProperties Pin (",0)==0) {
            const auto name=Between(line,"PinName=\"",'"');
            if (line.find("LinkedTo=")==line.npos && line.find("bOrphanedPin=True")==line.npos &&
                line.find("DefaultValue=\"")!=line.npos)
                literals[name]=Between(line,"DefaultValue=\"",'"');
            if (name=="Use Spawn Probability") {
                probabilityOff=line.find(",DefaultValue=\"false\"")!=line.npos && line.find("LinkedTo=")==line.npos;
                if (!probabilityOff) unsafe=true;
            }
            if (name!="Out" && name!="InputMap" && name!="OutputMap" && name!="Input") {
                if (line.find("LinkedTo=")!=line.npos || name.find("SpawnRate")!=name.npos) unsafe=true;
                return;
            }
            if (line.find("NiagaraParameterMap'")==line.npos || line.find("bOrphanedPin=True")!=line.npos) return;
            auto links=Between(line,"LinkedTo=(",')');
            if (!links.empty() && links.back()==',') links.pop_back();
            const auto space=links.find(' ');
            if (space==links.npos || links.find(',')!=links.npos) return;
            pins[name]={Between(line,"PinId=",','),links.substr(0,space),links.substr(space+1)};
        }
    }
};
struct Script {
    struct Curve {
        std::vector<float> lut;
        float minTime=0, maxTime=1, invTime=1, last=127;
        bool invalid=false;
        void Read(const std::string& line) {
            const auto eq=line.find('=');
            if(eq==line.npos) return;
            const auto key=line.substr(0,eq);
            if(key!="LUTMinTime" && key!="LUTMaxTime" && key!="LUTInvTimeRange" && key!="LUTNumSamplesMinusOne" &&
                key!="bUseLUT" && key.rfind("ShaderLUT(",0)!=0) return;
            const auto val=line.substr(eq+1);
            if(key=="bUseLUT"){invalid|=val!="True";return;}
            float f=0; const auto p=std::from_chars(val.data(),val.data()+val.size(),f);
            if(p.ec!=std::errc{} || p.ptr!=val.data()+val.size() || !std::isfinite(f)){invalid=true;return;}
            if(key=="LUTMinTime") minTime=f;
            else if(key=="LUTMaxTime") maxTime=f;
            else if(key=="LUTInvTimeRange") invTime=f;
            else if(key=="LUTNumSamplesMinusOne") last=f;
            else if(lut.size()<4096 && key=="ShaderLUT("+std::to_string(lut.size())+")") lut.push_back(f);
            else invalid=true;
        }
    };
    std::map<std::string,Curve> curves;
    std::map<std::string,std::pair<std::string,std::string>> curveBindings;
    std::string cachedGpuTranslation;
    std::string usage, exposed;
    std::map<std::string,std::string> sources;
    SubUV constants;
    bool malformed=false;
};
struct Emitter {
    std::map<std::string, Renderer> renderers;
    std::vector<Version> versions;
    SubUV subuv;
    std::map<std::string,Script> scripts;
    std::map<std::string,std::string> sourceGraph;
    std::map<std::string,std::map<std::string,GraphNode>> graphs;
};
struct Handle { std::string name, instance, version; bool enabled; };
struct Frame { std::string type, name, owner, scope, source, graph; };
struct Source {
    std::vector<Frame> stack;
    std::map<std::string, Emitter> emitters;
    std::vector<Handle> handles;
    std::map<std::string,Script> systemScripts;
    Emitter systemGraph;
    std::string systemUpdate;
    bool system = false, malformed = false, sawRoot = false;
    void Feed(const std::string& line) { // Caller removes leading/trailing whitespace.
        if (line.compare(0, 13, "Begin Object ") == 0) {
            Frame f;
            f.type = Between(line, "ExportPath=\"/Script/Niagara.", '\'');
            if (f.type.empty()) f.type=Between(line,"ExportPath=\"/Script/NiagaraEditor.",'\'');
            if (f.type.empty()) f.type = Between(line, "Class=/Script/Niagara.", ' ');
            if (f.type.empty()) f.type = Between(line, "Class=/Script/NiagaraEditor.", ' ');
            f.name = Between(line, "Name=\"", '"');
            if (stack.empty()) {
                if (sawRoot) malformed = true;
                sawRoot = true; system = f.type == "NiagaraSystem";
            }
            if (!stack.empty() && stack.back().type == "NiagaraEmitter") f.owner = stack.back().name;
            if (!stack.empty()) { f.scope=stack.back().scope; f.source=stack.back().source; f.graph=stack.back().graph; }
            if (f.type=="NiagaraEmitter") f.scope=f.name;
            if (f.type=="NiagaraScriptSource") f.source=f.name;
            if (f.type=="NiagaraGraph") f.graph=f.source+"."+f.name;
            if (!f.owner.empty() && f.type.find("RendererProperties") != std::string::npos)
                emitters[f.owner].renderers[f.name].type = f.type;
            stack.push_back(std::move(f));
            return;
        }
        if (line == "End Object") {
            if (stack.empty()) malformed = true; else stack.pop_back();
            return;
        }
        if (stack.empty() || !system) return;
        const auto& f = stack.back();
        if (f.type=="NiagaraSystem" && line.rfind("SystemUpdateScript=",0)==0)
            systemUpdate=Leaf(Between(line,"NiagaraScript'",'\''));
        if (f.type=="NiagaraScriptSource" && line.rfind("NodeGraph=",0)==0)
            (f.scope.empty()?systemGraph:emitters[f.scope]).sourceGraph[f.name]=Leaf(Between(line,"NiagaraGraph'",'\''));
        if (!f.graph.empty() && (f.type=="NiagaraNodeFunctionCall" || f.type=="NiagaraNodeEmitter" ||
            f.type=="NiagaraNodeOutput" || f.type=="NiagaraNodeInput")) {
            auto& node=(f.scope.empty()?systemGraph:emitters[f.scope]).graphs[f.graph][f.name]; node.type=f.type; node.Read(line);
        }
        if(f.type=="NiagaraDataInterfaceCurve" && !f.scope.empty() && stack.size()>=2 && stack[stack.size()-2].type=="NiagaraScript") {
            auto& script=emitters[f.scope].scripts[stack[stack.size()-2].name];
            script.curves[f.name].Read(line);
        }
        if (f.type=="NiagaraScript" && (stack.size()==2 || !f.owner.empty())) {
            auto& script=f.owner.empty()?systemScripts[f.name]:emitters[f.owner].scripts[f.name];
            if (line.rfind("Usage=",0)==0) script.usage=line.substr(6);
            if (line.rfind("ExposedVersion=",0)==0) script.exposed=line.substr(15);
            if (line.rfind("VersionData(",0)==0) {
                auto guid=Between(line,"VersionGuid=",')');
                guid=guid.substr(0,guid.find(','));
                const auto reference=Leaf(Between(line,"Source=\"/Script/NiagaraEditor.NiagaraScriptSource'",'\''));
                if (!guid.empty() && !script.sources.emplace(guid,reference).second) script.malformed=true;
            }
            if (line.rfind("RapidIterationParameters=",0)==0 && (line.find(".SpawnRate.SpawnRate")!=line.npos ||
                line.find(".Loop Duration")!=line.npos || line.find(".SpawnBurst_Instantaneous.")!=line.npos))
                script.constants.Read(line);
            if(line.rfind("CachedDefaultDataInterfaces(",0)==0 && line.find("DataInterface=\"/Script/Niagara.NiagaraDataInterfaceCurve'")!=line.npos) {
                const auto alias=Between(line,",CompileName=\"",'"'), owner=Between(line,",SourceEmitterName=\"",'"');
                const auto object=Leaf(Between(line,"DataInterface=\"/Script/Niagara.NiagaraDataInterfaceCurve'",'\''));
                if(alias.empty() || object.empty() || !script.curveBindings.emplace(alias,std::make_pair(owner,object)).second)script.malformed=true;
            }
            if (!f.owner.empty() && script.usage=="ParticleGPUComputeScript" && line.rfind("CachedScriptVM=(",0)==0) {
                constexpr std::string_view field=",LastHlslTranslationGPU=\"";
                const auto mark=line.find(field);
                if (mark!=line.npos) {
                    const auto start=mark+field.size();
                    bool escaped=false;
                    for (size_t i=start;i<line.size() && i-start<2*1024*1024;++i) {
                        if (!escaped && line[i]=='"') {
                            if (!script.cachedGpuTranslation.empty() || line.find(field,i)!=line.npos) script.malformed=true;
                            else script.cachedGpuTranslation=line.substr(start,i-start);
                            break;
                        }
                        escaped=!escaped && line[i]=='\\';
                    }
                }
            }
        }
        if (f.type == "NiagaraSystem" && line.compare(0, 15, "EmitterHandles(") == 0) {
            handles.push_back({Between(line, "Name=\"", '"'), Between(line, "NiagaraEmitter'", '\''),
                {}, line.find("bIsEnabled=False") == std::string::npos});
            // UE may serialize the selected version *after* Emitter. Do not select a different version.
            const auto ver = line.find("VersionedInstance=");
            const auto key = ver == std::string::npos ? ver : line.find("Version=", ver);
            if (key != std::string::npos) {
                const auto end = line.find_first_of(",)", key + 8);
                handles.back().version = line.substr(key+8, end-(key+8));
            }
            auto& ref = handles.back().instance;
            const auto sep = ref.find_last_of(":.");
            if (sep != std::string::npos) ref.erase(0, sep+1);
        } else if (f.type == "NiagaraEmitter" && line.compare(0, 12, "VersionData(") == 0) {
            const auto key = line.find("RendererProperties=(");
            Version v;
            const auto g = line.find("VersionGuid=");
            if (g != std::string::npos) v.guid = line.substr(g+12, line.find_first_of(",)",g+12)-(g+12));
            if (key != std::string::npos) v.rendererList = Between(line.substr(key), "RendererProperties=(", ')');
            v.updateScript=Leaf(Between(line,"EmitterUpdateScriptProps=(Script=\"/Script/Niagara.NiagaraScript'",'\''));
            v.gpuScript=Leaf(Between(line,"GPUComputeScript=\"/Script/Niagara.NiagaraScript'",'\''));
            v.compute=line.find(",SimTarget=GPUComputeSim,")!=line.npos;
            emitters[f.name].versions.push_back(std::move(v));
        } else if (f.type=="NiagaraScript" && !f.owner.empty() && line.compare(0,25,"RapidIterationParameters=")==0 &&
                   line.find(".SubUVAnimation.")!=line.npos) {
            emitters[f.owner].subuv.Read(line);
        } else if (!f.owner.empty() && f.type.find("RendererProperties") != std::string::npos) {
            auto& r = emitters[f.owner].renderers[f.name];
            const auto eq = line.find('=');
            if (eq == std::string::npos) return;
            auto key = line.substr(0, eq), val = line.substr(eq+1);
            if (key == "Material") r.material = Between(val, "'", '\'');
            else if (key.compare(0,7,"Meshes(")==0) {
                r.meshes[key]=Between(val,"StaticMesh'",'\'');
                // Scale/rotation/pivot, live mesh indices and user-bound mesh
                // substitutes are not the unmodified single static mesh.
                if(val.find(',')!=std::string::npos) r.simpleMeshBinding=false;
            }
            else if ((key=="MeshesBinding" || key=="MeshIndexBinding") && val.find("Name=")!=std::string::npos)
                r.simpleMeshBinding=false;
            else if (key=="bOverrideMaterials") r.overrideMaterials=val=="True";
            else if (key.compare(0,18,"OverrideMaterials(")==0) {
                r.materialOverrides[key]=Between(val,"'",'\'');
                if(val.find("ExplicitMat=")==std::string::npos || val.find(',')!=std::string::npos) r.simpleMeshBinding=false;
            }
            else if (key == "MaterialUserParamBinding" && val.find("Name=") != std::string::npos)
                r.dynamicMaterial = val.find("Name=None") == std::string::npos && val.find("Name=\"None\"") == std::string::npos;
            else if (key=="ColorBinding")
                r.standardParticleColor=val=="(bBindingExistsOnSource=True)";
            else if ((key=="SpriteSizeBinding" && f.type=="NiagaraSpriteRendererProperties") ||
                (key=="ScaleBinding" && f.type=="NiagaraMeshRendererProperties"))
                r.standardParticleSize &= val=="(bBindingExistsOnSource=True)";
            else if (key == "FacingMode") r.facing = val;
            else if (key == "Alignment") r.alignment = val;
            else if (key == "SortMode") r.sort = val;
            else if (key == "bSubImageBlend") r.blendFrames = val == "False" ? 0 : (val=="True" ? 1 : -1);
            else if (key == "bIsEnabled" || key == "bRendererEnabled") r.enabled = val != "False";
            else if (key == "SubImageSize") {
                float x = 0, y = 0;
                int consumed = 0;
                r.validGrid = std::sscanf(val.c_str(), "(X=%f,Y=%f)%n", &x, &y, &consumed) == 2
                    && consumed == static_cast<int>(val.size()) && x >= 1 && x <= 256 && y >= 1 && y <= 256
                    && std::floor(x) == x && std::floor(y) == y;
                if (r.validGrid) { r.columns = static_cast<int>(x); r.rows = static_cast<int>(y); }
            }
        }
    }
    const Version* Selected(const Emitter& e, const Handle& h) const {
        if (h.version.empty() || h.version == "00000000000000000000000000000000")
            return e.versions.size() == 1 ? &e.versions.front() : nullptr;
        for (const auto& v : e.versions) if (v.guid == h.version) return &v;
        return nullptr;
    }
    bool DirectRate(const Emitter& e,const Handle& h,const Version& v,float& rate) const {
        // Deliberately bounded: one proven output stack (root -> EmitterState -> built-in
        // SpawnRate -> EmitterUpdate). No parameter-map setters, switches or arbitrary scripts.
        auto si=e.scripts.find(v.updateScript),sys=systemScripts.find(systemUpdate);
        if (si==e.scripts.end() || si->second.usage!="EmitterUpdateScript" || si->second.malformed ||
            sys==systemScripts.end() || sys->second.usage!="SystemUpdateScript") return false;
        const auto& s=si->second; auto ver=s.sources.find(s.exposed);
        if (ver==s.sources.end()) return false;
        auto gr=e.sourceGraph.find(ver->second); if (gr==e.sourceGraph.end()) return false;
        auto graph=e.graphs.find(ver->second+"."+gr->second); if (graph==e.graphs.end()) return false;
        const auto& nodes=graph->second;
        const GraphNode* output=nullptr; std::string name;
        for (const auto& [k,n]:nodes) if (n.type=="NiagaraNodeOutput" && n.usage=="EmitterUpdateScript") {
            if (output) return false;
            output=&n;name=k;
        }
        if (!output || output->unsafe) return false;
        auto upstream=[&](const GraphNode& n,const char* pin,const char* producer)->const GraphNode* {
            auto p=n.pins.find(pin); if (p==n.pins.end()) return nullptr;
            auto src=nodes.find(p->second.peer); if (src==nodes.end() || src->second.unsafe) return nullptr;
            auto q=src->second.pins.find(producer); if(q==src->second.pins.end() || !p->second.Matches(q->second,name,src->first)) return nullptr;
            name=src->first; return &src->second;
        };
        auto spawn=upstream(*output,"Out","OutputMap");
        if(!spawn || !spawn->probabilityOff || spawn->func!="/Niagara/Modules/Emitter/SpawnRate.SpawnRate" || spawn->display!="SpawnRate") return false;
        auto state=upstream(*spawn,"InputMap","OutputMap");
        if(!state || state->func!="/Niagara/Modules/Emitter/EmitterState.EmitterState") return false;
        auto input=upstream(*state,"InputMap","Input");
        if (!input || input->type!="NiagaraNodeInput") return false;
        const auto id="Constants."+h.name+".SpawnRate.SpawnRate";
        const auto& a=s.constants; const auto& b=sys->second.constants;
        auto x=a.words.find(id),y=b.words.find(id),tx=a.typeIds.find(id),ty=b.typeIds.find(id);
        if (a.conflict || b.conflict || x==a.words.end() || y==b.words.end() || x->second!=y->second ||
            tx==a.typeIds.end() || ty==b.typeIds.end() || tx->second!=ty->second) return false;
        std::memcpy(&rate,&x->second,4);return std::isfinite(rate) && rate>=0.0f;
    }
};
} // namespace NiagaraT3d
