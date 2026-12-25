#pragma once
// AI_NAV_WORLD_WILL. The world notices what the player does, thinks of what should come of
// it, and sends people to do it. Nothing here knows of cities, walls or wars:
//  - Chronicle: whatever system sees somebody do something writes an Event, in words. Blows
//    to one place become one event; what was measured of it afterwards is added to it.
//  - Ponder: a local model is shown what is new and who and what there is, and says how people
//    take it, how they spend their next days, whether coins change hands, and whom it sends.
//  - Draw: only when something is to be built: what such a place needs, in which order.
// The host (Crown: CrownWorld.inl) carries that out with its own means, or cannot, and writes
// what became of it into the chronicle as well.
#include "LocalMind.h"
#include <string>
#include <vector>

namespace World {
struct Event {
    double hour=0,last=0;                  // world time: when it began, and the latest of it
    std::string what;                      // one sentence with its subject
    std::string place;
    std::vector<std::string> found;        // what was measured of it later
    float at[3]{};
    float weight=1;                        // 1 small talk, 3 a wall, 6 a house, 9 a battle
    unsigned count=1;
    unsigned kind=0;                       // the host's own; equal kinds near each other are one event
    unsigned id=0;
    bool player=true;                      // or: something that the will had sent for
    bool told=false;                       // to the will
};
class Chronicle {
public:
    std::vector<Event> all;                // the oldest are forgotten first
    // Merges into an untold event of the same kind within `reach` m and `hours`.
    Event& Note(Event e,float reach=30,float hours=.6f);
    float Fresh() const;                   // the weight of all that is untold
    void Told(){for(auto& e:all)e.told=true;}
    unsigned next=1;
};
struct Actor { std::string name,who,doing; };
struct Thing { std::string name,state; };
struct Cause { std::string text; unsigned who=0,other=~0u; bool change=false; };      // of whom it is, by actor
struct Block { std::string name,what; };     // something that can be built, and what it is for
// What people can do, whatever it is about. Everything that comes of an event is put together
// from these few; no event has code of its own.
enum Do:unsigned { Look, Tell, Meet, Work, Guard, Hide, Dos };
enum Life:unsigned { Usual, Shut, Watch, Gather, Labour, Feast, Lives };       // how all of them spend their days
enum Mood:unsigned { Unmoved, Amused, Glad, Thankful, Curious, Worried, Afraid, Angry, Moods };
enum Kind:unsigned { Joke, Talk, Question, News, Danger, Order, Request, Promise, Gift, Tax, Holiday, Deed, Kinds };
const char* Name(Do,unsigned language);
const char* Name(Life,unsigned language);
const char* Name(Mood,unsigned language);
const char* Name(Kind,unsigned language);
struct Beat {
    unsigned actor=0,verb=0,thing=~0u,other=~0u;
    float hours=0;
    std::string why;
};
// AI_NAV_WORLD_READING. What a notice says, settled before anybody thinks about what comes of
// it, from its words alone: who gives whom how much, and whether it is meant to be done. The
// numbers to choose from are those that stand in it.
struct Reading {
    std::string says;                      // in other words
    bool meant=false;                      // to be done from now on; not talk, a question, a dream, news of others
    bool all=true;                         // of everybody; or of one person, or whoever does something
    int each=0;                            // coins for each of them; below 0: from each
    bool daily=false,stop=false,build=false;
    bool work=false;                       // somebody is to do a thing day after day, or to live by other hours
};
// Everything that the will is shown. Names must be unique; they are what it answers with.
struct Scene {
    unsigned language=0;                   // 0 Chinese, 1 English, 2 Japanese
    std::string now;                       // when and where, how things stand
    std::string secret;                    // what only the will knows
    std::vector<Actor> actors;
    std::vector<Thing> things;
    std::vector<Block> blocks;             // for Design
    std::vector<std::string> places;
    std::vector<std::string> afoot;        // what was sent for before and is not done yet
    const Chronicle* chronicle=nullptr;
    std::string thread;                    // its own last thought on where this is going
    std::vector<Reading> heard;            // of the notices that are new
    std::vector<std::string> acts;         // for Roster: what one can do with an hour
    std::string site,work,wish;            // where the work is and what, if that is settled; what it is about
    unsigned room=0;                       // how many it wants; 0: the will says
    std::vector<Cause> causes;             // for Happening
};
struct Verdict {
    unsigned kind=0,life=0,mood=0,days=0;
    bool build=false;
    std::string read,thread;               // how people take it; what the will keeps in mind
    std::vector<Beat> beats;
};
struct Design {
    struct Part { unsigned block=0,count=1,place=0; std::string why; };
    std::string plan,name;
    std::vector<Part> parts;               // in the order in which they are needed
};
// AI_NAV_WORLD_ROSTER. Who takes up some work, and how their days go from then on.
struct Roster {
    struct One { unsigned who=0; std::string why; };
    std::string title;
    unsigned act=0,place=0,spare=0;        // the work, where, and what they like to do after it
    float from=7,to=18;                    // o'clock; to < from: through the night. Meals and sleep are the host's
    std::vector<One> people;
};
// AI_NAV_WORLD_MEANWHILE. The host has made up by its rules for a time that nobody saw, and has the
// numbers of it. Out of those it says what may have come between people (Scene::causes, all true);
// the model picks some and says what they did about it, and how they feel.
struct Happening { unsigned who=0,other=~0u,mood=0; bool change=false; std::string what; };     // change: wants other work
LocalMind::Ask Meanwhile(const Scene&);                                    // `wish`: the numbers
bool Read(const std::string& answer,const Scene&,std::vector<Happening>&);
LocalMind::Ask Standing(unsigned language,const std::string& notice);     // is there such work in it?
bool Stands(const std::string& answer,unsigned language);
LocalMind::Ask Arrange(const Scene&);
bool Read(const std::string& answer,const Scene&,Roster&);
LocalMind::Ask Listen(unsigned language,const std::string& notice);
bool Read(const std::string& answer,unsigned language,Reading&);
LocalMind::Ask Ponder(const Scene&);
bool Read(const std::string& answer,const Scene&,Verdict&);
LocalMind::Ask Draw(const Scene&,const std::string& wish);
bool Read(const std::string& answer,const Scene&,Design&);
// The numbers that stand in a text, 12 or 一百二十. Money that nobody wrote is not moved.
std::vector<long long> Numbers(const std::string&);
// AI_NAV_CROWN_SHEET. A drawing that the lord hands over. The host has measured it: which rooms there are,
// how large, where the doors are. What it is for, of what, how high, and what belongs in it is asked here.
enum WallOf { Timber, StoneWall, BrickWall, Clay, WallKinds };
enum RoofOf { Thatched, Tiled, Shingled, Slated, Battlements, NoRoof, RoofKinds };
enum Thing_ { Bed, Table, Chair, Bench, Cupboard, Bookshelf, Hearth, Stove, Barrel, Chest, Counter, Rug, Lantern, Plant, Banner, Anvil, WeaponRack, Altar, Sacks, Jar, Things };
struct Drawing {
    struct Room { std::string mark,measure,use; float area=20; };       // A, B, ...; what the host has measured; what it is to be; m2
    std::vector<Room> rooms;
    unsigned kind=0,storeys=1,wall=0,roof=0,windows=1;    // kind: which of `kinds`
    std::string name,say,upstairs;                       // upstairs: what the floor above is for
    std::vector<unsigned> towers;                        // rooms that rise one storey over the rest
};
struct Answer { bool fine=true,off=false,again=false; int storeys=0,wall=-1,roof=-1,windows=-1,size=0,door=-1,tower=-1; std::string say; };   // off: not wanted any more; again: he wants to draw it anew
struct Furnishing { bool wanted=true; std::string say; struct Item { unsigned room=0,thing=0,many=1; }; std::vector<Item> items; };
const char* Name(Thing_,unsigned language);
LocalMind::Ask Sketch(unsigned language,const Drawing&,const std::vector<std::string>& kinds,const std::vector<std::string>& what,const std::string& words);
bool Read(const std::string& text,unsigned language,const std::vector<std::string>& kinds,Drawing&);
LocalMind::Ask Reply(unsigned language,const Drawing&,const std::string& asked,const std::string& words);
bool Read(const std::string& text,unsigned language,Answer&);
LocalMind::Ask Furnish(unsigned language,const Drawing&,const std::string& words);
bool Read(const std::string& text,unsigned language,const Drawing&,Furnishing&);
// The model of this machine decides well in Japanese but speaks it badly. There the craftsman's lines are put
// together from what it has decided, so that they are both good Japanese and true. `what`: what the house is.
std::string Told(const Drawing&,const std::string& what,const std::string& words);
std::string Told(const Answer&,const Drawing& before);
std::string Told(const Furnishing&,const std::string& words);
} // namespace World
