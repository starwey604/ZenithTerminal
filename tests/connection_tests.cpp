#include <SDL3/SDL_events.h>
#include <zenith/connection_page.hpp>
#include <stdexcept>

using zenith::ui::ConnectionPage;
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
          config.robot_id == 3 && !config.training(), "standard competition profile");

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
    check(submit() == Result::connect && config.training() && config.robot_id == 3 &&
          config.mqtt_port == 4333 && config.video_port == 4334, "reconfigure without losing explicit choices");

    ConnectionPage training;
    type(training, "127.0.0.1");
    check(key(training, SDLK_RETURN) == Result::connect && training.connection().robot_id == 103,
          "single-field local training shortcut");
    training.reopen();
    type(training, "127.0.0.2");
    check(key(training, SDLK_RETURN) == Result::editing, "implicit training seat must not transfer");
    click(training, 1115, 392);
    check(click(training, 850, 580) == Result::connect && !training.connection().training() &&
          training.connection().robot_id == 104, "remote seat and read-only mode");
}
