#include <SDL3/SDL_events.h>
#include <zenith/connection_page.hpp>
#include <stdexcept>

using zenith::ui::ConnectionPage;
using zenith::ui::ConnectionMode;
using Result = ConnectionPage::Result;
namespace {
void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
Result key(ConnectionPage& page, SDL_Keycode code, SDL_Keymod mods = 0) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = code;
    e.key.mod = mods;
    return page.handle(e);
}
void type(ConnectionPage& page, const char* value) {
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.text = value;
    page.handle(e);
}
Result click(ConnectionPage& page, float x, float y) {
    SDL_Event e{};
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = x; e.button.y = y;
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    page.handle(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    return page.handle(e);
}
}

int main() {
    ConnectionPage page;
    auto submit = [&] { return click(page, 850, 580); };
    check(submit() == Result::editing, "competition requires an explicit seat");
    key(page, SDLK_SPACE); // missing-seat validation focuses the first seat
    check(submit() == Result::connect, "connect selected seat");
    const auto& config = page.connection();
    check(config.server == "192.168.12.1" && config.mqtt_port == 3333 && config.video_port == 3334 &&
          config.robot_id == 3 && config.mode == ConnectionMode::competition, "standard competition profile");

    page.reopen();
    type(page, "192.168.12.999");
    check(key(page, SDLK_RETURN) == Result::editing, "reject invalid IPv4");
    type(page, "127.0.0.2");
    key(page, SDLK_END);
    key(page, SDLK_LEFT, SDL_KMOD_SHIFT);
    type(page, "1");
    click(page, 1000, 260); // expand ports
    click(page, 600, 340);
    type(page, "65536");
    check(submit() == Result::editing, "reject port above 65535");
    type(page, "4333");
    click(page, 940, 340);
    type(page, "0");
    check(submit() == Result::editing, "reject UDP zero");
    type(page, "4334");
    click(page, 1000, 260);
    check(submit() == Result::connect && config.mode == ConnectionMode::competition && config.server == "127.0.0.1" && config.robot_id == 3 &&
          config.mqtt_port == 4333 && config.video_port == 4334, "reconfigure without losing explicit choices");

    click(page,210,392); // same host, explicit training
    for (int i=0; i<4; ++i) {
        constexpr int seats[]{3,4,103,104};
        click(page,600+i*170,392);
        check(submit() == Result::connect && config.robot_id == seats[i] && config.mode == ConnectionMode::training,
              "each seat selectable in training");
        page.reopen();
    }
    type(page,"192.168.77.1");
    check(submit() == Result::connect && config.robot_id == 104 && config.mode == ConnectionMode::training,
          "wired training keeps the chosen seat");
    click(page,210,325);
    check(submit() == Result::connect && config.robot_id == 104 && config.mode == ConnectionMode::competition,
          "mode switch preserves seat and address");
    ConnectionPage video;
    click(video,210,455);
    click(video,620,190);
    type(video,"4334");
    check(key(video,SDLK_RETURN) == Result::connect && video.connection().mode == ConnectionMode::video &&
          video.connection().video_port == 4334 && video.connection().server.empty() &&
          !video.connection().mqtt_port && !video.connection().robot_id, "video needs only its UDP port");
    video.reopen();
    click(video,210,392);
    check(click(video,850,580) == Result::editing,"training also needs an explicit seat");
}
