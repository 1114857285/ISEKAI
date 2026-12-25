#pragma once
#include "AiConstructionPlanKernel.h"
#include "AiNativeHeightRoute.h"
#include <cmath>
#include <sstream>
#include <string>
#include <utility>

namespace AiNativeAssetInteraction {
inline constexpr const char* CapabilityId = "asset.interaction.session";
inline constexpr const char* CapabilityVersion = "1.2.0";
struct Definition {
    bool valid = false;
    std::string error, selection, title, body;
    AiConstructionPlanCompileResult construction;
    AiConstructionAssetUseResult use;
};
Definition CompileReadable(const std::string& json, const AiConstructionPlanCompileOptions& options);
inline std::string Quote(const std::string& value) {
    std::string out = "\""; const char* hex = "0123456789abcdef";
    for (unsigned char c : value) {
        if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else { if (c == '"' || c == '\\') out += '\\'; out += char(c); }
    }
    return out + '"';
}
struct Observation {
    bool isolated = false, identityMatches = false, grounded = false;
    bool exactSupport = false, lineOfSight = false, moving = false;
    DirectX::XMFLOAT3 feet = {};
    float radius = 0, skin = 0;
    bool heightWorldReady = false;
};
struct State {
    Definition definition;
    std::string session, request, lastReason;
    bool occupied = false;
    uint64_t revision = 0;
    std::string Admission(const Observation& o, float interactionRange=0) const {
        if (!definition.valid) return "interaction_not_configured";
        if (!o.isolated) return "interaction_isolation_required";
        if (!o.identityMatches) return "interaction_binding_stale";
        if (o.moving) return "interaction_player_moving";
        if (!o.grounded || !o.exactSupport) return "interaction_support_required";
        if (o.radius <= 0 || o.skin <= 0 || !std::isfinite(o.radius) || !std::isfinite(o.skin) || !std::isfinite(o.feet.x) || !std::isfinite(o.feet.y) || !std::isfinite(o.feet.z))
            return "interaction_observation_invalid";
        const auto& p = definition.use.route.back();
        const float dx = p.x-o.feet.x, dz = p.z-o.feet.z;
        if (std::hypot(dx,dz) > (interactionRange>0?interactionRange:o.radius+o.skin) || std::abs(p.y-o.feet.y) > 2*o.skin)
            return "interaction_out_of_range";
        if (!o.lineOfSight) return "interaction_occluded";
        return {};
    }
    bool Configure(Definition value, const std::string& owner, bool actualGeometryMatches, std::string& error) {
        if (definition.valid) { error = "interaction_already_configured"; return false; }
        if (!value.valid || owner.empty() || !actualGeometryMatches) {
            error = value.error.empty() ? "interaction_geometry_binding_required" : value.error; return false;
        }
        definition = std::move(value); session = owner; ++revision; lastReason = "configured"; return true;
    }
    bool Open(const std::string& owner, const std::string& selection, const std::string& id, const Observation& o, std::string& error) {
        if (owner != session) { error="interaction_session_mismatch"; return false; }
        if (selection != definition.selection) { error="interaction_selection_mismatch"; return false; }
        if (occupied) { error="interaction_occupied"; return false; }
        error=Admission(o); if (!error.empty()) return false;
        occupied=true; request=id; ++revision; lastReason="document_open"; return true;
    }
    bool Release(const std::string& owner, const std::string& reason, std::string& error) {
        if (owner != session) { error="interaction_session_mismatch"; return false; }
        if (occupied) { occupied=false; ++revision; }
        lastReason=reason; return true;
    }
    std::string Json() const {
        std::ostringstream out;
        out << "{\"configured\":" << (definition.valid?"true":"false")
            << ",\"occupied\":" << (occupied?"true":"false") << ",\"revision\":" << revision
            << ",\"sessionId\":" << Quote(session) << ",\"selection\":" << Quote(definition.selection)
            << ",\"requestId\":" << Quote(request) << ",\"reason\":" << Quote(lastReason)
            << ",\"title\":" << Quote(definition.title) << ",\"documentText\":" << Quote(occupied?definition.body:"")
            << ",\"behavior\":\"open_readable\",\"comprehensionVerified\":false,\"productionContentMutated\":false}";
        return out.str();
    }
};

// A bounded resource hand-in, not an inventory system or a physical gate.
// Both visit positions are derived from compiled support surfaces. The caller
// supplies intent/identities; only live engine observations admit transitions.
struct OutcomeDefinition {
    bool valid = false;
    bool requiresHeightWorldGate = false;
    std::string error, id, resourceId, title, missingMessage, acquiredMessage, completedMessage;
    Definition source, destination;
};
OutcomeDefinition CompileOutcome(const std::string& json, const AiConstructionPlanCompileOptions& options);
struct OutcomeDefinitions {std::vector<OutcomeDefinition> items;std::string error;};
OutcomeDefinitions CompileOutcomes(const std::string& json, const AiConstructionPlanCompileOptions& options);
inline bool OutcomeHeightGraphAdmitted(const OutcomeDefinition& d, const AiNativeHeightRoute::Graph& g, bool actualPartsBound) {
    if (!d.requiresHeightWorldGate) return true;
    if (!actualPartsBound || !g.ready || !g.error.empty() || g.probes.empty() || g.checked!=g.probes.size()) return false;
    for (const auto* endpoint : {&d.source,&d.destination}) {
        if (endpoint->use.route.empty()) return false;
        const auto p=endpoint->use.route.back(); bool found=false;
        for (const auto& n:g.nodes) if (std::abs(n.point.x-p.x)<.002f && std::abs(n.point.y-p.y)<.002f && std::abs(n.point.z-p.z)<.002f)
            for (int i:n.supports) if(i>=0 && i<int(g.parts.size()) && g.parts[i].id==endpoint->use.supportPartId) found=true;
        if(!found)return false;
    }
    return true;
}
struct OutcomeState {
    OutcomeDefinition definition;
    std::string session, lastReason, feedback;
    bool collected = false, completed = false;
    uint32_t tokenCount = 0;
    uint64_t revision = 0;
    std::string Admission(bool collect,const Observation& observation) const {
        if(definition.requiresHeightWorldGate&&!observation.heightWorldReady)return "outcome_height_world_gate_required";
        State s;s.definition=collect?definition.source:definition.destination;
        // Interaction reach is NOT a physics/capsule tolerance. Only the new
        // visible assemblies expose a 0.9m standing zone on the exact support.
        bool visible=false;
        const std::string role=collect?"source":"destination",piece=collect?"body":"desk";
        for(const auto& p:s.definition.construction.parts){
            if(p.anchorPartId!=s.definition.use.supportPartId)continue;
            visible|=p.partId=="activity-"+role+"-"+piece || p.partId=="activity-"+definition.id+"-"+role+"-"+piece;
            // Partition compilation renames final part IDs, never source IDs.
            // Only native provenance plus the exact resolved support can prove
            // the same assembly; arbitrary namespace/prefix matches cannot.
            if(!s.definition.construction.partitionedWorldEvidenceJson.empty() &&
               p.semanticRole=="activity_object" && p.relation=="activity_object_on_support")
                for(const auto& binding:s.definition.construction.verticalStructureBindings)
                    if(binding.partId==p.partId && (binding.sourceId=="activity-"+role || binding.sourceId=="activity-"+definition.id+"-"+role))visible=true;
        }
        return s.Admission(observation,visible?.9f:0.f);
    }
    bool Configure(OutcomeDefinition value, const std::string& owner, bool geometryMatches, std::string& error, bool heightWorldReady=false) {
        if (definition.valid) { error="outcome_already_configured"; return false; }
        if (value.requiresHeightWorldGate && !heightWorldReady) { error="outcome_height_world_gate_required"; return false; }
        if (!value.valid || owner.empty() || !geometryMatches) {
            error=value.error.empty()?"outcome_geometry_binding_required":value.error; return false;
        }
        definition=std::move(value); session=owner; ++revision; lastReason="configured";
        feedback=definition.missingMessage; return true;
    }
    bool Act(const std::string& owner, bool collect, const Observation& observation, std::string& error) {
        if (!definition.valid) { error="outcome_not_configured"; return false; }
        if (owner!=session) { error="interaction_session_mismatch"; return false; }
        if (definition.requiresHeightWorldGate && !observation.heightWorldReady) { error="outcome_height_world_gate_required"; return false; }
        error=Admission(collect,observation); if (!error.empty()) return false;
        if (collect && collected) { error="outcome_already_collected"; return false; }
        if (!collect && completed) { error="outcome_already_completed"; return false; }
        if (!collect && tokenCount!=1) {
            error="outcome_resource_required"; return false;
        }
        if (collect) { collected=true; tokenCount=1; lastReason="resource_collected"; feedback=definition.acquiredMessage; }
        else { tokenCount=0; completed=true; lastReason="outcome_completed"; feedback=definition.completedMessage; }
        ++revision; return true;
    }
    std::string Json() const {
        std::ostringstream out;
        out << "{\"configured\":" << (definition.valid?"true":"false") << ",\"sessionId\":" << Quote(session)
            << ",\"outcomeId\":" << Quote(definition.id) << ",\"resourceId\":" << Quote(definition.resourceId)
            << ",\"collected\":" << (collected?"true":"false") << ",\"completed\":" << (completed?"true":"false")
            << ",\"tokenCount\":" << tokenCount << ",\"revision\":" << revision << ",\"reason\":" << Quote(lastReason)
            << ",\"feedback\":" << Quote(feedback) << ",\"endpoints\":[";
        bool first=true;
        for (const auto* d:{&definition.source,&definition.destination}) {
            if (!first) out << ','; first=false;
            const auto p=d->use.route.empty()?DirectX::XMFLOAT3{}:d->use.route.back();
            out << "{\"supportPartId\":" << Quote(d->use.supportPartId) << ",\"point\":[" << p.x << ',' << p.y << ',' << p.z << "]}";
        }
        out << "],\"requiresHeightWorldGate\":" << (definition.requiresHeightWorldGate?"true":"false")
            << ",\"physicalAccessChanged\":false,\"gameplayUsefulnessVerified\":false,\"productionContentMutated\":false}";
        return out.str();
    }
};
// Atomic collection configuration; resource ownership lives in each state, not
// a shared token counter. Empty identity remains valid only for legacy singles.
struct OutcomeSet {
    std::vector<OutcomeState> states;
    std::string session;
    bool Configured()const{return !states.empty();}
    bool Configure(const OutcomeDefinitions& definitions,const std::string& owner,bool bound,bool heightReady,std::string& error){
        if(Configured()){error="outcome_already_configured";return false;}
        if(!definitions.error.empty()||definitions.items.empty()||definitions.items.size()>2){error=definitions.error.empty()?"outcome_definition_invalid":definitions.error;return false;}
        if(definitions.items.size()==2){const auto& a=definitions.items[0];const auto& b=definitions.items[1];
            if(a.id==b.id||a.resourceId==b.resourceId||a.source.use.supportPartId==b.source.use.supportPartId||a.source.use.supportPartId==b.destination.use.supportPartId||a.destination.use.supportPartId==b.source.use.supportPartId||a.destination.use.supportPartId==b.destination.use.supportPartId){error="outcome_collection_identity_conflict";return false;}
        }
        std::vector<OutcomeState> pending;
        for(const auto& d:definitions.items){OutcomeState s;if(!s.Configure(d,owner,bound,error,heightReady))return false;pending.push_back(std::move(s));}
        states=std::move(pending);session=owner;return true;
    }
    OutcomeState* Select(const std::string& owner,const std::string& id,const std::string& resource,std::string& error){
        if(!Configured()){error="outcome_not_configured";return nullptr;}
        if(owner!=session){error="interaction_session_mismatch";return nullptr;}
        if(states.size()>1&&(id.empty()||resource.empty())){error="outcome_identity_required";return nullptr;}
        for(auto& s:states)if(s.definition.id==id||(states.size()==1&&id.empty())){
            if(!resource.empty()&&resource!=s.definition.resourceId){error="outcome_resource_mismatch";return nullptr;}return &s;
        }
        error="outcome_identity_unknown";return nullptr;
    }
    std::string Json()const{
        if(states.empty())return OutcomeState{}.Json();
        if(states.size()==1)return states.front().Json();
        uint32_t tokens=0;bool completed=true,collected=true;uint64_t revision=0;
        for(const auto& s:states){tokens+=s.tokenCount;completed&=s.completed;collected&=s.collected;revision+=s.revision;}
        std::ostringstream o;o<<"{\"configured\":true,\"sessionId\":"<<Quote(session)<<",\"tokenCount\":"<<tokens<<",\"completed\":"<<(completed?"true":"false")<<",\"collected\":"<<(collected?"true":"false")<<",\"revision\":"<<revision<<",\"outcomes\":[";
        for(size_t i=0;i<states.size();i++){if(i)o<<',';o<<states[i].Json();}
        o<<"],\"physicalAccessChanged\":false,\"gameplayUsefulnessVerified\":false,\"productionContentMutated\":false}";return o.str();
    }
};
struct OutcomePrompt {std::string text,method;bool available=false;std::string outcomeId,resourceId,title;};
inline OutcomePrompt Prompt(const OutcomeState& state,const Observation& source,const Observation& destination){
    if(!state.definition.valid)return {};
    if(state.completed)return {state.definition.completedMessage,"",false};
    const auto distance=[](const Definition& d,const Observation& o){const auto& p=d.use.route.back();return std::hypot(p.x-o.feet.x,p.z-o.feet.z)+std::abs(p.y-o.feet.y);};
    const bool collect=distance(state.definition.source,source)<distance(state.definition.destination,destination);
    const auto& o=collect?source:destination;const auto& d=collect?state.definition.source:state.definition.destination;
    if(distance(d,o)>3.f)return {state.feedback,"",false};
    if(collect&&state.collected)return {state.definition.acquiredMessage,"",false};
    const auto error=state.Admission(collect,o);
    if(!error.empty())return {error=="interaction_out_of_range"?std::string(collect?u8"\u9760\u8fd1\u8d44\u6e90\u7bb1\u524d\uff0c\u6309 E \u9886\u53d6\u3002":u8"\u9760\u8fd1\u767b\u8bb0\u53f0\u524d\uff0c\u6309 E \u63d0\u4ea4\u3002"):u8"\u4ea4\u4e92\u6682\u4e0d\u53ef\u7528\uff1a"+error,"",false};
    return {collect?u8"[E] \u9886\u53d6\u8d44\u6e90":state.tokenCount?u8"[E] \u63d0\u4ea4\u5e76\u5b8c\u6210":state.definition.missingMessage,collect?"collectResource":"completeOutcome",true};
}
inline OutcomePrompt Prompt(const OutcomeSet& set,const std::vector<std::pair<Observation,Observation>>& observations){
    if(set.states.size()!=observations.size())return {};
    float nearest=1e30f;OutcomePrompt result;
    for(size_t i=0;i<set.states.size();i++){
        const auto& s=set.states[i];const auto& obs=observations[i];
        for(bool collect:{true,false}){const auto& d=collect?s.definition.source:s.definition.destination;const auto& o=collect?obs.first:obs.second;
            const auto& p=d.use.route.back();const float distance=std::hypot(p.x-o.feet.x,p.z-o.feet.z)+std::abs(p.y-o.feet.y);
            if(distance<nearest){nearest=distance;result=Prompt(s,obs.first,obs.second);result.outcomeId=s.definition.id;result.resourceId=s.definition.resourceId;result.title=s.definition.title;}
        }
    }
    return result;
}
}
