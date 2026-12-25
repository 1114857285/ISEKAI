// One immutable, periodic set of material functions, built by a single GPU
// triangle. A separate domain for each channel keeps the flow coordinates
// in metres and seconds. No water height, ray depth or velocity is baked.
#define CROWN_FLOW_TABLE_SIZE 1024
#define CROWN_BREEZE_SIZE 256
#define CROWN_BREEZE_BANDS 5
#define CROWN_BREEZE_LEVELS 9
#ifndef __cplusplus
Texture2D<float4> waterDetail:register(t11);
#if !defined(CROWN_FLIP)
SamplerState waterRepeat:register(s1);
#endif

float periodNoise(float2 p,int2 period) {
    p=frac(p/float2(period))*float2(period);
    float2 f=frac(p);
    f=f*f*(3.-2.*f);
    int2 a=int2(floor(p)),b=a+1;
    b=b>=period?0:b;
    float4 h=random4(a);
    if(b.x==0)h.yw=random4(int2(0,a.y)).xz;
    if(b.y==0)h.zw=float2(random4(int2(a.x,0)).x,random4(int2(b.x,0)).x);
    float2 row=lerp(h.xz,h.yw,f.x);
    return lerp(row.x,row.y,f.y);
}
float4 WaterTablePS(float4 position:SV_POSITION):SV_Target {
    float2 uv=position.xy*(1./CROWN_FLOW_TABLE_SIZE);
    float lattice=random4(int2(position.xy)).x;
    // 32 x 32 units of shredded crest. Continuous derivatives at both seams.
    float curl=periodNoise(uv*32,int2(32,32));
    float fibre=periodNoise(uv*float2(109,36)+1.25*curl,int2(109,36));
    float speck=periodNoise(uv*float2(175,181)+curl+fibre,int2(175,181));
    float fine=smoothstep(.47,.74,.31*curl+.34*fibre+.35*speck);
    float cloud=.15+.58*fine+.32*speck+.52*smoothstep(.71,.88,fibre);
    // Material flow coordinates move with the stream across emission times.
    float swirl=periodNoise(uv*float2(25,44),int2(25,44));
    float streak=periodNoise(uv*float2(112,99)+swirl*1.85,int2(112,99));
    float medium=periodNoise(uv*89,int2(89,89));
    float high=periodNoise(uv*243,int2(243,243));
    return float4(lattice,cloud*(1./1.6),.34*swirl+.66*streak,(.46*medium+.16*high)/.62);
}
// Hardware bilinear filtering performs the last three interpolations.
// Cubic interpolation weights avoid creases in the normal at cell seams.
float waterNoise(float2 p) {
    float2 f=frac(p);
    f=f*f*(3.-2.*f);
    return waterDetail.SampleLevel(waterRepeat,(floor(p)+f+.5)*(1./CROWN_FLOW_TABLE_SIZE),0).r;
}
#if defined(CROWN_NEAR_WAVES)
// AI_NAV_WATER_BREEZE. Wind ripples shorter than the cells of the wave grid.
// Longer ones are real waves in its height (AI_NAV_WATER_WIND); this table
// only adds the .2 to 1.4 m band that a .375 m cell cannot hold.
// A sum of seven wave trains was not enough: at a distance the short ones
// are filtered out, and the two or three that remain cross in a regular
// lattice. Now each of three bands of length holds 160 trains with random
// directions about one wind, summed once into a periodic table. A narrow
// band turns at nearly one rate, so the table stores the sum and its
// quarter-period partner: slope(t) = rg cos(w t) + ba sin(w t). The table
// drifts at the group speed, half the phase speed of deep water, which
// moves the groups and hides the repeat. Every mip level is the exact
// average of the trains over its texel, never a filtered copy.
Texture2DArray<float4> breezeTable:register(t12);
// Cox and Munk (1954): the slopes of a clean sea have a mean square of
// .003 + .00512 U, .017 in a breeze of 2.7 m/s, and most of it belongs to waves
// shorter than a hand. A film of oil damps just these, which is why water
// without them looks oily. Five bands, then the capillaries (light only).
static const float breezeLength[CROWN_BREEZE_BANDS]={.95,.47,.23,.10,.045}; // m, centre of the band
static const float breezeRms[CROWN_BREEZE_BANDS]={.032,.042,.052,.060,.055}; // slope
static const float breezeCapillary=.004; // mean square slope below the table
SamplerState waterSlant:register(s2);    // anisotropic
static const float breezeTiles=20.,breezePeak=4.; // wave lengths per tile, table range in rms
float4 BreezeTablePS(float4 position:SV_POSITION):SV_Target {
    uint band=asuint(VP[0][0]),level=asuint(VP[1][0]);
    float texel=float(1u<<level)/CROWN_BREEZE_SIZE; // in tiles
    float2 uv=position.xy*texel;
    float4 sum=0;
    [loop]for(uint i=0;i<160u;++i){
        float4 a=random4(int2(i+173u*band,11)),b=random4(int2(i+173u*band,47));
        // Bell-shaped fan, 40 degrees either side at one standard deviation.
        float turn=(a.x+a.y+a.z+b.x-2.)*1.21,c=cos(turn),s=sin(turn);
        float2 way=float2(c*windWay.x-s*windWay.y,s*windWay.x+c*windWay.y);
        float2 k=round(way*breezeTiles*exp2((b.y-.5)*1.17));
        float2 w=3.14159265*k*texel;
        float keep=(k.x==0?1.:sin(w.x)/w.x)*(k.y==0?1.:sin(w.y)/w.y);
        float turnAt=6.2831853*(dot(k,uv)+b.z);
        sum+=keep*normalize(k).xyxy*float2(cos(turnAt),sin(turnAt)).xxyy;
    }
    // 160 unit trains: rms 9 for the vector; per axis a little less.
    return sum*(1./(8.944*2*breezePeak))+.5;
}
// The slope of what a pixel can still resolve. `lost` takes the mean square
// of the rest, which widens the reflection instead (Bruneton et al. 2010:
// waves longer than a pixel in the normal, the others in the BRDF).
#if defined(CROWN_FLIP)
float swellCover(float2 pos);
#endif
float2 breezeSlope(float2 p,float2 px,float2 py,float seconds,out float lost) {
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_BASE holds everything longer than two of its cells. Only
    // what is finer still is a picture.
    float table=1-swellCover(p);
#endif
    float2 slope=0;lost=breezeCapillary;
    float a2=dot(px,px),b2=dot(py,py);
    [unroll]for(uint i=0;i<CROWN_BREEZE_BANDS;++i){
        float tile=breezeLength[i]*breezeTiles,k=6.2831853/breezeLength[i];
        float rate=sqrt(9.81*k+7.4e-5*k*k*k),drift=.5*rate/k; // with surface tension
        float2 keep=exp(-k*k/12.*float2(a2,b2));
        lost+=breezeRms[i]*breezeRms[i]*(1-.5*(keep.x+keep.y));
#if defined(CROWN_FLIP)
        float mine=lerp(1.,table,smoothstep(.13,.24,breezeLength[i]));
#else
        const float mine=1;
#endif
        [branch]if(max(keep.x,keep.y)*mine>.01){
            // Each table lies at its own angle, so no two repeats line up.
            float2 axis=float2(cos(.61*i),sin(.61*i));
            float2x2 turn=float2x2(axis.x,axis.y,-axis.y,axis.x)/tile;
            float2 q=mul(turn,p-windWay*(drift*seconds));
            float4 c=breezeTable.SampleGrad(waterSlant,float3(q,i),mul(turn,px)*.8,mul(turn,py)*.8)*2-1;
            float s0,c0;sincos(.5*rate*seconds,s0,c0);
            float2 g=c.xy*c0+c.zw*s0;
            slope+=float2(axis.x*g.x-axis.y*g.y,axis.y*g.x+axis.x*g.y)*(breezeRms[i]*breezePeak*mine);
        }
    }
    float gust=.45+1.1*waterNoise(p*.043);
    lost*=gust*gust;
    return slope*gust;
}
// AI_NAV_WATER_GLITTER. Smith's masking for a Gaussian slope distribution.
float slopeMask(float cosine,float variance){
    float a=cosine*rsqrt(max(1.e-6,2*variance*(1-cosine*cosine)));
    if(a>1.6)return 0;
    float e=exp(-a*a),erfc=2*e/(2.319*a+sqrt(4+1.52*a*a));
    return max(0,(e-a*1.7724539*erfc)/(2*a*1.7724539));
}
// How many of the facets under a pixel send the sun to the eye, over their
// mean number. A facet is two centimetres wide; its chance is `odds`. The
// mean is one, so the light is the same as that of the smooth lobe, but it
// arrives in flashes that live for a fraction of a second. After Zirr and
// Kaplanyan 2016 and Deliot and Belcour 2023 (gated normal approximation).
float glitter(float2 xz,float size,float odds,float seconds){
    float level=log2(max(size,.02)/.02),low=floor(level),sum=0;
    [unroll]for(uint k=0;k<2;++k){
        float cell=.02*exp2(low+k),n=exp2(2*(low+k));
        int2 c=int2(floor(xz/cell));
        float4 fixed4=random4(c^int2(int(low+k)*7919,int(low+k)*104729));
        float beat=seconds*lerp(3.,7.,fixed4.x)+8*fixed4.y,when=floor(beat),part=beat-when;
        float4 r=random4(c+int2(int(when)*31+int(low+k)*977,int(when)*57));
        float hit=1-pow(1-odds,n);
        float mean=(n-1)*odds,sd=sqrt(max(0,mean*(1-odds)));
        float normal=sqrt(-2*log(max(1.e-5,r.y)))*cos(6.2831853*r.z);
        float count=r.x<hit?1+max(0,mean+sd*normal):0;
        // The gate keeps the mean: n p, whatever the shape of the tail.
        sum+=(k?level-low:1-(level-low))*count/max(1.e-6,hit*(1+mean))*(6*part*(1-part));
    }
    return min(sum,14.);
}
#endif
float rippledHeight(float2 p) {
    return waterNoise(p*.51)+.62*waterDetail.SampleLevel(waterRepeat,p*(1./64.),0).a;
}
#endif
