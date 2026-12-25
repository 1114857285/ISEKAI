// AI_NAV_FRACTURE_FORESEE. Blocks that fall where nobody looks. Included in
// FractureAssembly.cpp. See FractureForesee.h.
Foresee::State Assembly::Falling(const Component& c) const {
    Foresee::State s;
    s.velocity=c.pose.velocity;s.size=std::cbrt(std::max(c.volume,.001f));
    const float below=groundSurface.Sample(c.pose.com.x,c.pose.com.z);
    s.drop=std::max(0.f,c.pose.com.y-.5f*s.size-below);
    const float t=Foresee::Flight(s);
    s.rise=groundSurface.Sample(c.pose.com.x+s.velocity.x*t,c.pose.com.z+s.velocity.z*t)-below;
    return s;
}
// Lessons (DX12_CROWN_TEACH=<file>): how a block was on its way, and where it
// came to rest. One that breaks or is taken away on the way teaches nothing.
void Assembly::Teach(float seconds){
    static FILE* book=[]{
        char* v=nullptr;size_t n=0;FILE* f=nullptr;
        if(_dupenv_s(&v,&n,"DX12_CROWN_TEACH")==0&&v&&*v)fopen_s(&f,v,"a");
        std::free(v);
        if(f)std::printf("[Foresee] lessons are written down\n");
        return f;
    }();
    if(!book)return;
    lessonTime+=seconds;
    size_t kept=0;U done=0;
    for(auto& l:lessons){
        const auto& c=parts[l.slot];
        if(c.generation!=l.generation||lessonTime-l.began>30)continue;
        if(c.pose.active||c.still<1.f){lessons[kept++]=l;continue;}
        const float scale=Foresee::Scale(l.state),speed=Foresee::Planar(l.state.velocity.x,l.state.velocity.z);
        const V way=speed>.05f?V{l.state.velocity.x/speed,0,l.state.velocity.z/speed}:V{1,0,0},d=c.pose.com-l.from;
        float f[Foresee::inputs];
        Foresee::Features(l.state,f);
        for(float v:f)std::fprintf(book,"%.5g,",v);
        std::fprintf(book,"%.5g,%.5g,%.5g,%.5g\n",(d.x*way.x+d.z*way.z-Foresee::Reach(l.state))/scale,(d.x*way.z-d.z*way.x)/scale,
                     std::log((lessonTime-l.began-1.f+.1f)/(Foresee::Flight(l.state)+.1f)),scale);
        ++done;
    }
    lessons.resize(kept);
    if(done)std::fflush(book);
    if(lessonTime-lessonTold>2){
        lessonTold=lessonTime;
        U live=0,moving=0,still=0;
        for(const auto& c:parts)if(c.generation){++live;moving+=c.pose.active;still+=c.still>=1.f;}
        std::printf("[Foresee] t=%.1f pupils %zu, blocks %u, moving %u, at rest for a second %u\n",lessonTime,lessons.size(),live,moving,still);
    }
    // A few new pupils in every step, any slot, any moment of the fall.
    for(U k=0;k<96&&lessons.size()<16384&&parts.size()>1;++k){
        lessonDice=lessonDice*1664525u+1013904223u;
        const U slot=1+(lessonDice>>7)%U(parts.size()-1);
        const auto& c=parts[slot];
        if(!c.generation||!c.pose.active||c.hydraulic||c.volume>40.f||Norm(c.pose.velocity)<1.f)continue;
        const auto s=Falling(c);
        if(s.drop<.3f)continue;
        lessons.push_back({slot,c.generation,lessonTime,c.pose.com,s});
    }
}
// Far from the eye and well out of the picture: the answer instead of the way
// there. The block leaves the solver now and is earth when it would have lain.
void Assembly::Foresee(V eye,V look,float seconds,std::vector<Burial>& out){
    Teach(seconds);
    size_t kept=0;
    for(auto& w:awaited){
        w.left-=seconds;
        // About to be seen: it is there already.
        const V d=w.heap.centre-eye;
        if(w.left<=0||d.x*look.x+d.y*look.y+d.z*look.z>.35f*Norm(d))out.push_back(w.heap);
        else awaited[kept++]=w;
    }
    awaited.resize(kept);
    static const bool on=[]{char* v=nullptr;size_t n=0;
        const bool test=_dupenv_s(&v,&n,"DX12_TEST_BUILD")==0&&v&&v[0]=='1';std::free(v);v=nullptr;
        const bool off=_dupenv_s(&v,&n,"DX12_CROWN_FORESEE")==0&&v&&v[0]=='0';std::free(v);
        return test&&!off&&Foresee::taught;}();
    if(!on||groundSurface.heights.empty())return;
    foreseeWait+=seconds;
    if(foreseeWait<.25f)return;
    foreseeWait=0;
    constexpr float far=120.f,aside=.25f,porosity=.38f;      // m; cosine of the angle off the view, 75 degrees
    constexpr U most=512;
    std::vector<U> going;float volume=0;
    const auto normal=[&]{                                    // the sum of six rolls
        float v=-3;
        for(int k=0;k<6;++k){lessonDice=lessonDice*1664525u+1013904223u;v+=float(lessonDice>>8)*(1.f/16777216.f);}
        return v*1.414f;
    };
    for(U slot=1;slot<parts.size()&&going.size()<most;++slot){
        const auto& c=parts[slot];
        if(!c.generation||c.cells.empty()||!c.pose.active||c.hydraulic||c.volume>40.f)continue;
        const V d=c.pose.com-eye;
        const float away=Norm(d);
        if(away<far||d.x*look.x+d.y*look.y+d.z*look.z>aside*away)continue;
        const auto s=Falling(c);
        if(s.drop<.3f&&Norm(c.pose.velocity)<1.f)continue;    // nearly there: let it lie down
        const auto r=Foresee::Predict(s);
        const float speed=Foresee::Planar(s.velocity.x,s.velocity.z);
        const V way=speed>.05f?V{s.velocity.x/speed,0,s.velocity.z/speed}:V{1,0,0};
        const float a=r.along+r.spreadAlong*normal(),b=r.spreadSide*normal();
        const V at{c.pose.com.x+way.x*a+way.z*b,c.pose.com.y,c.pose.com.z+way.z*a-way.x*b};
        awaited.push_back({{at,.5f*s.size,.5f*s.size,c.volume/(1.f-porosity)},r.seconds});
        volume+=c.volume;going.push_back(slot);
    }
    const U taken=U(going.size());
    Return(going);
    foreseen+=taken;
    if(taken)std::printf("[Foresee] %u blocks, %.0f m3, from the solver to where they will lie (%u so far, %zu on their way)\n",taken,volume,foreseen,awaited.size());
}
