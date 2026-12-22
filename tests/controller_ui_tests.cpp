#include <zenith/controller_overlay.hpp>
#include <SDL3/SDL_events.h>
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace zenith;
using Kind = ui::ControllerAction::Kind;
using Overlay = ui::ControllerOverlay;

void check(bool value, const char* reason) {
    if (!value) throw std::runtime_error(reason);
}

SDL_Event key(SDL_Keycode code, SDL_Keymod mods = 0, bool repeat = false) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = code;
    e.key.mod = mods;
    e.key.repeat = repeat;
    return e;
}

SDL_Event mouse(bool down, float x, float y) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = x;
    e.button.y = y;
    return e;
}
void shortcuts() {
    Overlay overlay;
    for (bool editing : {false,true}) for (bool driving : {false,true}) {
        auto send = [&](SDL_Keycode code, SDL_Keymod mod = 0) {
            return overlay.handle(key(code,mod),editing,driving);
        };
        for (auto ctrl : {SDL_KMOD_LCTRL,SDL_KMOD_RCTRL}) {
            const auto g = send(SDLK_G,ctrl);
            check(g.consumed && g.kind == Kind::toggle_mode,"Ctrl+G in every context");
        }
        const auto g = send(SDLK_G);
        check(g.consumed == (!editing && !driving) &&
              g.kind == (g.consumed ? Kind::toggle_mode : Kind::none),"unmodified G context");
        check(send(SDLK_O,SDL_KMOD_CTRL).consumed && overlay.panel_open(),"global Ctrl+O opens");
        check(send(SDLK_O,SDL_KMOD_CTRL).consumed && !overlay.panel_open(),"Ctrl+O closes");
        send(SDLK_O,SDL_KMOD_CTRL);
        check(send(SDLK_ESCAPE).consumed && !overlay.panel_open(),"Escape closes panel first");
        check(!send(SDLK_ESCAPE).consumed,"closed panel yields Escape");
        for (auto code : {SDLK_X,SDLK_R}) {
            auto other = send(code,SDL_KMOD_CTRL);
            check(!other.consumed && other.kind == Kind::none,"no Ctrl+X or Ctrl+R");
        }
        check(!send(SDLK_O).consumed && !send(SDLK_G,SDL_KMOD_SHIFT).consumed,"no extra shortcuts");
    }
    check(overlay.handle(key(SDLK_G,SDL_KMOD_CTRL,true),false,false).kind == Kind::none,"ignore repeated G");
    overlay.handle(key(SDLK_O,SDL_KMOD_CTRL,true),false,false);
    check(!overlay.panel_open(),"ignore repeated Ctrl+O");
}

void clicks() {
    Overlay overlay;
    auto send = [&](bool down, int x, int y) { return overlay.handle(mouse(down,x,y),false,false); };
    auto click = [&](int x, int y) {
        const auto press = send(true,x,y);
        check(press.consumed && press.kind == Kind::none,"consume press without executing");
        const auto release = send(false,x,y);
        check(release.consumed,"consume release");
        return release;
    };
    send(false,1000,125);
    check(!overlay.panel_open(),"stray release cannot open");
    click(1000,125); check(overlay.panel_open(),"badge opens");
    click(1000,125); check(!overlay.panel_open(),"badge closes");
    click(1000,125);
    struct Button { int x,y; Kind kind; double delta; };
    for (auto [x,y,kind,delta] : std::array<Button,5>{{
        {800,540,Kind::toggle_mode,0}, {990,540,Kind::adjust_scale,-0.05},
        {1160,540,Kind::adjust_scale,0.05}, {785,584,Kind::clear_errors,0},
        {955,584,Kind::reconnect,0}
    }}) {
        auto action = click(x,y);
        check(action.kind == kind && action.delta == delta,"button emits the matching action");
        send(true,x,y);
        action = send(false,300,620);
        check(action.kind == Kind::none && action.consumed,"release outside cancels without leaking");
    }
    check(click(800,400).kind == Kind::none,"panel background shields the page");
    check(!send(true,300,620).consumed && send(false,800,540).kind == Kind::none,"dragging in cannot activate");
    send(true,800,540);
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    overlay.handle(lost,false,false);
    check(send(false,800,540).kind == Kind::none,"focus loss cancels the press");
    click(1206,186);
    check(!overlay.panel_open(),"close button");
}

void zero_confirmation(core::ControllerMode mode) {
    using namespace std::chrono_literals;
    Overlay o;
    core::ControllerSnapshot s;
    s.mode = mode;
    auto t = Overlay::Clock::time_point{};
    auto panel = [&] { o.handle(key(SDLK_O,SDL_KMOD_CTRL),false,false,t); };
    auto click = [&](int x, int y) {
        o.handle(mouse(true,x,y),false,false,t);
        return o.handle(mouse(false,x,y),false,false,t);
    };
    auto arm = [&] {
        const auto a = click(1142,584);
        check(a.consumed && a.kind == Kind::none,"first zero click only arms confirmation");
    };
    panel();
    arm();
    t += 2999ms;
    check(click(1142,584).kind == Kind::save_motor_zero,"confirm before deadline");
    arm();
    click(300,620); arm(); // Outside the overlay
    click(800,400); arm(); // Panel body
    check(click(785,584).kind == Kind::clear_errors,"other buttons still act");
    arm();
    SDL_Event lost{}; lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    o.handle(lost,false,false,t); arm();
    panel(); panel(); arm();
    check(o.needs_redraw(s,t) && !o.needs_redraw(s,t),"armed state redrawn once");
    t += 3001ms;
    check(o.needs_redraw(s,t) && !o.needs_redraw(s,t),"expiry invalidates a static snapshot once");
    arm();
    t += 3s;
    arm(); // handle() must notice the deadline even without a redraw poll.
}

void refresh() {
    using namespace std::chrono_literals;
    Overlay o;
    core::ControllerSnapshot s;
    s.gravity_scale = .2;
    auto t = Overlay::Clock::time_point{};
    auto changed = [&]{ return o.needs_redraw(s,t); };
    check(changed(),"first frame");
    ++s.revision;
    s.motors[0].joint_rad += 1;
    s.gravity_scale += .0001;
    check(!changed(),"closed badge ignores 200 Hz pose and gain noise");
    s.gravity_scale += .001;
    check(changed(),"quantized scale");
    s.connected = true; check(changed(),"connection");
    s.mode = core::ControllerMode::gravity_comp; check(changed(),"mode");
    for (auto& m : s.motors) {
        m.online = true; check(changed(),"motor online");
        m.error_code = 8; check(changed(),"motor warning");
        m.error_code = 9; check(!changed(),"same motor color");
    }
    s.warnings = {"first"}; check(changed(),"first warning");
    s.warnings[0] = "second"; check(changed(),"warning text");
    s.warnings.push_back("third"); check(changed(),"warning count");
    SDL_Event move{}; move.type = SDL_EVENT_MOUSE_MOTION; move.motion.x = 1000; move.motion.y = 125;
    o.handle(move,false,false); check(changed(),"badge hover");
    o.handle(move,false,false); check(!changed(),"same hover");
    o.handle(mouse(true,1000,125),false,false); check(changed(),"badge press");
    o.handle(mouse(false,1000,125),false,false); check(changed(),"panel opens immediately");
    ++s.revision; t += 5ms; check(!changed(),"no 200 Hz panel redraw");
    t += 50ms; check(changed(),"panel refresh at 55 ms");
    t += 55ms; check(!changed(),"unchanged snapshot");
    o.set_notice("saved"); check(changed(),"notice is immediate");
}

void rendering(int width, int height) {
    constexpr uint32_t background = 0xff334455;
    const int stride = width + 16;
    std::vector<uint32_t> pixels(stride*(height+2),background); // guard rows and right padding
    auto* start = pixels.data()+stride;
    Overlay o;
    core::ControllerSnapshot s;
    s.mode = core::ControllerMode::gravity_comp;
    s.gravity_scale = .2;
    s.connected = true;
    for (int i=0;i<6;++i) {
        s.motors[i].id = 6-i;
        s.motors[i].online = i != 3;
        s.motors[i].error_code = i == 4 ? 8 : 0;
    }
    s.warnings = {"motor 2: drive error",std::string(300,'W')};
    s.interface_name = std::string(100,'x');
    for (bool open : {false,true}) {
        if (open) o.handle(key(SDLK_O,SDL_KMOD_CTRL),false,false);
        o.draw(start,width,height,stride*4,s);
        for (int y=-1;y<=height;++y) for (int x=0;x<stride;++x) {
            auto inside = [&](int l,int t,int w,int h) {
                return x >= l*width/1280 && x < (l+w)*width/1280 &&
                       y >= t*height/720 && y < (t+h)*height/720;
            };
            const bool drawn = inside(916,108,340,42) || (open && inside(688,158,568,456));
            const auto value = start[y*stride+x];
            check(drawn ? value != 0 && value != background : value == background,
                  "overlay must fill only badge/panel; preserve background, guard rows and padding");
        }
        auto at = [&](int x,int y) { return start[(y*height/720)*stride + x*width/1280]; };
        check(at(1090,129)==0xff79f5cc && at(1102,129)==0xffffcd78 && at(1114,129)==0xff9fb6c5,
              "six dots in motor-ID order: healthy / error / offline");
        if (open) check(at(720,159)==0xffffcd78,"warning accent");
    }
}
}

int main() try {
    shortcuts(); clicks(); refresh();
    zero_confirmation(core::ControllerMode::disabled);
    zero_confirmation(core::ControllerMode::gravity_comp);
    rendering(1280,720); rendering(1920,1080);
    std::cout << "controller-ui PASS\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
