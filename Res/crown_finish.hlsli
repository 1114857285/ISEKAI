// AI_NAV_CROWN_FINISH. The shader runs only for the Crown Fall instance
// stream, whose unused UV bias holds a negative material code. World-scale
// derivatives stay outside the branch so grazing walls do not shimmer.
float3 CrownTurn(float4 q,float3 v){
    return v+2*cross(q.xyz,cross(q.xyz,v)+q.w*v);
}
float CrownGrain(float2 p) {
    float2 a=floor(p);
    float2 t=frac(p);
    t*=t*(3-2*t);
    return lerp(lerp(BlockSurfaceHash(a),BlockSurfaceHash(a+float2(1,0)),t.x),
                lerp(BlockSurfaceHash(a+float2(0,1)),BlockSurfaceHash(a+1),t.x),t.y);
}
float CrownRule(float dist,float halfWidth,float filterWidth) {
    float aa=max(.0007,filterWidth);
    return saturate(halfWidth/aa)*(1-smoothstep(halfWidth-aa,halfWidth+aa,abs(dist)));
}
// Pressed facets on a sheet of gold. Both position and facet orientation are
// sampled once in material space. The camera footprint filters the reflected
// disc along the two axes of the sheet; a stationary observer sees no noise.
float CrownFacet(float2 chart,float2 footprint,float3 h,float size,float seed) {
    float2 cell=chart/size+seed;
    float3 v=frac(float3(floor(cell).xyx)*float3(.1031,.1030,.0973));
    v+=dot(v,v.yxz+33.33);
    float3 u=frac((v.xxy+v.yzz)*v.zyx);
    float2 slope=(u.xy-.5)*1.93;
    float3 face=normalize(float3(slope,1));
    float2 centre=.5+.54*(frac((v.yz+v.zx)*v.xx)-.5);
    float2 offset=frac(cell)-centre;
    float2 lens=footprint/size;
    float r=.082+.072*u.z;
    float2 variance=r*r+.16*lens*lens;
    float profile=dot(offset*offset,rcp(variance));
    float filterGain=r*r*rsqrt(variance.x*variance.y);
    float angular=1-saturate(dot(face,h));
    return filterGain*exp2(-profile-(617-201*u.z)*angular)*
        (1-smoothstep(.41,1.14,max(lens.x,lens.y)));
}
float3 CrownGlints(PrimitivePixelInput input,float3 normal,float3 halfDir,
                   float3 dx,float3 dy,float light,float vis,float metal,float3 base) {
    float direct=smoothstep(.025,.53,light)*smoothstep(.13,.9,vis);
    float gilded=smoothstep(.20,.61,metal)*smoothstep(.05,.27,base.g-base.b);
    float4 frame=input.surfaceStain;
    float3 p=CrownTurn(frame,input.positionWS+input.textureTransform.xyz);
    float3 n=CrownTurn(frame,normal);
    float3 tangent=normalize(cross(abs(n.y)>.83?float3(0,0,1):float3(0,1,0),n));
    float3 binormal=cross(n,tangent);
    float3 v=CrownTurn(frame,halfDir);
    float3 h=float3(dot(v,tangent),dot(v,binormal),dot(v,n));
    float3 a=abs(n);
    float3 pixel=abs(CrownTurn(frame,dx))+abs(CrownTurn(frame,dy));
    bool cap=a.y>max(a.x,a.z);
    float2 chart=cap?p.xz:(a.x>a.z?p.zy:p.xy);
    float2 footprint=cap?pixel.xz:(a.x>a.z?pixel.zy:pixel.xy);
    float major=CrownFacet(chart,footprint,h,3.61,27.717);
    float minor=CrownFacet(chart,footprint,h,.772,65.817);
    // Raised rosettes and the returns of the large flutes survive at
    // street-block distance. A decorrelated chart also breaks the common
    // horizontal courses of two adjacent facades in the same view.
    float2 damask=float2(dot(chart,float2(.812f,-.583f)),dot(chart,float2(.583f,.812f)));
    float3 sweep=float3(dot(h.xy,float2(.812f,-.583f)),dot(h.xy,float2(.583f,.812f)),h.z);
    float scale=smoothstep(63,403,distance(input.positionWS,CameraPosition.xyz));
    float raised=CrownFacet(damask,footprint,sweep,8.27,348.415);
    float crest=CrownFacet(chart.yx,footprint.yx,h.yxz,13.66,112.28);
    // A wide, softer return from the rest of the leaf carries the warm
    // sunlight between glints. Keep the base GGX and occlusion calculation.
    float broad=.047+.259*pow(saturate(h.z),7);
    float reflected=major*33+minor*18+scale*(raised*43+crest*33);
    uint polish=(uint(round(-input.textureTransform.w))-32u)>>3;
    float strength=polish==3u?1.09:polish==2u?.69:polish==1u?.34:0;
    return strength*gilded*direct*(float3(1,.584,.139)*broad+
        reflected*float3(1,.854,.532));
}
// AI_NAV_CROWN_MOUNTAIN. Stone of a mountain looks like the ground beside it: the
// rock, turf and scree of Landscape (crown_ground.hlsl), by the place it had there.
// skin: a stone on top. What was inside the mountain is bare.
float4 MassifHash(int2 cell){
    uint4 h=uint4(cell.x,cell.x+1,cell.x,cell.x+1)*0x8da6b343u+uint4(cell.y,cell.y,cell.y+1,cell.y+1)*0xd8163841u;
    h=(h^(h>>16))*0x7feb352du;
    h=(h^(h>>15))*0x846ca68bu;
    return float4(h^(h>>16))*(1.0/4294967296.0);
}
float MassifNoise(float2 p){
    float2 f=frac(p);
    f=f*f*(3-2*f);
    float4 h=MassifHash(int2(floor(p)));
    float2 x=lerp(h.xz,h.yw,f.x);
    return lerp(x.x,x.y,f.y);
}
float MassifPlanes(float2 q){
    float2 f=frac(q);
    float4 h=MassifHash(int2(floor(q)));
    return h.x+dot(f,h.yz-h.xx)+min(f.x,f.y)*(h.x-h.y-h.z+h.w);
}
float2 MassifTilt(float2 p){return float2(.8*p.x-.6*p.y,.6*p.x+.8*p.y);}
float MassifGrain(float3 p,float3 n){
    float3 w=n*n;w*=w;w/=max(1.e-6,w.x+w.y+w.z);
    return dot(w,float3(MassifNoise(p.zy+float2(37,11)),MassifNoise(MassifTilt(p.xz)),MassifNoise(MassifTilt(p.xy)+float2(-23,17))));
}
void MassifStone(float3 p,float3 n,float3 dx,float3 dy,bool skin,inout float3 normal,inout float3 color,inout float roughness){
    float aa=max(.003,.65*sqrt(max(dot(dx,dx),dot(dy,dy))));
    float2 xz=p.xz,q=MassifTilt(xz)+p.y*float2(.16,.31);
    float drift=MassifNoise(q*.0046+67)-.5;
    float massif=MassifNoise(xz*.008+drift*2.7);
    float2 warp=float2(drift,massif-.5);
    float field=MassifNoise(q*.026+warp*2.35);
    float fleck=MassifNoise(MassifTilt(q)*.13+float2(field,drift));
    float mottling=.42*field+.34*fleck+.24*massif;
    float grit=lerp(MassifGrain(p*.72,n),.5,smoothstep(.55,2.4,aa));
    float steep=saturate(1-n.y),facing=dot(n,normalize(ShadowLightDirection.xyz));
    float shelter=saturate(.43-.42*(facing-.48));
    float tufts=lerp(MassifNoise(MassifTilt(xz)*float2(.32,.61)+float2(fleck,field)*2.6),.5,smoothstep(.72,3.1,aa));
    float wet=saturate(.63*shelter+.54*field+.24*fleck-.18+.27*drift);
    float dry=smoothstep(.46,.82,.73*massif+.36*tufts+.22*facing-.41*wet);
    float shadowMoss=smoothstep(.44,.79,wet+.23*(grit-.5));
    float lightGrass=smoothstep(.23,.79,.52*tufts+.3*fleck+.18*grit);
    float3 moss=lerp(float3(.018,.054,.023),float3(.082,.158,.062),lightGrass);
    float2 ab=abs(xz);
    float garden=(1-smoothstep(642,959,ab.x))*(1-smoothstep(805,1241,ab.y));
    float3 green=lerp(lerp(float3(.072,.128,.031),float3(.258,.316,.081),lightGrass),moss,shadowMoss);
    green=lerp(green,lerp(float3(.181,.134,.040),float3(.393,.283,.089),tufts),dry*(.87-.67*garden));
    green*=lerp(float3(1,1,1),float3(.59,.92,1.36),garden)*(.86+.24*grit+.12*tufts);
    float2 across=MassifTilt(xz+35*warp);
    float dip=p.y+.13*xz.x-.077*xz.y+12*field+4*fleck;
    float beds=MassifPlanes(float2(.022*across.x+.013*across.y,dip*.082)+warp);
    float joints=MassifPlanes(MassifTilt(across)*float2(.062,.036)+p.y*float2(.009,-.018)+.31*fleck);
    float fault=min(abs(beds-.46),.83*abs(joints-.53)),detail=1-smoothstep(.65,4.6,aa);
    float crack=(1-smoothstep(.007,.066,fault))*(.39+.61*fleck)*detail;
    float lip=(1-smoothstep(.01,.071,abs(fault-.072)))*detail;
    float shelves=smoothstep(.41,.61,saturate(.49*beds+.31*joints+.26*fleck+.14*grit-.1)+.21*drift);
    float turf=garden*saturate(.52*wet+.55*mottling+.46*fleck+.24*tufts-.38);
    float exposed=skin?smoothstep(.104,.36,steep+.22*(joints-.5)+.16*(fleck-.5)-.438*turf):1;
    float talus=smoothstep(.057,.225,steep+.123*(massif-.5)-.441*turf)*(1-exposed);
    float3 slate=lerp(float3(.063,.062,.059),float3(.166,.153,.139),field);
    float3 honey=lerp(float3(.225,.146,.091),float3(.428,.344,.222),massif);
    float3 rock=lerp(slate,honey,shelves*(.76-.39*garden));
    rock*=lerp(float3(1,1,1),float3(.63,.78,.99),garden)*(.69+.38*grit+.21*fleck-.52*crack+.17*lip);
    float mossy=shadowMoss*smoothstep(.46,.89,n.y)*smoothstep(.38,.7,tufts);
    if(skin)rock=lerp(rock,moss,saturate(.71*mossy+.79*turf*smoothstep(.11,.64,n.y)));
    float3 scree=lerp(float3(.159,.105,.064),float3(.345,.265,.163),mottling)*(.63+.55*grit+.13*fleck);
    float3 land=lerp(lerp(green,scree,talus),rock,exposed);
    float snow=smoothstep(655,844,p.y+84*(field-.5)+62*(fleck-.5))*smoothstep(.61,.91,n.y)*smoothstep(.3,.74,shelter+.38*tufts);
    if(skin)land=lerp(land,float3(.61,.671,.731),.69*snow);
    color=land;
    roughness=.93;
    float bump=lerp(.075*(tufts-.5)+.032*(grit-.5),.097*(grit-.5)+.16*lip-.27*crack+.39*(beds-.5),saturate(exposed+talus));
    float3 r1=cross(dy,normal),r2=cross(normal,dx);
    float det=dot(dx,r1);
    float3 g=(r1*ddx(bump)+r2*ddy(bump))*sign(det)/max(abs(det),1.e-8);
    normal=normalize(normal-g*min(1,.53*rsqrt(max(1.e-6,dot(g,g)))));
}
void CrownStone(PrimitivePixelInput input,float3 dx,float3 dy,
                inout float3 normal,inout float3 color,inout float roughness){
    uint kind=(uint(round(-input.textureTransform.w))-32u)&7u;
    [branch] if(kind==7u){
        // AI_NAV_CROWN_CLOD. Damp soil is a cluster of crumbs: no flat face
        // keeps its shape, and the hollows between the crumbs stay dark.
        float3 q=input.localPosition*float3(5.2,4.1,4.6)+input.color.g*91.7;
        float2 a=float2(CrownGrain(q.xy+.7*q.z),CrownGrain(q.zy*1.13+17.3-.6*q.x));
        float2 b=float2(CrownGrain(q.zx*2.7+5.1+q.y),CrownGrain(q.xy*2.9+41.7+1.3*q.z));
        float3 across=cross(dy,normal),along=cross(normal,dx);
        float detail=1-smoothstep(.02,.12,.5*max(length(dx),length(dy)));
        // Shade it as the round thing it is, not as the hull it is drawn with.
        float3 lx=ddx(input.localPosition),ly=ddy(input.localPosition),ln=cross(lx,ly);
        float3 round=input.localPosition-ln*(dot(input.localPosition,ln)/max(1.e-20,dot(ln,ln)));
        float xx=dot(lx,lx),xy=dot(lx,ly),yy=dot(ly,ly),area=xx*yy-xy*xy;
        float2 at=float2(dot(round,lx)*yy-dot(round,ly)*xy,dot(round,ly)*xx-dot(round,lx)*xy)*rcp(max(1.e-20,area));
        float3 out3=at.x*dx+at.y*dy;
        float reach=length(input.localPosition-round)*sqrt(max(1.e-12,dot(dx,dx)/max(1.e-20,xx)));
        normal=normalize(lerp(normal,normalize(out3+normal*max(reach,1.e-4)),.8));
        float h=(.5*(a.x+a.y)*.11+.5*(b.x+b.y)*.045)*detail;
        float det=dot(dx,across);
        float3 g=(across*ddx(h)+along*ddy(h))*sign(det)/max(abs(det),1.e-8);
        normal=normalize(normal-g*min(1,1.35*rsqrt(max(1.e-6,dot(g,g)))));
        color*=lerp(1,(.82+.62*a.x*a.y+.4*(a.x+a.y-.9)+.3*(b.x-.5)),detail);
        color=max(color,.004);
        roughness=.97;
        return;
    }
    float4 frame=input.surfaceStain;
    float3 p=CrownTurn(frame,input.positionWS+input.textureTransform.xyz);
    float3 n=CrownTurn(frame,normal);
    uint grade=(uint(round(-input.textureTransform.w))-32u)>>3;
    [branch] if(kind==4u&&grade!=0u){
        MassifStone(p,n,dx,dy,grade==2u,normal,color,roughness);
        return;
    }
    n=abs(n);
    float aa=max(.0005,.5*max(length(dx),length(dy)));
    // Retain the shared vertical coordinate across successive faces and
    // at breaks in a curved loggia. Only horizontal caps use a floor chart.
    bool cap=n.y>max(n.x,n.z);
    float2 uv=cap?p.xz:(n.x>n.z?p.zy:p.xy);
    float farMix=smoothstep(.25,1.8,aa);
    float2 sampleAt=uv*.203+float2(5.9,13.2);
    float stain=CrownGrain(sampleAt);
    float cloud=CrownGrain(.168*sampleAt+.71*stain);
    float fine=lerp(CrownGrain(uv*3.57+2.6*cloud),.5,smoothstep(.042,.29,aa));
    float speckle=(BlockSurfaceHash(floor(uv*37.6))-.5)*(1-smoothstep(.002,.039,aa));
    [branch] if(kind==3u){
        float tip=CrownGrain(uv*1.58+3.6*stain);
        float bud=CrownGrain(uv*6.78+3.84*tip);
        float hue=smoothstep(.25,.82,.51*tip+.3*bud+.19*stain);
        float lift=saturate(normal.y*.45+.5);
        color*=lerp(float3(.58,.66,.61),float3(1.62,1.34,.87),hue);
        color*=lerp(.45,1.38,lift)*(.70+.61*lerp(bud,.5,farMix));
        roughness=.88;
        return;
    }
    if(kind==4u){
        float vein=abs(CrownGrain(uv*float2(.25,1.11)+1.32*stain)-.458);
        color*=.62+.37*fine+.38*cloud-.23*CrownRule(vein,.048,aa*.22);
        return;
    }
    if(kind==5u||kind==6u){
        // Seamed leaf over carved ribs and slightly cambered roofs. The
        // joints, tangents and tooling stay in the moving material frame.
        bool roof=kind==6u;
        float2 dim=roof?float2(.34,.45):float2(.85,1.46);
        float2 sheet=uv/dim;
        sheet.x+=frac(floor(sheet.y)*.5);
        float2 f=frac(sheet);
        float tile=BlockSurfaceHash(floor(sheet));
        float2 inset=min(f,1-f)*dim;
        float cut=CrownRule(min(inset.x,inset.y),roof?.018:.012,aa);
        float fade=1-smoothstep(.055,roof?.28:.62,aa);
        float flute=roof?(.5-abs(f.x-.5))*2:
            (1-smoothstep(.035,.17,inset.x));
        float groove=smoothstep(.42,.95,flute);
        float3 rib=(cap||n.z>=n.x)?float3(1,0,0):float3(0,0,1);
        float3 tangent=CrownTurn(float4(-frame.xyz,frame.w),rib);
        tangent-=normal*dot(tangent,normal);
        float relief=roof?(.27*(f.x-.5)+.049*(tile-.5)):.087*groove*sign(f.x-.5);
        normal=normalize(normal+fade*relief*tangent);
        float brightness=lerp(1,.852+.161*tile+.17*groove+.18*(f.y-.5),fade);
        color*=brightness*(1-.57*cut)*(.849+.139*stain+.127*fine+.128*speckle);
        color=clamp(color,.003,1);
        roughness=clamp(roughness+.157*(cloud-.44)+.086*(fine-.5)+.11*cut,.156,.78);
        return;
    }
    bool slate=kind==2u;
    float2 module=slate?float2(.41,.31):cap?float2(.90,.50):float2(.86,.39);
    farMix=smoothstep(.16,.80,aa/module.y);
    float2 block=uv/module;
    float tier=floor(block.y);
    block.x+=.5*frac(tier*.5)*2+.187*(BlockSurfaceHash(float2(tier,7))-.5);
    float dye=BlockSurfaceHash(floor(block));
    float2 local=frac(block);
    float2 edge=(.5-abs(local-.5))*module;
    float joint=min(edge.x,edge.y);
    float bevel=CrownRule(joint,slate?.018:.022,aa)*(1-farMix);
    float mortar=CrownRule(joint,slate?.008:.009,aa)*(1-farMix);
    float wear=lerp(.78,1.08,.33*lerp(dye,.5,farMix)+.38*stain+.29*cloud);
    float marble=abs(.64*stain+.18*cloud+.18*fine-.397);
    float veins=CrownRule(marble,.015,aa*.134);
    float3 mineral=lerp(float3(.84,.846,.82),float3(1.04,.99,.901),dye);
    color*=lerp(mineral,float3(.938,.924,.898),farMix);
    color*=wear*(.898+.22*fine+.084*speckle-.095*veins);
    float lo=slate?.116:.08;
    color*=max(.19,1-.62*mortar+bevel*lo*sign(local.y-.5));
    float damp=smoothstep(.35,.8,cloud)*smoothstep(.2,.63,stain);
    color=lerp(color,color*float3(.746,.82,.882),damp*.64);
    roughness=saturate(roughness+.092*(fine-.42)+.22*bevel);
    if(slate)color*=lerp(.68+.49*local.y+.21*dye,1.03,farMix);
}
