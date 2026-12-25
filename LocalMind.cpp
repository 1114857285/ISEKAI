#include "LocalMind.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <winhttp.h>
#pragma comment(lib,"winhttp.lib")
#pragma warning(push)
#pragma warning(disable:4996)
#include "ThirdParty/llama.cpp-b12776/llama.h"
#pragma warning(pop)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <memory>
#include <optional>
#include <string>
#include <stdexcept>
#include <thread>
#include <vector>

namespace LocalMind {
namespace {
using Clock=std::chrono::steady_clock;
double Ms(Clock::time_point a){return std::chrono::duration<double,std::milli>(Clock::now()-a).count();}

class Module {
public:
    explicit Module(const std::filesystem::path& path){
        module_=LoadLibraryExW(std::filesystem::absolute(path).c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!module_)throw std::runtime_error("no "+path.filename().u8string()+" ("+std::to_string(GetLastError())+")");
    }
    ~Module(){FreeLibrary(module_);}
    Module(const Module&)=delete;
    Module& operator=(const Module&)=delete;
    template<class F> F Bind(const char* name) const {
        const auto p=GetProcAddress(module_,name);
        if(!p)throw std::runtime_error(std::string("llama b12776 lacks ")+name);
        return reinterpret_cast<F>(p);
    }
private:
    HMODULE module_{};
};
struct Api {
    Module ggml,llama;
    explicit Api(const std::filesystem::path& dir):ggml(dir/L"ggml.dll"),llama(dir/L"llama.dll"){
        logSet([](enum ggml_log_level,const char*,void*){},nullptr);
        loadBackends(std::filesystem::absolute(dir).u8string().c_str());
        backendInit();
    }
    ~Api(){backendFree();}
#define BIND(module,member,symbol) decltype(&symbol) member=module.Bind<decltype(&symbol)>(#symbol)
    BIND(ggml,loadBackends,ggml_backend_load_all_from_path);
    BIND(ggml,deviceByName,ggml_backend_dev_by_name);
    BIND(llama,logSet,llama_log_set);
    BIND(llama,backendInit,llama_backend_init);
    BIND(llama,backendFree,llama_backend_free);
    BIND(llama,modelDefaults,llama_model_default_params);
    BIND(llama,modelLoad,llama_model_load_from_file);
    BIND(llama,modelFree,llama_model_free);
    BIND(llama,modelVocab,llama_model_get_vocab);
    BIND(llama,contextDefaults,llama_context_default_params);
    BIND(llama,contextCreate,llama_init_from_model);
    BIND(llama,contextFree,llama_free);
    BIND(llama,contextMemory,llama_get_memory);
    BIND(llama,memoryClear,llama_memory_clear);
    BIND(llama,batchCreate,llama_batch_ext_init);
    BIND(llama,batchFree,llama_batch_ext_free);
    BIND(llama,batchClear,llama_batch_ext_clear);
    BIND(llama,batchToken,llama_batch_ext_add_token);
    BIND(llama,batchPosition,llama_batch_ext_set_pos);
    BIND(llama,batchLogits,llama_batch_ext_set_output_logits);
    BIND(llama,process,llama_process);
    BIND(llama,tokenize,llama_tokenize);
    BIND(llama,tokenToPiece,llama_token_to_piece);
    BIND(llama,isEnd,llama_vocab_is_eog);
    BIND(llama,chainDefaults,llama_sampler_chain_default_params);
    BIND(llama,chainInit,llama_sampler_chain_init);
    BIND(llama,chainAdd,llama_sampler_chain_add);
    BIND(llama,grammar,llama_sampler_init_grammar);
    BIND(llama,greedy,llama_sampler_init_greedy);
    BIND(llama,topK,llama_sampler_init_top_k);
    BIND(llama,topP,llama_sampler_init_top_p);
    BIND(llama,temperature,llama_sampler_init_temp);
    BIND(llama,dist,llama_sampler_init_dist);
    BIND(llama,penalties,llama_sampler_init_penalties);
    BIND(llama,apply,llama_sampler_apply);
    BIND(llama,accept,llama_sampler_accept);
    BIND(llama,sample,llama_sampler_sample);
    BIND(llama,samplerFree,llama_sampler_free);
    BIND(llama,logitsAt,llama_get_logits_ith);
    BIND(llama,words,llama_vocab_n_tokens);
#undef BIND
};
}
Options Installed(){
    Options o;
    wchar_t home[MAX_PATH]{},named[1024]{};
    GetEnvironmentVariableW(L"USERPROFILE",home,MAX_PATH);
    const std::filesystem::path root=std::filesystem::path(home)/L"AiNative"/L"LocalModels";
    o.library=root/L"qwen35-0p8b"/L"llama-b12776-vulkan";
    o.model=root/L"qwen35-4b"/L"Qwen3.5-4B-Q4_K_M.gguf";
    if(GetEnvironmentVariableW(L"DX12_LOCAL_MIND_MODEL",named,1024))o.model=named;
    char remote[128]{};
    if(GetEnvironmentVariableA("DX12_REMOTE_MIND",remote,sizeof(remote))){
        if(GetEnvironmentVariableW(L"OPENAI_API_KEY",nullptr,0)>1)o.remote=remote;
        else std::puts("[Mind] DX12_REMOTE_MIND is set, OPENAI_API_KEY is not: the local model answers");
    }
    return o;
}
// AI_NAV_REMOTE_MIND.
namespace {
std::string Escaped(const std::string& s){
    std::string o="\"";
    for(const unsigned char c:s){
        if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
        else if(c=='\n')o+="\\n";
        else if(c<32){char u[8];std::snprintf(u,sizeof(u),"\\u%04x",c);o+=u;}
        else o+=char(c);
    }
    return o+"\"";
}
// The string that begins at the quote `at`.
std::string Unescaped(const std::string& s,size_t at){
    std::string o;
    const auto code=[&](size_t i){return unsigned(std::strtoul(s.substr(i,4).c_str(),nullptr,16));};
    for(size_t i=at+1;i<s.size()&&s[i]!='"';++i){
        if(s[i]!='\\'){o+=s[i];continue;}
        const char c=s[++i];
        if(c=='n')o+='\n';else if(c=='t')o+='\t';else if(c=='r'||c=='b'||c=='f')continue;
        else if(c=='u'){
            unsigned u=code(i+1);i+=4;
            if(u>=0xd800&&u<0xdc00&&s.compare(i+1,2,"\\u")==0){u=0x10000+((u-0xd800)<<10)+(code(i+3)-0xdc00);i+=6;}
            if(u<0x80)o+=char(u);
            else if(u<0x800){o+=char(0xc0|u>>6);o+=char(0x80|(u&63));}
            else if(u<0x10000){o+=char(0xe0|u>>12);o+=char(0x80|((u>>6)&63));o+=char(0x80|(u&63));}
            else{o+=char(0xf0|u>>18);o+=char(0x80|((u>>12)&63));o+=char(0x80|((u>>6)&63));o+=char(0x80|(u&63));}
        }else o+=c;
    }
    return o;
}
// Where the value of `key` begins, from `from` on.
size_t Field(const std::string& s,const char* key,size_t from=0){
    const size_t k=s.find(std::string("\"")+key+"\"",from);
    if(k==std::string::npos)return k;
    const size_t v=s.find(':',k+std::strlen(key)+2);
    return v==std::string::npos?v:s.find_first_not_of(" \t\r\n",v+1);
}
struct Net {
    HINTERNET h{};
    Net(HINTERNET x):h(x){if(!h)throw std::runtime_error("network "+std::to_string(GetLastError()));}
    ~Net(){WinHttpCloseHandle(h);}
    Net(const Net&)=delete;
    Net& operator=(const Net&)=delete;
    operator HINTERNET() const {return h;}
};
DWORD Post(HINTERNET host,const std::string& body,std::string& reply){
    std::wstring head=L"Content-Type: application/json\r\nAuthorization: Bearer ";
    std::wstring key(GetEnvironmentVariableW(L"OPENAI_API_KEY",nullptr,0),0);
    key.resize(GetEnvironmentVariableW(L"OPENAI_API_KEY",key.data(),DWORD(key.size())));
    head+=key;
    const Net request(WinHttpOpenRequest(host,L"POST",L"/v1/responses",nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    const bool sent=WinHttpSendRequest(request,head.c_str(),DWORD(head.size()),const_cast<char*>(body.data()),DWORD(body.size()),DWORD(body.size()),0)&&WinHttpReceiveResponse(request,nullptr);
    const DWORD why=GetLastError();
    SecureZeroMemory(key.data(),key.size()*2);SecureZeroMemory(head.data(),head.size()*2);
    if(!sent)throw std::runtime_error("network "+std::to_string(why));
    DWORD status=0,size=sizeof(status);
    WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX);
    reply.clear();
    char part[8192];DWORD got=0;
    while(reply.size()<(4u<<20)&&WinHttpReadData(request,part,sizeof(part),&got)&&got)reply.append(part,got);
    return status;
}
}
struct Mind::Impl {
    mutable std::mutex lock;
    std::condition_variable wake;
    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<float> loaded{0};
    State state=State::Off;
    std::string error,heard;
    std::uint64_t next=0;
    std::optional<std::pair<std::uint64_t,Ask>> asked;
    std::optional<Reply> answer;
    void Ring(const Options&);

    void Run(Options options){
        // Not a chore of the background, which Windows puts on its small slow cores.
        THREAD_POWER_THROTTLING_STATE speed{THREAD_POWER_THROTTLING_CURRENT_VERSION,THREAD_POWER_THROTTLING_EXECUTION_SPEED,0};
        SetThreadInformation(GetCurrentThread(),ThreadPowerThrottling,&speed,sizeof(speed));
        if(!options.remote.empty()){Ring(options);return;}
        try{
            Api api(options.library);
            ggml_backend_dev_t devices[]={api.deviceByName("Vulkan0"),nullptr};
            auto mp=api.modelDefaults();
            if(devices[0])mp.devices=devices;
            mp.n_gpu_layers=devices[0]?-1:0;
            mp.progress_callback_user_data=this;
            mp.progress_callback=[](float f,void* self){
                auto& me=*static_cast<Impl*>(self);
                me.loaded=f;
                return !me.stop.load();
            };
            const auto began=Clock::now();
            std::unique_ptr<llama_model,decltype(api.modelFree)> model(api.modelLoad(options.model.u8string().c_str(),mp),api.modelFree);
            if(!model)throw std::runtime_error("cannot load "+options.model.filename().u8string());
            auto cp=api.contextDefaults();
            cp.n_ctx=options.context;cp.n_batch=512;cp.n_ubatch=256;cp.n_seq_max=1;cp.n_threads=4;cp.n_threads_batch=4;
            std::unique_ptr<llama_context,decltype(api.contextFree)> context(api.contextCreate(model.get(),cp),api.contextFree);
            if(!context)throw std::runtime_error("no room for the model");
            const auto* vocab=api.modelVocab(model.get());
            const auto memory=api.contextMemory(context.get());
            std::unique_ptr<llama_batch_ext,decltype(api.batchFree)> batch(api.batchCreate(context.get()),api.batchFree);
            std::printf("[Mind] %s on %s in %.0f ms\n",options.model.filename().u8string().c_str(),devices[0]?"Vulkan0":"cpu",Ms(began));
            const auto decode=[&](const llama_token* t,size_t n,llama_pos at){
                for(size_t k=0;k<n;){
                    if(stop)throw std::runtime_error("stopped");
                    api.batchClear(batch.get());
                    const size_t end=std::min(n,k+256);
                    for(;k<end;++k){
                        const auto i=api.batchToken(batch.get(),0,t[k]);
                        const llama_pos p=at+llama_pos(k);
                        if(i<0||!api.batchPosition(batch.get(),i,&p)||!api.batchLogits(batch.get(),i,k+1==n))throw std::runtime_error("batch");
                    }
                    if(api.process(context.get(),LLAMA_PROCESS_TYPE_DECODE,batch.get()))throw std::runtime_error("decode");
                }
            };
            for(;;){
                std::pair<std::uint64_t,Ask> job;
                {
                    std::unique_lock held(lock);
                    if(!asked)state=State::Ready;
                    wake.wait(held,[&]{return stop.load()||asked.has_value();});
                    if(stop)break;
                    job=std::move(*asked);asked.reset();
                    state=State::Busy;heard.clear();
                }
                Reply r;r.id=job.first;
                try{
                    const auto& a=job.second;
                    // Its own form of a talk. The thinking is closed at once, or holds the points alone.
                    const std::string text="<|im_start|>system\n"+a.system+"<|im_end|>\n<|im_start|>user\n"+a.user+
                        "<|im_end|>\n<|im_start|>assistant\n<think>\n"+(a.points.empty()?"\n</think>\n\n":"");
                    llama_pos past=0;
                    const auto put=[&](const std::string& s,bool first){
                        std::vector<llama_token> tokens(options.context);
                        const auto n=api.tokenize(vocab,s.c_str(),std::int32_t(s.size()),tokens.data(),std::int32_t(tokens.size()),first,true);
                        if(n<=0||unsigned(past)+n+a.maxTokens>options.context)throw std::runtime_error("the question is too long");
                        decode(tokens.data(),size_t(n),past);
                        past+=n;r.read+=unsigned(n);
                    };
                    float choosing=0;                       // ms of this thread's own, the rest is the card
                    const auto write=[&](const std::string& grammar,unsigned most,float heat,std::string& out,bool aloud){
                        using Sampler=std::unique_ptr<llama_sampler,decltype(api.samplerFree)>;
                        Sampler rules(grammar.empty()?nullptr:api.grammar(vocab,grammar.c_str(),"root"),api.samplerFree);
                        if(!grammar.empty()&&!rules)throw std::runtime_error("the grammar is wrong");
                        Sampler taste(api.chainInit(api.chainDefaults()),api.samplerFree);
                        if(heat>0){
                            api.chainAdd(taste.get(),api.topK(40));
                            api.chainAdd(taste.get(),api.penalties(api.words(vocab),96,1.06f,0,0));
                            api.chainAdd(taste.get(),api.topP(.92f,1));
                            api.chainAdd(taste.get(),api.temperature(heat));
                            api.chainAdd(taste.get(),api.dist(a.seed));
                        }else api.chainAdd(taste.get(),api.greedy());
                        std::vector<llama_token_data> all;
                        for(unsigned k=0;k<most&&unsigned(past)<options.context;++k){
                            if(stop)throw std::runtime_error("stopped");
                            api.logitsAt(context.get(),-1);         // waits for the card
                            const auto pick=Clock::now();
                            auto id=api.sample(taste.get(),context.get(),-1);
                            if(rules){
                                // Its own first choice, if the rules allow it; else the best that they do.
                                llama_token_data one{id,0,0};
                                llama_token_data_array view{&one,1,0,false};
                                api.apply(rules.get(),&view);
                                if(!std::isfinite(one.logit)){
                                    const auto* logits=api.logitsAt(context.get(),-1);
                                    if(!logits)throw std::runtime_error("no logits");
                                    all.resize(size_t(api.words(vocab)));
                                    for(size_t v=0;v<all.size();++v)all[v]={llama_token(v),logits[v],0};
                                    llama_token_data_array whole{all.data(),all.size(),-1,false};
                                    api.apply(rules.get(),&whole);
                                    size_t best=0;
                                    for(size_t v=1;v<whole.size;++v)if(whole.data[v].logit>whole.data[best].logit)best=v;
                                    if(!std::isfinite(whole.data[best].logit))break;
                                    id=whole.data[best].id;
                                }
                                api.accept(rules.get(),id);
                            }
                            if(id==LLAMA_TOKEN_NULL||api.isEnd(vocab,id))break;
                            char piece[256];
                            const auto bytes=api.tokenToPiece(vocab,id,piece,int(sizeof(piece)),0,false);
                            if(bytes>0){
                                out.append(piece,size_t(bytes));
                                if(aloud){std::lock_guard held(lock);heard=out;}
                            }
                            ++r.wrote;choosing+=float(Ms(pick));
                            decode(&id,1,past++);
                        }
                    };
                    auto at=Clock::now();
                    api.memoryClear(memory,true);
                    put(text,true);
                    r.readMs=Ms(at);at=Clock::now();
                    if(!a.points.empty()){
                        write(a.points,a.maxTokens,std::min(.3f,a.temperature),r.thought,false);
                        put("\n</think>\n\n",false);
                    }
                    write(a.grammar,a.maxTokens,a.temperature,r.text,true);
                    r.writeMs=Ms(at);r.chooseMs=choosing;
                }catch(const std::exception& e){r.error=e.what();}
                std::printf("[Mind] answer=%llu read=%u in %.0f ms, wrote=%u in %.0f ms (%.0f ms of it choosing words)%s%s\n",static_cast<unsigned long long>(r.id),
                    r.read,r.readMs,r.wrote,r.writeMs,r.chooseMs,r.error.empty()?"":" error=",r.error.c_str());
                std::lock_guard held(lock);
                answer=std::move(r);
            }
        }catch(const std::exception& e){
            std::lock_guard held(lock);
            if(!stop){std::printf("[Mind] failed: %s\n",e.what());error=e.what();}
            state=stop?State::Off:State::Failed;
            return;
        }
        std::lock_guard held(lock);
        state=State::Off;
    }
};
// The same talk over the network. The rules of the answer's form go along as text, and
// whoever asked checks the answer as always.
void Mind::Impl::Ring(const Options& options){
    try{
        const Net session(WinHttpOpen(L"LocalMind/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
        WinHttpSetTimeouts(session,8000,8000,15000,40000);
        const Net host(WinHttpConnect(session,L"api.openai.com",INTERNET_DEFAULT_HTTPS_PORT,0));
        std::printf("[Mind] %s over the network\n",options.remote.c_str());
        // As little thinking as that model has a word for.
        static constexpr const char* efforts[]={"none","minimal","low"};
        unsigned effort=0;
        for(;;){
            std::pair<std::uint64_t,Ask> job;
            {
                std::unique_lock held(lock);
                if(!asked)state=State::Ready;
                wake.wait(held,[&]{return stop.load()||asked.has_value();});
                if(stop)break;
                job=std::move(*asked);asked.reset();
                state=State::Busy;heard.clear();
            }
            Reply r;r.id=job.first;
            const auto at=Clock::now();
            try{
                const auto& a=job.second;
                std::string user=a.user;
                if(!a.grammar.empty())user+="\n\nAnswer with one JSON object and nothing else. Its keys, their order, the words that may be chosen and the lengths follow this GBNF grammar:\n"+a.grammar;
                // It thinks in its own way; the points tell it what to settle.
                if(!a.points.empty())user+="\n\nBefore you answer, settle for yourself each point that is quoted in these rules:\n"+a.points;
                std::string text;
                for(;;){
                    const unsigned much=a.points.empty()?effort:std::max(effort,2u);
                    const std::string body="{\"model\":"+Escaped(options.remote)+",\"store\":false,\"instructions\":"+Escaped(a.system)+",\"input\":"+Escaped(user)+
                        ",\"max_output_tokens\":"+std::to_string(a.maxTokens*2+(a.points.empty()?256:2048))+",\"reasoning\":{\"effort\":\""+efforts[much]+"\"}"+(a.grammar.empty()?"":",\"text\":{\"format\":{\"type\":\"json_object\"}}")+"}";
                    const DWORD status=Post(host,body,text);
                    if(status==200)break;
                    const size_t m=Field(text,"message");
                    const std::string why=m<text.size()&&text[m]=='"'?Unescaped(text,m).substr(0,160):"";
                    if(status==400&&effort+1<std::size(efforts)&&much==effort&&why.find("effort")!=std::string::npos){++effort;continue;}
                    // A refused key is quoted in the message of 401: not repeated here.
                    throw std::runtime_error("OpenAI "+std::to_string(status)+(status==401?" the key was refused":" "+why));
                }
                const size_t part=text.find("\"output_text\""),begin=part==std::string::npos?part:Field(text,"text",part);
                if(begin>=text.size()||text[begin]!='"')throw std::runtime_error("OpenAI: no text");
                const std::string said=Unescaped(text,begin);
                if(a.grammar.empty())r.text=said;
                else{                                        // without the blanks between its parts, as the grammar has it
                    bool in=false;
                    for(size_t i=0;i<said.size();++i){
                        const char c=said[i];
                        if(c=='"'&&(!i||said[i-1]!='\\'))in=!in;
                        if(in||(c!=' '&&c!='\n'&&c!='\r'&&c!='\t'))r.text+=c;
                    }
                }
                const size_t in=Field(text,"input_tokens"),out=Field(text,"output_tokens");
                if(in<text.size())r.read=unsigned(std::atoi(text.c_str()+in));
                if(out<text.size())r.wrote=unsigned(std::atoi(text.c_str()+out));
            }catch(const std::exception& e){r.error=e.what();}
            r.writeMs=Ms(at);
            std::printf("[Mind] answer=%llu read=%u wrote=%u in %.0f ms%s%s\n",static_cast<unsigned long long>(r.id),r.read,r.wrote,r.writeMs,r.error.empty()?"":" error=",r.error.c_str());
            std::lock_guard held(lock);
            answer=std::move(r);
        }
    }catch(const std::exception& e){
        std::lock_guard held(lock);
        if(!stop){std::printf("[Mind] failed: %s\n",e.what());error=e.what();}
        state=stop?State::Off:State::Failed;
        return;
    }
    std::lock_guard held(lock);
    state=State::Off;
}
Mind::Mind():impl_(std::make_unique<Impl>()){}
Mind::~Mind(){Rest();}
bool Mind::Wake(const Options& o){
    if(impl_->thread.joinable()){
        const auto now=Now();
        if(now!=State::Failed&&now!=State::Off)return false;
        impl_->thread.join();
    }
    impl_->stop=false;impl_->loaded=0;
    {std::lock_guard held(impl_->lock);impl_->state=State::Loading;impl_->error.clear();impl_->heard.clear();impl_->asked.reset();impl_->answer.reset();}
    impl_->thread=std::thread([me=impl_.get(),o]{me->Run(o);});
    return true;
}
std::uint64_t Mind::Submit(Ask a){
    std::lock_guard held(impl_->lock);
    if(impl_->state==State::Off||impl_->state==State::Failed||impl_->state==State::Busy||impl_->asked||impl_->answer)return 0;
    impl_->asked.emplace(++impl_->next,std::move(a));
    impl_->wake.notify_one();
    return impl_->next;
}
bool Mind::Take(Reply& r){
    std::lock_guard held(impl_->lock);
    if(!impl_->answer)return false;
    r=std::move(*impl_->answer);impl_->answer.reset();
    return true;
}
State Mind::Now(std::string* error) const {
    std::lock_guard held(impl_->lock);
    if(error)*error=impl_->error;
    return impl_->asked&&impl_->state==State::Ready?State::Busy:impl_->state;
}
float Mind::Loaded() const {return impl_->loaded;}
std::string Mind::Heard() const {std::lock_guard held(impl_->lock);return impl_->heard;}
void Mind::Doze(){
    {std::lock_guard held(impl_->lock);impl_->stop=true;}
    impl_->wake.notify_all();
}
void Mind::Rest(){
    Doze();
    if(impl_->thread.joinable())impl_->thread.join();
    std::lock_guard held(impl_->lock);
    impl_->state=State::Off;impl_->asked.reset();impl_->answer.reset();
}
}
