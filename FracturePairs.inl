// AI_NAV_FRACTURE_PAIRS. Local to one fracture world. Jolt still owns its
// broad phase, warm starts, manifold clipping, solver, CCD and shape casts.
// No process-wide collision-dispatch table changes.
namespace DebrisContact {
using namespace JPH;
struct Totals {
    U boxes=0,apart=0,face=0,terrain=0,above=0,other=0;
    U tests=0,missed=0,extra=0,normal=0,depth=0;
    // Count drift outside the solver's 6 mm penetration allowance separately
    // from the stricter 1 mm numerical comparison.
    U outsideSlop=0;
    float worst=0,worstGap=0,worstSpan=0,worstAlignment=0;
    void Merge(const Totals& p){
        boxes+=p.boxes;apart+=p.apart;face+=p.face;terrain+=p.terrain;above+=p.above;other+=p.other;
        tests+=p.tests;missed+=p.missed;extra+=p.extra;normal+=p.normal;depth+=p.depth;
        outsideSlop+=p.outsideSlop;
        if(p.worst>worst){
            worst=p.worst;worstGap=p.worstGap;worstSpan=p.worstSpan;worstAlignment=p.worstAlignment;
        }
    }
};
enum class Answer { General, Apart, Face };
struct Witness {
    Vec3 a,b,n;
    float depth;
};

// Jolt's box support first shrinks the box by its convex radius. If a
// support point on one such core projects inside the other core's face,
// the separating-plane lower bound and point-to-point upper bound coincide.
// The spherical radii then give both surface witnesses analytically. This
// is not valid when the cores penetrate or the nearest features are edges.
inline Answer Boxes(const BoxShape& a,const BoxShape& b,Mat44Arg ma,Mat44Arg mb,
                    const CollideShapeSettings& settings,Witness& result){
    const auto ca=ma.GetTranslation(),cb=mb.GetTranslation();
    const auto ab=cb-ca;
    const auto ra=a.GetConvexRadius(),rb=b.GetConvexRadius();
    const auto ha=a.GetHalfExtent()-Vec3::sReplicate(ra);
    const auto hb=b.GetHalfExtent()-Vec3::sReplicate(rb);
    const auto x=ma.Multiply3x3Transposed(mb.GetAxisX()).Abs();
    const auto y=ma.Multiply3x3Transposed(mb.GetAxisY()).Abs();
    const auto z=ma.Multiply3x3Transposed(mb.GetAxisZ()).Abs();
    const auto u=ma.Multiply3x3Transposed(ab);
    const auto v=mb.Multiply3x3Transposed(-ab);
    const Vec3 ga=u.Abs()-ha-(x*hb.GetX()+y*hb.GetY()+z*hb.GetZ());
    const Vec3 gb=v.Abs()-hb-Vec3(x.Dot(ha),y.Dot(ha),z.Dot(ha));
    const float da=ga.ReduceMax(),db=gb.ReduceMax();
    const float gap=std::max(da,db);
    const float limit=ra+rb+settings.mMaxSeparationDistance;
    // Do not change the contact/no-contact decision on a tolerance boundary.
    // Scale the guard with the local lengths, not the city coordinate.
    const float tolerance=.00045f+.000003f*(ha.ReduceMax()+hb.ReduceMax());
    if(gap>limit+tolerance)return Answer::Apart;
    if(!(gap>tolerance+settings.mCollisionTolerance&&gap<limit-tolerance))return Answer::General;
    // GJK also treats a gap as zero relative to its simplex size. Jolt can
    // then switch to EPA using the full boxes (sharp corners), so a rounded
    // contact is not equivalent. Every simplex point is a sum of three
    // vectors bounded by |ab|, |ha| and |hb|. Cauchy gives this upper bound.
    const float maxYSq=3.f*(ab.LengthSq()+ha.LengthSq()+hb.LengthSq());
    const float minGap=gap-tolerance;
    if(minGap*minGap<=FLT_EPSILON*maxYSq)return Answer::General;
    const bool onA=da>=db;
    const auto& ref=onA?ma:mb;
    const auto& inc=onA?mb:ma;
    const auto delta=onA?u:v;
    const auto half=onA?ha:hb;
    const auto extent=onA?hb:ha;
    const int axis=(onA?ga:gb).GetHighestComponentIndex();
    const auto n=ref.GetColumn3(axis)*(delta[axis]<0?-1.f:1.f);
    const auto local=inc.Multiply3x3Transposed(-n);
    auto support=local.GetSign()*extent;
    // Exactly parallel faces permit a continuum of supporting points.
    // Use the one nearest the reference centre on each free coordinate.
    if(local.GetX()==0||local.GetY()==0||local.GetZ()==0){
        const Vec3 centred=Vec3::sClamp(onA?v:u,-extent,extent);
        support=Vec3::sSelect(support,centred,Vec3::sEquals(local,Vec3::sZero()));
    }
    auto point=inc*support;
    const Vec3 projected=ref.Multiply3x3Transposed(point-ref.GetTranslation()).Abs()-half;
    if(projected[(axis+1)%3]>-tolerance||projected[(axis+2)%3]>-tolerance)return Answer::General;
    result.n=onA?n:-n;
    result.depth=ra+rb-gap;
    result.a=point+result.n*(onA?ra-gap:ra);
    result.b=point-result.n*(onA?rb:rb-gap);
    return Answer::Face;
}

inline void Emit(const BoxShape& a,const BoxShape& b,Mat44Arg ma,Mat44Arg mb,
                 const CollideShapeSettings& settings,CollideShapeCollector& out,
                 const ShapeFilter& filter,const Witness& contact){
    if(-contact.depth>=out.GetEarlyOutFraction())return;
    const SubShapeID root;
    if(!filter.ShouldCollide(&a,root,&b,root))return;
    CollideShapeResult hit(contact.a,contact.b,contact.n,contact.depth,root,root,
                           TransformedShape::sGetBodyID(out.GetContext()));
    if(settings.mCollectFacesMode==ECollectFacesMode::CollectFaces){
        a.GetSupportingFace(root,ma.Multiply3x3Transposed(-contact.n),Vec3::sOne(),ma,hit.mShape1Face);
        b.GetSupportingFace(root,mb.Multiply3x3Transposed(contact.n),Vec3::sOne(),mb,hit.mShape2Face);
    }
    out.AddHit(hit);
}

// A diagnostic oracle only. No results from this collector enter the live
// solver. In the visible diagnostic run both paths see identical input.
inline void Compare(const Body& a,const Body& b,Mat44Arg ma,Mat44Arg mb,
                    CollideShapeSettings settings,const ShapeFilter& filter,
                    const Witness* fast,Totals& count){
    ClosestHitCollisionCollector<CollideShapeCollector> reference;
    PhysicsSystem::sDefaultSimCollideBodyVsBody(a,b,ma,mb,settings,reference,filter);
    ++count.tests;
    if(!reference.HadHit()){count.extra+=U(fast!=nullptr);return;}
    if(!fast){++count.missed;return;}
    const auto& hit=reference.mHit;
    count.normal+=U(fast->n.Dot(hit.mPenetrationAxis.NormalizedOr(Vec3::sZero()))<.999f);
    const float delta=std::abs(fast->depth-hit.mPenetrationDepth);
    count.depth+=U(delta>.001f);
    count.outsideSlop+=U(delta>.006f);
    if(delta>count.worst){
        const auto& left=*static_cast<const BoxShape*>(a.GetShape());
        const auto& right=*static_cast<const BoxShape*>(b.GetShape());
        count.worst=delta;
        count.worstGap=left.GetConvexRadius()+right.GetConvexRadius()-fast->depth;
        count.worstSpan=std::max(left.GetHalfExtent().ReduceMax(),right.GetHalfExtent().ReduceMax());
        count.worstAlignment=std::min(ma.Multiply3x3Transposed(fast->n).Abs().ReduceMax(),
                                      mb.Multiply3x3Transposed(fast->n).Abs().ReduceMax());
    }
}
} // namespace DebrisContact
