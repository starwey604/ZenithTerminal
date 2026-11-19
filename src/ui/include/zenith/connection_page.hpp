#pragma once
#include <cstdint>
#include <string>
#include <string_view>
union SDL_Event;

namespace zenith::ui {
enum class ConnectionMode { competition, training, video };
struct ConnectionSettings {
    std::string server;
    std::uint16_t mqtt_port, video_port;
    int robot_id;
    ConnectionMode mode{ConnectionMode::competition};
};

class ConnectionPage {
public:
    enum class Result { editing, connect, quit };
    Result handle(const SDL_Event&);
    bool editing_text() const;
    void draw(void* argb, int width, int height, int pitch) const; // events use 1280 x 720 coordinates
    const ConnectionSettings& connection() const { return settings_; }
    void reopen(std::string error = {});

private:
    enum class Item { none, competition, training, video, ip, ports, mqtt, udp, red3, red4, blue3, blue4, connect };
    Item focus_{Item::ip}, pressed_{Item::none}, hover_{Item::none};
    bool expanded_{};
    std::string ip_{"192.168.12.1"}, mqtt_{"3333"}, udp_{"3334"};
    std::size_t cursor_{ip_.size()}, anchor_{};
    ConnectionMode mode_{ConnectionMode::competition};
    int seat_{};
    std::string error_;
    ConnectionSettings settings_{};

    Item hit(float x, float y) const;
    void focus(Item which);
    std::string* field();
    bool visible(Item which) const;
    void replace(std::string_view text);
    Result activate(Item which);
};
}
