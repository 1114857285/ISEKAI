#include "../../FallbackSpatialQueryWork.h"
#include "../../IsekaiCastleSceneGeometry.h"

#include <cstdio>
#include <cstdint>

namespace {
using namespace FallbackSpatialQueryWork;
unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("fallback query error line %d: %s\n",__LINE__,#x); return false; } } while(false)
struct Body { Point center, half; };

bool Intersects(const Body& b,const Query& q) {
	for (unsigned i=0;i<3;++i) {
		if (q.minimum[i]>double(b.center[i])+b.half[i] || q.maximum[i]<double(b.center[i])-b.half[i]) return false;
	}
	return true;
}

bool RecordedOrderMatchesDense() {
	// Distinct spatial batches, full visit size, far-from-origin like the
	// castle. Each group also includes very short limbs near an edge.
	std::array<Body,240> bodies{};
	OrderedBodyBlocks blocks;
	for (unsigned i=0;i<bodies.size();++i) {
		const int team=i/120;
		const int batch=(i%120)/8;
		const float x=8120.f+float(-40+8*(batch%5))+float(i%8)*.36f;
		const float z=-40.f+float(17*team+8*(batch/5))+float(i%8)*.127f;
		bodies[i]={{x,2.1f+float(i%3)*.90f,z},{i%7==0 ? .0001f : .32f,.92f,.34f}};
		blocks.Add(bodies[i].center,bodies[i].half,1u);
	}
	std::uint64_t oldWork=0,newWork=0;
	for (unsigned i=0;i<2000;++i) {
		const auto& goal=bodies[i%bodies.size()];
		const Point at{goal.center[0]+float(int(i%7)-3)*.12f,goal.center[1]+1.2f,
			goal.center[2]+float(int(i%9)-4)*.13f};
		const Point toward{at[0]+(i%2 ? .4f : 0.f),at[1]-2.3f,at[2]};
		const auto q=Bounds(at,toward,{i%2 ? .34f : 0.f,.10f,i%2 ? .31f : 0.f});
		std::vector<std::size_t> wanted, seen;
		for (std::size_t j=0;j<bodies.size();++j) {
			++oldWork;
			if (Intersects(bodies[j],q)) wanted.push_back(j);
		}
		std::size_t previous=0;
		bool seenFirst=false, sorted=true;
		blocks.ForEach(q,bodies.size(),~0u,[&](std::size_t j) {
			sorted=sorted && (!seenFirst || previous<j);
			seenFirst=true;
			previous=j;
			++newWork;
			if (Intersects(bodies[j],q)) seen.push_back(j);
		});
		CHECK(sorted && wanted==seen);
	}
	CHECK(newWork<oldWork/4u);
	std::printf("Candidate visits for 2,000 synthetic queries: %llu -> %llu; not a scene timing result.\n",
		static_cast<unsigned long long>(oldWork),static_cast<unsigned long long>(newWork));
	return true;
}

bool FailOpenAndRefresh() {
	const auto inf=std::numeric_limits<float>::infinity();
	const auto veryLarge=(std::numeric_limits<float>::max)();
	OrderedBodyBlocks b;
	for (unsigned i=0;i<32;++i) b.Add({i==9 ? inf : (i==22 ? veryLarge : 500.f),50.f,500.f},{.2f,.2f,.2f},1u);
	const auto farQuery=Bounds({0,0,0},{1,1,1},{.1f,.1f,.1f});
	std::vector<std::size_t> seen;
	b.ForEach(farQuery,32,~0u,[&](auto ix){seen.push_back(ix);});
	CHECK(seen.size()==16 && seen.front()==8 && seen.back()==23);
	seen.clear();
	b.ForEach(Bounds({inf,0,0},{0,0,0},{}),32,~0u,[&](auto ix){seen.push_back(ix);});
	CHECK(seen.size()==32);
	seen.clear();
	b.Clear();
	for (unsigned i=0;i<33;++i) b.Add({i==32 ? 0.f : 500.f,0,0},{.1f,.1f,.1f},1u);
	b.ForEach(farQuery,33,~0u,[&](auto ix){seen.push_back(ix);});
	CHECK(seen.size()==1 && seen.front()==32);
	seen.clear();
	b.ForEach(farQuery,20,~0u,[&](auto ix){seen.push_back(ix);});
	CHECK(seen.size()==20);
	return true;
}

bool RoleIndexKeepsEligibleOrdinalsAndRejectsCrowd() {
	constexpr std::uint32_t support=1u,wall=1u<<1,character=1u<<3,other=1u<<30;
	const auto inf=(std::numeric_limits<float>::infinity)();
	OrderedBodyBlocks b;
	std::array<Body,512> bodies{};
	std::array<std::uint32_t,bodies.size()> roles{};
	for (std::size_t i=0;i<bodies.size();++i) {
		const auto x=8120.f+float(int(i%9)-4)*.19f;
		const auto z=float(int(i%15)-7)*.17f;
		bodies[i]={{x,8.4f,z},{.48f,.25f,.48f}};
		roles[i]=i>=240 ? character : i%29==0 ? support : i%7==0 ? other : wall;
		b.Add(bodies[i].center,bodies[i].half,roles[i]);
	}
	std::uint64_t legacySupportWork=0,indexedSupportWork=0;
	for (unsigned q=0;q<600;++q) {
		const auto origin=bodies[q%bodies.size()].center;
		const auto box=Bounds(origin,{origin[0],origin[1]-.26f,origin[2]},{});
		for (const auto mask:{0u,support,wall,character,other,support|wall,support|character|other,~0u}) {
			std::vector<std::size_t> expected,actual;
			b.ForEach(box,bodies.size(),~0u,[&](auto i) {
				if (mask==support) ++legacySupportWork;
				if (Intersects(bodies[i],box) && (roles[i]&mask)) expected.push_back(i);
			});
			b.ForEach(box,bodies.size(),mask,[&](auto i) {
				if (mask==support) {
					++indexedSupportWork;
					if (roles[i]!=support) actual.push_back(bodies.size());
				}
				if (Intersects(bodies[i],box) && (roles[i]&mask)) actual.push_back(i);
			});
			CHECK(actual==expected);
		}
	}
	CHECK(indexedSupportWork>0 && indexedSupportWork<legacySupportWork/10u);
	std::printf("Support candidates in 600 crowded author probes: %llu -> %llu, exact ordered eligible geometry unchanged.\n",
		static_cast<unsigned long long>(legacySupportWork),static_cast<unsigned long long>(indexedSupportWork));
	// An invalid bounds block fails open for roles it really contains, and no
	// role metadata or ordinal from a prior publication survives Clear().
	b.Clear();
	for (unsigned i=0;i<33;++i) b.Add({i==2 ? inf : 500.f,0,0},{.1f,.1f,.1f},i==2 ? support : character);
	std::vector<std::size_t> seen;
	b.ForEach(Bounds({}, {}, {}),33,support,[&](auto i){seen.push_back(i);});
	CHECK((seen==std::vector<std::size_t>{2}));
	seen.clear();
	b.Clear();
	for (unsigned i=0;i<33;++i) b.Add({}, {}, i==32 ? support : wall);
	b.ForEach(Bounds({}, {}, {}),33,support,[&](auto i){seen.push_back(i);});
	CHECK((seen==std::vector<std::size_t>{32}));
	return true;
}

bool OnlyOneElevationPerVerticalQuery() {
	CHECK(IsExactDownwardUnit({0.f,-1.f,-0.f}));
	CHECK(IsExactDownwardUnit({-0.f,-1.f,0.f}));
	CHECK(!IsExactDownwardUnit({.00001f,-1.f,0.f}));
	CHECK(!IsExactDownwardUnit({0.f,1.f,0.f}));
	CHECK(!IsExactDownwardUnit({0.f,std::nextafter(-1.f,0.f),0.f}));
	CHECK(!IsExactDownwardUnit({0.f,-2.f,0.f}));
	CHECK(!IsExactDownwardUnit({0.f,-1.f,std::numeric_limits<float>::quiet_NaN()}));
	CHECK(!IsExactDownwardUnit({0.f,-std::numeric_limits<float>::infinity(),0.f}));
	unsigned reads=0;
	const auto sample=[&](float x,float z,float& h){++reads; if(x>8200.f) return false; h=x*.04f+z*.02f;return true;};
	HeightColumn vertical(0.f,-0.f,true);
	float expected=0;
	CHECK(sample(8120.f,12.6f,expected));
	for (unsigned i=0;i<26;++i) {
		float h=-1;
		CHECK(vertical.Sample(sample,8120.f,12.6f,h) && h==expected);
	}
	CHECK(reads==2);
	HeightColumn angled(.00001f,0.f,true);
	for (unsigned i=0;i<20;++i) {
		float h=-1;
		const float at=8119.f+float(i)*.051f;
		CHECK(angled.Sample(sample,at,12.6f,h) && h==at*.04f+12.6f*.02f);
	}
	CHECK(reads==22);
	HeightColumn outside(0.f,0.f,true);
	float sentry=-10.f;
	CHECK(!outside.Sample(sample,8240.f,12.6f,sentry) && sentry==-10.f);
	CHECK(!outside.Sample(sample,8240.f,12.6f,sentry) && sentry==-10.f && reads==23);
	HeightColumn legacy(0.f,0.f,false);
	CHECK(legacy.Sample(sample,8120.f,12.6f,sentry) && sentry==expected);
	CHECK(legacy.Sample(sample,8120.f,12.6f,sentry) && reads==25);
	return true;
}

bool OrderedGroupsPreserveEveryCandidate() {
	constexpr std::uint32_t support=1u,wall=2u,actor=8u,moving=16u,dynamic=32u;
	constexpr auto blockers=wall|moving|dynamic;
	OrderedBodyBlocks index(blockers);
	std::size_t oldWork=0,newWork=0;
	const auto compare=[&](std::size_t count,const Query& q,std::uint32_t role) {
		OrderedBodyBlocks::Work oldStats,newStats;
		std::vector<std::size_t> oldOrder,newOrder;
		index.ForEach(q,count,role,[&](auto i) { oldOrder.push_back(i); },&oldStats,false);
		index.ForEach(q,count,role,[&](auto i) { newOrder.push_back(i); },&newStats);
		oldWork+=oldStats.leafTests;
		newWork+=newStats.leafTests+newStats.groupTests;
		return oldOrder==newOrder && oldStats.candidates==oldOrder.size() && newStats.candidates==newOrder.size() &&
			oldStats.eligibleBlocks==newStats.eligibleBlocks && newStats.leafTests<=oldStats.leafTests;
	};
	for (unsigned generation=0;generation<10;++generation) {
		index.Clear();
		for (std::size_t i=0;i<481;++i) {
			const Point center={8100.f+float(int(i/32)-7)*25.f+float(i%8)*.332f,9.f+float(i%3),-32.f+float(i%8)*.67f+float(generation)*.05f};
			const float atypical=std::numeric_limits<float>::quiet_NaN();
			const Point half={(generation%3u==1u && i==81) ? atypical : .39f,.53f,.27f};
			const std::uint32_t role=(i/8)%4==1 ? actor : i%8<3 ? support : (i%3==0 ? wall : moving);
			index.Add(center,half,role);
			if (i>=63 && (i%7==0 || i%8==7)) {
				for (auto mask:{support,blockers,actor,support|wall}) {
					const Point start={center[0]+.24f,center[1]+.52f,center[2]};
					CHECK(compare(i+1,Bounds(start,{start[0],start[1]-.26f,start[2]},{.34f,0.f,.28f}),mask));
					if (i%13==0) CHECK(compare(i+1,Query{},mask));
				}
			}
		}
		const float huge=(std::numeric_limits<float>::max)();
		CHECK(compare(481,Bounds({}, {}, {huge,.4f,.4f}),support));
		CHECK(compare(480,Bounds({}, {}, {}),blockers));
	}
	CHECK(newWork<oldWork);
	std::printf("Grouped candidates preserve exact ordered slots; synthetic bound checks %zu -> %zu.\n",oldWork,newWork);
	return true;
}

bool CloudbreakAuthoredGeometryCandidateParity() {
	using namespace IsekaiCastleMap;
	const auto role=[](PhysicsColliderRole r) { return 1u<<static_cast<unsigned>(r); };
	const auto floor=role(PhysicsColliderRole::Ground);
	const auto blockers=role(PhysicsColliderRole::Wall)|role(PhysicsColliderRole::Kinematic)|role(PhysicsColliderRole::DynamicPlaceholder);
	const auto geometry=Geometry::Describe(IsekaiSiegeTestMaps::Map::Original);
	OrderedBodyBlocks index(blockers);
	std::size_t count=0;
	for (const auto& p:geometry.primitives) {
		if (!p.hasCollider) continue;
		// Ordered box recipe only; heightfields, live actors and moving works
		// are deliberately outside this offline catalogue comparison.
		CHECK(p.colliderShape==EcsColliderShape::Box && p.rotationEulerRadians.x==0.f &&
			p.rotationEulerRadians.y==0.f && p.rotationEulerRadians.z==0.f);
		index.Add({p.position.x,p.position.y,p.position.z},{p.scale.x*.5f,p.scale.y*.5f,p.scale.z*.5f},role(p.colliderRole));
		++count;
	}
	CHECK(count>=32);
	std::array<OrderedBodyBlocks::Work,2> previous{},tested{};
	std::vector<std::size_t> oldOrder,newOrder;
	for (float y:{kCourtY,kWallWalkY}) for (int row=0;row<36;++row) for (int column=0;column<132;++column) {
		const FallbackSpatialQueryWork::Point start={kWorldOriginX-32.75f+float(column)*.5f,y,-5.2f+float(row)*.35f};
		const std::array<Query,2> samples={FallbackSpatialQueryWork::Bounds({start[0],y+.12f,start[2]},{start[0],y-.14f,start[2]},{}),
			FallbackSpatialQueryWork::Bounds({start[0],y+.9f,start[2]},{start[0]+.035f,y+.9f,start[2]-.018f},{.34f,.9f,.34f})};
		for (std::size_t i=0;i<samples.size();++i) {
			oldOrder.clear(); newOrder.clear();
			const auto mask=i==0 ? floor : blockers;
			index.ForEach(samples[i],count,mask,[&](auto id) { oldOrder.push_back(id); },&previous[i],false);
			index.ForEach(samples[i],count,mask,[&](auto id) { newOrder.push_back(id); },&tested[i]);
			CHECK(oldOrder==newOrder);
		}
	}
	for (std::size_t i=0;i<2;++i) std::printf("Cloudbreak authored static %s: %zu boxes, 9504 query positions, leaf=%zu -> %zu plus %zu parent checks, %zu identical candidates.\n",
		i==0 ? "ground" : "blockers",count,previous[i].leafTests,tested[i].leafTests,tested[i].groupTests,tested[i].candidates);
	return true;
}

bool BlockerUnionSkipsIneligibleSlotsWithoutChangingBounds() {
	constexpr std::uint32_t ground=1u, wall=2u, kinematic=16u, dynamic=32u, actor=8u;
	constexpr std::uint32_t blockers=wall|kinematic|dynamic;
	OrderedBodyBlocks old, indexed{blockers};
	std::array<Body,240> bodies{};
	std::array<std::uint32_t,bodies.size()> roles{};
	for (std::size_t i=0;i<bodies.size();++i) {
		const auto slot=i%8, group=i/8;
		const auto x=8100.f+float(group)*.8f;
		bodies[i]={{slot==0 ? 8110.f : x,8.4f,slot==0 ? 0.f : 2.f},{slot==0 ? 100.f : .41f,.35f,.42f}};
		roles[i]=slot==0 ? ground : slot==3 ? wall : slot==4 ? kinematic : slot==5 ? dynamic : actor;
		old.Add(bodies[i].center,bodies[i].half,roles[i]);
		indexed.Add(bodies[i].center,bodies[i].half,roles[i]);
	}
	std::uint64_t before=0,after=0;
	for (unsigned n=0;n<600;++n) {
		const Point at{8100.f+float(n%120)*.193f,8.41f,1.77f};
		const auto query=Bounds(at,{at[0]+.15f,at[1],at[2]-.03f},{.38f,.9f,.38f});
		std::vector<std::size_t> expected, actual, oldEligible, indexedEligible;
		old.ForEach(query,bodies.size(),blockers,[&](auto i){
			++before;
			if (roles[i]&blockers) {
				oldEligible.push_back(i);
				if (Intersects(bodies[i],query)) expected.push_back(i);
			}
		});
		indexed.ForEach(query,bodies.size(),blockers,[&](auto i){
			++after;
			indexedEligible.push_back(i);
			if (Intersects(bodies[i],query)) actual.push_back(i);
		});
		CHECK(!expected.empty() && actual==expected && indexedEligible==oldEligible);
	}
	CHECK(after>0 && after*2<before);
	std::printf("Blocker candidates in 600 mixed-body probes: %llu -> %llu, same ordered eligible hits.\n",
		static_cast<unsigned long long>(before),static_cast<unsigned long long>(after));
	indexed.Clear();
	const auto inf=(std::numeric_limits<float>::infinity)();
	for (unsigned i=0;i<33;++i) indexed.Add({i==4 || i==11 ? inf : 500.f,0,0},{.1f,.1f,.1f},
		i==0 ? wall : i==4 ? ground : i==11 ? kinematic : i==12 ? dynamic : actor);
	std::vector<std::size_t> actual;
	indexed.ForEach(Bounds({}, {}, {}),33,blockers,[&](auto i){actual.push_back(i);});
	CHECK((actual==std::vector<std::size_t>{0,11,12})); // even an ineligible invalid box keeps legacy fail-open
	actual.clear();
	indexed.ForEach(Bounds({inf,0,0}, {}, {}),33,blockers,[&](auto i){actual.push_back(i);});
	CHECK((actual==std::vector<std::size_t>{0,11,12}));
	actual.clear();
	indexed.ForEach(Bounds({}, {}, {}),20,blockers,[&](auto i){actual.push_back(i);});
	CHECK(actual.size()==20 && actual.front()==0 && actual.back()==19);
	return true;
}

bool SinglePassKeepsTheOldHitOrder() {
	const auto none=(std::numeric_limits<float>::max)();
	const auto nan=(std::numeric_limits<float>::quiet_NaN)();
	struct Hit { float depth, distance; };
	std::array<Hit,16> hits{};
	for (unsigned trial=0;trial<50000;++trial) {
		const bool sweep=trial%11!=0;
		for (std::size_t i=0;i<hits.size();++i) {
			const auto sample=static_cast<std::uint32_t>((trial+38047u)*(1103515245u+i*14791u)+i*12345u);
			hits[i]={trial%3==0 || (sample>>28)>3 ? none : float((sample>>20)%8+1),
				(sample>>30)==0 ? none : float((sample>>16)%8)};
		}
		hits[2]={nan,nan};
		std::size_t old=hits.size(),combined=hits.size();
		float depth=none,distance=none;
		for (std::size_t i=0;i<hits.size();++i) if (hits[i].depth<depth) { depth=hits[i].depth; old=i; }
		const bool oldInitial=old<hits.size();
		if (!oldInitial && sweep)
			for (std::size_t i=0;i<hits.size();++i) if (hits[i].distance<distance) { distance=hits[i].distance; old=i; }
		SweepFirstContact first;
		for (std::size_t i=0;i<hits.size();++i)
			if (first.TryInitial(hits[i].depth) || (sweep && first.TryTravel(hits[i].distance))) combined=i;
		CHECK(combined==old && first.HasInitial()==oldInitial);
		CHECK(oldInitial ? first.InitialDepth()==depth : first.TravelDistance()==distance);
	}
	return true;
}

bool PreparedBodyBoundsMatchOriginalFloatAndDoubleChecks() {
	const auto old=[](const Query& query,Point center,Point half) {
		if (!query.finite || !Finite(center) || !Finite(half)) return true;
		for (unsigned axis=0;axis<3;++axis) {
			const float expanded=half[axis]+query.queryHalf[axis];
			if (!std::isfinite(center[axis]-expanded) || !std::isfinite(center[axis]+expanded)) return true;
		}
		for (unsigned axis=0;axis<3;++axis) {
			const double c=center[axis],h=half[axis];
			const double pad=8.0*std::numeric_limits<float>::epsilon()*(std::fabs(c)+std::fabs(h)+1.0);
			if (query.maximum[axis]<c-h-pad || query.minimum[axis]>c+h+pad) return false;
		}
		return true;
	};
	const float huge=(std::numeric_limits<float>::max)(), inf=(std::numeric_limits<float>::infinity)();
	const float nan=(std::numeric_limits<float>::quiet_NaN)();
	const auto check=[&](Point center,Point half,const Query& query) {
		return SweepBodyBroadBounds::Prepare(center,half).MayTouch(query,center,half)==old(query,center,half);
	};
	unsigned kept=0,rejected=0;
	for (unsigned i=0;i<60000;++i) {
		const float place=i%3==0 ? 8100.f : i%3==1 ? -8100.f : 0.f;
		const Point center{place+float(i%333)*.37f,8.4f+float(i%17)*.18f,float(i%123)*.192f};
		const Point half{i%29==0 ? 0.f : .21f,.9f,.37f};
		const Point at{center[0]+float(int(i%31)-15)*.08f,center[1],center[2]+float(int(i%101)-50)*.031f};
		const auto q=Bounds(at,{at[0]+float(i%11)*.011f,at[1]-.02f,at[2]-.034f},{.32f,.4f,.32f});
		CHECK(check(center,half,q));
		if (old(q,center,half)) ++kept; else ++rejected;
	}
	CHECK(kept>10000 && rejected>10000);
	const Point half{.25f,.5f,.3f};
	const auto nearby=Bounds({8100.f,8.4f,1.f},{8100.01f,8.4f,1.f},{.31f,.7f,.31f});
	for (float atypical : {-huge,huge*.7f,huge,inf,nan}) {
		CHECK(check({atypical,0,0},half,nearby));
		CHECK(check({8100.f,8.4f,0},{atypical,.3f,.3f},nearby));
		CHECK(check({atypical,0,0},{huge,.3f,.3f},nearby));
		CHECK(check({atypical,0,0},half,Bounds({}, {}, {atypical,.3f,.3f})));
	}
	const Point edge{8100.f,8.4f,1.f};
	const auto prepared=SweepBodyBroadBounds::Prepare(edge,half);
	Query touching=nearby;
	touching.minimum[0]=prepared.high[0];
	CHECK(check(edge,half,touching) && prepared.MayTouch(touching,edge,half));
	touching.minimum[0]=std::nextafter(touching.minimum[0],std::numeric_limits<double>::infinity());
	CHECK(check(edge,half,touching) && !prepared.MayTouch(touching,edge,half));
	return true;
}
}

int main() {
	if (!RecordedOrderMatchesDense() || !FailOpenAndRefresh() || !OnlyOneElevationPerVerticalQuery() || !OrderedGroupsPreserveEveryCandidate() ||
		!RoleIndexKeepsEligibleOrdinalsAndRejectsCrowd() || !BlockerUnionSkipsIneligibleSlotsWithoutChangingBounds() ||
		!CloudbreakAuthoredGeometryCandidateParity() ||
		!SinglePassKeepsTheOldHitOrder() || !PreparedBodyBoundsMatchOriginalFloatAndDoubleChecks()) return 1;
	std::printf("%u pure broad-phase and sample reuse checks passed. No engine, physics bodies or scenes executed.\n",checks);
}
