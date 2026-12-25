#pragma once
// AI_NAV_CROWN_DAYS, AI_NAV_CROWN_WORLD. Time goes on in the city, and people live in it.
//  - The will of the world (WorldWill.h) notices what the traveller does, whatever that is,
//    thinks of what should come of it, and sends people. It is asked while the game runs.
//  - The people have homes, hours and memories of their own; between errands they do what one
//    does at that hour. They mend with their hands, cell by cell, only what somebody was
//    sent to mend. What nobody goes to stays as it is.
//  - N held: time runs, with the same rules. No stage is built for it.
// The engine measures and carries out; the model chooses and speaks; without a model plain
// rules choose. CrownDays.inl: the books, the clock, the city; CrownWorld.inl: the will and
// the errands; CrownTownsfolk.inl: the streets and the legs; CrownTalk.inl: what is said.
#include "CrownLegionView.h"
#include "CrownPlan.h"
#include "LocalMind.h"
#include "WorldWill.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace CrownCity {
struct Matter;
struct Days {
    static constexpr double start=8.5;     // the hour at which the city was always lit
    static constexpr float calmRate=24.f/3600.f,fastRate=.42f;       // hours of the world in a second
    struct Deed { enum Kind:U { Blast, Ram, Cut, Bore, Fire, Flood, Frost, Storm, Change, War, Speech, Kinds }; };
    // One building with something missing.
    struct Harm {
        U site=0;
        float lost=0,whole=0,mended=0,boards=0;     // m3
        float recent=0;                     // of `lost`, since the will last looked
        Box gap,patch;                      // around what is missing, and what was mended
        V patched{},heart{};
        bool fallen=false,burnt=false,going=false;  // going: somebody is at it
        std::string name;                   // "Ada's home"
    };
    struct Pit { V at; float across=0,deep=0; };
    // Who they are is their number, which is also their row in `crowd`: 0..4 have parts.
    static constexpr U named=5,souls=100;
    U folk=24;                             // how many live here; on the lord's land more come when there are more cabins
    // AI_NAV_CROWN_LIFE. How somebody lives here (CrownLife.inl): needs that fall by the hour, hours
    // for sleep, meals, work and leisure, work that is taken from what there is to do, and
    // wares that lie somewhere until somebody carries them. The model has no part in it.
    static constexpr U goods=8;            // CrownLife.inl: Ware
    enum Need:U { Fed, Quenched, Rested, Merry, Needs };
    enum Part:U { Asleep=1, Meals=2, Working=4, Free=8 };
    // One thing after another: go there, be at it for so long, and then `end` comes of it.
    struct Step { U goal=~0u,post=~0u,spot=~0u; float hours=0; std::uint8_t act=0,body=0,end=0; bool indoors=false; };
    // What it has spoken for, so that nobody else sets out for the same.
    struct Chore { U work=0,ware=~0u,from=~0u,to=~0u,post=~0u,spot=~0u; float many=0; bool took=false,hands=false; };
    struct Person {
        enum Way:U { Stand, Walk, Inside, Flee, Thrown };
        V foot,look,spot;                  // spot: where near its goal this one will stand
        U who=0,way=Inside,goal=0,home=0;
        U task=0;                          // the Sent::id that it is at
        double next=0;                     // the hour at which it thinks of something else
        int purse=30;                      // coins
        U notice=0,mood=0;                 // the last notice that it knows of; World::Mood
        U due=0,spoke=0;                   // the notice whose coins are to be fetched or brought; the last thought it spoke of
        int day=-1;                        // on which it last came for what is daily
        double felt=0;                     // the hour of that mood
        float wait=0,speed=0,gait=0,landing=0,flight=0,rest=0;
        V air{},toward{};                  // toward: what it looks at while it stands
        bool physical=false;               // a body of the solver's (Device::LaunchActor)
        bool indoors=false,aimed=false,faces=false;
        // AI_NAV_CROWN_LIFE. What this one needs, what it is good for, and what it has set out to do.
        std::string title;                 // what people call who does this
        std::array<std::uint8_t,5> works{};    // kinds of work, the first one first (CrownLife.inl)
        std::array<std::uint8_t,24> hours{};   // what each hour is for: Part bits
        U bench=~0u;                       // the post that is this one's own
        std::uint8_t duty=0,spare=0;       // what is done there if nothing comes of it; what it likes when it is free
        float need[Needs]={82,82,80,55};   // 100: has enough
        float heart=55,tool=0;             // how it feels; hours that its iron tool still lasts
        std::vector<Step> steps;           // the first is under way
        Chore chore;
        float left=0;                      // h of that step
        U act=0,at=~0u;                    // what it does now, at which post
        U load=~0u;float many=0;           // the ware in its hands
        std::vector<U> trail;U stride=0;   // squares to a place that has no table of steps
        float road=0;                      // h of a way that nobody sees (CrownAway.inl)
        bool idle=false,posted=false,asleep=false;     // idle: nothing to do; posted: hired by the will
        int visited=-1;                    // the part of the day in which it last thought of the board
        U move=0;float moved=0,pause=0;    // the body: TownWork, how far it is, and s until the next
        V mark;bool marked=false;          // the tree, the stone, the furrow that it is at
        bool Out() const {return way!=Inside;}
    };
    // Where one can walk about the place: squares of 1.25 m, and for each goal the steps to it.
    struct Streets {
        U n=88;
        static constexpr float cell=1.25f;
        V lo{};
        std::vector<float> y;
        std::vector<std::uint8_t> open;
        std::vector<V> goal;               // 0 the square, then the doors, then what somebody was sent to
        std::vector<std::vector<std::uint16_t>> steps;
        std::vector<std::uint8_t> stale;   // tables that are older than the squares: a few are made anew each frame
        U doors=1;                         // goals up to here stay
        U At(float x,float z) const {
            const int a=int((x-lo.x)/cell),b=int((z-lo.z)/cell);
            return x<lo.x||z<lo.z||a>=int(n)||b>=int(n)?~0u:U(a)+n*U(b);
        }
        // Who is where, in tiles of 2.5 m: nobody asks everybody.
        std::vector<int> first;
        int after[souls]{};
        U Tile(float x,float z) const {
            const int m=int(n/2);
            return U(std::clamp(int((x-lo.x)/2.5f),0,m-1))+U(m)*U(std::clamp(int((z-lo.z)/2.5f),0,m-1));
        }
        V Middle(U i) const {return {lo.x+cell*(i%n+.5f),y[i],lo.z+cell*(i/n+.5f)};}
    };
    // AI_NAV_CROWN_CHAT. One at a time: who is spoken to, what is being typed, what came.
    struct Chat {
        bool open=false,waiting=false,sent=false;
        U who=0,tries=0;
        std::string draft,asked,said;
        float since=0,shown=0;             // shown: letters of `said` that are out
    } chat;
    bool pinning=false;                    // at the board, a notice is being written
    bool leaving=false;                    // at the gate, he says for how long
    std::string draft;
    // The cells of a block as it was built: 0 gone, 1 as built, 2 boards, 3 new stone.
    struct Worn { U nx=0,ny=0,nz=0; std::vector<std::uint8_t> cell; std::vector<std::uint8_t> age; };
    // The light of an hour.
    struct Heaven { V light; float turn=0,night=0,dusk=0,shadow=.89f; };

    // What there is to go to: 0 a building, 1 a hole in the ground, 2 a place.
    struct Thing { U kind=2,site=~0u,goal=0; V at; float reach=4; std::string name,state; };
    // Somebody whom the will has sent.
    struct Sent {
        U id=0,who=0,verb=0,other=~0u,state=0,round=0,slot=~0u;     // verb: World::Do; state: 0 waits, 1 on the way, 2 at it, 9 done
        Thing thing;
        double due=0,until=0;
        float wait=0;
        std::string why;
    };
    // A cell that was laid by hand and is not part of the city yet: that takes it over at night.
    struct Put { U site=0,home=0,cell=0,state=0; Box b; V rgb; float rough=.9f; bool over=false; };     // state 0: a stake
    struct Works {
        struct Gap { U home,cell; Box b; bool over; };
        U state=0,of=0;
        size_t next=0;
        float part=0;
        std::vector<Gap> gaps;
    };
    struct Line { U who=~0u; std::string say; float left=0; };
    std::vector<Line> lines;               // what is said aloud just now, by several
    // AI_NAV_CROWN_NOTICE. What the lord wrote on the board, and what came of it.
    struct Notice {
        U id=0;
        double hour=0;
        std::string text;
        World::Reading heard;bool read=false,lasting=false;    // what its words say, and whether that is settled; lasting: work for good is still to be asked about
        U whom=~0u;                        // the one whom the coins concern; ~0: all
        bool thought=false;                // the will has thought of it
        int each=0,paid=0,short_=0;        // coins a head; heads that got or gave them, and that could not
        bool daily=false,over=false;       // over: a later notice has ended it, or it is settled
        bool closed=false;                 // what came of it is in the chronicle
    };
    std::vector<Notice> notices;
    // One tree, one stone, one piece of a furrow.
    struct Spot { V at,stand; float left=0,grown=0; U who=~0u; std::uint8_t stage=0; int tended=-1; U stem=~0u,crown=~0u; };     // stem, crown: of a tree, its blocks in `first`
    // Where there is something: a field, a well, a home, whatever is built or being built.
    struct Post {
        std::string name;
        V at,face;
        float wide=3;
        U goal=0,room=0,job=~0u,block=~0u,act=0,heads=0,hands=0;      // heads live here; hands are at work here
        bool store=false,strip=false,home=false,site=false;            // site: it is still being built
        float stock[goods]{},want[goods]{};    // what lies here; how much of it there ought to be
        float coming[goods]{},claimed[goods]{};// on the way to it; spoken for by those who fetch it
        std::vector<Spot> spots;
        Box walls{};                       // of a home
    };
    struct Opening { U post=~0u; std::string why; bool all=false; U who=~0u; };    // work that wants people; all: a thing that everybody does from now on; who: this one wants other work
    struct Rite { float from=0,to=0; std::uint8_t act=0; U post=~0u; };     // what all of them do at that hour
    std::vector<Post> posts;
    std::vector<Opening> openings;
    std::vector<Rite> rites;
    std::vector<U> spots;                  // which posts the places of the question are
    float slack=0;                         // h that hands stood idle by daylight since the day began, all of them together
    int throve=-1;double grew=-99;         // the day on which it was last looked how the place does; when they last began a cabin by themselves
    float made[goods]{},eaten=0;U sold=0,spoil=0;      // spoil: trunks and stones that lie about until the night
    double audited=0;                      // when the claims were last held against what people do
    float haste=0;                         // a film's own pace, h/s
    U tail=~0u;                            // whom the lens follows
    // Fires that people keep: by night a light, over the roof smoke.
    struct Lamp { V p,top,tint; U home=~0u,post=~0u,block=~0u; float reach=9,lit=0,smoke=0,wantLit=0,wantSmoke=0; struct Pane { V at; float wide=0,tall=0; U side=0; }; Pane pane[8]{}; U panes=~0u; };     // its windows, looked for once the house stands (~0u: not yet)
    std::vector<Lamp> lamps;
    float lampTick=0,dark=0;
    bool lord=false;                       // the traveller is lord here: a board, a treasury
    V board{};U boardGoal=0;
    std::vector<U> fields,watch;           // goals: where they till, where they keep guard
    long long treasury=2000;
    float prosperity=50;
    U life=0,lifeOf=0;double lifeUntil=0;  // World::Life of all who know the notice `lifeOf`; 0: known to all
    // Something new that is being built, cell by cell.
    struct Job {
        U block=0,goal=0;
        V at;
        std::string name,why,notice;       // notice: the words that asked for it
        std::vector<Put> cells;            // from the ground up
        struct Part { Box b; V rgb; float rough=.9f,skin=1,weight=2.4f; bool trim=false; V turn{}; };
        std::vector<Part> parts;           // the same in whole pieces, for the city
        size_t next=0;
        float part=0;
        U post=~0u;                        // where its wood and stone are brought
        float cost[goods]{},used[goods]{};
        bool real=false;                   // the city has it: it stands, breaks and falls like the rest
        U rank=0;                          // the how manyth of them that the city took over
        bool fresh=false;                  // the city has it, but the city that is on the screen has not yet
        V half{},fire{},smoke{};           // half its extents, if it was drawn by hand; where its light is, and its chimney
    };
    std::vector<Job> jobs;
    // AI_NAV_CROWN_SHEET. A drawing on parchment, and the house that comes of it (CrownSheet.inl).
    struct Sheet {
        enum Stage { Closed, Drawing, Reading, Raising, Waiting, Hearing, Trimming };
        static constexpr U Task=0xfffffff0u;   // Person::task of who works at it
        Stage stage=Closed;
        struct P { float x,z; };
        std::vector<std::vector<P>> ink;       // m, from the near left corner
        bool down=false;                       // the pen
        std::string words,draft,answer;
        std::vector<std::uint8_t> cell,room;   // by half metres
        struct Space { float x0=0,z0=0,x1=0,z1=0,area=0; };
        std::vector<Space> spaces;
        World::Drawing plan;
        V at;U quarter=0;                      // the middle of the sheet on the ground, and which way its far side looks
        float floor=0,low=0,ridge=0,shifted=0;
        struct Steps_ { int x=0,z=0,nx=0,nz=0; } stairs;
        Job work;size_t frame=0;               // it is one of `jobs` only when all is done
        U maker=0,question=0,opened=0,key=0;   // question: 0 is it so, 1 what goes into it; opened: doors that he forgot
        U slot[4]{~0u,~0u,~0u,~0u};            // goals of those who work at it
        long long paid=0;
        bool typing=false,sent=false,back=false,lit=false;
        std::string got,said;                  // the answer of the model; what the craftsman said last
        float told=0,note=0,wait=0,since=0,pace=60;
    } sheet;
    U adopted=0;
    bool away=false,resumed=false;         // away: hours are made up for that nobody saw; resumed: the file was looked for
    World::Design design;
    std::string wish,wished;               // the notice that is to be drawn, and the last that was
    size_t planned[4]{};                   // sites, masses, details of `first`, before anything was added
    std::unordered_map<U,std::string> signs;   // what a site is called
    U thoughts=0;

    double hour=start;
    float rate=calmRate;                   // hours a second, now
    float since=0;                         // s since the traveller did something
    bool giant=false,seen=false;           // he was one; and somebody saw him change
    World::Chronicle chronicle;
    World::Verdict will;
    World::Scene scene;                    // as it was asked
    std::vector<Thing> things,asked;
    std::vector<U> cast;                   // who the actors of `scene` are
    std::vector<Sent> sent;
    U sentCount=0,measured=0,wars=0;
    std::string feeling;                   // kept for the talk: how the street takes the traveller
    double pondered=-9,dawn=0;             // when the will was last asked, and when it looks again by itself
    std::vector<std::string> knows[souls];
    std::vector<Put> put;
    std::unordered_map<U,Works> works;
    bool graded=false;                     // the ground was filled in since the city was loaded
    int merged=0;                          // the day on which that was last taken over

    std::vector<Harm> harms;               // the worst first
    std::vector<Pit> pits;
    U harmed=0;                            // buildings, all of them
    float lost=0;
    std::unordered_map<U,float> before;    // m3 missing of each building, when the will last looked
    std::unordered_map<U,U> owner;         // whose home a building is
    std::unordered_map<U,Box> houses;      // and how large it is, by the goal at its door
    Streets streets;
    float calm=99,reprobe=-1,look=0,lonely=0;
    std::vector<Person> people;
    std::vector<SoldierView> crowd;        // as many rows as the archers of a war
    V stand{};                             // the square
    V lens{},sight{};                      // from where a film sees them
    bool framed=false,led=false;           // led: the player took over from the film
    bool journal=false,keep=false;         // J; the books outlive this restart
    U call=~0u;                            // a rehearsal: whom E means

    std::unique_ptr<LocalMind::Mind> mind;
    std::uint64_t question=0;
    U asking=0;                            // 1 the will, 2 somebody speaks, 3 somebody answers, 4 the will draws, 5 it reads a notice, 6 it finds people for some work, 7 what happened while the lord was away, 8 a drawing
    std::string absence;                   // the numbers of that time, for 7
    U absentFolk=0;std::vector<std::string> absentTitles;double absent=0;      // as they were when he left; for how many days
    double leave=0;float leaving_=0;       // days: he goes as soon as they have settled what was afoot; s that he has waited
    std::vector<U> deeds;                  // which acts the things to do of the last question are
    float asked_=0;                        // s since then
    Line voice;
    std::string voiceKnown;

    // The city as it was planned, and which block of that each block now is part of.
    std::shared_ptr<Plan> first;
    std::vector<U> from;
    std::unordered_map<U,Worn> worn,built; // now, and when this city was loaded (R goes back to that)
    std::shared_ptr<Plan> next;            // for Play::Begin
    bool rebuild=false;
    // Everybody within `r` of a place.
    template<class F> void Near(V at,float r,F&& f) const {
        const auto& s=streets;
        if(s.first.empty())return;
        const int m=int(s.n/2),x0=std::clamp(int((at.x-r-s.lo.x)/2.5f),0,m-1),x1=std::clamp(int((at.x+r-s.lo.x)/2.5f),0,m-1),
            z0=std::clamp(int((at.z-r-s.lo.z)/2.5f),0,m-1),z1=std::clamp(int((at.z+r-s.lo.z)/2.5f),0,m-1);
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)for(int k=s.first[size_t(x)+size_t(m)*z];k>=0;k=s.after[k]){
            const float a=people[k].foot.x-at.x,b=people[k].foot.z-at.z;
            if(a*a+b*b<r*r)f(U(k),std::sqrt(a*a+b*b));
        }
    }
};
} // namespace CrownCity
