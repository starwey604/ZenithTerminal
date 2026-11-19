#pragma once
#include <cstdint>
#include <string>
#include <string_view>
union SDL_Event;

namespace zenith::ui {
struct ConnectionSettings {
    std::string server;
    std::uint16_t mqtt_port, video_port;
    int robot_id;
    bool training() const { return server == "127.0.0.1"; }
};

class ConnectionPage {
public:
    enum class Result { editing, connect, quit };
    Result handle(const SDL_Event&);
    bool editing_text() const;
    void draw(void* argb, int pitch) const; // 1280 x 720 logical surface
    const ConnectionSettings& connection() const { return settings_; }
    void reopen(std::string error = {});

private:
    enum class Item { none, ip, ports, mqtt, udp, red3, red4, blue3, blue4, connect };
    Item focus_{Item::ip}, pressed_{Item::none}, hover_{Item::none};
    bool expanded_{};
    std::string ip_{"192.168.12.1"}, mqtt_{"3333"}, udp_{"3334"};
    std::size_t cursor_{ip_.size()}, anchor_{};
    int seat_{};
    std::string error_;
    ConnectionSettings settings_{};

    Item hit(float x, float y) const;
    void focus(Item which);
    std::string* field();
    int seat() const { return seat_ ? seat_ : ip_ == "127.0.0.1" ? 103 : 0; }
    void replace(std::string_view text);
    Result activate(Item which);
};
}
