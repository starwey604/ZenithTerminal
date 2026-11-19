#pragma once
#include <SDL3/SDL_events.h>
#include <functional>
#include <vector>

namespace zenith {
// Optional USB devices present at startup. Input belongs to the local HUD.
class BoardInput {
public:
    BoardInput(int width, int height);
    ~BoardInput();
    BoardInput(const BoardInput&) = delete;
    bool poll(const std::function<void(const SDL_Event&)>& dispatch);
    void capture(bool on) { captured_ = on; visible_ = !on; }
    void draw_cursor(void* pixels, unsigned pitch) const;
private:
    std::vector<int> fds_;
    int width_, height_, x_, y_;
    SDL_Keymod mods_{};
    bool visible_{}, captured_{};
};
}
