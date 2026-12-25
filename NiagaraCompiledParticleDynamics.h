#pragma once
// Recover a small, explicit subset of Niagara from the live module stack and the
// selected GPU program. Literal lookup in the whole export would include disabled
// modules, disconnected parameters, and unrelated material curves.
#include "NiagaraT3dBindings.h"
#include <array>
#include <set>

namespace NiagaraDynamics {
using Vec=std::array<float,3>;
using Key=std::array<float,4>;
struct Result {
    bool dimensionsKnown=false, scheduleKnown=false, lifetimeKnown=false, infinite=false, uniformRandom=false;
    Vec sizeA{1,1,1},sizeB{1,1,1},updateRandomA{1,1,1},updateRandomB{1,1,1};
    std::vector<Key> scaleKeys;
    float lifetimeA=0,lifetimeB=0,rate=0,duration=0;
    unsigned burst=0;
    std::string reason;
};
namespace detail {
using namespace NiagaraT3d;
using Str=std::string;
inline bool Starts(const Str& s,const Str& prefix){return s.compare(0,prefix.size(),prefix)==0;}
inline bool Id(const Str& s){return !s.empty()&&s.size()<240&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")==s.npos;}
inline bool Float(const Str& s,float& out) {
    auto end=s.data()+s.size();
    if(end>s.data() && (end[-1]=='f'||end[-1]=='F')) --end;
    auto v=std::from_chars(s.data(),end,out);
    return v.ec==std::errc{} && v.ptr==end && std::isfinite(out);
}
inline bool Unique(std::string_view s,std::string_view token){
    const auto at=s.find(token);return at!=s.npos && s.find(token,at+token.size())==s.npos;
}
// Detect component writes and compound operations not counted by an exact
// "field=" lookup. Keep reads (including swizzled reads) unrestricted.
inline bool OnlySupportedWrites(const Str& code,const Str& field,int dimensions){
    for(size_t pos=0;(pos=code.find(field,pos))!=code.npos;){
        pos+=field.size();auto end=pos;
        if(end==code.size())break;
        if(code[end]=='.'){
            ++end;while(end<code.size() && Str("xyzwrgbastpq").find(code[end])!=Str::npos)++end;
        }
        if(end==code.size())continue;
        if(code[end]=='[' || code.compare(end,2,"++")==0 || code.compare(end,2,"--")==0 ||
           (end+1<code.size() && code[end+1]=='=' && Str("+-*/%&^|").find(code[end])!=Str::npos))return false;
        if(code[end]=='=' && code[end+1]!='=' && end!=pos &&
            (end!=pos+2 || Str("xyz",dimensions).find(code[pos+1])==Str::npos))return false;
    }
    return true;
}
inline std::vector<Str> Split(const Str& text,char sep) {
    std::vector<Str> out; size_t b=0;
    while(b<text.size()){auto e=text.find(sep,b);out.push_back(text.substr(b,e==text.npos?e:e-b));if(e==text.npos)break;b=e+1;}
    return out;
}
using Body=std::vector<Str>;
struct Program {
    Str code;
    explicit Program(std::string_view raw){
        if(raw.size()>2*1024*1024)return;
        code.reserve(raw.size()); bool comment=false;
        for(size_t i=0;i<raw.size();++i){
            char c=raw[i];
            if(c=='\\' && i+1<raw.size() && (raw[i+1]=='n'||raw[i+1]=='r'||raw[i+1]=='t')) c=raw[++i]=='t'?' ':'\n';
            if(c=='\n'||c=='\r'){comment=false;continue;}
            if(comment)continue;
            if(c=='/' && i+1<raw.size() && raw[i+1]=='/'){comment=true;++i;continue;}
            if(c=='/' && i+1<raw.size() && raw[i+1]=='*'){
                auto end=raw.find("*/",i+2); if(end==raw.npos){code.clear();return;}i=end+1;continue;
            }
            if(c!=' '&&c!='\t')code+=c;
        }
    }
    Str body(const Str& name,const Str& argumentType={}) const {
        Str prefix="void"+name+"(", found;
        for(size_t at=0;(at=code.find(prefix,at))!=code.npos;){
            at+=prefix.size(); auto end=code.find(')',at);
            if(end==code.npos || end-at>2048 || code[end+1]!='{' ||
               (!argumentType.empty()&&code.substr(at,end-at).find(argumentType)==code.npos))continue;
            size_t q=end+2; unsigned depth=1;
            for(;q<code.size();++q){if(code[q]=='{')++depth;else if(code[q]=='}' && --depth==0) break;}
            if(q==code.size() || !found.empty())return {};
            found=code.substr(end+2,q-end-2); at=q;
        }
        return found;
    }
    Body statements(const Str& name,const Str& param={}) const {
        auto s=body(name,param);
        if(s.find_first_of("{}?#")!=s.npos||s.find("return")!=s.npos||s.find("if(")!=s.npos)return {};
        return Split(s,';');
    }
};
inline Str rhs(const Body& b,const Str& lhs) {
    const auto key=lhs+"="; Str out;
    for(const auto& row:b) if(Starts(row,key)){if(!out.empty())return {};out=row.substr(key.size());}
    return out;
}
inline bool Constant(const Body& b,const Str& id,int dim,Vec& out) {
    if(!Id(id))return false;
    const auto ty=dim==1?Str("float"):"float"+std::to_string(dim);
    auto value=rhs(b,ty+id);
    if(dim==1){
        if(value.size()>2 && value.front()=='(' && value.back()==')')value=value.substr(1,value.size()-2);
        float v=0; if(!Float(value,v))return false; out.fill(v); return true;
    }
    if(!Starts(value,ty+"(")||value.back()!=')')return false;
    const auto fields=Split(value.substr(ty.size()+1,value.size()-ty.size()-2),',');
    if(fields.size()!=static_cast<size_t>(dim))return false;
    for(int i=0;i<dim;++i)if(!Float(fields[i],out[i]))return false;
    return true;
}
inline bool Call(const Str& row,Str& name,std::vector<Str>& args){
    const auto par=row.find('(');
    if(par==row.npos||row.back()!=')'||!Id(name=row.substr(0,par)))return false;
    args=Split(row.substr(par+1,row.size()-par-2),',');return true;
}
inline bool ReadRange(const Program& p,const Body& b,Str var,int dim,Vec& a,Vec& z,bool& shared,bool stable=false) {
    if(Constant(b,var,dim,a)){z=a;shared=false;return true;}
    if(!Id(var))return false;
    int sourceDim=dim;
    if(dim>1 && !rhs(b,var+".x").empty()) {
        const auto value=rhs(b,var+".x"); if(!Id(value))return false;
        for(int i=1;i<dim;++i)if(rhs(b,var+"."+Str(1,"xyz"[i]))!=value)return false;
        var=value;sourceDim=1;
    }
    shared=sourceDim==1;
    size_t matches=0;
    for(const auto& row:b){
        Str name;std::vector<Str> args;
        if(!Call(row,name,args)||!Starts(name,"CalculateRandomRange")||args.size()!=10||
           args[7]!=var || args.back()!="Context")continue;
        const auto ty=sourceDim==1?Str("float"):"float"+std::to_string(sourceDim);
        const auto low=sourceDim==1?Str("In_FloatMin"):Str("In_RangeMin");
        const auto high=sourceDim==1?Str("In_FloatMax"):Str("In_RangeMax");
        const auto body=p.statements(name,ty+low+",");
        const auto out=sourceDim==1?"Out_RandomFloat":"Out_RandomValue";
        const auto result=rhs(body,out);
        const auto expr=rhs(body,ty+result);
        if(!Id(result)||!Starts(expr,low+"+"))return false;
        auto randvar=expr.substr(low.size()+1);
        auto random=rhs(body,ty+randvar);
        auto rf=sourceDim==1?Str("rand_float("):Str("rand(");
        if(!Starts(random,rf)||random.back()!=')')return false;
        const auto params=Split(random.substr(rf.size(),random.size()-rf.size()-1),',');
        if(params.empty()||rhs(body,ty+params[0])!=high+"-"+low)return false;
        if(stable && (params.size()!=4 || params[1]!="Context.MapUpdate.Particles.UniqueID" ||
            rhs(body,"int"+params[2]).empty() || params[3]!="Context.MapUpdate.Engine.Emitter.InstanceSeed"))return false;
        if(!Constant(b,args[1],sourceDim,a)||!Constant(b,args[2],sourceDim,z))return false;
        ++matches;
    }
    return matches==1;
}
inline bool Upstream(const Body& b,const Str& var,Str& name,Str& output){
    if(!Id(var))return false;
    const auto marker=var.find("_Func_Output_"); if(marker==var.npos)return false;
    name=var.substr(0,marker+6); output="Out_"+var.substr(marker+13);
    return std::count(b.begin(),b.end(),name+"("+var+",Context)")==1;
}
inline Str variableModule(const Str& fn){
    constexpr std::string_view tail="_Emitter_Func_";
    return fn.size()>tail.size() && fn.compare(fn.size()-tail.size(),tail.size(),tail)==0?fn.substr(0,fn.size()-tail.size()):Str{};
}
using Stack=std::vector<const GraphNode*>;
inline bool ActiveStack(const Emitter& e,const Script& s,const Str& usage,Stack& chain) {
    const auto version=s.sources.find(s.exposed);
    if(s.malformed || s.usage!=usage || version==s.sources.end())return false;
    const auto graphName=e.sourceGraph.find(version->second); if(graphName==e.sourceGraph.end())return false;
    const auto graph=e.graphs.find(version->second+"."+graphName->second); if(graph==e.graphs.end())return false;
    const auto& nodes=graph->second;
    auto cur=nodes.end();
    for(auto it=nodes.begin();it!=nodes.end();++it)if(it->second.type=="NiagaraNodeOutput" && it->second.usage==usage) {
        if(cur!=nodes.end())return false;
        cur=it;
    }
    if(cur==nodes.end())return false;
    std::set<Str> seen;
    for(size_t i=0;i<128;++i){
        const auto pin=cur->second.pins.find(i?"InputMap":"Out");
        if(pin==cur->second.pins.end())return false;
        auto up=nodes.find(pin->second.peer);
        if(up==nodes.end() || !seen.insert(up->first).second)return false;
        const bool input=up->second.type=="NiagaraNodeInput";
        auto out=up->second.pins.find(input?"Input":"OutputMap");
        if(out==up->second.pins.end()||!pin->second.Matches(out->second,cur->first,up->first))return false;
        if(input)return true;
        // Disabled UE function calls pass their input parameter map through. A disabled
        // burst/rate may still have a complete RapidIterationParameters allocation.
        if(!up->second.disabled){
            if(up->second.unsafe)return false;
            chain.push_back(&up->second);
        }
        cur=up;
    }
    return false;
}
inline bool ActiveSchedule(const Source& src,const Emitter& e,const Handle& h,const Version& v,Result& res) {
    auto em=e.scripts.find(v.updateScript), sys=src.systemScripts.find(src.systemUpdate);
    if(em==e.scripts.end()||sys==src.systemScripts.end())return false;
    Stack emitter,system;
    if(!ActiveStack(e,em->second,"EmitterUpdateScript",emitter) ||
       !ActiveStack(src.systemGraph,sys->second,"SystemUpdateScript",system))return false;
    auto literal=[](const GraphNode& n,const Str& key){auto pos=n.literals.find(key);return pos==n.literals.end()?Str{}:pos->second;};
    auto word=[](const SubUV& c,const Str& key,uint32_t& w) {
        if(c.conflict)return false;
        auto it=c.words.find(key);if(it==c.words.end())return false;w=it->second;return true;
    };
    auto both=[&](const Str& key,uint32_t& out) {
        uint32_t other=0;
        return word(sys->second.constants,key,out) && word(em->second.constants,key,other) && out==other;
    };
    const GraphNode* systemState=nullptr,*emitterState=nullptr;
    bool rateSeen=false,burstSeen=false;
    const Str prefix="Constants."+h.name+".";
    for(auto n:system) {
        if(n->type=="NiagaraNodeEmitter" && n->usage=="EmitterUpdateScript")continue;
        if(n->func!="/Niagara/Modules/System/SystemState.SystemState" || systemState)return false;
        systemState=n;
    }
    if(!systemState || literal(*systemState,"UseLoopDelay")!="false")return false;
    for(auto n:emitter) {
        if(n->func=="/Niagara/Modules/Emitter/EmitterState.EmitterState" && !emitterState){
            emitterState=n; continue;
        }
        if(emitterState || !n->probabilityOff)return false; // traversing upstream
        const auto id=prefix+n->display+".";
        if(n->func=="/Niagara/Modules/Emitter/SpawnRate.SpawnRate" && !rateSeen) {
            uint32_t w=0; if(!both(id+"SpawnRate",w))return false;
            std::memcpy(&res.rate,&w,4);if(!std::isfinite(res.rate)||res.rate<0)return false;
            rateSeen=true;
        } else if(n->func=="/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous" && !burstSeen) {
            uint32_t count=0,time=0;
            // The native graph/particle pool supports a burst of at most 4096.
            // Do not advertise a source schedule we would later clamp or reject.
            if(!both(id+"Spawn Count",count)||count>4096||!both(id+"Spawn Time",time)||time||
                literal(*n,"UseLoopCountLimit")!="false")return false;
            res.burst=count;burstSeen=true;
        } else return false;
    }
    if(!emitterState||(!burstSeen&&!rateSeen)||literal(*emitterState,"Scale Spawn Count")!="false"||
        literal(*emitterState,"Enable Distance Culling")!="false" || literal(*emitterState,"Enable Visibility Culling")!="false")return false;
    const auto lifeMode=literal(*emitterState,"Life Cycle Mode");
    const bool inherited=lifeMode=="NewEnumerator0"; // Epic ENiagaraEmitterLifeCycleMode: System / Self
    if(!inherited && lifeMode!="NewEnumerator1")return false;
    const auto& state=inherited?*systemState:*emitterState;
    const auto loops=literal(state,"Loop Behavior"); // Epic ENiagara_EmitterStateOptions: Infinite / Once / Multiple
    if(literal(state,"UseLoopDelay")!="false" || (loops!="NewEnumerator0" && loops!="NewEnumerator1"))return false;
    uint32_t d=0; if(inherited ? !word(sys->second.constants,"Constants.SystemState.Loop Duration",d) :
        !both(prefix+state.display+".Loop Duration",d))return false;
    std::memcpy(&res.duration,&d,4);res.infinite=loops=="NewEnumerator0";
    return std::isfinite(res.duration) && res.duration>0;
}

inline bool CurveFactor(const Program& p,const Body& update,const Str& vecFn,const Str& outName,int dim,
        const Script& script,const Handle& h,Result& res) {
    const auto vm=variableModule(vecFn);
    const Str value="Context.MapUpdate."+vm+".Value";
    const auto body=p.statements(vecFn);
    const auto output=rhs(body,outName);
    if(!Id(output))return false;
    for(int i=0;i<dim;++i)if(rhs(body,output+"."+Str(1,"xyz"[i]))!=value)return false;
    Str cf, co;
    if(!Upstream(update,rhs(update,value),cf,co))return false;
    const auto module=variableModule(cf); const Str index="Context.MapUpdate."+module+".CurveIndex";
    if(rhs(update,index)!="Context.MapUpdate.Particles.NormalizedAge")return false;
    const auto cb=p.statements(cf);
    for(const auto& row: cb){
        Str sampler;std::vector<Str> args;
        if(!Call(row,sampler,args)||!Starts(sampler,"SampleCurve_")||args.size()!=2||args[0]!=index)continue;
        const auto product=rhs(cb,"float"+rhs(cb,co));
        const auto mul=product.find('*');
        Vec gain{};
        if(mul==product.npos||product.substr(0,mul)!=args[1]||!Constant(cb,product.substr(mul+1),1,gain))return false;
        for(const auto& [alias, binding]:script.curveBindings){
            Str encoded=alias;std::replace(encoded.begin(),encoded.end(),'.','_');
            if(binding.first!=h.name || sampler!="SampleCurve_"+encoded)continue;
            auto it=script.curves.find(binding.second);if(it==script.curves.end())return false;
            const auto& c=it->second;
            // Only the normalized [0,1] unweighted LUT is currently bound. Keep all
            // optimized UE sample knots, not a fixed four-key fit to screenshots.
            if(c.invalid||c.minTime!=0||c.maxTime!=1||c.invTime!=1||c.lut.size()<2||
                c.lut.size()>4096||c.last!=static_cast<float>(c.lut.size()-1)||!res.scaleKeys.empty())return false;
            const auto read=p.body(sampler,"outfloatValue");
            if(read.find("lerp(SampleCurveLUT_"+encoded+"(IndexA+i),SampleCurveLUT_"+encoded+"(IndexB+i),Fraction)")==read.npos)return false;
            for(size_t j=0;j<c.lut.size();++j){float f=c.lut[j]*gain[0];if(!std::isfinite(f))return false;
                res.scaleKeys.push_back({float(j)/c.last,f,f,dim==3?f:1.0f});}
            return true;
        }
    }
    return false;
}
inline bool Size(const Program& p,const Body& spawn,const Body& init,const Body& update,const Script& script,
        const Handle& h,bool mesh,Result& res) {
    const Str field=mesh?"Scale":"SpriteSize",ps="Context.MapSpawn.Particles."+field,pu="Context.MapUpdate.Particles."+field;
    int dim=mesh?3:2;
    if(!OnlySupportedWrites(p.code,pu,dim) || !OnlySupportedWrites(p.code,ps,dim))return false;
    // Default spawn initialization followed by the actual authored module.
    // Other full writes may overwrite it later; do not infer the final value.
    size_t spawnWrites=0;
    for(size_t at=0;(at=p.code.find(ps+"=",at))!=p.code.npos;at+=ps.size()+1)++spawnWrites;
    if(spawnWrites!=2 || rhs(spawn,ps).empty() || !Unique(p.body("TransferAttributes"),
        "Context.MapUpdate.Particles=Context.MapSpawn.Particles;"))return false;
    if(!ReadRange(p,init,rhs(init,ps),dim,res.sizeA,res.sizeB,res.uniformRandom))return false;
    const auto store=p.body("StoreUpdateVariables"), load=p.body("LoadUpdateVariables");
    for(int i=0;i<dim;++i){
        Str c=Str(1,"xyz"[i]), target=pu+"."+c, assignment=target+"=InputDataFloat(0,";
        auto idx=load.find(assignment);
        if(idx==load.npos||!Unique(p.code,target+"="))return false;
        const auto a=idx+assignment.size(),z=load.find(',',a);
        if(z==load.npos||z-a>6)return false;
        auto slot=load.substr(a,z-a);
        if(!Unique(store,"OutputDataFloat(0,"+slot+",WriteIndex,"+target+");"))return false;
    }
    unsigned stages=0, randomStages=0;
    const Str accum=mesh?"Context.MapUpdate.Transient.MeshScaleFactor":"Context.MapUpdate.Transient.SpriteSizeScaleFactor";
    const Str ty="float"+std::to_string(dim);
    for(const auto& row:update){
        Str fn;std::vector<Str> args;
        if(!Call(row,fn,args)||args.size()!=1||args[0]!="Context")continue;
        const auto body=p.statements(fn);const auto dest=rhs(body,pu);if(dest.empty())continue;
        const auto module=variableModule(fn), base="Context.MapUpdate."+module;
        const auto accumulator=rhs(body,accum);
        const auto initial=base+(mesh?".InitialMeshScale":".InitialSpriteSize");
        if(!Id(dest)||!Id(accumulator)||rhs(body,ty+dest)!=initial+"*"+accumulator||
            rhs(body,ty+accumulator)!=base+".ScaleFactor*"+accum||
            rhs(update,initial)!="Context.MapUpdate.Particles.Initial."+field||
            rhs(spawn,"Context.MapSpawn.Particles.Initial."+field)!=ps)return false;
        Str factorFn,out;
        const auto factor=rhs(update,base+".ScaleFactor");
        Vec fixed{};
        if(Constant(update,factor,dim,fixed)){
            if(fixed!=Vec{1,1,dim==3?1.f:0.f})return false;
        } else if(!Upstream(update,factor,factorFn,out))return false;
        else if(Starts(factorFn,"RandomRange")){
            if(randomStages++)return false;
            const auto rb=p.statements(factorFn);bool shared=false;
            if(!ReadRange(p,rb,rhs(rb,out),dim,res.updateRandomA,res.updateRandomB,shared,true)||shared)return false;
        } else if(!CurveFactor(p,update,factorFn,out,dim,script,h,res))return false;
        ++stages;
    }
    // Every full update write must belong to an executed supported module.
    size_t count=0;for(size_t at=0;(at=p.code.find(pu+"=",at))!=p.code.npos;at+=pu.size()+1)++count;
    if(count!=stages)return false;
    if(stages){
        Vec initial{};
        if(!Constant(update,rhs(update,accum),dim,initial))return false;
        for(int i=0;i<dim;++i)if(initial[i]!=1)return false;
    }
    return true;
}
} // detail
inline Result Read(const NiagaraT3d::Source& src,const NiagaraT3d::Emitter& e,const NiagaraT3d::Handle& h,
    const NiagaraT3d::Version& v,bool mesh) {
    using namespace detail;Result r;
    r.scheduleKnown=ActiveSchedule(src,e,h,v,r);
    const auto it=e.scripts.find(v.gpuScript);
    if(!v.compute || it==e.scripts.end()||it->second.malformed||it->second.usage!="ParticleGPUComputeScript"||
        it->second.sources.size()!=1 || !it->second.sources.count(it->second.exposed)){
        r.reason="selected GPU program unavailable";return r;
    }
    Program p(it->second.cachedGpuTranslation);
    const auto main=p.body("SimulateMainComputeCS");
    auto spawn=p.statements("SimulateMapSpawn"),update=p.statements("SimulateMapUpdate");
    if(!Unique(main,"ConditionalInterpolateParameters(Context);SimulateMapSpawn(Context);TransferAttributes(Context);}") ||
       !Unique(main,"if(bRunUpdateLogic||bRunSpawnLogic){SimulateMapUpdate(Context);WriteDataSets(Context);}")||
       !Unique(main,"SimulateMapSpawn(Context);") || !Unique(main,"SimulateMapUpdate(Context);")||
       !Unique(main,"StoreUpdateVariables(Context,bRunUpdateLogic||bRunSpawnLogic);")||
       main.find("SimulateMapSpawn(Context);")>main.find("SimulateMapUpdate(Context);")||spawn.empty()||update.empty()) {
        r.reason="unrecognized simulation entry";return r;
    }
    Body init;
    for(const auto& row:spawn){
        Str fn;std::vector<Str> args;
        if(Call(row,fn,args)&&Starts(fn,"InitializeParticle")&&args==std::vector<Str>{"Context"}) {
            if(!init.empty()){r.reason="multiple initialization stages";return r;}init=p.statements(fn);
        }
    }
    if(init.empty()){r.reason="no active particle initialization";return r;}
    Vec a{},z{};bool shared=false;
    auto life=rhs(init,"Context.MapSpawn.Particles.Lifetime");
    if(Starts(life,"Context.MapSpawn.")){
        Str fn,out;
        if(Upstream(spawn,rhs(spawn,life),fn,out)){const auto body=p.statements(fn);
            r.lifetimeKnown=ReadRange(p,body,rhs(body,out),1,a,z,shared);}
    }else r.lifetimeKnown=ReadRange(p,init,life,1,a,z,shared);
    r.lifetimeA=a[0];r.lifetimeB=z[0];r.lifetimeKnown &= a[0]>0 && z[0]>0;
    r.dimensionsKnown=Size(p,spawn,init,update,it->second,h,mesh,r);
    if(!r.scheduleKnown)r.reason+=" unresolved active schedule;";
    if(!r.lifetimeKnown)r.reason+=" unresolved lifetime;";
    if(!r.dimensionsKnown)r.reason+=" unresolved size or scale program;";
    return r;
}
} // NiagaraDynamics
