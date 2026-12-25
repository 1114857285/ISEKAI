// Authoring only. Local rotation / translation layers over the original TNT
// skeleton; no inverse-bind manipulation, vertex offsets or procedural limbs.
// The entry is 0.30s into the motion. 0 = cut in, 1.02 = release.
void cabriole(cgltf_data* stage,cgltf_data* motion,float time){
    auto sample=[&](const char* name,float u){
        auto end=motion->animations+motion->animations_count;
        auto seq=std::find_if(motion->animations,end,
            [&](const auto& a){return a.name&&std::string(a.name)==name;});
        require(seq!=end,"Missing title movement");
        evaluate(stage,motion,*seq,u);
    };
    auto phase=[](float t){
        constexpr V2 marks[]={{-.3f,0},{0,.146f},{.25f,.224f},{.7f,.283f},
            {.844f,.312f},{.93f,.389f},{1.02f,.475f},{1.09f,.506f},
            {1.26f,.614f},{1.48f,.786f},{1.9f,1.15f}};
        for(unsigned i=1;i<std::size(marks);++i)if(t<marks[i].x){
            auto a=marks[i-1],b=marks[i];
            return a.y+(b.y-a.y)*sat((t-a.x)/(b.x-a.x));
        }
        return 1.15f;
    };
    auto node=[&](std::string name)->cgltf_node&{
        auto end=stage->nodes+stage->nodes_count;
        auto p=std::find_if(stage->nodes,end,[&](const auto& n){return n.name&&name==n.name;});
        require(p!=end,"Unknown layer bone");
        return *p;
    };
    auto read=[](const cgltf_node& n){
        V4 q;memcpy(&q,n.rotation,sizeof(q));return XMLoadFloat4(&q);
    };
    auto mix=[&](cgltf_node& n,XMVECTOR other,float weight){
        V4 q;
        XMStoreFloat4(&q,XMQuaternionNormalize(XMQuaternionSlerp(read(n),other,weight)));
        memcpy(n.rotation,&q,sizeof(q));
    };
    using Hold=std::array<cgltf_node,41>;
    auto take=[&](const char* name,float u,Hold& result){
        require(stage->nodes_count>=result.size(),"Incomplete mage");
        sample(name,u);
        std::copy_n(stage->nodes,result.size(),result.begin());
    };
    Hold step,turn,lag,react,neutral,backFoot;
    take("TntTurn",.7f+.3f*gate(-.28f,.43f,time),turn);
    take("TntIdle",0,neutral);
    take("TntRun",.70f*mod(.24f+.46f*time+.18f*gate(.68f,1.05f,time),1),step);
    take("TntRun",.70f*.733f,backFoot);
    take("TntHit",sat((time-1.04f)*1.72f)*.5f,react);
    take("TntCast",phase(time-.126f),lag);
    sample("TntCast",phase(time));
    auto with=[&](const std::string& name,const Hold& src,float amount){
        auto& n=node(name);
        auto index=&n-stage->nodes;
        require(index>=0&&size_t(index)<src.size(),"Joint outside of rig");
        mix(n,read(src[index]),amount);
    };
    float leap=1-gate(1.36f,1.9f,time);
    float kick=gate(1.026f,1.19f,time)*(1-gate(1.19f,1.63f,time));
    for(auto& name:{"Hips","LeftHip","RightHip","LeftKnee","RightKnee","LeftAnkle","RightAnkle"})
        with(name,step,leap);
    auto& pelvis=node("Hips");
    const auto& takingOff=step[&pelvis-stage->nodes];
    for(int j=0;j<3;j++)pelvis.translation[j]+=(takingOff.translation[j]-pelvis.translation[j])*leap;
    // Retain the airborne passing pose of one knee through the apex, so
    // the crossed feet of a running cycle do not read as standing in air.
    float pass=gate(.04f,.36f,time)*(1-gate(.76f,1.19f,time));
    with("LeftHip",backFoot,.56f*pass);
    with("LeftKnee",backFoot,pass);
    with("LeftKnee",neutral,-.36f*pass);
    with("RightHip",neutral,-.37f*pass);
    with("Head",turn,.44f*(1-gate(0,.46f,time)));
    for(auto name:{"Spine","Chest","Neck","Head"})with(name,react,.54f*kick);
    // Increase the negative space of the non-casting arm on the backswing
    // using its own authored pose delta relative to idle.
    with("LeftShoulder",neutral,-.58f*gate(-.07f,.69f,time));
    with("LeftElbow",neutral,-.2f);
    with("RightShoulder",neutral,.72f*pass-.19f);
    with("RightElbow",neutral,.35f*pass);
    with("RightWrist",lag,.32f);
    with("Skirt",step,.41f*leap);
    for(std::string side:{"Left","Right"}){
        with(side+"Drop",lag,.57f);
        for(int j=1;j<=4;j++){
            auto key=side+"Curl"+std::to_string(j);
            with(key,lag,.18f*j);
            with(key,step,.24f*(1-kick));
            with(key,neutral,-.32f);
        }
    }
}
