// The silhouettes stay geometric at small sizes. All paths are constructed
// from the same animated anchors as the meshes (no screen-centre proxies).
float2 screenOf(float3 pt){
    float4 q=mul(float4(pt,1),view);
    return q.xy*float2(.5*right.w,-.5)/max(.0001,q.w);
}
float band(float d,float thick){return 1-smoothstep(thick,thick+1.6*viewport.w,abs(d));}
float2 localLine(float2 p,float2 start,float2 end){
    float len=max(.001,length(end-start));
    float2 d=(end-start)/len,q=p-start;
    return float2(dot(q,d)/len,dot(q,float2(-d.y,d.x)));
}
float3 stroke(float2 p,float2 a,float2 b,float width,float3 dye,float curl){
    float2 s=localLine(p,a,b);
    float t=saturate(s.x);
    float y=s.y-curl*t*(1-t);
    float d=abs(y)/max(.0002,width*(t+.08)*(1-t*t)*2.4);
    return (dye*(.77*exp2(-.54*d)+2.88*exp2(-d*d))+.82*exp2(-9*d))*
        smoothstep(0,.15,t)*(1-smoothstep(.91,1,t));
}
float3 flash(float2 p,float r,float angle,float3 dye){
    float2 q=abs(turn(p,angle))/max(.001,r);
    float3 fire=dye*(.24*exp2(-2.95*length(q))+2.14*exp2(-14*length(q)));
    float h=q.x+q.y*38,v=q.y+q.x*24;
    fire+=dye*(1.75*exp2(-h)+1.26*exp2(-v));
    float white=1-smoothstep(.84,1.1,min(h*1.12,v*1.61)+q.x*q.y*46);
    return fire+float3(3.9,3.4,3.05)*white;
}
// Radial angular bins produce a single hand-shaped blade per ray. No random
// phase advancing during the hold; only the silhouette expands and decays.
float3 breaks(float2 p,float age,float radius,float twist,float3 dye){
    if(age<=0||age>=1)return 0;
    float k=saturate(age*1.76);
    float2 q=p/max(.006,radius*(1-pow(1-k,3)));
    float r=length(q);
    float turnIndex=atan2(q.y,q.x+.0000001)/tau+.5;
    float blade=turnIndex*29+r*twist;
    float seed=hash(floor(blade)*.76554+2);
    float j=abs(frac(blade)-.5);
    float reach=.175+.825*seed*seed;
    float at=r/max(.014,reach);
    float span=.05+.26*(1-saturate(at));
    float slice=1-smoothstep(span*.73,span,j);
    float alpha=smoothstep(.02+.64*age,.16+.65*age,r)*(1-smoothstep(.74,.98,at));
    float rim=exp2(-abs(r-.66)*116)*(.25+.75*step(j,.21));
    return (dye*(slice*2.3*alpha+rim)+slice*alpha*step(j,.056))*(1-smoothstep(.26,1,age));
}
float3 signet(float2 p,float radius,float angle,float3 dye,float heart){
    if(radius<.006)return 0;
    float2 q=turn(p,angle)/radius;
    float r=length(q);
    float a=atan2(q.y,q.x+.000001);
    float strokeWidth=max(.006,viewport.w/radius);
    float circle=band(r-.968,strokeWidth)*(.5+.5*step(.04,cos(a*3.)));
    float compass=band(r-.835,strokeWidth*1.75)*step(.24,cos(a*7.3));
    float tick=band(r-.917,.037)*step(.957,cos(a*36.));
    float2 k=abs(q);
    float fleur=band(k.x+k.y-.84,strokeWidth*1.3);
    float2 s=abs(turn(q,.785398));
    float inner=band(s.x+s.y-.83,strokeWidth);
    float cap=band(min(k.x,k.y),.006)*band(r-.91,.17);
    float outer=circle+compass+tick+fleur+inner+cap;
    float2 h=p/radius;
    h.x=abs(h.x)*1.08;
    h.y-=.025;
    float sd=length(float2(h.x,h.y+sqrt(h.x)*.64-.119))-.454;
    float center=heart>0?band(sd,.034)+.5*exp2(-abs(sd)*19):
        band(.64*max(k.x,k.y)+1.8*min(k.x,k.y)-.42,.018);
    return dye*(outer*1.86+center*3.4+exp2(-abs(r-.84)*9)*.32+
        exp2(-r*2.5)*.26)+outer*.07+center*.24;
}
float drive(float2 p,float angle,float age){
    float2 q=turn(p,angle);
    float key=floor(q.y*188);
    float seed=hash(key+15);
    float span=frac(.53*q.x+seed*13-age*(1.15+seed));
    float lineWeight=exp2(-abs(frac(q.y*188)-.5)*6.2);
    return lineWeight*smoothstep(.69,1,span)*smoothstep(.16,.71,length(p*float2(1,1.21)));
}
float3 finishTake(float3 c,float2 uv){
    float t=theatre.x;
    float2 p=(uv-.5)*float2(right.w,1);
    float3 inkLight=0;
    float2 impact=screenOf(strike.xyz);
    float2 gate=screenOf(ward.xyz);
    float2 hand=screenOf(palm.xyz);
    float2 boss=screenOf(steel.xyz);
    float2 q=p-impact;
    float2 aim=screenOf(nock.xyz+arrowAxis.xyz*.55);
    if(t<2.68){
        float w=steel.w;
        float hit=after(w,10);
        float wind=pulse(t,.64,1.37,1.84,2.01);
        float anticipation=pulse(t,1.68,1.9,1.99,2.065);
        float2 contact=p-gate;
        c*=1-.49*anticipation-.26*hit;
        inkLight+=wind*.23*drive(p,.115,t*1.7)*smoothstep(.21,.5,length(p))*float3(.98,.69,.32);
        if(t>=1.36&&w<.02){
            float2 seal=contact*float2(2.3,1);
            seal.x+=contact.y*.084;
            inkLight+=signet(seal,.32,-.88+t*.61,float3(.46,.071,.83),0)*
                        pulse(t,1.36,1.45,1.94,2.02)*.88;
        }
        inkLight+=wind*flash(p-boss,.097,-.16,brass);
        inkLight+=stroke(p,boss+float2(-.71,.27),boss+float2(.018,-.035),.008,brass,-.14)*wind;
        inkLight+=stroke(p,boss+float2(-.53,.12),boss+float2(.02,-.056),.004,brass,-.09)*wind;
        if(w>=0){
            float2 burst=contact*float2(.97,.88);
            inkLight+=flash(burst,.43-w*.31,.22,brass)*hit*2;
            inkLight+=breaks(burst,w/.52,.78,.43,brass);
            inkLight+=breaks(burst.yx,w/.29,.52,-.24,float3(.51,.33,1));
            inkLight+=stroke(p,gate+float2(-.69,.11),gate+float2(.78,-.17),.024,brass,0)*hit;
            float r=length(burst*float2(2.7,1));
            inkLight+=brass*exp2(-abs(r-.09-.53*(1-exp2(-w*14)))*142)*3.2*after(w,6);
        }
    }else if(t<5.33){
        float f=nock.w,lock=pulse(t,3.71,4.32,4.48,4.59);
        float2 tail=screenOf(nock.xyz+arrowAxis.xyz*(.02-.24*smoothstep(4.51,4.65,t)));
        inkLight+=flash(p-aim,.06+.046*lock,-.18,frost)*lock;
        inkLight+=stroke(p,tail,aim,.0045,frost,0)*lock;
        if(f>=0&&f<.37){
            inkLight+=stroke(p,tail,aim,.014,frost,.017*sin(31*f));
            inkLight+=stroke(p,tail,aim,.004,float3(.72,.82,1),-.082*sin(39*f));
            inkLight+=drive(p,-.043,t*1.35)*frost*.16*smoothstep(.32,.65,length(p))*pulse(f,0,.04,.075,.2);
            inkLight+=flash(p-aim,.19,.18,frost)*after(f,11);
        }
        float b=ward.w;
        if(b>=0){
            c*=1-.48*after(b,8);
            inkLight+=breaks(q,b/.36,.49,.72,frost);
            inkLight+=flash(q,.32,-.26,frost)*after(b,8);
            inkLight+=signet(q,.178*smoothstep(0,.134,b),-b*1.91,frost,0);
        }
    }else if(t<8.55){
        // Match the star's projected centre to a live palm on the incoming cut.
        float ready=pulse(t,5.02,5.31,7.72,7.98);
        float spring=.47*ready+.53*smoothstep(5.47,7.24,t)*(1-smoothstep(7.56,7.94,t));
        float flick=after(palm.w,5.9);
        float2 e=p-hand;
        // Keep the archer's seal visible on the enemy through the wide.
        inkLight+=signet(q,.053,-.71+.3*(t-5.33),frost,0);
        float3 charge=lerp(frost,carmine,smoothstep(5.31,5.76,t));
        float ribbon=0,goldTrim=0;
        float2 a=screenOf(sweep[0].xyz);
        [unroll]for(int j=1;j<7;j++){
            float2 b=screenOf(sweep[j].xyz);
            float2 v=b-a;
            float l=max(.000001,dot(v,v));
            float k=saturate(dot(p-a,v)/l);
            float w=saturate(1-(j-1+k)/6.);
            float d=length(p-a-v*k);
            ribbon=max(ribbon,w*exp2(-126*d));
            goldTrim=max(goldTrim,w*exp2(-388*abs(d-.014*w)));
            a=b;
        }
        inkLight+=(charge*ribbon*2.15+brass*goldTrim)*pulse(t,5,5.35,7.98,8.32);
        inkLight+=flash(e,.048+.055*spring+.127*flick,-.49,charge)*(.82*ready+flick);
        inkLight+=signet(e,.134*spring+.039*flick,t*2.5,charge+.08*brass,1);
        inkLight+=signet(e,.182*spring,-t*1.4,charge,1)*.43;
        inkLight+=breaks(e,palm.w/.42,.45,1.21,carmine);
        c*=1-.34*pulse(t,7.55,7.78,7.88,7.96);
        if(t>=7.9){
            float2 pointOfRelease=screenOf(flare.xyz);
            inkLight+=flash(p-pointOfRelease,.33,-.21,brass)*flick;
            inkLight+=breaks(p-pointOfRelease,palm.w/.29,.63,.27,brass);
        }
    }else if(t<10.34){
        float a=strike.w;
        float lock=smoothstep(8.59,8.94,t);
        float2 glow=p-impact;
        if(a<0){
            float squeeze=smoothstep(9.008,9.18,t);
            float r=lerp(.176,.278,lock)*(1-.914*squeeze);
            c*=1-.28*lock-.59*squeeze;
            inkLight+=signet(glow,r,-1.1-.81*lock,frost,0)*(1-lock);
            inkLight+=signet(glow,r,1.02*lock,carmine+.187*brass,1)*lock;
            inkLight+=flash(glow,.17*lock,.35,brass)*squeeze;
        }else{
            float bright=after(a,8);
            float3 corona=lerp(brass,carmine,smoothstep(0,.56,a));
            float2 burst=turn(q,.31);
            burst.y*=1.17;
            float radius=length(burst);
            c*=1-.54*after(a,5);
            inkLight+=breaks(burst,a/.66,1.14,2.42,corona)*1.97;
            inkLight+=breaks(-burst.yx,a/.32,.89,-.71,float3(1,.71,.17));
            inkLight+=flash(q,.59+.13*bright,.27,corona)*bright*1.61;
            inkLight+=stroke(p,impact+float2(-1,.264),impact+float2(1,-.264),.015,brass,0)*bright;
            float wake=abs(radius-(1-exp2(-a*10))*.79);
            inkLight+=corona*(3.42*band(wake,.003)+.81*exp2(-wake*77))*after(a,3.6);
            inkLight+=drive(p,.29,t*1.4)*after(a,3)*brass;
        }
    }
    if(t>=7.9&&t<8.92){
        float2 head=screenOf(flarePath(flare.w));
        float2 tail=screenOf(flarePath(flare.w-.51));
        float force=1-smoothstep(8.74,8.92,t);
        inkLight+=stroke(p,tail,head,.017,brass,.18)*force;
        inkLight+=stroke(p,tail,head,.025,carmine,-.21)*force;
        inkLight+=flash(p-head,.14,.16,carmine+.25*brass)*force;
        inkLight+=signet(p-head,.06,12*flare.w,brass,1)*force;
    }
    return max(c+inkLight,0);
}
