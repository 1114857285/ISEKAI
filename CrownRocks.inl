// AI_NAV_CROWN_ROCKS. Exposed shelves on the inside faces of the two
// watersheds. The height field itself carries the full mountain silhouette.
namespace Districts {
using CrownCity::Plan;
void Hills(Plan& p) {
    // A trace follows a band of exposed rock. Neighbouring bands at the
    // same northing are separated in X. Leave the settlements below clear.
    struct Trace { float x0,z0,x1,z1; };
    static constexpr Trace traces[]={
        {-1140,-811,-1062,-670},{-1036,-640,-1081,-494},
        {-1164,-610,-1175,-540},{-1048,-462,-1017,-369},
        {-1216,-353,-1110,-215},{-1057,-302,-1040,-227},
        {-1134,-190,-1092,-65},{-1035,-53,-1104,42},
        {-1082,90,-1010,144},{-1117,182,-1052,285},
        {-1017,306,-1046,425},{-1147,318,-1152,379},
        {-1017,446,-1060,576},{-1087,590,-1120,680},
        {-1156,700,-1040,860},{-1040,920,-1119,1087},
        {-1205,945,-1241,1120},
        {1094,-808,1150,-710},{1045,-669,1029,-538},
        {1102,-523,1080,-420},{1036,-393,1100,-280},
        {1134,-177,1218,26},{1291,49,1308,156},
        {1125,182,1104,384},{1197,332,1144,461},
        {1014,491,1030,581},{1071,602,1096,773},
        {1184,695,1168,817},{1144,851,1095,954},
        {1166,991,1190,1112},{1274,1013,1256,1191}
    };
    const auto& terrain=p.terrain;
    auto pick=[](unsigned k){return float(Fracture::Hash(k)&65535u)/65535.f;};
    unsigned seed=57911;
    for (const auto& run:traces) {
        const float side=run.x0<0?-1.f:1.f;
        float start=run.z0;
        while (start+9.f<=run.z1) {
            seed=Fracture::Hash(seed+371);
            const float end=std::min(run.z1,start+10.f+7.f*pick(seed));
            const float z=.5f*(start+end),length=end-start;
            start=end;
            const float f=(z-run.z0)/(run.z1-run.z0);
            const float x=run.x0+f*(run.x1-run.x0);
            const float deep=9.5f+5.5f*pick(seed+2);
            float best=0,front=0,foot=0,top=0;
            // Sample both edges along the whole shelf. Prefer ledges that
            // cross the slope, with the rear lip buried and no exposed sole.
            for (float offset:{0.f,-4.f,4.f,-9.f,9.f,-15.f,15.f}) {
                const float nose=x+side*offset;
                const float centre=terrain.Sample(nose+.5f*side*deep,z);
                float low=centre,high=-1.e5f,back=1.e5f;
                for (int j=-3;j<=3;++j) {
                    const float b=z+length*(j/6.f);
                    const float h=terrain.Sample(nose,b);
                    low=std::min(low,h);
                    high=std::max(high,h);
                    back=std::min(back,terrain.Sample(nose+side*deep,b));
                }
                const float cap=std::min({centre+2.f,back-.9f,low+std::min(14.f,.94f*length)});
                if (cap<high+1.f || cap<low+5.5f || centre<low+3.f || centre>low+18.f) continue;
                const float score=cap-low-.44f*(high-low)-.15f*std::abs(offset);
                if (score>best) {
                    best=score;front=nose;foot=low-2.15f;top=cap;
                }
            }
            if (best<=0) continue;
            const float centreX=front+.5f*side*deep;
            const auto site=p.SiteAt(CrownCity::Use::Rock,{centreX,foot,z});
            // Material 2 follows the persistent bedding in fracture_skin.
            // Keep the split cap and its foot on one structural site.
            const float light=.35f+.43f*pick(seed+3)+.20f*f;
            const Fracture::V slate{.076f,.073f,.072f},ochre{.342f,.254f,.171f};
            const auto tint=slate*(1-light)+ochre*light;
            CrownCity::Material stone{tint,0,.91f,2.f,2.71f};
            const float height=top-foot;
            const bool ledge=pick(seed+10)<.46f;
            // The existing corner shader scales vertical offsets by thickness.
            // Match that scale across the joint to avoid a hovering upper lip.
            const float split=height>10.f && pick(seed+4)<.76f?height*.5f:0.f;
            const float bearing=height-split;
            p.Add(site,{centreX,foot+.5f*bearing,z},{deep,bearing,length},stone,3.25f);
            if (split>0) {
                // Short ledges rely on their lower bearing. Recessed beds
                // can retain a second support at the slope behind the seam.
                const float reach=ledge?1.55f+.37f*pick(seed+6):.28f+1.04f*pick(seed+6);
                const float depth=ledge?std::max(4.2f,deep*(.235f+.094f*pick(seed+7))):
                                       deep*(.69f+.19f*pick(seed+7));
                const float width=length*(ledge?.56f+.19f*pick(seed+8):.75f+.24f*pick(seed+8));
                stone.rgb=tint*(.90f+.23f*pick(seed+9));
                p.Add(site,{front+side*(.5f*depth-reach),top-.5f*split,z},
                      {depth,split,width},stone,3.25f);
            }
        }
    }
}
} // namespace Districts
