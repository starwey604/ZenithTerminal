#include "telemetry.hpp"
#include <stdexcept>
using namespace std::chrono_literals;
using namespace rm_client_down;
using zenith::Telemetry;
using zenith::core::Stage;
using zenith::core::TelemetryStatus;

int main() {
    auto check = [](bool ok, const char* what) { if (!ok) throw std::runtime_error(what); };
    Telemetry t;
    auto now = Telemetry::Clock::now();
    auto put = [&](auto& message) { t.receive(message.GetDescriptor()->name(), message.SerializeAsString(), now); };
    auto read = [&] { return t.snapshot(now); };
    check(read().telemetry == TelemetryStatus::waiting && read().stage == Stage::unknown, "no referee yet");
    GlobalUnitStatus teams;
    for (unsigned hp : {391, 312, 0, 373, 281, 242, 0, 263}) teams.add_robot_health(hp);
    teams.set_total_cp_ally(415); teams.set_total_cp_enemy(300);
    put(teams);
    check(read().red_control == -1 && read().blue_control == -1, "cannot assign teams without identity");
    RobotStaticStatus robot;
    robot.set_robot_id(103); put(robot);
    RobotDynamicStatus dynamic;
    dynamic.set_current_health(312); dynamic.set_current_heat(0); put(dynamic);
    GameStatus game;
    game.set_current_round(2); game.set_current_stage(4); game.set_stage_countdown_sec(133);
    game.set_is_paused(true); put(game);
    auto blue = read();
    check(blue.current_round == 2 && blue.health == 312 && blue.heat == 0 && blue.ammo == -1, "zero vs absent");
    check(blue.red_health == std::array{281,242,263} && blue.blue_health == std::array{391,312,373}
          && blue.blue_control == 415 && blue.red_control == 300, "blue team mapping");
    for (int i = 0; i < 10; ++i) {
        now += 200ms; put(game); put(dynamic);
        check(read().paused && read().seconds_left == 133 && read().telemetry == TelemetryStatus::fresh,
              "pause is not loss of telemetry");
    }
    t.disconnected();
    check(read().telemetry == TelemetryStatus::stale && read().health == 312, "retain last known data");
    put(game);
    check(read().telemetry == TelemetryStatus::stale, "one packet cannot refresh other topics");
    robot.set_robot_id(3); put(robot); put(teams); put(dynamic);
    check(read().telemetry == TelemetryStatus::fresh && read().red_health == blue.blue_health, "red team mapping");
    now += 700ms; put(dynamic);
    check(read().telemetry == TelemetryStatus::stale, "silent clock while MQTT still connected");
    teams.set_total_cp_enemy(415); put(teams);
    game.set_current_stage(5); game.clear_game_result(); put(game);
    check(read().result == -1, "missing result is not a draw");
    game.set_game_result(2); game.set_end_reason(7); put(game);
    auto final = read();
    check(final.stage == Stage::settlement && final.result == 2 && final.reason == 7 &&
          final.red_control == final.blue_control, "official verdict");
}
