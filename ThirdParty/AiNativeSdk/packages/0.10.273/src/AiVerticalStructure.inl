// Included by the construction kernel: shares its bounded JSON parser and
// resolved primitive representation. Pure geometry; no scene/physics calls.
namespace VerticalStructure {
constexpr float E=0.00001f, Slab=.4f, Wall=.2f, TopHeight=3.2f, Guard=1.2f, GuardWidth=.18f;
struct P {float x=0,z=0;}; // author canvas: z is its downward Y, converted once
struct Rect {float x0=0,z0=0,x1=0,z1=0;};
struct Room {std::string id,level;std::vector<P> outline;bool outdoor=false;std::string siteLayout;};
struct Level {std::string id;float y=0;};
struct Door {std::string id,a,b;bool vertical=false;float line=0,lo=0,hi=0;};
struct TerrainPortal {Door aperture;std::string sourceSha256,roadId,padId;P outward;};
struct Stair {std::string id,a,b;P start,end,dir;float width=0,landing=0,rise=0,run=0,riser=0,tread=0;unsigned steps=0;Rect flight,opening,lowerLanding,upperLanding;};
void Need(bool yes,const char* code){if(!yes)throw std::runtime_error(code);}
void Keys(const JsonValue& v,std::initializer_list<const char*> names){
 Need(v.type==JsonValue::Type::Object,"vertical_object_required");
 for(const auto& p:v.object){bool found=false;for(const char* n:names)found|=p.first==n;Need(found,"vertical_field_unsupported");}
}
std::string Text(const JsonValue& v,const char* name){std::string s;Need(GetString(v,name,s),"vertical_identity_invalid");
 Need(s.size()<=64&&std::all_of(s.begin(),s.end(),[](unsigned char c){return std::isalnum(c)||c=='-'||c=='_';}),"vertical_identity_invalid");return s;}
float Num(const JsonValue& v,const char* name,float lo,float hi){float n=0;Need(GetNumber(v,name,n)&&std::isfinite(n)&&n>=lo&&n<=hi,"vertical_number_invalid");return n;}
const std::vector<JsonValue>& Array(const JsonValue& v,const char* name,unsigned max){const auto* a=v.Find(name);Need(a&&a->type==JsonValue::Type::Array&&a->array.size()<=max,"vertical_array_invalid");return a->array;}
P Point(const JsonValue& v){Need(v.type==JsonValue::Type::Array&&v.array.size()==2,"vertical_point_invalid");
 for(const auto& n:v.array)Need(n.type==JsonValue::Type::Number&&std::isfinite(n.number)&&std::abs(n.number)<=250,"vertical_point_invalid");return{float(v.array[0].number),float(v.array[1].number)};}
bool Inside(const Room& r,float x,float z){bool in=false;for(size_t i=0,j=r.outline.size()-1;i<r.outline.size();j=i++){
 const auto a=r.outline[i],b=r.outline[j];if((a.z>z)!=(b.z>z)&&x<(b.x-a.x)*(z-a.z)/(b.z-a.z)+a.x)in=!in;}return in;}
bool Inside(Rect r,float x,float z){return x>r.x0-E&&x<r.x1+E&&z>r.z0-E&&z<r.z1+E;}
bool Overlap(Rect a,Rect b){return std::min(a.x1,b.x1)-std::max(a.x0,b.x0)>E&&std::min(a.z1,b.z1)-std::max(a.z0,b.z0)>E;}
Rect Span(P a,P b,float width){return std::abs(a.x-b.x)<E?Rect{a.x-width/2,std::min(a.z,b.z),a.x+width/2,std::max(a.z,b.z)}:Rect{std::min(a.x,b.x),a.z-width/2,std::max(a.x,b.x),a.z+width/2};}
void Coordinates(std::vector<float>& v){std::sort(v.begin(),v.end());v.erase(std::unique(v.begin(),v.end(),[](float a,float b){return std::abs(a-b)<E;}),v.end());}
void ValidateOutline(Room& r){
 Need(r.outline.size()>=4&&r.outline.size()<=64,"vertical_outline_size_invalid");float signedArea=0;
 std::vector<Rect> edges;
 for(size_t i=0;i<r.outline.size();++i){const auto a=r.outline[i],b=r.outline[(i+1)%r.outline.size()];
  Need((std::abs(a.x-b.x)<E)!=(std::abs(a.z-b.z)<E),"vertical_outline_not_orthogonal");
  signedArea+=a.x*b.z-b.x*a.z;edges.push_back({std::min(a.x,b.x),std::min(a.z,b.z),std::max(a.x,b.x),std::max(a.z,b.z)});
 }
 Need(std::abs(signedArea)>E,"vertical_outline_empty");
 for(size_t i=0;i<edges.size();i++)for(size_t j=i+1;j<edges.size();j++){
  const auto a=edges[i],b=edges[j];const float dx=std::min(a.x1,b.x1)-std::max(a.x0,b.x0),dz=std::min(a.z1,b.z1)-std::max(a.z0,b.z0);
  if(j==i+1||(i==0&&j+1==edges.size()))Need(!(dx>E||dz>E),"vertical_outline_backtracks");
  else Need(dx< -E||dz< -E,"vertical_outline_self_intersects");
 }
}
// A positive-length collinear boundary is one native wall ownership unit.
// Corner-only contact does not couple independent buildings.
bool SharesBoundary(const Room& a,const Room& b){
 if(a.level!=b.level)return false;
 for(size_t i=0;i<a.outline.size();++i)for(size_t j=0;j<b.outline.size();++j){
  const auto p=a.outline[i],q=a.outline[(i+1)%a.outline.size()],u=b.outline[j],v=b.outline[(j+1)%b.outline.size()];
  if(std::abs(p.x-q.x)<E&&std::abs(u.x-v.x)<E&&std::abs(p.x-u.x)<E&&
   std::min(std::max(p.z,q.z),std::max(u.z,v.z))-std::max(std::min(p.z,q.z),std::min(u.z,v.z))>E)return true;
  if(std::abs(p.z-q.z)<E&&std::abs(u.z-v.z)<E&&std::abs(p.z-u.z)<E&&
   std::min(std::max(p.x,q.x),std::max(u.x,v.x))-std::max(std::min(p.x,q.x),std::min(u.x,v.x))>E)return true;
 }return false;
}
struct Grid {
 std::vector<float> xs,zs;std::vector<int> owner;size_t nx=0,nz=0;
 int At(int x,int z)const{return x<0||z<0||x>=int(nx)||z>=int(nz)?-1:owner[size_t(z)*nx+size_t(x)];}
};
Grid Raster(const std::vector<Room>& rooms,const std::string& level,const std::vector<Rect>& splits={}){
 Grid g;for(const auto& r:rooms)if(r.level==level)for(P p:r.outline){g.xs.push_back(p.x);g.zs.push_back(p.z);}
 for(auto r:splits){g.xs.insert(g.xs.end(),{r.x0,r.x1});g.zs.insert(g.zs.end(),{r.z0,r.z1});}
 Coordinates(g.xs);Coordinates(g.zs);Need(g.xs.size()>1&&g.zs.size()>1,"vertical_level_empty");
 g.nx=g.xs.size()-1;g.nz=g.zs.size()-1;Need(g.nx*g.nz<=4096,"vertical_grid_budget_exceeded");g.owner.assign(g.nx*g.nz,-1);
 for(size_t z=0;z<g.nz;z++)for(size_t x=0;x<g.nx;x++){float cx=(g.xs[x]+g.xs[x+1])/2,cz=(g.zs[z]+g.zs[z+1])/2;int owner=-1;
  for(size_t i=0;i<rooms.size();i++)if(rooms[i].level==level&&Inside(rooms[i],cx,cz)){Need(owner<0,"vertical_same_level_rooms_overlap");owner=int(i);}
  g.owner[z*g.nx+x]=owner;
 }return g;
}
std::vector<Rect> Rectangles(const Grid& g,const std::vector<bool>& selected){
 std::vector<Rect> rects;
 for(size_t z=0;z<g.nz;z++){size_t x=0;while(x<g.nx){if(!selected[z*g.nx+x]){++x;continue;}size_t start=x;while(x<g.nx&&selected[z*g.nx+x])++x;
  Rect r{g.xs[start],g.zs[z],g.xs[x],g.zs[z+1]};auto previous=std::find_if(rects.begin(),rects.end(),[&](Rect p){return std::abs(p.x0-r.x0)<E&&std::abs(p.x1-r.x1)<E&&std::abs(p.z1-r.z0)<E;});
  if(previous==rects.end())rects.push_back(r);else previous->z1=r.z1;
 }}return rects;
}
bool Covered(const Room& room,Rect rect){
 auto g=Raster({room},room.level,{rect});float covered=0;
 for(size_t z=0;z<g.nz;z++)for(size_t x=0;x<g.nx;x++)if(g.At(int(x),int(z))==0&&Inside(rect,(g.xs[x]+g.xs[x+1])/2,(g.zs[z]+g.zs[z+1])/2))covered+=(g.xs[x+1]-g.xs[x])*(g.zs[z+1]-g.zs[z]);
 return std::abs(covered-(rect.x1-rect.x0)*(rect.z1-rect.z0))<.001f;
}
// A bounded site recipe. Door relationships and the authored polygon are the
// only spatial inputs; no caller-provided path or final transform is accepted.
struct SiteZones {std::vector<Rect> routes,thresholds;Rect activity{},divider{};bool hasActivity=false;};
Rect Pad(P p,float m){return {p.x-m,p.z-m,p.x+m,p.z+m};}
Rect Band(P a,P b,float width){const float m=width/2;return {std::min(a.x,b.x)-m,std::min(a.z,b.z)-m,std::max(a.x,b.x)+m,std::max(a.z,b.z)+m};}
SiteZones ZoneSite(const Room& room,const std::vector<Door>& doors,float calibratedWidth){
 SiteZones out;if(room.siteLayout.empty())return out;
 const float width=std::max(2.4f,calibratedWidth),half=width/2,inset=half+Wall+.1f;
 struct Port {P p,edge;float width;};std::vector<Port> ports;
 for(const auto& d:doors)if(d.a==room.id||d.b==room.id){
  P edge=d.vertical?P{d.line,(d.lo+d.hi)/2}:P{(d.lo+d.hi)/2,d.line},p=edge;
  const float sign=Inside(room,edge.x+(d.vertical?.01f:0),edge.z+(d.vertical?0:.01f))?1.f:-1.f;
  if(d.vertical)p.x+=sign*inset;else p.z+=sign*inset;
  Need(Covered(room,Pad(p,half+Wall)),"site_port_transition_does_not_fit");
  ports.push_back({p,edge,std::min(width,d.hi-d.lo)});
  // Clip the boundary throat along its travel axis, never pave outside room.
  Rect throat=d.vertical?Rect{std::min(p.x,edge.x),edge.z-ports.back().width/2,std::max(p.x,edge.x),edge.z+ports.back().width/2}:
   Rect{edge.x-ports.back().width/2,std::min(p.z,edge.z),edge.x+ports.back().width/2,std::max(p.z,edge.z)};
  Need(Covered(room,throat),"site_transition_outside");out.thresholds.push_back(throat);
 }
 Need(!ports.empty(),"site_recipe_requires_explicit_portal");
 std::sort(ports.begin(),ports.end(),[](Port a,Port b){return std::tie(a.p.x,a.p.z)<std::tie(b.p.x,b.p.z);});
 std::vector<float> xs,zs;
 for(auto p:room.outline){xs.insert(xs.end(),{p.x-inset,p.x+inset});zs.insert(zs.end(),{p.z-inset,p.z+inset});}
 auto base=Raster({room},room.level);std::vector<bool> selected(base.owner.size());for(size_t i=0;i<selected.size();i++)selected[i]=base.owner[i]==0;
 const auto patches=Rectangles(base,selected);
 for(auto r:patches){xs.push_back((r.x0+r.x1)/2);zs.push_back((r.z0+r.z1)/2);}
 for(auto p:ports){xs.push_back(p.p.x);zs.push_back(p.p.z);}Coordinates(xs);Coordinates(zs);
 Need(xs.size()*zs.size()<=1024,"site_route_search_budget");
 struct Node {P p;std::vector<std::pair<int,float>> edges;};std::vector<Node> nodes;std::vector<int> grid(xs.size()*zs.size(),-1);
 for(size_t z=0;z<zs.size();z++)for(size_t x=0;x<xs.size();x++)if(Covered(room,Pad({xs[x],zs[z]},half+Wall))){grid[z*xs.size()+x]=int(nodes.size());nodes.push_back({{xs[x],zs[z]}, {}});}
 for(size_t z=0;z<zs.size();z++)for(size_t x=0;x<xs.size();x++){
  int a=grid[z*xs.size()+x];if(a<0)continue;
  for(auto step:std::vector<std::pair<int,int>>{{1,0},{0,1}}){size_t xx=x+step.first,zz=z+step.second;if(xx>=xs.size()||zz>=zs.size())continue;
   int b=grid[zz*xs.size()+xx];if(b>=0&&Covered(room,Band(nodes[a].p,nodes[b].p,width+2*Wall))){float cost=std::hypot(nodes[a].p.x-nodes[b].p.x,nodes[a].p.z-nodes[b].p.z);nodes[a].edges.push_back({b,cost});nodes[b].edges.push_back({a,cost});}}
 }
 auto find=[&](P p){for(size_t i=0;i<nodes.size();i++)if(std::hypot(nodes[i].p.x-p.x,nodes[i].p.z-p.z)<E)return int(i);return -1;};
 const int start=find(ports[0].p);Need(start>=0,"site_entry_not_supported");
 std::vector<float> distance(nodes.size(),1e30f);std::vector<int> previous(nodes.size(),-1);std::vector<bool> done(nodes.size());distance[start]=0;
 for(size_t n=0;n<nodes.size();n++){int u=-1;for(size_t i=0;i<nodes.size();i++)if(!done[i]&&(u<0||distance[i]<distance[u]))u=int(i);if(u<0||distance[u]>=1e30f)break;done[u]=true;
  for(auto e:nodes[u].edges)if(distance[u]+e.second<distance[e.first]-E){distance[e.first]=distance[u]+e.second;previous[e.first]=u;}}
 std::vector<int> targets;for(auto p:ports)targets.push_back(find(p.p));
 if(ports.size()==1){ // A one-door approach extends toward a real interior point.
  const auto r=*std::max_element(patches.begin(),patches.end(),[](Rect a,Rect b){return(a.x1-a.x0)*(a.z1-a.z0)<(b.x1-b.x0)*(b.z1-b.z0);});targets.push_back(find({(r.x0+r.x1)/2,(r.z0+r.z1)/2}));
 }
 for(int target:targets){Need(target>=0&&distance[target]<1e30f,"site_portals_not_connected");out.routes.push_back(Pad(nodes[target].p,half));
  for(int v=target;v!=start;v=previous[v]){Need(previous[v]>=0,"site_route_broken");out.routes.push_back(Band(nodes[v].p,nodes[previous[v]].p,width));}}
 if(room.siteLayout=="arrival_court"){
  std::vector<Rect> reserved=out.routes;reserved.insert(reserved.end(),out.thresholds.begin(),out.thresholds.end());
  // Leave calibrated clearance around the divider and preserve all door throats.
  for(auto& r:reserved){r.x0-=.6f;r.x1+=.6f;r.z0-=.6f;r.z1+=.6f;}
  auto g=Raster({room},room.level,reserved);std::vector<bool> free(g.owner.size());
  for(size_t z=0;z<g.nz;z++)for(size_t x=0;x<g.nx;x++){P p{(g.xs[x]+g.xs[x+1])/2,(g.zs[z]+g.zs[z+1])/2};free[z*g.nx+x]=g.At(int(x),int(z))==0&&std::none_of(reserved.begin(),reserved.end(),[&](Rect r){return Inside(r,p.x,p.z);});}
  float best=0;for(auto r:Rectangles(g,free)){r.x0+=.55f;r.z0+=.55f;r.x1-=.55f;r.z1-=.55f;float area=(r.x1-r.x0)*(r.z1-r.z0);
   if(r.x1-r.x0>=3&&r.z1-r.z0>=3&&area>best){best=area;out.activity=r;out.hasActivity=true;}}
  Need(out.hasActivity,"site_activity_space_insufficient");
  // A waist-high rear edge gives the side area a spatial back without enclosing
  // its access. Select the edge farthest from the reserved circulation network.
  auto r=out.activity;
  // Keep an actual calibrated passage behind and around the low divider, not
  // an inaccessible 0.55m sliver against the authored boundary. The additional
  // inset is inside the activity reserve and cannot steal protected routes.
  const float returnLane=std::max(1.f,calibratedWidth);
  r.x0+=returnLane;r.z0+=returnLane;r.x1-=returnLane;r.z1-=returnLane;
  Need(r.x1-r.x0>=.5f&&r.z1-r.z0>=.5f,"site_activity_return_lane_insufficient");
  std::vector<Rect> candidates{{r.x0,r.z0,r.x1,r.z0+.25f},{r.x0,r.z1-.25f,r.x1,r.z1},{r.x0,r.z0,r.x0+.25f,r.z1},{r.x1-.25f,r.z0,r.x1,r.z1}};
  float farthest=-1;for(auto edge:candidates){float nearest=1e30f;P p{(edge.x0+edge.x1)/2,(edge.z0+edge.z1)/2};for(auto route:out.routes){float dx=std::max({route.x0-p.x,0.f,p.x-route.x1}),dz=std::max({route.z0-p.z,0.f,p.z-route.z1});nearest=std::min(nearest,std::hypot(dx,dz));}if(nearest>farthest){farthest=nearest;out.divider=edge;}}
 }
 return out;
}
}

AiVerticalStructureResult CompileVerticalStructure(const JsonValue& root,const AiConstructionPlanCompileOptions& c,float maxSlope,
 const AiVerticalStructureOwnership* ownership=nullptr){
 using namespace VerticalStructure;
 Keys(root,{"schema","programId","origin","levels","rooms","doors","stairs","activityObjects","terrainPortals"});
 std::string schema;Need(GetString(root,"schema",schema)&&schema=="ai.native.vertical_structure_program.v1","vertical_schema_unsupported");Text(root,"programId");
 DirectX::XMFLOAT3 origin;Need(GetFloat3(root,"origin",origin)&&InRange(origin,kMaximumCoordinate),"vertical_origin_invalid");
 for(float n:{c.calibratedCapsuleRadius,c.calibratedCapsuleHeight,c.calibratedSkinWidth,c.calibratedStepHeight,c.calibratedCameraRadius,maxSlope})Need(std::isfinite(n),"vertical_calibration_invalid");
 Need(c.calibratedCapsuleRadius>=.05f&&c.calibratedCapsuleRadius<=2&&c.calibratedCapsuleHeight>2*c.calibratedCapsuleRadius&&c.calibratedCapsuleHeight<=6&&
  c.calibratedSkinWidth>=.001f&&c.calibratedSkinWidth<=.2f&&c.calibratedStepHeight>c.calibratedSkinWidth&&c.calibratedStepHeight<=1&&c.calibratedCameraRadius>=0&&c.calibratedCameraRadius<=2&&maxSlope>=1&&maxSlope<=80,"vertical_calibration_invalid");
 const float circulation=std::max(1.f,2*(c.calibratedCapsuleRadius+c.calibratedSkinWidth+c.calibratedCameraRadius));
 const float headroom=c.calibratedCapsuleHeight+2*c.calibratedSkinWidth+.15f;
 std::vector<Level> levels;std::set<std::string> ids;
 for(const auto& v:Array(root,"levels",8)){Keys(v,{"id","elevationMeters"});Level l{Text(v,"id"),Num(v,"elevationMeters",-30,30)};Need(ids.insert(l.id).second,"vertical_duplicate_id");levels.push_back(l);}
 Need(!levels.empty(),"vertical_requires_level");std::sort(levels.begin(),levels.end(),[](Level a,Level b){return a.y<b.y;});
 for(size_t i=1;i<levels.size();i++)Need(levels[i].y-levels[i-1].y-Slab>=headroom,"vertical_storey_headroom_insufficient");
 auto levelIndex=[&](const std::string& id){for(size_t i=0;i<levels.size();i++)if(levels[i].id==id)return i;throw std::runtime_error("vertical_level_unresolved");};
 std::vector<Room> rooms;
 for(const auto& v:Array(root,"rooms",24)){Keys(v,{"id","levelId","outline","environment","siteLayout"});Room r{Text(v,"id"),Text(v,"levelId"),{}};Need(ids.insert(r.id).second,"vertical_duplicate_id");levelIndex(r.level);
  if(v.Find("environment")){std::string environment;Need(GetString(v,"environment",environment)&&(environment=="indoor"||environment=="outdoor"),"site_environment_invalid");r.outdoor=environment=="outdoor";}
  if(v.Find("siteLayout"))Need(GetString(v,"siteLayout",r.siteLayout)&&r.outdoor&&(r.siteLayout=="approach"||r.siteLayout=="arrival_court"),"site_recipe_invalid");
  for(const auto& p:Array(v,"outline",64))r.outline.push_back(Point(p));ValidateOutline(r);rooms.push_back(r);}
 Need(!rooms.empty(),"vertical_rooms_empty");
 auto roomIndex=[&](const std::string& id){for(size_t i=0;i<rooms.size();i++)if(rooms[i].id==id)return i;throw std::runtime_error("vertical_room_unresolved");};
 std::set<std::string> ownedRooms;
 if(ownership){
  Need(!ownership->ownerRoomIds.empty(),"vertical_owned_rooms_empty");
  Need(ownership->partNamespace.size()<=64&&std::all_of(ownership->partNamespace.begin(),ownership->partNamespace.end(),[](unsigned char n){return std::isalnum(n)||n=='-'||n=='_';}),"vertical_owned_namespace_invalid");
  for(const auto& id:ownership->ownerRoomIds){roomIndex(id);Need(ownedRooms.insert(id).second,"vertical_owned_room_duplicate");}
  for(size_t i=0;i<rooms.size();++i)for(size_t j=i+1;j<rooms.size();++j)
   Need(ownedRooms.count(rooms[i].id)==ownedRooms.count(rooms[j].id)||!SharesBoundary(rooms[i],rooms[j]),"partitioned_world_shared_wall_cross_partition");
 }
 for(auto l:levels)Raster(rooms,l.id); // checks every level, not only referenced rooms
 // Outdoor means open sky, not a roof silently omitted below another floor.
 for(const auto& outside:rooms)if(outside.outdoor)for(const auto& above:rooms)if(levelIndex(above.level)>levelIndex(outside.level)){
  Room projected=above;projected.level=outside.level;Raster({outside,projected},outside.level);
 }
 // Cantilevers/columns are a future explicit structural relation, not a
 // permissive side effect of drawing an upper room anywhere in space.
 for(size_t li=1;li<levels.size();li++){
  std::vector<Rect> split;for(const auto& r:rooms)if(r.level==levels[li-1].id)for(P p:r.outline)split.push_back({p.x,p.z,p.x,p.z});
  const auto g=Raster(rooms,levels[li].id,split);
  for(size_t z=0;z<g.nz;z++)for(size_t x=0;x<g.nx;x++)if(g.At(int(x),int(z))>=0){float cx=(g.xs[x]+g.xs[x+1])/2,cz=(g.zs[z]+g.zs[z+1])/2;
   Need(std::any_of(rooms.begin(),rooms.end(),[&](const Room& r){return r.level==levels[li-1].id&&Inside(r,cx,cz);}),"vertical_upper_footprint_support_undefined");
  }
 }
 std::vector<Door> doors;
 for(const auto& v:Array(root,"doors",48)){
  Keys(v,{"id","roomId","otherRoomId","edgeIndex","at","width"});Door d;d.id=Text(v,"id");Need(ids.insert(d.id).second,"vertical_duplicate_id");d.a=Text(v,"roomId");d.b=Text(v,"otherRoomId");
  const auto& a=rooms[roomIndex(d.a)];const auto& b=rooms[roomIndex(d.b)];Need(a.id!=b.id&&a.level==b.level,"vertical_door_cross_level");
  float index=Num(v,"edgeIndex",0,float(a.outline.size()-1));Need(index==std::floor(index),"vertical_door_edge_invalid");
  const P p=a.outline[size_t(index)],q=a.outline[(size_t(index)+1)%a.outline.size()];d.vertical=std::abs(p.x-q.x)<E;d.line=d.vertical?p.x:p.z;
  float lo=d.vertical?std::min(p.z,q.z):std::min(p.x,q.x),hi=d.vertical?std::max(p.z,q.z):std::max(p.x,q.x),w=Num(v,"width",circulation,10),at=Num(v,"at",0,1);
  float center=lo+(hi-lo)*at;d.lo=center-w/2;d.hi=center+w/2;Need(d.lo>=lo+Wall-E&&d.hi<=hi-Wall+E,"vertical_door_corner_clearance");
  bool bound=false;
  for(size_t i=0;i<b.outline.size();i++){P u=b.outline[i],t=b.outline[(i+1)%b.outline.size()];
   if(d.vertical&&std::abs(u.x-d.line)<E&&std::abs(t.x-d.line)<E)bound|=d.lo>=std::min(u.z,t.z)-E&&d.hi<=std::max(u.z,t.z)+E;
   if(!d.vertical&&std::abs(u.z-d.line)<E&&std::abs(t.z-d.line)<E)bound|=d.lo>=std::min(u.x,t.x)-E&&d.hi<=std::max(u.x,t.x)+E;
  }Need(bound,"vertical_door_not_on_shared_boundary");
  for(const auto& old:doors)if(rooms[roomIndex(old.a)].level==a.level&&old.vertical==d.vertical&&std::abs(old.line-d.line)<E)Need(std::min(old.hi,d.hi)-std::max(old.lo,d.lo)<=E,"vertical_doors_overlap");doors.push_back(d);
 }
 std::vector<TerrainPortal> terrainPortals;
 if(root.Find("terrainPortals"))for(const auto& v:Array(root,"terrainPortals",8)){
  Keys(v,{"id","kind","roomId","edgeIndex","at","width","terrainSourceSha256","roadId","padId"});
  Need(Text(v,"kind")=="terrain_threshold","terrain_portal_kind_unsupported");
  TerrainPortal t;auto& d=t.aperture;d.id=Text(v,"id");Need(!d.id.empty(),"terrain_portal_identity_invalid");Need(ids.insert(d.id).second,"vertical_duplicate_id");d.a=Text(v,"roomId");
  const auto& room=rooms[roomIndex(d.a)];Need(room.outdoor&&room.level==levels.front().id,"terrain_portal_requires_ground_outdoor_room");
  t.sourceSha256=Text(v,"terrainSourceSha256");Need(t.sourceSha256.size()==64&&std::all_of(t.sourceSha256.begin(),t.sourceSha256.end(),[](char c){return(c>='0'&&c<='9')||(c>='a'&&c<='f');}),"terrain_portal_source_hash_invalid");
  t.roadId=Text(v,"roadId");t.padId=Text(v,"padId");Need(!t.roadId.empty()&&!t.padId.empty(),"terrain_portal_support_binding_missing");
  const float index=Num(v,"edgeIndex",0,float(room.outline.size()-1));Need(index==std::floor(index),"terrain_portal_edge_invalid");
  const P p=room.outline[size_t(index)],q=room.outline[(size_t(index)+1)%room.outline.size()];d.vertical=std::abs(p.x-q.x)<E;d.line=d.vertical?p.x:p.z;
  const float lo=d.vertical?std::min(p.z,q.z):std::min(p.x,q.x),hi=d.vertical?std::max(p.z,q.z):std::max(p.x,q.x),w=Num(v,"width",circulation,10),at=Num(v,"at",0,1),center=lo+(hi-lo)*at;
  d.lo=center-w/2;d.hi=center+w/2;Need(d.lo>=lo+Wall-E&&d.hi<=hi-Wall+E,"terrain_portal_corner_clearance");
  // A terrain Portal can only expose the owner's REAL outer edge. A shared
  // room wall, even partly shared, cannot be reclassified as external terrain.
  for(const auto& other:rooms)if(other.id!=room.id&&other.level==room.level)for(size_t i=0;i<other.outline.size();i++){
   const P a=other.outline[i],b=other.outline[(i+1)%other.outline.size()];
   if(d.vertical?std::abs(a.x-d.line)<E&&std::abs(b.x-d.line)<E:std::abs(a.z-d.line)<E&&std::abs(b.z-d.line)<E){
    const float a0=d.vertical?std::min(a.z,b.z):std::min(a.x,b.x),a1=d.vertical?std::max(a.z,b.z):std::max(a.x,b.x);
    Need(std::min(a1,d.hi)-std::max(a0,d.lo)<=E,"terrain_portal_not_exposed_edge");
   }
  }
  for(const auto& old:doors)if(rooms[roomIndex(old.a)].level==room.level&&old.vertical==d.vertical&&std::abs(old.line-d.line)<E)Need(std::min(old.hi,d.hi)-std::max(old.lo,d.lo)<=E,"terrain_portals_overlap");
  for(const auto& old:terrainPortals)if(rooms[roomIndex(old.aperture.a)].level==room.level&&old.aperture.vertical==d.vertical&&std::abs(old.aperture.line-d.line)<E)Need(std::min(old.aperture.hi,d.hi)-std::max(old.aperture.lo,d.lo)<=E,"terrain_portals_overlap");
  const P middle=d.vertical?P{d.line,center}:P{center,d.line};const bool plus=Inside(room,middle.x+(d.vertical?.01f:0),middle.z+(d.vertical?0:.01f)),minus=Inside(room,middle.x-(d.vertical?.01f:0),middle.z-(d.vertical?0:.01f));
  Need(plus!=minus,"terrain_portal_normal_ambiguous");const float sign=plus?-1.f:1.f;t.outward=d.vertical?P{sign,0}:P{0,sign};terrainPortals.push_back(t);
 }
 Need(doors.size()+terrainPortals.size()<=48,"vertical_portal_budget_exceeded");
 // Common entry geometry for zoning and clearance, not a fictitious room.
 auto entryDoors=doors;for(const auto& t:terrainPortals)entryDoors.push_back(t.aperture);
 std::vector<Stair> stairs;
 for(const auto& v:Array(root,"stairs",8)){
  Keys(v,{"id","from","to","clearWidthMeters","landingDepthMeters","openingAccepted"});Stair s;s.id=Text(v,"id");Need(ids.insert(s.id).second,"vertical_duplicate_id");
  const auto* from=v.Find("from");const auto* to=v.Find("to");Need(from&&to,"vertical_stair_ports_missing");Keys(*from,{"roomId","point"});Keys(*to,{"roomId","point"});s.a=Text(*from,"roomId");s.b=Text(*to,"roomId");
  Need(from->Find("point")&&to->Find("point"),"vertical_stair_point_missing");s.start=Point(*from->Find("point"));s.end=Point(*to->Find("point"));
  const auto& a=rooms[roomIndex(s.a)];const auto& b=rooms[roomIndex(s.b)];size_t lower=levelIndex(a.level),upper=levelIndex(b.level);
  Need(upper==lower+1,"vertical_stair_requires_adjacent_levels");s.rise=levels[upper].y-levels[lower].y;
  float dx=s.end.x-s.start.x,dz=s.end.z-s.start.z,length=std::hypot(dx,dz);Need((std::abs(dx)<E)!=(std::abs(dz)<E),"vertical_stair_axis_invalid");s.dir={dx/length,dz/length};
  s.width=Num(v,"clearWidthMeters",circulation,8);s.landing=Num(v,"landingDepthMeters",std::max(s.width,circulation),8);s.run=length-s.landing;
  Need(s.rise>=.4f&&s.rise<=7&&s.run>=.6f&&s.run<=30,"vertical_stair_dimensions_invalid");
  s.steps=unsigned(std::ceil(s.rise/std::min(.2f,c.calibratedStepHeight-c.calibratedSkinWidth)-E));Need(s.steps>0&&s.steps<=36,"vertical_stair_step_budget");s.riser=s.rise/s.steps;s.tread=s.run/s.steps;
  Need(s.tread>=.3f-E&&std::atan2(s.rise,s.run)*180/3.14159265f<=std::min(35.f,maxSlope)+E,"vertical_stair_run_insufficient");
  auto at=[&](float t){return P{s.start.x+s.dir.x*t,s.start.z+s.dir.z*t};};float half=s.landing/2;
  s.lowerLanding=Span(at(-half),at(half),s.width);s.upperLanding=Span(at(length-half),at(length+half),s.width);s.flight=Span(at(half),at(length-half),s.width);
  Need(Covered(a,s.lowerLanding)&&Covered(b,s.upperLanding)&&Covered(a,s.flight),"vertical_stair_requires_room_supported_flight");
  unsigned first=1;while(first<=s.steps&&s.rise-Slab-first*s.riser>=headroom-E)++first;
  float begin=std::max(-s.landing,(first-1)*s.tread-c.calibratedCapsuleRadius-c.calibratedSkinWidth);
  s.opening=Span(at(half+begin),at(length-half),s.width);
  Need(Covered(b,s.opening),"vertical_opening_outside_target_room");const auto* consent=v.Find("openingAccepted");Need(consent&&consent->type==JsonValue::Type::Bool&&consent->boolean,"vertical_opening_not_accepted");
  for(const auto& old:stairs)if(rooms[roomIndex(old.b)].level==b.level)Need(!Overlap(old.opening,s.opening),"vertical_openings_overlap");stairs.push_back(s);
 }
 Need(levels.size()==1||!stairs.empty(),"vertical_stair_required");
 if(ownership){
  for(const auto& d:doors)Need(ownedRooms.count(d.a)==ownedRooms.count(d.b),"partitioned_world_door_cross_partition");
  for(const auto& s:stairs)Need(ownedRooms.count(s.a)==ownedRooms.count(s.b),"partitioned_world_stair_cross_partition");
 }
 std::vector<SiteZones> zones;for(const auto& r:rooms){Need(r.siteLayout.empty()||std::none_of(stairs.begin(),stairs.end(),[&](const Stair& s){return s.a==r.id||s.b==r.id;}),"site_recipe_stair_conflict");zones.push_back(ZoneSite(r,entryDoors,circulation));}
 AiVerticalStructureResult out;
 size_t ownedPartCount=0;
 auto add=[&](const std::string& level,const std::string& room,const std::string& source,const std::string& role,Rect r,float bottom,float top){
  Need(r.x1-r.x0>E&&r.z1-r.z0>E&&top-bottom>E,"vertical_generated_part_empty");
  if(!ownership)Need(out.parts.size()<kMaximumParts,"vertical_part_budget_exceeded");
  else {Need(out.parts.size()<kAiPartitionedWorldMaximumGeometryParts,"partitioned_world_geometry_budget_exceeded");
   if(ownedRooms.count(room))Need(++ownedPartCount<=kMaximumParts,"vertical_part_budget_exceeded");}
  AiVerticalStructurePart p;p.levelId=level;p.roomId=room;p.sourceId=source;auto& g=p.geometry;
  g.partId="vertical-part-"+std::to_string(out.parts.size());g.anchorPartId=source;g.relation="derive_from_vertical_structure";g.semanticRole=role;g.primitiveKind="box";g.collisionPolicy="solid";g.colliderRequested=true;g.relationSatisfied=true;
  g.traversalRole=(role=="floor_slab"||role=="stair_tread")?"support":"obstacle";g.colorRole=g.traversalRole=="support"?"walkable_floor":role=="roof_slab"?"overhead_roof":"structural_wall";g.color=ResolveColor(g.colorRole);
  if(rooms[roomIndex(room)].outdoor&&role=="floor_slab")g.color={.32f,.43f,.27f,1};
  if(role=="site_guard")g.color={.43f,.36f,.25f,1};
  if(role=="site_divider")g.color={.48f,.39f,.29f,1};
  g.position={origin.x+(r.x0+r.x1)/2,origin.y+(bottom+top)/2,origin.z-(r.z0+r.z1)/2};g.size={r.x1-r.x0,top-bottom,r.z1-r.z0};
  if(!InRange(g.position,kMaximumCoordinate)||!PositiveSize(g.size))throw std::runtime_error("vertical_generated_part_out_of_bounds:"+room+":"+role+":"+std::to_string(g.size.x)+","+std::to_string(g.size.y)+","+std::to_string(g.size.z));out.parts.push_back(p);
 };
 for(size_t li=0;li<levels.size();li++){
  const auto l=levels[li];float cap=li+1<levels.size()?levels[li+1].y-Slab:l.y+std::max(TopHeight,headroom);
  std::vector<Rect> splits,cuts;
  for(const auto& s:stairs)if(rooms[roomIndex(s.b)].level==l.id){splits.push_back(s.opening);cuts.push_back(s.opening);}
  // Roof coverage uses the UN-CUT footprint above: an approved stair hole must
  // not be sealed again by a roof generated for the lower room.
  if(li+1<levels.size())for(const auto& r:rooms)if(r.level==levels[li+1].id)for(P p:r.outline)splits.push_back({p.x,p.z,p.x,p.z});
  // Material boundaries may coalesce, structural/cut coordinates never move.
  // Prevent decorative splits generating sub-minimum strips in another room.
  auto structural=Raster(rooms,l.id,splits);auto xs=structural.xs,zs=structural.zs;
  auto snap=[](float value,std::vector<float>& axis){for(float existing:axis)if(std::abs(existing-value)<.1f)return existing;axis.push_back(value);return value;};
  for(size_t ri=0;ri<rooms.size();ri++)if(rooms[ri].level==l.id&&!rooms[ri].siteLayout.empty()){
   const auto& zone=zones[ri];std::vector<Rect> decorative=zone.routes;decorative.insert(decorative.end(),zone.thresholds.begin(),zone.thresholds.end());if(zone.hasActivity)decorative.push_back(zone.activity);
   for(auto r:decorative)splits.push_back({snap(r.x0,xs),snap(r.z0,zs),snap(r.x1,xs),snap(r.z1,zs)});
  }
  auto g=Raster(rooms,l.id,splits);
  for(size_t ri=0;ri<rooms.size();ri++)if(rooms[ri].level==l.id){
   std::vector<bool> floor(g.owner.size()),roof(g.owner.size());
   for(size_t z=0;z<g.nz;z++)for(size_t x=0;x<g.nx;x++){size_t k=z*g.nx+x;if(g.owner[k]!=int(ri))continue;float cx=(g.xs[x]+g.xs[x+1])/2,cz=(g.zs[z]+g.zs[z+1])/2;
    floor[k]=std::none_of(cuts.begin(),cuts.end(),[&](Rect h){return Inside(h,cx,cz);});
    roof[k]=!rooms[ri].outdoor&&(li+1==levels.size()||std::none_of(rooms.begin(),rooms.end(),[&](const Room& r){return r.level==levels[li+1].id&&Inside(r,cx,cz);}));
   }
   const auto& zone=zones[ri];
   for(int kind=0;kind<4;kind++){std::vector<bool> selected(floor.size());
    for(size_t z=0;z<g.nz;z++)for(size_t x=0;x<g.nx;x++){size_t k=z*g.nx+x;if(!floor[k])continue;float cx=(g.xs[x]+g.xs[x+1])/2,cz=(g.zs[z]+g.zs[z+1])/2;
     int role=zone.hasActivity&&Inside(zone.activity,cx,cz)?3:0;
     if(std::any_of(zone.routes.begin(),zone.routes.end(),[&](Rect r){return Inside(r,cx,cz);}))role=1;
     if(std::any_of(zone.thresholds.begin(),zone.thresholds.end(),[&](Rect r){return Inside(r,cx,cz);}))role=2;selected[k]=role==kind;
    }
    for(Rect r:Rectangles(g,selected)){add(l.id,rooms[ri].id,rooms[ri].id,"floor_slab",r,l.y-Slab,l.y);auto& part=out.parts.back().geometry;
     if(kind){part.relation=kind==1?"site_circulation":kind==2?"site_entry_transition":"site_activity_reserve";part.color=kind==1?DirectX::XMFLOAT4{.65f,.60f,.48f,1}:kind==2?DirectX::XMFLOAT4{.77f,.67f,.43f,1}:DirectX::XMFLOAT4{.49f,.55f,.42f,1};}
    }
   }
   if(zone.hasActivity)add(l.id,rooms[ri].id,rooms[ri].id,"site_divider",zone.divider,l.y,l.y+.65f);
   for(Rect r:Rectangles(g,roof))add(l.id,rooms[ri].id,rooms[ri].id,"roof_slab",r,cap,cap+Slab);
  }
  // Merge collinear cell sides before applying door intervals. Each shared
  // room boundary is emitted once; boundary holes don't synthesize fake doors.
  struct Edge {bool vertical;float line,lo,hi;int a,b;};std::vector<Edge> edges;
  auto edge=[&](bool vertical,float line,float lo,float hi,int a,int b){if(a<0||a==b)return;if(b>=0&&a>b)return;edges.push_back({vertical,line,lo,hi,a,b});};
  for(int z=0;z<int(g.nz);z++)for(int x=0;x<int(g.nx);x++){int a=g.At(x,z);if(a<0)continue;
   edge(true,g.xs[x],g.zs[z],g.zs[z+1],a,g.At(x-1,z));edge(true,g.xs[x+1],g.zs[z],g.zs[z+1],a,g.At(x+1,z));
   edge(false,g.zs[z],g.xs[x],g.xs[x+1],a,g.At(x,z-1));edge(false,g.zs[z+1],g.xs[x],g.xs[x+1],a,g.At(x,z+1));}
  std::sort(edges.begin(),edges.end(),[](Edge a,Edge b){return std::tie(a.vertical,a.line,a.a,a.b,a.lo)<std::tie(b.vertical,b.line,b.a,b.b,b.lo);});
  std::vector<Edge> merged;for(auto e:edges){if(!merged.empty()){auto& old=merged.back();if(old.vertical==e.vertical&&old.line==e.line&&old.a==e.a&&old.b==e.b&&std::abs(old.hi-e.lo)<E){old.hi=e.hi;continue;}}merged.push_back(e);}
  for(auto e:merged){std::vector<float> points{e.lo,e.hi};for(const auto& d:doors)if(e.b>=0&&((d.a==rooms[e.a].id&&d.b==rooms[e.b].id)||(d.b==rooms[e.a].id&&d.a==rooms[e.b].id))&&d.vertical==e.vertical&&std::abs(d.line-e.line)<E){points.push_back(d.lo);points.push_back(d.hi);}
   for(const auto& t:terrainPortals){const auto& d=t.aperture;if(e.b<0&&d.a==rooms[e.a].id&&d.vertical==e.vertical&&std::abs(d.line-e.line)<E&&std::min(d.hi,e.hi)-std::max(d.lo,e.lo)>E){points.push_back(std::max(d.lo,e.lo));points.push_back(std::min(d.hi,e.hi));}}Coordinates(points);
   for(size_t i=1;i<points.size();i++){float lo=points[i-1],hi=points[i],mid=(lo+hi)/2;Need(lo>=e.lo-E&&hi<=e.hi+E,"vertical_door_exceeds_shared_wall");bool doorway=false;
    for(const auto& d:doors)if(e.b>=0&&((d.a==rooms[e.a].id&&d.b==rooms[e.b].id)||(d.b==rooms[e.a].id&&d.a==rooms[e.b].id))&&d.vertical==e.vertical&&std::abs(d.line-e.line)<E&&mid>d.lo&&mid<d.hi)doorway=true;
    for(const auto& t:terrainPortals){const auto& d=t.aperture;if(e.b<0&&d.a==rooms[e.a].id&&d.vertical==e.vertical&&std::abs(d.line-e.line)<E&&mid>d.lo&&mid<d.hi)doorway=true;}
    const bool openBoundary=rooms[e.a].outdoor&&(e.b<0||rooms[e.b].outdoor);
    if(openBoundary&&doorway)continue; // explicit outdoor passage, no lintel
    float bottom=doorway?l.y+headroom:l.y,wallTop=openBoundary?l.y+Guard:cap;
    Need(wallTop>=bottom-E,"vertical_door_headroom_insufficient");if(wallTop-bottom<=E)continue;
    Rect wall=e.vertical?Rect{e.line-Wall/2,lo,e.line+Wall/2,hi}:Rect{lo,e.line-Wall/2,hi,e.line+Wall/2};add(l.id,rooms[e.a].id,rooms[e.a].id,openBoundary?"site_guard":doorway?"door_lintel":"room_wall",wall,bottom,wallTop);
   }
  }
 }
 for(const auto& s:stairs){const auto& a=rooms[roomIndex(s.a)];const auto& b=rooms[roomIndex(s.b)];float lower=levels[levelIndex(a.level)].y,upper=levels[levelIndex(b.level)].y;
  auto at=[&](float t){return P{s.start.x+s.dir.x*t,s.start.z+s.dir.z*t};};float half=s.landing/2;
  for(unsigned i=0;i<s.steps;i++){Rect tread=Span(at(half+i*s.tread),at(half+(i+1)*s.tread),s.width);float top=lower+(i+1)*s.riser;add(a.level,a.id,s.id,"stair_tread",tread,top-Slab,top);
   const bool alongZ=std::abs(s.dir.x)<E;
   for(int side:{-1,1}){Rect guard=tread;if(alongZ){guard.x0=side<0?tread.x0-GuardWidth:tread.x1;guard.x1=guard.x0+GuardWidth;}else{guard.z0=side<0?tread.z0-GuardWidth:tread.z1;guard.z1=guard.z0+GuardWidth;}
    // The slab guards [upper-Slab, upper] at the hole edge. Lower guards
    // must stop at its underside, avoiding duplicate inward faces/z-fighting.
    float guardTop=Overlap(tread,s.opening)?std::min(top+Guard,upper-Slab):top+Guard;
    if(guardTop-top>E)add(a.level,a.id,s.id,"stair_side_guard",guard,top,guardTop);
   }
  }
  // Lower floor is shared support, not a duplicate landing slab. The upper
  // landing is the uncut portion beyond the end port of the opening.
  const bool vertical=std::abs(s.dir.x)<E;const float side0=vertical?s.opening.x0:s.opening.z0,side1=vertical?s.opening.x1:s.opening.z1;
  for(float side:{side0-GuardWidth/2,side1+GuardWidth/2}){Rect r=vertical?Rect{side-GuardWidth/2,s.opening.z0,side+GuardWidth/2,s.opening.z1}:Rect{s.opening.x0,side-GuardWidth/2,s.opening.x1,side+GuardWidth/2};Need(Covered(b,r),"vertical_guard_has_no_support");add(b.level,b.id,s.id,"opening_guard",r,upper,upper+Guard);}
  float nearEnd=vertical?(s.dir.z>0?s.opening.z0:s.opening.z1):(s.dir.x>0?s.opening.x0:s.opening.x1);
  float dir=vertical?s.dir.z:s.dir.x;Rect back=vertical?Rect{s.opening.x0,nearEnd-dir*GuardWidth,s.opening.x1,nearEnd}:Rect{nearEnd-dir*GuardWidth,s.opening.z0,nearEnd,s.opening.z1};
  if(back.x1<back.x0)std::swap(back.x0,back.x1);if(back.z1<back.z0)std::swap(back.z0,back.z1);Need(Covered(b,back),"vertical_guard_has_no_support");add(b.level,b.id,s.id,"opening_guard",back,upper,upper+Guard);
  AiVerticalOpening o;o.connectionId=s.id;o.roomId=b.id;o.levelId=b.level;o.center={origin.x+(s.opening.x0+s.opening.x1)/2,origin.y+upper-Slab/2,origin.z-(s.opening.z0+s.opening.z1)/2};o.size={s.opening.x1-s.opening.x0,Slab,s.opening.z1-s.opening.z0};o.stepCount=s.steps;o.riser=s.riser;o.tread=s.tread;out.openings.push_back(o);
 }
 // Small reusable interaction assemblies; only support identity is authored.
 // Entry relationships determine the viewing side; static rays predict sight,
 // but never attest rendered visibility or human comprehension.
 if(root.Find("activityObjects")){
  std::set<std::string> roles;
  for(const auto& v:Array(root,"activityObjects",4)){
   Keys(v,{"supportPartId","role","placementSide","outcomeId"});const auto supportId=Text(v,"supportPartId"),role=Text(v,"role");
   const auto outcomeId=v.Find("outcomeId")?Text(v,"outcomeId"):std::string{};
   Need(outcomeId.empty()||std::all_of(outcomeId.begin(),outcomeId.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';}),"activity_identity_invalid");
   const auto prefix=std::string("activity-")+(outcomeId.empty()?"":outcomeId+"-")+role;
   const auto side=v.Find("placementSide")?Text(v,"placementSide"):std::string{};
   Need(side.empty()||side=="positive_x"||side=="negative_x"||side=="positive_z"||side=="negative_z","activity_object_side_invalid");
   Need((role=="source"||role=="destination")&&roles.insert(prefix).second,"activity_object_role_invalid");
   auto it=std::find_if(out.parts.begin(),out.parts.end(),[&](const AiVerticalStructurePart& p){return p.geometry.partId==supportId&&p.geometry.semanticRole=="floor_slab";});
   Need(it!=out.parts.end(),"activity_object_support_missing");const auto support=*it;const auto& floor=support.geometry;
   const float y=floor.position.y+floor.size.y/2,margin=c.calibratedCapsuleRadius+c.calibratedSkinWidth;
   struct Entry {std::string id;P p;float distance;};std::vector<Entry> entries;
   auto entry=[&](const std::string& id,P p){p={origin.x+p.x,origin.z-p.z};float distance=std::hypot(floor.position.x-p.x,floor.position.z-p.z);if(distance>margin)entries.push_back({id,p,distance});};
   const auto& room=rooms[roomIndex(support.roomId)];
   for(const auto& d:entryDoors)if(d.a==room.id||d.b==room.id){
    P p=d.vertical?P{d.line,(d.lo+d.hi)/2}:P{(d.lo+d.hi)/2,d.line};
    const float sign=Inside(room,p.x+(d.vertical?.01f:0),p.z+(d.vertical?0:.01f))?1.f:-1.f;
    if(d.vertical)p.x+=sign*(margin+.1f);else p.z+=sign*(margin+.1f);entry(d.id,p);
   }
   for(const auto& s:stairs){if(s.a==room.id)entry(s.id,s.start);if(s.b==room.id)entry(s.id,s.end);}
   std::sort(entries.begin(),entries.end(),[](const Entry& a,const Entry& b){return std::tie(a.distance,a.id)<std::tie(b.distance,b.id);});
   Need(!entries.empty(),"activity_object_entry_relation_missing");
   std::string rejected;
   auto sightClear=[&](P start,DirectX::XMFLOAT3 end){
    const float a[3]={start.x,y+c.calibratedCapsuleHeight*.9f,start.z},b[3]={end.x,end.y,end.z};
    for(const auto& q:out.parts){const auto& g=q.geometry;if(g.partId==supportId)continue;
     const float centre[3]={g.position.x,g.position.y,g.position.z},size[3]={g.size.x,g.size.y,g.size.z};
     float lo=0,hi=1;bool hit=true;
     for(int i=0;i<3;i++){const float delta=b[i]-a[i],min=centre[i]-size[i]/2,max=centre[i]+size[i]/2;
      if(std::abs(delta)<E){if(a[i]<min||a[i]>max){hit=false;break;}}
      else {float t0=(min-a[i])/delta,t1=(max-a[i])/delta;if(t0>t1)std::swap(t0,t1);lo=std::max(lo,t0);hi=std::min(hi,t1);if(lo>hi){hit=false;break;}}
     }if(hit){rejected="sight:"+g.partId;return false;}
    }return true;
   };
   const float offset=margin+.45f+.25f;DirectX::XMFLOAT3 centre={};P facing{};bool found=false;
   for(const auto& approach:entries){
    const P travel{(floor.position.x-approach.p.x)/approach.distance,(floor.position.z-approach.p.z)/approach.distance};float best=-1e30f;
    // A remote portal may look across a stairwell or around a corner. Derive
    // a local supported view along its approach, not a ray through the void.
    float viewDistance=std::min(2.5f,approach.distance);
    if(std::abs(travel.x)>E)viewDistance=std::min(viewDistance,(floor.size.x/2-margin-.05f)/std::abs(travel.x));
    if(std::abs(travel.z)>E)viewDistance=std::min(viewDistance,(floor.size.z/2-margin-.05f)/std::abs(travel.z));
    if(viewDistance<margin)continue;
    const P view{floor.position.x-travel.x*viewDistance,floor.position.z-travel.z*viewDistance};
    for(P dir:std::vector<P>{{1,0},{-1,0},{0,1},{0,-1}}){
     const float lateral=travel.x*dir.z-travel.z*dir.x,forward=travel.x*dir.x+travel.z*dir.z;
     // Keep the object away from the player's central silhouette and not behind
     // the interaction stance. Rotated entry relations rotate the chosen side.
     // Explicit support-face candidates are used by the shared graph solver.
     // It checks the FINAL graph's arrival edge; an entry bearing cannot do
     // that before the candidate's own collision geometry exists.
     if(!side.empty()){
      const P selected=side=="positive_x"?P{1,0}:side=="negative_x"?P{-1,0}:side=="positive_z"?P{0,1}:P{0,-1};
      if(dir.x!=selected.x||dir.z!=selected.z)continue;
     }else if(std::abs(lateral)<.5f||forward<-.15f)continue;
     const float hx=std::abs(dir.x)>.5f?.35f:.45f,hz=std::abs(dir.x)>.5f?.45f:.35f;
     DirectX::XMFLOAT3 p{floor.position.x+dir.x*offset,y,floor.position.z+dir.z*offset};
     if(std::abs(p.x-floor.position.x)+hx>floor.size.x/2-.05f||std::abs(p.z-floor.position.z)+hz>floor.size.z/2-.05f)continue;
     bool blocked=false;
     for(const auto& q:out.parts){const auto& g=q.geometry;if(g.partId==supportId)continue;
      if(g.position.y+g.size.y/2<=y+E||g.position.y-g.size.y/2>=y+1.2f)continue;
      if(std::abs(p.x-g.position.x)<g.size.x/2+hx+margin&&std::abs(p.z-g.position.z)<g.size.z/2+hz+margin){blocked=true;break;}}
     const float top=role=="source"?.84f:1.1f;
     const P localView=side.empty()?view:P{floor.position.x,floor.position.z};
     for(float edge:{-.35f,0.f,.35f})if(!sightClear(localView,{p.x-dir.z*edge,y+top,p.z+dir.x*edge})){blocked=true;break;}
     const float score=std::abs(lateral)+forward*.15f+(lateral>0?.01f:0);
     if(!blocked&&score>best){centre=p;facing=dir;best=score;found=true;}
    }if(found)break;
   }
   if(!found)throw std::runtime_error("activity_object_no_safe_placement:"+role+":"+rejected);
   auto piece=[&](const char* name,float dx,float dz,float sx,float sz,float low,float high,DirectX::XMFLOAT4 color){
    const float x=centre.x-origin.x-facing.z*dx-facing.x*dz,z=origin.z-centre.z-facing.x*dx+facing.z*dz;
    if(std::abs(facing.x)>.5f)std::swap(sx,sz);
    add(support.levelId,support.roomId,prefix,"activity_object",{x-sx/2,z-sz/2,x+sx/2,z+sz/2},y-origin.y+low,y-origin.y+high);
    auto& g=out.parts.back().geometry;g.partId=prefix+"-"+name;g.anchorPartId=supportId;g.relation="activity_object_on_support";g.color=color;
   };
   if(role=="source"){
    piece("body",0,0,.8f,.6f,0,.65f,{.30f,.16f,.06f,1});
    piece("lid",0,0,.86f,.66f,.65f,.76f,{.58f,.32f,.10f,1});
    piece("band-a",-.24f,0,.08f,.67f,.76f,.84f,{.12f,.16f,.18f,1});
    piece("band-b",.24f,0,.08f,.67f,.76f,.84f,{.12f,.16f,.18f,1});
   }else{
    piece("base",0,0,.65f,.5f,0,.12f,{.18f,.24f,.30f,1});
    piece("stand",0,0,.26f,.26f,.12f,.9f,{.30f,.16f,.06f,1});
    piece("desk",0,0,.86f,.66f,.9f,1.04f,{.36f,.20f,.09f,1});
    piece("record",0,0,.45f,.35f,1.04f,1.10f,{.88f,.82f,.56f,1});
   }
  }
  Need(roles.size()==2||roles.size()==4,"activity_object_pair_required");
  for(const auto& v:Array(root,"activityObjects",4)){
   const auto id=v.Find("outcomeId")?Text(v,"outcomeId"):std::string{};
   Need(roles.size()!=4||!id.empty(),"activity_collection_identity_required");
   const auto prefix=std::string("activity-")+(id.empty()?"":id+"-");
   Need(roles.count(prefix+"source")&&roles.count(prefix+"destination"),"activity_object_pair_required");
  }
 }
 for(const auto& t:terrainPortals){
  const auto& d=t.aperture;const auto& room=rooms[roomIndex(d.a)];const float middle=(d.lo+d.hi)/2;
  const P edge=d.vertical?P{d.line,middle}:P{middle,d.line},inside{edge.x-t.outward.x*circulation,edge.z-t.outward.z*circulation};
  const Rect throat=d.vertical?Rect{std::min(edge.x,inside.x),d.lo,std::max(edge.x,inside.x),d.hi}:Rect{d.lo,std::min(edge.z,inside.z),d.hi,std::max(edge.z,inside.z)};
  Need(Covered(room,throat),"terrain_portal_floor_throat_outside");
  AiVerticalTerrainPortal result;result.portalId=d.id;result.roomId=room.id;result.levelId=room.level;result.terrainSourceSha256=t.sourceSha256;result.roadId=t.roadId;result.padId=t.padId;result.width=d.hi-d.lo;
  result.center={origin.x+edge.x,origin.y+levels[levelIndex(room.level)].y,origin.z-edge.z};result.outwardNormal={t.outward.x,0,t.outward.z==0?0.f:-t.outward.z};float supportArea=0;
  for(const auto& p:out.parts)if(p.roomId==room.id&&p.geometry.semanticRole=="floor_slab"){
   const auto& g=p.geometry;const Rect r{g.position.x-origin.x-g.size.x/2,origin.z-g.position.z-g.size.z/2,g.position.x-origin.x+g.size.x/2,origin.z-g.position.z+g.size.z/2};
   const float dx=std::min(r.x1,throat.x1)-std::max(r.x0,throat.x0),dz=std::min(r.z1,throat.z1)-std::max(r.z0,throat.z0);
   if(dx>E&&dz>E){supportArea+=dx*dz;result.floorSupportPartIds.push_back(g.partId);}
  }
  Need(!result.floorSupportPartIds.empty()&&std::abs(supportArea-(throat.x1-throat.x0)*(throat.z1-throat.z0))<=.001f,"terrain_portal_floor_support_missing");out.terrainPortals.push_back(result);
 }
 if(ownership){
  std::map<std::string,std::string> names;std::vector<AiVerticalStructurePart> selected;
  for(auto p:out.parts)if(ownedRooms.count(p.roomId)){
   const auto id=ownership->partNamespace.empty()?p.geometry.partId:ownership->partNamespace+".vertical-part-"+std::to_string(selected.size());
   Need(names.emplace(p.geometry.partId,id).second,"vertical_owned_part_identity_duplicate");p.geometry.partId=id;selected.push_back(std::move(p));
  }
  Need(!selected.empty(),"vertical_owned_geometry_empty");
  for(auto& p:selected){const auto anchor=names.find(p.geometry.anchorPartId);if(anchor!=names.end())p.geometry.anchorPartId=anchor->second;
   else if(p.geometry.relation=="activity_object_on_support")Need(false,"vertical_owned_support_outside_partition");}
  out.parts=std::move(selected);
  out.openings.erase(std::remove_if(out.openings.begin(),out.openings.end(),[&](const AiVerticalOpening& o){return !ownedRooms.count(o.roomId);}),out.openings.end());
  out.terrainPortals.erase(std::remove_if(out.terrainPortals.begin(),out.terrainPortals.end(),[&](const AiVerticalTerrainPortal& p){return !ownedRooms.count(p.roomId);}),out.terrainPortals.end());
  for(auto& p:out.terrainPortals)for(auto& id:p.floorSupportPartIds){const auto found=names.find(id);Need(found!=names.end(),"vertical_owned_terrain_support_outside_partition");id=found->second;}
 }
 out.valid=true;return out;
}
