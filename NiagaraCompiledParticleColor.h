#pragma once
// A deliberately small recognizer for a value actually written to the Niagara
// GPU particle buffer. Never execute imported shader code or infer from names
// like "black", the editor swatch, or a disconnected graph parameter.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>
namespace NiagaraCompiledColor {
struct Result { float rgb[3]{}; float alphaMultiplier{}; };
inline bool TryRead(std::string_view raw, Result& out) {
    if(raw.empty() || raw.size()>4*1024*1024) return false;
    std::string s; s.reserve(raw.size()); bool lineComment=false;
    for(size_t i=0;i<raw.size();++i) {
        char c=raw[i];
        if(c=='\\' && i+1<raw.size() && (raw[i+1]=='n'||raw[i+1]=='r'||raw[i+1]=='t')) {
            c=raw[++i]=='t'?' ':'\n';
        }
        if(c=='\n'||c=='\r'){lineComment=false;continue;}
        if(lineComment) continue;
        if(c=='/' && i+1<raw.size() && raw[i+1]=='/'){lineComment=true;++i;continue;}
        if(c=='/' && i+1<raw.size() && raw[i+1]=='*') {
            const auto end=raw.find("*/",i+2); if(end==raw.npos) return false; i=end+1; continue;
        }
        if(c!=' '&&c!='\t') s+=c;
    }
    auto body=[&](const std::string& signature)->std::string_view {
        auto p=s.find(signature+"{"); if(p==s.npos || s.find(signature+"{",p+1)!=s.npos) return {};
        p+=signature.size()+1; unsigned depth=1;
        for(auto q=p;q<s.size();++q) {
            if(s[q]=='{') ++depth;
            if(s[q]=='}'&&!--depth) return std::string_view(s).substr(p,q-p);
        }
        return {};
    };
    const auto update=body("voidSimulateMapUpdate(inoutFSimulationContextContext)");
    const auto store=body("voidStoreUpdateVariables(inFSimulationContextContext,boolbIsValidInstance)");
    const auto load=body("voidLoadUpdateVariables(inoutFSimulationContextContext,intInstanceIdx)");
    const auto main=body("voidSimulateMainComputeCS(uint3InDispatchThreadId:SV_DispatchThreadID,uint3InGroupId:SV_GroupID,uint3InGroupThreadId:SV_GroupThreadID,uintInGroupIndex:SV_GroupIndex)");
    const std::string dst="Context.MapUpdate.Particles.Color";
    if(update.empty() || store.empty() || load.empty() || main.empty() || s.find(dst+"=")==s.npos ||
        s.find(dst+"=",s.find(dst+"=")+1)!=s.npos) return false;
    auto unique=[](std::string_view text,std::string_view token) {
        const auto at=text.find(token);
        return at!=text.npos && text.find(token,at+token.size())==text.npos;
    };
    const std::string loadCall="LoadUpdateVariables(Context,GLinearThreadId);";
    const std::string simCall="SimulateMapUpdate(Context);";
    const std::string storeCall="StoreUpdateVariables(Context,bRunUpdateLogic||bRunSpawnLogic);";
    if(!unique(main,loadCall) || !unique(main,simCall) || !unique(main,storeCall) ||
       main.find(loadCall)>=main.find(simCall) || main.find(simCall)>=main.find(storeCall)) return false;
    if(!unique(main,"if(bRunUpdateLogic||bRunSpawnLogic){"+simCall+"WriteDataSets(Context);}"+storeCall))
        return false; // No disabled/dead alternate entry or similarly named wrapper.
    // The standard GPU update restores RGBA from the previous particle buffer
    // before simulating. Those writes are required, not competing authored
    // colors. Only allow each one inside LoadUpdateVariables and from exactly
    // the scalar slot later consumed by StoreUpdateVariables.
    std::array<std::string,4> slots; size_t slotCount=0;
    const std::string prefix="OutputDataFloat(0,";
    for(char ch:std::string("rgba")) {
        const auto suffix=",WriteIndex,"+dst+"."+ch+");";
        if(!unique(store,suffix)) return false;
        const auto end=store.find(suffix), start=store.rfind(prefix,end);
        if(start==store.npos || end<=start+prefix.size() || end-start>prefix.size()+6) return false;
        const std::string slot(store.substr(start+prefix.size(),end-start-prefix.size()));
        if(slot.find_first_not_of("0123456789")!=slot.npos ||
           std::find(slots.begin(),slots.end(),slot)!=slots.end() ||
           !unique(store,prefix+slot+",WriteIndex,"))return false;
        const auto assignment=dst+"."+ch+"=";
        const auto read=assignment+"InputDataFloat(0,"+slot+",InstanceIdx);";
        if(!unique(load,read)||!unique(s,assignment))return false;
        slots[slotCount++]=slot;
    }
    // Swizzles (including xyzw), indexed writes, and compound writes cannot be
    // silently ignored just because they are not spelled ".r=".
    for(size_t pos=0;(pos=s.find(dst,pos))!=s.npos;) {
        pos+=dst.size();
        auto q=pos;
        if(s[q]=='.') {++q;while(q<s.size()&&std::string_view("rgbaxyzw").find(s[q])!=s.npos)++q;}
        if(q>=s.size()||s[q]=='['||s.compare(q,2,"++")==0||s.compare(q,2,"--")==0||
           (q+1<s.size()&&s[q+1]=='='&&std::string_view("+-/*%&|^").find(s[q])!=s.npos))return false;
        if(s[q]=='='&&s[q+1]!='='&&q!=pos&&
           (q!=pos+2||std::string_view("rgba").find(s[pos+1])==s.npos))return false;
    }
    const auto at=s.find(dst+"="), fn=s.rfind("void",at);
    if(fn==s.npos) return false;
    const auto paren=s.find('(',fn+4); if(paren==s.npos || paren-fn>160) return false;
    const std::string name=s.substr(fn+4,paren-fn-4);
    if(name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=name.npos) return false;
    const auto call=name+"(Context);"; const auto q=update.find(call);
    if(q==update.npos || (q>0 && update[q-1]!=';') || update.find(call,q+1)!=update.npos ||
        update.find_first_of("{}?#")!=update.npos || update.find("return")!=update.npos ||
        update.find("if(")!=update.npos || update.find("for(")!=update.npos || update.find("while(")!=update.npos) return false;
    const auto b=body("void"+name+"(inoutFSimulationContextContext)");
    std::vector<std::string> st; size_t begin=0;
    while(begin<b.size() && st.size()<20) {
        auto end=b.find(';',begin); if(end==b.npos)return false;
        st.emplace_back(b.substr(begin,end-begin)); begin=end+1;
    }
    if(st.size()!=18 || begin!=b.size()) return false;
    auto identifier=[](std::string_view id) {
        return !id.empty() && id.size()<80 && id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")==id.npos &&
            !(id.front()>='0' && id.front()<='9');
    };
    std::array<std::string,9> ids;
    auto decl=[&](size_t slot,size_t row,const char* type,bool assignment)->std::string {
        const std::string t(type); const auto eq=st[row].find('=');
        if(st[row].compare(0,t.size(),t)!=0 || (eq!=st[row].npos)!=assignment) return {};
        const auto id=st[row].substr(t.size(),eq==st[row].npos?eq:eq-t.size());
        if(!identifier(id) || std::find(ids.begin(),ids.end(),id)!=ids.end())return {};
        ids[slot]=id; return assignment?st[row].substr(eq+1):id;
    };
    auto nums=[](std::string expr,int count,float* v) {
        if(count>1){const auto pre="float"+std::to_string(count)+"("; if(expr.compare(0,pre.size(),pre)!=0 || expr.back()!=')')return false; expr=expr.substr(pre.size(),expr.size()-pre.size()-1);}
        const char* pos=expr.data(); const char* end=pos+expr.size();
        for(int i=0;i<count;++i) {
            auto r=std::from_chars(pos,end,v[i]); if(r.ec!=std::errc{} || !std::isfinite(v[i]))return false;
            pos=r.ptr; if(pos!=end && (*pos=='f'||*pos=='F'))++pos;
            if(i+1<count && (pos==end||*pos++!=','))return false;
        }
        return pos==end;
    };
    float rgba[4],scale[3],alpha;
    if(!nums(decl(0,0,"float4",true),4,rgba) || !nums(decl(1,1,"float3",true),3,scale) ||
        !nums(decl(2,2,"float",true),1,&alpha) || decl(3,3,"float3",false).empty() || decl(4,4,"float",false).empty())return false;
    for(int i=0;i<3;++i) if(st[5+i]!=ids[3]+"."+"xyz"[i]+"="+ids[0]+"."+"rgb"[i])return false;
    if(st[8]!=ids[4]+"="+ids[0]+".a" || decl(5,9,"float3",true)!=ids[3]+"*"+ids[1] ||
        decl(6,10,"float",true)!=ids[4]+"*"+ids[2] ||
        decl(7,11,"float",true)!=ids[6]+"*Context.MapUpdate.Emitter.AlphaScale" ||
        decl(8,12,"float4",false).empty())return false;
    if(st[13]!=ids[8]+".g="+ids[5]+".y" || st[14]!=ids[8]+".a="+ids[7] ||
        st[15]!=ids[8]+".r="+ids[5]+".x" || st[16]!=ids[8]+".b="+ids[5]+".z" || st[17]!=dst+"="+ids[8])return false;
    Result value; value.alphaMultiplier=rgba[3]*alpha; if(!std::isfinite(value.alphaMultiplier))return false;
    for(int i=0;i<3;++i){value.rgb[i]=rgba[i]*scale[i]; if(!std::isfinite(value.rgb[i]))return false;}
    out=value; return true;
}
}
