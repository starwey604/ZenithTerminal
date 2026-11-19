#include "telemetry.hpp"
#include <iterator>
#include <type_traits>
#include <cmath>

namespace zenith {
void Telemetry::receive(const std::string& topic, const std::string& payload, Clock::time_point now) {
    auto read = [&](auto& dest, size_t index) {
        std::decay_t<decltype(dest)> next;
        if (next.ParseFromString(payload) && !payload.empty()) {
            dest = std::move(next);
            last_[index] = now;
            received_ = true;
        }
    };
    if (topic == topics[0]) {
        const auto old_stage = game_.current_stage(), old_round = game_.current_round();
        read(game_, 0);
        if (old_round != game_.current_round() || old_stage != game_.current_stage()) {
            pending_life_ = false;
            revived_ = {};
            last_[6] = last_[7] = {};
        }
    }
    else if (topic == topics[1]) read(teams_, 1);
    else if (topic == topics[2]) read(robot_, 2);
    else if (topic == topics[3]) read(dynamic_, 3);
    else if (topic == topics[4]) read(logistics_, 4);
    else if (topic == topics[5]) read(selection_, 5);
    else if (topic == topics[6]) read(respawn_, 6);
    else if (topic == topics[7]) {
        rm_client_down::Buff buff;
        if (buff.ParseFromString(payload) && buff.buff_type() == 6 && buff.has_robot_id() &&
            buff.robot_id() == robot_.robot_id()) {
            exchange_ = std::move(buff);
            last_[7] = now;
        }
    }
    if (game_.current_stage() == 4 && last_[6] != Clock::time_point{} && now - last_[6] < std::chrono::seconds(3)) {
        if (respawn_.is_pending_respawn()) pending_life_ = true;
        else if (pending_life_ && respawn_.has_is_pending_respawn() && robot_.alive_state() == 1 &&
                 last_[2] != Clock::time_point{} && now - last_[2] < std::chrono::seconds(3)) {
            revived_ = now;
            pending_life_ = false;
        }
    }
}

core::InfantrySnapshot Telemetry::snapshot(Clock::time_point now) const {
    using namespace std::chrono_literals;
    using core::Stage;
    using core::TelemetryStatus;
    core::InfantrySnapshot s;
    const Stage stages[]{Stage::idle, Stage::preparation, Stage::self_check, Stage::countdown,
                         Stage::live, Stage::settlement};
    s.stage = game_.has_current_stage() && game_.current_stage() < std::size(stages)
            ? stages[game_.current_stage()] : Stage::unknown;
    s.paused = game_.is_paused();
    // Never interpret an absent field as an actual zero (especially a draw).
#define READING(msg, field) ((msg).has_##field() ? static_cast<int>((msg).field()) : -1)
    s.seconds_left = READING(game_, stage_countdown_sec);
    s.current_round = READING(game_, current_round);
    s.total_rounds = READING(game_, total_rounds);
    s.result = READING(game_, game_result);
    s.reason = READING(game_, end_reason);
    s.robot_id = READING(robot_, robot_id);
    s.max_health = READING(robot_, max_health);
    s.max_heat = READING(robot_, max_heat);
    s.max_energy = READING(robot_, max_buffer_energy);
    s.health = READING(dynamic_, current_health);
    s.heat = dynamic_.has_current_heat() ? static_cast<int>(std::lround(dynamic_.current_heat())) : -1;
    s.energy = READING(dynamic_, current_buffer_energy);
    s.ammo = READING(dynamic_, remaining_ammo);
    s.gold = READING(logistics_, remaining_economy);
    auto fresh = [&](size_t index) {
        return last_[index] != Clock::time_point{} && now - last_[index] <= 3s;
    };
    s.supply_known = fresh(7) && exchange_.robot_id() == robot_.robot_id() && exchange_.has_buff_left_time();
    s.supply_available = s.supply_known && exchange_.buff_left_time() > 0;
    if (fresh(5)) {
        s.confirmed_chassis = READING(selection_, chassis);
        s.confirmed_shooter = READING(selection_, shooter);
    }
    if (fresh(2)) s.alive = READING(robot_, alive_state);
    s.respawning = fresh(6) && respawn_.is_pending_respawn();
    if (s.respawning) {
        s.respawn_progress = READING(respawn_, current_respawn_progress);
        s.respawn_total = READING(respawn_, total_respawn_progress);
    }
    // A brief rules hint after the observed transition, not a derived weakness flag.
    s.just_respawned = revived_ != Clock::time_point{} && now - revived_ < 5s && s.alive == 1 && !s.respawning;
    s.red_control = s.blue_control = -1;
    s.red_health.fill(-1);
    s.blue_health.fill(-1);
    if (s.robot_id == 3 || s.robot_id == 103 || s.robot_id == 4 || s.robot_id == 104) {
        const bool blue = s.robot_id > 100;
        (blue ? s.blue_control : s.red_control) = READING(teams_, total_cp_ally);
        (blue ? s.red_control : s.blue_control) = READING(teams_, total_cp_enemy);
        if (teams_.robot_health_size() == 8) {
            const int slots[]{0, s.robot_id % 100 == 4 ? 2 : 1, 3};
            for (int i = 0; i < 3; ++i) {
                s.red_health[i] = teams_.robot_health(slots[i] + (blue ? 4 : 0));
                s.blue_health[i] = teams_.robot_health(slots[i] + (blue ? 0 : 4));
            }
        }
    }
#undef READING
    // Game/dynamic state also arrives while paused. An unchanged value is still fresh.
    const Clock::duration age[]{600ms, 3s, 3s, 300ms};
    bool complete = true, expired = false;
    for (size_t i = 0; i < std::size(age); ++i) {
        if (last_[i] == Clock::time_point{}) complete = false;
        else if (now - last_[i] > age[i]) expired = true;
    }
    s.telemetry = expired ? TelemetryStatus::stale : complete ? TelemetryStatus::fresh :
                  stale_session_ ? TelemetryStatus::stale : TelemetryStatus::waiting;
    if (last_[4] == Clock::time_point{} || now - last_[4] > 3s) s.gold = -1;
    return s;
}
}
