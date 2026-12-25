// Publisher-owned, single-storey orthogonal building finish. Reuses resolved
// union boundaries and declared connections; never accepts world endpoints.
bool ApplyBuildingAssembly(const JsonValue& root, AiConstructionPlanCompileResult& out,
    const AiConstructionPlanCompileOptions& options, std::string& error) {
    const auto* spec=root.Find("buildingAssembly"); if(!spec) return true;
    auto fail=[&](const std::string& text){error=text;return false;};
    std::string programId; std::vector<std::string> portalIds, selectedSupports;
    float roofThickness=0, postWidth=0, clearHeight=0, clearWidth=0;
    if(!ModelKeys(*spec,{"boundaryProgramId","portalContractIds","supportPartIds","roofThickness","postWidth","clearHeight","clearWidth","portalPlacements"}) ||
        !GetString(*spec,"boundaryProgramId",programId) ||
        !GetStringArray(*spec,"portalContractIds",portalIds) ||
        !GetNumber(*spec,"roofThickness",roofThickness) || !GetNumber(*spec,"postWidth",postWidth) ||
        !GetNumber(*spec,"clearHeight",clearHeight) || !GetNumber(*spec,"clearWidth",clearWidth) || roofThickness<.12f || roofThickness>.6f ||
        postWidth<.12f || postWidth>.5f || clearHeight<options.calibratedCapsuleHeight+2*options.calibratedCameraRadius ||
        !std::isfinite(options.calibratedCapsuleRadius) || options.calibratedCapsuleRadius<=0 ||
        !std::isfinite(options.calibratedCapsuleHeight) || options.calibratedCapsuleHeight<2*options.calibratedCapsuleRadius ||
        !std::isfinite(options.calibratedSkinWidth) || options.calibratedSkinWidth<=0 ||
        !std::isfinite(options.calibratedCameraRadius) || options.calibratedCameraRadius<0 ||
        out.planKind!="level_blockout" || out.boundaryMode!="closed" || !out.topologyPreflightSatisfied)
        return fail("building requires a closed level, explicit portals and calibrated dimensions");
    const bool timber=out.themeId=="theme.timber_settlement.v0.1";
    if(!timber && out.themeId!="theme.masonry_fortified.v0.1") return fail("building theme is not published");
    // Optional author-selected locations on the *resolved shared edge*, never
    // caller world endpoints. Old plans retain their centered portal behavior.
    std::map<std::string,std::pair<float,float>> placements;
    if(const auto* entries=spec->Find("portalPlacements")){
        if(entries->type!=JsonValue::Type::Array || entries->array.size()!=portalIds.size())
            return fail("portalPlacements must cover every declared portal exactly once");
        for(const auto& entry:entries->array){
            std::string id;float ratio=0,width=0;
            if(!ModelKeys(entry,{"contractId","positionRatio","clearWidth"}) ||
                !GetString(entry,"contractId",id) || !GetNumber(entry,"positionRatio",ratio) || !GetNumber(entry,"clearWidth",width) ||
                !std::isfinite(ratio) || ratio<0 || ratio>1 || !std::isfinite(width) || width<=0 ||
                std::find(portalIds.begin(),portalIds.end(),id)==portalIds.end() || !placements.emplace(id,std::make_pair(ratio,width)).second)
                return fail("portalPlacement requires a unique declared contract, bounded ratio and clear width");
        }
    }
    const DirectX::XMFLOAT4 wallColor=timber?DirectX::XMFLOAT4{.72f,.66f,.52f,1}:DirectX::XMFLOAT4{.42f,.45f,.48f,1};
    const DirectX::XMFLOAT4 trimColor=timber?DirectX::XMFLOAT4{.20f,.10f,.05f,1}:DirectX::XMFLOAT4{.22f,.24f,.27f,1};
    const DirectX::XMFLOAT4 roofColor=timber?DirectX::XMFLOAT4{.58f,.12f,.10f,1}:DirectX::XMFLOAT4{.22f,.24f,.27f,1};
    const AiConstructionTopologyContractResult* boundary=nullptr;
    unsigned boundaryCount=0;
    for(const auto& t:out.topologyContracts) if(t.relation=="closed_boundary_from_walkable_union") {++boundaryCount;if(t.contractId==programId)boundary=&t;}
    if(boundaryCount!=1 || !boundary || !boundary->satisfied || !boundary->boundaryLoopClosed || boundary->portalOpeningCount || boundary->boundarySegments.empty())
        return fail("building v1 requires one complete closed boundary without external openings");
    std::map<std::string,AiConstructionResolvedPart> original;
    for(const auto& p:out.parts) original.emplace(p.partId,p);
    std::set<std::string> floors,ids;for(const auto& p:out.parts)ids.insert(p.partId);
    const bool scoped=spec->Find("supportPartIds")!=nullptr;
    if(scoped){
        if(!GetStringArray(*spec,"supportPartIds",selectedSupports) || selectedSupports.empty())
            return fail("building supportPartIds must name a nonempty unique support subset");
        for(const auto& id:selectedSupports){
            const auto it=original.find(id);
            if(!floors.insert(id).second || it==original.end() || it->second.traversalRole!="support" ||
                std::find(boundary->partIds.begin(),boundary->partIds.end(),id)==boundary->partIds.end())
                return fail("building supportPartIds must name a nonempty unique support subset");
        }
    }else for(const auto& p:original)if(p.second.traversalRole=="support")floors.insert(p.first);
    // A regional shell is the relevant outer envelope plus the explicitly
    // framed indoor/outdoor interfaces. Never leave an unframed escape edge.
    for(const auto& c:out.spatialContracts)if(c.relation=="walkable_connected" && c.satisfied){
        const bool from=floors.count(c.fromPartId)!=0,to=floors.count(c.toPartId)!=0;
        if(from!=to && std::find(portalIds.begin(),portalIds.end(),c.contractId)==portalIds.end())
            return fail("every indoor outdoor connection requires an explicit building entrance");
    }
    std::set<std::string> reached;
    if(!floors.empty())reached.insert(*floors.begin());
    for(size_t n=0;n<floors.size();++n)for(const auto& c:out.spatialContracts)
        if(c.relation=="walkable_connected" && c.satisfied && floors.count(c.fromPartId) && floors.count(c.toPartId)){
            if(reached.count(c.fromPartId))reached.insert(c.toPartId);
            if(reached.count(c.toPartId))reached.insert(c.fromPartId);
        }
    if(reached.size()!=floors.size())return fail("building region must be internally connected, not joined through outdoors");
    float floorTop=0, wallTop=0; bool first=true;
    for(const auto& s:boundary->boundarySegments){
        if(!floors.count(s.supportPartId))continue;
        const auto it=original.find(s.wallPartId),floor=original.find(s.supportPartId);
        if(it==original.end() || floor==original.end())return fail("boundary identity missing");
        const auto& w=it->second;const float top=w.position.y+w.size.y*.5f;
        if(first){floorTop=s.floorTop;wallTop=top;first=false;}
        if(std::abs(s.floorTop-floorTop)>kEpsilon || std::abs(top-wallTop)>kEpsilon || !RotationIsZero(floor->second.rotationEulerRadians))
            return fail("building v1 requires level floors and one eave height");
    }
    // Interior surfaces may have no exposed edge. Include the complete support
    // set, not merely floors incident on the exterior ring.
    if(first)return fail("building region needs a resolved exterior wall height");
    for(const auto& id:floors) {const auto& p=original.at(id);
        if(!RotationIsZero(p.rotationEulerRadians) || std::abs(p.position.y+p.size.y*.5f-floorTop)>kEpsilon)
            return fail("all building supports must share the same floor plane");
    }
    if(wallTop-floorTop<clearHeight+postWidth || wallTop-floorTop>12) return fail("portal headroom exceeds building wall height");
    auto add=[&](std::string id,std::string anchor,std::string relation,XMFLOAT3 position,XMFLOAT3 size,
        DirectX::XMFLOAT4 color,bool solid,const char* role){
        if(id.size()>kMaximumStringLength || !ids.insert(id).second || out.parts.size()>=kMaximumParts || !PositiveSize(size) ||
            !InRange(position,kMaximumCoordinate))return false;
        AiConstructionResolvedPart p;p.partId=std::move(id);p.anchorPartId=std::move(anchor);p.relation=std::move(relation);
        p.position=position;p.size=size;p.color=color;p.colorRole=role;p.semanticRole=p.relation;p.primitiveKind="cube";
        p.collisionPolicy=solid?"solid":"visual_only";p.traversalRole=solid?"obstacle":"none";p.colliderRequested=solid;p.relationSatisfied=true;
        out.parts.push_back(std::move(p));++out.relationValidationCount;return true;
    };
    for(auto& p:out.parts) if(p.relation=="synthesize_closed_boundary_from_walkable_union" && floors.count(p.anchorPartId))p.color=wallColor;
    for(const auto& id:floors){const auto& f=original.at(id);
        if(!add(programId+".roof."+id,id,"building_roof_from_support",{f.position.x,wallTop+roofThickness*.5f,f.position.z},
            {f.size.x,roofThickness,f.size.z},roofColor,true,"overhead_roof"))return fail("building roof identity or resource bound exceeded");
    }
    for(size_t i=0;i<boundary->boundarySegments.size();++i){const auto& s=boundary->boundarySegments[i];const auto& w=original.at(s.wallPartId);
        // Scoped site assembly is structure-only: no cosmetic eaves/corners.
        if(scoped || !floors.count(s.supportPartId))continue;
        XMFLOAT3 size=w.size;size.y=roofThickness;size.x+=kBuildingTrimHorizontalExtent;size.z+=kBuildingTrimHorizontalExtent;
        if(!add(programId+".eave."+std::to_string(i),w.partId,"building_eave_from_boundary",{w.position.x,wallTop+roofThickness*.5f,w.position.z},size,trimColor,false,"prop_wood"))return fail("building eave resource bound exceeded");
        const auto& previous=boundary->boundarySegments[(i+boundary->boundarySegments.size()-1)%boundary->boundarySegments.size()];
        if(std::abs(previous.end.x-s.start.x)>kEpsilon || std::abs(previous.end.z-s.start.z)>kEpsilon)return fail("building boundary ordering invalid");
        if(floors.count(previous.supportPartId) && std::abs(ModelDot(previous.insideNormal,s.insideNormal))<.5f){
            const float thickness=std::min(w.size.x,w.size.z);
            const XMFLOAT3 position={s.start.x-(previous.insideNormal.x+s.insideNormal.x)*thickness*.5f,
                (wallTop+floorTop)*.5f,s.start.z-(previous.insideNormal.z+s.insideNormal.z)*thickness*.5f};
            if(!add(programId+".corner."+std::to_string(i),w.partId,"building_corner_from_boundary",position,
                {thickness+kBuildingTrimHorizontalExtent,wallTop-floorTop,thickness+kBuildingTrimHorizontalExtent},trimColor,false,"prop_wood"))return fail("building corner resource bound exceeded");
        }
    }
    std::set<std::string> usedPortals;
    for(const auto& id:portalIds){
        const AiConstructionSpatialContractResult* link=nullptr;
        for(const auto& c:out.spatialContracts)if(c.contractId==id && c.relation=="walkable_connected" && c.satisfied)link=&c;
        if(!link || !usedPortals.insert(id).second || (!floors.count(link->fromPartId) && !floors.count(link->toPartId)))
            return fail("portal must bind a unique verified floor connection");
        const bool exterior=floors.count(link->fromPartId)!=floors.count(link->toPartId);
        const auto& a=original.at(floors.count(link->fromPartId)?link->fromPartId:link->toPartId);
        const auto& b=original.at(a.partId==link->fromPartId?link->toPartId:link->fromPartId);
        const char* portalRelation=exterior?"building_entrance_from_connection":"building_portal_from_connection";
        if(std::abs(b.position.y+b.size.y*.5f-floorTop)>kEpsilon || !RotationIsZero(b.rotationEulerRadians))
            return fail("building entrance requires coplanar support; stairs need a separate transition");
        const auto probe=BuildTopologyConnectionProbe(a,b);
        const bool alongX=std::abs(probe.fromProbe.x-probe.toProbe.x)>std::abs(probe.fromProbe.z-probe.toProbe.z);
        const int tangent=alongX?2:0,normal=alongX?0:2;
        const float low=std::max(ModelAt(a.position,tangent)-ModelAt(a.size,tangent)*.5f,ModelAt(b.position,tangent)-ModelAt(b.size,tangent)*.5f);
        const float high=std::min(ModelAt(a.position,tangent)+ModelAt(a.size,tangent)*.5f,ModelAt(b.position,tangent)+ModelAt(b.size,tangent)*.5f);
        const auto selected=placements.find(id);
        const float portalClear=selected==placements.end()?clearWidth:selected->second.second;
        const float width=portalClear+2*postWidth,required=2*(options.calibratedCapsuleRadius+options.calibratedSkinWidth)+2*options.calibratedCameraRadius;
        // A gap cannot be bridged by a decorative portal or its sill.
        if(link->measuredHorizontalGap>kEpsilon || portalClear<required || width>high-low+kEpsilon)return fail("portal lacks contiguous support or calibrated clear width");
        const float mid=selected==placements.end()?(low+high)*.5f:low+(high-low)*selected->second.first;
        const float openingLow=mid-width*.5f,openingHigh=mid+width*.5f;
        if(openingLow<low-kEpsilon || openingHigh>high+kEpsilon)return fail("selected portal exceeds shared edge; do not silently recenter");
        // Downstream physical probes must traverse the chosen opening, not the
        // old seam midpoint that may now correctly contain a solid partition.
        if(selected!=placements.end())for(auto& topology:out.topologyContracts)for(auto& connection:topology.connections){
            if((connection.fromPartId==a.partId && connection.toPartId==b.partId) ||
               (connection.fromPartId==b.partId && connection.toPartId==a.partId)){
                ModelSet(connection.fromProbe,tangent,mid);ModelSet(connection.seamProbe,tangent,mid);ModelSet(connection.toProbe,tangent,mid);
            }
        }
        const float toward=ModelAt(a.position,normal)<ModelAt(b.position,normal)?-1.f:1.f;
        XMFLOAT3 pos=probe.seamProbe;ModelSet(pos,normal,ModelAt(pos,normal)+toward*postWidth*.5f);
        pos.y=floorTop+(clearHeight+postWidth)*.5f;
        for(int side=0;side<2;++side){XMFLOAT3 post=pos;ModelSet(post,tangent,side?openingHigh-postWidth*.5f:openingLow+postWidth*.5f);
            if(!add(programId+".portal."+id+(side?".right":".left"),a.partId,portalRelation,post,
                {postWidth,clearHeight+postWidth,postWidth},trimColor,true,"portal_threshold"))return fail("building portal resource bound exceeded");
            const float shoulder=side?high-openingHigh:openingLow-low;
            if(shoulder>kEpsilon){XMFLOAT3 panel=pos;panel.y=(floorTop+wallTop)*.5f;
                ModelSet(panel,tangent,side?(high+openingHigh)*.5f:(low+openingLow)*.5f);
                XMFLOAT3 panelSize={postWidth,wallTop-floorTop,postWidth};ModelSet(panelSize,tangent,shoulder);
                if(!add(programId+".portal."+id+(side?".panel-right":".panel-left"),a.partId,"building_partition_from_connection",panel,panelSize,wallColor,true,"structural_wall"))return fail("partition bound exceeded");
            }}
        pos.y=floorTop+clearHeight+postWidth*.5f;ModelSet(pos,tangent,mid);
        XMFLOAT3 beam={postWidth,postWidth,postWidth};ModelSet(beam,tangent,width-2*postWidth);
        if(!add(programId+".portal."+id+".header",a.partId,portalRelation,pos,beam,trimColor,true,"portal_threshold"))return fail("building portal header resource bound exceeded");
        const float upper=wallTop-floorTop-clearHeight-postWidth;
        if(upper>kEpsilon){pos.y=wallTop-upper*.5f;beam.y=upper;ModelSet(beam,tangent,width);
            if(!add(programId+".portal."+id+".upper",a.partId,"building_partition_from_connection",pos,beam,wallColor,true,"structural_wall"))return fail("partition upper bound exceeded");}
    }
    return true;
}
