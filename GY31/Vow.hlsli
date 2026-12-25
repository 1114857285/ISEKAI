// THE THREE SIGNS / original title-only effects. Seconds relative to tableau.
// Signal grammar: gold broken shield / silver-blue star / red heart.
static const float3 brass=float3(1,.39,.046);
static const float3 frost=float3(.036,.59,1);
static const float3 carmine=float3(1,.018,.042);
float pulse(float t,float start,float peak,float fall,float end){
    return smoothstep(start,peak,t)*(1-smoothstep(fall,end,t));
}
float after(float t,float k){return step(0,t)*exp2(-k*max(t,0));}

// Use the existing painted eyes and lips. Map a current point back into each
// face's authored chart in metres. Values near the ears and jaw never move.
float2 actingUV(float2 uv,float who){
    bool mage=who==3,nia=who==1;
    float2 scale=mage?float2(.32,.38):float2(.3675,.3675);
    float2 q=(uv-float2(.5,1))*scale*float2(1,-1);
    if(!mage)q.y-=.00375; // chart padding, not an extra facial offset
    float t=theatre.x;
    float ready=nia?pulse(t,2.73,3.76,4.51,5.25):
        mage?pulse(t,5.48,6.22,7.5,8.51):pulse(t,0,.65,2.09,2.86);
    float strain=nia?pulse(t,3.91,4.26,4.45,4.61):
        mage?pulse(t,7.26,7.67,7.88,8.12):pulse(t,1.72,1.98,2.1,2.43);
    float resolve=who==0?.46+.47*ready:(nia?.29+.56*ready:.25+.49*ready);
    float x=abs(q.x), h=q.y;
    float eye=mage?.15:(nia?.116:.118), width=mage?.056:.064;
    float u=clamp((x-width)/.042,-1.,1.);
    float inside=1-smoothstep(.005,.087,x);
    float face=smoothstep(.006,.022,x)*(1-smoothstep(.104,.132,x));
    float lid=1-smoothstep(.019,.037,abs(h-eye));
    float brow=1-smoothstep(.009,.022,abs(h-(mage?.204:.156)));
    float shift=(.0035+.004*u*u)*strain;
    float lids=((h-eye)*(.09*ready+.2*strain)+(.002-.0038*u)*resolve+shift)*lid;
    float arch=(inside*.012-.0013)*brow*resolve;
    float off=(nia?.0032:mage?.004:.003)*ready;
    float iris=(1-smoothstep(.014,.033,abs(x-width)))*lid;
    float gaze=mage?lerp(-.004,.002,smoothstep(5.38,5.72,t)):off;
    float y=h-(mage?.075:.046);
    float lips=(1-smoothstep(.007,.016,abs(y)))*(1-smoothstep(.021,.034,x));
    float corner=saturate(x/(mage?.017:.023));
    float lift=mage?smoothstep(7.56,7.92,t)*(1-smoothstep(8.1,8.54,t)):0;
    float lipArc=((mage?.0048:nia?.0042:.0032)*corner*corner-.0005)*(resolve+.19);
    lipArc-=lift*max(0,q.x)*.18;
    float jaw=lips*(lipArc-y*(.38*strain+.16*ready));
    return uv+float2(-iris*gaze,-face*(lids+arch)-jaw)/scale;
}

float3 flarePath(float progress){
    float u=saturate(progress);
    return lerp(flare.xyz,strike.xyz,u)+float3(0,.24,-.16)*(4*u*(1-u));
}
float3 cueLight(float3 pt){
    float t=theatre.x;
    float3 a=pt-steel.xyz;
    float3 b=pt-(nock.xyz+arrowAxis.xyz*.49);
    float3 d=pt-palm.xyz;
    float3 g=pt-flarePath(flare.w);
    float3 e=pt-strike.xyz;
    float3 result=brass*(.19*pulse(t,.56,1.36,1.95,2.2)+1.95*after(steel.w,9))/(.17+dot(a,a));
    result+=frost*.18*pulse(t,3.66,4.35,4.55,4.82)/(.09+dot(b,b));
    result+=(frost*.5*after(ward.w,7)+lerp(frost,carmine,smoothstep(8.6,8.95,t))*.22*
        pulse(t,8.52,8.62,9.12,9.22)+float3(1,.12,.011)*7*after(strike.w,5))/(.11+dot(e,e));
    result+=float3(1,.061,.012)*.55*pulse(t,7.83,7.94,8.6,8.83)/(.06+dot(g,g));
    return result+carmine*.18*pulse(t,4.97,5.32,7.96,8.29)/(.11+dot(d,d));
}
float3 twilight(float3 rgb,float3 d){
    // Let geography dissolve into a midnight proscenium as the cast takes over.
    float t=theatre.x,k=theatre.z;
    float warmth=smoothstep(7.1,8.6,t);
    float h=abs(d.y+.02);
    float ribbon=exp2(-h*8)*(.6+.4*sin(d.z*10+d.x*4+t*.31));
    float3 haze=lerp(float3(.016,.074,.155),float3(.185,.025,.054),warmth);
    float3 night=rgb*float3(.042,.095,.178)+float3(.004,.006,.026)+haze*ribbon;
    float2 cell=d.xz*122/(abs(d.y)+.2);
    float sparkle=1-smoothstep(.02,.22,length(frac(cell)-.5));
    return lerp(rgb,night+sparkle*step(.979,hash2(floor(cell)))*.44,k*.92+.08);
}
float3 springboard(float2 at,float t){
    float2 toe=at-float2(-4.15,.65);
    float age=saturate((t-5.52)/1.25);
    float radius=.54+.59*age;
    float2 q=turn(toe,.37+age)/radius;
    float r=length(q);
    float diamond=abs(q.x)+abs(q.y);
    float i=1-smoothstep(.006,.035,min(abs(r-.92),abs(diamond-.79)));
    float edge=exp2(-abs(r-.92)*21);
    float4 spokes=abs(q.xyxy+float4(0,0,q.y,-q.x));
    float rune=(1-smoothstep(.01,.037,min(min(spokes.x,spokes.y),min(spokes.z,spokes.w))))*
        (1-smoothstep(.07,.19,abs(r-.87)));
    float3 hue=lerp(frost,carmine,smoothstep(5.33,5.86,t));
    return (hue*(i*3.18+edge*1.75+rune*4.4+1.4*exp2(-r*5))+.28*i)*(1-smoothstep(.16,.92,age));
}
float3 surfaceMagic(float3 col,float3 p,float3 n,float3 v,float2 uv,float4 part){
    float t=theatre.x;
    float3 glow=cueLight(p);
    float3 c=col;
    if(part.z==6){
        // Shield face is all five original staves, including the two edge ones.
        float2 h=abs(uv);
        float edge=abs((h.x+.88*h.y)-.334);
        float grain=noise(uv*float2(120,13));
        float arrow=abs((h.x+.92*h.y)-.254);
        float gilt=1-smoothstep(.005,.01,min(edge,arrow));
        c*=float3(.18,.34,.78)*(.67+.45*grain);
        float f=pulse(t,.26,1.51,2,2.38);
        float diamond=abs(h.x+h.y*.66-.122);
        c+=brass*((.38+f*3)*gilt+(.76+5*f)*exp2(-diamond*270));
    }
    if(part.z==9)c*=float3(1.6,.93,.44);
    if(part.z==8)c+=float3(3.85,.142,.026);
    if(part.z==7)c+=frost*.95*pulse(t,3.32,4.35,4.45,4.61);
    if(part.z==5)c+=frost*3.5*pulse(t,3.71,4.1,4.9,5.33);
    if(part.z==4&&part.w==2){
        float slope=abs(n.y+.035);
        float glint=pow(saturate(1-abs(slope-.29)),16);
        c+=float3(.115,.182,.32)*(.28+glint)*saturate(.45+n.x);
        c+=.04*noise(uv*float2(80,104));
    }
    float face=part.z==1||part.z==3?.25:1;
    float contour=pow(1-abs(clamp(dot(n,v),-1,1)),3);
    c+=lerp(float3(.28,.64,1.14),float3(1.1,.18,.085),smoothstep(5.2,6.1,t))
        *contour*(.08+.69*theatre.z)*face;
    c+=glow*(.062+c*.61+.12*contour)*face;
    return c;
}
