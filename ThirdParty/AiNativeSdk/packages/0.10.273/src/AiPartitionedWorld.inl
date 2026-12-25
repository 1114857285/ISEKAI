// Explicit CPU-only partitioned world composition. Legacy 128-part schemas
// never reach this path and no compiler result grants Runtime authority.
struct AiPartitionedWorldSelection {
    std::string id;
    std::vector<std::string> ownerRoomIds;
};

std::string PartitionedVerticalEvidence(const AiVerticalStructureResult& structure) {
    std::ostringstream out; out.precision(9);
    out << "{\"schema\":\"ai.native.vertical_structure_evidence.v1\",\"status\":\"construction_only\","
        << "\"actorPlaytestAuthorized\":false,\"wholeMapVerified\":false,\"bindings\":[";
    for(size_t i=0;i<structure.parts.size();++i) {
        const auto& p=structure.parts[i];if(i)out<<',';
        out<<"{\"partId\":\""<<p.geometry.partId<<"\",\"levelId\":\""<<p.levelId
            <<"\",\"roomId\":\""<<p.roomId<<"\",\"sourceId\":\""<<p.sourceId<<"\"}";
    }
    out<<"],\"openings\":[";
    for(size_t i=0;i<structure.openings.size();++i) {
        const auto& p=structure.openings[i];if(i)out<<',';
        out<<"{\"connectionId\":\""<<p.connectionId<<"\",\"roomId\":\""<<p.roomId<<"\",\"levelId\":\""<<p.levelId
            <<"\",\"center\":["<<p.center.x<<','<<p.center.y<<','<<p.center.z<<"],\"size\":["<<p.size.x<<','<<p.size.y<<','<<p.size.z
            <<"],\"stepCount\":"<<p.stepCount<<",\"riser\":"<<p.riser<<",\"tread\":"<<p.tread<<'}';
    }
    out<<"],\"terrainPortals\":[";
    for(size_t i=0;i<structure.terrainPortals.size();++i) {
        const auto& p=structure.terrainPortals[i];if(i)out<<',';
        out<<"{\"portalId\":\""<<p.portalId<<"\",\"kind\":\"terrain_threshold\",\"roomId\":\""<<p.roomId
            <<"\",\"levelId\":\""<<p.levelId<<"\",\"terrainSourceSha256\":\""<<p.terrainSourceSha256
            <<"\",\"roadId\":\""<<p.roadId<<"\",\"padId\":\""<<p.padId<<"\",\"center\":["<<p.center.x<<','<<p.center.y<<','<<p.center.z
            <<"],\"outwardNormal\":["<<p.outwardNormal.x<<','<<p.outwardNormal.y<<','<<p.outwardNormal.z<<"],\"width\":"<<p.width<<",\"floorSupportPartIds\":[";
        for(size_t j=0;j<p.floorSupportPartIds.size();++j){if(j)out<<',';out<<'"'<<p.floorSupportPartIds[j]<<'"';}
        out<<"],\"runtimeVerified\":false,\"actorPlaytestAuthorized\":false}";
    }
    out<<"]}";return out.str();
}

std::string PartitionedWorldEvidence(const std::vector<AiPartitionedWorldSelection>& partitions,
    const std::vector<size_t>& counts,size_t total,size_t appends,bool ownedOnly=false) {
    std::ostringstream out;
    out<<"{\"schema\":\"ai.native.partitioned_world_evidence.v1\",\"capacityProfile\":\"partitioned_world_v1\","
        <<"\"scope\":\""<<(ownedOnly?"owned_partition_compile":"whole_partitioned_world_compile")
        <<"\",\"sharedPartLimit\":128,\"worldPartLimit\":255,\"maximumPartitionParts\":128,\"maximumGeometryParts\":255,"
        <<"\"terrainSeparatelyOwned\":true,\"totalParts\":"<<total<<",\"geometryPartCount\":"<<total
        <<",\"appendPartCount\":"<<appends<<",\"actorPlaytestAuthorized\":false,\"wholeMapVerified\":false,\"partitions\":[";
    for(size_t i=0;i<partitions.size();++i){if(i)out<<',';out<<"{\"id\":\""<<partitions[i].id<<"\",\"ownerRoomIds\":[";
        for(size_t j=0;j<partitions[i].ownerRoomIds.size();++j){if(j)out<<',';out<<'"'<<partitions[i].ownerRoomIds[j]<<'"';}
        out<<"],\"partCount\":"<<counts[i]<<'}';}
    out<<"]}";return out.str();
}

AiConstructionPlanCompileResult CompilePartitionedWorld(const JsonValue& root,
    const AiConstructionPlanCompileOptions& options,const std::string& selectedPartition={}) {
    using VerticalStructure::Need;
    if(!options.allowUnverifiedPartitionedWorldDraft)
        return Reject("partitioned_world_host_binding_required","This adapter has not bound the explicit partitioned-world contract.");
    if(!options.allowUnverifiedVerticalStructureDraft)
        return Reject("vertical_structure_host_binding_required","Partitioned worlds require native vertical construction.");
    try {
        Need(ModelKeys(root,{"schema","capacityProfile","planId","themeId","verticalStructure","partitions","parts","worldTopologyContract"}),"partitioned_world_field_unsupported");
        AiConstructionWorldTopologyReference topologyReference;std::string topologyError;
        if(!ReadWorldTopologyReference(root,topologyReference,topologyError))
            return Reject(topologyError,"World topology reference rejected before any scene placement.");
        std::string schema,profile,theme="semantic-greybox-v1";
        Need(GetString(root,"schema",schema)&&schema=="ai.native.partitioned_world_plan.v1"&&
            GetString(root,"capacityProfile",profile)&&profile=="partitioned_world_v1","partitioned_world_schema_invalid");
        const auto planId=VerticalStructure::Text(root,"planId");
        Need(GetString(root,"themeId",theme,false),"partitioned_world_theme_invalid");
        const auto* program=root.Find("verticalStructure");const auto* additions=root.Find("parts");
        Need(program&&program->type==JsonValue::Type::Object&&additions&&additions->type==JsonValue::Type::Array&&
            additions->array.size()<=kAiPartitionedWorldMaximumGeometryParts,"partitioned_world_header_invalid");
        std::set<std::string> roomIds,partitionIds;std::map<std::string,std::string> owners;
        std::vector<VerticalStructure::Room> sourceRooms;
        for(const auto& r:VerticalStructure::Array(*program,"rooms",24)) {
            VerticalStructure::Room room{VerticalStructure::Text(r,"id"),VerticalStructure::Text(r,"levelId"),{}};
            Need(roomIds.insert(room.id).second,"partitioned_world_room_duplicate");
            for(const auto& p:VerticalStructure::Array(r,"outline",64))room.outline.push_back(VerticalStructure::Point(p));
            VerticalStructure::ValidateOutline(room);sourceRooms.push_back(std::move(room));
        }
        std::vector<AiPartitionedWorldSelection> partitions;
        for(const auto& value:VerticalStructure::Array(root,"partitions",24)) {
            Need(ModelKeys(value,{"id","ownerRoomIds"}),"partitioned_world_partition_field_unsupported");
            AiPartitionedWorldSelection p;p.id=VerticalStructure::Text(value,"id");
            Need(partitionIds.insert(p.id).second,"partitioned_world_partition_duplicate");
            for(const auto& r:VerticalStructure::Array(value,"ownerRoomIds",24)) {
                Need(r.type==JsonValue::Type::String&&roomIds.count(r.string),"partitioned_world_owner_room_unknown");
                Need(owners.emplace(r.string,p.id).second,"partitioned_world_room_ownership_duplicate");p.ownerRoomIds.push_back(r.string);
            }
            Need(!p.ownerRoomIds.empty(),"partitioned_world_partition_empty");partitions.push_back(std::move(p));
        }
        Need(!partitions.empty()&&!roomIds.empty()&&owners.size()==roomIds.size(),"partitioned_world_room_ownership_incomplete");
        const auto sameOwner=[&](const JsonValue& a,const char* ak,const JsonValue& b,const char* bk,const char* error){
            const auto x=VerticalStructure::Text(a,ak),y=VerticalStructure::Text(b,bk);
            Need(owners.count(x)&&owners.count(y),"partitioned_world_interface_room_unknown");Need(owners.at(x)==owners.at(y),error);
        };
        for(const auto& d:VerticalStructure::Array(*program,"doors",48))
            sameOwner(d,"roomId",d,"otherRoomId","partitioned_world_door_cross_partition");
        for(const auto& s:VerticalStructure::Array(*program,"stairs",16)) {
            const auto* from=s.Find("from");const auto* to=s.Find("to");Need(from&&to,"vertical_stair_ports_missing");
            sameOwner(*from,"roomId",*to,"roomId","partitioned_world_stair_cross_partition");
        }
        for(size_t i=0;i<sourceRooms.size();++i)for(size_t j=i+1;j<sourceRooms.size();++j)
            Need(owners.at(sourceRooms[i].id)==owners.at(sourceRooms[j].id)||
                !VerticalStructure::SharesBoundary(sourceRooms[i],sourceRooms[j]),"partitioned_world_shared_wall_cross_partition");
        if(!selectedPartition.empty())Need(partitionIds.count(selectedPartition),"partitioned_world_partition_unknown");
        // Same relation grammar as composed structures, with no seed, baked
        // position, structural replacement, or implicit collider downgrade.
        for(const auto& p:additions->array) {
            Need(ModelKeys(p,{"partId","anchorPartId","relation","semanticRole","colorRole","primitiveKind","size","collisionPolicy","traversalRole","offset","rotationEulerRadians","gap","mesh","architecturalFinish"}),"partitioned_world_append_field_unsupported");
            std::string relation,role,traversal,collision,primitive;
            Need(GetString(p,"primitiveKind",primitive)&&primitive=="static_mesh","partitioned_world_append_mesh_required");
            Need(GetString(p,"relation",relation)&&(relation=="offset_from"||relation=="support_on_top"||relation=="attach_below"||relation=="attach_positive_x"||relation=="attach_negative_x"||relation=="attach_positive_z"||relation=="attach_negative_z"),"partitioned_world_append_relation_unsupported");
            Need(GetString(p,"semanticRole",role)&&GetString(p,"traversalRole",traversal)&&GetString(p,"collisionPolicy",collision)&&
                (role=="furnishing_obstacle"?(traversal=="obstacle"&&collision=="solid"):
                ((role=="mounted_decoration"||role=="architectural_finish"||role=="environment_decoration"||role=="structural_visual")&&traversal=="none"&&collision=="visual_only"))&&
                (role!="architectural_finish"||p.Find("architecturalFinish"))&&
                (role!="structural_visual"||relation=="offset_from"),"partitioned_world_append_role_invalid");
        }
        AiVerticalStructureResult combined;std::vector<size_t> counts;std::vector<AiPartitionedWorldSelection> compiled;
        for(const auto& partition:partitions) {
            if(!selectedPartition.empty()&&partition.id!=selectedPartition)continue;
            AiVerticalStructureOwnership selection{partition.ownerRoomIds,partition.id};
            const auto native=CompileVerticalStructure(*program,options,options.calibratedMaximumWalkableSlopeDegrees,&selection);
            Need(native.valid&&!native.parts.empty()&&native.parts.size()<=kMaximumParts,"partitioned_world_partition_compile_failed");
            Need(combined.parts.size()+native.parts.size()<=kAiPartitionedWorldMaximumGeometryParts,"partitioned_world_geometry_budget_exceeded");
            counts.push_back(native.parts.size());compiled.push_back(partition);
            combined.parts.insert(combined.parts.end(),native.parts.begin(),native.parts.end());
            combined.openings.insert(combined.openings.end(),native.openings.begin(),native.openings.end());
            combined.terrainPortals.insert(combined.terrainPortals.end(),native.terrainPortals.begin(),native.terrainPortals.end());
        }
        combined.valid=true;auto base=VerticalConstructionDraft(*program,combined);
        base.worldTopologyContract=topologyReference;
        base.planId=planId;base.verticalStructureEvidenceJson=PartitionedVerticalEvidence(combined);
        base.partitionedWorldEvidenceJson=PartitionedWorldEvidence(compiled,counts,base.parts.size(),0,!selectedPartition.empty());
        if(!selectedPartition.empty())return base;
        Need(base.parts.size()+additions->array.size()<=kAiPartitionedWorldMaximumGeometryParts,"partitioned_world_geometry_budget_exceeded");
        AiConstructionNativeFinishSources sources;std::vector<std::pair<float,std::string>> levels;
        for(const auto& l:VerticalStructure::Array(*program,"levels",8)){std::string id;float y=0;GetString(l,"id",id);GetNumber(l,"elevationMeters",y);levels.emplace_back(y,id);}
        std::sort(levels.begin(),levels.end());
        for(const auto& p:combined.parts){unsigned ordinal=0;while(ordinal<levels.size()&&levels[ordinal].second!=p.levelId)++ordinal;
            sources.emplace(p.geometry.partId,AiConstructionNativeFinishSource{p.geometry.semanticRole,p.roomId,p.levelId,ordinal});}
        const auto text=[](const std::string& s){JsonValue v;v.type=JsonValue::Type::String;v.string=s;return v;};
        JsonValue appendRoot;appendRoot.type=JsonValue::Type::Object;
        appendRoot.object={{"planId",text(planId)},{"planKind",text("level_blockout")},{"themeId",text(theme)},
            {"boundaryMode",text("open")},{"origin",*program->Find("origin")},{"parts",*additions}};
        auto result=CompileConstructionRoot(appendRoot,options,&base,&sources,kAiPartitionedWorldMaximumGeometryParts);
        if(result.valid)result.partitionedWorldEvidenceJson=PartitionedWorldEvidence(compiled,counts,result.parts.size(),additions->array.size());
        return result;
    }catch(const std::runtime_error& e){return Reject(e.what(),"Partitioned world rejected before any scene placement.");}
}
