// Geometric debris and sparks in world units. Run in the scene depth pass;
// the actor can occlude all of these. Bright accents are premultiplied.
Sprite castParticle(float2 uv,uint id){
    Sprite outp=(Sprite)0;
    float t=theatre.x,a=hash(id+41.5),b=hash(id*9+47.),c=hash(id+232.4);
    float theta=a*tau;
    float3 n=float3(cos(theta),sin(theta),c*1.6-.8);
    float3 p=0,u=right.xyz,w=up.xyz,hue=brass;
    float age=0,alpha=0,kind=0;
    float2 size=0;
    if(id<216){
        // Drifting sparks define three depths in a turning lens.
        age=frac(b+.28*t);
        float2 drift=turn(float2(.5-age,c-.5),.31-.45*a);
        p=eyeTime.xyz+(forward.xyz+right.xyz*drift.x*2+up.xyz*drift.y*1.15)*(1.03+10*a);
        size=float2(.008,.0023)*(1+2*b);
        u=normalize(-u+.37*w);
        hue=lerp(float3(.91,.43,.095),float3(.43,.88,1),step(.69,a));
        hue=lerp(hue,carmine,smoothstep(6,8,t)*.63);
        alpha=sin(3.14159*age)*(.31+.5*a);
    }else if(id<396){
        float dt=steel.w-b*.043;
        age=saturate(dt/(.41+.59*c));
        float s=.15+age*(1.68-age*.73)*(1+3.33*b);
        n=normalize(n+float3(.34,.07,.18));
        p=ward.xyz+n*s-float3(0,5.4*age*age,0);
        if(id%4==1){
            kind=1;
            size=float2(.116,.049)*(.5+b);
            hue=lerp(float3(.16,.023,.24),float3(.36,.23,.64),c);
            float spin=3*theta+age*12;
            u=cos(spin)*right.xyz+sin(spin)*up.xyz;
            w=normalize(cross(u,forward.xyz))*(.23+.77*abs(sin(spin)));
        }else{
            size=float2(.22,.009)*(.46+1.7*b)*(1-.78*age);
            u=normalize(n-float3(0,age*1.42,0));
            w=normalize(cross(forward.xyz,u));
            hue=lerp(brass,float3(1,.93,.52),c)*3.5;
        }
        alpha=step(0,dt)*(1-smoothstep(.34,.9,age));
    }else if(id<512){
        float dt=ward.w-a*.05;
        age=saturate(dt/(.29+.35*c));
        u=normalize(n+float3(.77,.05,-.42));
        p=strike.xyz+u*age*(.8+2.84*b);
        p.y-=age*age*.97;
        w=normalize(cross(forward.xyz,u));
        size=float2(.14,.009)*(.54+b)*(1-.58*age);
        hue=lerp(frost,float3(.78,1,1),b)*3;
        alpha=step(0,dt)*(1-smoothstep(.25,.89,age));
    }else if(id<628){
        age=frac(t*1.87+b);
        float r=.56*(1-age)+.082;
        float clock=theta+t*7;
        u=right.xyz*cos(clock)+up.xyz*sin(clock);
        p=palm.xyz+u*r+float3(.08,0,c*.12);
        w=normalize(cross(forward.xyz,u));
        size=float2(.033,.006)*(.4+c);
        hue=lerp(carmine,brass,b)*2.38;
        alpha=pulse(t,5.07,5.33,7.87,8.02)*sin(3.14159*age);
        if(t>=7.9&&t<8.91){
            float s=flare.w-.51*a;
            p=flarePath(s)+float3(0,cos(clock),sin(clock))*(.031+a*.156);
            u=normalize(float3(1,.1+.18*b,.22*c));
            w=normalize(cross(forward.xyz,u));
            size=float2(.043+.116*c,.004+.005*b);
            alpha=step(0,s)*(1-smoothstep(8.62,8.89,t))*sin(3.14159*a);
            hue=lerp(brass,carmine,c)*4;
        }
    }else if(id<1012){
        float dt=strike.w-.072*c;
        age=saturate(dt/(.57+.74*b));
        u=normalize(n+float3(.48,.13,-.31));
        float3 velocity=u*(2.65+4.4*b);
        if(id%3==0)velocity.y=abs(velocity.y)*.21;
        p=strike.xyz+velocity*(age*(1.81-age*.93));
        p.y-=age*age*4.35;
        u=normalize(velocity-float3(0,5*age,0));
        w=normalize(cross(forward.xyz,u));
        hue=lerp(carmine,float3(1,.55,.042),b)*5;
        size=float2(.29,.014)*(.4+c)*(1-.81*age);
        if(id%6==0){
            kind=1;
            hue=lerp(float3(.042,.003,.016),float3(.45,.018,.011),a);
            size=float2(.134,.094)*(.38+b);
        }
        alpha=step(0,dt)*(1-smoothstep(.12,.98,age));
    }else{
        float dt=strike.w-.1*c;
        age=saturate(dt/(.38+.43*b));
        float radius=.11+1.69*age;
        p=strike.xyz+n*radius*(.88+.87*b);
        p.y+=.14*age;
        size=float2(.23,.29)*(1+1.13*age)*(.77+c);
        kind=2;
        hue=lerp(float3(2.46,.096,.008),float3(.07,.003,.025),age);
        alpha=step(0,dt)*.84*(1-smoothstep(.25,1,age));
    }
        if(t>=10.10&&id>=628&&id<835){
            age=saturate((t-10.10)*2.8);
            float3 side=float3(cos(theta),0,sin(theta));
            p=float3(5.46,.046,-.57)+side*(.35+age*(1.31+1.34*a));
            p.y+=age*(.17+.97*b)*(1-age);
            u=side;w=float3(0,1,0);
            alpha=smoothstep(0,.1,age)*(1-smoothstep(.35,.72,age));
            hue=float3(.22,.088,.06);
            size=float2(.25,.113)*(.46+b);
            kind=3;
        }
    if(alpha<.002){outp.pos=float4(-2,0,0,1);return outp;}
    outp.uv=uv;
    outp.pos=mul(float4(p+uv.x*u*size.x+uv.y*w*size.y,1),view);
    outp.radiance=float4(hue,alpha);
    outp.style=float4(kind,a,age,b);
    return outp;
}
float4 castSpark(Sprite s){
    float2 p=s.uv;
    float age=s.style.z;
    float3 c=s.radiance.rgb;
    float a=s.radiance.a;
    if(s.style.x==1){
        float d=p.x*.39+abs(p.y+p.x*.27);
        float cut=max(d-.64,-p.x-.62);
        float edge=1-smoothstep(.008,.058,abs(cut));
        return float4((c+edge*1.86)*a,a)*(1-smoothstep(-.01,.03,cut));
    }
    if(s.style.x==3){
        float density=1-smoothstep(.12,1.22,dot(p,p)+.47*noise(2.4*p+s.style.y*23+age));
        return float4(c,1)*(.19*a*density);
    }
    if(s.style.x==2){
        float d=dot(p,p)+.47*noise(3.8*p+s.style.y*33+age);
        float cut=smoothstep(.57,.65,d)*(1-smoothstep(.65,.79,d));
        float core=1-smoothstep(.38,.6,d);
        c=c*core+brass*cut*(1-age)*2;
        return float4(c*a,a*(cut+core)*.82);
    }
    float d=abs(p.y)+abs(p.x)*.63;
    float core=max(0,1-d);
    return float4(a*c*(core*core+step(d,.39)),0);
}
