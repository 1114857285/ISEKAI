#pragma once
// AI_NAV_LOCAL_MIND. A language model of our own in the game's process, on a thread of
// its own: asked in words, answers in a form that the caller's grammar allows. It only
// proposes; whoever asked checks it against the world and carries it out.
// The way to run llama.cpp inside the engine is AI Native 2.0's (DX22,
// AiNativeLocalCombatInference). No network, no other program.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace LocalMind {
struct Options {
    std::filesystem::path library;      // the folder with llama.dll and ggml.dll
    std::filesystem::path model;        // *.gguf
    unsigned context=6144;
    // AI_NAV_REMOTE_MIND, for development only: a model of OpenAI's instead of the weights here
    // (the request of AI Native 2.0's openai-responses bridge). Empty: the local one.
    std::string remote;
};
// Where the models of AI Native 2.0 are; DX12_LOCAL_MIND_MODEL names another. With
// DX12_REMOTE_MIND=<model> and a key in OPENAI_API_KEY the questions go there. The key is
// read when it is used, and is never printed or kept.
Options Installed();
struct Ask {
    std::string system,user;
    std::string grammar;                // GBNF with `root`; empty: free text
    // What it notes down for itself before it answers, GBNF too: the points to settle, one
    // a line. Nobody sees it but Reply::thought. Empty: it answers at once, as in a talk.
    std::string points;
    unsigned maxTokens=512,seed=1;
    float temperature=.7f;
};
struct Reply {
    std::uint64_t id=0;
    std::string text,thought,error;
    unsigned read=0,wrote=0;            // tokens
    double readMs=0,writeMs=0,chooseMs=0;  // choosing words is this thread's own part of writing
};
enum class State { Off, Loading, Ready, Busy, Failed };
class Mind {
public:
    Mind();
    ~Mind();
    Mind(const Mind&)=delete;
    Mind& operator=(const Mind&)=delete;
    // The weights are read by the thread. False if it runs already.
    bool Wake(const Options&);
    // One at a time; may be asked while it still loads. 0: not accepted.
    std::uint64_t Submit(Ask);
    bool Take(Reply&);
    State Now(std::string* error=nullptr) const;
    float Loaded() const;               // 0..1 of the weights
    std::string Heard() const;          // what it has written of the present answer
    void Rest();                        // stops it and gives the memory back
    void Doze();                        // the same without waiting for it: Off a moment later
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
