#include <zenith/controller_overlay.hpp>
#include "pixel_painter.hpp"
#include <array>
#include <cstdio>
#include <numbers>
#include <utility>

namespace zenith::ui {
namespace {
using namespace pixel;
constexpr Box badge_box{916,108,340,42}, panel_box{688,158,568,456};
constexpr Box close_box{1172,170,68,32};
constexpr std::array<Box,6> actions{{
    {704,522,196,36}, {908,522,162,36}, {1078,522,162,36},
    {704,566,162,36}, {874,566,162,36}, {1044,566,196,36}
}};

unsigned status(const core::MotorSnapshot& m) { return !m.online ? 0 : m.error_code >= 8 ? 2 : 1; }
Color motor_color(const core::MotorSnapshot& m) { return !m.online ? muted : m.error_code >= 8 ? amber : mint; }

template<class... Args>
std::string format(const char* fmt, Args... args) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), fmt, args...);
    return buf;
}

// Fit dynamic CAN names, warnings and filesystem errors to the available pixel width.
std::string fit(std::string_view s, int width, int zoom) {
    auto cursor = s.data();
    auto left = s.size();
    std::size_t cut = 0;
    int used = 0;
    while (auto code = SDL_StepUTF8(&cursor, &left)) {
        used += glyph_for(code).advance * zoom;
        if (used > width) return std::string(s.substr(0,cut)) + "...";
        if (used + 3 * glyph_for('.').advance * zoom <= width) cut = s.size() - left;
    }
    return std::string(s);
}
} // namespace

void ControllerOverlay::cancel_zero_confirmation() {
    if (zero_confirm_until_) {
        zero_confirm_until_.reset();
        dirty_ = true;
    }
}
void ControllerOverlay::expire_zero_confirmation(Clock::time_point now) {
    if (zero_confirm_until_ && now >= *zero_confirm_until_) cancel_zero_confirmation();
}

void ControllerOverlay::set_notice(std::string message) {
    if (notice_ == message) return;
    notice_ = std::move(message);
    dirty_ = true;
}
void ControllerOverlay::toggle_panel() {
    cancel_zero_confirmation();
    open_ = !open_;
    pressed_ = Hit::none;
    if (hovered_ != Hit::badge) hovered_ = Hit::none;
    notice_.clear();
    dirty_ = true;
}
ControllerOverlay::Hit ControllerOverlay::hit(float x, float y) const {
    if (badge_box.contains(x,y)) return Hit::badge;
    if (!open_ || !panel_box.contains(x,y)) return Hit::none;
    if (close_box.contains(x,y)) return Hit::close;
    for (unsigned i = 0; i < actions.size(); ++i)
        if (actions[i].contains(x,y)) return Hit(int(Hit::mode) + i);
    return Hit::body;
}

ControllerAction ControllerOverlay::handle(const SDL_Event& e, bool editing_text, bool driving,
                                           Clock::time_point now) {
    expire_zero_confirmation(now);
    using Kind = ControllerAction::Kind;
    constexpr ControllerAction consumed{Kind::none,0,true};
    if (e.type == SDL_EVENT_KEY_DOWN) {
        // Caps/Num Lock do not change these shortcuts.
        const auto mods = e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_ALT | SDL_KMOD_GUI | SDL_KMOD_MODE);
        const bool ctrl = (mods & SDL_KMOD_CTRL) && !(mods & ~SDL_KMOD_CTRL);
        if ((ctrl && e.key.key == SDLK_O) || (open_ && e.key.key == SDLK_ESCAPE)) {
            if (!e.key.repeat) toggle_panel();
            return consumed;
        }
        if (e.key.key == SDLK_G && (ctrl || (!mods && !editing_text && !driving)))
            return e.key.repeat ? consumed : ControllerAction{Kind::toggle_mode,0,true};
    }
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        cancel_zero_confirmation();
        dirty_ |= hovered_ != Hit::none || pressed_ != Hit::none;
        hovered_ = pressed_ = Hit::none;
    }
    // Relative mouse positions belong to the pilot, not to a visible pointer.
    if (driving) return {};
    const bool motion = e.type == SDL_EVENT_MOUSE_MOTION;
    const bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (!motion && !down && e.type != SDL_EVENT_MOUSE_BUTTON_UP) return {};
    const Hit target = motion ? hit(e.motion.x,e.motion.y) : hit(e.button.x,e.button.y);
    if (!motion && target != Hit::zero) cancel_zero_confirmation();
    dirty_ |= hovered_ != target;
    hovered_ = target;
    if (motion || e.button.button != SDL_BUTTON_LEFT)
        return target != Hit::none || pressed_ != Hit::none ? consumed : ControllerAction{};
    if (down) {
        dirty_ |= pressed_ != target;
        pressed_ = target;
        return target == Hit::none ? ControllerAction{} : consumed;
    }
    const Hit start = std::exchange(pressed_, Hit::none);
    dirty_ |= start != Hit::none;
    if (start == Hit::none || start != target)
        return start != Hit::none || target != Hit::none ? consumed : ControllerAction{};
    switch (target) {
    case Hit::badge: case Hit::close: toggle_panel(); break;
    case Hit::mode: return {Kind::toggle_mode,0,true};
    case Hit::minus: return {Kind::adjust_scale,-0.05,true};
    case Hit::plus: return {Kind::adjust_scale,0.05,true};
    case Hit::clear: return {Kind::clear_errors,0,true};
    case Hit::reconnect: return {Kind::reconnect,0,true};
    case Hit::zero:
        if (zero_confirm_until_) {
            cancel_zero_confirmation();
            return {Kind::save_motor_zero,0,true};
        }
        zero_confirm_until_ = now + std::chrono::seconds(3);
        dirty_ = true;
        break;
    default: break;
    }
    return consumed;
}

bool ControllerOverlay::needs_redraw(const core::ControllerSnapshot& s, Clock::time_point now) {
    expire_zero_confirmation(now);
    if (std::exchange(last_zero_sweeps_, s.zero_sweeps) != s.zero_sweeps && open_)
        set_notice("已发送电机设零 (0xFE)");
    bool changed = std::exchange(dirty_,false);
    if (open_) {
        if (changed || (s.revision != last_revision_ && now - last_refresh_ >= std::chrono::milliseconds(55))) {
            last_refresh_ = now;
            last_revision_ = s.revision;
            return true;
        }
        return false;
    }
    unsigned bits = 0;
    for (const auto& m : s.motors) bits = bits * 4 + status(m);
    Badge badge{s.connected,s.mode,std::round(s.gravity_scale*1000),bits,s.warnings.size(),
                s.warnings.empty() ? "" : s.warnings.front()};
    if (badge_ == badge) return changed;
    badge_ = std::move(badge);
    return true;
}

void ControllerOverlay::draw(void* argb, int width, int height, int pitch, const core::ControllerSnapshot& s) const {
    using namespace pixel;
    detail::Canvas canvas(argb,width,height,pitch,detail::Canvas::Background::preserve);
    canvas.pixel_coordinates();
    Painter p{canvas,width/canvas_width,height/canvas_height,{}};
    const bool gravity = s.mode == core::ControllerMode::gravity_comp;
    const bool warn = !s.warnings.empty();
    const Color mode_color = gravity ? mint : muted;
    auto motors = s.motors;
    std::ranges::sort(motors, {}, &core::MotorSnapshot::id);
    auto button = [&](Box b, Hit id, std::string_view label, Color accent = ink) {
        const bool over = hovered_ == id, held = over && pressed_ == id;
        p.outline(b,held ? accent : over ? hover : card, over ? accent : edge);
        p.centered(b,b.y+(b.h-24)/2,label,2,held ? navy : accent);
    };

    p.outline(badge_box,pressed_ == Hit::badge ? hover : panel,hovered_ == Hit::badge ? ink : edge,246);
    p.fill({916,108,4,42},s.connected ? mode_color : red);
    p.text(928,117,gravity ? "重力补偿" : "失能",2,mode_color);
    p.text(1028,117,fit(format("%.0f%%",100*s.gravity_scale),50,2),2,ink);
    for (unsigned i = 0; i < motors.size(); ++i) {
        const float x = 1086.f+12*i;
        p.fill({x+2,125,4,8},motor_color(motors[i]));
        p.fill({x,127,8,4},motor_color(motors[i]));
    }
    if (warn) p.text(1162,117,"!",2,amber);
    p.text(1244,117,"Ctrl+O",2,muted,Painter::Align::right);

    if (open_) {
        p.outline(panel_box,panel,edge,246);
        p.fill({688,158,568,3},warn ? amber : gravity ? mint : edge);
        p.text(704,170,"自定义控制器",2);
        p.text(900,170,s.connected ? "已连接" : "未连接",2,s.connected ? mint : amber);
        p.text(1008,170,fit(format("增益 %.2f",s.gravity_scale),150,2),2,mode_color);
        button(close_box,Hit::close,"关闭",muted);
        const std::string bus = s.backend == core::ControllerBackend::mock ? "mock" : "CAN / " + s.interface_name;
        const auto cpu = s.cpu_core < 0 ? "auto" : std::to_string(s.cpu_core);
        p.text(704,196,fit(format("%s   %d Hz   CPU %s",fit(bus,180,2).c_str(),s.rate_hz,cpu.c_str()),536,2),2,muted);

        p.fill({704,224,536,22},card);
        constexpr float col[]{712,758,812,905,1014,1142};
        const char* titles[]{"ID","关节","角度 °","tau N·m","MOS/ROT °C","状态码"};
        for (unsigned i=0; i<6; ++i) p.text(col[i],223,titles[i],2,muted);
        for (unsigned i=0; i<motors.size(); ++i) {
            const auto& m = motors[i];
            const float y = 247.f + 25*i;
            if (i%2) p.fill({704,y,536,25},navy);
            p.text(col[0],y,format("%02d",m.id),2,muted);
            p.text(col[1],y,format("q%d",m.joint_index),2);
            p.text(col[2],y,fit(format("%.1f",m.joint_rad*180/std::numbers::pi),88,2),2);
            p.text(col[3],y,fit(format("%.2f",m.command_tau_nm),102,2),2,mode_color);
            p.text(col[4],y,format("%d/%d",m.mos_temp_c,m.rotor_temp_c),2);
            p.text(col[5],y,format("%s %d",m.online ? "ON" : "OFF",m.error_code),2,motor_color(m));
        }
        p.fill({704,402,536,1},edge);
        auto triple = [&](float y, const char* label, const auto& v, double factor, const char* fmt) {
            p.text(704,y,label,2,muted);
            for (int i=0; i<3; ++i) p.text(864.f+130*i,y,fit(format(fmt,v[i]*factor),114,2),2,ink);
        };
        triple(401,"TOOL XYZ mm",s.tool_m,1000,"%.1f");
        triple(423,"RPY °",s.tool_rpy_deg,1,"%.1f");
        triple(445,"MARGINS",s.margins,1,"%.3g");

        p.fill({704,468,536,46},navy);
        p.fill({704,468,3,46},warn ? amber : edge);
        unsigned line = 0;
        auto message = [&](std::string_view text, Color color) {
            const auto large = fit(text,514,2);
            const int zoom = large == text ? 2 : 1;
            p.text(716,468.f+22*line+++(zoom == 1 ? 6 : 0),
                   zoom == 2 ? large : fit(text,514,1),zoom,color);
        };
        if (!notice_.empty()) message(notice_,ink);
        for (const auto& w : s.warnings) {
            if (line == 2) break;
            message(w,amber);
        }
        if (!line) message("无告警",muted);
        button(actions[0],Hit::mode,gravity ? "切换失能" : "切换重力补偿",mint);
        button(actions[1],Hit::minus,"增益 -0.05");
        button(actions[2],Hit::plus,"增益 +0.05");
        button(actions[3],Hit::clear,"清除错误");
        button(actions[4],Hit::reconnect,"重连 CAN");
        button(actions[5],Hit::zero,zero_confirm_until_ ? "确认设零 0xFE" : "设为电机零点",
               zero_confirm_until_ ? amber : ink);
    }
    canvas.finish();
}
} // namespace zenith::ui
