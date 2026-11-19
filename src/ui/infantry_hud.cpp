#include <zenith/infantry_hud.hpp>
#include "canvas.hpp"
#include "hud_glyphs.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

namespace zenith::ui {
namespace {
using core::Stage;
constexpr float design_width = 1920, design_height = 1080;

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return x <= px && px < x + w && y <= py && py < y + h; }
};
constexpr Box health{624,362,326,88}, power{970,362,326,88};
constexpr Box cooling{624,521,326,88}, burst{970,521,326,88};
constexpr Box start{624,682,672,68}, supply{1616,962,240,62}, close_supply{1694,838,162,50};
constexpr Box lots[]{{1396,742,135,54},{1550,742,135,54},{1704,742,152,54}};
constexpr Box exchange{1396,838,268,50};
constexpr Box top{36,30,1848,114}, bottom{36,942,1848,102};
constexpr Box video{0,top.y + top.h,design_width,bottom.y - (top.y + top.h)};

struct Color { Uint8 r, g, b; };
constexpr Color navy{10,20,29}, panel{11,22,31}, card{20,39,52}, edge{44,68,83};
constexpr Color ink{236,243,247}, muted{159,182,197}, mint{121,245,204};
constexpr Color red{255,146,148}, blue{143,195,255}, amber{255,205,120};
constexpr Color hover{34,66,74};

const detail::PixelGlyph& glyph_for(Uint32 code) {
    const auto it = std::ranges::lower_bound(detail::pixel_glyphs, code, {}, &detail::PixelGlyph::code);
    if (it != std::end(detail::pixel_glyphs) && it->code == code) return *it;
    return detail::pixel_glyphs['?' - ' ']; // All printable ASCII is present in order.
}

struct Painter {
    detail::Canvas& canvas;
    float sx, sy;
    enum class Align { left, center, right };
    std::vector<SDL_FRect> runs;

    SDL_FRect pixels(Box b) const {
        const float x = std::round(b.x * sx), y = std::round(b.y * sy);
        return {x, y, std::round((b.x + b.w) * sx) - x, std::round((b.y + b.h) * sy) - y};
    }
    void fill(Box b, Color c, Uint8 alpha = 255) {
        const auto r = pixels(b);
        canvas.rect(r.x, r.y, r.w, r.h, c.r, c.g, c.b, alpha);
    }
    void outline(Box b, Color body, Color stroke = edge, Uint8 alpha = 255) {
        fill(b, body, alpha);
        fill({b.x,b.y,b.w,1}, stroke);
        fill({b.x,b.y+b.h-1,b.w,1}, stroke);
        fill({b.x,b.y+1,1,b.h-2}, stroke);
        fill({b.x+b.w-1,b.y+1,1,b.h-2}, stroke);
    }
    void text(float x, float y, std::string_view s, int zoom = 2, Color c = ink, Align align = Align::left) {
        auto walk = [s](auto visit) {
            auto* cursor = s.data();
            auto len = s.size();
            while (const auto code = SDL_StepUTF8(&cursor, &len))
                visit(glyph_for(code));
        };
        if (align != Align::left) {
            int advance = 0;
            walk([&](const auto& glyph) { advance += glyph.advance; });
            x -= advance * zoom / (align == Align::center ? 2.0f : 1.0f);
        }
        runs.clear();
        walk([&](const auto& glyph) {
            for (int i = 0; i < glyph.run_count; ++i) {
                const auto run = detail::pixel_runs[glyph.first_run + i];
                const auto r = pixels({x + run.x * zoom, y + run.y * zoom,
                                       static_cast<float>(run.width * zoom), static_cast<float>(zoom)});
                if (r.w && r.h) runs.push_back(r);
            }
            x += glyph.advance * zoom;
        });
        canvas.glyph_runs(runs, c.r, c.g, c.b);
    }
    void centered(Box b, float y, std::string_view s, int zoom = 2, Color c = ink) {
        text(b.x + b.w / 2, y, s, zoom, c, Align::center);
    }
};

std::string clock_text(int seconds) {
    auto two = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
    return two(seconds / 60) + ":" + two(seconds % 60);
}
const char* stage_name(Stage stage) {
    switch (stage) {
    case Stage::unknown: return "等待裁判";
    case Stage::idle: return "未开始";
    case Stage::self_check: return "裁判自检";
    case Stage::preparation: return "准备阶段";
    case Stage::countdown: return "开局倒计时";
    case Stage::live: return "比赛中";
    case Stage::settlement: return "比赛结束";
    }
    return "";
}
void draw_interrupted(Painter& p) {
    constexpr Box warning{672,878,576,50};
    p.outline(warning,panel,amber);
    p.centered(warning,891,"图传中断 · 保留最后一帧",2,amber);
}
} // namespace

void InfantryHud::move(float x, float y) {
    x_ = x * (design_width / canvas_width);
    y_ = y * (design_height / canvas_height);
}
void InfantryHud::leave() { move(-1, -1); }
bool InfantryHud::over_video() const { return video.contains(x_, y_); }

void InfantryHud::cancel() {
    leave();
    pressed_ = Target::none;
    tab_ = false;
}
bool InfantryHud::stats_visible(Stage stage) const { return stage == Stage::live && tab_; }
bool InfantryHud::supply_visible(Stage stage) const { return stage == Stage::live && supply_; }
bool InfantryHud::escape(Stage stage) {
    const bool was_visible = supply_visible(stage);
    supply_ = false;
    pressed_ = Target::none;
    return was_visible;
}
InfantryHud::Target InfantryHud::hit(Stage stage) const {
    if (stage == Stage::preparation) {
        if (health.contains(x_, y_)) return Target::health;
        if (power.contains(x_, y_)) return Target::power;
        if (cooling.contains(x_, y_)) return Target::cooling;
        if (burst.contains(x_, y_)) return Target::burst;
        if (start.contains(x_, y_)) return Target::start;
    }
    if (stage == Stage::live) {
        if (supply.contains(x_, y_)) return Target::supply;
        if (supply_) {
            if (lots[0].contains(x_,y_)) return Target::lot10;
            if (lots[1].contains(x_,y_)) return Target::lot30;
            if (lots[2].contains(x_,y_)) return Target::lot50;
            if (exchange.contains(x_,y_)) return Target::buy;
        }
        if (supply_ && close_supply.contains(x_, y_)) return Target::close_supply;
    }
    return Target::none;
}
void InfantryHud::mouse(bool down, core::InfantryPractice& round, core::InfantryPractice::Time now) {
    const auto stage = round.snapshot(now).stage;
    if (stage == Stage::live) return mouse_panel(down, stage);
    const auto target = hit(stage);
    if (down) {
        pressed_ = target;
        return;
    }
    if (target == pressed_) {
        switch (target) {
        case Target::health: round.select(core::Chassis::health); break;
        case Target::power: round.select(core::Chassis::power); break;
        case Target::cooling: round.select(core::Launcher::cooling); break;
        case Target::burst: round.select(core::Launcher::burst); break;
        case Target::start: round.start(now); break;
        case Target::supply:
        case Target::close_supply:
        default: break;
        }
    }
    pressed_ = Target::none;
}

void InfantryHud::mouse_panel(bool down, Stage stage) {
    if (stage != Stage::live) return;
    const auto target = hit(stage);
    if (down) pressed_ = target;
    else {
        if (target == pressed_ && target == Target::supply) supply_ = !supply_;
        if (target == pressed_ && target == Target::close_supply) supply_ = false;
        pressed_ = Target::none;
    }
}

bool InfantryHud::can_submit(const core::InfantrySnapshot& s) const {
    if (feedback_ == Feedback::pending || s.telemetry != core::TelemetryStatus::fresh || s.paused)
        return false;
    if (s.stage == Stage::preparation)
        return s.confirmed_chassis > 0 && s.confirmed_shooter > 0 &&
               ((draft_chassis_ && draft_chassis_ != s.confirmed_chassis) ||
                (draft_shooter_ && draft_shooter_ != s.confirmed_shooter));
    return s.stage == Stage::live && s.alive == 1 && !s.respawning && s.supply_available &&
           s.ammo >= 0 && s.gold >= quantity_;
}

MatchCommand InfantryHud::match_mouse(bool down, const core::InfantrySnapshot& s, Time now) {
    const auto target = hit(s.stage);
    if (down) { pressed_ = target; return {}; }
    const auto pressed = pressed_;
    pressed_ = Target::none;
    if (target != pressed) return {};
    if (target == Target::supply || target == Target::close_supply) {
        supply_ = target == Target::supply && !supply_;
        return {};
    }
    if (feedback_ == Feedback::pending) return {};
    switch (target) {
    case Target::health: draft_chassis_ = 1; break;
    case Target::power: draft_chassis_ = 2; break;
    case Target::cooling: draft_shooter_ = 1; break;
    case Target::burst: draft_shooter_ = 2; break;
    case Target::lot10: quantity_ = 10; break;
    case Target::lot30: quantity_ = 30; break;
    case Target::lot50: quantity_ = 50; break;
    case Target::start:
    case Target::buy:
        if (can_submit(s)) {
            feedback_ = Feedback::pending;
            requested_ = now;
            if (target == Target::start) {
                if (!draft_chassis_) draft_chassis_ = s.confirmed_chassis;
                if (!draft_shooter_) draft_shooter_ = s.confirmed_shooter;
                return {MatchCommand::select, draft_chassis_, draft_shooter_};
            }
            previous_gold_ = s.gold;
            previous_ammo_ = s.ammo;
            return {MatchCommand::exchange, 0, 0, quantity_};
        }
        return {};
    default: return {};
    }
    feedback_ = Feedback::idle;
    return {};
}

void InfantryHud::observe(const core::InfantrySnapshot& s, Time now) {
    using namespace std::chrono_literals;
    const auto before = feedback_;
    if (stage_ != s.stage || round_ != s.current_round) {
        stage_ = s.stage;
        round_ = s.current_round;
        feedback_ = Feedback::idle;
        draft_chassis_ = draft_shooter_ = 0;
        quantity_ = 10;
        pressed_ = Target::none;
    } else if (feedback_ == Feedback::pending) {
        if (s.telemetry != core::TelemetryStatus::fresh) feedback_ = Feedback::interrupted;
        else if (stage_ == Stage::preparation) {
            if (s.confirmed_chassis == draft_chassis_ && s.confirmed_shooter == draft_shooter_)
                feedback_ = Feedback::applied;
            else if (now - requested_ >= 4s)
                feedback_ = s.confirmed_chassis > 0 && s.confirmed_shooter > 0 ?
                            Feedback::different : Feedback::unconfirmed;
        } else if (s.gold >= 0 && s.gold <= previous_gold_ - quantity_ && s.ammo > previous_ammo_)
            feedback_ = Feedback::updated;
        else if (now - requested_ >= 4s) feedback_ = Feedback::unconfirmed;
    }
    if (feedback_ != before) ++revision_;
}

void InfantryHud::draw(void* pixels, int width, int height, int pitch, const core::InfantrySnapshot& s,
                       bool video_frozen, PilotView pilot, bool waiting_video) const {
    const bool referee = pilot != PilotView::practice;
    detail::Canvas canvas{pixels, width, height, pitch};
    canvas.pixel_coordinates();
    Painter p{canvas, width / design_width, height / design_height, {}};
    p.runs.reserve(512);
    const auto hovered = hit(s.stage);
    auto button = [&](Box b, Target target, const char* label, bool selected = false, const char* note = nullptr, bool enabled = true) {
        const bool hot = enabled && target == hovered;
        const bool held = hot && target == pressed_;
        const bool primary = enabled && (target == Target::start || target == Target::buy);
        const auto body = held ? mint : hot ? hover : primary ? mint : (selected || !note) ? card : navy;
        const auto border = held || hot || primary || selected ? mint : edge;
        const auto title = held || (primary && !hot) ? navy : selected || hot ? mint : ink;
        p.outline(b, enabled ? body : navy, enabled ? border : edge);
        if (note) {
            if (selected) p.fill({b.x,b.y,4,b.h}, mint);
            p.text(b.x+18,b.y+12,label,3,title);
            p.text(b.x+18,b.y+54,note,2,held ? navy : muted);
        } else {
            const int zoom = primary ? 3 : 2;
            p.centered(b, b.y + std::floor((b.h - 12*zoom)/2), label, zoom, enabled ? title : muted);
        }
    };

    auto number = [](int value) { return value < 0 ? std::string("--") : std::to_string(value); };
    if (waiting_video) p.fill({0,0,design_width,design_height}, navy);
    p.outline(top, navy);
    p.text(60,48,"ZENITH / RMUL 27",2,muted);
    p.text(60,83,referee ? number(s.robot_id) + "  步兵" : "03  步兵",3);
    const bool fresh = s.telemetry == core::TelemetryStatus::fresh;
    p.text(1860,49,!referee ? "本机练习 / 10 倍速" : fresh ? "裁判在线" :
           s.telemetry == core::TelemetryStatus::waiting ? "等待裁判数据" : "裁判遥测过期",
           2,referee && !fresh ? amber : muted,Painter::Align::right);
    const auto signal = video_frozen || waiting_video ? amber : mint;
    p.text(1860,90,waiting_video ? "未收到图传" : video_frozen ? "图传中断" : "图传正常",2,signal,Painter::Align::right);

    constexpr Box red_score{484,30,308,114}, timer{792,30,336,114}, blue_score{1128,30,308,114};
    p.fill(red_score,panel); p.fill({red_score.x,red_score.y,red_score.w,2},red);
    p.fill(blue_score,panel); p.fill({blue_score.x,blue_score.y,blue_score.w,2},blue);
    p.centered(red_score,47,(!referee || (s.robot_id > 0 && s.robot_id < 100)) ? "红方控制度 / 己方" : "红方控制度",2,red);
    p.centered(blue_score,47,s.robot_id > 100 ? "蓝方控制度 / 己方" : "蓝方控制度",2,blue);
    p.centered(red_score,77,number(s.red_control),5);
    p.centered(blue_score,77,number(s.blue_control),5);
    const auto round = referee && s.current_round > 0 ? "第 " + number(s.current_round) + " 局 / " : "";
    p.centered(timer,47,round + (s.paused ? "裁判暂停" : stage_name(s.stage)),2,s.paused ? amber : mint);
    p.centered(timer,77,s.seconds_left < 0 || (!referee && s.stage == Stage::preparation) ? "--:--" : clock_text(s.seconds_left),5);
    // During play, the video center is left clear except for the reticle.
    if (s.stage == Stage::live && !waiting_video && !s.respawning && s.alive != 2) {
        p.fill({929,539,19,2},mint,200);
        p.fill({972,539,19,2},mint,200);
        p.fill({959,509,2,19},mint,200);
        p.fill({959,552,2,19},mint,200);
        p.fill({959,539,2,2},ink,230);
    }

    p.outline(bottom,navy);
    auto meter = [&](float x, const char* label, int value, int max, Color accent) {
        p.text(x,954,label,2,muted);
        auto reading = number(value);
        if (max > 0) reading += "/" + std::to_string(max);
        p.text(x,985,reading,3);
        if (max > 0 && value >= 0) {
            p.fill({x,1027,202,3},edge);
            p.fill({x,1027,202.f * std::clamp(static_cast<float>(value)/max,0.f,1.f),3},accent);
        }
    };
    meter(60,"血量",s.health,s.max_health,mint);
    meter(327,"射击热量",s.heat,s.max_heat,amber);
    meter(594,"缓冲能量 / J",s.energy,s.max_energy,blue);
    meter(861,"允许发弹量 / 发",s.ammo,0,ink);
    p.fill({1205,959,2,66},edge);
    if (s.stage == Stage::live) {
        p.text(1240,referee ? 962 : 981,"按住 Tab  查看队伍血量",2,stats_visible(s.stage) ? mint : muted);
        if (referee) p.text(1240,1000,pilot == PilotView::driving ? "WASD / 鼠标转向" :
                   pilot == PilotView::offline ? "控制未连接" : pilot == PilotView::panel ? "面板操作" :
                   s.respawning || s.alive == 2 ? "驾驶已释放" : waiting_video ? "等待图传" : "点击画面开始驾驶",2,muted);
        button(supply,Target::supply,referee ? "B  查看补给" : "查看补给",supply_visible(s.stage));
    } else if (!referee) {
        const auto chassis = s.chassis == core::Chassis::health ? "血量优先" : "功率优先";
        const auto launcher = s.launcher == core::Launcher::cooling ? "冷却优先" : "爆发优先";
        p.text(1240,981,std::string(chassis) + " / " + launcher,2,muted);
    }

    if (s.stage == Stage::preparation) {
        const auto chassis = referee ? (draft_chassis_ ? draft_chassis_ : s.confirmed_chassis)
                                     : s.chassis == core::Chassis::health ? 1 : 2;
        const auto shooter = referee ? (draft_shooter_ ? draft_shooter_ : s.confirmed_shooter)
                                     : s.launcher == core::Launcher::cooling ? 1 : 2;
        constexpr Box choices{592,209,736,656};
        p.outline(choices,panel);
        p.fill({592,209,736,3},mint);
        p.text(624,236,"赛前选择",4);
        p.fill({624,307,672,1},edge);
        p.text(624,325,"底盘 Chassis",2,muted);
        button(health,Target::health,"血量优先",chassis == 1,"血量 350 / 功率 75 W");
        button(power,Target::power,"功率优先",chassis == 2,"血量 300 / 功率 90 W");
        p.text(624,481,"发射机构",2,muted);
        button(cooling,Target::cooling,"冷却优先",shooter == 1,"上限 88 / 冷却 24/秒");
        button(burst,Target::burst,"爆发优先",shooter == 2,"上限 230 / 冷却 14/秒");
        p.fill({624,644,672,1},edge);
        button(start,Target::start,!referee ? "确认并开始" : feedback_ == Feedback::pending ? "等待裁判回读" :
               "提交选择",false,nullptr,!referee || can_submit(s));
        if (referee) {
            const char* ch = s.confirmed_chassis == 1 ? "血量优先" : s.confirmed_chassis == 2 ? "功率优先" : "--";
            const char* sh = s.confirmed_shooter == 1 ? "冷却优先" : s.confirmed_shooter == 2 ? "爆发优先" : "--";
            p.centered(choices,770,std::string("裁判当前：") + ch + " / " + sh,2,mint);
            const char* note = feedback_ == Feedback::applied ? "选择已同步" :
                feedback_ == Feedback::different ? "回读与所选不同，以裁判为准" :
                feedback_ == Feedback::unconfirmed ? "未收到有效回读" :
                feedback_ == Feedback::interrupted ? "连接中断，请核对裁判回读" : "比赛由裁判开始";
            p.centered(choices,816,note,2,muted);
        } else p.centered(choices,784,"开始后无法更改配置",2,muted);
    } else if (s.stage == Stage::countdown) {
        constexpr Box countdown{710,392,500,262};
        p.outline(countdown,panel);
        p.fill({countdown.x,countdown.y,countdown.w,3},mint);
        p.centered(countdown,420,"比赛即将开始",3);
        p.centered(countdown,476,number(s.seconds_left),9,mint);
        p.centered(countdown,609,"配置已锁定",2,muted);
    } else if (s.stage == Stage::settlement) {
        constexpr Box result{620,357,680,318};
        const bool red_win = referee ? s.result == 1 : s.red_control > s.blue_control,
                   blue_win = referee ? s.result == 2 : s.blue_control > s.red_control;
        const auto winner_color = red_win ? red : blue_win ? blue : mint;
        p.outline(result,panel);
        p.fill({result.x,result.y,result.w,3},winner_color);
        p.centered(result,389,referee ? "裁判结算" : "练习结算",3,muted);
        p.centered(result,445,red_win ? "红方获胜" : blue_win ? "蓝方获胜" : referee && s.result != 0 ? "结果待定" : "平局",5,winner_color);
        p.centered(result,536,"控制度 " + number(s.red_control) + " / " + number(s.blue_control),3);
        const char* reasons[]{"原因未提供","基地被摧毁","控制度","全队总攻击伤害","全队机器人总剩余血量",
                              "平局","异常终止","主裁判手动判定胜负"};
        p.centered(result,616,referee ? reasons[s.reason >= 1 && s.reason <= 7 ? s.reason : 0] : "按 Esc 退出",2,muted);
    }

    if (stats_visible(s.stage)) {
        p.outline({36,178,396,266},panel,edge,246);
        p.fill({36,178,396,2},mint);
        p.text(57,193,"队伍血量",3);
        constexpr float red_column = 289, blue_column = 380;
        const auto centered = Painter::Align::center;
        p.text(red_column,239,"红方",2,red,centered);
        p.text(blue_column,239,"蓝方",2,blue,centered);
        const char* roles[]{"01  重装", "03  步兵", "07  哨兵"};
        for (int i = 0; i < 3; ++i) {
            const float y = 274.f+37*i;
            if (i == 1) p.fill({50,y-4,368,32},card);
            p.text(57,y,(i == 1 && s.robot_id % 100 == 4) ? "04  步兵" : roles[i]);
            p.text(red_column,y,number(s.red_health[i]),2,ink,centered);
            p.text(blue_column,y,number(s.blue_health[i]),2,ink,centered);
        }
        p.text(57,400,"松开 Tab 收起",2,muted);
    }
    if (supply_visible(s.stage)) {
        p.outline({1368,608,516,304},panel,edge,246);
        p.fill({1368,608,516,2},mint);
        p.text(1396,627,"补给 / 17 mm",3);
        p.text(1396,685,"队伍金币 " + number(s.gold),2);
        p.text(1628,685,"10 金币 / 10 发",2,muted);
        if (referee) {
            button(lots[0],Target::lot10,"10 发",quantity_ == 10);
            button(lots[1],Target::lot30,"30 发",quantity_ == 30);
            button(lots[2],Target::lot50,"50 发",quantity_ == 50);
            const char* info = feedback_ == Feedback::pending ? "等待余额和余量更新" :
                feedback_ == Feedback::updated ? "余额和余量已更新" :
                feedback_ == Feedback::unconfirmed ? "未确认，请核对余额和余量" :
                feedback_ == Feedback::interrupted ? "连接中断，请核对余量" :
                s.telemetry != core::TelemetryStatus::fresh ? "等待最新裁判数据" :
                s.respawning || s.alive != 1 ? "未处于存活状态" : s.paused ? "比赛暂停" :
                !s.supply_available ? "需要己方补给区资格" : s.gold < 0 ? "余额未知" :
                s.gold < quantity_ ? "金币不足" : "可兑换";
            p.text(1396,804,info,2,can_submit(s) ? mint : amber);
            button(exchange,Target::buy,"确认兑换",false,nullptr,can_submit(s));
        } else {
            p.text(1396,781,s.supply_available ? "可在此处补给" : "进入补给区后可兑换",2,muted);
            p.text(1396,852,"仅查看",2,muted);
        }
        button(close_supply,Target::close_supply,"关闭");
    }
    if (referee && s.stage == Stage::live && (s.respawning || s.alive == 2 || s.just_respawned)) {
        constexpr Box life{602,702,716,104};
        p.outline(life,panel,amber);
        if (s.just_respawned) {
            p.centered(life,716,"已自动复活",3,mint);
            p.centered(life,765,"复活后虚弱，返回己方补给区可解除",2);
        } else {
            p.centered(life,718,"等待自动复活   " + number(s.respawn_progress) + " / " + number(s.respawn_total),3);
            p.fill({632,778,656,6},edge);
            if (s.respawn_total > 0 && s.respawn_progress >= 0)
                p.fill({632,778,656 * std::clamp(float(s.respawn_progress)/s.respawn_total,0.f,1.f),6},mint);
        }
    }
    if (waiting_video) {
        const float y = s.stage == Stage::preparation || s.stage == Stage::countdown || s.stage == Stage::settlement ? 884 : 515;
        p.text(960,y,"未收到图传",3,amber,Painter::Align::center);
    } else if (video_frozen) draw_interrupted(p);
    canvas.finish();
}
} // namespace zenith::ui
