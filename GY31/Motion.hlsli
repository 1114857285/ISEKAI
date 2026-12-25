// Shared world-space, depth-tested particles for the two battlefield pickups.
Sprite mote(float2 q,float3 p,float3 u,float3 v,float2 extent,float3 rgb,float a,float4 style) {
    Sprite s;
    s.pos=mul(float4(p+q.x*u*extent.x+q.y*v*extent.y,1),view);
    s.uv=q;
    s.radiance=float4(rgb,a*smoothstep(.35,1.55,length(p-eyeTime.xyz)));
    s.style=style;
    return s;
}
Sprite puff(float2 q,float3 p,float2 size,float3 rgb,float a,float kind,float seed,float age) {
    return mote(q,p,right.xyz,up.xyz,size,rgb,a,float4(kind,seed,age,0));
}
// The two ends of adjacent strips sample exactly the same edge.
Sprite strand(float2 q,float3 a,float3 b,float width,float3 rgb,float opacity,float2 ends) {
    float3 tangent=SafeNormalize(b-a,forward.xyz);
    float3 ortho=SafeNormalize(cross(forward.xyz,tangent),up.xyz);
    return mote(q,(a+b)*.5,tangent,ortho,float2(.504*length(b-a),width),
        rgb,opacity,float4(12,ends,0));
}
Sprite charge(float2 q,uint id) {
    float t=dash[0].w;
    float3 cyan=float3(.09,1.74,4.1),ice=float3(2.8,5.8,7);
    if(id<48){
        // Share endpoints across strips. Width follows the blade, not
        // the camera; the inner edge tapers towards the older samples.
        uint i=id%24,j=q.x<0?i+1:i;
        float w=1-j/24.;
        float2 fade=1-(float(i)+float2(1,0))/24;
        float radius=id<24?.825+.235*q.y:.973+.023*q.y;
        float3 p=lerp(hilt[j].xyz,blade[j].xyz,lerp(.97,radius,w));
        float age=blade[0].w;
        float visible=smoothstep(0,.025,age)*(1-smoothstep(.074,.149,age));
        Sprite s;
        s.pos=mul(float4(p,1),view);
        s.uv=q;
        s.radiance=float4(id<24?cyan:ice,visible*(id<24?.7:1));
        s.style=float4(12,fade,0);
        return s;
    }
    id-=32; // Keep the other particles' original random seeds.
    float a=hash(id*17+3),b=hash(id*71+4);
    float3 move=dash[0].xyz-dash[3].xyz;
    float strength=smoothstep(.32,1.55,length(move))*(1-smoothstep(.68,.91,t));
    float3 d=SafeNormalize(move,float3(-.4,0,.9));
    if(id<32){
        uint i=id%8,layer=id/8;
        float2 fade=1-(float(i)+float2(1,0))/8;
        float3 offset=float3(-.28,layer==2?.48:-.25,-.46);
        return strand(q,dash[i+1].xyz+offset,dash[i].xyz+offset,.062,
            cyan,strength*.7,fade*fade);
    }
    if(id<62){
        float phase=frac(a+t*3.9);
        float3 p=dash[0].xyz+float3(b-.5,hash(id+19)*1.87-.87,0)-d*phase*3;
        return strand(q,p-d*(.34+.78*b),p,.012+.017*a,
            lerp(cyan,ice,b),strength*.79*sin(phase*tau*.5),float2(0,1));
    }
    if(id<66){
        float bright=smoothstep(.08,.39,t)*(1-smoothstep(.47,.62,t));
        return puff(q,blade[0].xyz,(id==62?.46:.19),id==62?cyan:ice,bright*.86,id==63?11:0,a,t);
    }
    // Fixed launch and brake marks stay on the earth after he leaves.
    bool brake=id>=89;
    float age=t-(brake?.59:.29)-a*.11;
    float3 p=brake?float3(-27.72,.11,1.88):float3(-24.14,.11,-6.14);
    p+=axis(a*tau)*(.21+age*(.85+2.8*b));
    p.y+=age*(.24+b);
    float fade=smoothstep(0,.046,age)*(1-smoothstep(.11,.46,age));
    if(id%3!=0)return puff(q,p,(.23+max(age,0)*1.02)*float2(1.4,1),
        float3(.64,.41,.25),fade*.52,1,a,age);
    float3 v=axis(a*tau)*4+float3(0,3.4*b-6*age,0);
    return strand(q,p+v*age,p+v*age+v*.066,.034,ice,fade,float2(.06,1));
}

// The arc is sampled from the same packet as the stone mesh. Dust doesn't
// become visible until the wall actually starts shedding its facing.
Sprite siegePulse(float2 q,uint id){
    float a=hash(19*id+83),b=hash(79*id+51),c=hash(id*81+7);
    float t=contact.w, launch=stone.w;
    float3 gold=float3(6.9,2.28,.16),amber=float3(4.87,.52,.025);
    float3 chalk=float3(.62,.435,.312);
    float3 drift=axis(tau*a);
    if(t<0){
        float power=smoothstep(-.65,-.06,launch);
        if(id<27){
            uint i=id%9;
            float2 amount=saturate(1-(float(i)+float2(1,0))/9);
            float factor=pow(saturate(1-i/9.),.63);
            float width=(id<9?.53:id<18?.24:.068)*factor;
            float3 offset=id<18?float3(0,0,0):float3(.16,.23,.12);
            return strand(q,wake[i+1].xyz+offset,wake[i].xyz+offset,width,
                id<9?amber:gold,(id<9?.7:1.)*smoothstep(0,.06,launch),amount);
        }
        if(id==27)return puff(q,stone.xyz,.97,amber,power*.53,0,b,launch);
        if(id<98){
            float f=frac(a+launch*1.95);
            float3 off=drift*(.39+.4*f)+float3(0,(c-.5)*(.84+f),0);
            uint k=uint(f*8);
            float3 p=lerp(stone.xyz,lerp(wake[k].xyz,wake[k+1].xyz,frac(f*8)),
                smoothstep(0,.065,launch))+off;
            return puff(q,p,.025+.075*b,gold,power*(1-f*f),11,a,f);
        }
        float age=launch+.11-b*.11;
        float3 p=float3(4.2,2.6,-25)+drift*(.7+age*3);
        p.y+=age*c;
        return puff(q,p,(.26+max(0,age)*.76)*float2(1.5,1),chalk,
            .22*smoothstep(0,.09,age)*(1-smoothstep(.18,.72,age)),1,a,age);
    }
    float3 impact=contact.xyz-float3(0,0,.15);
    if(id<3){
        // Compact flash, one horizontal glint, then the hot contact point.
        float2 radius=id==0?float2(.86,.89):id==1?float2(2.5,.046):float2(.32,.32);
        return puff(q,impact,radius*(1+t*3),gold*1.81,
            1-smoothstep(.027,id==2?.25:.14,t),0,b,t);
    }
    if(id<86){
        float3 v=float3(drift.x*6,drift.z*5+1.3,-2-b*7)*(.62+.73*c);
        float3 p=impact+v*t-float3(0,t*t*7.3,0);
        return strand(q,p-v*(.014+.052*c),p,.016+.054*b,lerp(amber,gold,c),
            1-smoothstep(.045,.26+.38*c,t),float2(.07,1));
    }
    if(id<143){
        float age=max(0,t-.032-b*.25);
        float3 p=impact+float3(drift.x*2.86-.74,drift.z*1.68,-1.32-b)*sqrt(age);
        p.y-=(1.12+1.66*c)*age;
        p.y=max(2.55,p.y);
        float3 tint=lerp(chalk,float3(.19,.125,.103),b)+amber*.18*(1-smoothstep(0,.36,t));
        return puff(q,p,(.24+age*1.12)*(.76+.67*c),tint,
            .23*smoothstep(0,.15,age)*(1-smoothstep(.19,1.07,age)),1,a,age);
    }
    float age=max(0,t-.58-.89*b);
    float side=(id&1)?1:-1;
    float3 p=float3(-9.3+side*(.86+1.9*c),2.45,-2.73-a*2.23);
    p.x+=side*age*.65;
    p+=drift*sqrt(age)*.92;
    p.y+=sqrt(age)*(.29+.56*c);
    return puff(q,p,(.27+sqrt(age)*.85)*float2(1.56,1),lerp(chalk*.38,chalk,b),
        .255*smoothstep(.0,.12,age)*(1-smoothstep(.13,1.07+.79*c,age)),1,a,age);
}
