// Shared native cube authoring. Included in the kernel's private namespace.
// No scene writes, collision claims, consumer-specific cases or second parser.
using DirectX::XMFLOAT3;
using DirectX::XMMATRIX;
XMFLOAT3 ModelSub(XMFLOAT3 a, XMFLOAT3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
XMFLOAT3 ModelScale(XMFLOAT3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
float ModelDot(XMFLOAT3 a,XMFLOAT3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
XMMATRIX ModelRotation(XMFLOAT3 e) { return DirectX::XMMatrixRotationRollPitchYaw(e.x,e.y,e.z); }
XMFLOAT3 ModelVector(XMFLOAT3 v,const XMMATRIX& r) {
    XMFLOAT3 out; DirectX::XMStoreFloat3(&out,DirectX::XMVector3TransformNormal(DirectX::XMLoadFloat3(&v),r)); return out;
}
XMFLOAT3 ModelEuler(const XMMATRIX& r) {
    DirectX::XMFLOAT4X4 m; DirectX::XMStoreFloat4x4(&m,r);
    const float pitch=std::asin(std::clamp(-m._32,-1.0f,1.0f));
    // DirectX row vectors: Rz(roll) * Rx(pitch) * Ry(yaw).
    if(std::abs(std::cos(pitch))>0.00001f) return {pitch,std::atan2(m._31,m._33),std::atan2(m._12,m._22)};
    return {pitch,std::atan2(-m._13,m._11),0};
}
bool ModelKeys(const JsonValue& j,std::initializer_list<const char*> names) {
    if(j.type!=JsonValue::Type::Object) return false;
    for(const auto& p:j.object) {
        bool found=false; for(const char* n:names) if(p.first==n) found=true;
        if(!found) return false;
    } return true;
}
int ModelAxis(const std::string& a) { return a=="x"?0:a=="y"?1:a=="z"?2:-1; }
float ModelAt(XMFLOAT3 v,int i) { return i==0?v.x:i==1?v.y:v.z; }
void ModelSet(XMFLOAT3& v,int i,float x) { if(i==0)v.x=x;else if(i==1)v.y=x;else v.z=x; }
XMFLOAT3 ModelUnit(int a) { return {a==0?1.0f:0.0f,a==1?1.0f:0.0f,a==2?1.0f:0.0f}; }
bool IsModelRelation(const std::string& s) {
    return s=="model_parent_local" || s=="model_surface_attach" || s=="model_fit_between";
}
bool ResolveModelRelation(const SourcePart& s,const AiConstructionResolvedPart& anchor,
    const std::vector<AiConstructionResolvedPart>& parts,const std::map<std::string,std::size_t>& ids,
    AiConstructionResolvedPart& out,std::string& error) {
    const XMMATRIX frame=ModelRotation(anchor.rotationEulerRadians);
    XMFLOAT3 local=s.offset;
    if(s.relation=="model_surface_attach") {
        const std::string face=s.modelFace;
        const int axis=face.size()==2?ModelAxis(face.substr(1)):-1;
        if(axis<0 || (face[0]!='+' && face[0]!='-') || !RotationIsZero(s.rotation) || std::abs(ModelAt(local,axis))>kEpsilon) {
            error="surface attach needs +/-x/y/z, zero normal offset and inherited orientation"; return false;
        }
        for(int a=0;a<3;++a) if(a!=axis && std::abs(ModelAt(local,a))+ModelAt(s.size,a)*.5f>ModelAt(anchor.size,a)*.5f+kEpsilon) {
            error="attached footprint exceeds anchor face; use explicit parent-local placement for overhang"; return false;
        }
        ModelSet(local,axis,(face[0]=='+'?1.0f:-1.0f)*((ModelAt(anchor.size,axis)+ModelAt(s.size,axis))*.5f+s.gap));
    }
    out.position=Add(anchor.position,ModelVector(local,frame));
    out.rotationEulerRadians=ModelEuler(ModelRotation(s.rotation)*frame);
    if(s.relation=="model_fit_between") {
        const auto target=ids.find(s.targetPartId);
        if(target==ids.end() || !RotationIsZero(s.rotation) || s.gap!=0) {error="fit needs an earlier target and derives rotation/length without gap";return false;}
        const auto& t=parts[target->second];
        const XMFLOAT3 end=Add(t.position,ModelVector(s.targetOffset,ModelRotation(t.rotationEulerRadians)));
        const XMFLOAT3 delta=ModelSub(end,out.position); const float length=std::sqrt(ModelDot(delta,delta));
        if(length<.05f || length>kMaximumPartSize) {error="fit length outside 0.05..64m";return false;}
        out.position=Add(out.position,ModelScale(delta,.5f)); out.size.z=length;
        out.rotationEulerRadians={-std::asin(std::clamp(delta.y/length,-1.0f,1.0f)),std::atan2(delta.x,delta.z),0};
    } else if(s.relation=="model_parent_local" && s.gap!=0) {error="parent-local uses offset, not gap";return false;}
    return true;
}
struct ModelBounds { XMFLOAT3 min{1e30f,1e30f,1e30f},max{-1e30f,-1e30f,-1e30f}; };
void ModelInclude(ModelBounds& b,XMFLOAT3 p) {
    for(int a=0;a<3;++a) {ModelSet(b.min,a,std::min(ModelAt(b.min,a),ModelAt(p,a)));ModelSet(b.max,a,std::max(ModelAt(b.max,a),ModelAt(p,a)));}
}
void ModelPartBounds(ModelBounds& b,const AiConstructionResolvedPart& p,XMFLOAT3 pivot,const XMMATRIX& inverse) {
    for(int n=0;n<8;++n) {
        XMFLOAT3 corner{p.size.x*(n&1?.5f:-.5f),p.size.y*(n&2?.5f:-.5f),p.size.z*(n&4?.5f:-.5f)};
        ModelInclude(b,ModelVector(ModelSub(Add(p.position,ModelVector(corner,ModelRotation(p.rotationEulerRadians))),pivot),inverse));
    }
}
bool ModelSafe(const AiConstructionResolvedPart& p) {
    if(!PositiveSize(p.size) || !InRange(p.position,kMaximumCoordinate) || !InRange(p.rotationEulerRadians,6.283186f)) return false;
    if(p.traversalRole=="support" && !RotationIsZero(p.rotationEulerRadians)) return false;
    ModelBounds b;ModelPartBounds(b,p,{},DirectX::XMMatrixIdentity());
    return InRange(b.min,kMaximumCoordinate)&&InRange(b.max,kMaximumCoordinate);
}
bool ModelSelect(const JsonValue& j,const std::map<std::string,std::size_t>& ids,std::vector<std::size_t>& out) {
    const auto* list=j.Find("partIds"); if(!list || list->type!=JsonValue::Type::Array || list->array.empty() || list->array.size()>kMaximumParts)return false;
    std::set<std::string> seen;
    for(const auto& id:list->array) {
        if(id.type!=JsonValue::Type::String || !seen.insert(id.string).second || !ids.count(id.string))return false;
        out.push_back(ids.at(id.string));
    }return true;
}
bool ApplyModelToolkit(const JsonValue& root,AiConstructionPlanCompileResult& result,std::string& error) {
    if(!root.Find("modelOperations") && !root.Find("modelTransform") && !root.Find("modelChecks"))return true;
    auto fail=[&](const std::string& text){error=text;return false;};
    std::map<std::string,std::size_t> ids;
    for(std::size_t i=0;i<result.parts.size();++i)ids[result.parts[i].partId]=i;
    const auto* ops=root.Find("modelOperations");
    std::set<std::string> operationIds;
    if(ops) {
        if(ops->type!=JsonValue::Type::Array || ops->array.empty() || ops->array.size()>64)return fail("modelOperations requires 1..64 operations");
        for(const auto& op:ops->array) {
            std::string id,kind,pivotId,targetId,axis; XMFLOAT3 offset{},rotation{},counts{1,1,1},gaps{};float scale=1,count=1,radius=0,phase=0;
            if(!ModelKeys(op,{"operationId","kind","partIds","pivotPartId","targetPartId","offset","rotationEulerRadians","uniformScale","axis","count","counts","gaps","radius","phaseRadians"}) ||
                !GetString(op,"operationId",id) || !GetString(op,"kind",kind) || !GetString(op,"pivotPartId",pivotId) || !GetString(op,"targetPartId",targetId) ||
                !GetFloat3(op,"offset",offset,false) || !GetFloat3(op,"rotationEulerRadians",rotation,false) || !GetFloat3(op,"counts",counts,false) || !GetFloat3(op,"gaps",gaps,false) ||
                !GetString(op,"axis",axis,false) || !GetNumber(op,"uniformScale",scale,false) || !GetNumber(op,"count",count,false) || !GetNumber(op,"radius",radius,false) || !GetNumber(op,"phaseRadians",phase,false) ||
                !ids.count(pivotId) || !ids.count(targetId) || !operationIds.insert(id).second || !InRange(offset,kMaximumOffset) || !InRange(rotation,6.283186f) || scale<.05f || scale>20 || !std::isfinite(scale))return fail(id+": invalid group fields/identity/scale/frame");
            if(kind!="duplicate_group" && kind!="mirror_group" && kind!="linear_group" && kind!="grid_group" && kind!="radial_group")return fail(id+": unsupported group kind");
            if((kind!="mirror_group" && kind!="linear_group" && op.Find("axis")) || (kind!="linear_group" && kind!="radial_group" && op.Find("count")) ||
                (kind!="grid_group" && op.Find("counts")) || (kind!="grid_group" && kind!="linear_group" && op.Find("gaps")) ||
                (kind!="radial_group" && (op.Find("radius") || op.Find("phaseRadians"))))return fail(id+": fields do not belong to group kind");
            std::vector<std::size_t> selected;if(!ModelSelect(op,ids,selected))return fail(id+": unresolved/duplicate/empty partIds");
            const auto pivot=result.parts[ids[pivotId]],target=result.parts[ids[targetId]];
            const XMMATRIX inverse=DirectX::XMMatrixTranspose(ModelRotation(pivot.rotationEulerRadians));
            const XMMATRIX targetR=ModelRotation(target.rotationEulerRadians),baseR=ModelRotation(rotation)*targetR;
            const XMFLOAT3 center=Add(target.position,ModelVector(offset,targetR));
            ModelBounds bounds;for(auto i:selected)ModelPartBounds(bounds,result.parts[i],pivot.position,inverse);
            XMFLOAT3 stride=Add(ModelScale(ModelSub(bounds.max,bounds.min),scale),gaps);
            if(!InRange(gaps,64) || gaps.x<0 || gaps.y<0 || gaps.z<0)return fail(id+": gaps must be nonnegative and <=64m");
            int copies=1,ax=ModelAxis(axis);
            if(kind=="mirror_group" && ax<0)return fail(id+": mirror axis required");
            if(kind=="linear_group" || kind=="radial_group") {
                if(!op.Find("count") || count<2 || count>64 || count!=std::floor(count) || (kind=="linear_group" && ax<0))return fail(id+": count/axis invalid");
                copies=static_cast<int>(count);
            }
            if(kind=="grid_group") {
                if(!op.Find("counts"))return fail(id+": grid counts required");
                for(int a=0;a<3;++a)if(ModelAt(counts,a)<1 || ModelAt(counts,a)>64 || std::floor(ModelAt(counts,a))!=ModelAt(counts,a))return fail(id+": integral grid counts required");
                const float total=counts.x*counts.y*counts.z;if(total>64)return fail(id+": grid count exceeds 64");copies=static_cast<int>(total);
            }
            if(kind=="radial_group" && (!op.Find("radius") || radius<=0 || radius>64 || std::abs(phase)>6.283186f))return fail(id+": radius/phase invalid");
            if(result.parts.size()+copies*selected.size()>kMaximumParts)return fail(id+": expanded 128-part budget exceeded");
            for(int n=0;n<copies;++n) {
                XMFLOAT3 shift{};XMMATRIX frame=baseR;
                if(kind=="linear_group")ModelSet(shift,ax,(n-(copies-1)*.5f)*ModelAt(stride,ax));
                if(kind=="grid_group") {
                    int cell=n;for(int a=0;a<3;++a){int c=static_cast<int>(ModelAt(counts,a));ModelSet(shift,a,(cell%c-(c-1)*.5f)*ModelAt(stride,a));cell/=c;}
                }
                if(kind=="radial_group") {
                    const float angle=phase+6.28318530718f*n/copies;shift={radius*std::sin(angle),0,radius*std::cos(angle)};
                    frame=ModelRotation({0,angle,0})*baseR;
                }
                for(auto i:selected) {
                    auto copy=result.parts[i];
                    copy.partId=id+"."+std::to_string(n)+"."+copy.partId;
                    if(copy.partId.size()>kMaximumStringLength || ids.count(copy.partId))return fail(id+": generated partId collision/length");
                    XMFLOAT3 local=ModelVector(ModelSub(copy.position,pivot.position),inverse);
                    XMMATRIX localR=ModelRotation(copy.rotationEulerRadians)*inverse;
                    if(kind=="mirror_group") {
                        XMFLOAT3 signs{1,1,1};ModelSet(signs,ax,-1);const auto reflect=DirectX::XMMatrixScaling(signs.x,signs.y,signs.z);
                        local=ModelVector(local,reflect);localR=reflect*localR*reflect;
                    }
                    copy.position=Add(Add(center,ModelVector(shift,baseR)),ModelVector(ModelScale(local,scale),frame));
                    copy.rotationEulerRadians=ModelEuler(localR*frame);copy.size=ModelScale(copy.size,scale);
                    copy.anchorPartId=targetId;copy.relation=kind;copy.relationSatisfied=true;
                    if(!ModelSafe(copy))return fail(id+": derived geometry exceeds limits or makes rotated walkable support");
                    ids[copy.partId]=result.parts.size();result.parts.push_back(copy);++result.relationValidationCount;
                }
            }
        }
    }
    if(const auto* t=root.Find("modelTransform")) {
        XMFLOAT3 rotation{},offset{};float scale=1;
        if(!ModelKeys(*t,{"rotationEulerRadians","offset","uniformScale"}) || !GetFloat3(*t,"rotationEulerRadians",rotation,false) || !GetFloat3(*t,"offset",offset,false) ||
            !GetNumber(*t,"uniformScale",scale,false) || !InRange(rotation,6.283186f) || !InRange(offset,kMaximumOffset) || scale<.05f || scale>20 || !std::isfinite(scale))return fail("modelTransform: bounded rotation/offset/uniformScale required; nonuniform shear unsupported");
        const auto frame=ModelRotation(rotation);
        for(auto& p:result.parts) {
            p.position=Add(Add(result.origin,offset),ModelVector(ModelScale(ModelSub(p.position,result.origin),scale),frame));
            p.rotationEulerRadians=ModelEuler(ModelRotation(p.rotationEulerRadians)*frame);p.size=ModelScale(p.size,scale);
        }
    }
    for(const auto& p:result.parts)if(!ModelSafe(p))return fail(p.partId+": derived bounds/size/support invalid");
    if(const auto* checks=root.Find("modelChecks")) {
        if(checks->type!=JsonValue::Type::Array || checks->array.empty() || checks->array.size()>128)return fail("modelChecks: requires 1..128 checks");
        std::set<std::string> checkIds;
        for(const auto& check:checks->array) {
            std::string id,kind,aId,bId,axis="x",otherAxis="x";float tolerance=.001f,minimum=0;XMFLOAT3 maxSize{};
            if(!ModelKeys(check,{"checkId","kind","partIds","fromPartId","toPartId","axis","otherAxis","tolerance","minimum","maxSize"}) ||
                !GetString(check,"checkId",id) || !checkIds.insert(id).second || !GetString(check,"kind",kind) || !GetString(check,"fromPartId",aId,false) || !GetString(check,"toPartId",bId,false) ||
                !GetString(check,"axis",axis,false) || !GetString(check,"otherAxis",otherAxis,false) || !GetNumber(check,"tolerance",tolerance,false) || !GetNumber(check,"minimum",minimum,false) || !GetFloat3(check,"maxSize",maxSize,false) ||
                tolerance<0 || tolerance>.001f || !std::isfinite(tolerance))return fail(id+": invalid check fields or tolerance >1mm/0.001 dot");
            const bool setCheck=kind=="envelope" || kind=="minimum_thickness";
            if((kind=="center_aligned" || kind=="face_contact") && check.Find("otherAxis"))return fail(id+": otherAxis only applies to parallel/perpendicular");
            if(setCheck) {
                if(check.Find("fromPartId") || check.Find("toPartId") || check.Find("axis") || check.Find("otherAxis") ||
                    (kind=="envelope" && check.Find("minimum")) || (kind=="minimum_thickness" && check.Find("maxSize")))return fail(id+": conflicting set-check fields");
                std::vector<std::size_t> selected;if(!ModelSelect(check,ids,selected))return fail(id+": partIds invalid");
                if(kind=="envelope") {
                    if(!check.Find("maxSize") || !PositiveSize(maxSize))return fail(id+": maxSize required");
                    ModelBounds b;for(auto i:selected)ModelPartBounds(b,result.parts[i],{},DirectX::XMMatrixIdentity());
                    for(int a=0;a<3;++a)if(ModelAt(ModelSub(b.max,b.min),a)>ModelAt(maxSize,a)+tolerance)return fail(id+": model exceeds world-axis envelope");
                }else {
                    if(!check.Find("minimum") || minimum<.05f || minimum>64)return fail(id+": minimum thickness out of range");
                    for(auto i:selected)for(int a=0;a<3;++a)if(ModelAt(result.parts[i].size,a)+tolerance<minimum)return fail(id+": component below minimum thickness");
                }
                continue;
            }
            if(check.Find("partIds") || check.Find("minimum") || check.Find("maxSize") || !ids.count(aId) || !ids.count(bId) || aId==bId || ModelAxis(axis)<0 || ModelAxis(otherAxis)<0)return fail(id+": distinct part pair and valid axes required");
            const auto& a=result.parts[ids[aId]];const auto& b=result.parts[ids[bId]];
            const auto ar=ModelRotation(a.rotationEulerRadians),br=ModelRotation(b.rotationEulerRadians);
            const auto av=ModelVector(ModelUnit(ModelAxis(axis)),ar),bv=ModelVector(ModelUnit(ModelAxis(otherAxis)),br);
            const float dot=std::abs(ModelDot(av,bv));
            bool passed=false;
            if(kind=="parallel")passed=1-dot<=tolerance;
            else if(kind=="perpendicular")passed=dot<=tolerance;
            else if(kind=="center_aligned")passed=std::abs(ModelDot(ModelSub(b.position,a.position),av))<=tolerance;
            else if(kind=="face_contact") {
                // Bounded exact box-face test for co-oriented axes, not an AABB collision approximation.
                passed=true;for(int k=0;k<3;++k)if(1-std::abs(ModelDot(ModelVector(ModelUnit(k),ar),ModelVector(ModelUnit(k),br)))>tolerance)passed=false;
                const auto delta=ModelVector(ModelSub(b.position,a.position),DirectX::XMMatrixTranspose(ar));
                const int normal=ModelAxis(axis);
                for(int k=0;k<3;++k) {
                    const float half=(ModelAt(a.size,k)+ModelAt(b.size,k))*.5f;
                    if(k==normal){if(std::abs(std::abs(ModelAt(delta,k))-half)>tolerance)passed=false;}
                    else if(half-std::abs(ModelAt(delta,k))<=tolerance)passed=false;
                }
            }else return fail(id+": unsupported check kind");
            if(!passed)return fail(id+": "+kind+" unsatisfied between "+aId+" and "+bId);
        }
    }
    return true;
}
