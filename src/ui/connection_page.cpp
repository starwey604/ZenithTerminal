#include <zenith/connection_page.hpp>
#include "pixel_painter.hpp"
#include <arpa/inet.h>
#include <array>
#include <charconv>

namespace zenith::ui {
namespace {
using namespace pixel;
constexpr float x = 524, w = 672;
constexpr Box address{x,164,w,60}, port_toggle{x,240,w,44};
constexpr Box mqtt_box{x,320,324,48}, udp_box{x+348,320,324,48};
Box mode_box(int i) { return {64, 300.f + i*68, 318, 54}; }
constexpr const char* modes[]{"赛事只读", "模拟器训练", "仅看图传"};
constexpr Box connect{x,550,w,64};
Box seat_box(int i, bool expanded) { return {x + i*170, expanded ? 434.f : 362.f, 162,60}; }
constexpr std::array ids{3,4,103,104};
constexpr const char* seats[]{"红方 3 号","红方 4 号","蓝方 3 号","蓝方 4 号"};
bool port(std::string_view s, std::uint16_t& out) {
    unsigned n{};
    auto [end,err] = std::from_chars(s.data(),s.data()+s.size(),n);
    if (err != std::errc{} || end != s.data()+s.size() || !n || n > 65535) return false;
    out = static_cast<std::uint16_t>(n);
    return true;
}
}
ConnectionPage::Item ConnectionPage::hit(float px, float py) const {
    for (int i=0; i<3; ++i) if (mode_box(i).contains(px,py)) return Item(int(Item::competition)+i);
    if (address.contains(px,py)) return mode_ == ConnectionMode::video ? Item::udp : Item::ip;
    if (mode_ == ConnectionMode::video) return connect.contains(px,py) ? Item::connect : Item::none;
    if (port_toggle.contains(px,py)) return Item::ports;
    if (expanded_ && mqtt_box.contains(px,py)) return Item::mqtt;
    if (expanded_ && udp_box.contains(px,py)) return Item::udp;
    for (int i=0;i<4;++i) if (seat_box(i,expanded_).contains(px,py)) return Item(int(Item::red3)+i);
    return connect.contains(px,py) ? Item::connect : Item::none;
}
bool ConnectionPage::visible(Item item) const {
    if (mode_ == ConnectionMode::video) return item <= Item::video || item == Item::udp || item == Item::connect;
    return expanded_ || (item != Item::mqtt && item != Item::udp);
}
bool ConnectionPage::editing_text() const { return focus_ == Item::ip || focus_ == Item::mqtt || focus_ == Item::udp; }
std::string* ConnectionPage::field() {
    return focus_ == Item::ip ? &ip_ : focus_ == Item::mqtt ? &mqtt_ : focus_ == Item::udp ? &udp_ : nullptr;
}
void ConnectionPage::focus(Item which) {
    focus_ = which;
    if (auto* f = field()) { anchor_ = 0; cursor_ = f->size(); }
}
void ConnectionPage::reopen(std::string error) {
    if (error.empty()) error_.clear();
    else if (error.find("bind UDP") != std::string::npos) {
        expanded_ = true;
        error_ = "无法监听 UDP，请检查接收端口";
    } else error_ = "连接已结束，请查看终端日志";
    pressed_ = hover_ = Item::none;
    focus(mode_ == ConnectionMode::video ? Item::udp : Item::ip);
}
void ConnectionPage::replace(std::string_view text) {
    auto* f = field();
    if (!f) return;
    auto [lo,hi] = std::minmax(cursor_,anchor_);
    if (text.size() + f->size() - (hi-lo) > (focus_ == Item::ip ? 15u : 5u) ||
        !std::ranges::all_of(text,[&](char c){return (c>='0' && c<='9') || (focus_==Item::ip && c=='.');})) {
        error_ = focus_ == Item::ip ? "请输入 IPv4 地址" : "端口范围：1 至 65535";
        return;
    }
    f->replace(lo,hi-lo,text);
    cursor_ = lo + text.size(); anchor_ = cursor_;
    error_.clear();
}
ConnectionPage::Result ConnectionPage::activate(Item item) {
    if (item >= Item::competition && item <= Item::video) {
        mode_ = ConnectionMode(int(item)-int(Item::competition));
        error_.clear();
    }
    if (item == Item::ports) expanded_ = !expanded_;
    if (item >= Item::red3 && item <= Item::blue4) { seat_ = ids[int(item)-int(Item::red3)]; error_.clear(); }
    if (item == Item::connect) {
        in_addr addr{};
        bool video = mode_ == ConnectionMode::video;
        ConnectionSettings config{video ? "" : ip_,0,0,video ? 0 : seat_, mode_};
        if (!video && (inet_pton(AF_INET,ip_.c_str(),&addr) != 1 || !addr.s_addr)) {
            focus(Item::ip); error_ = "请输入有效的服务器 IPv4 地址";
        } else if (!video && !port(mqtt_,config.mqtt_port)) {
            expanded_ = true; focus(Item::mqtt); error_ = "MQTT 端口范围：1 至 65535";
        } else if (!port(udp_,config.video_port)) {
            expanded_ = true; focus(Item::udp); error_ = "UDP 端口范围：1 至 65535";
        } else if (!video && !config.robot_id) {
            focus(Item::red3); error_ = "请选择本机步兵席位";
        } else {
            settings_ = std::move(config);
            error_.clear();
            return Result::connect;
        }
    }
    return Result::editing;
}
ConnectionPage::Result ConnectionPage::handle(const SDL_Event& e) {
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return Result::quit;
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) pressed_ = hover_ = Item::none;
    if (e.type == SDL_EVENT_MOUSE_MOTION) hover_ = hit(e.motion.x,e.motion.y);
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
        pressed_ = hit(e.button.x,e.button.y);
        const bool was_focused = focus_ == pressed_;
        focus(pressed_);
        if (auto* f = field(); f && was_focused) {
            const Box box = focus_ == Item::ip || mode_ == ConnectionMode::video ? address : focus_ == Item::mqtt ? mqtt_box : udp_box;
            int pos = std::lround((e.button.x-box.x-16) / (focus_==Item::ip ? 18.f : 12.f));
            cursor_ = anchor_ = std::clamp(pos,0,int(f->size()));
        }
    }
    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
        const auto which = pressed_;
        pressed_ = Item::none;
        if (which == hit(e.button.x,e.button.y)) return activate(which);
    }
    if (e.type == SDL_EVENT_TEXT_INPUT && editing_text()) replace(e.text.text);
    if (e.type != SDL_EVENT_KEY_DOWN) return Result::editing;
    const auto key = e.key.key;
    const bool shift = e.key.mod & SDL_KMOD_SHIFT, ctrl = e.key.mod & SDL_KMOD_CTRL;
    if (key == SDLK_ESCAPE && !e.key.repeat) return Result::quit;
    if (key == SDLK_TAB) {
        int i = int(focus_);
        do { i = shift ? (i <= 1 ? int(Item::connect) : i-1) : (i % int(Item::connect))+1; }
        while (!visible(Item(i)));
        focus(Item(i));
    } else if (!e.key.repeat && (key == SDLK_RETURN || key == SDLK_KP_ENTER || (key == SDLK_SPACE && !editing_text()))) {
        return activate(editing_text() ? Item::connect : focus_);
    } else if (auto* f = field()) {
        if (ctrl && key == SDLK_A) { anchor_=0; cursor_=f->size(); }
        else if (ctrl && key == SDLK_V) {
            if (char* clip = SDL_GetClipboardText()) { replace(clip); SDL_free(clip); }
        } else if (key == SDLK_BACKSPACE || key == SDLK_DELETE) {
            if (cursor_ == anchor_) {
                if (key == SDLK_BACKSPACE && cursor_) --anchor_;
                if (key == SDLK_DELETE && cursor_ < f->size()) ++anchor_;
            }
            replace("");
        } else if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_HOME || key == SDLK_END) {
            if (key == SDLK_HOME) cursor_=0;
            else if (key == SDLK_END) cursor_=f->size();
            else if (!shift && anchor_ != cursor_) cursor_ = key == SDLK_LEFT ? std::min(cursor_,anchor_) : std::max(cursor_,anchor_);
            else if (key == SDLK_LEFT && cursor_) --cursor_;
            else if (key == SDLK_RIGHT && cursor_ < f->size()) ++cursor_;
            if (!shift) anchor_=cursor_;
        }
    }
    return Result::editing;
}

void ConnectionPage::draw(void* argb, int width, int height, int pitch) const {
    using namespace pixel;
    detail::Canvas canvas{argb,width,height,pitch};
    canvas.pixel_coordinates();
    Painter p{canvas,width/1280.f,height/720.f,{}};
    p.fill({0,0,1280,720},navy);
    p.fill({0,0,446,720},panel);
    p.fill({64,54,10,24},mint); p.fill({78,54,10,16},mint); p.fill({92,54,10,8},mint);
    p.text(120,53,"ZENITH TERMINAL",2,ink);
    p.fill({64,106,318,1},edge);
    p.text(64,164,"RMUL  /  2027",2,mint);
    p.text(64,208,"连接设置",5);
    auto active = [&](Item i){ return i == hover_ || i == focus_; };
    for (int i=0; i<3; ++i) {
        auto b = mode_box(i);
        bool selected = i == int(mode_);
        p.outline(b, selected ? hover : card, active(Item(int(Item::competition)+i)) ? ink : selected ? mint : edge);
        if (selected) p.fill({b.x,b.y,4,b.h},mint);
        p.text(b.x+20,b.y+15,modes[i],2,selected ? mint : ink);
    }
    if (mode_ == ConnectionMode::competition && ip_ == "192.168.12.1") {
        p.text(64,520,"赛事网卡地址",2,muted);
        p.text(64,552,"192.168.12.2",3);
    }
    p.fill({64,628,318,1},edge);
    p.text(64,650,"Tab 切换   Enter 确认",2,muted);

    bool video = mode_ == ConnectionMode::video;
    p.text(x,115,video ? "本机 UDP 接收端口" : "服务器 IP",3);
    auto field_box = [&](Item item, Box b, const std::string& text, int zoom) {
        const bool active = focus_ == item;
        p.outline(b,card,active ? mint : edge);
        const float tx = b.x+16, ty = b.y+(b.h-12*zoom)/2;
        const float cell = 6*zoom;
        if (active && cursor_ != anchor_) {
            auto [lo,hi] = std::minmax(cursor_,anchor_);
            p.fill({tx+cell*lo,ty,cell*(hi-lo),12.f*zoom},hover);
        }
        p.text(tx,ty,text,zoom);
        if (active) p.fill({tx+cell*cursor_,ty,2,12.f*zoom},mint);
    };
    if (video) field_box(Item::udp,address,udp_,2);
    else {
        field_box(Item::ip,address,ip_,3);
        p.fill(port_toggle,active(Item::ports) ? card : navy);
        p.text(x+4,250,"MQTT " + mqtt_ + "   /   UDP " + udp_,2,muted);
        p.text(x+w-4,250,expanded_ ? "收起端口  -" : "编辑端口  +",2,mint,Painter::Align::right);
        if (expanded_) {
            p.text(x,288,"MQTT 连接端口",2,muted);
            p.text(x+348,288,"本机 UDP 接收端口",2,muted);
            field_box(Item::mqtt,mqtt_box,mqtt_,2);
            field_box(Item::udp,udp_box,udp_,2);
        }
        p.text(x,expanded_ ? 384 : 306,"步兵席位",3);
        for (int i=0;i<4;++i) {
            auto b = seat_box(i,expanded_);
            const auto item = Item(int(Item::red3)+i);
            const bool chosen = seat_ == ids[i];
            p.outline(b,chosen ? hover : active(item) ? card : navy,chosen || active(item) ? mint : edge);
            p.centered(b,b.y+17,seats[i],2,chosen ? mint : ink);
            if (chosen) p.fill({b.x,b.y+b.h-4,b.w,4},mint);
        }
    }
    if (!error_.empty()) p.text(x,514,error_,2,amber);
    else if (!video && seat_) p.text(x,514,"MQTT clientID  /  " + std::to_string(seat_),2,muted);
    const bool train = mode_ == ConnectionMode::training;
    p.fill(connect,pressed_ == Item::connect ? muted : mint);
    p.centered(connect,565,video ? "开始接收" : train ? "进入训练" : "只读连接",3,navy);
    if (focus_ == Item::connect) p.outline({x-4,546,3,72},ink,ink);
    p.text(x,644,video ? "只接收图传，不连接 MQTT" : train ? "模拟器训练  /  身份匹配后启用操作" : "只接收裁判数据和图传，不发送操作",2,muted);
    canvas.finish();
}
}
