#pragma once
#include "Stage.h"
#include <fstream>
#include <xaudio2.h>
#pragma comment(lib,"xaudio2.lib")

namespace isekai::dawn {
// One self-authored fixed-format loop. Use the same OS source-voice model as
// CompanionCuePlayback without inheriting gameplay dependencies or device state.
class Music {
    ComPtr<IXAudio2> system;
    IXAudio2MasteringVoice* mix=nullptr;
    IXAudio2SourceVoice* track=nullptr;
    std::vector<BYTE> pcm;
    bool playing=false,quiet=false,ready=false;
public:
    Music()=default;
    Music(const Music&)=delete;
    ~Music(){
        if(track)track->DestroyVoice();
        if(mix)mix->DestroyVoice();
    }
    bool open(const fs::path& dir) {
        std::ifstream in(dir/L"Footfalls.wav",std::ios::binary);
        constexpr DWORD frames=48000*unsigned(Loop);
        constexpr DWORD bytes=frames*4;
        char header[44];
        if(!in.read(header,44)||memcmp(header,"RIFF",4)||memcmp(header+8,"WAVEfmt ",8)||
           memcmp(header+36,"data",4))return false;
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
        if(memcmp(header+20,&fmt,16))return false;
        pcm.resize(bytes);
        if(!in.read(reinterpret_cast<char*>(pcm.data()),bytes)||in.peek()!=EOF)return false;
        if(FAILED(XAudio2Create(system.GetAddressOf()))||
           FAILED(system->CreateMasteringVoice(&mix,XAUDIO2_DEFAULT_CHANNELS,XAUDIO2_DEFAULT_SAMPLERATE,
              0,nullptr,nullptr,AudioCategory_GameMedia))||
           FAILED(system->CreateSourceVoice(&track,&fmt,0,1.f)))return false;
        XAUDIO2_BUFFER b{};
        b.AudioBytes=bytes;b.pAudioData=pcm.data();
        b.LoopCount=XAUDIO2_LOOP_INFINITE;b.LoopLength=frames;
        ready=SUCCEEDED(track->SubmitSourceBuffer(&b));
        return ready;
    }
    void active(bool visible,bool muted){
        if(!ready)return;
        if(quiet!=muted){
            track->SetVolume(muted?0.f:1.f);
            quiet=muted;
        }
        if(visible!=playing){
            if(visible)track->Start();
            else track->Stop();
            playing=visible;
        }
    }
};
} // namespace isekai::dawn
