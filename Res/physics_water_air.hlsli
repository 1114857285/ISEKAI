// AI_NAV_WATER_AIR. When does water turn white? One rule for every source of
// foam: a crest that breaks, a fall, spray that comes down, a blow, a roller.
// Docs/IsekaiSandbox/CrownCity/WATER_BORDER_CN.md, 2.2, has the sources.
//
// White is air under the surface. The surface takes it in only where it is
// stirred faster than a bubble rises back out: .24 m/s for bubbles of 5 mm
// (Falvey & Ervine 1988). A litre that drops back on calm water is no such
// stir, whatever its own speed: it leaves a ring. A tonne that comes down on
// the same square metre is one. So nobody asks how fast a parcel is, but how
// fast the water around it is stirred; and what comes down in many pieces is
// added up first, as power on an area.
#ifndef WATER_AIR
#define WATER_AIR
float airTaken(float stir){return smoothstep(.24,1.,stir);}          // m/s
// W/m^2 that turn into eddies as large as a hand: u^3 = P/rho.
float stirOf(float power){return pow(max(1.e-9,power*(1./1000.)),1./3.);}
// Drops that rain down, each by itself, hardly take any air along: they make
// rings, and what bubbles they leave are small and stay on top. A jet or a crest
// of the same power drags its air metres deep. So spray counts for this much.
static const float sprayStirs=.10;
// How it goes again. Whitecaps fade by 1/e in 3.85 s on salt water, in 2.54 s
// on fresh water (Monahan & Zietlow 1969, in Wu 2000): salt keeps bubbles
// small and apart. Only the sea has enough dirt in it for the last threads to
// stay (NOAA on sea foam); on a lake they burst with the rest. 1/s.
float airLost(float foam,bool salt){return salt?.10+.32*foam:.34+.16*foam;}
#endif
