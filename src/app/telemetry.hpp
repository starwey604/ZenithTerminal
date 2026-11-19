#pragma once
#include <array>
#include <chrono>
#include <string>
#include <zenith/infantry.hpp>
#include "rm2027_client_down.pb.h"

namespace zenith {
// Each periodic topic is a snapshot. Preserve field presence and relative team
// order until the local robot's identity is known, regardless of arrival order.
class Telemetry {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::array topics{"GameStatus", "GlobalUnitStatus", "RobotStaticStatus",
                                       "RobotDynamicStatus", "GlobalLogisticsStatus",
                                       "RobotPerformanceSelectionSync", "RobotRespawnStatus", "Buff"};
    void receive(const std::string& topic, const std::string& payload, Clock::time_point now);
    bool matches_seat(int id) const {
        return last_[2] != Clock::time_point{} && robot_.has_robot_id() && robot_.robot_id() == static_cast<unsigned>(id);
    }
    void disconnected() {
        last_.fill({});
        stale_session_ = received_;
        pending_life_ = false;
        revived_ = {};
    }
    core::InfantrySnapshot snapshot(Clock::time_point now) const;
private:
    std::array<Clock::time_point, topics.size()> last_{};
    rm_client_down::GameStatus game_;
    rm_client_down::GlobalUnitStatus teams_;
    rm_client_down::RobotStaticStatus robot_;
    rm_client_down::RobotDynamicStatus dynamic_;
    rm_client_down::GlobalLogisticsStatus logistics_;
    rm_client_down::RobotPerformanceSelectionSync selection_;
    rm_client_down::RobotRespawnStatus respawn_;
    rm_client_down::Buff exchange_;
    bool pending_life_{};
    Clock::time_point revived_{};
    bool received_{}, stale_session_{};
};
}
