// Native composition of authoring assets, not GPU instancing or a second solver.
// Included after the existing model operators; no file/network/scene access.
bool AssetBoundsOverlap(const ModelBounds& a,const ModelBounds& b) {
    for(int axis=0;axis<3;++axis)
        if(ModelAt(a.max,axis)<=ModelAt(b.min,axis)+kEpsilon || ModelAt(b.max,axis)<=ModelAt(a.min,axis)+kEpsilon)return false;
    return true;
}
ModelBounds AssetBounds(const AiConstructionResolvedPart& p) {
    ModelBounds b;ModelPartBounds(b,p,{},DirectX::XMMatrixIdentity());return b;
}
// Conservative axis-aligned standing capsule envelope. Runtime performs the
// unfiltered Jolt sweep; this preflight is not physics or a navigation mesh.
bool AssetRouteSegmentClear(XMFLOAT3 a,XMFLOAT3 b,const AiConstructionResolvedPart& floor,
    const std::vector<AiConstructionResolvedPart>& parts,const AiConstructionPlanCompileOptions& options,
    std::string& reason) {
    const float radius=options.calibratedCapsuleRadius+options.calibratedSkinWidth;
    const float top=floor.position.y+floor.size.y*.5f;
    ModelBounds lane;lane.min={std::min(a.x,b.x)-radius,top+.01f,std::min(a.z,b.z)-radius};
    lane.max={std::max(a.x,b.x)+radius,top+options.calibratedCapsuleHeight,std::max(a.z,b.z)+radius};
    auto fb=AssetBounds(floor);
    if(lane.min.x<fb.min.x-kEpsilon || lane.max.x>fb.max.x+kEpsilon || lane.min.z<fb.min.z-kEpsilon || lane.max.z>fb.max.z+kEpsilon){reason="use_route_exceeds_support";return false;}
    for(const auto& p:parts)if(p.colliderRequested && p.partId!=floor.partId && AssetBoundsOverlap(lane,AssetBounds(p))){reason="use_route_blocked_by:"+p.partId;return false;}
    return true;
}
struct AssetUseDefinition {std::string id,from,to;int axis=2;};
bool AssetFront(const std::string& name,XMFLOAT3& front) {
    if(name=="positive_x")front={1,0,0};else if(name=="negative_x")front={-1,0,0};
    else if(name=="positive_z")front={0,0,1};else if(name=="negative_z")front={0,0,-1};else return false;
    return true;
}
struct AssetPlaced { ModelBounds bounds; XMFLOAT3 front{};std::string support,firstSolid; };
bool AssetSharedAisle(const AssetPlaced& anchor,const std::string& anchorId,const std::string& id,
    const std::string& side,const std::string& facing,XMFLOAT3 front,int axis,
    const AiConstructionResolvedPart& floor,const std::vector<AiConstructionResolvedPart>& members,
    const std::vector<AiConstructionResolvedPart>& scene,const AiConstructionPlanCompileOptions& options,
    AiConstructionAssetUseResult& use,std::string& reason) {
    ModelBounds b;std::string solid;for(const auto& p:members){ModelPartBounds(b,p,{},DirectX::XMMatrixIdentity());if(solid.empty()&&p.colliderRequested)solid=p.partId;}
    auto a=anchor.bounds;int along=2-axis;if(ModelAt(a.min,axis)>ModelAt(b.min,axis))std::swap(a,b);
    const float low=ModelAt(a.max,axis),high=ModelAt(b.min,axis);
    const float alongLow=std::max(ModelAt(a.min,along),ModelAt(b.min,along)),alongHigh=std::min(ModelAt(a.max,along),ModelAt(b.max,along));
    const float radius=options.calibratedCapsuleRadius+options.calibratedSkinWidth;
    if(solid.empty()||high-low<2*radius-kEpsilon||alongHigh-alongLow<2*radius-kEpsilon){reason="shared_aisle_below_calibration";return false;}
    auto all=scene;all.insert(all.end(),members.begin(),members.end());
    XMFLOAT3 start{floor.position.x,floor.position.y+floor.size.y*.5f,floor.position.z},target=start;
    ModelSet(target,axis,(low+high)*.5f);ModelSet(target,along,(alongLow+alongHigh)*.5f);
    std::vector<XMFLOAT3> chosen;float best=1e30f;
    for(int sign:{-1,1})for(int bendAxis:{0,2}){
        auto entry=target;ModelSet(entry,along,(sign<0?std::min(ModelAt(a.min,along),ModelAt(b.min,along)):std::max(ModelAt(a.max,along),ModelAt(b.max,along)))+sign*(radius+.05f));
        auto bend=start;ModelSet(bend,bendAxis,ModelAt(entry,bendAxis));
        std::vector<XMFLOAT3> route{start,bend,entry,target};bool valid=true;float cost=0;
        for(size_t n=1;n<route.size();++n){if(!AssetRouteSegmentClear(route[n-1],route[n],floor,all,options,reason)){valid=false;break;}cost+=std::abs(route[n].x-route[n-1].x)+std::abs(route[n].z-route[n-1].z);}
        if(valid&&cost<best){chosen=route;best=cost;}
    }
    if(chosen.empty())return false;
    use={id,"shared-aisle",floor.partId,anchor.firstSolid,solid,high-low,2*radius,0,chosen};
    use.adjacentInstanceId=anchorId;use.relativeSide=side;use.facing=facing;use.frontDirection=front;use.separationAxis=axis;return true;
}
bool AssetResolveUse(const std::vector<AssetUseDefinition>& uses,const std::string& id,int turn,
    const AiConstructionResolvedPart& floor,const std::vector<AiConstructionResolvedPart>& members,
    const std::vector<AiConstructionResolvedPart>& scene,const AiConstructionPlanCompileOptions& options,
    std::vector<AiConstructionAssetUseResult>& output,std::string& reason) {
    auto all=scene;all.insert(all.end(),members.begin(),members.end());
    ModelBounds group;for(const auto& p:members)ModelPartBounds(group,p,{},DirectX::XMMatrixIdentity());
    const float radius=options.calibratedCapsuleRadius+options.calibratedSkinWidth;
    const float top=floor.position.y+floor.size.y*.5f;
    for(const auto& use:uses){
        const AiConstructionResolvedPart *a=nullptr,*b=nullptr;
        for(const auto& p:members){if(p.partId==id+"."+use.from)a=&p;if(p.partId==id+"."+use.to)b=&p;}
        if(!a || !b || !a->colliderRequested || !b->colliderRequested){reason="use_members_must_be_solid:"+use.id;return false;}
        // Bound corridors only support axis-aligned member faces, including quarter turns.
        for(const auto* p:{a,b})for(int axis=0;axis<3;++axis){float angle=ModelAt(p->rotationEulerRadians,axis)/DirectX::XM_PIDIV2;if(std::abs(angle-std::round(angle))>.001f){reason="use_member_faces_not_axis_aligned:"+use.id;return false;}}
        int gapAxis=(turn%2)?2-use.axis:use.axis,longAxis=2-gapAxis;
        auto ab=AssetBounds(*a),bb=AssetBounds(*b);
        if(ModelAt(ab.min,gapAxis)>ModelAt(bb.min,gapAxis))std::swap(ab,bb);
        float lo=ModelAt(ab.max,gapAxis),hi=ModelAt(bb.min,gapAxis);
        float alongLo=std::max(ModelAt(ab.min,longAxis),ModelAt(bb.min,longAxis));
        float alongHi=std::min(ModelAt(ab.max,longAxis),ModelAt(bb.max,longAxis));
        if(hi-lo+kEpsilon<2*radius || alongHi-alongLo+kEpsilon<2*radius){reason="use_clearance_below_calibration:"+use.id+":measured="+std::to_string(hi-lo)+":required="+std::to_string(2*radius);return false;}
        XMFLOAT3 target{floor.position.x,top,floor.position.z};ModelSet(target,gapAxis,(lo+hi)*.5f);ModelSet(target,longAxis,(alongLo+alongHi)*.5f);
        std::vector<XMFLOAT3> chosen;float cost=1e30f;
        for(int sign:{-1,1}){
            auto entry=target;ModelSet(entry,longAxis,(sign<0?ModelAt(group.min,longAxis):ModelAt(group.max,longAxis))+sign*(radius+.05f));
            XMFLOAT3 start{floor.position.x,top,floor.position.z};
            for(int bendAxis:{0,2}){
                auto bend=start;ModelSet(bend,bendAxis,ModelAt(entry,bendAxis));
                std::vector<XMFLOAT3> route{start,bend,entry,target};bool clear=true;float distance=0;
                for(size_t n=1;n<route.size();++n){if(!AssetRouteSegmentClear(route[n-1],route[n],floor,all,options,reason)){clear=false;break;}distance+=std::abs(route[n].x-route[n-1].x)+std::abs(route[n].z-route[n-1].z);}
                if(clear && distance<cost){chosen=route;cost=distance;}
            }
        }
        if(chosen.empty())return false;
        output.push_back({id,use.id,floor.partId,id+"."+use.from,id+"."+use.to,hi-lo,2*radius,0,chosen});
    }
    return true;
}

bool ApplyModelAssetInstancesAttempt(const JsonValue& root, AiConstructionPlanCompileResult& result,
    const AiConstructionPlanCompileOptions& options, std::string& error,
    const std::map<std::string,size_t>& choices,std::vector<std::pair<std::string,size_t>>& alternatives) {
    const auto* definitions=root.Find("modelAssets"); const auto* instances=root.Find("assetInstances");
    if(!definitions && !instances) return true;
    auto fail=[&](const std::string& reason){error=reason;return false;};
    if(result.planKind!="level_blockout" || !definitions || !instances ||
        definitions->type!=JsonValue::Type::Array || definitions->array.empty() || definitions->array.size()>16 ||
        instances->type!=JsonValue::Type::Array || instances->array.empty() || instances->array.size()>32)
        return fail("level_blockout requires 1..16 modelAssets and 1..32 assetInstances");
    if(!std::isfinite(options.calibratedCapsuleRadius) || !std::isfinite(options.calibratedCapsuleHeight) ||
        !std::isfinite(options.calibratedSkinWidth) || !std::isfinite(options.calibratedCameraRadius) ||
        options.calibratedCapsuleRadius<=0 || options.calibratedSkinWidth<=0 || options.calibratedCameraRadius<0 ||
        options.calibratedCapsuleHeight<2*options.calibratedCapsuleRadius)return fail("asset_use_calibration_invalid");
    struct Asset { std::string version; AiConstructionPlanCompileResult model; std::vector<AssetUseDefinition> uses; XMFLOAT3 front{}; };
    std::map<std::string,Asset> assets;
    for(const auto& definition:definitions->array) {
        std::string id,version;
        if(!ModelKeys(definition,{"assetId","version","plan","useCorridors","frontAxis"}) || !GetString(definition,"assetId",id) ||
            !GetString(definition,"version",version) || assets.count(id)) return fail("duplicate or malformed asset definition");
        const auto* plan=definition.Find("plan"); std::string kind;
        if(!plan || !GetString(*plan,"planKind",kind) || kind!="compound_model" ||
            plan->Find("modelAssets") || plan->Find("assetInstances") || plan->Find("topologyContracts") ||
            plan->Find("spatialContracts") || plan->Find("boundaryPrograms")) return fail(id+": non-nested compound_model required");
        auto model=CompileConstructionRoot(*plan,options);
        if(!model.valid) return fail(id+": "+model.errorCode+": "+model.message);
        for(const auto& part:model.parts)
            if(part.traversalRole=="support" || part.colorRole=="walkable_floor")
                return fail(id+": asset members cannot supply or disguise map floors");
        std::vector<AssetUseDefinition> uses;std::set<std::string> useIds;
        if(const auto* list=definition.Find("useCorridors")){
            if(list->type!=JsonValue::Type::Array || list->array.empty() || list->array.size()>8)return fail(id+": 1..8 use corridors required");
            for(const auto& item:list->array){AssetUseDefinition use;std::string axis;
                if(!ModelKeys(item,{"corridorId","fromPartId","toPartId","gapAxis"}) || !GetString(item,"corridorId",use.id) || !GetString(item,"fromPartId",use.from) || !GetString(item,"toPartId",use.to) || !GetString(item,"gapAxis",axis) || (axis!="x" && axis!="z") || use.from==use.to || !useIds.insert(use.id).second)return fail(id+": invalid use corridor; no caller clearance override");
                use.axis=axis=="x"?0:2;uses.push_back(use);
                for(const auto& memberId:{use.from,use.to}){
                    bool found=false;for(const auto& part:model.parts)if(part.partId==memberId && part.colliderRequested)found=true;
                    if(!found)return fail(id+": use_members_must_be_solid:"+memberId);
                }
            }
        }
        XMFLOAT3 front{};std::string frontAxis;
        if(!GetString(definition,"frontAxis",frontAxis,false) || (!frontAxis.empty()&&!AssetFront(frontAxis,front)))return fail(id+": invalid_front_axis");
        assets.emplace(id,Asset{version,std::move(model),std::move(uses),front});
    }
    std::set<std::string> ids,instanceIds,usedAssets;
    for(const auto& p:result.parts) ids.insert(p.partId);
    const std::size_t shellCount=result.parts.size();
    std::map<std::string,AssetPlaced> placed;
    for(const auto& instance:instances->array) {
        std::string id,assetId,version,supportId; XMFLOAT3 offset{}; float turns=0,scale=1;
        std::string placement;bool placementValid=GetString(instance,"placement",placement,false);bool automatic=placement=="automatic_room",related=placement=="related_asset";
        if(!placementValid || (!placement.empty() && !automatic && !related) || ((automatic||related) && (instance.Find("surfaceOffset") || instance.Find("quarterTurns"))) ||
            !ModelKeys(instance,{"instanceId","assetId","version","supportPartId","surfaceOffset","quarterTurns","uniformScale","placement","functionalRelation"}) ||
            !GetString(instance,"instanceId",id) || !GetString(instance,"assetId",assetId) ||
            !GetString(instance,"version",version) || !GetString(instance,"supportPartId",supportId) ||
            !GetFloat3(instance,"surfaceOffset",offset,false) || !GetNumber(instance,"quarterTurns",turns,false) ||
            !GetNumber(instance,"uniformScale",scale,false) || !instanceIds.insert(id).second ||
            !InRange(offset,kMaximumOffset) || offset.y!=0 || turns!=std::floor(turns) || turns<0 || turns>3 ||
            !std::isfinite(scale) || scale<.05f || scale>20) return fail(id+": invalid instance fields/identity; no world Transform overrides");
        const auto asset=assets.find(assetId);
        if(asset==assets.end() || version!=asset->second.version) return fail(id+": asset reference/version unresolved");
        const AiConstructionResolvedPart* support=nullptr;
        for(std::size_t n=0;n<shellCount;++n) if(result.parts[n].partId==supportId) support=&result.parts[n];
        if(!support || support->traversalRole!="support" || !support->colliderRequested || !RotationIsZero(support->rotationEulerRadians))
            return fail(id+": earlier solid axis-aligned map support required");
        // Copy before appending: vector growth must not invalidate the support.
        const auto floor=*support; const auto& model=asset->second.model;
        std::string anchorId,side,facing;AssetPlaced anchor;std::vector<XMFLOAT3> directions;
        const auto* relation=instance.Find("functionalRelation");
        if(related){
            if(!relation || !ModelKeys(*relation,{"anchorInstanceId","side","facing"}) || !GetString(*relation,"anchorInstanceId",anchorId) || !GetString(*relation,"side",side) || !GetString(*relation,"facing",facing) || !placed.count(anchorId))return fail(id+": related_asset_requires_earlier_anchor");
            anchor=placed.at(anchorId);size_t roomCount=0;for(const auto& item:instances->array){std::string s;if(GetString(item,"supportPartId",s)&&s==supportId)++roomCount;}
            if(roomCount<2||roomCount>4||anchor.support!=supportId)return fail(id+": related_asset_requires_same_room_2_to_4_members");
            if(std::abs(anchor.front.x)+std::abs(anchor.front.z)<.5f || std::abs(asset->second.front.x)+std::abs(asset->second.front.z)<.5f)return fail(id+": related_asset_front_axis_required");
            if(facing!="toward_anchor" && facing!="same_as_anchor")return fail(id+": invalid_related_facing");
            const XMFLOAT3 right{anchor.front.z,0,-anchor.front.x};
            if(side=="front")directions={anchor.front};else if(side=="back")directions={ModelScale(anchor.front,-1)};
            else if(side=="right")directions={right};else if(side=="left")directions={ModelScale(right,-1)};
            else if(side=="any")directions={right,ModelScale(right,-1),anchor.front,ModelScale(anchor.front,-1)};else return fail(id+": invalid_related_side");
        }else if(relation)return fail(id+": functionalRelation_requires_related_asset");
        if(automatic && asset->second.uses.empty())return fail(id+": automatic_room requires asset useCorridors");
        for(const auto& use:asset->second.uses){
            ModelBounds a,b;for(const auto& p:model.parts){if(p.partId==use.from)a=AssetBounds(p);if(p.partId==use.to)b=AssetBounds(p);}
            if(ModelAt(a.min,use.axis)>ModelAt(b.min,use.axis))std::swap(a,b);
            float width=(ModelAt(b.min,use.axis)-ModelAt(a.max,use.axis))*scale;
            float required=2*(options.calibratedCapsuleRadius+options.calibratedSkinWidth);
            if(width+kEpsilon<required)return fail(id+": use_clearance_below_calibration:"+use.id+":measured="+std::to_string(width)+":required="+std::to_string(required));
        }
        if(result.parts.size()+model.parts.size()>kMaximumParts) return fail(id+": expanded map exceeds shared part budget");
        std::vector<AiConstructionResolvedPart> selected;std::vector<AiConstructionAssetUseResult> selectedUses;
        std::string rejection="no candidate";unsigned tested=0;
        struct Candidate {std::vector<AiConstructionResolvedPart> parts;std::vector<AiConstructionAssetUseResult> uses;float cost;};
        std::vector<Candidate> candidates;
        std::set<std::string> rejectedReasons;
        bool participates=related;
        for(const auto& later:instances->array)if(const auto* rel=later.Find("functionalRelation")){std::string a;if(GetString(*rel,"anchorInstanceId",a)&&a==id)participates=true;}
        // Reuse RoomComposition's bounded policy: four quarter turns and a 3x3
        // floor-relative grid. Native geometry now owns arbitrary asset bounds.
        for(int turn=(automatic||related)?0:int(turns);turn<=((automatic||related)?3:int(turns));++turn){
        const auto rotation=ModelRotation({0,turn*DirectX::XM_PIDIV2,0});
        std::vector<AiConstructionResolvedPart> members; ModelBounds bounds;
        for(const auto& source:model.parts) {
            auto p=source;p.partId=id+"."+source.partId;
            if(p.partId.size()>kMaximumStringLength || ids.count(p.partId)) return fail(id+": generated member identity collision/length");
            p.anchorPartId=supportId;p.relation="asset_surface_instance";
            p.position=ModelVector(ModelScale(ModelSub(source.position,model.origin),scale),rotation);
            p.rotationEulerRadians=ModelEuler(ModelRotation(source.rotationEulerRadians)*rotation);
            p.size=ModelScale(source.size,scale);
            if(!ModelSafe(p)) return fail(id+": scaled member exceeds native geometry limits");
            ModelPartBounds(bounds,p,{},DirectX::XMMatrixIdentity());members.push_back(p);
        }
        const float top=floor.position.y+floor.size.y*.5f;
        const float margin=options.calibratedCapsuleRadius+options.calibratedSkinWidth+.01f;
        const float rangeX=(floor.size.x-(bounds.max.x-bounds.min.x))*.5f-margin;
        const float rangeZ=(floor.size.z-(bounds.max.z-bounds.min.z))*.5f-margin;
        std::vector<float> xs=automatic?std::vector<float>{-rangeX,0,rangeX}:std::vector<float>{offset.x};
        std::vector<float> zs=automatic?std::vector<float>{-rangeZ,0,rangeZ}:std::vector<float>{offset.z};
        // Related furniture needs interior root candidates; perimeter/center
        // alone can reserve all usable space for the first group.
        if(automatic&&participates){xs={-rangeX,-rangeX*.5f,0,rangeX*.5f,rangeX};zs={-rangeZ,-rangeZ*.5f,0,rangeZ*.5f,rangeZ};}
        std::vector<XMFLOAT3> offsets;
        if(related){
            const auto front=ModelVector(asset->second.front,rotation);
            const float gap=std::max(1.0f,2*(options.calibratedCapsuleRadius+options.calibratedSkinWidth)+2*options.calibratedCameraRadius);
            for(const auto direction:directions){const auto wanted=facing=="toward_anchor"?ModelScale(direction,-1):anchor.front;
                if(front.x*wanted.x+front.z*wanted.z<.999f)continue;
                int axis=std::abs(direction.x)>.5f?0:2;float sign=ModelAt(direction,axis);
                XMFLOAT3 center{(anchor.bounds.min.x+anchor.bounds.max.x)*.5f,0,(anchor.bounds.min.z+anchor.bounds.max.z)*.5f};
                ModelSet(center,axis,(sign<0?ModelAt(anchor.bounds.min,axis):ModelAt(anchor.bounds.max,axis))+sign*(gap+(ModelAt(bounds.max,axis)-ModelAt(bounds.min,axis))*.5f));
                offsets.push_back({center.x-floor.position.x,float(axis),center.z-floor.position.z});
            }
        }else for(float x:xs)for(float z:zs)offsets.push_back({x,-1,z});
        for(auto off:offsets){float x=off.x,z=off.z;++tested;auto candidate=members;bool valid=true;
        bool accepted=false;
        struct RecordRejection {bool& accepted;std::string& reason;std::set<std::string>& reasons;~RecordRejection(){if(!accepted&&reasons.size()<12)reasons.insert(reason);}} record{accepted,rejection,rejectedReasons};
        const XMFLOAT3 shift{floor.position.x+x-(bounds.min.x+bounds.max.x)*.5f,
            top-bounds.min.y,floor.position.z+z-(bounds.min.z+bounds.max.z)*.5f};
        if(bounds.min.x+shift.x<floor.position.x-floor.size.x*.5f-kEpsilon || bounds.max.x+shift.x>floor.position.x+floor.size.x*.5f+kEpsilon ||
            bounds.min.z+shift.z<floor.position.z-floor.size.z*.5f-kEpsilon || bounds.max.z+shift.z>floor.position.z+floor.size.z*.5f+kEpsilon)
            {rejection="complete asset footprint exceeds supporting floor";continue;}
        for(auto& member:candidate) {
            member.position=Add(member.position,shift);
            if(!ModelSafe(member)) return fail(id+": world member exceeds native geometry limits");
            // Conservative AABB broad phase against existing scene obstacles.
            // Deliberate contact inside an asset is owned by its model checks.
            ModelBounds mb;ModelPartBounds(mb,member,{},DirectX::XMMatrixIdentity());
            for(const auto& other:result.parts) {
                if(!other.colliderRequested || other.partId==supportId)continue;
                ModelBounds ob;ModelPartBounds(ob,other,{},DirectX::XMMatrixIdentity());
                bool overlap=true;for(int a=0;a<3;++a)
                    overlap=overlap && ModelAt(mb.max,a)>ModelAt(ob.min,a)+kEpsilon && ModelAt(ob.max,a)>ModelAt(mb.min,a)+kEpsilon;
                if(overlap){valid=false;rejection="member "+member.partId+" overlaps scene collider "+other.partId;break;}
            }
            if(!valid)break;
        }
        if(!valid)continue;
        // Preserve access to every neighboring same-height floor, as in the
        // existing room composer. No hidden room ID or world-coordinate table.
        if(automatic||related){
            bool interfaceFound=false;auto fb=AssetBounds(floor);
            float laneRadius=std::max(.5f,options.calibratedCapsuleRadius+options.calibratedSkinWidth+options.calibratedCameraRadius);
            for(const auto& budget:result.spaceUsageBudgets)if(budget.supportPartId==supportId)
                laneRadius=std::max(laneRadius,budget.circulationWidth*.5f);
            for(size_t n=0;n<shellCount && valid;++n){const auto& q=result.parts[n];if(q.partId==supportId || q.traversalRole!="support")continue;
                auto qb=AssetBounds(q);if(std::abs(qb.max.y-top)>.01f)continue;
                for(int axis:{0,2})for(int sign:{-1,1}){int along=2-axis;
                    float edge=sign<0?ModelAt(fb.min,axis):ModelAt(fb.max,axis),near=sign<0?ModelAt(qb.max,axis):ModelAt(qb.min,axis);
                    float low=std::max(ModelAt(fb.min,along),ModelAt(qb.min,along)),high=std::min(ModelAt(fb.max,along),ModelAt(qb.max,along));
                    if(std::abs(edge-near)>options.calibratedMaximumWalkableGap+kEpsilon || high-low<2*margin)continue;
                    interfaceFound=true;XMFLOAT3 center{floor.position.x,top,floor.position.z},entry=center;ModelSet(entry,axis,edge);ModelSet(entry,along,(low+high)*.5f);auto bend=center;ModelSet(bend,along,ModelAt(entry,along));
                    for(const auto& segment:std::vector<std::pair<XMFLOAT3,XMFLOAT3>>{{center,bend},{bend,entry}}){ModelBounds lane;lane.min={std::min(segment.first.x,segment.second.x)-laneRadius,top+.01f,std::min(segment.first.z,segment.second.z)-laneRadius};lane.max={std::max(segment.first.x,segment.second.x)+laneRadius,top+options.calibratedCapsuleHeight,std::max(segment.first.z,segment.second.z)+laneRadius};
                        for(const auto& member:candidate)if(member.colliderRequested && AssetBoundsOverlap(lane,AssetBounds(member))){valid=false;rejection="reserved_room_access:"+q.partId;break;}
                    }
                }
            }
            if(!interfaceFound){valid=false;rejection="room_no_bound_access_interface";}
        }
        if(!valid)continue;
        std::vector<AiConstructionAssetUseResult> uses;
        if(!AssetResolveUse(asset->second.uses,id,turn,floor,candidate,result.parts,options,uses,rejection))continue;
        if(related){AiConstructionAssetUseResult shared;
            if(!AssetSharedAisle(anchor,anchorId,id,side,facing,ModelVector(asset->second.front,rotation),int(off.y),floor,candidate,result.parts,options,shared,rejection))continue;
            uses.push_back(shared);
        }
        // Reject a bad candidate now, not after selecting it and discarding
        // all alternatives. This also protects the anchor's existing use.
        auto complete=result.parts;complete.insert(complete.end(),candidate.begin(),candidate.end());
        for(const auto& previous:result.assetUseRoutes)if(previous.supportPartId==supportId)
            for(size_t n=1;n<previous.route.size();++n)if(!AssetRouteSegmentClear(previous.route[n-1],previous.route[n],floor,complete,options,rejection))valid=false;
        if(!valid)continue;
        float cost=0;for(const auto& use:uses)for(size_t n=1;n<use.route.size();++n)cost+=std::abs(use.route[n].x-use.route[n-1].x)+std::abs(use.route[n].z-use.route[n-1].z);
        candidates.push_back({std::move(candidate),std::move(uses),cost});accepted=true;
        }}
        if(candidates.empty()){std::string causes;for(const auto& r:rejectedReasons)causes+=" | "+r;return fail(id+": no_feasible_asset_placement; candidates="+std::to_string(tested)+"; reasons="+causes);}
        std::stable_sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b){return a.cost<b.cost;});
        const size_t choice=participates&&choices.count(id)?choices.at(id):0;
        if(participates)alternatives.push_back({id,candidates.size()});
        if(choice>=candidates.size())return fail(id+": no_feasible_asset_placement; stale_choice");
        selected=std::move(candidates[choice].parts);selectedUses=std::move(candidates[choice].uses);
        AssetPlaced actual;actual.support=supportId;
        // Derive front from the chosen model member's relative orientation.
        const auto chosenRotation=ModelRotation(model.parts.front().rotationEulerRadians);
        const auto selectedRotation=ModelRotation(selected.front().rotationEulerRadians);
        actual.front=ModelVector(asset->second.front,DirectX::XMMatrixTranspose(chosenRotation)*selectedRotation);
        for(const auto& member:selected){ModelPartBounds(actual.bounds,member,{},DirectX::XMMatrixIdentity());if(actual.firstSolid.empty()&&member.colliderRequested)actual.firstSolid=member.partId;}
        placed.emplace(id,actual);
        for(auto& member:selected){ids.insert(member.partId);result.parts.push_back(std::move(member));++result.relationValidationCount;}
        for(auto& use:selectedUses){use.testedCandidates=tested;result.assetUseRoutes.push_back(std::move(use));}
        usedAssets.insert(assetId);
    }
    if(usedAssets.size()!=assets.size())return fail("unused asset definitions are not allowed");
    // A later instance must not invalidate an earlier instance's use route.
    for(const auto& use:result.assetUseRoutes){
        const AiConstructionResolvedPart* floor=nullptr;for(const auto& p:result.parts)if(p.partId==use.supportPartId)floor=&p;
        if(!floor)return fail("asset_use_support_disappeared");
        for(size_t n=1;n<use.route.size();++n){std::string reason;
            if(!AssetRouteSegmentClear(use.route[n-1],use.route[n],*floor,result.parts,options,reason))return fail(use.instanceId+": final_use_route_invalidated:"+reason);
        }
    }
    return true;
}

bool ApplyModelAssetInstances(const JsonValue& root,AiConstructionPlanCompileResult& result,
    const AiConstructionPlanCompileOptions& options,std::string& error) {
    const auto shell=result;std::map<std::string,size_t> choices;
    // Bounded depth-first fallback only for explicitly related groups. Legacy
    // independent assets retain their stable greedy result. No relaxed gates.
    for(unsigned attempt=0;attempt<256;++attempt){
        result=shell;std::vector<std::pair<std::string,size_t>> alternatives;
        if(ApplyModelAssetInstancesAttempt(root,result,options,error,choices,alternatives))return true;
        if(error.find("no_feasible_asset_placement")==std::string::npos && error.find("final_use_route_invalidated")==std::string::npos)return false;
        bool advanced=false;
        for(auto i=alternatives.rbegin();i!=alternatives.rend();++i){
            auto& choice=choices[i->first];if(choice+1<i->second){++choice;advanced=true;break;}
            choices.erase(i->first);
        }
        if(!advanced)return false;
    }
    error="functional_layout_search_budget_exhausted; "+error;return false;
}
