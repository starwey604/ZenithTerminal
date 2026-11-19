#include "board_input.hpp"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <iostream>
#include <linux/input.h>
#include <unistd.h>

namespace zenith {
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
                if (type == EV_REL && (code == REL_X || code == REL_Y)) {
                    visible_ = true;
                    if (code == REL_X) x_ = std::clamp(x_+value,0,width_-1);
                    else y_ = std::clamp(y_+value,0,height_-1);
                    e.type = SDL_EVENT_MOUSE_MOTION;
                    e.motion.x = x_; e.motion.y = y_;
                } else if (type == EV_KEY && value != 2) {
                    if (code == BTN_LEFT) {
                        e.type = value ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                        e.button.down = value; e.button.button = SDL_BUTTON_LEFT;
                        e.button.x = x_; e.button.y = y_; visible_ = true;
                    } else {
                        if (code != KEY_TAB && code != KEY_B && code != KEY_ESC) continue;
                        e.type = value ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                        e.key.down = value;
                        e.key.scancode = code == KEY_TAB ? SDL_SCANCODE_TAB :
                            code == KEY_B ? SDL_SCANCODE_B : SDL_SCANCODE_ESCAPE;
                    }
                } else continue;
                dispatch(e);
                changed = true;
            }
        }
        if (n == 0 || (n < 0 && errno == ENODEV)) {
            close(fd); fd = -1;
            SDL_Event release{}; release.type = SDL_EVENT_KEY_UP;
            release.key.scancode = SDL_SCANCODE_TAB; dispatch(release); changed = true;
        }
    }
    return changed;
}
void BoardInput::draw_cursor(void* pixels, unsigned pitch) const {
    if (!visible_) return;
    // Opaque outlined pointer drawn into the HUD plane, never the video plane.
    for (int y=0; y<22 && y_+y<height_; ++y) {
        auto row = reinterpret_cast<uint32_t*>(static_cast<char*>(pixels)+(y_+y)*pitch);
        for (int x=0; x<=y/2 && x_+x<width_; ++x)
            row[x_+x] = x==0 || x==y/2 || y==21 ? 0xff17232b : 0xffedf8f5;
    }
}
}
