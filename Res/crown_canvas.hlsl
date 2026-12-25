// Crown Fall. HDR contact, dust and flight all live in scene depth.
// A draw carries one spell or one genuine landing, not a timeline of hits.
cbuffer Draw:register(b0){
    row_major float4x4 vp;
    float3 right;float t;
    float3 up;float age;
    float3 eye;float energy;
    float3 p;float mode;
    float3 n;float salt;
    float2 texel;float2 lastPixel;
};
static const float tau=6.283185307;
float hash(float k){return frac(sin(k*17.372f+3.124f)*6251.323f);}
float2 spin(float a){return float2(cos(a),sin(a));}
float3 safeUnit(float3 d){return d*rsqrt(max(dot(d,d),.000001));}
float3 viewRay(float2 uv){
    float2 film=(uv*2-1)*float2(1/vp._11,-1/vp._22);
    return n+right*film.x+up*film.y;
}
float airNoise(float2 p2){
    float2 cell=floor(p2),f=frac(p2);
    f=f*f*(3-2*f);
    float4 h=frac((cell.x+cell.y*113+float4(0,1,113,114))*.1031);
    h*=h+33.33;
    h=frac(2*h*h);
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}

// Estimate illumination once on the crossing, without marching along
// the ray. The upper surface picks up warm sun over a cool shaded base.
float4 cloudScatter(float3 ray,float center,float exposure,float total){
    float3 samplePoint=eye+ray*center;
    float2 uv=samplePoint.xz+samplePoint.y*float2(.54,-.79);
    float billow=airNoise(uv*.0081);
    float curl=airNoise(float2(uv.x-uv.y,uv.x+uv.y)*.0148+billow*1.31);
    float pockets=.63*billow+.37*curl;
    float facing=saturate(dot(ray,p));
    float lit=smoothstep(-.72,1.12,exposure+.67*(pockets-.5)+.31*facing);
    float3 scatter=lerp(float3(.115,.164,.246),float3(.65,.596,.516),lit);
    scatter+=float3(.31,.195,.096)*facing*facing;
    float opacity=1-exp(-total*(.32+1.26*smoothstep(.17,.84,pockets)));
    return float4(scatter,1)*opacity;
}
// Four pools of condensed air follow the cuts in CrownBasins. Each lane
// evaluates a different valley in metres. Clip the view ray at the first
// solid surface before integrating the quadratic density 1 - |q|^2.
float4 cloudCrossing(float3 ray,float reach){
    // West gallery, lower east gorge, east saddle and western foothills.
    // The shallow western shelf ends outside the stepped wall at x=-840.
    const float4 sx=1/float4(149,166,197,158);
    const float4 sy=1/float4(89,77,99,75);
    const float4 sz=1/float4(237,246,397,301);
    float4 ox=(eye.x-float4(-206,512,513,-1018))*sx;
    float4 oy=(eye.y-float4(169,124,308,147))*sy;
    float4 oz=(eye.z-float4(-36,-441,274,-465))*sz;
    float4 dx=ray.x*sx,dy=ray.y*sy,dz=ray.z*sz;
    float4 a=dx*dx+dy*dy+dz*dz;
    float4 inverse=rcp(a);
    float4 focus=-(ox*dx+oy*dy+oz*dz)*inverse;
    float4 x=ox+dx*focus,y=oy+dy*focus,z=oz+dz*focus;
    float4 density=1-x*x-y*y-z*z;
    float4 result=0;
    [branch] if(any(density>0)){
        float4 span=sqrt(max(0,density)*inverse);
        float4 lo=max(-span,56-focus),hi=min(span,reach-focus);
        float4 width=max(0,hi-lo);
        float4 mid=(lo+hi)*.5;
        // A quadratic's average over a segment uses its midpoint and variance.
        float4 average=max(0,density-a*(mid*mid+width*width/12));
        float4 thickness=width*average;
        thickness.w*=.55+.45*average.w;
        // Fade over the near part of each crossing as the player flies
        // inside a bank. A close hit still shows its exposed stone core.
        float4 optical=thickness*float4(.0107,.0079,.0049,.0031)*smoothstep(56,192,focus+mid);
        float total=dot(optical,1);
        [branch] if(total>.00025){
            float4 weight=optical/total;
            float altitude=dot(weight,y+dy*mid);
            float sunward=dot(weight,(x+dx*mid)*p.x+(z+dz*mid)*p.z);
            result=cloudScatter(ray,dot(weight,focus+mid),altitude+.39*sunward-.24*weight.w,total);
        }
    }
    return result;
}
float4 valleyCloud(float3 ray,float reach){
    float3 end=eye+ray*reach;
    float4 cloud=0;
    // Leave the near interval clear for the player and the impact surface.
    [branch] if(reach>56 && max(eye.z,end.z)>=-790 && min(eye.z,end.z)<=688 &&
                 min(eye.y,end.y)<=420 && max(eye.y,end.y)>=30)
        cloud=cloudCrossing(ray,reach);
    return cloud;
}

// The two distant ranges lie outside the playable valley. Intersecting an
// azimuthal profile around the world origin, rather than the camera, gives
// the skyline parallax on a kilometre-long flight. The low-pass difference
// in air colour separates the two ranges at similar elevations.
struct RidgeVertex { float4 pos:SV_POSITION; float3 ray:TEXCOORD0; };
RidgeVertex RidgeVS(uint i:SV_VertexID){
    float2 uv=float2((i<<1)&2,i&2);
    RidgeVertex v;
    v.pos=float4(uv*float2(2,-2)+float2(-1,1),1,1);
    v.ray=viewRay(uv);
    return v;
}
// Piecewise-linear height and its angular derivative, periodic at due south.
float2 crest(float turn,float frequency,float phase){
    float x=frac(turn+phase)*frequency;
    float i=floor(x);
    float2 k=float2(i,i+1>=frequency?0:i+1);
    float2 ends=frac((k+phase*17.97)*.1031);
    ends*=ends+33.33;
    ends=frac(2*ends*ends);
    return float2(lerp(ends.x,ends.y,frac(x)),(ends.y-ends.x)*(frequency/tau));
}
float4 snowRange(float2 dir,float pitchSlope,float radius,float distant){
    float b=dot(eye.xz,dir);
    float reach=sqrt(max(1,radius*radius-dot(eye.xz,eye.xz)+b*b))-b;
    float2 radial=(eye.xz+dir*reach)/radius;
    float h=(eye.y+reach*pitchSlope)/radius;
    float4 layer=0;
    [branch] if(h>-.228&&h<.226){
        float u=atan2(radial.x,radial.y)/tau+.073*distant;
        float2 spine=.118*crest(u,14,.177)+.091*crest(u,41,.546)+.054*crest(u,89,.329);
        float2 crag=.03*crest(u,207,.041)+.016*crest(u,437,.71)+.007*crest(u,907,.826);
        // The northern skyline opens onto low cloud behind the city.
        // Retain the two remote ridgelines on the flanks and to the south.
        float saddle=smoothstep(.39,.79,radial.y)*(1-smoothstep(.26,.87,abs(radial.x)));
        float relief=.51*(1-.78*saddle);
        float peak=.017+.033*distant+relief*(spine.x+crag.x)-.058*saddle;
        float below=peak-h;
        [branch] if(below>-.0013){
            // Fluted rock, wind-swept snow and a lip of light along the
            // sunward side. All detail is anchored to the remote ridge.
            float2 uv=radial*49+float2(12,-7)*h;
            float fold=airNoise(uv*1.83+h*3.77);
            float cleft=airNoise(uv*5.21+fold*1.95+float2(-7,13)*h);
            float grit=airNoise(uv*13.55+cleft*1.53+float2(104,71)*h);
            float flutes=fold*.51+cleft*.35+grit*.14-.5;
            float2 spurs=crest(u+h*.091+fold*.0016,133,.191);
            float slope=(spine.y+.28*crag.y)*relief+spurs.y*.023+flutes*.96;
            float3 sunDir=p;
            float toward=dot(float2(radial.y,-radial.x),sunDir.xz);
            float light=smoothstep(-.43,.86,(sunDir.y-dot(radial,sunDir.xz)*.41-slope*toward)
                                   *rsqrt(1+slope*slope)+flutes*.69);
            float snowLine=.087+.032*distant-.012*spurs.x+.021*abs(slope);
            float snow=smoothstep(-.012,.012,h-snowLine+.062*flutes+.019*(grit-.48));
            float3 rock=lerp(float3(.047,.078,.117),float3(.218,.171,.151),light);
            float3 ice=lerp(float3(.205,.292,.402),float3(.931,.72,.478),light);
            float3 summit=lerp(rock,ice,snow)*(.93+.23*grit+.19*flutes);
            float depthMist=.534+.196*distant+.252*smoothstep(.014,.113,below);
            float3 air=lerp(float3(.244,.307,.387),float3(.454,.458,.494),distant);
            float3 ridge=lerp(summit,air,depthMist);
            float stream=airNoise(radial*16+float2(.23,-.53)*h);
            float deck=h-.021-.029*(stream-.5)-.016*(fold-.5);
            float cloud=exp2(-438*deck*deck)*smoothstep(.16,.79,stream+.31*flutes);
            ridge=lerp(ridge,float3(.821,.61,.442),cloud*.73);
            float visible=smoothstep(-.0013,.0013,below)*smoothstep(-.228,-.064,h)*(1-.88*saddle);
            visible*=lerp(.89,.59,distant)*(1-.51*smoothstep(.008,.139,below));
            layer=float4(ridge,1)*visible;
        }
    }
    return layer;
}
[earlydepthstencil]
float4 RidgePS(RidgeVertex v):SV_Target{
    float inverse=rsqrt(max(.000001,dot(v.ray.xz,v.ray.xz)));
    float2 dir=v.ray.xz*inverse;
    float slope=v.ray.y*inverse;
    float4 front=snowRange(dir,slope,4820,0);
    [branch] if(front.a<1)front+=(1-front.a)*snowRange(dir,slope,9230,1);
    // Continuation through gaps in the skyline, before any airborne draws.
    float4 lowCloud=valleyCloud(safeUnit(v.ray),4500);
    return lowCloud+(1-lowCloud.a)*front;
}
struct Quad {
    float4 pos:SV_POSITION;
    float2 st:TEXCOORD0;
    float4 tint:COLOR0;
    float2 field:TEXCOORD1;
};
float2 corner(uint v){
    return float2((v==1||v==4||v==5)?1:-1,(v==2||v==3||v==5)?1:-1);
}
// A short, incomplete pressure front on the exposed side of the struck
// material. These are depth-tested triangles, so the wall can cut the shell.
Quad shock(uint vertex,uint patchIndex){
    Quad q=(Quad)0;
    float3 axis=dot(n,n)>.0001?safeUnit(n):float3(0,1,0);
    float3 ax=safeUnit(cross(abs(axis.y)<.87?float3(0,1,0):float3(1,0,0),axis));
    float3 ay=cross(axis,ax);
    float2 cell=float2(patchIndex%32,patchIndex/32)+.5+.5*corner(vertex);
    float2 arc=spin(cell.x*(tau/32)),elev=spin(cell.y*(tau/32));
    float3 outwards=(ax*arc.x+ay*arc.y)*elev.x+axis*elev.y;
    float phase=age;
    float radius=energy;
    float3 world=p+outwards*radius+axis*elev.y*(lastPixel.x-radius);
    float rim=1-saturate(abs(dot(outwards,safeUnit(eye-world))));
    float fade=(1-smoothstep(.055,1,phase))*smoothstep(.77,1.9,length(eye-p)/max(radius,.01));
    float shear=smoothstep(-.59,.72,sin(dot(outwards,float3(5,8,-6))+salt*.31));
    q.pos=mul(float4(world,1),vp);
    q.st=outwards.xy*3.1+outwards.z*float2(2.3,-2.1)+float2(salt*.07,phase*.33);
    q.tint=float4(1.85,.692,.21,.28)*((.074+rim*rim)*fade*(.17+.83*shear));
    q.field=float2(4,phase);
    return q;
}
Quad EmberVS(uint v:SV_VertexID,uint i:SV_InstanceID){
    [branch] if(mode==6)return shock(v,i);
#ifdef CROWN_WATER_MASK
    // AI_NAV_TOWN_WORK. 8: smoke over a chimney, 24 puffs that rise and bend in the wind;
    // 9: a lit window from afar. n is the colour, energy how strong.
    [branch] if(mode>7.5){
        Quad s=(Quad)0;
        float2 c2=corner(v);
        s.st=c2;
        // with age 1..4 it is the window itself, on the wall that looks south, east, north or west:
        // energy and salt are half its height and width.
        [branch] if(mode>8.5&&age>.5){
            float3 along=age<1.5||(age>2.5&&age<3.5)?float3(1,0,0):float3(0,0,1);
            float3 wall=age<1.5?float3(0,0,-1):age<2.5?float3(1,0,0):age<3.5?float3(0,0,1):float3(-1,0,0);
            s.tint=float4(n*saturate(3*dot(eye-p,wall)),0);
            s.field=float2(9,0);
            s.pos=mul(float4(p+along*(c2.x*salt)+float3(0,c2.y*energy,0),1),vp);
            return s;
        }
        if(mode>8.5){
            float size=max(.62*energy,.0034*length(eye-p));
            s.tint=float4(n*(energy*smoothstep(2.5,14,length(eye-p))),0);
            s.pos=mul(float4(p+(right*c2.x+up*c2.y)*size,1),vp);
            return s;
        }
        float ha=hash(i+salt*1.317),hb=hash(i+331.19+salt);
        float u=frac(i/24.0+t*.062+salt*.371);
        float gust=1+.35*sin(t*.23+salt)+.2*sin(t*.61+1.7*salt);
        float3 q3=p+float3(0,11.5*u*(1.35-.35*u),0)+float3(1,0,.42)*(gust*(1.2*u+6.5*u*u))+float3(sin(5*u+9*ha+t*.4),.4*sin(7*ha),cos(4*u+9*hb+t*.3))*(.12+.9*u);
        float size=lerp(.24,2.6,pow(u,.8))*(.78+.44*hb);
        float2 roll=spin(ha*tau+u*(1.5-3*hb));
        float d=length(eye-q3);
        float a=.46*energy*smoothstep(0,.04,u)*pow(1-u,1.25)*smoothstep(1.0*size,3.2*size+.2,d);
        s.tint=float4(n*(.82+.36*ha),1)*a;
        s.field=float2(3,ha);
        s.pos=a>.0004?mul(float4(q3+((right*roll.x+up*roll.y)*c2.x+(up*roll.x-right*roll.y)*c2.y)*size,1),vp):float4(0,0,-1,1);
        return s;
    }
#endif
    Quad q=(Quad)0;
    float2 uv=corner(v);
    q.st=uv;
    float a=hash(i+salt*1.317),b=hash(i+331.19+salt),c=hash(137.731*i+salt);
    float3 at=p;
    float3 xx=right,yy=up;
    float mask=0;
    float4 col=float4(1.7,.325,.033,.1);
    float2 sz=energy;
    if(mode>=4){
        bool cast=mode==5;
        float s=.37+1.27*saturate(energy)+.85*sqrt(max(0,energy-1));
        at+=cast?n*(s*.7):0;

        if(i==0){
            sz=s*2.9;
            col=float4(8,1.48,.152,.82);
        }else if(i<3){
            float2 axis=spin(i*1.57+t*2);
            xx=axis.x*right+axis.y*up;
            yy=axis.y*right-axis.x*up;
            sz=float2(s*4.6,s*.145);col=float4(3.0,1.4,.37,.21);
        }else{
            float f=frac(i*.092+t*(1.+b));
            float2 r=spin(a*tau+t*(4+b*5));
            float3 rad=right*r.x+up*r.y;
            at+=rad*s*(cast?(1-f)*2.7+.91:1-f);
            if(!cast)at-=n*(f*(8+10*energy));

            sz=s*(.042+.18*c)*(1-f);
            col=lerp(float4(4,.45,.02,.1),float4(2.5,1.35,.21,.23),b);
            mask=1;
        }
    }else{
        bool stone=mode==3;
        bool quake=mode==1;
        float3 axis=dot(n,n)>.0001?safeUnit(n):float3(0,1,0);
        float3 ax=safeUnit(cross(abs(axis.y)<.87?float3(0,1,0):float3(1,0,0),axis));
        float3 ay=cross(axis,ax);
        float2 radial=spin(a*tau);
        float3 dir=radial.x*ax+radial.y*ay;
        bool low=axis.y>.78;
        float3 lift=float3(0,1,0);
        float time=max(0,age);
        if(!stone&&i>=56){
            // A longer tail of ash on high-energy impacts. Its colour cools
            // while it peels off the first jet. No additional contact beats.
            float u=saturate(time/(.58+.59*b));
            float fade=(1-smoothstep(.24,1,u))*smoothstep(0,.077,time);
            float3 drift=(dir*(.24+.74*b)+axis*(.25+.59*c))*energy;
            at+=drift*(.15+1.3*time/(1+1.6*time))+lift*(7*b*time-4.9*time*time);
            at.x+=sin(7*time+12*c)*time*2;
            float size=max(.00042*length(eye-at),energy*(.0027+.0038*b));
            sz=float2(size,size*(1+.92*c));
            mask=2;
            col=float4(lerp(float3(1.42,.281,.046),float3(.088,.057,.043),saturate(3*u)),.76)*fade;
        }else if(!stone&&i==0){
            float fade=saturate(1-time/.18);
            at+=axis*(.18+energy*.12);
            sz=energy*(.86+.38*(1-fade))*float2(1,quake?.45:.83);
            col=float4(8,2.2,.41,.6)*fade*fade;
        }else if(!stone&&i<29){
            // The contact normal directs the first jet. A ground pulse
            // skims the surface. None of these streaks become loose stone.
            float life=.15+.28*b;
            float fade=saturate(1-time/life);
            float3 vel=energy*(axis*(quake?.48+1.2*b:2.1+4.1*b)+dir*(quake?2.8+4*c:.75+3.6*c));
            float drag=rcp(1+1.68*time);
            at+=vel*(time*drag)+dir*(energy*(.045+.21*b));
            at.y-=4.9*time*time;
            yy=safeUnit(vel*(drag*drag)-lift*(9.8*time));
            xx=safeUnit(cross(safeUnit(eye-at),yy));
            float width=max(.00036*length(eye-at),energy*(.005+.006*b));
            sz=float2(width*(.43+.57*fade),energy*(.04+.23*c)*fade);
            mask=1;
            col=float4(4.3,.52+1.75*b,.095,.35)*fade;
        }else if(i<(stone?9:39)){
            // Short, dull splinters at contact. They disappear within
            // the initial impulse, leaving the actual fragments readable.
            float life=.16+.27*c;
            float fade=1-smoothstep(.3,1,time/life);
            float scale=sqrt(energy);
            float3 vel=scale*(dir*(1.65+2.4*b)+axis*(low?.5+.82*c:1.3+1.6*c));
            if(!low)vel.y+=1.1;
            at+=dir*(energy*.2*c)+vel*time-lift*(4.9*time*time);
            yy=safeUnit(vel-lift*(9.8*time));
            xx=safeUnit(cross(safeUnit(eye-at),yy));
            sz=float2(.014+.016*b,.055+.068*c)*scale;
            float3 grit=lerp(float3(.058,.041,.032),float3(.31,.227,.146),b);
            col=float4(grit,1)*(.82*fade);
            mask=2;
        }else{
            float elapsed=max(0,time-((stone?0:.042)+.093*c));
            float w=saturate(elapsed/((stone?.69:.52)+.41*b));
            float spread=1-(1-w)*(1-w)*(1-w);
            float fade=smoothstep(0,.078,elapsed)*(1-smoothstep(.09,1,w));
            // Roll away from the contact patch. On a wall, keep the
            // centre clear and let gravity carry the dust down the face.
            float lateral=low?.06+.21*b+spread*(.28+.83*c):.44+.37*b+.46*c*spread;
            float outward=low?.047+(.07+.13*b)*w:.075+(.16+.28*c)*spread;
            at+=energy*(dir*lateral+axis*outward);
            if(!low)at.y-=2.7*elapsed*elapsed;
            float2 roll=spin((a-.5)*(low?.31:1.8)+w*.29);
            xx=right*roll.x+up*roll.y;
            yy=up*roll.x-right*roll.y;
            mask=3;
            float aspect=low?.31+.42*abs(safeUnit(eye-at).y):.74;
            sz=energy*(.085+.14*c+.24*spread)*float2(1,aspect);
            float opacity=fade*(stone?.23+.17*b:.13+.105*b);
            float3 dust=lerp(float3(.145,.099,.07),float3(.56,.414,.286),b);
            if(!stone)dust+=float3(.74,.19,.038)*saturate(1-5*time);
            col=float4(dust,1)*opacity;
        }
    }
    float d=length(eye-at);
    // Crown battle uses the same geometry and timing for both casters.
    if(lastPixel.y>0.5 && mode!=3)col.rgb=float3(col.r,max(col.g,col.r*.78),max(col.b,col.r*.17));
    float span=mode<4?max(sz.x,sz.y):0;
    float nearFade=mask==3?smoothstep(.9*span,3.4*span+.1,d):1;
    q.tint=col*(nearFade*smoothstep(.09+.26*span,max(1.5,1.45*span),d));
    q.field=float2(mask,a);
    q.pos=mul(float4(at+xx*uv.x*sz.x+yy*uv.y*sz.y,1),vp);
    if(q.tint.a<=.0003)q.pos=float4(0,0,-1,1);
    return q;
}

float4 EmberPS(Quad q):SV_Target {
#ifdef CROWN_WATER_MASK
    // Oiled paper in a wooden frame, with a flame somewhere behind it.
    [branch] if(q.field.x>8.5){
        float2 e=1-abs(q.st);
        float bars=smoothstep(.03,.12,abs(q.st.x))*smoothstep(.03,.12,abs(q.st.y));
        return q.tint*(saturate(e.x*9)*saturate(e.y*9)*(.30+.70*bars)*(.62+.38*exp2(-2.2*dot(q.st-float2(.2,-.35),q.st-float2(.2,-.35)))));
    }
#endif
    [branch] if(q.field.x>3.5){
        float torn=airNoise(q.st)+.32*airNoise(3.37*q.st);
        return q.tint*smoothstep(.33,1,torn);
    }
    float r2=dot(q.st,q.st);
    clip(1-r2);
    float a=q.field.y;
    float shape;
    if(q.field.x<.5)shape=exp2(-14*r2)*saturate(1-sqrt(r2));
    else if(q.field.x<1.5)shape=saturate(1-r2);
    else if(q.field.x<2.5)shape=1-smoothstep(.18,.94,r2+.33*q.st.x*q.st.y);
    else {
        float noise=.08*sin(dot(q.st,float2(8,5))+6*a)+.053*cos(dot(q.st,float2(5,-12))+5*a);
        shape=(1-smoothstep(0,.94,r2+noise))*(1-r2);
    }
    return q.tint*shape;
}

Texture2D<float4> hdr:register(t0);
Texture2D<float> depth:register(t1);
Texture2D<float4> lensSource:register(t2);
Texture2D<float4> lensMid:register(t3);
Texture2D<float4> lensWide:register(t4);
SamplerState lin:register(s0);
SamplerState outsideBlack:register(s1);
#include "bloom_filter.hlsli"
struct Screen {float4 pos:SV_POSITION;float2 uv:TEXCOORD0;};
Screen ToneVS(uint i:SV_VertexID){
    Screen s;
    s.uv=float2((i<<1)&2,i&2);
    s.pos=float4(s.uv*float2(2,-2)+float2(-1,1),0,1);
    return s;
}

// Crown's camera uses the engine's linear HDR pyramid filter independently
// of debug post settings (Jimenez, SIGGRAPH 2014, and GPU Gems ch.21,
// reviewed 2026-12-16). Look beyond the extraction footprint to distinguish
// a bright facet from a continuous gilded seam or broad sunlit panel.
float rimPeak(float2 uv){
    float3 c=hdr.SampleLevel(outsideBlack,uv,0).rgb;
    return max(c.r,max(c.g,c.b));
}
float compactReflection(float2 uv,float highest,float mean,float energy){
    float2 d=texel*7;
    float2 a=float2(d.x,0),b=float2(0,d.y);
    float2 c=d*.707107,e=c*float2(1,-1);
    float4 positive=float4(rimPeak(uv+a),rimPeak(uv+b),rimPeak(uv+c),rimPeak(uv+e));
    float4 negative=float4(rimPeak(uv-a),rimPeak(uv-b),rimPeak(uv-c),rimPeak(uv-e));
    float4 paired=min(positive,negative);
    float strip=max(max(paired.x,paired.y),max(paired.z,paired.w));
    float surround=.125*dot(positive+negative,1);
    float extent=max(.88*strip,1.32*surround)/highest;
    float isolated=1-smoothstep(.212,.631,extent);
    float area=lerp(1,.39,smoothstep(.112,.676,mean/highest));
    return smoothstep(5.1,15.6,highest)*isolated*area*saturate(.67*energy);
}
// Overlapping weights sum to one per axis before the quarter-size reduction.
float4 ExtractPS(Screen s):SV_Target{
    const float kernel[6]={.25,.75,1,1,.75,.25};
    int2 origin=int2(s.pos.xy)*4-1;
    float3 sum=0;
    float highest=0,mean=0;
    [unroll] for(int j=0;j<6;++j){
        [unroll] for(int i=0;i<6;++i){
            // Out-of-image Load returns zero. Do not repeat a glint from
            // the edge of the frame along the length of the aperture.
            float3 c=clamp(hdr.Load(int3(origin+int2(i,j),0)).rgb,0,48);
            float peak=max(c.r,max(c.g,c.b));
            float w=kernel[i]*kernel[j]*(1.0/16.0);
            float knee=saturate((peak-.89)/.92);
            float bright=max(peak-1.35,.46*knee*knee);
            sum+=c*(bright*w/max(.89,peak));
            highest=max(highest,peak);
            mean+=peak*w;
        }
    }
    float energy=max(sum.r,max(sum.g,sum.b));
    // Alpha carries only compact, very bright sources. Large uniformly
    // lit panels contribute to the soft glow but do not form spikes.
    float spike=0;
    [branch] if(highest>5.1)
        spike=compactReflection((origin+3)*texel,highest,mean,energy);
    return float4(sum/(1+.251*energy),spike);
}
float4 ReducePS(Screen s):SV_Target{
    return float4(FilterBloom13(lensSource,outsideBlack,s.uv,texel,false,1),0);
}
float3 glowLevel(Texture2D<float4> source,float2 uv,float2 radius){
    float2 d=float2(radius.x,-radius.y);
    return .25*(source.SampleLevel(outsideBlack,uv+radius,0).rgb
               +source.SampleLevel(outsideBlack,uv-radius,0).rgb
               +source.SampleLevel(outsideBlack,uv+d,0).rgb
               +source.SampleLevel(outsideBlack,uv-d,0).rgb);
}
float3 diffraction(float2 uv){
    float4 light=lensSource.SampleLevel(outsideBlack,uv,0);
    return light.a*(.18+.82*saturate(1.17*light.rgb));
}
float4 AperturePS(Screen s):SV_Target{
    float3 nearGlow=glowLevel(lensSource,s.uv,texel*.61);
    float3 midGlow=glowLevel(lensMid,s.uv,texel*1.67);
    float3 farGlow=glowLevel(lensWide,s.uv,texel*3.83);
    float3 glow=.102*nearGlow+.075*midGlow+.054*farGlow;
    glow/=1+.94*max(glow.r,max(glow.g,glow.b));
    // Two perpendicular aperture directions. A finite, decaying kernel
    // keeps the streaks short and follows the current frame's reflections.
    float2 u=texel*float2(.965926,.258819);
    float2 v=texel*float2(-.258819,.965926);
    const float shoulder[6]={.244,.173,.112,.075,.044,.021};
    float3 spikes=0;
    [unroll] for(int k=0;k<6;++k){
        float radius=.94+1.19*k;
        spikes+=shoulder[k]*(diffraction(s.uv+u*radius)+diffraction(s.uv-u*radius)
                           +diffraction(s.uv+v*radius)+diffraction(s.uv-v*radius));
    }
    return float4(glow+spikes/(1+2*spikes),1);
}

// Reconstructed HDR is display-sized. Depth is still the jittered raster.
int2 depthPixel(float2 uv,float2 extent) {
    float2 jitter=.5*float2(vp._31,-vp._32);
    return clamp(int2((uv+jitter)*extent),0,int2(extent)-1);
}
// Reconstruct contact offsets on the actual depth grid in metres,
// with screen Y pointing down and view Y pointing up.
float viewZ(int2 pixel){
    uint w,h;
    depth.GetDimensions(w,h);
    float d=depth.Load(int3(clamp(pixel,int2(0,0),int2(w,h)-1),0));
    return vp._43/(d-vp._33);
}
float3 deltaView(int2 pixel,float3 ray,float2 grid,float z,int2 offset){
    float z1=viewZ(pixel+offset);
    return ray*(z1-z)+float3(grid*offset*z1,0);
}
float occluder(float3 v,float3 normal,float bias){
    float d2=dot(v,v);
    float falloff=saturate(1-d2*.31);
    return max(0,dot(normal,v)-bias)*rsqrt(.0004+d2)*falloff*falloff;
}
float contactShade(int2 pixel,float2 uv,float z,float2 extent){
    float2 focal=float2(1/vp._11,-1/vp._22);
    float2 grid=2*focal/extent;
    float3 ray=float3((2*uv-1)*focal,1);
    float3 east=deltaView(pixel,ray,grid,z,int2(1,0));
    float3 west=deltaView(pixel,ray,grid,z,int2(-1,0));
    float3 south=deltaView(pixel,ray,grid,z,int2(0,1));
    float3 north=deltaView(pixel,ray,grid,z,int2(0,-1));
    // Reconstruct from the closer pair to avoid bending a thin silhouette
    // toward distant geometry across a gap.
    float3 dx=abs(east.z)<abs(west.z)?east:-west;
    float3 dy=abs(south.z)<abs(north.z)?south:-north;
    float3 face=cross(dx,dy);
    float3 normal=face*rsqrt(max(dot(face,face),1e-16));
    float bias=.009+z*z*.00000058;
    float radius=clamp(.96/(abs(grid.y)*z),2,16);
    int r=int(round(radius));
    int k=max(1,int(round(.35*radius)));
    float sum=0;
    [unroll] for(int s=-1;s<=1;s+=2){
        sum+=occluder(deltaView(pixel,ray,grid,z,int2(s*k, k)),normal,bias);
        sum+=occluder(deltaView(pixel,ray,grid,z,int2(s*k,-k)),normal,bias);
        sum+=occluder(deltaView(pixel,ray,grid,z,int2(s*r,0)),normal,bias);
        sum+=occluder(deltaView(pixel,ray,grid,z,int2(0,s*r)),normal,bias);
    }
    float valid=1-smoothstep(.8,1.6,max(abs(dx.z),abs(dy.z)));
    return 1-min(.31,.135*sum)*valid*(1-smoothstep(195,350,z));
}
float luminance(float3 c){return dot(c,float3(.2126,.7152,.0722));}
float lumaContrast(float3 c){
    float y=max(0,luminance(c));
    return y/(.34+y);
}
float3 filterEdges(float2 uv,float3 color){
    float3 w=hdr.SampleLevel(lin,uv-float2(texel.x,0),0).rgb;
    float3 e=hdr.SampleLevel(lin,uv+float2(texel.x,0),0).rgb;
    float3 n0=hdr.SampleLevel(lin,uv-float2(0,texel.y),0).rgb;
    float3 s=hdr.SampleLevel(lin,uv+float2(0,texel.y),0).rgb;
    float dx=abs(lumaContrast(e)-lumaContrast(w));
    float dy=abs(lumaContrast(s)-lumaContrast(n0));
    // Keep straight runs and isolated highlights. Bound the contribution
    // of a single HDR neighbour next to a dark outline.
    float3 around=max(.25*(w+e+n0+s),0);
    float weight=.42*smoothstep(.038,.24,min(dx,dy));
    weight*=saturate((.28+luminance(color))/(.001+luminance(around)));
    return lerp(color,around,weight);
}
float3 valleyAir(float3 rgb,float3 path){
    float3 target=eye+path;
    float distanceM=length(path);
    float3 ray=path/max(distanceM,.01);
    float3 sunDir=p;
    // A light, cool upper atmosphere above a denser layer trapped in the
    // ravines. Integrate exponential extinction between both *world* heights.
    float start=max(-160,eye.y);
    float delta=(max(-160,target.y)-start)/205;
    float density=exp(-start/205);
    float integral=abs(1-exp(-delta))/max(.001,abs(delta));
    density*=abs(delta)<.001?1-.5*delta:integral;
    // More suspended water on the outer shoulders of the watershed.
    // Sample the broad belt along the segment, never by screen position.
    float2 crossing=eye.xz+path.xz*.81;
    float rim=smoothstep(569,1052,max(abs(crossing.x),.81*crossing.y));
    float optical=max(distanceM-49,0)*(.000066+.000235*density+.000246*rim);
    float haze=1-exp(-optical);
    float forwardScatter=pow(saturate(dot(ray,sunDir)),6);
    float sideLight=smoothstep(-.82,.45,dot(ray.xz,sunDir.xz));
    float3 lowAir=lerp(float3(.166,.219,.297),float3(.406,.347,.282),sideLight);
    float3 air=lerp(float3(.155,.219,.291),lowAir,saturate(density));
    air+=float3(.518,.329,.195)*forwardScatter;

    // Project a broad, world-anchored cloud penumbra along the key light.
    // High spires emerge above it. Avoid an exposure change when turning.
    float2 shadeUV=(target.xz-target.y*(sunDir.xz/max(.05,sunDir.y)))*.00134+float2(2.34,9.76);
    float cloud=airNoise(shadeUV)*.78+airNoise(shadeUV*2.63+.381)*.22;
    float sunlit=smoothstep(.23,.78,cloud);
    float high=smoothstep(187,586,target.y);
    float beam=lerp(lerp(.737,1.092,sunlit),1.165,high);
    // Preserve the dark stones beside the trim. Lift existing amber
    // reflections in the linear image, with a shoulder before the spell core.
    float y=luminance(rgb);
    float highlight=smoothstep(.051,.32,y);
    float amber=smoothstep(.24,.568,(rgb.r-rgb.b)/(.048+rgb.r))*smoothstep(.018,.104,rgb.g-rgb.b);
    beam*=1+highlight*(.098+amber*(.177+.32*high));
    float warm=highlight*lerp(.53,1,max(high,sunlit));
    rgb*=lerp(float3(.857,.971,1.13),float3(1.074,1.022,.88),warm);
    rgb*=lerp(beam,1,smoothstep(.61,2.89,y));
    float4 lowCloud=valleyCloud(ray,distanceM);
    float3 through=lerp(rgb,air,haze);
    return through*(1-lowCloud.a)+lowCloud.rgb;
}
// Roll off the peak channel as a common scale before the display curve.
// Retain some of the source hue in intense metallic highlights. No exposure
// adaptation or corner vignette as the camera turns around the city.
float3 displayColour(float3 linearRGB){
    float peak=max(linearRGB.r,max(linearRGB.g,linearRGB.b));
    float excess=max(0,peak-.62);
    float scale=(min(.62,peak)+excess/(1+.328*excess))/max(.00001,peak);
    float3 c=linearRGB*scale;
    float3 mapped=(c*(2.51*c+.03))/(c*(2.43*c+.59)+.14);
    float white=max(mapped.r,max(mapped.g,mapped.b));
    float3 hue=linearRGB*(white/max(peak,.00001));
    float3 display=lerp(mapped,hue,.225*smoothstep(.39,1.56,peak));
    // Recover colour separation on sunlit gold after the shoulder. This
    // transfer preserves linear Rec.709 luminance, leaves near-neutral light
    // unchanged, and has no effect on the shadows and ordinary facades.
    float3 ratios=linearRGB/max(.00001,peak);
    float gold=smoothstep(1.23,3.22,peak)*smoothstep(.076,.29,ratios.g-ratios.b);
    gold*=smoothstep(-.049,.06,ratios.r-ratios.g)*smoothstep(.36,.596,ratios.g);
    float red=min(max(0,.992-display.r),.142*display.g);
    float blue=min(.41*display.b,2.86*red);
    float green=(.2126*red-.0722*blue)/.7152;
    return display+gold*float3(red,-green,-blue);
}
float4 TonePS(Screen s):SV_Target{
    float2 uv=s.uv;
    uint w,h;
    depth.GetDimensions(w,h);
    float2 extent=float2(w,h);
    int2 pixel=depthPixel(uv,extent);
    float d=depth.Load(int3(pixel,0));
    float z=vp._43/(d-vp._33);
    [branch] if(mode>0){
        float4 field=lensMid.SampleLevel(lin,uv,0);
        [branch] if(field.w>.0001){
            // No leakage across a foreground silhouette at either endpoint.
            // Bound the total deflection from overlapping energy volumes.
            float entry=field.z/field.w;
            float2 offset=field.xy*min(1,.032*rsqrt(max(1.e-8,dot(field.xy,field.xy))));
            float2 border=min(uv,1-uv);
            offset*=smoothstep(0,.036,min(border.x,border.y));
            float2 dest=clamp(uv+offset,.5*texel,1-.5*texel);
            int2 dstPixel=depthPixel(dest,extent);
            float rear=vp._43/(depth.Load(int3(dstPixel,0))-vp._33);
            float gate=smoothstep(0,max(.17,.003*entry),min(z,rear)-entry);
            uv=lerp(uv,dest,gate);
            pixel=depthPixel(uv,extent);
            d=depth.Load(int3(pixel,0));
            z=vp._43/(d-vp._33);
        }
    }
    float3 rgb=max(hdr.SampleLevel(lin,uv,0).rgb,0);
    [branch] if(salt==0)rgb=filterEdges(uv,rgb);
    [branch] if(z<350){
        float lit=smoothstep(1,3,luminance(rgb));
#if defined(CROWN_WATER_MASK)
        // With water in the picture the solids have got this shade before it
        // was drawn (ContactPS in crown_flood.hlsli). Here it would be traced
        // on the spray in front of them.
        lit=max(lit,lastPixel.x);
        [branch]if(lit<1)
#endif
        rgb*=lerp(contactShade(pixel,uv,z,extent),1,lit);
    }
    [branch] if(d<1)
        rgb=valleyAir(rgb,z*viewRay(uv));
    // Crop the rounded-up quarter-size texture for odd viewport sizes.
    rgb+=lensSource.SampleLevel(lin,uv*float2(age,energy),0).rgb;
#if defined(CROWN_WATER_MASK)
    // AI_NAV_CROWN_DAYS. The hour: the sky is the picture of one morning, so evening and
    // night are laid over the light of all of it. Fire and magic keep theirs.
    [branch] if(lastPixel.y>0){
        const float night=floor(lastPixel.y)/255,dusk=frac(lastPixel.y)/.99;
        const float own=smoothstep(1.4,4,luminance(rgb));
        rgb*=lerp(1,float3(1.17,.89,.66),dusk*(1-.7*night));
        rgb*=lerp(1,lerp(float3(.150,.205,.335),.8,own),night);
        [branch] if(d>=1&&night>.3){
            float3 r=normalize(viewRay(uv));
            rgb*=lerp(1,.42,night);
            float2 q=r.xz/(1.05+r.y)*170,cell=floor(q),f=frac(q)-.5;
            float3 h=frac(cell.xyx*float3(.1031,.1030,.0973));
            h+=dot(h,h.yzx+33.33);
            float2 k=frac((h.xx+h.yz)*h.zy);
            float star=step(.982,k.x)*smoothstep(.11,.02,length(f-.5*(k-.5)));
            rgb+=star*(.25+.75*k.y)*night*smoothstep(.02,.25,r.y)*float3(.75,.85,1);
        }
    }
#endif
    rgb=displayColour(rgb);
    return float4(pow(saturate(rgb),.454545),1);
}
