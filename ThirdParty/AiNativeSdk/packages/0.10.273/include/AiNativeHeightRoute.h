#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <limits>
#include <string>
#include <vector>

// Publisher-owned, bounded static-building navigation. A candidate graph grants
// no motion authority: actual geometry and every world probe must pass first.
namespace AiNativeHeightRoute {
struct Vec { float x=0,y=0,z=0; };
inline float XZ(Vec a,Vec b){return std::hypot(a.x-b.x,a.z-b.z);}
inline float Distance(Vec a,Vec b){return std::hypot(XZ(a,b),a.y-b.y);}
inline bool Finite(Vec v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
struct Part { std::string id;Vec position,size;bool ground=false;uint64_t owner=0;
 bool terrain=false,colliderSetBinding=false;float yawRadians=0; };
struct Node { Vec point;std::vector<int> supports; };
struct Edge { int a=0,b=0; };
struct Probe { int kind=0;Vec origin,delta;float distance=0,radius=0,height=0,skin=0,y=0;std::vector<int> owners; };
struct Hit { bool hit=false,penetrating=false;uint64_t owner=0;Vec position,normal; };
struct SupportResolution { uint64_t owner=0;int queries=0;bool offcenter=false;float offsetMeters=0;
 const char* reason="support_unqueried";Hit centre;std::array<Hit,4> neighbours{}; };
// Recheck a centre MISS with four real native hits in a millimetre-scale
// neighbourhood. Never override a wrong/steep hit or infer a cached contact.
// This grants no topology authority and never reuses a stale contact owner.
template<class Query>
SupportResolution ResolveSupport(Vec feet,bool grounded,float skin,uint64_t terrainOwner,float terrainNormal,Query query){
 SupportResolution out;const Hit centre=query(feet);out.centre=centre;out.queries=1;
 const auto acceptable=[&](const Hit& h){return h.hit&&h.owner&&Finite(h.position)&&Finite(h.normal)&&h.normal.y>(h.owner==terrainOwner?terrainNormal:.99f);};
 if(centre.hit){if(acceptable(centre)){out.owner=centre.owner;out.reason="centre_ground_hit";}else out.reason="centre_hit_rejected";return out;}
 out.reason="centre_ray_missed";
 if(!grounded||!terrainOwner||!std::isfinite(skin)||skin<=0)return out;
 const float d=(std::min)(.002f,skin/16);out.offsetMeters=d;int votes=0;float minY=1e9f,maxY=-1e9f;
 // A cardinal offset can stay on the same grid column that missed. Rotate
 // the ring 30 degrees: no offset lies on an X/Z axis or a 45-degree cell
 // diagonal. The radial distance and all four-hit requirements are unchanged.
 const float x=d*.8660254037844386f,z=d*.5f;
 const std::array<Vec,4> offsets{{{x,0,z},{-z,0,x},{-x,0,-z},{z,0,-x}}};
 for(size_t i=0;i<offsets.size();++i){const Vec offset=offsets[i];
  const Hit h=query({feet.x+offset.x,feet.y,feet.z+offset.z});++out.queries;
  out.neighbours[i]=h;
  if(acceptable(h)&&h.owner==terrainOwner&&std::abs(h.position.y-feet.y)<=2*skin){++votes;minY=(std::min)(minY,h.position.y);maxY=(std::max)(maxY,h.position.y);}
 }
 if(votes==4&&maxY-minY<=.005f){out.owner=terrainOwner;out.offcenter=true;out.reason="centre_miss_native_neighbourhood_verified";}
 else out.reason="centre_miss_native_neighbourhood_rejected";
 return out;
}
struct Graph {
 float radius=0,height=0,skin=0,step=0,maximumSlopeAngleDeg=50;
 bool partitionedWorld=false;
 std::vector<Part> parts;std::vector<Node> nodes;std::vector<Edge> edges;std::vector<Probe> probes;
 bool ready=false;std::string error;int checked=0;
};
inline bool ReadVec(std::istream& s,Vec& v){return bool(s>>v.x>>v.y>>v.z)&&Finite(v);}
inline bool ReadIds(std::istream& s,std::vector<int>& ids,int max){
 int n=0;if(!(s>>n)||n<0||n>max)return false;
 for(int i=0,j;i<n;++i){if(!(s>>j)||j<0||j>=max||std::find(ids.begin(),ids.end(),j)!=ids.end())return false;ids.push_back(j);}return true;
}
inline Graph Read(std::istream& s){
 Graph g;auto fail=[&](){g.error="height_graph_invalid";return g;};
 std::string magic;int version=0,np=0,nn=0,ne=0,nq=0;
 if(!(s>>magic>>version)||magic!="AINATIVE_HEIGHT_GRAPH"||(version!=1&&version!=2&&version!=3))return fail();
 if(version==3){std::string profile;if(!(s>>profile)||profile!="partitioned_world_v1")return fail();g.partitionedWorld=true;}
 if(!(s>>g.radius>>g.height>>g.skin>>g.step>>np>>nn>>ne>>nq)||
 !std::isfinite(g.radius+g.height+g.skin+g.step)||g.radius<=0||g.height<2*g.radius||g.skin<=0||g.step<=g.skin||
 np<1||np>(g.partitionedWorld?256:128)||nn<2||nn>1024||ne<1||ne>4096||nq<1||nq>4096)return fail();
 for(int i=0;i<np;++i){Part p;int ground,kind=0;if(!(s>>p.id>>ground))return fail();
 if(version>=2){if(!(s>>kind>>p.yawRadians)||(kind!=0&&kind!=1)||!std::isfinite(p.yawRadians))return fail();
 p.terrain=kind==1;p.colliderSetBinding=true;if(p.terrain&&(ground!=1||p.yawRadians!=0||p.id.rfind("Terrain.",0)!=0))return fail();}
 if(p.id.size()>160||!ReadVec(s,p.position)||!ReadVec(s,p.size)||
 p.size.x<=0||p.size.y<=0||p.size.z<=0||(ground!=0&&ground!=1))return fail();
 for(const auto& q:g.parts)if(q.id==p.id)return fail();p.ground=ground==1;g.parts.push_back(p);}
 if(g.partitionedWorld&&std::count_if(g.parts.begin(),g.parts.end(),[](const Part& p){return p.terrain;})!=1)return fail();
 for(int i=0;i<nn;++i){Node n;if(!ReadVec(s,n.point)||!ReadIds(s,n.supports,np)||n.supports.empty())return fail();
 for(int j:n.supports)if(!g.parts[j].ground)return fail();g.nodes.push_back(n);}
 for(int i=0;i<ne;++i){Edge e;if(!(s>>e.a>>e.b)||e.a<0||e.b<0||e.a>=nn||e.b>=nn||e.a==e.b)return fail();g.edges.push_back(e);}
 for(int i=0;i<nq;++i){Probe p;if(!(s>>p.kind)||p.kind<0||p.kind>3||!ReadVec(s,p.origin)||!ReadVec(s,p.delta)||
 !(s>>p.distance>>p.radius>>p.height>>p.skin>>p.y)||!std::isfinite(p.distance+p.radius+p.height+p.skin+p.y)||!ReadIds(s,p.owners,np))return fail();
 if((p.kind==0||p.kind==2)&&(p.distance<=0||std::abs(Distance(p.delta,{})-1)>.001f))return fail();
 if((p.kind==1||p.kind==3)&&(Distance(p.delta,{})<=0||std::abs(p.radius-g.radius)>.00001f||std::abs(p.height-g.height)>.00001f||std::abs(p.skin-g.skin)>.00001f))return fail();
 if(p.kind!=1&&p.owners.empty())return fail();g.probes.push_back(p);}
 std::string trailing;if(s>>trailing)return fail();return g;
}
inline bool Owns(const Graph& g,const std::vector<int>& ids,uint64_t owner){for(int i:ids)if(g.parts[i].owner==owner&&owner)return true;return false;}
template<class Bind,class Query>
bool Validate(Graph& g,float radius,float height,float skin,float step,Bind bind,Query query,float maximumSlopeAngleDeg=50){
 g.ready=false;g.checked=0;if(!g.error.empty())return false;
 if(std::abs(radius-g.radius)>.00001f||std::abs(height-g.height)>.00001f||std::abs(skin-g.skin)>.00001f||std::abs(step-g.step)>.00001f){g.error="height_calibration_mismatch";return false;}
 if(!std::isfinite(maximumSlopeAngleDeg)||maximumSlopeAngleDeg<=0||maximumSlopeAngleDeg>=90){g.error="height_slope_calibration_invalid";return false;}
 g.maximumSlopeAngleDeg=maximumSlopeAngleDeg;
 if(!bind(g.parts)){g.error="height_runtime_geometry_mismatch";return false;}
 for(const auto& p:g.probes){const Hit h=query(p);++g.checked;
 const bool owner=Owns(g,p.owners,h.owner);
 bool terrainSupport=false;for(int i:p.owners)terrainSupport=terrainSupport||(g.parts[i].terrain&&g.parts[i].owner==h.owner);
 const float supportNormal=terrainSupport?std::cos(g.maximumSlopeAngleDeg*.017453292519943295f):.99f;
 const bool ok=p.kind==1?(!h.hit&&!h.penetrating):p.kind==0?(h.hit&&owner&&std::abs(h.position.y-p.y)<=.005f&&h.normal.y>supportNormal):(h.hit&&!h.penetrating&&owner);
 if(!ok){g.error="height_world_probe_failed:"+std::to_string(g.checked-1);return false;}}
 g.ready=true;return true;
}
struct Route { bool passed=false;std::string error;std::vector<Node> points;size_t next=1; };
inline Route Plan(const Graph& g,Vec start,Vec goal){
 Route r;auto fail=[&](const char* why){r.error=why;return r;};if(!g.ready)return fail("height_preplay_not_ready");
 int a=-1,b=-1;float da=1e9f,db=1e9f;
 for(int i=0;i<int(g.nodes.size());++i){const auto p=g.nodes[i].point;
 if(std::abs(start.y-p.y)<=2*g.skin&&XZ(start,p)<da){a=i;da=XZ(start,p);}
 if(std::abs(goal.y-p.y)<=2*g.skin&&XZ(goal,p)<db){b=i;db=XZ(goal,p);}}
 // Only graph-bound endpoints; no projected or caller-invented shortcut.
 if(a<0||b<0||da>.25f||db>.01f||a==b)return fail("height_endpoint_not_bound");
 std::vector<float> costs(g.nodes.size(),std::numeric_limits<float>::infinity());
 std::vector<int> parent(g.nodes.size(),-1);std::vector<bool> closed(g.nodes.size());costs[a]=0;
 for(size_t count=0;count<g.nodes.size();++count){int n=-1;for(int i=0;i<int(costs.size());++i)if(!closed[i]&&(n<0||costs[i]<costs[n]))n=i;
 if(n<0||!std::isfinite(costs[n]))break;if(n==b)break;closed[n]=true;
 for(const auto& e:g.edges){int next=e.a==n?e.b:e.b==n?e.a:-1;if(next<0)continue;
 float c=costs[n]+Distance(g.nodes[n].point,g.nodes[next].point);if(c<costs[next]){costs[next]=c;parent[next]=n;}}}
 if(parent[b]<0)return fail("height_graph_disconnected");
 for(int n=b;n>=0;n=parent[n]){r.points.push_back(g.nodes[n]);if(n==a)break;}
 std::reverse(r.points.begin(),r.points.end());r.passed=true;return r;
}
struct Steering { bool done=false,blocked=false;Vec axis;std::string reason; };
inline Steering Tick(const Graph& g,Route& r,Vec p,bool grounded,uint64_t groundOwner,float stop){
 Steering out;auto block=[&](const char* s){out.blocked=true;out.reason=s;return out;};
 if(!r.passed||r.next>=r.points.size()||!Finite(p))return block("height_route_invalid");
 if(!grounded)return block("height_route_support_lost");
 const auto& goal=r.points.back();
 if(XZ(p,goal.point)<=stop&&std::abs(p.y-goal.point.y)<=2*g.skin&&Owns(g,goal.supports,groundOwner)){out.done=true;return out;}
 // Progress stays continuous at intermediate treads. Feet can already be on
 // the next riser because the capsule has a rounded bottom; never use this
 // transition tolerance for final arrival or permit unsupported flight.
 while(r.next+1<r.points.size()){
  const Vec a=r.points[r.next-1].point,b=r.points[r.next].point;
  const float dot=(p.x-b.x)*(b.x-a.x)+(p.z-b.z)*(b.z-a.z);
  if((XZ(p,b)<.16f||dot>=0)&&std::abs(p.y-b.y)<=g.step+2*g.skin)++r.next;else break;
 }
 const Vec a=r.points[r.next-1].point,b=r.points[r.next].point;
 const float length2=(b.x-a.x)*(b.x-a.x)+(b.z-a.z)*(b.z-a.z);
 const float t=std::clamp(((p.x-a.x)*(b.x-a.x)+(p.z-a.z)*(b.z-a.z))/(std::max)(length2,.000001f),0.f,1.f);
 if(XZ(p,{a.x+t*(b.x-a.x),p.y,a.z+t*(b.z-a.z)})>g.radius+g.skin||
 p.y<(std::min)(a.y,b.y)-2*g.skin||p.y>(std::max)(a.y,b.y)+g.step+2*g.skin)return block("height_route_corridor_lost");
 bool owner=false;for(size_t i=r.next>1?r.next-2:0;i<(std::min)(r.points.size(),r.next+2);++i)owner=owner||Owns(g,r.points[i].supports,groundOwner);
 if(!owner)return block("height_route_wrong_support");
 const float d=(std::max)(XZ(p,b),.001f);out.axis={(b.x-p.x)/d,0,(b.z-p.z)/d};return out;
}
}
