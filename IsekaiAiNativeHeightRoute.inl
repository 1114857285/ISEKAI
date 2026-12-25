// Engine callbacks only. Graph/probe/admission and steering semantics belong to SDK.
static AiNativeHeightRoute::Graph gAiNativeHeightGraph;
static AiNativeHeightRoute::Route gAiNativeHeightPath;
static bool gAiNativeHeightLoaded=false;
static uint64_t gAiNativeHeightSupportOwner=0;
static AiNativeHeightRoute::SupportResolution gAiNativeHeightSupportResolution;
static PhysicsRaycastHit gAiNativeHeightCentreHit;
static int gAiNativeHeightNeighbourhoodCount=0;
static AiNativeHeightRoute::SupportResolution gAiNativeHeightLastNeighbourhood;
static uint64_t AiNativeHeightSupportAt(const DirectX::XMFLOAT3& position,const EcsGroundingComponent& g){
 bool centre=true;
 const auto query=[&](AiNativeHeightRoute::Vec point){
  PhysicsRaycastRequest q={};q.origin={point.x,point.y+g.skinWidth*2,point.z};q.direction={0,-1,0};q.maxDistance=g.stepHeight+g.skinWidth*4;
  q.filter.includeTriggers=false;q.filter.includeCharacters=false;q.filter.ignoreOwnerKey=gGameplayPlayerEntity.id;
  const auto h=gPhysicsWorld.Raycast(q);if(centre){gAiNativeHeightCentreHit=h;centre=false;}
  return AiNativeHeightRoute::Hit{h.hit,false,h.role==PhysicsColliderRole::Ground?h.ownerKey:0,{h.position.x,h.position.y,h.position.z},{h.normal.x,h.normal.y,h.normal.z}};
 };
 const bool terrainBound=gAiNativeHeightGraph.ready&&std::any_of(gAiNativeHeightGraph.parts.begin(),gAiNativeHeightGraph.parts.end(),[](const auto& p){return p.terrain&&p.owner==kTerrainPhysicsOwnerKey;});
 const uint64_t terrainOwner=gAiNativeOutdoorWorldTerrain.Ready()&&terrainBound?kTerrainPhysicsOwnerKey:0;
 const float minimumNormal=std::cos(PhysicsCharacterDesc{}.maxSlopeAngleDeg*.017453292519943295f);
 gAiNativeHeightSupportResolution=AiNativeHeightRoute::ResolveSupport({position.x,position.y,position.z},g.grounded,g.skinWidth,terrainOwner,minimumNormal,query);
 if(gAiNativeHeightSupportResolution.offcenter){++gAiNativeHeightNeighbourhoodCount;gAiNativeHeightLastNeighbourhood=gAiNativeHeightSupportResolution;}
 return gAiNativeHeightSupportResolution.owner;
}
static void WriteAiNativeHeightSupportResolution(std::ostream& out,const AiNativeHeightRoute::SupportResolution& r){
 const auto hit=[&](const auto& h){out<<"{\"hit\":"<<(h.hit?"true":"false")<<",\"owner\":"<<h.owner<<",\"position\":["<<h.position.x<<','<<h.position.y<<','<<h.position.z<<"],\"normal\":["<<h.normal.x<<','<<h.normal.y<<','<<h.normal.z<<"]}";};
 out<<"{\"reason\":\""<<r.reason<<"\",\"queries\":"<<r.queries<<",\"offcenter\":"<<(r.offcenter?"true":"false")<<",\"offsetMeters\":"<<r.offsetMeters<<",\"centre\":";hit(r.centre);out<<",\"neighbours\":[";
 for(size_t i=0;i<r.neighbours.size()&&r.queries>1;++i){if(i)out<<',';hit(r.neighbours[i]);}out<<"]}";
}
static bool AiNativeHeightConfigured(){return !GetEnvironmentPath(L"DX12_AI_NATIVE_HEIGHT_GRAPH").empty();}
static bool BindAiNativeHeightParts(std::vector<AiNativeHeightRoute::Part>& parts){
 std::vector<EcsEntity> entities=gGameWorld.QueryRenderableEntities();size_t count=0;
 const bool colliderSet=!parts.empty()&&parts.front().colliderSetBinding;
 const size_t terrainCount=std::count_if(parts.begin(),parts.end(),[](const auto& p){return p.terrain;});
 if(terrainCount>1)return false;
 for(auto entity:entities){const auto* name=gGameWorld.GetName(entity);const auto* c=gGameWorld.GetCollider(entity);
  if(name&&name->name.find("Editor.AiNative.")==0&&(!colliderSet||(c&&c->enabled&&!c->isTrigger)))++count;}
 if(count+terrainCount!=parts.size())return false;
 const auto closeValue=[](float a,float b){return std::abs(a-b)<=.002f;};
 for(auto& part:parts){int found=0;
  if(part.colliderSetBinding!=colliderSet)return false;
  if(part.terrain){
   if(!part.ground||!gAiNativeOutdoorWorldTerrain.Ready()||!gPhysicsWorld.GetStats().realBackend||
    part.id!="Terrain."+AiVfxWideToUtf8ForJson(GetEnvironmentPath(L"DX12_AI_NATIVE_OUTDOOR_TERRAIN_ID")))return false;
   const auto& source=gAiNativeOutdoorWorldTerrain.Source().source;
   const auto minmax=std::minmax_element(source.heights.begin(),source.heights.end());
   if(minmax.first==source.heights.end())return false;
   const float spanX=(source.width-1)*source.spacing,spanZ=(source.height-1)*source.spacing;
   const float minY=*minmax.first,maxY=*minmax.second;
   if(!closeValue(part.position.x,0)||!closeValue(part.position.y,(minY+maxY)*.5f)||!closeValue(part.position.z,0)||
    !closeValue(part.size.x,spanX)||!closeValue(part.size.y,(std::max)(maxY-minY,.0001f))||!closeValue(part.size.z,spanZ))return false;
   if(part.owner&&part.owner!=kTerrainPhysicsOwnerKey)return false;part.owner=kTerrainPhysicsOwnerKey;continue;
  }
  for(auto entity:entities){const auto* name=gGameWorld.GetName(entity);if(!name||name->name!="Editor.AiNative."+part.id)continue;++found;
   const auto* t=gGameWorld.GetTransform(entity);const auto* c=gGameWorld.GetCollider(entity);
   if(!t||!c||!c->enabled||c->isTrigger||c->shape!=EcsColliderShape::Box||
    c->role!=(part.ground?PhysicsColliderRole::Ground:PhysicsColliderRole::Wall))return false;
   if(!closeValue(t->position.x,part.position.x)||!closeValue(t->position.y,part.position.y)||!closeValue(t->position.z,part.position.z)||
    !closeValue(t->rotationEulerRadians.x,0)||!closeValue(t->rotationEulerRadians.y,part.yawRadians)||!closeValue(t->rotationEulerRadians.z,0)||
    !closeValue(c->center.x,0)||!closeValue(c->center.y,0)||!closeValue(c->center.z,0))return false;
   if(colliderSet){
    // Static meshes use scale=1 and model-sized colliders; primitives use
    // unit-box colliders and size in Transform. Bind the same actual OBB.
    if(!closeValue(2*c->halfExtents.x*std::abs(t->scale.x),part.size.x)||
     !closeValue(2*c->halfExtents.y*std::abs(t->scale.y),part.size.y)||
     !closeValue(2*c->halfExtents.z*std::abs(t->scale.z),part.size.z))return false;
   }else if(!closeValue(t->scale.x,part.size.x)||!closeValue(t->scale.y,part.size.y)||!closeValue(t->scale.z,part.size.z)||
    !closeValue(c->halfExtents.x,.5f)||!closeValue(c->halfExtents.y,.5f)||!closeValue(c->halfExtents.z,.5f))return false;
   if(part.owner&&part.owner!=entity.id)return false;part.owner=entity.id;
  }if(found!=1)return false;
 }return true;
}
static AiNativeHeightRoute::Hit QueryAiNativeHeight(const AiNativeHeightRoute::Probe& p){
 PhysicsQueryFilter filter={};filter.includeTriggers=false;filter.includeCharacters=false;filter.ignoreOwnerKey=gGameplayPlayerEntity.id;
 AiNativeHeightRoute::Hit h;
 if(p.kind==0||p.kind==2){PhysicsRaycastRequest q={};q.origin={p.origin.x,p.origin.y,p.origin.z};q.direction={p.delta.x,p.delta.y,p.delta.z};q.maxDistance=p.distance;q.filter=filter;
  const auto r=gPhysicsWorld.Raycast(q);h={r.hit,false,r.ownerKey,{r.position.x,r.position.y,r.position.z},{r.normal.x,r.normal.y,r.normal.z}};
 }else{const auto r=gPhysicsWorld.SweepCapsule({p.origin.x,p.origin.y,p.origin.z},p.radius,p.height,{p.delta.x,p.delta.y,p.delta.z},filter,p.skin);
  h.hit=r.hit;h.penetrating=r.startPenetrating;h.owner=r.ownerKey;}
 return h;
}
static void EnsureAiNativeHeightGraph(){
 if(!IsAiNativeTestWorldEnabled()||!AiNativeHeightConfigured()||gAiNativeHeightLoaded||!gAiNativeTestWorld.ready)return;
 const auto* g=gGameWorld.GetGrounding(gGameplayPlayerEntity);
 if(!g||!g->grounded||!gPhysicsWorld.GetStats().realBackend)return;
 gAiNativeHeightLoaded=true;
 std::ifstream file(std::filesystem::path(GetEnvironmentPath(L"DX12_AI_NATIVE_HEIGHT_GRAPH")));
 gAiNativeHeightGraph=AiNativeHeightRoute::Read(file);
 AiNativeHeightRoute::Validate(gAiNativeHeightGraph,g->radius,g->height,g->skinWidth,g->stepHeight,BindAiNativeHeightParts,QueryAiNativeHeight,PhysicsCharacterDesc{}.maxSlopeAngleDeg);
}
