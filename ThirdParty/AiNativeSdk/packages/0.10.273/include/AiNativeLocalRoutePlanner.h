#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

// Publisher-owned bounded same-height route search. Geometry/physics remain
// engine callbacks. A graph candidate is never proof of capsule clearance.
namespace AiNativeLocalRoute {
// Existing native route policy, now exposed to asset-entry preflight as well.
inline constexpr float ExtraClearanceMeters = 0.22f;
struct Point { float x = 0, z = 0; };
inline float Distance(Point a, Point b) { return std::hypot(a.x-b.x,a.z-b.z); }
struct Result {
    bool passed = false;
    std::string reason;
    std::vector<Point> points;
    int expanded = 0, edgeChecks = 0;
};
template<class ClearEdge>
Result Plan(Point start, Point goal, float spacing, ClearEdge clear) {
    Result result;
    if (!std::isfinite(start.x+start.z+goal.x+goal.z+spacing) || spacing < .25f || spacing > 2 || Distance(start,goal)>48) {
        result.reason="local_route_bounds_invalid"; return result;
    }
    auto edge = [&](Point a, Point b) { ++result.edgeChecks; return clear(a,b); };
    if (edge(start,goal)) { result.passed=true; result.points={start,goal}; return result; }
    // Exact goal-axis bends avoid aliasing a narrow entrance onto the coarse
    // start-relative grid. Every leg still uses the same native physics gate;
    // no clearance reduction, hidden target relocation or map-specific hint.
    for(const Point bend : {Point{start.x,goal.z}, Point{goal.x,start.z}}) {
        if(Distance(start,bend)<.0001f || Distance(bend,goal)<.0001f) continue;
        if(edge(start,bend) && edge(bend,goal)) {
            result.passed=true;result.points={start,bend,goal};return result;
        }
    }
    const int pad = static_cast<int>(std::ceil(4.0f/spacing));
    const int gx=static_cast<int>(std::round((goal.x-start.x)/spacing));
    const int gz=static_cast<int>(std::round((goal.z-start.z)/spacing));
    const int xmin=(std::min)(0,gx)-pad, xmax=(std::max)(0,gx)+pad;
    const int zmin=(std::min)(0,gz)-pad, zmax=(std::max)(0,gz)+pad;
    const int width=xmax-xmin+1, depth=zmax-zmin+1;
    if (width*depth>4096) { result.reason="local_route_grid_budget"; return result; }
    struct Node { float cost=std::numeric_limits<float>::infinity(); int parent=-1; bool closed=false; };
    std::vector<Node> nodes(width*depth);
    auto id=[&](int x,int z){return (z-zmin)*width+x-xmin;};
    auto point=[&](int i){return Point{start.x+(i%width+xmin)*spacing,start.z+(i/width+zmin)*spacing};};
    const int startId=id(0,0); nodes[startId].cost=0;
    std::vector<int> open={startId}; int found=-1;
    while(!open.empty() && result.expanded<512) {
        auto best=std::min_element(open.begin(),open.end(),[&](int a,int b){return nodes[a].cost+Distance(point(a),goal)<nodes[b].cost+Distance(point(b),goal);});
        const int current=*best; open.erase(best);
        if(nodes[current].closed) continue;
        nodes[current].closed=true; ++result.expanded;
        const Point p=point(current);
        if(Distance(p,goal)<=spacing*1.5f && edge(p,goal)){found=current;break;}
        const int cx=current%width+xmin, cz=current/width+zmin;
        for(int dz=-1;dz<=1;++dz) for(int dx=-1;dx<=1;++dx) {
            if((dx==0&&dz==0)||cx+dx<xmin||cx+dx>xmax||cz+dz<zmin||cz+dz>zmax)continue;
            const int next=id(cx+dx,cz+dz);
            const Point q=point(next); const float cost=nodes[current].cost+Distance(p,q);
            if(nodes[next].closed||cost>=nodes[next].cost)continue;
            if(!edge(p,q))continue; // diagonals also require full capsule/support proof
            nodes[next].cost=cost;nodes[next].parent=current;open.push_back(next);
        }
    }
    if(found<0){result.reason=result.expanded>=512?"local_route_search_budget":"local_route_not_found";return result;}
    std::vector<Point> reverse={goal};
    for(int i=found;i>=0;i=nodes[i].parent)reverse.push_back(point(i));
    std::reverse(reverse.begin(),reverse.end());
    // Greedy straightening is allowed only when the same native gate passes.
    result.points.push_back(start);
    for(size_t i=0;i+1<reverse.size();) {
        size_t next=i+1;
        for(size_t j=reverse.size()-1;j>i+1;--j) if(edge(reverse[i],reverse[j])){next=j;break;}
        result.points.push_back(reverse[next]);i=next;
    }
    result.passed=true;return result;
}
}
