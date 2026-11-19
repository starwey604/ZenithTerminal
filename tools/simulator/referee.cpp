#include "referee.hpp"
#include "../../src/app/yard_camera.hpp"
#include <rm2027/api/messages.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int lengths[]{0, 5, 15, 5, 138, 0};
template<class T, class Fill>
void send(rm2027::Server& server, Fill fill) {
    auto message = std::make_unique<T>();
    fill(*message);
    if (!server.send(std::move(message))) throw std::runtime_error("cannot publish referee message");
}
}
void Referee::reset(double now) {
    *this = Referee{};
    last_ = now;
}
void Referee::operations(double now) {
    reset(now);
    operations_ = true;
    gold_ = 40;
}
void Referee::select(unsigned chassis, unsigned shooter, double now) {
    if (stage_ != 1 || (chassis != 1 && chassis != 2) || (shooter != 1 && shooter != 2)) return;
    next_chassis_ = override_ ? 3 - chassis : chassis;
    next_shooter_ = shooter;
    apply_at_ = now + 1.0;
    std::cout << "LOADOUT requested=" << chassis << '/' << shooter << std::endl;
}
void Referee::toggle_supply() {
    if (stage_ == 4 && !dead_) supply_ = !supply_;
    teams_at_ = 0;
}
void Referee::redeem(unsigned type, unsigned quantity) {
    if (stage_ != 4 || paused_ || dead_ || !supply_ || type != 1 || !quantity ||
        quantity % 10 || quantity > static_cast<unsigned>(gold_)) return;
    gold_ -= quantity;
    credit_ += quantity;
    teams_at_ = robot_at_ = 0;
    std::cout << "EXCHANGE quantity=" << quantity << " balance=" << gold_ << std::endl;
}
void Referee::defeat() {
    if (stage_ != 4 || paused_ || dead_) return;
    dead_ = true;
    revived_ = supply_ = false;
    ++deaths_;
    died_at_ = elapsed_;
    teams_at_ = robot_at_ = 0;
}
int Referee::remaining() const { return std::max(0, (operations_ && stage_ == 1 ? 60 : lengths[stage_]) - static_cast<int>(elapsed_)); }
const char* Referee::phase() const {
    constexpr const char* labels[]{"Idle","Preparation","Self-check","Countdown","Live","Blue wins / referee decision"};
    return labels[stage_];
}
void Referee::advance(double now) {
    if (stage_ == 5) { reset(now); return; }
    next_chassis_ = 0;
    dead_ = false;
    ++stage_;
    elapsed_ = 0;
    last_ = now;
    paused_ = false;
    game_at_ = teams_at_ = robot_at_ = 0;
}
void Referee::pause(double now) {
    if (stage_ != 4) return;
    paused_ = !paused_;
    scripted_pause_ = false;
    last_ = now;
    game_at_ = 0;
}
void Referee::tick(double now) {
    const auto delta = now - last_;
    last_ = now;
    if (next_chassis_ && stage_ == 1 && now >= apply_at_) {
        chassis_ = next_chassis_; shooter_ = next_shooter_;
        next_chassis_ = 0; teams_at_ = 0;
    }
    if (stage_ == 5) return;
    if (paused_) {
        if (scripted_pause_ && now - paused_at_ >= 5) pause(now);
        return;
    }
    const auto previous = elapsed_;
    elapsed_ += delta;
    if (dead_ && elapsed_ - died_at_ >= deaths_ * 5) {
        dead_ = false;
        revived_ = true;
        teams_at_ = robot_at_ = 0;
    }
    if (!operations_ && stage_ == 4 && previous < 5 && elapsed_ >= 5) {
        elapsed_ = 5;
        paused_ = scripted_pause_ = true;
        paused_at_ = now;
    } else if (!remaining()) advance(now);
}
void Referee::publish(rm2027::Server& server, double now) {
    // Use wall time, not frame counts. Never replay a backlog after reconnect.
    const int step = stage_ == 4 ? static_cast<int>(elapsed_) : 0;
    const int health = dead_ ? 0 : revived_ ? max_health()/5 : max_health() - 33 - step % 72;
    if (now >= game_at_) {
        game_at_ = now + .2;
        send<rm2027::GameStatus>(server, [&](auto& m) {
            m.current_round = 2; m.total_rounds = 3;
            m.red_score = 1; m.blue_score = stage_ == 5 ? 1 : 0;
            m.current_stage = stage_; m.stage_countdown_sec = remaining();
            m.stage_elapsed_sec = stage_ == 4 ? 300 - remaining() : static_cast<int>(elapsed_);
            m.is_paused = paused_;
            m.game_result = stage_ == 5 ? 2 : 255;
            m.end_reason = stage_ == 5 ? 7 : 255;
        });
    }
    if (now >= robot_at_) {
        robot_at_ = now + .1;
        send<rm2027::RobotDynamicStatus>(server, [&](auto& m) {
            m.current_health = health; m.current_heat = dead_ ? 0 : 16 + step % 48;
            m.current_buffer_energy = dead_ ? 60 : 50 - step % 24; m.remaining_ammo = 160 + credit_ - (operations_ ? 0 : step);
            m.can_remote_ammo = false;
        });
    }
    if (now >= teams_at_) {
        teams_at_ = now + 1;
        if (server.topicSubscriberCount("CustomByteBlock"))
            send<rm2027::CustomByteBlock>(server, [](auto& m) { m.data = zenith::yard::tag; });
        send<rm2027::RobotStaticStatus>(server, [&](auto& m) {
            m.robot_id = 103; m.max_health = max_health(); m.max_heat = shooter_ == 1 ? 88 : 230; m.max_buffer_energy = 60;
            m.connection_state = 1; m.alive_state = dead_ ? 2 : 1;
            m.performance_system_chassis = chassis_; m.performance_system_shooter = shooter_;
        });
        send<rm2027::GlobalUnitStatus>(server, [&](auto& m) {
            m.total_CP_ally = stage_ == 5 ? 360 : 410 + step;
            m.total_CP_enemy = stage_ == 5 ? 360 : 295 + step;
            m.robot_health = {391, static_cast<unsigned>(health), 0, 373, 281, 242, 0, 263};
        });
        send<rm2027::GlobalLogisticsStatus>(server, [&](auto& m) { m.remaining_economy = gold_; });
        send<rm2027::RobotPerformanceSelectionSync>(server, [&](auto& m) {
            m.chassis = chassis_; m.shooter = shooter_;
        });
        send<rm2027::Buff>(server, [&](auto& m) {
            m.robot_id = 103; m.buff_type = 6;
            m.buff_max_time = 2; m.buff_left_time = supply_ && !dead_ ? 2 : 0;
        });
        send<rm2027::RobotRespawnStatus>(server, [&](auto& m) {
            m.is_pending_respawn = dead_;
            m.total_respawn_progress = deaths_ * 5;
            m.current_respawn_progress = dead_ ? std::min(deaths_*5, int(elapsed_ - died_at_)) : 0;
        });
    }
}
