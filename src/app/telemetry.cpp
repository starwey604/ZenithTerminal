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
    if (topic == topics[0]) read(game_, 0);
    else if (topic == topics[1]) read(teams_, 1);
    else if (topic == topics[2]) read(robot_, 2);
    else if (topic == topics[3]) read(dynamic_, 3);
    else if (topic == topics[4]) read(logistics_, 4);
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
    s.supply_available = dynamic_.can_remote_ammo();
    s.supply_known = dynamic_.has_can_remote_ammo();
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
