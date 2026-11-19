#include "referee.hpp"
#include <rm2027/api/messages.h>
#include <algorithm>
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
int Referee::remaining() const { return std::max(0, lengths[stage_] - static_cast<int>(elapsed_)); }
const char* Referee::phase() const {
    constexpr const char* labels[]{"Idle","Preparation","Self-check","Countdown","Live","Blue wins / referee decision"};
    return labels[stage_];
}
void Referee::advance(double now) {
    if (stage_ == 5) { reset(now); return; }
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
    if (stage_ == 5) return;
    if (paused_) {
        if (scripted_pause_ && now - paused_at_ >= 5) pause(now);
        return;
    }
    const auto previous = elapsed_;
    elapsed_ += delta;
    if (stage_ == 4 && previous < 5 && elapsed_ >= 5) {
        elapsed_ = 5;
        paused_ = scripted_pause_ = true;
        paused_at_ = now;
    } else if (!remaining()) advance(now);
}
void Referee::publish(rm2027::Server& server, double now) {
    // Use wall time, not frame counts. Never replay a backlog after reconnect.
    const int step = stage_ == 4 ? static_cast<int>(elapsed_) : 0;
    const int health = 317 - step % 72;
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
            m.current_health = health; m.current_heat = 16 + step % 48;
            m.current_buffer_energy = 50 - step % 24; m.remaining_ammo = 160 - step;
            m.can_remote_ammo = false;
        });
    }
    if (now >= teams_at_) {
        teams_at_ = now + 1;
        send<rm2027::RobotStaticStatus>(server, [](auto& m) {
            m.robot_id = 103; m.max_health = 350; m.max_heat = 88; m.max_buffer_energy = 60;
            m.connection_state = 1; m.alive_state = 1;
        });
        send<rm2027::GlobalUnitStatus>(server, [&](auto& m) {
            m.total_CP_ally = stage_ == 5 ? 360 : 410 + step;
            m.total_CP_enemy = stage_ == 5 ? 360 : 295 + step;
            m.robot_health = {391, static_cast<unsigned>(health), 0, 373, 281, 242, 0, 263};
        });
        send<rm2027::GlobalLogisticsStatus>(server, [](auto& m) { m.remaining_economy = 240; });
    }
}
