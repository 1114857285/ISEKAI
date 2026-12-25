// AI_NAV_CROWN_SHEET. The lord draws a house on parchment, writes a line under it, and hands it over.
// The host measures the ink: walls, rooms, doors, and where on the ground it can stand. The craftsman
// (World::Sketch, Reply, Furnish) thinks what it is for, of what, and what belongs in it, and asks
// whether it is what was meant. The frame goes up at once, then what is in it, then the roof.
// After RoomSketch of AI Native 1.0: there a tool for map makers with fixed forms, here ink and words.
namespace {
using Ink=Days::Sheet::P;
constexpr int SheetX=48,SheetZ=32;             // half metres
constexpr float SheetCell=.5f,SheetW=SheetX*SheetCell,SheetD=SheetZ*SheetCell;
enum Plan_:std::uint8_t { Blank_, Floor_, Wall_, Door_ };
constexpr U NoRoom=255;
const Tone brick_{{.40f,.165f,.105f},1,1.9f},clay_{{.50f,.375f,.235f},1,1.7f},slate_{{.175f,.19f,.215f},1,2.5f},shingle_{{.215f,.135f,.075f}},tile_{{.46f,.115f,.060f},1,1.8f};
float Far(Ink a,Ink b){return std::hypot(a.x-b.x,a.z-b.z);}
Ink Near_(Ink p,Ink a,Ink b){
    const float x=b.x-a.x,z=b.z-a.z,l=x*x+z*z,t=l>1e-6f?std::clamp(((p.x-a.x)*x+(p.z-a.z)*z)/l,0.f,1.f):0.f;
    return {a.x+t*x,a.z+t*z};
}
// A line drawn by hand, in as few straight pieces as it had in mind (Douglas and Peucker, 1973).
void Pieces(const std::vector<Ink>& p,size_t a,size_t b,float slack,std::vector<Ink>& out){
    float most=slack;size_t at=0;
    for(size_t i=a+1;i<b;++i){const float d=Far(p[i],Near_(p[i],p[a],p[b]));if(d>most){most=d;at=i;}}
    if(at){Pieces(p,a,at,slack,out);Pieces(p,at,b,slack,out);}
    else out.push_back(p[b]);
}
struct Wallline { std::vector<Ink> p; bool ring=false; };
}
// What the ink says. `cell`: nothing, floor, wall, door, by half metres; `room`: whose floor it is.
void Play::Fathom(){
    auto& s=days.sheet;
    s.cell.assign(SheetX*SheetZ,Blank_);s.room.assign(SheetX*SheetZ,std::uint8_t(NoRoom));s.spaces.clear();s.opened=0;
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    const auto in=[](Ink p){return Ink{std::clamp(p.x,.76f,SheetW-.76f),std::clamp(p.z,.76f,SheetD-.76f)};};
    std::vector<Wallline> lines;std::vector<float> xs,zs;
    const auto fit=[](std::vector<float>& all,float v){for(float o:all)if(std::abs(o-v)<.8f)return o;all.push_back(v);return v;};
    for(const auto& ink:s.ink){
        std::vector<Ink> p;
        for(const auto& q:ink)if(p.empty()||Far(p.back(),in(q))>.12f)p.push_back(in(q));
        float length=0;for(size_t i=1;i<p.size();++i)length+=Far(p[i-1],p[i]);
        if(length<1.f)continue;
        Wallline w;
        w.ring=length>5&&Far(p.front(),p.back())<1.05f;
        if(w.ring){
            // Begin at a corner, not in the middle of a wall.
            size_t far_=0,other=0;for(size_t i=0;i<p.size();++i)if(Far(p[i],p[0])>Far(p[far_],p[0]))far_=i;
            for(size_t i=0;i<p.size();++i)if(Far(p[i],p[far_])>Far(p[other],p[far_]))other=i;
            std::rotate(p.begin(),p.begin()+far_,p.end());other=(other+p.size()-far_)%p.size();p.push_back(p.front());
            if(!other)other=p.size()/2;
            w.p.push_back(p[0]);Pieces(p,0,other,.5f,w.p);Pieces(p,other,p.size()-1,.5f,w.p);w.p.pop_back();
        }else{w.p.push_back(p[0]);Pieces(p,0,p.size()-1,.5f,w.p);}
        // A hook at the end of a stroke is no wall.
        if(!w.ring){while(w.p.size()>2&&Far(w.p[0],w.p[1])<.7f)w.p.erase(w.p.begin());while(w.p.size()>2&&Far(w.p.back(),w.p[w.p.size()-2])<.7f)w.p.pop_back();}
        // Nearly level is level, nearly upright is upright, and in line with what is there already.
        const size_t n=w.p.size(),sides=w.ring?n:n-1;
        std::vector<Ink> now=w.p;
        for(size_t i=0;i<sides;++i){
            auto& a=w.p[i];auto& b=w.p[(i+1)%n];const float dx=std::abs(a.x-b.x),dz=std::abs(a.z-b.z);
            if(std::max(dx,dz)<.9f)continue;
            if(dz<.32f*dx)now[i].z=now[(i+1)%n].z=fit(zs,.5f*(a.z+b.z));
            else if(dx<.32f*dz)now[i].x=now[(i+1)%n].x=fit(xs,.5f*(a.x+b.x));
        }
        w.p=std::move(now);
        lines.push_back(std::move(w));
    }
    // Ends that nearly touch a wall do; the others are the sides of an opening.
    struct End { size_t line;bool last; };
    std::vector<End> free_;
    const auto nearest=[&](Ink e,size_t line,bool last,Ink& hit){
        float best=1e9f;
        for(size_t k=0;k<lines.size();++k){
            const auto& w=lines[k];const size_t n=w.p.size(),sides=w.ring?n:n-1;
            for(size_t i=0;i<sides;++i){
                if(k==line&&(last?i+1==sides:i==0))continue;
                const Ink q=Near_(e,w.p[i],w.p[(i+1)%n]);const float d=Far(e,q);
                if(k==line&&(last?i+2==sides:i==1)&&d<.9f*Far(w.p[last?n-1:0],w.p[last?n-2:1]))continue;      // the wall that it turns off from
                if(d<best){best=d;hit=q;}
            }
        }
        return best;
    };
    for(size_t k=0;k<lines.size();++k)if(!lines[k].ring)for(const bool last:{false,true}){
        auto& p=lines[k].p;auto& e=last?p.back():p.front();const auto& before=last?p[p.size()-2]:p[1];
        Ink hit{};
        if(nearest(e,k,last,hit)<1.05f){
            const bool level=std::abs(e.z-before.z)<.02f,upright=std::abs(e.x-before.x)<.02f;
            if(!upright)e.x=hit.x;
            if(!level)e.z=hit.z;
        }else free_.push_back({k,last});
    }
    const auto rule=[&](Ink a,Ink b,std::uint8_t what){
        const int n=std::max(1,int(Far(a,b)/.08f));int px=-1,pz=-1;
        for(int i=0;i<=n;++i){
            const float t=float(i)/n;const int x=std::clamp(int((a.x+(b.x-a.x)*t)/SheetCell),1,SheetX-2),z=std::clamp(int((a.z+(b.z-a.z)*t)/SheetCell),1,SheetZ-2);
            const auto mark=[&](int X,int Z){auto& c=s.cell[at(X,Z)];if(c!=Wall_)c=what;};
            if(px>=0&&px!=x&&pz!=z)mark(px,z);
            mark(x,z);px=x;pz=z;
        }
    };
    for(const auto& w:lines){const size_t n=w.p.size(),sides=w.ring?n:n-1;for(size_t i=0;i<sides;++i)rule(w.p[i],w.p[(i+1)%n],Wall_);}
    std::vector<char> used(free_.size());
    for(size_t i=0;i<free_.size();++i)if(!used[i]){
        const auto of=[&](const End& e){return e.last?lines[e.line].p.back():lines[e.line].p.front();};
        const Ink e=of(free_[i]);float best=3.5f;size_t to=~size_t{};
        for(size_t j=i+1;j<free_.size();++j)if(!used[j]&&Far(e,of(free_[j]))<best){best=Far(e,of(free_[j]));to=j;}
        Ink hit{};
        if(to<free_.size()){used[to]=1;rule(e,of(free_[to]),Door_);}
        else if(nearest(e,free_[i].line,free_[i].last,hit)<3.3f)rule(e,hit,Door_);
    }
    // Outside is what one gets to from the rim; what is left is rooms.
    std::vector<char> out(s.cell.size());std::vector<int> queue;
    const auto spread=[&](int from,const auto& may,const auto& take){
        queue.assign(1,from);take(from);
        for(size_t q=0;q<queue.size();++q){
            const int x=queue[q]%SheetX,z=queue[q]/SheetX;
            for(const auto [a,b]:{std::pair{x+1,z},{x-1,z},{x,z+1},{x,z-1}})if(a>=0&&b>=0&&a<SheetX&&b<SheetZ&&may(a+SheetX*b)){take(a+SheetX*b);queue.push_back(a+SheetX*b);}
        }
    };
    const auto shut=[&](int i){return s.cell[i]==Wall_||s.cell[i]==Door_;};
    spread(0,[&](int i){return !out[i]&&!shut(i);},[&](int i){out[i]=1;});
    std::vector<std::vector<int>> found;
    std::vector<char> seen(s.cell.size());
    for(int i=0;i<SheetX*SheetZ;++i)if(!out[i]&&!shut(i)&&!seen[i]){
        spread(i,[&](int j){return !out[j]&&!shut(j)&&!seen[j];},[&](int j){seen[j]=1;});
        if(queue.size()<8)for(int j:queue)s.cell[j]=Wall_;          // the slit between two lines that were meant as one
        else found.push_back(queue);
    }
    std::sort(found.begin(),found.end(),[](const auto& a,const auto& b){return a.size()>b.size();});
    if(found.size()>8)found.resize(8);
    for(const auto& f:found){
        Days::Sheet::Space r;r.x0=r.z0=99;
        for(int i:f){
            s.cell[i]=Floor_;s.room[i]=std::uint8_t(s.spaces.size());
            const float x=(i%SheetX)*SheetCell,z=(i/SheetX)*SheetCell;
            r.x0=std::min(r.x0,x);r.z0=std::min(r.z0,z);r.x1=std::max(r.x1,x+SheetCell);r.z1=std::max(r.z1,z+SheetCell);
        }
        r.area=f.size()*SheetCell*SheetCell;s.spaces.push_back(r);
    }
    if(s.spaces.empty())return;
    // An opening that leads nowhere is none.
    const auto side=[&](int x,int z)->int{const size_t i=at(x,z);return s.cell[i]==Floor_?int(s.room[i]):s.cell[i]==Blank_?-1:-2;};
    for(int again=0;again<6;++again)for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(s.cell[at(x,z)]==Door_){
        int near_=0;for(const auto [a,b]:{std::pair{x+1,z},{x-1,z},{x,z+1},{x,z-1}})near_+=s.cell[at(a,b)]==Floor_||s.cell[at(a,b)]==Door_;
        if(!near_)s.cell[at(x,z)]=Blank_;
    }
    // From outside one has to come into every room. Where no door was drawn, he makes one.
    for(int tries=0;tries<12;++tries){
        const size_t rooms=s.spaces.size();
        std::vector<char> reached(rooms+1);reached[rooms]=1;         // the last: outside
        bool outer=false;
        for(bool more=true;more;){
            more=false;
            std::vector<char> done(s.cell.size());
            for(int i=0;i<SheetX*SheetZ;++i)if(s.cell[i]==Door_&&!done[i]){
                spread(i,[&](int j){return s.cell[j]==Door_&&!done[j];},[&](int j){done[j]=1;});
                std::vector<size_t> meets;
                for(int j:queue)for(const auto [a,b]:{std::pair{j%SheetX+1,j/SheetX},{j%SheetX-1,j/SheetX},{j%SheetX,j/SheetX+1},{j%SheetX,j/SheetX-1}}){const int q=side(a,b);if(q>=-1)meets.push_back(q<0?rooms:size_t(q));}
                bool any=false;for(size_t m:meets){any|=reached[m]!=0;outer|=m==rooms;}
                if(any)for(size_t m:meets)if(!reached[m]){reached[m]=1;more=true;}
            }
        }
        if(std::all_of(reached.begin(),reached.end(),[](char c){return c!=0;}))break;
        if(!Pierce(reached,outer,-1))break;
        ++s.opened;
    }
}
// A door is broken where there is none: into a room that nobody gets to, or on one side of the house.
bool Play::Pierce(const std::vector<char>& reached,bool outer,int face){
    auto& s=days.sheet;
    const int rooms=int(s.spaces.size());
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    const auto side=[&](int x,int z)->int{const size_t i=at(x,z);return s.cell[i]==Floor_?int(s.room[i]):s.cell[i]==Blank_?rooms:-2;};
    float best=1e9f;int bx=0,bz=0;bool level=true;
    for(const bool flat:{true,false})for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x){
        int a=-2,b=-2;bool good=true;
        for(int k=-1;k<=3&&good;++k){
            const int X=flat?x+k:x,Z=flat?z:z+k;
            if(X<1||Z<1||X>=SheetX-1||Z>=SheetZ-1||s.cell[at(X,Z)]!=Wall_){good=false;break;}
            if(k<0||k>2)continue;
            const int p=flat?side(X,Z-1):side(X-1,Z),q=flat?side(X,Z+1):side(X+1,Z);
            if(p<0||q<0||p==q||(k&&(p!=a||q!=b)))good=false;
            a=p;b=q;
        }
        if(!good)continue;
        const float mx=(flat?x+1.5f:x+.5f)*SheetCell,mz=(flat?z+.5f:z+1.5f)*SheetCell;
        float score;
        if(face>=0){
            // front, right, back, left of the sheet
            const bool there=face==0?flat&&a==rooms:face==1?!flat&&b==rooms:face==2?flat&&b==rooms:!flat&&a==rooms;
            if(!there)continue;
            const auto& r=s.spaces[size_t(a==rooms?b:a)];
            score=flat?std::abs(mx-.5f*(r.x0+r.x1))-.05f*r.area:std::abs(mz-.5f*(r.z0+r.z1))-.05f*r.area;
        }else{
            if((reached[size_t(a)]!=0)==(reached[size_t(b)]!=0))continue;
            const int fresh=reached[size_t(a)]?b:a,from=reached[size_t(a)]?a:b;
            const auto& r=s.spaces[size_t(fresh)];
            score=(from==rooms?(outer?40.f:0.f)+2*mz-.05f*r.area:4.f)+std::abs(flat?mx-.5f*(r.x0+r.x1):mz-.5f*(r.z0+r.z1));
        }
        if(score<best){best=score;bx=x;bz=z;level=flat;}
    }
    if(best>1e8f)return false;
    for(int k=0;k<3;++k)s.cell[at(level?bx+k:bx,level?bz:bz+k)]=Door_;
    return true;
}
// In words, for the one who is to build it.
void Play::Gauge(){
    auto& s=days.sheet;
    const U g=tongue;
    s.plan.rooms.clear();
    float x0=99,z0=99,x1=0,z1=0;for(const auto& q:s.spaces){x0=std::min(x0,q.x0);z0=std::min(z0,q.z0);x1=std::max(x1,q.x1);z1=std::max(z1,q.z1);}
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    for(size_t r=0;r<s.spaces.size();++r){
        const auto& q=s.spaces[r];
        World::Drawing::Room one;one.mark=std::string(1,char('A'+r));
        const float w=q.x1-q.x0,d=q.z1-q.z0;
        one.measure=Say(Tongue(g,"%.0f 米宽 %.0f 米深","%.0f m wide, %.0f m deep","幅%.0fm、奥行き%.0fm"),w,d);
        if(q.area<.88f*w*d)one.measure+=q.area>.70f*w*d&&std::abs(w-d)<1.6f?Tongue(g,"，圆的",", round","、丸い"):Tongue(g,"，带拐角",", with a corner in it","、かぎ形");
        // Where in the house, if it is not all of it.
        if(s.spaces.size()>1){
            const float mx=(.5f*(q.x0+q.x1)-x0)/(x1-x0),mz=(.5f*(q.z0+q.z1)-z0)/(z1-z0);
            static constexpr const char* where[9][3]={{"左前角","front left","左手前"},{"前边","at the front","手前"},{"右前角","front right","右手前"},{"左边","on the left","左"},{"正中","in the middle","中央"},{"右边","on the right","右"},{"左后角","back left","左奥"},{"后边","at the back","奥"},{"右后角","back right","右奥"}};
            one.measure=std::string(where[(mx<.36f?0:mx<.64f?1:2)+3*(mz<.36f?0:mz<.64f?1:2)][g])+Tongue(g,"，",", ","、")+one.measure;
        }
        std::vector<char> to(s.spaces.size());bool face[4]{};
        for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(s.cell[at(x,z)]==Door_){
            const int k[4][2]={{x,z-1},{x+1,z},{x,z+1},{x-1,z}};
            for(int f=0;f<4;++f)if(s.room[at(k[f][0],k[f][1])]==r){
                const int o=(f+2)%4;const size_t b=at(k[o][0],k[o][1]);
                if(s.cell[b]==Blank_)face[o]=true;else if(s.cell[b]==Floor_&&s.room[b]!=r)to[s.room[b]]=1;
            }
        }
        static constexpr const char* faces[4][3]={{"前面","front","前"},{"右面","right","右"},{"后面","back","後ろ"},{"左面","left","左"}};
        for(int f=0;f<4;++f)if(face[f])one.measure+=std::string(Tongue(g,"，门朝外，开在",", a door outside at the ","、外への入口は"))+faces[f][g];
        for(size_t o=0;o<to.size();++o)if(to[o])one.measure+=Say(Tongue(g,"，和 %c 相通",", a door to %c","、%cと通じる"),char('A'+o));
        one.area=q.area;s.plan.rooms.push_back(std::move(one));
    }
}
// Half metres of the sheet as a box on the ground.
Box Play::OnGround(float x0,float z0,float x1,float z1,float lo,float hi) const {
    const auto& s=days.sheet;
    const V right=s.quarter==0?V{1,0,0}:s.quarter==1?V{0,0,-1}:s.quarter==2?V{-1,0,0}:V{0,0,1},ahead=s.quarter==0?V{0,0,1}:s.quarter==1?V{1,0,0}:s.quarter==2?V{0,0,-1}:V{-1,0,0};
    const V o{s.at.x,0,s.at.z},a=o+right*(x0*SheetCell-.5f*SheetW)+ahead*(z0*SheetCell-.5f*SheetD),b=o+right*(x1*SheetCell-.5f*SheetW)+ahead*(z1*SheetCell-.5f*SheetD);
    return {{std::min(a.x,b.x),lo,std::min(a.z,b.z)},{std::max(a.x,b.x),hi,std::max(a.z,b.z)}};
}
// Where it can stand: level enough, and nothing in the way. As near as can be to where he pointed.
bool Play::Settle_(){
    auto& s=days.sheet;
    const V want=s.at;
    std::vector<std::pair<int,int>> test;
    for(int z=0;z<SheetZ;++z)for(int x=0;x<SheetX;++x)if(s.cell[size_t(x+SheetX*z)]!=Blank_&&(x+2*z)%3==0)test.push_back({x,z});
    for(int k=0;k<360;++k){
        const float r=.95f*std::sqrt(float(k)),a=2.39996f*k;
        s.at={want.x+r*std::cos(a),0,want.z+r*std::sin(a)};
        float lo=1e9f,hi=-1e9f;bool good=true;
        for(const auto& [x,z]:test){
            const Box b=OnGround(float(x),float(z),float(x+1),float(z+1),0,0);const V m=(b.lo+b.hi)*.5f;
            const float y=matter.land.Sample(m.x,m.z);
            lo=std::min(lo,y);hi=std::max(hi,y);
            if(hi-lo>2.3f||std::abs(m.x)>94||std::abs(m.z)>96||Length(Flat(m-days.board))<4||(!s.paid&&Length(Flat(m-foot))<2.4f)||matter.Trace({m.x,y+9,m.z},Up*-1.f,8.75f,{.6f,.1f,.6f},false,false).Found()){good=false;break;}
        }
        if(good)for(const auto& j:days.jobs)if(!j.real){const V q=j.half.x>0?j.half:Room(j.block);Box b=OnGround(0,0,float(SheetX),float(SheetZ),0,0);if(j.at.x+q.x>b.lo.x&&j.at.x-q.x<b.hi.x&&j.at.z+q.z>b.lo.z&&j.at.z-q.z<b.hi.z){good=false;break;}}
        if(!good)continue;
        s.floor=hi+.18f;s.low=lo;s.shifted=r;s.at.y=s.floor;
        return true;
    }
    s.at=want;
    return false;
}
namespace {
// The fewest boxes, or nearly, that cover what is marked.
struct Patch { int x0,z0,x1,z1; };
std::vector<Patch> Patches(std::vector<char> m){
    std::vector<Patch> out;
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    for(int z=0;z<SheetZ;++z)for(int x=0;x<SheetX;++x)if(m[at(x,z)]){
        int x1=x;while(x1<SheetX&&m[at(x1,z)])++x1;
        int z1=z+1;
        for(;z1<SheetZ;++z1){bool all=true;for(int i=x;i<x1&&all;++i)all=m[at(i,z1)]!=0;if(!all)break;}
        for(int j=z;j<z1;++j)for(int i=x;i<x1;++i)m[at(i,j)]=0;
        out.push_back({x,z,x1,z1});
    }
    return out;
}
constexpr float Storey=3.f;
}
// Ground, walls with their openings, posts at the corners, the floors above and a stair to them.
std::vector<char> Play::Towers() const {
    const auto& s=days.sheet;std::vector<char> tall;
    size_t n=0;for(const U r:s.plan.towers)n+=r<s.spaces.size();
    if(!n||n>=s.spaces.size())return tall;
    tall.resize(s.cell.size());
    for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(s.cell[size_t(x+SheetX*z)]==Floor_&&std::find(s.plan.towers.begin(),s.plan.towers.end(),U(s.room[size_t(x+SheetX*z)]))!=s.plan.towers.end())
        for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a)if(s.cell[size_t(x+a+SheetX*(z+b))]!=Blank_)tall[size_t(x+a+SheetX*(z+b))]=1;
    return tall;
}
void Play::Framework(){
    auto& s=days.sheet;auto& job=s.work;
    job.cells.clear();job.parts.clear();job.next=0;job.part=0;s.stairs={};
    const Mason m{job,{},s.key};
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    const auto solid=[&](float x0,float z0,float x1,float z1,float lo,float hi,const Tone& t,float cell,float rough=.9f){const Box b=OnGround(x0,z0,x1,z1,lo,hi);m.Solid(b.lo,b.hi,t,cell,rough);};
    const Tone wall=s.plan.wall==World::Timber?wood:s.plan.wall==World::StoneWall?stone:s.plan.wall==World::BrickWall?brick_:clay_,trim=s.plan.wall==World::StoneWall?stone*.72f:dark;
    const float thin=s.plan.wall==World::Timber?.11f:0.f;          // boards are not as thick as stone
    std::vector<char> all(s.cell.size()),inside(s.cell.size());
    for(size_t i=0;i<s.cell.size();++i){all[i]=s.cell[i]!=Blank_;inside[i]=s.cell[i]==Floor_||s.cell[i]==Door_;}
    for(const auto& p:Patches(all))solid(p.x0-.2f,p.z0-.2f,p.x1+.2f,p.z1+.2f,s.low-.6f,s.floor,stone*.9f,1.4f);
    for(const auto& p:Patches(inside))solid(float(p.x0),float(p.z0),float(p.x1),float(p.z1),s.floor,s.floor+.05f,s.plan.wall==World::StoneWall?stone*1.3f:wood*1.75f,1.5f,.8f);
    const U high=std::clamp(s.plan.storeys,1u,3u);
    // The stair: a strip of a room along a wall, away from the doors.
    if(high>1){
        float best=-1;
        for(const bool flat:{true,false})for(int z=1;z<SheetZ-10;++z)for(int x=1;x<SheetX-10;++x){
            const int nx=flat?10:2,nz=flat?2:10;bool good=true;int walls=0;
            for(int b=0;b<nz&&good;++b)for(int a=0;a<nx&&good;++a){
                good=s.cell[at(x+a,z+b)]==Floor_&&s.room[at(x+a,z+b)]==s.room[at(x,z)];
                for(const auto [i,j]:{std::pair{x+a+1,z+b},{x+a-1,z+b},{x+a,z+b+1},{x+a,z+b-1}}){walls+=s.cell[at(i,j)]==Wall_;good=good&&s.cell[at(i,j)]!=Door_;}
            }
            if(good&&walls+.01f*z>best){best=walls+.01f*z;s.stairs={x,z,nx,nz};}
        }
    }
    const auto& st=s.stairs;
    const auto well=[&](int x,int z){return st.nx&&x>=st.x&&x<st.x+st.nx&&z>=st.z&&z<st.z+st.nz;};
    const auto tall=Towers();
    for(U k=0;k<high+!tall.empty();++k){
        const float y=s.floor+Storey*k,top=y+Storey-.12f;
        const auto here=[&](int x,int z){return k<high||tall[at(x,z)];};
        if(k){
            std::vector<char> deck=all;for(int z=0;z<SheetZ;++z)for(int x=0;x<SheetX;++x)if((k<high&&well(x,z))||!here(x,z))deck[at(x,z)]=0;
            for(const auto& p:Patches(deck))solid(float(p.x0),float(p.z0),float(p.x1),float(p.z1),y-.12f,y+.05f,wood*1.5f,1.5f);
        }
        if(k+1<high&&st.nx){
            const bool flat=st.nx>st.nz;
            for(int i=0;i<8;++i){const float a=float(i+1),h=y+Storey*(i+1)/8.f;solid(st.x+(flat?a:0.f),st.z+(flat?0.f:a),flat?st.x+a+1:float(st.x+st.nx),flat?float(st.z+st.nz):st.z+a+1,std::max(y,h-.75f),h,wood*.9f,1.2f);}
        }
        // Walls in runs, along the sheet first, then across it.
        std::vector<char> done(s.cell.size());
        const auto closed=[&](int x,int z){return here(x,z)&&(s.cell[at(x,z)]==Wall_||(k&&s.cell[at(x,z)]==Door_));};
        const auto open_=[&](int x,int z){return s.cell[at(x,z)]==Blank_||!here(x,z);};
        const auto run=[&](int x,int z,int n,bool flat){
            const auto put=[&](float a,float b,float lo,float hi,const Tone& t){
                if(b-a<.05f||hi-lo<.05f)return;
                const float A=a<=0?a+(thin&&!flat?0:0):a;
                if(flat)solid(x+A,z+thin,x+b,z+1-thin,lo,hi,t,1.05f);else solid(x+thin,z+A,x+1-thin,z+b,lo,hi,t,1.05f);
            };
            int outer=0;for(int i=0;i<n;++i)outer+=flat?open_(x+i,z-1)||open_(x+i,z+1):open_(x-1,z+i)||open_(x+1,z+i);
            const int every=s.plan.windows==0?9:s.plan.windows==1?6:4,many=outer*10>n*6?(n-1)/every+(n>=4&&n<=every?1:0):0;
            // Closed below and above, and between the windows.
            const float sill=y+(s.plan.windows==0?1.3f:.95f),lintel=y+2.15f;
            if(!many){put(0,float(n),y,top,wall);return;}
            put(0,float(n),y,sill,wall);put(0,float(n),lintel,top,wall);
            float from=0;const float half=s.plan.windows==0?.7f:1.f;
            for(int i=0;i<many;++i){const float c=n*(i+.5f)/many;put(from,c-half,sill,lintel,wall);from=c+half;put(c-half-.1f,c+half+.1f,sill-.10f,sill,trim*1.2f);}
            put(from,float(n),sill,lintel,wall);
        };
        for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(closed(x,z)&&!done[at(x,z)]){
            int n=0;while(closed(x+n,z))++n;
            if(n<3)continue;
            for(int i=0;i<n;++i)done[at(x+i,z)]=1;
            run(x,z,n,true);x+=n;
        }
        for(int x=1;x<SheetX-1;++x)for(int z=1;z<SheetZ-1;++z)if(closed(x,z)&&!done[at(x,z)]){
            int n=0;while(closed(x,z+n)&&!done[at(x,z+n)])++n;
            for(int i=0;i<n;++i)done[at(x,z+i)]=1;
            run(x,z,n,false);z+=n;
        }
        // Over a door goes a beam; at the corners stand posts.
        if(!k){
            std::vector<char> doors(s.cell.size());for(size_t i=0;i<doors.size();++i)doors[i]=s.cell[i]==Door_;
            for(const auto& p:Patches(doors))solid(float(p.x0),float(p.z0),float(p.x1),float(p.z1),y+2.25f,top,p.x1-p.x0>7||p.z1-p.z0>7?trim:wall,1.05f);
        }
        for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(s.cell[at(x,z)]==Wall_&&here(x,z)){
            const bool e=closed(x+1,z),w=closed(x-1,z),n=closed(x,z+1),q=closed(x,z-1);
            if((e!=w)&&(n!=q)&&(open_(x+1,z+1)||open_(x-1,z-1)||open_(x+1,z-1)||open_(x-1,z+1)))solid(x-.06f,z-.06f,x+1.06f,z+1.06f,y,top+.04f,trim,1.5f);
        }
    }
    std::stable_sort(job.cells.begin(),job.cells.end(),[](const auto& a,const auto& b){return int(a.b.lo.y/.7f)<int(b.b.lo.y/.7f);});
}
// Over any outline: each step of it lies as much further in as it is higher.
void Play::Cover(){
    auto& s=days.sheet;auto& job=s.work;
    s.ridge=s.floor+Storey*std::clamp(s.plan.storeys,1u,3u)+(s.plan.roof==World::Battlements?.9f:0.f);
    if(s.plan.roof==World::NoRoof)return;
    const Mason m{job,{},s.key+7u};
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    const auto tall=Towers();
    if(!tall.empty())s.ridge+=Storey;
    for(int over=0;over<1+!tall.empty();++over){
    const float y=s.floor+Storey*(std::clamp(s.plan.storeys,1u,3u)+over)-.12f;
    std::vector<int> deep(s.cell.size());int most=0;
    for(size_t i=0;i<deep.size();++i)deep[i]=s.cell[i]!=Blank_&&(tall.empty()||tall[i]==over)?99:0;
    const auto rim=[&](int x,int z){return s.cell[at(x,z)]==Blank_||(over&&!tall[at(x,z)]);};
    const auto layer=[&](const auto& in,float lo,float hi,const Tone& t,float cell){
        std::vector<char> mask(deep.size());for(size_t i=0;i<mask.size();++i)mask[i]=in(deep[i]);
        for(const auto& p:Patches(mask)){const Box b=OnGround(float(p.x0),float(p.z0),float(p.x1),float(p.z1),lo,hi);m.Solid(b.lo,b.hi,t,cell);}
    };
    if(s.plan.roof==World::Battlements){
        const Tone t=s.plan.wall==World::BrickWall?brick_:s.plan.wall==World::Timber?wood:stone;
        layer([](int d){return d>0;},y,y+.24f,t*.85f,1.5f);
        for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(deep[at(x,z)]&&(rim(x+1,z)||rim(x-1,z)||rim(x,z+1)||rim(x,z-1))){
            const Box b=OnGround(float(x),float(z),float(x+1),float(z+1),y+.24f,y+(((x+z)/2)%2?1.45f:.85f));m.Solid(b.lo,b.hi,t,1.1f);
        }
        continue;
    }
    // Eaves: one step over the walls.
    {const auto was=deep;for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(!was[at(x,z)])for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a)if(was[at(x+a,z+b)])deep[at(x,z)]=99;}
    for(int turn=0;turn<2;++turn)for(int k=0;k<SheetX*SheetZ;++k){
        const int i=turn?SheetX*SheetZ-1-k:k,x=i%SheetX,z=i/SheetX;
        if(!deep[i])continue;
        for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a)deep[i]=std::min(deep[i],(x+a<0||z+b<0||x+a>=SheetX||z+b>=SheetZ?0:deep[at(x+a,z+b)])+((a||b)?1:0));
    }
    for(int d:deep)most=std::max(most,d);
    const Tone t=s.plan.roof==World::Thatched?thatch:s.plan.roof==World::Tiled?tile_:s.plan.roof==World::Shingled?shingle_:slate_;
    const int step=most>9?2:1;const float rise=(s.plan.roof==World::Slated?.30f:.38f)*(step>1?1.45f:1.f);
    int k=0;
    for(int from=1;from<=most;from+=step,++k)layer([&](int d){return d>=from&&(d<from+step+1||from+2*step>most);},y+rise*k,y+rise*(k+1)+.02f,t*(k%2?1.08f:.94f),1.25f);
    s.ridge=y+rise*k;
    }
}
// What the craftsman has thought of for each room, each thing where people would have it.
void Play::Fit(const World::Furnishing& f){
    using namespace World;
    auto& s=days.sheet;auto& job=s.work;
    const Mason m{job,{},s.key+3u};
    const auto at=[](int x,int z){return size_t(x+SheetX*z);};
    // Along the wall, out from it, in half metres; where it goes; whether one walks round it.
    enum Where { AtWall, InMiddle, AtTable, Below, Above, OnWall };
    static constexpr struct { int w,d; Where where; bool corner; } forms[Things]={{2,4,AtWall,true},{3,2,InMiddle,false},{1,1,AtTable,false},{3,1,AtTable,false},{2,1,AtWall,true},{3,1,AtWall,false},{4,2,AtWall,false},{3,2,AtWall,false},{2,2,AtWall,true},{2,1,AtWall,true},
        {6,4,AtWall,false},{5,3,Below,false},{1,1,Above,false},{1,1,AtWall,true},{2,1,OnWall,false},{2,2,InMiddle,false},{3,1,AtWall,false},{4,2,AtWall,false},{2,2,AtWall,true},{1,1,AtWall,true}};
    std::vector<char> floors[2];
    for(int k=0;k<2;++k){
        auto& busy=floors[k];busy.assign(s.cell.size(),1);
        for(size_t i=0;i<busy.size();++i)if(s.cell[i]==Floor_||(k&&s.cell[i]!=Blank_&&false))busy[i]=0;
        const auto& st=s.stairs;
        if(st.nx)for(int z=st.z-(k?0:0);z<st.z+st.nz;++z)for(int x=st.x-2;x<st.x+st.nx+1;++x)if(x>0&&z>0&&x<SheetX&&z<SheetZ)busy[at(x,z)]=1;
        // Two steps into the room behind every door stay free.
        if(!k)for(int z=2;z<SheetZ-2;++z)for(int x=2;x<SheetX-2;++x)if(s.cell[at(x,z)]==Door_)for(int b=-2;b<=2;++b)for(int a=-2;a<=2;++a)if(std::abs(a)+std::abs(b)<3)busy[at(x+a,z+b)]=1;
    }
    struct Put_ { U thing,room;int x,z,nx,nz,face; };
    std::vector<Put_> put;
    size_t biggest=0;
    U salt=0;
    for(const auto& item:f.items)for(U copy=0;copy<std::min(item.many,6u);++copy){
        const bool up=item.room>=s.spaces.size();
        if(up&&s.plan.storeys<2)continue;
        const U room=up?U(biggest):item.room;
        auto& busy=floors[up];
        const auto& q=s.spaces[room];const auto& form=forms[item.thing];
        const float cx=.5f*(q.x0+q.x1)/SheetCell,cz=.5f*(q.z0+q.z1)/SheetCell;
        const auto isWall=[&](int x,int z){return s.cell[at(x,z)]==Wall_||(up&&s.cell[at(x,z)]==Door_);};
        Where where=form.where;
        if(where==AtTable&&std::none_of(put.begin(),put.end(),[&](const auto& p){return p.room==item.room&&p.thing==World::Table;}))where=AtWall;
        float best=-1e9f;Put_ to{item.thing,item.room,0,0,0,0,0};
        ++salt;
        for(int face=0;face<4;++face){
            const bool flat=face%2==0;const int nx=flat?form.w:form.d,nz=flat?form.d:form.w;
            for(int z=1;z+nz<SheetZ;++z)for(int x=1;x+nx<SheetX;++x){
                bool good=true;
                for(int b=0;b<nz&&good;++b)for(int a=0;a<nx&&good;++a)good=s.room[at(x+a,z+b)]==room&&(where==Below||where==Above||where==OnWall||!busy[at(x+a,z+b)]);
                if(!good)continue;
                float score=.7f*Dice(U(x+61*z)+salt*977u,U(face)+3u);
                const float mx=x+.5f*nx,mz=z+.5f*nz,off=std::hypot(mx-cx,mz-cz);
                if(where==AtWall||where==OnWall){
                    // Its back to a wall, all along.
                    for(int k=0;k<form.w&&good;++k)good=face==0?isWall(x+k,z+nz):face==2?isWall(x+k,z-1):face==1?isWall(x-1,z+k):isWall(x+nx,z+k);
                    if(!good)continue;
                    const int ends=flat?isWall(x-1,z)+isWall(x+nx,z):isWall(x,z-1)+isWall(x,z+nz);
                    score+=form.corner?2.6f*ends:-.22f*(flat?std::abs(mx-cx):std::abs(mz-cz))-1.2f*ends;
                    if(item.thing==World::Altar||item.thing==World::Hearth)score+=face==0?2.4f:0;      // before whoever comes in
                    for(const auto& o:put)if(o.room==item.room){
                        const float r=std::hypot(o.x+.5f*o.nx-mx,o.z+.5f*o.nz-mz);
                        if(o.thing==item.thing)score+=item.thing==World::Bed?.12f*std::min(r,9.f):item.thing==World::Hearth?.3f*std::min(r,12.f):2.4f-.35f*r;
                        if(where==OnWall&&(o.thing==World::Hearth||o.thing==World::Bookshelf||o.thing==World::Cupboard||o.thing==World::Banner)&&r<2.4f)score-=6;
                    }
                }else if(where==InMiddle){
                    if(face>1||(flat!=(q.x1-q.x0>=q.z1-q.z0)))continue;
                    float free_=4;for(const auto& o:put)if(o.room==item.room&&forms[o.thing].where!=Below&&forms[o.thing].where!=Above&&forms[o.thing].where!=OnWall)free_=std::min(free_,std::max(std::abs(o.x+.5f*o.nx-mx)-.5f*(o.nx+nx),std::abs(o.z+.5f*o.nz-mz)-.5f*(o.nz+nz)));
                    int wall=9;for(int k=1;k<4;++k)if(isWall(std::max(0,x-k),z)||isWall(std::min(SheetX-1,x+nx-1+k),z)||isWall(x,std::max(0,z-k))||isWall(x,std::min(SheetZ-1,z+nz-1+k))){wall=k-1;break;}
                    if(free_<1.9f||wall<1)continue;
                    score+=2*std::min(free_,3.f)+1.2f*std::min(wall,3)-.25f*off;
                }else if(where==AtTable){
                    // Beside a table and turned to it.
                    bool at_=false;
                    for(const auto& t:put)if(t.room==item.room&&t.thing==World::Table){
                        const bool along=face==0?z==t.z+t.nz&&x>=t.x&&x+nx<=t.x+t.nx:face==2?z+nz==t.z&&x>=t.x&&x+nx<=t.x+t.nx:face==1?x+nx==t.x&&z>=t.z&&z+nz<=t.z+t.nz:x==t.x+t.nx&&z>=t.z&&z+nz<=t.z+t.nz;
                        at_|=along;
                    }
                    if(!at_)continue;
                }else score-=off;
                if(where==Above)for(const auto& o:put)if(o.thing==World::Lantern&&o.room==item.room)score+=.9f*std::min(8.f,std::hypot(o.x+.5f-mx,o.z+.5f-mz));
                if(score>best){best=score;to={item.thing,item.room,x,z,nx,nz,face};}
            }
        }
        if(best<-1e8f)continue;
        if(where!=Below&&where!=Above&&where!=OnWall)for(int b=0;b<to.nz;++b)for(int a=0;a<to.nx;++a)busy[at(to.x+a,to.z+b)]=1;
        put.push_back(to);
        const float y=s.floor+.05f+(up?Storey:0),roof_=y+Storey-.2f;
        const auto part=[&](float u0,float v0,float u1,float v1,float lo,float hi,const Tone& t){
            const auto map=[&](float u,float v){return to.face==0?std::pair{to.x+u,to.z+to.nz-v}:to.face==2?std::pair{to.x+to.nx-u,to.z+v}:to.face==1?std::pair{to.x+v,to.z+u}:std::pair{to.x+to.nx-v,to.z+to.nz-u};};
            const auto a=map(u0,v0),b=map(u1,v1);
            const Box c=OnGround(std::min(a.first,b.first),std::min(a.second,b.second),std::max(a.first,b.first),std::max(a.second,b.second),y+lo,y+hi);
            m.Solid(c.lo,c.hi,t,4.f);
        };
        const float hue=Dice(s.key*13u+salt,4);
        const Tone cloth=hue<.3f?red:hue<.55f?Tone{{.10f,.19f,.33f}}:hue<.8f?Tone{{.12f,.26f,.13f}}:Tone{{.42f,.30f,.08f}};
        const float w=float(form.w),deep=float(form.d);
        const auto light=[&](float u,float v,float h){
            const auto map=to.face==0?std::pair{to.x+u,to.z+to.nz-v}:to.face==2?std::pair{to.x+to.nx-u,to.z+v}:to.face==1?std::pair{to.x+v,to.z+u}:std::pair{to.x+to.nx-v,to.z+to.nz-u};
            const Box c=OnGround(map.first,map.second,map.first,map.second,y+h,y+h);
            if(!s.lit||item.thing==World::Hearth){s.work.fire=c.lo;s.lit=true;}
        };
        switch(item.thing){
        case World::Bed:part(.1f,.1f,1.9f,3.9f,0,.32f,dark);part(.16f,.16f,1.84f,3.84f,.32f,.52f,pale);part(.12f,1.3f,1.88f,3.88f,.40f,.58f,cloth);part(.4f,.25f,1.6f,.9f,.52f,.66f,pale*1.15f);part(.1f,0,1.9f,.14f,0,.95f,dark);break;
        case World::Table:part(0,.1f,3,1.9f,.70f,.78f,wood*1.2f);for(float a:{.15f,2.65f})for(float b:{.25f,1.55f})part(a,b,a+.2f,b+.2f,0,.70f,dark);part(1.25f,.85f,1.45f,1.05f,.78f,.91f,pale);break;
        case World::Chair:part(.15f,.2f,.85f,.9f,.40f,.47f,wood);part(.15f,.1f,.85f,.24f,.40f,.95f,wood);part(.22f,.3f,.78f,.8f,0,.40f,dark);break;
        case World::Bench:part(.1f,.25f,2.9f,.8f,.40f,.48f,wood*1.1f);part(.3f,.35f,.6f,.7f,0,.40f,dark);part(2.4f,.35f,2.7f,.7f,0,.40f,dark);break;
        case World::Cupboard:part(0,0,2,.95f,0,1.85f,wood*.8f);part(.1f,.95f,.95f,1.02f,.15f,1.7f,wood*1.25f);part(1.05f,.95f,1.9f,1.02f,.15f,1.7f,wood*1.25f);break;
        case World::Bookshelf:part(0,0,3,.2f,0,2.1f,dark);for(float h:{0.f,.52f,1.04f,1.56f,2.06f})part(0,0,3,.8f,h,h+.05f,dark*1.3f);
            for(int r=0;r<4;++r)for(int b=0;b<5;++b){const float c=Dice(salt*7u+U(r*5+b),11);part(.1f+.56f*b,.2f,.1f+.56f*b+.50f,.62f+.1f*c,.05f+.52f*r,.05f+.52f*r+.30f+.12f*c,c<.3f?red:c<.55f?Tone{{.10f,.19f,.33f}}:c<.8f?Tone{{.13f,.24f,.12f}}:pale);}break;
        case World::Hearth:part(0,0,4,1.6f,0,.18f,stone);part(0,0,.8f,1.5f,.18f,1.25f,stone);part(3.2f,0,4,1.5f,.18f,1.25f,stone);part(0,0,4,1.5f,1.25f,1.45f,stone*1.2f);part(.6f,0,3.4f,1.1f,1.45f,roof_-y,stone*.9f);part(1.1f,.3f,2.9f,1.1f,.18f,.42f,ember);light(2,1.8f,.7f);
            part(1.2f,0,2.8f,1.1f,roof_-y,s.ridge+.9f-y,stone*.9f);break;       // and the flue, out of the roof
        case World::Stove:part(0,0,3,1.7f,0,.85f,brick_);part(.4f,.3f,1.3f,1.3f,.85f,1.1f,iron);part(1.8f,.4f,2.6f,1.2f,.85f,1.0f,iron);part(1.f,1.7f,2.f,1.76f,.15f,.5f,ember);light(1.5f,2.1f,.5f);break;
        case World::Barrel:part(.15f,.15f,1.85f,1.85f,0,1.05f,wood*.9f);part(.08f,.08f,1.92f,1.92f,.22f,.30f,iron);part(.08f,.08f,1.92f,1.92f,.74f,.82f,iron);break;
        case World::Chest:part(.05f,.05f,1.95f,.98f,0,.55f,wood);part(.85f,.98f,1.15f,1.04f,.3f,.5f,iron);break;
        case World::Counter:part(0,3,6,3.9f,0,.98f,wood*.85f);part(0,2.8f,6,4,.98f,1.07f,wood*1.3f);for(float u:{.8f,1.4f,4.6f})part(u,3.2f,u+.28f,3.5f,1.07f,1.30f,pale);break;
        case World::Rug:part(0,0,5,3,0,.035f,cloth);part(.3f,.3f,4.7f,2.7f,.03f,.045f,cloth*1.6f);break;
        case World::Lantern:part(.42f,.42f,.58f,.58f,1.95f,roof_-y,iron);part(.2f,.2f,.8f,.8f,1.62f,1.95f,ember);light(.5f,.5f,1.6f);break;
        case World::Plant:part(.2f,.2f,.8f,.8f,0,.38f,brick_);part(.05f,.05f,.95f,.95f,.38f,1.05f,Tone{{.08f,.22f,.09f}});part(.25f,.25f,.75f,.75f,1.05f,1.35f,Tone{{.10f,.27f,.11f}});break;
        case World::Banner:part(.2f,0,1.8f,.10f,1.05f,2.25f,cloth);part(.1f,0,1.9f,.14f,2.25f,2.33f,dark);part(.7f,.10f,1.3f,.13f,1.5f,1.9f,Tone{{.55f,.42f,.12f}});break;
        case World::Anvil:part(.6f,.6f,1.4f,1.4f,0,.55f,dark);part(.3f,.65f,1.8f,1.35f,.55f,.82f,iron);break;
        case World::WeaponRack:part(0,0,3,.2f,0,1.7f,dark);for(int k=0;k<4;++k)part(.3f+.7f*k,.2f,.42f+.7f*k,.32f,.25f,1.45f+.12f*(k%2),iron*1.5f);part(0,.2f,3,.45f,.75f,.83f,wood);break;
        case World::Altar:part(0,.2f,4,1.8f,0,.9f,stone*1.1f);part(-.1f,.1f,4.1f,1.9f,.9f,1.0f,pale);part(.4f,.7f,.7f,1.f,1.f,1.4f,pale*1.3f);part(3.3f,.7f,3.6f,1.f,1.f,1.4f,pale*1.3f);part(1.7f,.3f,2.3f,.7f,1.f,1.9f,Tone{{.55f,.42f,.12f}});light(2,1.2f,1.5f);break;
        case World::Sacks:part(.1f,.1f,1.f,1.1f,0,.6f,pale*.8f);part(1.05f,.2f,1.9f,1.f,0,.55f,pale*.7f);part(.4f,1.1f,1.5f,1.9f,0,.45f,pale*.75f);part(.5f,.4f,1.4f,1.1f,.55f,.95f,pale*.85f);break;
        default:part(.12f,.12f,.88f,.88f,0,.75f,brick_*.8f);part(.2f,.2f,.8f,.8f,.75f,.85f,slate_);break;
        }
        (void)w;(void)deep;
    }
    std::printf("[Sheet] %zu things put into it\n",put.size());
}
// Everybody who has nothing better to do lends a hand; the carpenter leads.
void Play::Muster_(){
    auto& d=days;auto& s=d.sheet;
    const V half=s.work.half,mid=s.work.at;
    U k=0;
    for(U want=0;want<4;++want){
        U best=~0u;float near_=1e9f;
        if(!want&&s.maker<d.people.size()&&d.people[s.maker].Out()&&!d.people[s.maker].physical)best=s.maker;
        else for(const auto& p:d.people){
            if(!p.Out()||p.physical||p.task||p.way>=Days::Person::Flee||p.load<Days::goods||p.who==s.maker)continue;
            const float r=Length(p.foot-mid)+(p.idle?0.f:18.f);
            if(r<near_&&r<90){near_=r;best=p.who;}
        }
        if(best==~0u)continue;
        const float a=want*1.7f+.6f;
        V spot;if(!Reachable(mid+V{(half.x+1.5f)*(std::cos(a)>0?1.f:-1.f),0,(half.z+1.5f)*std::sin(a)},9,spot))continue;
        auto& p=d.people[best];
        Drop(p);p.task=Days::Sheet::Task;p.faces=false;p.indoors=p.aimed=p.marked=false;p.trail.clear();
        if(s.slot[k]==~0u){s.slot[k]=U(d.streets.goal.size());d.streets.goal.push_back(spot);d.streets.steps.push_back(Steps(spot));d.streets.stale.push_back(0);}
        else{d.streets.goal[s.slot[k]]=spot;d.streets.steps[s.slot[k]]=Steps(spot);}
        p.goal=s.slot[k];p.way=Days::Person::Walk;++k;
    }
}
void Play::Dismiss(){
    for(auto& p:days.people)if(p.task==Days::Sheet::Task){p.task=0;p.faces=false;p.next=days.hour;}
    if(days.sheet.stage<Days::Sheet::Raising&&!days.streets.open.empty())Survey(days.sheet.at,34);       // one can walk there again
}
void Play::Tell(std::string line,float left){
    auto& s=days.sheet;
    if(line.empty())return;
    std::printf("[Sheet] %s: %s\n",Called(s.maker,1).c_str(),line.c_str());
    s.said=line;s.told=left>0?left:3.2f+(tongue==1?.05f:.13f)*Letters(line);
}
namespace {
constexpr U drawn[]={0,3,6,8,9,10,11,12,15};        // what a drawing can become in the life of the village
}
// The frame, or the frame again after he wanted something else.
bool Play::Raise_Frame(){
    auto& d=days;auto& s=d.sheet;
    const U g=tongue;
    const V asked=s.at;
    if(!Settle_()){Tell(Tongue(g,"这一带没有够平的空地，换个地方再画吧。","There is no level ground free for it here. Choose another place.","この辺には平らな空き地がない。別の場所にしてくれ。"));d.treasury+=s.paid;s.paid=0;s.stage=Days::Sheet::Closed;Dismiss();return false;}
    s.key=U(d.jobs.size())*97u+U(d.hour)+11u;
    Framework();
    Box b{{1e9f,0,1e9f},{-1e9f,0,-1e9f}};
    for(const auto& p:s.work.parts){b.lo.x=std::min(b.lo.x,p.b.lo.x);b.lo.z=std::min(b.lo.z,p.b.lo.z);b.hi.x=std::max(b.hi.x,p.b.hi.x);b.hi.z=std::max(b.hi.z,p.b.hi.z);}
    s.work.at={(b.lo.x+b.hi.x)*.5f,s.floor,(b.lo.z+b.hi.z)*.5f};s.work.half={(b.hi.x-b.lo.x)*.5f,Storey*s.plan.storeys,(b.hi.z-b.lo.z)*.5f};
    s.work.fire=s.work.at+Up*1.7f;s.lit=false;
    float m3=0;for(const auto& p:s.work.parts)m3+=Bulk(p.b.Span());
    const int cost=20+int(1.6f*m3);
    if(d.treasury+s.paid<cost){Tell(Say(Tongue(g,"这房子得花 %d 块，金库里只有 %lld 块，盖不起来。","This house takes %d coins and there are only %lld in the treasury.","この家を建てるには%d枚かかるが、金庫には%lld枚しかない。"),cost,d.treasury+s.paid));d.treasury+=s.paid;s.paid=0;s.stage=Days::Sheet::Closed;Dismiss();return false;}
    const bool had=s.paid>0;                 // it has stood once already
    d.treasury+=s.paid-cost;s.paid=cost;
    std::string extra;
    if(s.opened&&!had)extra+=Tongue(g,"你没画够门，我给开上了。"," You left out a door; I have made one.","入口が足りなかったので、開けておいた。");
    if(s.shifted>2.5f)extra+=Say(Tongue(g,"那块地占着或者不平，我往旁边挪了 %d 米。"," The ground was taken or uneven there; I have moved it %d metres.","平らな空き地じゃなかったので、%dメートルずらした。"),int(s.shifted+.5f));
    s.opened=0;s.shifted=0;s.at.y=asked.y;
    Tell(s.plan.say+extra);
    s.stage=Days::Sheet::Raising;
    Survey(s.work.at,26);                    // nobody walks through it
    Muster_();
    s.wait=1.4f;s.pace=std::max(40.f,s.work.cells.size()/8.5f);
    std::printf("[Sheet] %s: %u storeys, %zu rooms, %zu cells, %d coins, at %.0f,%.0f\n",s.plan.name.c_str(),s.plan.storeys,s.spaces.size(),s.work.cells.size(),cost,s.work.at.x,s.work.at.z);
    return true;
}
// It stands: from now on it is a house like the others, breaks like them, and wants people.
void Play::Hand_Over(){
    auto& d=days;auto& s=d.sheet;
    const U g=tongue;
    auto j=std::move(s.work);s.work={};
    V stand=j.at;float best=1e9f;
    for(int z=1;z<SheetZ-1;++z)for(int x=1;x<SheetX-1;++x)if(s.cell[size_t(x+SheetX*z)]==Door_)for(const auto [a,b]:{std::pair{x,z-1},{x+1,z},{x,z+1},{x-1,z}})if(s.cell[size_t(a+SheetX*b)]==Blank_){
        const Box q=OnGround(float(a+3*(a-x)),float(b+3*(b-z)),float(a+3*(a-x)+1),float(b+3*(b-z)+1),0,0);const V p=(q.lo+q.hi)*.5f;
        if(z<best){best=float(z);stand=p;}
    }
    V at;j.goal=Goal(Reachable(stand,7,at)?at:stand);
    j.block=drawn[std::min<size_t>(s.plan.kind,std::size(drawn)-1)];j.name=s.plan.name;j.next=j.cells.size();
    j.why=j.name;for(const auto& r:s.plan.rooms)if(!r.use.empty())j.why+=std::string(Tongue(g,"，有",", with ","、"))+r.use;
    j.notice=(s.words.empty()?j.name:s.words)+Tongue(g,"（","(","（")+j.why+Tongue(g,"）",")","）");
    j.smoke={j.fire.x,std::max(s.ridge,s.floor+Storey*s.plan.storeys)+.4f,j.fire.z};
    const V mid=j.at;
    d.jobs.push_back(std::move(j));
    Site(U(d.jobs.size()-1));
    auto& k=d.jobs.back();std::fill(std::begin(k.cost),std::end(k.cost),0.f);k.next=k.cells.size();
    Dismiss();
    Completed(k.post);
    Survey(mid,22);
    s.stage=Days::Sheet::Closed;s.paid=0;
    Tell(Tongue(g,"好了，进去看看吧。","Done. Go in and have a look.","できたぞ。中を見てくれ。"));
    for(auto& p:d.people)if(p.physical){device.LandActor(p.who);p.physical=false;p.way=Days::Person::Stand;}
    if(std::abs(foot.x-mid.x)<d.jobs.back().half.x&&std::abs(foot.z-mid.z)<d.jobs.back().half.z)foot.y=std::max(foot.y,s.floor+.12f);        // he has been walking about in it
    Reckon();d.next=City();
    if(d.mind)d.mind->Rest();
    d.rebuild=true;
}
// True while the keyboard and the pen are his.
bool Play::Parchment(Input& input,float dt){
    using S=Days::Sheet;
    auto& d=days;auto& s=d.sheet;auto& v=hud.sheet;auto& panel=hud.chat;
    const U g=tongue;
    v={};
    if(!d.lord||!hud.mortal||hud.transforming||d.people.empty()){if(s.stage==S::Drawing)s.stage=S::Closed;s.typing=false;return false;}
    s.told=std::max(0.f,s.told-dt);s.note=std::max(0.f,s.note-dt);
    const auto keep=[&]{const bool f=input.focus;input={};input.focus=f;};
    if(s.stage==S::Closed&&input.plan&&!d.chat.open&&!d.pinning&&!d.leaving&&!input.night){
        const V ahead{std::sin(yaw),0,std::cos(yaw)};
        s.at=focus.Found()?focus.point:foot+ahead*16;
        const float r=Length(Flat(s.at-foot));
        if(r<13||r>70)s.at=foot+ahead*(r<13?13.f:40.f);
        s.quarter=U(((int(std::lround(yaw/1.5707963f))%4)+4)%4);
        s.stage=S::Drawing;s.ink.clear();s.words.clear();s.down=false;s.paid=0;speed={};Fathom();
        s.maker=d.people.size()>1&&d.people[1].Out()?1u:0u;
        if(!d.people[s.maker].Out()){float near_=1e9f;for(const auto& p:d.people)if(p.Out()&&Length(p.foot-foot)<near_){near_=Length(p.foot-foot);s.maker=p.who;}}
        std::printf("[Sheet] unrolled at %.0f,%.0f\n",s.at.x,s.at.z);
        keep();
    }
    if(s.stage==S::Drawing){
        const bool blank=s.words.empty();
        const U key=Write(s.words,input.typed,g==1?160u:80u);
        if(blank&&input.typed.find('\b')!=std::string::npos&&!s.ink.empty()){s.ink.pop_back();Fathom();}
        const float x=input.penX*SheetW,z=(1-input.penY)*SheetD;
        const bool on=input.penX>0&&input.penX<1&&input.penY>0&&input.penY<1;
        if(input.pen&&on){
            if(!s.down&&s.ink.size()<48){s.ink.push_back({});s.down=true;}
            if(s.down&&(s.ink.back().empty()||Far(s.ink.back().back(),{x,z})>.12f)&&s.ink.back().size()<900)s.ink.back().push_back({x,z});
        }else if(s.down){
            s.down=false;
            if(s.ink.back().size()<3)s.ink.pop_back();
            Fathom();
        }
        if(input.rub&&on){
            size_t which=s.ink.size();float near_=1.1f;
            for(size_t k=0;k<s.ink.size();++k)for(const auto& p:s.ink[k])if(Far(p,{x,z})<near_){near_=Far(p,{x,z});which=k;}
            if(which<s.ink.size()){s.ink.erase(s.ink.begin()+which);s.down=false;Fathom();}
        }
        if(key==2){s.stage=S::Closed;std::printf("[Sheet] rolled up\n");d.treasury+=s.paid;s.paid=0;s.work={};Dismiss();keep();return false;}
        if(key==1&&!s.down){
            Fathom();
            if(s.spaces.empty())s.note=3.5f;
            else{
                Gauge();s.words=Trim(s.words);s.plan.say.clear();
                std::printf("[Sheet] %zu strokes, %zu rooms: %s\n",s.ink.size(),s.spaces.size(),s.words.c_str());
                for(const auto& r:s.plan.rooms)std::printf("[Sheet]   %s: %s\n",r.mark.c_str(),r.measure.c_str());
                Tell(Tongue(g,"收到！我看看……","Got it! Let me see...","承知！ どれどれ……"),30);
                s.stage=S::Reading;s.sent=false;s.since=0;keep();return false;
            }
        }
        v.open=true;v.time=clock;
        for(const auto& k:s.ink){v.ink.push_back({});for(const auto& p:k)v.ink.back().push_back({p.x/SheetW,1-p.z/SheetD});}
        const auto wash=[&](std::uint8_t what,U room){
            std::vector<char> m(s.cell.size());for(size_t i=0;i<m.size();++i)m[i]=s.cell[i]==what&&(what==Door_||s.room[i]==room);
            for(const auto& p:Patches(m))v.wash.push_back({float(p.x0)/SheetX,1-float(p.z1)/SheetZ,float(p.x1)/SheetX,1-float(p.z0)/SheetZ,room,what==Door_});
        };
        if(!s.down){
            for(U r=0;r<s.spaces.size();++r){
                wash(Floor_,r);const auto& q=s.spaces[r];
                // Where there is most room for it: not in the crook of a wall.
                int lx=0,lz=0;float best=-1;
                const auto in=[&](int x,int z){return x>0&&z>0&&x<SheetX&&z<SheetZ&&s.cell[size_t(x+SheetX*z)]==Floor_&&s.room[size_t(x+SheetX*z)]==r;};
                for(int z=1;z<SheetZ;++z)for(int x=1;x<SheetX;++x)if(in(x,z)){
                    int side=0,up=0;while(side<9&&in(x-side-1,z)&&in(x+side+1,z))++side;while(up<5&&in(x,z-up-1)&&in(x,z+up+1))++up;
                    const float score=side+.8f*up-.06f*std::hypot(x+.5f-(q.x0+q.x1),z+.5f-(q.z0+q.z1));
                    if(score>best){best=score;lx=x;lz=z;}
                }
                v.labels.push_back({(lx+.5f)/SheetX,1-(lz+.5f)/SheetZ,Say(Tongue(g,"%.0f 平方米","%.0f m²","%.0f㎡"),q.area)});
            }
            wash(Door_,0);
        }
        if(s.note>0)v.note=Tongue(g,"墙没围上，看不出哪儿是屋子","The walls do not close: which part is the house?","壁がつながっていないので、部屋の形が分からない");
        panel={};panel.open=true;panel.draft=s.words;panel.composing=input.composing;panel.time=clock;
        panel.hint=Tongue(g,"这是什么房子？随便写，比如：两层的酒馆，楼上住人","What is it? Write anything: a tavern of two storeys, with beds upstairs","どんな建物？　例：二階建ての酒場。上には泊まれる部屋")  ;
        panel.footer=Tongue(g,"按住左键画墙，留个口子就是门      右键擦掉一笔      Enter  交给工匠      Esc  不画了","Hold the left button to draw walls, a gap is a door      Right: rub out a stroke      Enter  hand it over      Esc  leave","左クリック  壁を描く（すき間は入口になる）      右クリック  1本消す      Enter  大工に渡す      Esc  やめる");
        keep();
        return true;
    }
    const auto wake=[&]{return !Dumb()&&d.mind->Now()==LocalMind::State::Ready&&!d.asking&&!d.chat.open;};
    std::vector<std::string> kinds;for(const U b:drawn)kinds.push_back(b==15?std::string(Tongue(g,"别的屋子","some other house","ほかの建物")):blocks[b][0][g]);
    std::vector<std::string> what;for(const U b:drawn)what.push_back(b==15?std::string(Tongue(g,"上面都不像","none of these","どれでもない")):blocks[b][1][g]);
    const char* shape_=Tongue(g,"架子搭好了。构造跟你想的一样不一样？","The frame stands. Is it what you had in mind?","骨組みができた。思ったとおりになってるか？");
    const char* trim_=Tongue(g,"里头要不要添点东西，添些什么？","Shall I put something into it, and what?","中には何を置く？ 欲しい物を言ってくれ。");
    const auto put=[&]{s.work.part+=dt*s.pace;while(s.work.part>=1&&s.work.next<s.work.cells.size()){s.work.part-=1;++s.work.next;}const bool all=s.work.next>=s.work.cells.size();if(all)s.work.part=0;return all;};
    if(s.stage==S::Hearing&&s.question)put();
    switch(s.stage){
    case S::Reading:
    case S::Hearing:{
        s.since+=dt;
        if(!s.sent){
            if(Dumb()||s.since>60){s.got.clear();s.sent=true;}
            else if(wake()){
                auto ask=s.stage==S::Reading?World::Sketch(g,s.plan,kinds,what,s.words):s.question?World::Furnish(g,s.plan,s.answer):World::Reply(g,s.plan,shape_,s.answer);
                ask.seed=d.chronicle.next*19u+7u;
                if(GetEnvironmentFlag(L"DX12_CROWN_DAYS_TRACE",false))std::printf("[Sheet] asked:\n%s\n",ask.user.c_str());
                d.question=d.mind->Submit(std::move(ask));
                if(d.question){d.asking=8;d.asked_=0;s.sent=true;s.back=false;}
                break;
            }else break;
            s.back=true;
        }
        if(!s.back){if(s.since>90){s.back=true;s.got.clear();}else break;}
        s.back=false;
        if(s.stage==S::Reading){
            auto& p=s.plan;
            p.kind=0;p.storeys=1;p.wall=World::Timber;p.roof=World::Thatched;p.windows=1;p.name.clear();p.towers.clear();
            if(!World::Read(s.got,g,kinds,p)){
                // By the words that he can find in it.
                for(size_t k=0;k<kinds.size();++k)if(Has(s.words,kinds[k].c_str()))p.kind=unsigned(k);
                p.name=kinds[p.kind];p.say=Tongue(g,"我照图盖。","I build it as it is drawn.","図のとおりに建てるぞ。");
                if(Has(s.words,"两层")||Has(s.words,"二层")||Has(s.words,"two")||Has(s.words,"二階"))p.storeys=2;
                if(Has(s.words,"三层")||Has(s.words,"three")||Has(s.words,"三階"))p.storeys=3;
            }
            for(size_t k=0;k+1<kinds.size();++k)if(Has(s.words,kinds[k].c_str()))p.kind=unsigned(k);        // he has called it by its name
            if(g==2&&LocalMind::Installed().remote.empty())p.say=World::Told(p,p.kind+1<kinds.size()?p.kind?kinds[p.kind]:std::string("家"):std::string(),s.words);
            Upstairs();
            Raise_Frame();
        }else if(!s.question){
            World::Answer a;
            if(!World::Read(s.got,g,a)){a={};a.fine=!Has(s.answer,"不")&&!Has(s.answer,"no")&&!Has(s.answer,"違");}
            auto& p=s.plan;
            if(g==2&&LocalMind::Installed().remote.empty())a.say=World::Told(a,p);
            if(a.off){Tell(a.say);d.treasury+=s.paid;s.paid=0;s.work={};s.stage=S::Closed;Dismiss();break;}
            if(a.again){Tell(a.say);s.stage=S::Drawing;s.down=false;s.work={};Dismiss();break;}
            bool other=false;
            const auto set=[&](unsigned& x,int to){if(to>=0&&unsigned(to)!=x){x=unsigned(to);other=true;}};
            if(a.storeys>0&&a.tower<0)set(p.storeys,a.storeys);       // a tower is not a storey more everywhere
            set(p.wall,a.wall);set(p.windows,a.windows);
            if(a.tower>=0&&U(a.tower)<s.spaces.size()&&std::find(p.towers.begin(),p.towers.end(),U(a.tower))==p.towers.end()){p.towers.push_back(U(a.tower));other=true;}
            const bool frame_=other;set(p.roof,a.roof);             // the roof is not on yet: that alone needs nothing torn down
            bool again=frame_;
            float k=1;
            if(a.size&&a.tower<0){
                // As much larger as the sheet has room for; where it has none the house goes up instead.
                float x0=99,z0=99,x1=0,z1=0;
                for(const auto& one:s.ink)for(const auto& q:one){x0=std::min(x0,q.x);x1=std::max(x1,q.x);z0=std::min(z0,q.z);z1=std::max(z1,q.z);}
                k=a.size>0?std::min({1.28f,(SheetW-2.4f)/std::max(x1-x0,1.f),(SheetD-2.4f)/std::max(z1-z0,1.f)}):.78f;
                if(a.size>0&&k<1.06f){k=1;if(p.storeys<3){++p.storeys;again=true;}}
                else for(auto& one:s.ink)for(auto& q:one)q={.5f*SheetW+(q.x-.5f*(x0+x1))*k,.5f*SheetD+(q.z-.5f*(z0+z1))*k};
            }
            if(k!=1){
                const auto had=p.rooms;Fathom();Gauge();for(size_t i=0;i<p.rooms.size()&&i<had.size();++i)p.rooms[i].use=had[i].use;
                again=true;
            }
            if(a.door>=0&&Pierce({},false,a.door)){const auto had=p.rooms;Gauge();for(size_t i=0;i<p.rooms.size()&&i<had.size();++i)p.rooms[i].use=had[i].use;again=true;}
            if(p.storeys>1&&p.rooms.size()==s.spaces.size())p.upstairs=Tongue(g,"住人的房间","rooms to sleep in","寝室");
            Upstairs();
            p.say=a.say;
            std::printf("[Sheet] answer: %s%s\n",a.fine?"good":"other",again?", the frame again":other?", another roof":"");
            if(again){Raise_Frame();break;}
            Tell(a.say);s.question=1;s.stage=S::Waiting;s.wait=std::max(2.2f,.7f*s.told);
        }else{
            World::Furnishing f;
            const bool read=World::Read(s.got,g,s.plan,f);
            for(const char* no:{"不要","不用","不必","空着","算了","别放","nothing","empty","いらない","要らない"})if(Has(s.answer,no)&&Letters(s.answer)<(g==1?40u:12u))f.wanted=false;
            s.frame=s.work.next;
            if(f.wanted){
                if(!read){f.items.clear();for(U r=0;r<s.plan.rooms.size();++r)for(const U t:{U(World::Table),U(World::Chair),U(World::Chair),U(World::Lantern),U(World::Cupboard)})f.items.push_back({r,t,1});}
                // One hearth warms a room; and nobody eats standing.
                for(auto& i:f.items)if(i.thing==World::Hearth||i.thing==World::Stove||i.thing==World::Altar||i.thing==World::Counter||i.thing==World::Rug||i.thing==World::Anvil)i.many=1;
                std::stable_sort(f.items.begin(),f.items.end(),[](const auto& a,const auto& b){const auto big=[](U t){return t==World::Hearth||t==World::Altar||t==World::Counter||t==World::Stove?0:t==World::Bed?1:t==World::Table?2:t==World::Chair||t==World::Bench?3:4;};return big(a.thing)<big(b.thing);});
                for(U r=0;r<s.plan.rooms.size();++r){
                    U tables=0,seats=0,lights=0;for(const auto& i:f.items)if(i.room==r){tables+=i.thing==World::Table?i.many:0;seats+=i.thing==World::Chair?i.many:i.thing==World::Bench?2*i.many:0;lights+=i.thing==World::Lantern||i.thing==World::Hearth;}
                    if(tables&&seats<2*tables)f.items.push_back({r,U(World::Chair),std::min(6u,2*tables-seats)});
                    if(!lights&&s.plan.rooms[r].area>9)f.items.push_back({r,U(World::Lantern),1});
                }
                Fit(f);
            }
            if(g==2&&LocalMind::Installed().remote.empty())f.say=World::Told(f,s.answer);
            Tell(f.say);
            s.stage=S::Trimming;s.wait=.4f;s.pace=std::max(30.f,(s.work.cells.size()-s.frame)/6.f);
        }
        break;
    }
    case S::Raising:
    case S::Trimming:
        if((s.wait-=dt)>0)break;
        if(!put())break;
        if(s.stage==S::Trimming){Hand_Over();break;}
        s.question=0;s.stage=S::Waiting;s.wait=std::max(.8f,.5f*s.told);
        break;
    case S::Waiting:{
        const bool near_=Length(Flat(foot-s.work.at))<48;
        if(s.wait>0){if((s.wait-=dt)>0)break;Tell(s.question?trim_:shape_,14);}
        if(!s.typing){
            if(near_&&input.talk&&!d.chat.open){s.typing=true;s.draft.clear();speed={};keep();}
            else{v.answer=near_;if(s.told<=0)s.said=s.question?trim_:shape_;s.told=std::max(s.told,.1f);}
        }
        if(s.typing){
            const U key=Write(s.draft,input.typed,g==1?160u:80u);
            if(key==2)s.typing=false;
            else if(key==1&&!Trim(s.draft).empty()){
                if(s.question){s.frame=s.work.cells.size();Cover();s.pace=std::max(30.f,(s.work.cells.size()-s.frame)/8.f);}
                s.answer=Trim(s.draft);s.typing=false;s.stage=S::Hearing;s.sent=false;s.since=0;
                std::printf("[Sheet] the lord: %s\n",s.answer.c_str());
                Tell(Tongue(g,"嗯……","Hm...","ふむ……"),30);
            }else{
                panel={};panel.open=true;panel.draft=s.draft;panel.composing=input.composing;panel.time=clock;panel.name=Called(s.maker,g);
                const V to=s.work.at-foot;
                yaw+=std::remainder(std::atan2(to.x,to.z)-yaw,6.2831853f)*Blend(dt,2.5f);
                s.told=std::max(s.told,.1f);v.maker=Called(s.maker,g);v.say=s.said;
                keep();return true;
            }
            keep();
        }
        break;
    }
    default:break;
    }
    for(auto& p:d.people)if(p.task==S::Task&&p.way==Days::Person::Stand){p.faces=true;p.toward=s.work.at;}
    if(s.told>0&&s.stage!=S::Drawing){v.maker=Called(s.maker,g);v.say=s.said;}
    return false;
}
// The floor above is one room more, as far as anybody lives there.
void Play::Upstairs(){
    auto& p=days.sheet.plan;const size_t rooms=days.sheet.spaces.size();
    if(p.rooms.size()>rooms)p.rooms.resize(rooms);
    if(p.storeys<2)return;
    World::Drawing::Room up;up.mark=std::string(1,char('A'+rooms));up.measure=Tongue(tongue,"楼上","upstairs","二階");up.use=p.upstairs;up.area=days.sheet.spaces.front().area;
    p.rooms.push_back(up);
}
