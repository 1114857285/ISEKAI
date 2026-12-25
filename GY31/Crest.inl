// Title costume only. Keep the target's actual chest/head/arm bind axes.
// Baked slices use the body part's existing skin weight, never the player rig.
struct Tier {float level,depth,width,lift=0,drift=0;};
using Swatch=V3;
void layer(const Influence& joint,Swatch dye,float metal,float side,float ahead,
        std::initializer_list<Tier> rings,int segments=12,float rotation=0){
    auto orient=[&](const Tier& t,float a){
        float v=cosf(a),u=sinf(a);
        float x=-t.depth*v+ahead+t.drift,z=t.width*u+side;
        return V3{1.08f+.995f*x+.1f*z,t.level+t.lift*std::max(v,0.f),-.03f+.995f*z-.1f*x};
    };
    for(auto i=rings.begin()+1;i!=rings.end();++i){
        for(int k=0;k<segments;k++){
            float a=k*XM_2PI/segments+rotation,b=a+XM_2PI/segments;
            V3 corners[]={orient(i[-1],a),orient(i[-1],b),orient(*i,b),orient(*i,a)};
            // Derive hard-edged normals from a non-degenerate side.
            V3 n=unit(cross(corners[1]-corners[3],corners[2]-corners[0]));
            auto start=unsigned(vertices.size());
            for(unsigned j=0;j<4;j++){
                Vertex v{};
                v.pos=corners[j];v.normal=n;v.color={dye.x,dye.y,dye.z,1};
                v.uv={(k+(j==1||j==2?1.f:0.f))/segments,v.pos.y};
                v.extra={12,-1,metal,2};
                vertices.push_back(v);links.push_back(joint);
            }
            for(auto q:{0,1,2,0,2,3})indices.push_back(start+q);
        }
    }
}
bool dressOpponent(const std::string& name,const Influence& joint){
    const V3 dusk{.047f,.051f,.094f},ink{.012f,.008f,.028f},storm{.16f,.195f,.28f},
        copper{.76f,.245f,.069f},sunset{1,.586f,.14f},plum{.25f,.017f,.036f};
    auto part=[&](const char* n){return name.find(n)!=std::string::npos;};
    auto plate=[&](V3 dye,std::initializer_list<Tier> rows,float kind=4.f,int sides=12){
        layer(joint,dye,kind,0,0,rows,sides);
    };
    if(part("Skull")){
        plate(ink,{{1.945f,.06f,.08f},{2.05f,.21f,.18f},{2.3f,.236f,.217f},{2.44f,.125f,.14f}});
        plate(dusk,{{1.96f,.165f,.16f},{2.13f,.276f,.224f,-.034f},{2.17f,.278f,.23f,-.04f}});
        plate(copper,{{2.15f,.28f,.23f,-.044f},{2.176f,.28f,.23f,-.04f}});
        plate({1,.067f,.016f},{{2.181f,.24f,.223f,-.018f},{2.205f,.242f,.225f,-.02f}},8);
        plate(storm,{{2.25f,.275f,.245f,-.045f},{2.36f,.25f,.247f},{2.45f,.185f,.209f},{2.5f,.084f,.093f},{2.5f,0,0}});
        plate(copper,{{2.24f,.284f,.25f,-.044f},{2.283f,.279f,.249f,-.044f}});
        plate(sunset,{{2.228f,.289f,.252f,-.044f},{2.243f,.285f,.252f,-.044f}});
        plate(copper,{{2.164f,.282f,.012f},{2.33f,.294f,.036f},{2.474f,.194f,.035f},{2.532f,.07f,.017f},{2.55f,0,0}},4,8);
        for(float side:{-1.f,1.f}){
            layer(joint,dusk,4,.198f*side,.087f,{{1.94f,.065f,.038f},{2.09f,.129f,.06f},{2.28f,.13f,.062f}},8);
            layer(joint,copper,4,.209f*side,.067f,{{2.138f,.118f,.057f},{2.166f,.128f,.067f},{2.296f,.116f,.049f}},8);
        }
    }else if(part("Tunic")){
        plate(dusk,{{1.16f,.16f,.207f},{1.39f,.19f,.24f},{1.77f,.233f,.32f},
            {1.86f,.192f,.31f},{1.925f,.136f,.142f},{1.925f,0,0}});
        for(int i=0;i<3;++i){
            float y=1.27f+i*.095f,x=.208f+.009f*i,z=.256f+.018f*i;
            plate(storm,{{y,x,z,-.043f},{y+.083f,x+.003f,z+.014f,-.04f},{y+.092f,x-.012f,z-.002f,-.044f}});
            plate(i==0?copper:ink,{{y-.014f,x,z,-.043f},{y+.004f,x+.004f,z+.002f,-.043f}});
        }
        plate(copper,{{1.545f,.24f,.306f,-.076f},{1.59f,.25f,.325f,-.059f}});
        plate(storm,{{1.57f,.253f,.324f,-.067f},{1.739f,.266f,.355f,-.026f},
            {1.868f,.209f,.336f},{1.908f,.165f,.177f}});
        plate(copper,{{1.81f,.25f,.36f,-.077f},{1.851f,.226f,.352f,-.082f}});
        plate(sunset,{{1.855f,.226f,.35f,-.083f},{1.865f,.219f,.349f,-.081f}});
        layer(joint,copper,4,0,-.239f,{{1.48f,.026f,.01f},{1.717f,.065f,.12f},{1.85f,.025f,0}},4);
        chest=joint.joint[0];
        layer(joint,plum,0,0,-.282f,{{1.6f,0,0},{1.717f,.044f,.074f},{1.809f,0,0}},4);
        plate(plum,{{1.851f,.165f,.204f},{1.912f,.196f,.23f},{1.981f,.153f,.158f},{1.981f,0,0}},0);
    }else if(part("ShoulderL")||part("ShoulderR")){
        float s=part("ShoulderL")?-.469f:.469f;
        layer(joint,dusk,4,s,0,{{1.609f,.22f,.195f},{1.876f,.216f,.201f},
                {1.972f,.116f,.109f},{1.983f,0,0}},10);
        layer(joint,copper,4,s,0,{{1.685f,.247f,.23f},{1.732f,.254f,.236f},
                {1.76f,.242f,.222f}},10);
        layer(joint,storm,4,s,0,{{1.751f,.257f,.235f},{1.899f,.219f,.21f},
                {1.98f,.12f,.125f},{1.99f,0,0}},10);
        layer(joint,sunset,4,s,0,{{1.74f,.257f,.236f},{1.756f,.255f,.236f}},10);
    }else if(part("Pelvis")){
        plate(ink,{{1.02f,0,0},{1.02f,.191f,.264f},{1.221f,.195f,.267f},{1.285f,.165f,.22f}});
        plate(plum,{{.87f,.25f,.333f,-.066f},{1.07f,.214f,.302f},{1.185f,.221f,.285f}},0);
        plate(copper,{{.855f,.25f,.334f,-.066f},{.885f,.251f,.337f,-.066f}});
        plate(ink,{{1.123f,.222f,.285f},{1.244f,.212f,.275f}});
        plate(copper,{{1.204f,.225f,.288f},{1.23f,.224f,.288f}});
    }else if(part("Elbow")||part("Knee")){
        bool arm=part("Elbow");
        float side=(part("Left")?-1.f:1.f)*(arm?.568f:.205f);
        float y=arm?.93f:.155f;
        layer(joint,dusk,4,side,0,{{y,.13f,.124f},{y+.37f,.165f,.152f},{y+.45f,.142f,.148f}},8);
        for(float k:{.022f,.31f})layer(joint,copper,4,side,0,
            {{y+k,.14f+k*.108f,.129f+k*.1f},{y+k+.048f,.143f+k*.108f,.135f+k*.1f}},8);
        return false;
    }else if(!part("Hair")&&!part("Brow")&&!part("Eye")&&!part("Nose")&&
             !part("Mouth")&&!part("Neck")&&!part("Waist")) return false;
    return true;
}
