#include "scene.hpp"
#include "../../src/app/yard_camera.hpp"
#include "rm2027_client_up.pb.h"
#include "referee.hpp"
#include <future>
#include <rm2027/api/messages.h>
#include <rm2027/api/server.h>
#include <rm2027/video/video_sender.h>

#include <arpa/inet.h>
#include <charconv>
#include <csignal>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }
struct Input {
    std::uint32_t keys{};
    double dx{}, dy{};
};
class Controls {
    std::mutex mutex;
    Input pending;

  public:
    void receive(const rm2027::KeyboardMouseControl& message) {
        std::lock_guard lock(mutex);
        pending.keys = message.keyboard_value;
        pending.dx += message.mouse_x;
        pending.dy += message.mouse_y;
    }
    Input sample() {
        std::lock_guard lock(mutex);
        return {pending.keys, std::exchange(pending.dx, 0.), std::exchange(pending.dy, 0.)};
    }
    void release() {
        std::lock_guard lock(mutex);
        pending = {};
    }
};
int number(std::string_view s, int min, int max) {
    int n = 0;
    auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (ec != std::errc{} || ptr != s.data() + s.size() || n < min || n > max)
        throw std::runtime_error("invalid number: " + std::string(s));
    return n;
}
// Render textures have bottom-up RGBA rows; VideoSender takes top-down BGR24.
void read_bgr(Texture2D texture, std::vector<std::uint8_t>& out) {
    Image im = LoadImageFromTexture(texture);
    if (!im.data)
        throw std::runtime_error("camera texture readback failed");
    auto* pixels = static_cast<const Color*>(im.data);
    for (int y = 0; y < im.height; ++y) {
        const Color* src = pixels + (im.height - 1 - y) * im.width;
        auto* dst = out.data() + y * im.width * 3;
        for (int x = 0; x < im.width; ++x) {
            dst[3 * x] = src[x].b;
            dst[3 * x + 1] = src[x].g;
            dst[3 * x + 2] = src[x].r;
        }
    }
    UnloadImage(im);
}
int run(int argc, char** argv) {
    constexpr int width = 1920, height = 1080, view_w = 960, view_h = 540;
    int fps = 60, frames = 0, control_port = 3333, video_port = 3334;
    std::string mqtt_bind = "127.0.0.1", video_target = "127.0.0.1";
    bool video = true;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--wait-video") { video = false; continue; }
        if (arg == "--help") {
            std::cout << "zenith_simulator [--fps 1..60] [--frames N] "
                         "[--control-port N] [--video-port N] [--wait-video]\n"
                         "[--mqtt-bind IPv4] [--video-target IPv4] (default: loopback). Esc closes "
                         "the monitor.\n";
            return 0;
        }
        if (i + 1 == argc)
            throw std::runtime_error("missing value for " + std::string(arg));
        std::string_view v = argv[++i];
        if (arg == "--mqtt-bind" || arg == "--video-target") {
            auto& address = arg == "--mqtt-bind" ? mqtt_bind : video_target;
            address = v;
            in_addr ip{};
            if (inet_pton(AF_INET, address.c_str(), &ip) != 1) throw std::runtime_error("invalid IPv4: " + address);
        } else if (arg == "--fps")
            fps = number(v, 1, 60);
        else if (arg == "--frames")
            frames = number(v, 0, 2147483647);
        else if (arg == "--control-port")
            control_port = number(v, 1, 65535);
        else if (arg == "--video-port")
            video_port = number(v, 1, 65535);
        else
            throw std::runtime_error("unknown argument: " + std::string(arg));
    }

    struct Request { enum Kind { select, exchange } kind; unsigned a, b; };
    std::vector<Request> requests;
    std::mutex request_mutex;
    Controls controls;
    rm2027::Server server(
        {.host = mqtt_bind, .port = static_cast<uint16_t>(control_port), .logMessages = false});
    server.on<rm2027::KeyboardMouseControl>([&](auto message) { controls.receive(*message); });
    server.on<rm2027::CustomControl>([&](auto message) {
        std::string_view data = message->data;
        if (!data.starts_with(zenith::yard::tag)) return;
        data.remove_prefix(sizeof(zenith::yard::tag) - 1);
        rm_client_up::KeyboardMouseControl camera;
        if (!camera.ParseFromArray(data.data(), static_cast<int>(data.size()))) return;
        rm2027::KeyboardMouseControl motion;
        motion.keyboard_value = camera.keyboard_value() & 15;
        motion.mouse_x = camera.mouse_x(); motion.mouse_y = camera.mouse_y();
        controls.receive(motion);
    });
    server.on<rm2027::RobotPerformanceSelectionCommand>([&](auto m) {
        std::lock_guard lock(request_mutex);
        requests.push_back({Request::select,m->chassis,m->shooter});
    });
    server.on<rm2027::CommonCommand>([&](auto m) {
        std::lock_guard lock(request_mutex);
        requests.push_back({Request::exchange,m->cmd_type,m->param});
    });
    server.onClientDisconnected([&](const auto&) { controls.release(); });
    std::string error;
    if (!server.start(&error))
        throw std::runtime_error(error);

    rm2027::VideoSenderOptions options;
    options.targetHost = video_target;
    options.targetPort = video_port;
    options.encoder.width = width;
    options.encoder.height = height;
    options.encoder.fps = fps;
    options.encoder.gopSize = fps;
    // Match BUAA's swscale default RGB -> limited YUV (601), including HEVC VUI.
    options.encoder.extraX265Params = "colormatrix=smpte170m:range=limited";
    rm2027::VideoSender tx(options);
    if (!tx.start(&error))
        throw std::runtime_error(error);

    SetTraceLogLevel(LOG_WARNING);
    InitWindow(view_w, view_h + 112, "Zenith Simulator | Camera monitor");
    if (!IsWindowReady())
        throw std::runtime_error("cannot open desktop window");
    struct WindowGuard {
        ~WindowGuard() { CloseWindow(); }
    } window;
    auto target = LoadRenderTexture(width, height);
    if (!IsRenderTextureValid(target))
        throw std::runtime_error("cannot create camera render texture");
    struct TargetGuard {
        RenderTexture2D t;
        ~TargetGuard() { UnloadRenderTexture(t); }
    } guard{target};
    SetTextureFilter(target.texture, TEXTURE_FILTER_BILINEAR);
    SetTargetFPS(fps);
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    CameraRig rig;
    std::vector<std::uint8_t> bgr(width * height * 3);
    std::cout << "SIM READY MQTT " << mqtt_bind << ":" << control_port << " / UDP " << video_target << ":" << video_port << " / " << width
              << "x" << height << " @ " << fps << " target\n"
              << std::flush;
    Referee referee;
    referee.reset(GetTime());
    std::future<void> stopping_mqtt;
    bool mqtt = true;
    unsigned sent = 0;
    while (!stopping && !WindowShouldClose() && (!frames || sent < static_cast<unsigned>(frames))) {
        const double now = GetTime();
        referee.tick(now);
        std::vector<Request> pending;
        {
            std::lock_guard lock(request_mutex);
            pending.swap(requests);
        }
        for (const auto& req : pending) {
            if (!mqtt) break;
            if (req.kind == Request::select) referee.select(req.a,req.b,now);
            else referee.redeem(req.a,req.b);
        }
        if (IsKeyPressed(KEY_F2)) referee.operations(now);
        if (IsKeyPressed(KEY_L)) referee.change_readback();
        if (IsKeyPressed(KEY_G)) referee.toggle_supply();
        if (IsKeyPressed(KEY_K)) referee.defeat();
        if (IsKeyPressed(KEY_N)) referee.advance(now);
        if (IsKeyPressed(KEY_P)) referee.pause(now);
        if (IsKeyPressed(KEY_V)) video = !video;
        if (stopping_mqtt.valid() && stopping_mqtt.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            stopping_mqtt.get();
        if (IsKeyPressed(KEY_M) && !stopping_mqtt.valid()) {
            if (mqtt) {
                controls.release();
                // The broker joins its keepalive thread; never block the camera on it.
                stopping_mqtt = std::async(std::launch::async, [&server] { server.stop(); });
            } else if (!server.start(&error)) throw std::runtime_error(error);
            mqtt = !mqtt;
        }
        if (mqtt) referee.publish(server, now);
        auto in = mqtt ? controls.sample() : Input{};
        rig.advance(in.keys, in.dx, in.dy, GetFrameTime());
        BeginTextureMode(target);
        draw_yard(rig.camera());
        EndTextureMode();
        if (video) {
            read_bgr(target.texture, bgr);
            if (!tx.sendFrame(bgr.data(), width, height, width * 3, &error))
                throw std::runtime_error(error);
            ++sent;
        }

        BeginDrawing();
        ClearBackground({26, 41, 45, 255});
        DrawTexturePro(target.texture, {0, 0, width, -height}, {0, 0, view_w, view_h}, {0, 0}, 0, WHITE);
        DrawText(TextFormat("BLUE 103  /  ROUND 2    %s   %02d:%02d %s", referee.phase(),
                            referee.remaining()/60, referee.remaining()%60, referee.paused() ? "PAUSED" : ""),
                 16, view_h + 8, 20, RAYWHITE);
        DrawText(TextFormat("N  Next phase     P  Pause/resume     M  MQTT: %s     V  Video: %s     /     %d FPS",
                            mqtt ? "ON" : "OFF", video ? "ON" : "OFF", GetFPS()),
                 16, view_h + 46, 18, {151, 202, 188, 255});
        DrawText(TextFormat("F2  Operations drill     L  Override: %s     G  Supply zone: %s     K  Respawn drill",
                            referee.override_selection() ? "ON" : "OFF", referee.in_supply() ? "IN" : "OUT"),
                 16, view_h + 78, 18, {151, 202, 188, 255});
        EndDrawing();
    }
    if (!tx.flush(&error))
        throw std::runtime_error(error);
    std::cout << "SIM STOP frames=" << sent << " input_messages=" << server.receivedCount() << '\n';
    return 0;
}
} // namespace
int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "SIM FAIL: " << e.what() << '\n';
        return 1;
    }
}
