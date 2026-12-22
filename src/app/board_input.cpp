#include "board_input.hpp"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <iostream>
#include <linux/input.h>
#include <unistd.h>

namespace zenith {
namespace {
struct Binding { int linux_key; SDL_Scancode scan; SDL_Keycode key; };
constexpr Binding bindings[] = {
    {KEY_G,SDL_SCANCODE_G,SDLK_G}, {KEY_O,SDL_SCANCODE_O,SDLK_O},
    {KEY_TAB,SDL_SCANCODE_TAB,SDLK_TAB}, {KEY_B,SDL_SCANCODE_B,SDLK_B},
    {KEY_ESC,SDL_SCANCODE_ESCAPE,SDLK_ESCAPE}, {KEY_W,SDL_SCANCODE_W,SDLK_W},
    {KEY_A,SDL_SCANCODE_A,SDLK_A}, {KEY_S,SDL_SCANCODE_S,SDLK_S}, {KEY_D,SDL_SCANCODE_D,SDLK_D},
    {KEY_F1,SDL_SCANCODE_F1,SDLK_F1}, {KEY_ENTER,SDL_SCANCODE_RETURN,SDLK_RETURN},
    {KEY_KPENTER,SDL_SCANCODE_KP_ENTER,SDLK_KP_ENTER}, {KEY_SPACE,SDL_SCANCODE_SPACE,SDLK_SPACE},
    {KEY_BACKSPACE,SDL_SCANCODE_BACKSPACE,SDLK_BACKSPACE}, {KEY_DELETE,SDL_SCANCODE_DELETE,SDLK_DELETE},
    {KEY_LEFT,SDL_SCANCODE_LEFT,SDLK_LEFT}, {KEY_RIGHT,SDL_SCANCODE_RIGHT,SDLK_RIGHT},
    {KEY_HOME,SDL_SCANCODE_HOME,SDLK_HOME}, {KEY_END,SDL_SCANCODE_END,SDLK_END}
};
char numeric_text(int code) {
    if (code >= KEY_1 && code <= KEY_9) return '1' + code - KEY_1;
    switch (code) {
    case KEY_0: case KEY_KP0: return '0';
    case KEY_DOT: case KEY_KPDOT: return '.';
    case KEY_KP1: return '1'; case KEY_KP2: return '2'; case KEY_KP3: return '3';
    case KEY_KP4: return '4'; case KEY_KP5: return '5'; case KEY_KP6: return '6';
    case KEY_KP7: return '7'; case KEY_KP8: return '8'; case KEY_KP9: return '9';
    default: return 0;
    }
}
SDL_Keymod modifier(int code) {
    switch (code) {
    case KEY_LEFTSHIFT: return SDL_KMOD_LSHIFT;
    case KEY_RIGHTSHIFT: return SDL_KMOD_RSHIFT;
    case KEY_LEFTCTRL: return SDL_KMOD_LCTRL;
    case KEY_RIGHTCTRL: return SDL_KMOD_RCTRL;
    default: return SDL_KMOD_NONE;
    }
}
}

BoardInput::BoardInput(int w, int h) : width_(w), height_(h), x_(w/2), y_(h/2) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input/by-id", ec)) {
        auto name = entry.path().filename().string();
        if (!name.ends_with("-event-kbd") && !name.ends_with("-event-mouse")) continue;
        int fd = open(entry.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) { fds_.push_back(fd); std::cout << "HUD input: " << name << std::endl; }
    }
}
BoardInput::~BoardInput() { for (auto fd : fds_) if (fd >= 0) close(fd); }

bool BoardInput::poll(const std::function<void(const SDL_Event&)>& dispatch) {
    bool changed = false;
    for (int& fd : fds_) {
        if (fd < 0) continue;
        input_event buffer[32];
        ssize_t n;
        while ((n = read(fd, buffer, sizeof(buffer))) > 0) {
            for (size_t i=0; i < size_t(n)/sizeof(input_event); ++i) {
                auto [time,type,code,value] = buffer[i];
                SDL_Event e{};
                char text[2]{};
                if (type == EV_REL && (code == REL_X || code == REL_Y)) {
                    if (!captured_) {
                        visible_ = true;
                        if (code == REL_X) x_ = std::clamp(x_+value,0,width_-1);
                        else y_ = std::clamp(y_+value,0,height_-1);
                    }
                    if (code == REL_X) e.motion.xrel = value;
                    else e.motion.yrel = value;
                    e.type = SDL_EVENT_MOUSE_MOTION;
                    e.motion.x = x_; e.motion.y = y_;
                } else if (type == EV_KEY) {
                    if (code == BTN_LEFT) {
                        if (value == 2) continue;
                        e.type = value ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                        e.button.down = value; e.button.button = SDL_BUTTON_LEFT;
                        e.button.x = x_; e.button.y = y_; visible_ = true;
                    } else if (const auto mod = modifier(code)) {
                        mods_ = value ? mods_ | mod : mods_ & ~mod;
                        continue;
                    } else if ((text[0] = numeric_text(code))) {
                        if (!value || mods_) continue;
                        e.type = SDL_EVENT_TEXT_INPUT;
                        e.text.text = text;
                    } else {
                        auto binding = std::ranges::find(bindings,code,&Binding::linux_key);
                        if (binding == std::end(bindings)) continue;
                        e.type = value ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                        e.key.key = binding->key;
                        e.key.scancode = binding->scan;
                        e.key.down = value != 0;
                        e.key.repeat = value == 2;
                        e.key.mod = mods_;
                    }
                } else continue;
                dispatch(e);
                changed = true;
            }
        }
        if (n == 0 || (n < 0 && errno == ENODEV)) {
            close(fd); fd = -1; mods_ = 0;
            SDL_Event release{}; release.type = SDL_EVENT_WINDOW_FOCUS_LOST; dispatch(release);
            release.type = SDL_EVENT_WINDOW_FOCUS_GAINED; dispatch(release); changed = true;
        }
    }
    return changed;
}
void BoardInput::draw_cursor(void* pixels, unsigned pitch) const {
    if (captured_ || !visible_) return;
    // Opaque outlined pointer drawn into the HUD plane, never the video plane.
    for (int y=0; y<22 && y_+y<height_; ++y) {
        auto row = reinterpret_cast<uint32_t*>(static_cast<char*>(pixels)+(y_+y)*pitch);
        for (int x=0; x<=y/2 && x_+x<width_; ++x)
            row[x_+x] = x==0 || x==y/2 || y==21 ? 0xff17232b : 0xffedf8f5;
    }
}
}
