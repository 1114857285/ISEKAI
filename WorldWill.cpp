#include "WorldWill.h"
#include <initializer_list>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace World {
namespace {
const char* In(unsigned g,const char* zh,const char* en,const char* ja){return g==1?en:g==2?ja:zh;}
constexpr const char* dos[Dos][3]={{"去看","look at","見に行く"},{"传话","pass on","伝える"},{"找领主","go to the lord","領主に会う"},{"干活","work at","働く"},{"守着","guard","見張る"},{"躲在家","hide at","隠れる"}};
constexpr const char* dosWhat[Dos][3]={{"走到一个地方看个明白","go there and see","行って確かめる"},{"把这件事说给还不知道的人听","tell those who do not know yet","まだ知らない人に話す"},{"当面跟领主说话","speak to the lord face to face","領主と直接話す"},{"到一个地方动手干活","do work with one's hands there","そこで手を動かして働く"},{"在一个地方站岗","stand watch there","そこで見張りをする"},{"关门不出来","stay in behind a shut door","戸を閉めて出てこない"}};
constexpr const char* lives[Lives][3]={{"照常","as usual","いつも通り"},{"关门","shut in","戸締まり"},{"守备","on guard","守り"},{"聚集","gather","集まる"},{"出工","at the work","働きに出る"},{"庆祝","feast","祝う"}};
constexpr const char* moods[Moods][3]={{"无所谓","unmoved","気にしない"},{"好笑","amused","おかしい"},{"高兴","glad","うれしい"},{"感激","thankful","ありがたい"},{"好奇","curious","気になる"},{"担心","worried","心配"},{"害怕","afraid","こわい"},{"生气","angry","怒り"}};
constexpr const char* kinds[Kinds][3]={{"玩笑","joke","冗談"},{"闲话","small talk","雑談"},{"问题","question","質問"},{"消息","news","知らせ"},{"危险","danger","危険"},{"命令","order","命令"},{"请求","request","頼み"},{"许诺","promise","約束"},{"发钱","gift","支給"},{"收钱","tax","税"},{"放假","holiday","休み"},{"事情","event","出来事"}};
std::string Hours(double h,unsigned g){
    const int n=std::max(0,int(std::lround(h)));
    if(n<1)return In(g,"刚才","just now","たった今");
    if(n<36)return std::to_string(n)+In(g,"小时前"," hours ago","時間前");
    return std::to_string((n+12)/24)+In(g,"天前"," days ago","日前");
}
std::string Quoted(const std::string& s){
    std::string q="\"";
    for(char c:s)if(c!='"'&&c!='\\'&&static_cast<unsigned char>(c)>=32)q+=c;
    return q+"\"";
}
std::string One(const char* const list[][3],unsigned n,unsigned g,unsigned from=0){
    std::string s;
    for(unsigned i=from;i<n;++i)s+=(s.empty()?"":" | ")+Quoted(list[i][g]);
    return s;
}
unsigned Which(const char* const list[][3],unsigned n,unsigned g,const std::string& v){for(unsigned i=0;i<n;++i)if(v==list[i][g])return i;return 0;}
// A sentence begins with a word, and has nobody's name before it.
std::string Text(unsigned g,unsigned zh,unsigned en){
    return g==1?"[A-Z] [^\"\\\\\\x00-\\x1F{}<>|]{2,"+std::to_string(en)+"}":
        "[^\"\\\\\\x00-\\x40\\x5B-\\x60{}<>|a-zA-Z，。、；：！？…—“”‘’（）《》] [^\"\\\\\\x00-\\x1F{}<>|a-zA-Z0-9“”‘’：:]{2,"+std::to_string(zh)+"}";
}
// What is to be thought through before the answer, a line each. A small model left to think
// as it likes does no better for it than without; with the points before it, it does.
std::string Points(std::initializer_list<const char*> points,unsigned g){
    std::string root="root ::=";
    for(const char* p:points)root+=" \""+std::string(p)+"\" line";
    return root+"\nline ::= [^\\n<>{}"+(g==1?"":"a-zA-Z\\u3400-\\u4DBF")+"]{4,"+(g==1?"150":"60")+"} \"\\n\"\n";
}
std::string Value(const std::string& t,size_t from,size_t to,const char* key){
    const std::string k=std::string("\"")+key+"\":";
    size_t a=t.find(k,from);
    if(a==std::string::npos||a>=to)return {};
    a+=k.size();
    if(a<t.size()&&t[a]=='"'){const size_t b=t.find('"',a+1);return b==std::string::npos?std::string{}:t.substr(a+1,b-a-1);}
    size_t b=a;
    while(b<t.size()&&t[b]!=','&&t[b]!='}')++b;
    return t.substr(a,b-a);
}
}
Event& Chronicle::Note(Event e,float reach,float hours){
    e.last=std::max(e.last,e.hour);
    for(auto& o:all){
        if(o.told||o.kind!=e.kind||o.player!=e.player||e.hour-o.last>hours)continue;
        const float x=o.at[0]-e.at[0],z=o.at[2]-e.at[2];
        if(x*x+z*z>reach*reach)continue;
        o.last=e.last;++o.count;o.weight=std::min(10.f,o.weight+.35f*e.weight);
        if(e.weight>=o.weight||o.what.size()<e.what.size())o.what=e.what;
        return o;
    }
    e.id=next++;
    if(all.size()>=64)all.erase(all.begin());
    all.push_back(std::move(e));
    return all.back();
}
float Chronicle::Fresh() const {
    float w=0;
    for(const auto& e:all)if(!e.told)w+=e.weight;
    return w;
}
const char* Name(Do v,unsigned g){return dos[v][g];}
const char* Name(Life v,unsigned g){return lives[v][g];}
const char* Name(Mood v,unsigned g){return moods[v][g];}
const char* Name(Kind v,unsigned g){return kinds[v][g];}
namespace {
// The lines of a reading, in the order in which they are settled.
constexpr unsigned Lines=7;
constexpr const char* asks[Lines][3]={{"说的是：","It says: ","内容："},{"算数吗：","Meant: ","本気："},{"牵涉谁：","Who: ","誰に："},{"钱：","Coins: ","お金："},{"几块：","How many: ","いくつ："},{"多久：","How often: ","頻度："},{"盖：","Build: ","建てる："}};
constexpr const char* sure[2][3]={{"不算","no","いいえ"},{"算","yes","はい"}};
constexpr const char* whom[2][3]={{"全村","everybody","全員"},{"个别人","somebody","特定の人"}};
constexpr const char* coins[4][3]={{"不动","none","なし"},{"他们拿钱","they get","受け取る"},{"他们交钱","they pay","払う"},{"停收停发","ends","やめる"}};
constexpr const char* often[2][3]={{"一次","once","一度"},{"每天","daily","毎日"}};
constexpr const char* lasts[2][3]={{"不要","no","違う"},{"要","yes","ずっと"}};
constexpr const char* built[2][3]={{"不要","no","いいえ"},{"要","yes","はい"}};
}
LocalMind::Ask Listen(unsigned g,const std::string& notice){
    LocalMind::Ask ask;
    ask.system=In(g,
        "你替村里人读领主贴的告示，免得大家会错意。只看原文写了什么，不猜没写的。一行一行写：\n"
        "说的是：用自己的话说一遍，谁对谁，要怎么样。\n"
        "算数吗：领主定下来的事、想要的事，算。闲聊、打听、还没拿定主意、问大家意见、做梦、别人家的事、已经过去的事，不算。\n"
        "牵涉谁：说的是村里每一个人，或者没点明是谁，写 全村。只说到某一个人、做了某件事的人，写 个别人。\n"
        "钱：从领主那里得到钱，写 他们拿钱。要交钱、交税、出钱、挨罚，写 他们交钱。说以后不收了、不用交了、不发了，写 停收停发。领主自己的买卖、没提钱，写 不动。\n"
        "几块：从原文的数字里挑，没有就是 0。\n多久：每天、一天多少，写 每天，否则 一次。\n"
        "盖：领主想要这里多出什么建筑、想有个地方做什么、想让这里变成另一种地方，写 要。没提到、不许盖、梦见、随口说说，写 不要。\n\n"
        "告示原文：“谁捡到我的帽子，给他六块”\n说的是：谁把帽子捡回来，领主给那个人六块。\n算数吗：算\n牵涉谁：个别人\n钱：他们拿钱\n几块：6\n多久：一次\n盖：不要\n\n"
        "告示原文：“往后的过桥钱都免了”\n说的是：以后过桥不用再交钱。\n算数吗：算\n牵涉谁：全村\n钱：停收停发\n几块：0\n多久：一次\n盖：不要\n\n"
        "告示原文：“真想有个地方给孩子们洗澡”\n说的是：领主想要一个能洗澡的地方。\n算数吗：算\n牵涉谁：全村\n钱：不动\n几块：0\n多久：一次\n盖：要\n\n"
        "告示原文：“上个月河对岸每人发了七块”\n说的是：河对岸的人上个月拿到过钱，跟这里没关系。\n算数吗：不算\n牵涉谁：个别人\n钱：不动\n几块：0\n多久：一次\n盖：不要\n",
        "You read the lord's notices for the people of a village, so that nobody gets them wrong. Go by the words alone; do not guess what is not there. Line by line:\n"
        "It says: in your own words, who to whom, and what is wanted.\n"
        "Meant: yes for what the lord settles or wants. No for small talk, a question, something still undecided, asking what they think, a dream, other places, what is past.\n"
        "Who: everybody, if it is about each person of the village or names nobody. Somebody, if it is about one person, or whoever does a certain thing.\n"
        "Coins: they get, from the lord. They pay, if they have to give coins, a tax, a share or a fine. Ends, if coins are no longer to be paid or given. None, for the lord's own dealings or no coins at all.\n"
        "How many: choose among the numbers in the notice, 0 if none.\nHow often: daily if it is so much a day, else once.\n"
        "Build: yes if the lord wants some building, a place to do something in, or the place to become another kind of place. No if it is not mentioned, forbidden, dreamt or just said.\n\n"
        "The notice: \"Whoever finds my hat gets six coins\"\nIt says: The lord will give six coins to the one who brings the hat back.\nMeant: yes\nWho: somebody\nCoins: they get\nHow many: 6\nHow often: once\nBuild: no\n\n"
        "The notice: \"The bridge toll is no more\"\nIt says: From now on nobody has to pay for the bridge.\nMeant: yes\nWho: everybody\nCoins: ends\nHow many: 0\nHow often: once\nBuild: no\n\n"
        "The notice: \"I wish the children had a place to bathe\"\nIt says: The lord wants a place where one can bathe.\nMeant: yes\nWho: everybody\nCoins: none\nHow many: 0\nHow often: once\nBuild: yes\n\n"
        "The notice: \"Across the river everybody got seven coins last month\"\nIt says: Other people got coins once; it is no matter of ours.\nMeant: no\nWho: somebody\nCoins: none\nHow many: 0\nHow often: once\nBuild: no\n",
        "領主の掲示を村人に代わって読み、誰も取り違えないようにする。書かれた言葉だけで判断し、書いていないことは推測しない。一行ずつ書く：\n"
        "内容：自分の言葉で言い直す。誰が誰に、どうしてほしいか。\n"
        "本気：領主が決めたこと、望んでいることなら はい。世間話、質問、まだ迷っていること、意見を聞く、夢、よその話、過ぎたことなら いいえ。\n"
        "誰に：村の一人一人のこと、または誰とも書いていなければ 全員。誰か一人、あることをした人だけの話なら 特定の人。\n"
        "お金：領主からお金をもらうなら 受け取る。お金や税、会費、罰金を出すなら 払う。もう集めない・払わなくてよい・配らないなら やめる。領主自身の商い、お金の話がないなら なし。\n"
        "いくつ：書かれた数字から選ぶ。なければ 0。\n頻度：毎日、一日いくらなら 毎日、それ以外は 一度。\n"
        "建てる：領主が建物や何かをする場所を望む、土地を別の姿にしたいなら はい。触れていない、禁止、夢、ただの話なら いいえ。\n\n"
        "掲示の原文：「帽子を拾ってくれた人に六枚あげる」\n内容：帽子を持ってきた人に領主が六枚渡す。\n本気：はい\n誰に：特定の人\nお金：受け取る\nいくつ：6\n頻度：一度\n建てる：いいえ\n\n"
        "掲示の原文：「橋の通行料はもういらない」\n内容：これからは橋を渡るのにお金を払わなくてよい。\n本気：はい\n誰に：全員\nお金：やめる\nいくつ：0\n頻度：一度\n建てる：いいえ\n\n"
        "掲示の原文：「子どもたちが水浴びできる場所がほしいな」\n内容：領主は水浴びの場所を望んでいる。\n本気：はい\n誰に：全員\nお金：なし\nいくつ：0\n頻度：一度\n建てる：はい\n\n"
        "掲示の原文：「川向こうでは先月みんなに七枚配ったそうだ」\n内容：よその人が前にお金をもらった話で、ここには関係ない。\n本気：いいえ\n誰に：特定の人\nお金：なし\nいくつ：0\n頻度：一度\n建てる：いいえ\n");
    ask.user=std::string(In(g,"告示原文：“","The notice: \"","掲示の原文：「"))+notice+In(g,"”","\"","」");
    std::string numbers="\"0\"";
    for(const auto n:Numbers(notice))if(n>0&&n<=1000000000)numbers+=" | \""+std::to_string(n)+"\"";
    const auto line=[&](unsigned k){return "\""+std::string(k?"\\n":"")+asks[k][g]+"\"";};
    const auto two=[&](const char* const (&v)[2][3]){return " ("+Quoted(v[1][g])+" | "+Quoted(v[0][g])+") ";};
    ask.grammar="root ::= "+line(0)+" [^\\n<>]{4,"+(g==1?"140":"60")+"} "+line(1)+two(sure)+line(2)+two(whom)+line(3)+" (coin | \""+coins[0][g]+"\\n"+asks[4][g]+"0\\n"+asks[5][g]+often[0][g]+"\") "+line(6)+two(built)+"\n"
        "coin ::= ("+Quoted(coins[1][g])+" | "+Quoted(coins[2][g])+" | "+Quoted(coins[3][g])+") "+line(4)+" ("+numbers+") "+line(5)+two(often)+"\n";
    ask.maxTokens=150;ask.temperature=0;
    return ask;
}
bool Read(const std::string& t,unsigned g,Reading& r){
    r={};
    std::string v[Lines];
    for(unsigned k=0;k<Lines;++k){
        const std::string key=asks[k][g];
        const size_t a=t.find(key);
        if(a==std::string::npos)return false;
        v[k]=t.substr(a+key.size(),std::min(t.find('\n',a),t.size())-a-key.size());
        while(!v[k].empty()&&(v[k].back()=='\r'||v[k].back()==' '))v[k].pop_back();
    }
    r.says=v[0];r.meant=v[1]==sure[1][g];r.all=v[2]==whom[0][g];
    r.stop=r.meant&&v[3]==coins[3][g];
    if(r.meant&&(v[3]==coins[1][g]||v[3]==coins[2][g]))r.each=std::atoi(v[4].c_str())*(v[3]==coins[2][g]?-1:1);
    r.daily=r.each&&v[5]==often[1][g];
    r.build=r.meant&&v[6]==built[1][g];
    return true;
}
LocalMind::Ask Ponder(const Scene& s){
    const unsigned g=s.language;
    LocalMind::Ask ask;
    ask.system=In(g,
        "你是这块地方的意志。这里发生的每一件事你都看得见。你替住在这里的人想：他们心里怎么想，接下来几天怎么过，派谁去做什么。\n\n"
        "一、怎么想\n什么事都可能发生，领主什么都可以写。大家为自己打算：拿到好处会高兴，被拿走东西会抱怨，害怕会躲，不信就当没看见，也可以不照办。日子过得闷，大家也爱打听、爱凑热闹：有喜事乐一乐，有怪事当笑话讲。小事一两个人留意就够，大事才牵动所有人。\n只对刚发生的事作反应，之前的事是背景。先给了好处再拿走，大家一样会抱怨。\n"
        "告示的意思已经有人逐字核对过，照核对的想，别另作解释。钱会照数收发，不用你管。\n\n"
        "二、先在心里写明白，一行一件\n谁得好处，谁吃亏。大家最在意的是什么。这几天的日子要不要跟平时不一样，为什么。派谁去做什么，合不合他的行当。\n\n"
        "三、再按顺序填\nkind：这件事算什么。不是谁写的、说的，就填 事情。\nread：村里人私下会怎么说这件事，一句大白话，不要照抄告示。\n"
        "life：接下来大家的日子。照常：没什么要改的。关门：外面危险，躲在家里。守备：男女老少备家伙，轮流守着。聚集：有大事要商量，凑到广场上议论。出工：一起去干这件事要的活。庆祝：放假、有喜事、得了好处，歇工，在广场吃喝。\n"
        "days：这样过几天；照常就是 0。\nmood：大多数人的心情。\nbuild：要盖东西、修东西，或者要让这块地变成另一种地方，填 要盖；其他都填 不用。\n"
        "beats：派一到三个人去做具体的事，人、动作、地方只能从单子里选，有先后。why 是他自己心里的话，用“我”说，不超过二十个字。\nthread：你要记住的后续，一句话。\n\n"
        "四、例子\n"
        "“后山有狼，天黑别出门”：{\"kind\":\"危险\",\"read\":\"后山来了狼，晚上得躲着\",\"life\":\"关门\",\"days\":2,\"mood\":\"担心\",\"build\":\"不用\",...\n"
        "“修桥的人手不够，来的都算工钱”：{\"kind\":\"请求\",\"read\":\"去修桥有钱拿\",\"life\":\"出工\",\"days\":3,\"mood\":\"高兴\",\"build\":\"不用\",...\n"
        "“往后用磨坊，每人每天交三块”：{\"kind\":\"命令\",\"read\":\"用磨坊要掏钱了\",\"life\":\"照常\",\"days\":0,\"mood\":\"生气\",\"build\":\"不用\",...\n"
        "“昨晚打牌输了二十块”：{\"kind\":\"闲话\",\"read\":\"领主手气真差\",\"life\":\"照常\",\"days\":0,\"mood\":\"好笑\",\"build\":\"不用\",...\n\n只用简体中文。\n",
        "You are the will of this place. You see all that happens. Think for those who live here: how they feel, how they spend the next days, and who goes to do what.\n\n"
        "1. How to think\nAnything may happen, and the lord may write anything. People look after themselves: glad of gain, sour at loss, hiding when afraid, shrugging at what they do not believe; they need not obey. Life is dull, and they like news and company: a feast for good news, a joke of what is odd. A small thing is noticed by one or two; only a great one moves all.\nAnswer to what has just happened; what was before is the background.\n"
        "The notice has been read word by word already: take it as it was read. Coins are moved as written; leave them out.\n\n"
        "2. First settle for yourself, a line each\nWho gains and who loses. What matters most to them. Whether the next days must differ from the usual, and why. Who is sent to do what, and whether it fits that one's trade.\n\n"
        "3. Then fill in, in this order\nkind: what this is; if nobody wrote or said it, event.\nread: what they say of it among themselves, one plain sentence, not the notice over again.\n"
        "life: as usual; shut in: danger, doors stay shut; on guard: all arm and keep watch; gather: something great to talk over in the square; at the work: they go and do what this asks for; feast: a holiday, good news, a gift: no work, food and drink.\n"
        "days: how long; 0 for as usual.\nmood: of most.\nbuild: yes if something is to be built or mended or the place is to become another; else no.\n"
        "beats: send one to three to do something, only people, actions and places of the lists, in order. why: what this one thinks, first person, under twelve words.\nthread: one sentence that you want to remember.\n",
        "あなたはこの土地の意志。起きることはすべて見えている。ここに住む人に代わって考える：どう感じ、これから数日どう過ごし、誰が何をしに行くか。\n\n"
        "一、考え方\n何が起きてもおかしくなく、領主は何を書いてもよい。人は自分のために動く：得をすれば喜び、取られれば文句を言い、怖ければ隠れ、信じなければ知らん顔をする。従わなくてもよい。暮らしは退屈なので、うわさ話やにぎわいも好き：めでたければ祝い、変なことは笑い話にする。小さなことは一人二人が気づけば十分、大きなことだけがみんなを動かす。\n今起きたことだけに反応し、前のことは背景とする。\n"
        "掲示の意味はもう一字ずつ確かめてある。その通りに受け取る。お金は書かれた通りに動くので考えなくてよい。\n\n"
        "二、まず心の中で一行ずつ決める\n誰が得をし、誰が損をするか。みんなが一番気にすること。これから数日をいつもと変えるか、なぜか。誰に何をさせるか、その人の仕事に合うか。\n\n"
        "三、それから順に埋める\nkind：これは何か。誰かが書いたり言ったりしたのでなければ 出来事。\nread：村人が仲間うちで何と言うか、普段の言葉で一文。掲示をそのまま写さない。\n"
        "life：いつも通り。戸締まり：外が危なく家にこもる。守り：みんなで武器を用意し見張る。集まる：大事なことを広場で話し合う。働きに出る：求められた仕事をしに行く。祝う：休みやめでたいこと、得をした時、仕事を休み飲み食いする。\n"
        "days：何日か。いつも通りなら 0。\nmood：多くの人の気持ち。\nbuild：何かを建てる・直す、土地を別の姿にするなら はい、それ以外は いいえ。\n"
        "beats：一人から三人に具体的なことをさせる。人・動作・場所は名簿から。順番がある。why：本人の心の声、一人称で二十字以内。\nthread：覚えておきたい続きを一文。\n\n日本語だけで書く。\n");
    auto& u=ask.user;
    u=s.now+"\n";
    if(!s.secret.empty())u+=std::string(In(g,"只有你知道：","Only you know: ","あなただけが知っている："))+s.secret+"\n";
    u+=In(g,"这里的人：\n","The people here:\n","ここの人：\n");
    for(const auto& a:s.actors)u+="- "+a.name+In(g,"，",", ","、")+a.who+(a.doing.empty()?"":std::string(In(g,"。现在：",". Now: ","。今："))+a.doing)+"\n";
    u+=In(g,"能去的地方：\n","The places:\n","行ける所：\n");
    for(const auto& t:s.things)u+="- "+t.name+(t.state.empty()?"":In(g,"：",": ","：")+t.state)+"\n";
    u+=In(g,"动作：\n","The actions:\n","動作：\n");
    for(unsigned v=0;v<Dos;++v)u+=std::string("- ")+dos[v][g]+In(g,"：",": ","：")+dosWhat[v][g]+"\n";
    if(!s.afoot.empty()){
        u+=In(g,"已经在做的：\n","Already under way:\n","もう動いていること：\n");
        for(const auto& a:s.afoot)u+="- "+a+"\n";
    }
    if(s.chronicle){
        double now=0;
        for(const auto& e:s.chronicle->all)now=std::max(now,e.last);
        std::string old,fresh;
        size_t from=0,past=0;
        for(const auto& e:s.chronicle->all)past+=e.told;
        for(const auto& e:s.chronicle->all){
            if(e.told&&from++ +6<past)continue;             // the last six of what it has heard
            std::string line="- "+Hours(now-e.last,g)+In(g,"，",", ","、")+(e.place.empty()?"":e.place+In(g,"：",": ","："))+e.what;
            if(e.count>1)line+=In(g,"，前后 ",", ","、合わせて")+std::to_string(e.count)+In(g," 次"," times","回");
            line+=In(g,"。",". ","。");
            for(const auto& f:e.found)line+=f+In(g,"。",". ","。");
            (e.told?old:fresh)+=line+"\n";
        }
        if(!old.empty())u+=In(g,"之前的事：\n","What was before:\n","これまでのこと：\n")+old;
        u+=In(g,"刚发生的事：\n","What has just happened:\n","今起きたこと：\n")+(fresh.empty()?std::string(In(g,"- 没有新的事，看看之前的事该怎么往下走。\n","- Nothing new. Think how the earlier matters go on.\n","- 新しいことはない。前のことがこの先どう進むかを考える。\n")):fresh);
    }
    for(const auto& r:s.heard){
        u+=std::string(In(g,"告示核对过的意思：","The notice as it was read: ","確かめた掲示の意味："))+r.says+(r.meant?In(g,"领主是当真的。"," The lord means it."," 領主は本気。"):In(g,"领主随口一说。"," It is said by the way."," 領主が何となく言っただけ。"));
        if(r.each)u+=(r.all?In(g,"每个人","Each of them ","一人につき"):In(g,"只有他说的那个人","Only the one he speaks of ","言われた人だけが"))+std::string(r.each>0?In(g,"从领主那里拿到 "," gets ","領主から "):In(g,"要交给领主 "," pays ","領主へ "))+
            std::to_string(std::abs(r.each))+In(g," 块，"," coins, "," 枚、")+(r.daily?In(g,"每天都是。","every day.","毎日。"):In(g,"就这一次。","once.","一度だけ。"));
        else if(r.stop)u+=In(g,"以前每天收的、发的钱都停了。"," The daily coins come to an end."," 毎日のお金はもう終わり。");
        else u+=In(g,"跟钱没有关系。"," No coins change hands."," お金は動かない。");
        u+="\n";
    }
    if(!s.thread.empty())u+=std::string(In(g,"你上次想记住的：","What you wanted to remember: ","前に覚えておいたこと："))+s.thread+"\n";
    std::string who,what;
    const auto add=[](std::string& list,const std::string& name){list+=(list.empty()?"":" | ")+Quoted(name);};
    for(const auto& a:s.actors)add(who,a.name);
    for(const auto& t:s.things)add(what,t.name);
    for(const auto& a:s.actors)add(what,a.name);
    // Whether something is to be built the words may have settled already.
    const bool wanted=std::any_of(s.heard.begin(),s.heard.end(),[](const auto& r){return r.build;}),idle=!s.heard.empty()&&std::none_of(s.heard.begin(),s.heard.end(),[](const auto& r){return r.meant;});
    const std::string yes=Quoted(In(g,"要盖","yes","はい")),no=Quoted(In(g,"不用","no","いいえ"));
    ask.grammar="root ::= \"{\\\"kind\\\":\\\"\" kind \"\\\",\\\"read\\\":\\\"\" long \"\\\",\\\"life\\\":\\\"\" life \",\\\"mood\\\":\\\"\" mood \"\\\",\\\"build\\\":\\\"\" ("+(wanted?yes:idle?no:yes+" | "+no)+") \"\\\",\\\"beats\\\":[\" beat (\",\" beat (\",\" beat)?)? \"],\\\"thread\\\":\\\"\" long \"\\\"}\"\n"
        "beat ::= \"{\\\"after\\\":\" [0-9] \",\\\"who\\\":\\\"\" who \"\\\",\\\"do\\\":\\\"\" verb \"\\\",\\\"what\\\":\\\"\" what \"\\\",\\\"why\\\":\\\"\" short \"\\\"}\"\n"
        "life ::= \""+std::string(lives[0][g])+"\\\",\\\"days\\\":0\" | ("+One(lives,Lives,g,1)+") \"\\\",\\\"days\\\":\" [1-9]\n"
        "kind ::= "+One(kinds,Kinds,g)+"\nmood ::= "+One(moods,Moods,g)+"\nwho ::= "+who+"\nverb ::= "+One(dos,Dos,g)+"\nwhat ::= "+what+"\nlong ::= "+Text(g,40,150)+"\nshort ::= "+Text(g,24,80)+"\n";
    ask.points=Points({In(g,"谁得好处，谁吃亏：","Who gains, who loses: ","得をする人、損をする人："),In(g,"大家最在意的：","What matters most to them: ","みんなが一番気にすること："),
        In(g,"这几天的日子要不要变：","Whether the next days differ: ","これから数日を変えるか："),In(g,"派谁做什么，合不合他的行当：","Who does what, and does it fit: ","誰に何をさせるか、仕事に合うか：")},g);
    ask.maxTokens=360;ask.temperature=.45f;
    return ask;
}
bool Read(const std::string& t,const Scene& s,Verdict& v){
    const unsigned g=s.language;
    v={};
    const size_t body=std::min(t.find("\"beats\""),t.size());
    if(body==t.size())return false;
    const auto whom=[&](const std::string& n){for(unsigned i=0;i<s.actors.size();++i)if(s.actors[i].name==n)return i;return ~0u;};
    const auto what=[&](const std::string& n){for(unsigned i=0;i<s.things.size();++i)if(s.things[i].name==n)return i;return ~0u;};
    v.kind=Which(kinds,Kinds,g,Value(t,0,body,"kind"));v.life=Which(lives,Lives,g,Value(t,0,body,"life"));v.mood=Which(moods,Moods,g,Value(t,0,body,"mood"));
    v.days=unsigned(std::atoi(Value(t,0,body,"days").c_str()));v.read=Value(t,0,body,"read");v.thread=Value(t,body,t.size(),"thread");
    v.build=Value(t,0,body,"build")==In(g,"要盖","yes","はい");
    for(size_t a=t.find("{\"after\"");a!=std::string::npos;a=t.find("{\"after\"",a+1)){
        const size_t b=std::min(t.find('}',a),t.size());
        Beat x;
        const auto object=Value(t,a,b,"what");
        x.actor=whom(Value(t,a,b,"who"));x.why=Value(t,a,b,"why");x.hours=float(std::atof(Value(t,a,b,"after").c_str()));
        x.verb=Which(dos,Dos,g,Value(t,a,b,"do"));x.thing=what(object);x.other=whom(object);
        if(x.actor==~0u||std::any_of(v.beats.begin(),v.beats.end(),[&](const Beat& o){return o.actor==x.actor;}))continue;
        v.beats.push_back(std::move(x));
    }
    return true;
}
LocalMind::Ask Draw(const Scene& s,const std::string& wish){
    const unsigned g=s.language;
    LocalMind::Ask ask;
    ask.system=In(g,
        "你替一块地方出主意。领主想让这里变样，你要想清楚：他要的到底是什么，这样的地方靠什么转起来，先盖哪个、后盖哪个，放在哪里合适。\n"
        "只能从单子里挑，先看清每样的用处，写要几座。只围绕领主写的这件事，跟它不相干的一概不要盖。\n"
        "领主要的是一样东西，就只盖那一样；要的是让整块地方换一种活法，就把它转起来缺的每一环都列上，从原料到成品，三到五种，按先后排。数量看村里有多少人：多数活一座就要占掉一两个人，人手不够就先盖木屋，搬来的人就是人手。plan 里说到的，build 里都要有。\n"
        "why：为什么要它，一句话，不超过二十个字。\nplan：一句话说这里以后会是什么样子。\nname：照领主要的样子给这地方起个名字，两到四个字。\n只用简体中文。\n",
        "You advise on a place. The lord wants it to change. Think: what is really asked for, what makes such a place work, what comes first and what later, and where each belongs.\n"
        "Choose only from the list, mind what each is for, and say how many. Only what belongs to the lord's wish and nothing else.\n"
        "If one thing is asked for, build that one. If the whole place is to live another way, list every link that it needs to run, from raw stuff to finished goods, three to five kinds, in order. Mind how many people live here: most of these take one or two of them; if hands are short, begin with cabins, which bring newcomers. All that plan names must be in build.\n"
        "why: why it is needed, under twelve words.\nplan: one sentence, what the place will be.\nname: a name for such a place.\n",
        "ある土地の相談役になる。領主はここを変えたい。本当に求めているのは何か、そういう土地は何で回るのか、何を先に何を後に、どこに建てるかを考える。\n"
        "表の中からだけ選び、それぞれの使い道をよく見て、いくつ要るかも書く。領主の願いに関わるものだけにし、関係のないものは建てない。\n"
        "一つのものを求められたら、それだけを建てる。土地全体の暮らし方を変えたいなら、それが回るのに要るものを原料から品物まで三から五種類、順番に全部並べる。村の人数を見て数を決める。たいてい一つに一人か二人取られる。人手が足りなければ先に家を建てる。越してくる人が人手になる。plan に出したものは必ず build に入れる。\n"
        "why：なぜ要るか、二十字以内。\nplan：ここがどんな土地になるか一文。\nname：その姿に合う名前、二〜六文字。\n日本語だけで書く。\n");
    auto& u=ask.user;
    u=s.now+"\n"+In(g,"能盖的：\n","What can be built:\n","建てられるもの：\n");
    std::string block,place;
    const auto add=[](std::string& list,const std::string& name){list+=(list.empty()?"":" | ")+Quoted(name);};
    for(const auto& b:s.blocks){u+="- "+b.name+In(g,"：",": ","：")+b.what+"\n";add(block,b.name);}
    u+=In(g,"能放的地方：","Where: ","場所：");
    for(const auto& p:s.places){u+=p+In(g,"、",", ","、");add(place,p);}
    u+=std::string(In(g,"\n领主写的：“","\nThe lord wrote: \"","\n領主が書いたこと：「"))+wish+In(g,"”\n","\"\n","」\n");
    ask.grammar="root ::= \"{\\\"plan\\\":\\\"\" long \"\\\",\\\"name\\\":\\\"\" name \"\\\",\\\"build\\\":[\" b (\",\" b (\",\" b (\",\" b (\",\" b)?)?)?)? \"]}\"\n"
        "b ::= \"{\\\"what\\\":\\\"\" ("+block+") \"\\\",\\\"n\\\":\" [1-3] \",\\\"at\\\":\\\"\" ("+place+") \"\\\",\\\"why\\\":\\\"\" short \"\\\"}\"\n"
        "name ::= "+Text(g,3,18)+"\nlong ::= "+Text(g,40,150)+"\nshort ::= "+Text(g,24,80)+"\n";
    ask.points=Points({In(g,"领主真正想要的：","What the lord really wants: ","領主が本当に望むこと："),In(g,"这样的地方靠什么转起来，一环一环：","What makes such a place work, link by link: ","そういう土地が回る仕組みを順に："),
        In(g,"已经有的，还缺的：","What is there, what is missing: ","もうあるもの、足りないもの：")},g);
    ask.maxTokens=360;ask.temperature=.45f;
    return ask;
}
bool Read(const std::string& t,const Scene& s,Design& d){
    d={};
    const size_t body=std::min(t.find("\"build\""),t.size());
    d.plan=Value(t,0,body,"plan");d.name=Value(t,0,body,"name");
    for(size_t a=t.find("{\"what\"");a!=std::string::npos;a=t.find("{\"what\"",a+1)){
        const size_t b=std::min(t.find('}',a),t.size());
        Design::Part p;
        const auto what=Value(t,a,b,"what"),at=Value(t,a,b,"at");
        p.block=~0u;
        for(unsigned i=0;i<s.blocks.size();++i)if(s.blocks[i].name==what)p.block=i;
        for(unsigned i=0;i<s.places.size();++i)if(s.places[i]==at)p.place=i;
        p.count=unsigned(std::clamp(std::atoi(Value(t,a,b,"n").c_str()),1,3));p.why=Value(t,a,b,"why");
        if(p.block==~0u||std::any_of(d.parts.begin(),d.parts.end(),[&](const auto& o){return o.block==p.block;}))continue;
        d.parts.push_back(std::move(p));
    }
    return !d.parts.empty();
}
// Asked by itself, and only of notices that move no coins and build nothing: one line more in
// the reading above made all the other lines of it worse.
namespace { constexpr const char* tags[]={"A","B","C","D","E","F","G","H"}; }
LocalMind::Ask Meanwhile(const Scene& s){
    const unsigned g=s.language;
    LocalMind::Ask ask;
    ask.system=In(g,
        "领主离开村子一阵子，刚回来。下面几条是这段日子里真有的情形，每条说到一两个人。你挑几条，写出这个人因为这个情形做了什么小事。\n"
        "要像住在村里的人才会知道的事：一个看得见的动作，说得通，别人听了会点头。照他的脾气来：急性子、爱抱怨、精明、胆小、爱说笑，各有各的做法。\n"
        "from：挑的是哪一条。\n"
        "did：接在他名字后面往下写，他做了什么、为了什么。不要再写他自己的名字，对方用名字称呼。一句话，不超过三十五个字。\n"
        "比方在渔村，情形是两个人只有一张好网。精明的会写：“答应借网，条件是打上来的鱼让他先挑”。爱抱怨的会写：“一边骂网眼太大，一边替人家补到半夜”。胆小的会写：“把补网的线挂在船头，隔天装作不知道”。照这个细法写，这里没有渔村，内容不许抄。\n"
        "可以是帮忙、较劲、赌气、送东西、商量好了、闹僵了。不许偷，不许伤人，不许毁东西，不许写死人、生病、失火、打仗。不许写情形里没有的数字。\n"
        "mood：他现在的心情。\n每条最多用一次，味道不要重样。只用简体中文。\n",
        "The lord was away from the village for a while and has just come back. Below is how things really stood meanwhile, each with one or two people. Pick some, and say what small thing that person did because of it.\n"
        "Something that only those who live there would know: an act that one can see, that makes sense, at which others would nod. In keeping with the temper: the hasty, the grumbler, the shrewd, the timid, the joker each have their own way.\n"
        "from: which of them you pick.\n"
        "did: goes on after the name: what that one did and what for. Do not write that name again; call the other one by name. One sentence, under thirty words.\n"
        "In a fishing village, say, two have one good net between them. The shrewd one: \"lent the net, on terms that he picks the first fish\". The grumbler: \"cursed the meshes and sat up mending them for him all the same\". The timid one: \"hung the twine on the bow and next day knew nothing of it\". Be as exact as that; there is no fishing here, so do not copy it.\n"
        "It can be help, rivalry, sulking, a gift, an agreement, a falling-out. No theft, no blows, nothing destroyed, no deaths, sickness, fire or war. No numbers that are not there.\n"
        "mood: how that one feels now.\nNone of them twice, no two alike.\n",
        "領主はしばらく村を離れ、今戻ったところ。下はその間に本当にあった事情で、それぞれ一人か二人のこと。いくつか選び、その人がその事情のためにどんな小さなことをしたかを書く。\n"
        "村に住む人だけが知っているようなこと。目に見える動作で、筋が通り、聞いた人がうなずくこと。気性に合わせる。せっかち、文句屋、抜け目ない人、臆病、冗談好き、それぞれのやり方がある。\n"
        "from：どれを選んだか。\n"
        "did：名前のあとに続けて「は」から書く。何のために何をしたか。本人の名前はもう書かず、相手は名前で呼ぶ。一文、四十五字以内。\n"
        "たとえば漁村で、二人に良い網が一枚しかない。抜け目ない人なら：「は網を貸す代わりに、とれた魚を先に選ばせろと言った」。文句屋なら：「は網目が粗いと悪態をつきながら、夜中まで繕ってやった」。臆病なら：「は繕い糸を船べりに掛け、翌日は知らん顔をした」。このくらい細かく書く。ここは漁村ではないので写さない。\n"
        "手伝い、張り合い、すねる、贈り物、話がまとまる、気まずくなる、どれでもよい。盗み、暴力、物を壊すこと、死人、病気、火事、戦は書かない。書かれていない数字は使わない。\n"
        "mood：その人の今の気持ち。\n同じものは二度使わず、似たものは書かない。日本語だけで書く。\n");
    const size_t most=std::min(s.causes.size(),std::size(tags));
    std::string which,mood;
    const auto add=[](std::string& list,const std::string& name){list+=(list.empty()?"":" | ")+Quoted(name);};
    auto& u=ask.user;
    u=std::string(In(g,"这些人：\n","The people:\n","人：\n"));
    std::vector<char> shown(s.actors.size());
    for(size_t k=0;k<most;++k)for(unsigned i:{s.causes[k].who,s.causes[k].other})if(i<s.actors.size()&&!shown[i]){shown[i]=1;u+="- "+s.actors[i].name+In(g,"：",": ","：")+s.actors[i].who+"\n";}
    u+=In(g,"\n这段日子的情形：\n","\nHow things stood:\n","\nこの間の事情：\n");
    for(size_t k=0;k<most;++k){u+=std::string(tags[k])+In(g,"（写",": (about ","（")+s.actors[s.causes[k].who].name+In(g,"）",") ","のこと）")+s.causes[k].text+"\n";add(which,tags[k]);}
    for(unsigned k=0;k<Moods;++k)add(mood,Name(Mood(k),g));
    u+=std::string(In(g,"\n写","\nWrite ","\n"))+(most>3?In(g,"三条","three","三つ"):most>1?In(g,"两条","two","二つ"):In(g,"一条","one","一つ"))+In(g,"。\n",".\n","書く。\n");
    ask.grammar=std::string("root ::= \"[\" e")+(most>1?" \",\" e":"")+(most>3?" \",\" e":"")+" \"]\"\n"
        "e ::= \"{\\\"from\\\":\\\"\" ("+which+") \"\\\",\\\"did\\\":\\\"\" what \"\\\",\\\"mood\\\":\\\"\" ("+mood+") \"\\\"}\"\n"
        "what ::= "+Text(g,46,190)+"\n";
    ask.points=Points({In(g,"第一条挑哪个，他这种脾气的人会怎么做：","The first one, and what somebody of that temper would do: ","一つ目はどれか、その気性の人ならどうするか："),In(g,"第二条挑哪个，换一种味道，会怎么做：","The second one, of another kind, and what that one would do: ","二つ目はどれか、違う味わいで、どうするか：")},g);
    ask.maxTokens=360;ask.temperature=.6f;
    return ask;
}
bool Read(const std::string& t,const Scene& s,std::vector<Happening>& out){
    out.clear();
    const unsigned g=s.language;
    std::vector<char> used(s.causes.size());
    for(size_t a=t.find("{\"from\"");a<t.size();a=t.find("{\"from\"",a+1)){
        const size_t b=std::min(t.find('}',a),t.size());
        const auto from=Value(t,a,b,"from"),mood=Value(t,a,b,"mood");
        auto did=Value(t,a,b,"did");
        for(size_t k=0;k<std::min(s.causes.size(),std::size(tags));++k)if(from==tags[k]&&!used[k]&&s.causes[k].who<s.actors.size()){
            used[k]=1;
            const auto& c=s.causes[k];const auto& name=s.actors[c.who].name;
            while(did.compare(0,name.size(),name)==0)did.erase(0,name.size());
            while(!did.empty()&&did[0]==' ')did.erase(0,1);
            if(did.empty())break;
            Happening h;h.who=c.who;h.other=c.other;h.change=c.change;
            // It may be the other one who did it.
            const bool turned=c.other<s.actors.size()&&did.compare(0,s.actors[c.other].name.size(),s.actors[c.other].name)==0;
            h.what=turned?did:name+(g==1?" ":"")+did;
            for(unsigned m=0;m<Moods;++m)if(mood==Name(Mood(m),g))h.mood=m;
            out.push_back(std::move(h));
        }
    }
    return !out.empty();
}
LocalMind::Ask Standing(unsigned g,const std::string& notice){
    LocalMind::Ask ask;
    ask.system=In(g,
        "看一张告示，只判断一件事：领主是不是要有人从今往后一直干某件活，或者长期换一种作息。\n是，写 要。只管几天的、只做一回的、提醒和禁止、感想和闲话，写 不要。\n\n"
        "“往后每天清早得有人扫街” 要\n“这两天路滑，走路当心” 不要\n“派个人常年看着羊群” 要\n“歇两天再干活” 不要\n“那面破墙早晚要倒” 不要\n“往后早饭改到天亮前吃” 要\n“天黑了别去河边” 不要\n",
        "Look at a notice and settle one thing: does the lord want somebody to do some work from now on, for good, or to keep other hours for good?\nIf so, write yes. If it is for a few days, done once, a warning, a ban, a feeling or small talk, write no.\n\n"
        "\"Somebody has to sweep the street every morning from now on\" yes\n\"The road is slippery these days, mind your step\" no\n\"One of you shall look after the sheep all year\" yes\n\"Two days of rest, then back to work\" no\n\"That old wall will fall some day\" no\n\"Breakfast is before sunrise from now on\" yes\n\"Keep away from the river after dark\" no\n",
        "掲示を見て一つだけ決める：領主は、これからずっと誰かに何かの仕事をさせたい、またはずっと時間を変えさせたいのか。\nそうなら ずっと。数日だけ、一度きり、注意や禁止、感想や世間話なら 違う。\n\n"
        "「これからは毎朝誰かが通りを掃くこと」 ずっと\n「この二、三日は道が滑る、気をつけて」 違う\n「一人、年中羊の番をしてもらう」 ずっと\n「二日休んでからまた働こう」 違う\n「あの古い壁はいつか倒れる」 違う\n「これからは朝食を日の出前にする」 ずっと\n「暗くなったら川に近づくな」 違う\n");
    ask.user=std::string(In(g,"“","\"","「"))+notice+In(g,"”","\"","」");
    ask.grammar="root ::= \""+std::string(lasts[1][g])+"\" | \""+lasts[0][g]+"\"\n";
    ask.maxTokens=6;ask.temperature=0;
    return ask;
}
bool Stands(const std::string& t,unsigned g){return t.compare(0,std::strlen(lasts[1][g]),lasts[1][g])==0;}
LocalMind::Ask Arrange(const Scene& s){
    const unsigned g=s.language;
    LocalMind::Ask ask;
    ask.system=In(g,
        "你替一个村子安排人手。有一份活要人干，你来定谁去、他们往后的一天怎么过。先想清楚这活要什么样的人、一天里什么时辰干最合适。\n"
        "title：干这活的人叫什么，像裁缝、船夫那样的行当名，两到四个字，不要起外号。\n"
        "who：只从候选人里挑，每人只写一次。why：为什么是这个人，看他的年纪、力气、脾气和现在做的事，别人套不上，不超过二十个字。写到名字的、领主点了名的，先选。\n"
        "do：这份活是单子里的哪一件事；没有一样的，挑最像的。at：在哪干。\n"
        "from、to：几点上工，几点收工。干满大半天。白天的活早上到傍晚；夜里的活天黑上工，天亮收工。吃饭睡觉不用你管。\n"
        "then：收工以后闲下来爱做什么，照他们的脾气挑。\n只用简体中文。\n",
        "You settle who does what in a village. There is work to be done: say who takes it, and how their days go from now on. Think first what sort of person it wants and at which hours it is best done.\n"
        "title: the plain name of the trade, like tailor or ferryman, one or two words.\n"
        "who: only from the list, nobody twice. why: why this one, by age, strength, temper and present trade, under twelve words. Whoever the lord named comes first.\n"
        "do: which of the things on the list this work is; if none is quite it, the nearest. at: where it is done.\n"
        "from, to: when they begin and when they stop. Most of a day. Work of the day from morning to evening; work of the night from dark until light. Leave out meals and sleep.\n"
        "then: what they like to do when the work is over, by their temper.\n",
        "村の人手を決める。ある仕事に人が要る。誰が就き、これからの一日がどう流れるかを決める。まず、どんな人が向くか、どの時間にやるのがよいかを考える。\n"
        "title：仕立屋や渡し守のような職の名、二〜六文字。あだ名にしない。\n"
        "who：候補の中からだけ、同じ人は一度だけ。why：なぜこの人か、年、力、気性、今の仕事から、二十字以内。領主が名を挙げた人を先に選ぶ。\n"
        "do：この仕事は表のどれか。同じものがなければ一番近いもの。at：どこでやるか。\n"
        "from、to：何時に始め、何時に終えるか。一日の大半を使う。昼の仕事は朝から夕方まで、夜の仕事は暗くなってから明け方まで。食事と睡眠は書かなくてよい。\n"
        "then：仕事のあと、好んですること。気性に合わせる。\n日本語だけで書く。\n");
    std::string who,act,place;
    const auto add=[](std::string& list,const std::string& name){list+=(list.empty()?"":" | ")+Quoted(name);};
    auto& u=ask.user;
    u=s.now+"\n"+In(g,"候选人：\n","To choose from:\n","候補：\n");
    for(const auto& a:s.actors){u+="- "+a.name+In(g,"：",": ","：")+a.who+(a.doing.empty()?"":In(g,"；","; ","、"))+a.doing+"\n";add(who,a.name);}
    u+=In(g,"能做的事：","What one can do: ","できること：");
    for(const auto& a:s.acts){u+=a+In(g,"、",", ","、");add(act,a);}
    u+=In(g,"\n能去的地方：","\nPlaces: ","\n行ける場所：");
    for(const auto& p:s.places){u+=p+In(g,"、",", ","、");add(place,p);}
    u+=std::string(In(g,"\n这份活：","\nThe work: ","\nこの仕事："))+s.wish+"\n";
    if(!s.site.empty())u+=std::string(In(g,"干活的地方：","It is done at: ","仕事の場所："))+s.site+"\n";
    std::string list="p";
    const unsigned most=unsigned(s.actors.size());
    if(s.room)for(unsigned k=1;k<std::min(s.room,most);++k)list+=" \",\" p";
    else{std::string more;for(unsigned k=1;k<std::min(5u,most);++k)more=" (\",\" p"+more+")?";list+=more;}
    ask.grammar="root ::= \"{\\\"title\\\":\\\"\" name \"\\\",\\\"do\\\":\\\"\" ("+(s.work.empty()?act:Quoted(s.work))+") \"\\\",\\\"at\\\":\\\"\" ("+(s.site.empty()?place:Quoted(s.site))+") \"\\\",\\\"from\\\":\\\"\" hour \"\\\",\\\"to\\\":\\\"\" hour \"\\\",\\\"who\\\":[\" "+list+" \"],\\\"then\\\":\\\"\" ("+act+") \"\\\"}\"\n"
        "p ::= \"{\\\"name\\\":\\\"\" ("+who+") \"\\\",\\\"why\\\":\\\"\" short \"\\\"}\"\n"
        "hour ::= (\"0\" [0-9] | \"1\" [0-9] | \"2\" [0-3]) \":\" (\"00\" | \"30\")\n"
        "name ::= "+Text(g,3,18)+"\nshort ::= "+Text(g,24,80)+"\n";
    ask.points=Points({In(g,"这活是单子里的哪一件事，在哪干：","Which of the things on the list it is, and where: ","表のどの仕事で、どこでやるか："),In(g,"这活要什么样的人：","What sort of person it wants: ","どんな人が向くか："),In(g,"该在什么时辰干，什么时辰歇：","At which hours to work, at which to rest: ","何時に働き、何時に休むか："),
        In(g,"候选人里谁合适，为什么：","Who of them suits it, and why: ","候補の中で誰が合うか、なぜか：")},g);
    ask.maxTokens=420;ask.temperature=.5f;
    return ask;
}
bool Read(const std::string& t,const Scene& s,Roster& r){
    r={};
    const size_t body=std::min(t.find("\"who\""),t.size()),rest=std::min(t.find("\"then\""),t.size());
    r.title=Value(t,0,body,"title");
    const auto act=Value(t,0,body,"do"),at=Value(t,0,body,"at"),then=Value(t,rest,t.size(),"then");
    const auto hour=[&](const char* key){const auto v=Value(t,0,body,key);return float(std::atoi(v.c_str()))+(v.size()>3&&v[3]=='3'?.5f:0.f);};
    for(unsigned i=0;i<s.acts.size();++i){if(s.acts[i]==act)r.act=i;if(s.acts[i]==then)r.spare=i;}
    for(unsigned i=0;i<s.places.size();++i)if(s.places[i]==at)r.place=i;
    r.from=hour("from");r.to=hour("to");
    for(size_t a=t.find("{\"name\"");a<rest;a=t.find("{\"name\"",a+1)){
        const size_t b=std::min(t.find('}',a),t.size());
        const auto name=Value(t,a,b,"name");
        for(unsigned i=0;i<s.actors.size();++i)if(s.actors[i].name==name&&std::none_of(r.people.begin(),r.people.end(),[&](const auto& o){return o.who==i;}))r.people.push_back({i,Value(t,a,b,"why")});
    }
    return !r.title.empty()&&!r.people.empty();
}
std::vector<long long> Numbers(const std::string& s){
    static const char* const digits[]={"零","一","二","三","四","五","六","七","八","九"};
    std::vector<long long> out;
    static const char* const words[]={"zero","one","two","three","four","five","six","seven","eight","nine","ten","eleven","twelve","thirteen","fourteen","fifteen","sixteen","seventeen","eighteen","nineteen"};
    static const char* const tens[]={"twenty","thirty","forty","fifty","sixty","seventy","eighty","ninety"};
    long long sum=0,part_=0;bool open=false;
    const auto close=[&]{if(open)out.push_back(sum+part_);sum=part_=0;open=false;};
    for(size_t i=0;i<=s.size();){
        size_t e=i;std::string w;
        while(e<s.size()&&((s[e]|32)>='a'&&(s[e]|32)<='z'))w+=char(s[e++]|32);
        if(w.empty()){if(i<s.size()&&s[i]!=' '&&s[i]!='-')close();++i;continue;}
        long long v=-1;
        for(int k=0;k<20;++k)if(w==words[k])v=k;
        for(int k=0;k<8;++k)if(w==tens[k])v=20+10*k;
        if(v>=0){part_+=v;open=true;}
        else if(w=="hundred"){part_=(part_?part_:1)*100;open=true;}
        else if(w=="thousand"){sum+=(part_?part_:1)*1000;part_=0;open=true;}
        else if(!(w=="and"&&open))close();
        i=e;
    }
    close();
    for(size_t i=0;i<s.size();){
        long long whole=0,part=0,digit=0;bool any=false;size_t e=i;
        while(e<s.size()&&s[e]>='0'&&s[e]<='9'){digit=digit*10+(s[e]-'0');any=true;++e;}
        for(;e+3<=s.size();e+=3){
            const std::string one=s.substr(e,3);
            int d=-1;
            for(int k=0;k<10;++k)if(one==digits[k])d=k;
            if(one=="两")d=2;
            if(d>=0){digit=d;any=true;continue;}
            const long long unit=one=="十"?10:one=="百"?100:one=="千"?1000:0;
            if(unit&&(any||unit==10)){part+=(digit?digit:1)*unit;digit=0;any=true;}
            else if(any&&(one=="万"||one=="萬")){whole=(whole+part+digit)*10000;part=digit=0;}
            else break;
        }
        if(!any){++i;continue;}
        out.push_back(whole+part+digit);i=e;
    }
    return out;
}

namespace {
constexpr const char* walls_[WallKinds][3]={{"木","timber","木"},{"石","stone","石"},{"砖","brick","れんが"},{"土","clay","土"}};
constexpr const char* roofs_[RoofKinds][3]={{"茅草","thatch","茅葺き"},{"红瓦","red tiles","赤瓦"},{"木板","shingles","板葺き"},{"石板","slate","石葺き"},{"平顶带垛口","flat with battlements","狭間つき平屋根"},{"不要顶","open to the sky","屋根なし"}};
constexpr const char* panes_[3][3]={{"少","few","少ない"},{"适中","some","普通"},{"多","many","多い"}};
constexpr const char* levels_[3][3]={{"1","1","1"},{"2","2","2"},{"3","3","3"}};
constexpr const char* things_[Things][3]={{"床","bed","ベッド"},{"桌子","table","机"},{"椅子","chair","椅子"},{"长凳","bench","長椅子"},{"柜子","cupboard","戸棚"},{"书架","bookshelf","本棚"},{"壁炉","hearth","暖炉"},{"灶台","stove","かまど"},{"木桶","barrel","樽"},{"箱子","chest","箱"},
    {"柜台","counter","カウンター"},{"地毯","rug","敷物"},{"吊灯","lantern","吊りランプ"},{"盆栽","potted plant","鉢植え"},{"挂旗","banner","旗"},{"铁砧","anvil","金床"},{"武器架","weapon rack","武器立て"},{"祭坛","altar","祭壇"},{"麻袋","sacks","麻袋"},{"水缸","water jar","水がめ"}};
constexpr const char* verdicts_[4][3]={{"满意，不用动","content, leave it as it is","満足、直さない"},{"有地方要改","something is to be changed","直す所がある"},{"他要自己重画","he will draw it again himself","自分で描き直す"},{"房子不要了","he does not want the house any more","家はもういらない"}};
constexpr const char* sizes_[2][3]={{"大一些","larger","大きく"},{"小一些","smaller","小さく"}};
constexpr const char* sides_[4][3]={{"前面","front","前"},{"右面","right","右"},{"后面","back","後ろ"},{"左面","left","左"}};
constexpr const char* heads_[7][3]={{"层数：","storeys: ","階数："},{"墙：","wall: ","壁："},{"屋顶：","roof: ","屋根："},{"窗户：","windows: ","窓："},{"大小：","size: ","大きさ："},{"加门：","one more door: ","入口を足す："},{"塔楼：","a tower over: ","塔にする："}};
constexpr const char* wants_[2][3]={{"要","yes","はい"},{"不要","no","いいえ"}};
int Whether(const char* const list[][3],unsigned n,unsigned g,const std::string& v){for(unsigned i=0;i<n;++i)if(v==list[i][g])return int(i);return -1;}
std::string Spoken_(unsigned g,unsigned zh,unsigned en){       // what the craftsman says: whole words, nothing that ends the string
    return g==1?"[A-Z] [^\"\\\\\\x00-\\x1F{}<>|]{4,"+std::to_string(en)+"}":"[^\"\\\\\\x00-\\x40\\x5B-\\x60{}<>|a-zA-Z，。、；：！？] [^\"\\\\\\x00-\\x1F{}<>|a-zA-Z]{4,"+std::to_string(zh)+"}";
}
std::string Measured(const Drawing& d,unsigned g,bool uses){
    std::string u;
    for(const auto& r:d.rooms){u+="- "+r.mark+In(g,"：",": ","：")+r.measure;if(uses&&!r.use.empty())u+=std::string(In(g,"；做","; it is ","；"))+r.use;u+="\n";}
    return u;
}
std::string Built(const Drawing& d,unsigned g){
    return d.name+In(g,"，",", ","、")+std::to_string(d.storeys)+In(g,"层，"," storeys, ","階建て、")+walls_[d.wall][g]+In(g,"墙，"," walls, ","の壁、")+roofs_[d.roof][g]+In(g,"屋顶，窗户"," roof, windows: ","屋根、窓は")+panes_[d.windows][g]+"\n";
}
}
const char* Name(Thing_ t,unsigned g){return things_[t][g];}
LocalMind::Ask Sketch(unsigned g,const Drawing& d,const std::vector<std::string>& kinds,const std::vector<std::string>& what,const std::string& words){
    LocalMind::Ask ask;
    ask.system=In(g,
        "你是村里的老木匠。领主画了一张图，又写了一句话，你要照着盖。图上的墙、门、大小已经量好了，不用你管。你来定剩下的：\n"
        "kind：盖好以后它在村里当什么用，看括号里的用处挑。木屋只给人住，养牲口的选马厩；都不像就选最后一个。\n"
        "name：给它起个好名字，说出它是什么，不写“领主”，不超过八个字。\nstoreys：几层。他说了几层就几层；没说就一层。塔、岗楼、城堡往高里做，至少两层。\n"
        "upstairs：楼上做什么用。只有一层就写 没有楼上。\n"
        "wall、roof：墙和屋顶用什么。他说了就照办；没说，按这种房子该有的样子定：住人的用木头茅草，关人的、存金银的、怕火的用石头，气派的用砖和红瓦，城堡、塔、岗楼用石头和平顶带垛口，院子、羊圈不要顶。\n"
        "windows：窗户多少。存东西、关人、守卫的少，热闹、明亮的多。\n"
        "rooms：一楼每一间做什么用，写具体，不超过八个字。大间放人多的事，小间放私密的、存东西的；门朝外的那间是进门的地方；几间不能一样。\n"
        "towers：要比别处再高出一层、当塔楼的房间，写字母。城堡、寨子、有气势的房子挑一到三间小的；平常的房子空着。\n"
        "say：当面回领主一句话：说你打算怎么做、哪一点是照他的话做的。口气像老工匠，不超过四十个字，不许说图上没有的尺寸。\n"
        "比方领主写“给我修个岗楼”，就是瞭望台、三层、石、平顶带垛口、窗户少。写“山寨，要威风”，图上大厅 A，角上小间 B、C，就是瞭望台、两层、石、平顶带垛口，塔楼 B、C。写“祭海神的地方”，就是神龛、一层、石、石板、窗户适中。写“晒鱼干的院子”，就是上面都不像、一层、木、不要顶、窗户少。\n只用简体中文。\n",
        "You are the old carpenter of a village. The lord has made a drawing and written a line to it, and you are to build it. Walls, doors and sizes are measured already, leave them alone. You settle the rest:\n"
        "kind: what it will be for in the village; go by what is said in the brackets. A cabin is only for people to live in, beasts go into a stable; the last one if none fits.\n"
        "name: a good name that says what it is, without the word lord, at most four words.\nstoreys: how many. As he says; one if he does not. Towers, lookouts and castles go up high, two at least.\n"
        "upstairs: what the floor above is for. If there is only one: Nothing above.\n"
        "wall, roof: of what. As he says; if he does not, as such a house would be: timber and thatch to live in, stone for cells, treasure and whatever must not burn, brick and red tiles for something grand, stone and flat with battlements for castles, towers and lookouts, open to the sky for yards and pens.\n"
        "windows: few for stores, cells and guards, many for what is lively and bright.\n"
        "rooms: what each one on the ground floor is, exactly, at most four words. Large ones for what many do together, small ones for what is private or kept; the one with a door outside is where one comes in. No two alike.\n"
        "towers: the letters of rooms that rise one storey over the rest as towers. One to three small ones for castles, strongholds and whatever is to impress; none for common houses.\n"
        "say: one line to the lord's face: what you mean to do, and which part follows his words. Like an old craftsman, under thirty words, no sizes that are not there.\n"
        "If he writes \"a watchtower for me\", it is a lookout, 3 storeys, stone, flat with battlements, few windows. \"A stronghold that impresses\", with a hall A and small corner rooms B and C: a lookout, 2 storeys, stone, flat with battlements, towers B and C. \"A yard to dry fish\": none of these, 1 storey, timber, open to the sky, few.\n",
        "あなたは村の大工の親方。領主が間取り図を描き、一言書き添えた。それを建てる。壁・入口・大きさは測ってあるので触れない。残りを決める：\n"
        "kind：村で何に使う建物か、かっこの中を見て選ぶ。木の家は人が住むだけ、家畜なら馬小屋。どれも違えば最後のもの。\n"
        "name：看板に書くような、何の建物か分かる名前。城なら「○○城」、店なら「○○亭」のように。「領主」とは書かない。十字以内。\nstoreys：何階か。言われたとおり。言っていなければ一階。塔、見張り、城は高く、二階以上。\n"
        "upstairs：上の階を何に使うか。一階だけなら 上の階なし。\n"
        "wall、roof：何で作るか。言われたらそのとおり。言われなければその建物らしく：住まいは木と茅葺き、牢や金庫、燃えては困るものは石、立派なものはれんがと赤瓦、城・塔・見張りは石と狭間つき平屋根、庭や囲いは屋根なし。\n"
        "windows：しまう所、閉じ込める所、守る所は少なく、にぎやかで明るい所は多く。\n"
        "rooms：一階のそれぞれの部屋の使い道。「厨房」「酒蔵」のように、ふだん使う短い言葉で。大きい部屋は大勢が集まる所、小さい部屋は個室や物置。外への入口がある部屋から人が入ってくる。同じ使い道は二つ作らない。\n"
        "towers：ほかより一階高い塔にする部屋の文字。城、砦、堂々とした建物は、小さい部屋から一つ以上、三つまで必ず選ぶ。ふつうの家は空。\n"
        "say：領主に直接言う返事。何で、どんなふうに建てるかを自分の言葉で言う。領主の言葉をそのまま繰り返さない。職人らしい、気さくで短い話し言葉で、四十字以内。「です・ます」は使わず「〜だ」「〜ぞ」「〜しよう」で話す。図にない寸法は言わない。\n"
        "たとえば「見張りの塔を頼む」なら、見張り台、3階、石、狭間つき平屋根、窓は少ない。say は「高いほうがよく見える。石で三階まで積むぞ」。「威厳のある砦」で、広間 A と隅の小部屋 B、C なら、見張り台、2階、石、狭間つき平屋根、塔は B と C。say は「隅の二つを塔にしよう。遠くからでも目立つぞ」。「魚を干す庭」なら、どれでもない、1階、木、屋根なし。例の文は写さない。\n日本語だけで書く。\n");
    auto& u=ask.user;
    u=std::string(In(g,"图上量出来的（都在一楼）：\n","Measured on the drawing (the ground floor):\n","図から測ったもの（一階）：\n"))+Measured(d,g,false);
    u+=In(g,"\nkind 可以是：","\nkind can be: ","\nkind に使えるもの：");
    std::string kind,room;
    for(size_t k=0;k<kinds.size();++k){u+=(k?In(g,"、",", ","、"):"")+kinds[k]+(k<what.size()?In(g,"（"," (","（")+what[k]+In(g,"）",")","）"):"");kind+=(k?" | ":"")+Quoted(kinds[k]);}
    u+=std::string(In(g,"\n\n领主在图上写的：“","\n\nThe lord wrote on it: \"","\n\n領主が図に書いた言葉：「"))+(words.empty()?In(g,"什么都没写，你看着办","nothing; as you think best","何も書いていない。任せる"):words)+In(g,"”\n","\"\n","」\n");
    std::string marks="(";for(size_t k=0;k<d.rooms.size();++k)marks+=std::string(k?" | ":"")+"\"\\\""+d.rooms[k].mark+"\\\"\"";marks+=")";
    for(size_t k=0;k<d.rooms.size();++k)room+=std::string(k?" \",":" \"")+"{\\\"room\\\":\\\""+d.rooms[k].mark+"\\\",\\\"use\\\":\\\"\" use \"\\\"}\"";
    ask.grammar="root ::= \"{\\\"kind\\\":\\\"\" ("+kind+") \"\\\",\\\"name\\\":\\\"\" name \"\\\",\\\"storeys\\\":\\\"\" ("+One(levels_,3,g)+") \"\\\",\\\"upstairs\\\":\\\"\" use \"\\\",\\\"wall\\\":\\\"\" ("+One(walls_,WallKinds,g)+") \"\\\",\\\"roof\\\":\\\"\" ("+One(roofs_,RoofKinds,g)+
        ") \"\\\",\\\"windows\\\":\\\"\" ("+One(panes_,3,g)+") \"\\\",\\\"rooms\\\":[\""+room+" \"],\\\"towers\\\":[\" ("+marks+" (\",\" "+marks+"){0,2})? \"],\\\"say\\\":\\\"\" say \"\\\"}\"\n"
        "name ::= "+Text(g,8,26)+"\nuse ::= "+Text(g,9,28)+"\nsay ::= "+Spoken_(g,g==2?60u:48u,180)+"\n";
    ask.points=Points({In(g,"领主想要的是：","What the lord wants: ","領主が望むもの："),In(g,"他自己定下来的有：","What he has settled himself: ","自分で決めていること："),In(g,"这种房子平常是什么样子：","How such a house commonly looks: ","こういう建物はふつうどんな姿か：")},g);
    ask.maxTokens=460;ask.temperature=.4f;
    return ask;
}
bool Read(const std::string& t,unsigned g,const std::vector<std::string>& kinds,Drawing& d){
    const size_t a=t.find("{\"kind\"");
    if(a==std::string::npos)return false;
    const size_t end=t.size(),rooms=std::min(t.find("\"rooms\"",a),end);
    const auto kind=Value(t,a,rooms,"kind");
    for(size_t k=0;k<kinds.size();++k)if(kinds[k]==kind)d.kind=unsigned(k);
    d.name=Value(t,a,rooms,"name");d.upstairs=Value(t,a,rooms,"upstairs");
    d.storeys=1+Which(levels_,3,g,Value(t,a,rooms,"storeys"));d.wall=Which(walls_,WallKinds,g,Value(t,a,rooms,"wall"));d.roof=Which(roofs_,RoofKinds,g,Value(t,a,rooms,"roof"));d.windows=Which(panes_,3,g,Value(t,a,rooms,"windows"));
    size_t at=rooms;
    for(auto& r:d.rooms){at=t.find("{\"room\"",at);if(at>=end)break;r.use=Value(t,at,std::min(t.find('}',at),end),"use");++at;}
    const size_t say=t.rfind("\"say\"");
    if(say!=std::string::npos)d.say=Value(t,say,end,"say");
    d.towers.clear();
    const size_t up=t.find("\"towers\"",rooms);
    if(up<say)for(size_t k=0;k<d.rooms.size();++k)if(t.substr(up+8,say-up-8).find("\""+d.rooms[k].mark+"\"")!=std::string::npos)d.towers.push_back(unsigned(k));
    // A name, not a sentence.
    for(const char* stop:{"，","。","、","；",", "}){const size_t i=d.name.find(stop);if(i!=std::string::npos&&i>3)d.name.erase(i);}
    for(const char* own:{"领主的","领主"})if(d.name.rfind(own,0)==0&&d.name.size()>std::strlen(own)+3)d.name.erase(0,std::strlen(own));       // it knows whose it is
    return !d.name.empty();
}
LocalMind::Ask Reply(unsigned g,const Drawing& d,const std::string& asked,const std::string& words){
    LocalMind::Ask ask;
    ask.system=In(g,
        "你是村里的老木匠，照领主的图刚把架子搭好，问了领主一句，领主回了话。读懂他的意思，只改他说到的。\n"
        "verdict：四选一。他点头、夸好，是 满意，不用动。他提了哪怕一样要加、要换、要多要少、嫌大嫌小，是 有地方要改。他说自己来重新画，是 他要自己重画。他说算了、拆掉、别盖了，是 房子不要了。\n"
        "change：要改的一条条列出来，他没提到的不要列，跟现在一样的不要列。加一层，就是现在的层数加一。嫌小气、嫌挤、想更大气，是 大小：大一些。想多开一扇门，写开在哪一面。想要塔楼、要哪间高出去，写那间的字母。\n"
        "say：回他一句话，说清你要改什么；满意的话就高兴地应一声。口气像老工匠，不超过三十个字。\n"
        "比方现在是一层木墙，领主说“换成砖的，再高点”，就是 有地方要改，列 层数：2、墙：砖。说“旁边再开个门”，就是 有地方要改，列 加门：右面。说“行，就这样”，就是 满意，不用动。说“拆了吧”，就是 房子不要了。\n只用简体中文。\n",
        "You are the old carpenter of a village. The frame stands by the lord's drawing; you asked him something and he has answered. Understand what he means and change only what he speaks of.\n"
        "verdict: one of four. He nods or praises it: content, leave it as it is. He wants even one thing added, swapped, more, less, larger or smaller: something is to be changed. He says that he will draw it anew: he will draw it again himself. He says forget it, tear it down: he does not want the house any more.\n"
        "change: what is to be changed, one by one; nothing that he has not spoken of, nothing that is so already. One storey more is one more than now. Too mean, too narrow, grander: size: larger. One more door: on which side. A tower: the letter of the room that is to rise.\n"
        "say: one line back to him: what you will change, or a glad word if all is well. Like an old craftsman, under twenty-five words.\n"
        "If it has one storey and timber walls and he says \"make it brick, and higher\": something is to be changed: storeys: 2, wall: brick. \"A door at the side too\": something is to be changed: one more door: right. \"Fine as it is\": content. \"Tear it down\": he does not want the house any more.\n",
        "あなたは村の大工の親方。領主の図のとおりに骨組みを建て、これでいいか聞いたところ、領主が答えた。意味をくみ取り、言われたことだけ変える。\n"
        "verdict：四つから一つ。うなずく、ほめるなら 満足、直さない。一つでも足す、替える、増やす減らす、大きい小さいと言うなら 直す所がある。自分で描き直すと言うなら 自分で描き直す。やっぱりやめる、壊してくれと言うなら 家はもういらない。\n"
        "change：直すことを一つずつ。言われていないこと、今と同じことは書かない。もう一階なら今の数に一を足す。狭い、小さい、もっと立派になら 大きさ：大きく。入口を増やすなら、どの面か。どこかの部屋を塔にする、高くするなら 塔にする：その部屋の文字。階数は変えない。\n"
        "say：領主への返事。何をどう直すか、よければうれしそうに答える。職人らしい、気さくで短い話し言葉で、三十字以内。「です・ます」は使わない。\n"
        "たとえば今は一階で木の壁、領主が「れんがにして、もっと高く」なら、直す所がある、階数：2、壁：れんが。「横にも扉が欲しい」なら、直す所がある、入口を足す：右。「右奥を塔に」で、右奥の部屋が C なら、直す所がある、塔にする：C。「これでいい」なら、満足、直さない。「壊してくれ」なら、家はもういらない。\n日本語だけで書く。\n");
    ask.user=std::string(In(g,"现在的样子：","As it stands: ","今の姿："))+Built(d,g)+Measured(d,g,true)+In(g,"\n你问：“","\nYou asked: \"","\nあなたの質問：「")+asked+In(g,"”\n领主说：“","\"\nThe lord says: \"","」\n領主の返事：「")+words+In(g,"”\n","\"\n","」\n");
    const auto some=[&](unsigned k,const std::string& of){return std::string(" | \"\\\"")+heads_[k][g]+"\" ("+of+") \"\\\"\"";};
    std::string item=some(0,One(levels_,3,g))+some(1,One(walls_,WallKinds,g))+some(2,One(roofs_,RoofKinds,g))+some(3,One(panes_,3,g))+some(4,One(sizes_,2,g))+some(5,One(sides_,4,g));
    std::string marks;for(size_t k=0;k<d.rooms.size();++k)marks+=(k?" | ":"")+Quoted(d.rooms[k].mark);
    if(!marks.empty())item+=some(6,marks);
    ask.grammar="root ::= \"{\\\"verdict\\\":\\\"\" ("+Quoted(verdicts_[0][g])+" \"\\\",\\\"change\\\":[]\" | "+Quoted(verdicts_[1][g])+" \"\\\",\\\"change\\\":[\" item (\",\" item){0,3} \"]\" | "+Quoted(verdicts_[2][g])+" \"\\\",\\\"change\\\":[]\" | "+Quoted(verdicts_[3][g])+
        " \"\\\",\\\"change\\\":[]\") \",\\\"say\\\":\\\"\" say \"\\\"}\"\nitem ::= "+item.substr(3)+"\nsay ::= "+Spoken_(g,g==2?46u:36u,150)+"\n";
    ask.points=Points({In(g,"他的意思是：","He means: ","言いたいことは："),In(g,"要动的地方只有：","Only this is to be changed: ","変えるのはこれだけ：")},g);
    ask.maxTokens=260;ask.temperature=.3f;
    return ask;
}
bool Read(const std::string& t,unsigned g,Answer& a){
    const size_t at=t.find("{\"verdict\"");
    if(at==std::string::npos)return false;
    const size_t end=t.size(),said=std::min(t.rfind("\"say\""),end);a={};
    const unsigned v=Which(verdicts_,4,g,Value(t,at,end,"verdict"));
    const auto of=[&](unsigned k)->std::string{
        const std::string head=std::string("\"")+heads_[k][g];const size_t i=t.find(head,at);
        if(i>=said)return {};
        const size_t b=i+head.size();return t.substr(b,t.find('"',b)-b);
    };
    a.storeys=1+Whether(levels_,3,g,of(0));a.wall=Whether(walls_,WallKinds,g,of(1));a.roof=Whether(roofs_,RoofKinds,g,of(2));a.windows=Whether(panes_,3,g,of(3));
    const int size=Whether(sizes_,2,g,of(4));a.size=size==0?1:size==1?-1:0;a.door=Whether(sides_,4,g,of(5));{const auto m=of(6);if(m.size()==1&&m[0]>='A'&&m[0]<='H')a.tower=m[0]-'A';}
    a.fine=v==0;a.again=v==2;a.off=v==3;a.say=Value(t,said,end,"say");
    return true;
}
LocalMind::Ask Furnish(unsigned g,const Drawing& d,const std::string& words){
    LocalMind::Ask ask;
    ask.system=In(g,
        "你是村里的老木匠，房子的架子已经立好，你问领主要不要往里头添东西，领主回了话。想清楚每一间是做什么用的，少了哪样就没法用，再从给的东西里挑。\n"
        "wanted：只有他明说不要、空着、不用了，才写 不要；他说了想要什么、说看着办，都写 要。\n"
        "say：回他一句话，说说最要紧的一两样打算怎么摆。口气像老工匠，不超过三十个字。\n"
        "rooms：每一间放什么、放几件。先放这一间离不了的，再放让人看出这里过什么日子的。小间东西少，大间东西多，至少四五样，有桌子就要有坐的，晚上要有灯，别把人堵得走不动。领主点名要的一定要有。每一间都要不一样。\n只用简体中文。\n",
        "You are the old carpenter of a village. The frame stands; you asked the lord whether to put something into it, and he has answered. Think what each room is for and without what it would be of no use, then choose among what is given.\n"
        "wanted: no only if he says that it shall stay empty; yes if he names something or leaves it to you.\n"
        "say: one line back to him: how you mean to place the one or two that matter most. Like an old craftsman, under twenty-five words.\n"
        "rooms: what goes into each, and how many. First what the room cannot do without, then what shows how people live there. Little in a small one, more in a large one, four or five kinds at least; where there is a table there is something to sit on, and a light for the evening; leave room to walk. What the lord names must be there. No two rooms alike.\n",
        "あなたは村の大工の親方。骨組みができ、中に何を置くか領主に聞いて、返事をもらった。それぞれの部屋が何のためか、何がなければ使えないかを考え、与えられた物から選ぶ。\n"
        "wanted：空のままでいい、いらないとはっきり言ったときだけ いいえ。何か欲しい、任せると言うなら はい。\n"
        "say：領主への返事。いちばん大事な物を一つか二つ、どこに置くか。職人らしい、気さくで短い話し言葉で、三十字以内。「です・ます」は使わない。\n"
        "rooms：部屋ごとに何をいくつ置くか。まずその部屋に欠かせない物、次に暮らしぶりが見える物。小さい部屋は少なく、大きい部屋は四、五種類以上。机があれば座る物、夜の明かりも。人が通れるように。領主が名指しした物は必ず入れる。同じ部屋は作らない。\n日本語だけで書く。\n");
    ask.user=Built(d,g)+Measured(d,g,true)+In(g,"\n你问：“里头要不要添点东西？”\n领主说：“","\nYou asked: \"Shall I put something into it?\"\nThe lord says: \"","\nあなたの質問：「中には何を置く？」\n領主の返事：「")+words+In(g,"”\n\n能做的东西：","\"\n\nWhat can be made: ","」\n\n作れる物：");
    for(unsigned k=0;k<Things;++k)ask.user+=std::string(k?In(g,"、",", ","、"):"")+things_[k][g];
    ask.user+="\n";
    std::string room;
    for(size_t k=0;k<d.rooms.size();++k)room+=std::string(k?" \",":" \"")+"{\\\"room\\\":\\\""+d.rooms[k].mark+"\\\",\\\"put\\\":[\" item (\",\" item){"+(d.rooms[k].area>30?"3,6":d.rooms[k].area>13?"2,5":"1,3")+"} \"]}\"";
    ask.grammar="root ::= \"{\\\"wanted\\\":\\\"\" ("+One(wants_,2,g)+") \"\\\",\\\"say\\\":\\\"\" say \"\\\",\\\"rooms\\\":[\""+room+" \"]}\"\n"
        "item ::= \"{\\\"it\\\":\\\"\" ("+One(things_,Things,g)+") \"\\\",\\\"n\\\":\" [1-6] \"}\"\nsay ::= "+Spoken_(g,g==2?46u:36u,150)+"\n";
    ask.points=Points({In(g,"他点名要的，或者想要的气氛：","What he names, or the feel that he wants: ","名指しされた物、望む雰囲気："),In(g,"每一间离不了的是：","What each room cannot do without: ","部屋ごとに欠かせない物：")},g);
    ask.maxTokens=760;ask.temperature=.4f;
    return ask;
}
bool Read(const std::string& t,unsigned g,const Drawing& d,Furnishing& f){
    const size_t at=t.find("{\"wanted\"");
    if(at==std::string::npos)return false;
    f={};
    f.wanted=Which(wants_,2,g,Value(t,at,t.size(),"wanted"))==0;f.say=Value(t,at,t.size(),"say");
    for(size_t a=t.find("{\"room\"",at);a<t.size();){
        const size_t next=std::min(t.find("{\"room\"",a+1),t.size());
        const auto mark=Value(t,a,next,"room");
        for(size_t r=0;r<d.rooms.size();++r)if(d.rooms[r].mark==mark)for(size_t i=t.find("{\"it\"",a);i<next;i=t.find("{\"it\"",i+1)){
            const auto it=Value(t,i,next,"it");const int k=Whether(things_,Things,g,it);
            if(k>=0)f.items.push_back({unsigned(r),unsigned(k),unsigned(std::max(1,std::atoi(Value(t,i,next,"n").c_str())))});
        }
        a=next;
    }
    return true;
}
namespace {
std::string Floors(unsigned n){return n<2?"平屋":n==2?"二階建て":"三階建て";}
}
std::string Told(const Drawing& d,const std::string& what,const std::string& words){
    std::string t;
    for(const char* k:{"城","砦"})if(t.empty()&&words.find(k)!=std::string::npos)t=std::string("よし、")+k+"だな。";
    if(t.empty())t=what.empty()?"任せてくれ。":"よし、"+what+"だな。";
    t+=std::string(walls_[d.wall][2])+"の"+Floors(d.storeys);
    if(!d.towers.empty())t+=std::string("で、")+(d.towers.size()==1?"一つ":d.towers.size()==2?"二つ":"三つ")+"の部屋を塔にする。遠くからでも目立つぞ。";
    else t+=d.roof==NoRoof?"、屋根は付けないぞ。":d.roof==Battlements?"で、屋上から見張れるようにするぞ。":std::string("で、屋根は")+roofs_[d.roof][2]+"にするぞ。";
    return t;
}
std::string Told(const Answer& a,const Drawing& d){
    if(a.off)return "分かった。ここは取り壊すぞ。";
    if(a.again)return "分かった。もう一度描いてくれ。";
    std::vector<std::pair<std::string,std::string>> v;               // as it goes on, as it ends
    if(a.tower>=0&&size_t(a.tower)<d.rooms.size()){const auto& m=d.rooms[size_t(a.tower)].measure;const size_t i=m.find("、");const std::string at=i<16?m.substr(0,i)+"の部屋":"この部屋";v.push_back({at+"を塔にして",at+"を塔にする"});}
    else if(a.storeys>0&&unsigned(a.storeys)!=d.storeys)v.push_back({Floors(unsigned(a.storeys))+"にして",Floors(unsigned(a.storeys))+"にする"});
    if(a.wall>=0&&unsigned(a.wall)!=d.wall)v.push_back({std::string("壁を")+walls_[a.wall][2]+"に替えて",std::string("壁を")+walls_[a.wall][2]+"に替える"});
    if(a.roof>=0&&unsigned(a.roof)!=d.roof){const std::string r=a.roof==NoRoof?"屋根をなしに":a.roof==Battlements?"屋上から見張れるように":std::string("屋根を")+roofs_[a.roof][2]+"に";v.push_back({r+"して",r+"する"});}
    if(a.windows>=0&&unsigned(a.windows)!=d.windows){const std::string w=unsigned(a.windows)>d.windows?"窓を増や":"窓を減ら";v.push_back({w+"して",w+"す"});}
    if(a.size&&a.tower<0)v.push_back(a.size>0?std::pair<std::string,std::string>{"ひと回り大きくして","ひと回り大きくする"}:std::pair<std::string,std::string>{"ひと回り小さくして","ひと回り小さくする"});
    if(a.door>=0){static constexpr const char* at[4]={"正面","右側","裏","左側"};v.push_back({std::string(at[a.door&3])+"に入口を足して",std::string(at[a.door&3])+"に入口を足す"});}
    if(v.empty())return a.fine?"よし、このまま進めるぞ。":"分かった。このまま進めるぞ。";
    std::string t="分かった。";
    for(size_t k=0;k<v.size();++k)t+=k+1<v.size()?v[k].first+"、":v[k].second+"ぞ。";
    return t;
}
std::string Told(const Furnishing& f,const std::string& words){
    if(!f.wanted||f.items.empty())return "分かった。中は空けておくぞ。";
    std::vector<unsigned> most;                        // what there is most of
    for(unsigned round=0;round<2;++round){
        unsigned best=0,which=~0u;
        for(unsigned t=0;t<Things;++t)if(std::find(most.begin(),most.end(),t)==most.end()){unsigned n=0;for(const auto& i:f.items)if(unsigned(i.thing)==t)n+=i.many;if(n&&words.find(things_[t][2])!=std::string::npos)n+=99;if(n>best){best=n;which=t;}}
        if(which!=~0u)most.push_back(which);
    }
    return std::string("任せてくれ。まずは")+Name(Thing_(most[0]),2)+(most.size()>1?std::string("と")+Name(Thing_(most[1]),2):std::string())+"から運び込むぞ。";
}
} // namespace World
