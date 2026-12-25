// AI_NAV_CROWN_MOUNTAIN (DX12_CROWN_SHOW=27, 28). A mountain of blocks (CrownPile.inl)
// with a lake behind it, on a shelf that ends in a cliff. Included by CrownLabPlan.inl.
float Rough(float x,float z){
    const auto at=[](int i,int j){return float(Fracture::Hash(unsigned(i)*73856093u^unsigned(j)*83492791u)&65535u)/32767.5f-1.f;};
    const float fx=std::floor(x),fz=std::floor(z),u=StepUp(0,1,x-fx),v=StepUp(0,1,z-fz);
    const int i=int(fx),j=int(fz);
    return (at(i,j)*(1-u)+at(i+1,j)*u)*(1-v)+(at(i,j+1)*(1-u)+at(i+1,j+1)*u)*v;
}
float MountainFloor(float x,float z){
    const float a=std::abs(x),open=StepUp(9,60,-z);
    const float sides=106.f*StepUp(62+68*open,94+81*open,a);
    return std::max({z>=-9.f?mountainShelf:0.f,sides,104.f*StepUp(186,214,z),34.f*StepUp(188,215,-z)});
}
float MountainTop(float x,float z){
    const float ridge=60.f+54.f*std::exp(-(x/44.f)*(x/44.f))+5.f*Rough(.031f*x+7.3f,2.1f);
    const float nose=5.f*Rough(.055f*x,.9f)+2.5f*Rough(.16f*x,4.7f);
    // Its face goes in and out: buttresses and gullies, with fallen rock at the foot.
    const float in=z+10.5f-6.f-1.3f*nose-3.f*Rough(.21f*x+9.f,.05f*z);
    const float front=.07f+.40f*StepUp(-4,8,in)+.53f*std::pow(std::clamp((in-3)/40.f,0.f,1.f),.8f);
    const float back=std::pow(std::clamp((101.f+2*nose-z)/66.f,0.f,1.f),.70f);
    const float body=std::min(front,1.12f*back);
    const float rough=7.f*Rough(.052f*x+31.f,.052f*z)+3.4f*Rough(.127f*x,.127f*z+17.f)+1.3f*Rough(.31f*x+5.f,.31f*z);
    return mountainShelf+ridge*body+rough*std::min(1.f,2.2f*back);
}
void Mountain(Plan& p,V base){
    constexpr int nx=64,nz=40;constexpr float w=3.f;
    const float x0=-31.5f*w,z0=-3.5f*w,bottom=mountainShelf-1.5f;
    std::vector<float> top(size_t(nx+1)*(nz+1));
    for(int k=0;k<=nz;++k)for(int i=0;i<=nx;++i)top[i+size_t(nx+1)*k]=MountainTop(x0+w*i,z0+w*k);
    const U site=p.SiteAt(Use::Rock,base+V{0,bottom,45});
    Pile(p,base,x0,z0,nx,nz,top,std::vector<float>(size_t((nx+3)/4)*((nz+3)/4),bottom),3.f,0.f,[&](int,int){return site;});
    p.peaks.push_back({{base+V{x0,bottom,z0},base+V{x0+3.f*nx,*std::max_element(top.begin(),top.end()),z0+3.f*nz}},site});
}
