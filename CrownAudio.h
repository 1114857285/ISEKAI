#pragma once
#include <memory>

namespace CrownCity {
class Play;

// AI_NAV_CROWN_AUDIO. Owned by the city stage and called on its main thread.
// Silent output is valid. Gameplay never waits for an audio acknowledgement.
class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    bool Init();
    void Update(const Play& game, float dt);
    void SetMuted(bool muted);
    void Reset();
    void Shutdown();

private:
    struct State;
    std::unique_ptr<State> state;
    bool muted = false;
};
} // namespace CrownCity
