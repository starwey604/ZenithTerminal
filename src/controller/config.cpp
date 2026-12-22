#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <set>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <unistd.h>
#include <zenith/controller/config.hpp>

namespace zenith::controller {
namespace fs = std::filesystem;
namespace {
constexpr std::array joint_order{0, 2, 1, 3, 4, 5};
void require(bool ok, const std::string &msg) {
    if (!ok)
        throw std::runtime_error("controller config: " + msg);
}
const char *env(const char *key) {
    auto p = std::getenv(key);
    return p && *p ? p : nullptr;
}

// Schema-directed parser: no generic document tree or dependency in the control loop.
class Reader {
    std::istream &in;
    bool take(char c) {
        in >> std::ws;
        if (in.peek() != c)
            return false;
        in.get();
        return true;
    }
    void expect(char c) { require(take(c), std::string("expected ") + c); }

  public:
    explicit Reader(std::istream &input) : in(input) { in.imbue(std::locale::classic()); }
    std::string string() {
        expect('"');
        std::string s;
        char c;
        while (in.get(c) && c != '"') {
            require(static_cast<unsigned char>(c) >= 32, "control character in string");
            if (c == '\\') {
                in.get(c);
                require(c == '"' || c == '\\' || c == '/', "unsupported string escape");
            }
            s += c;
        }
        require(bool(in), "unterminated string");
        return s;
    }
    template <class T> void number(T &v) { require(bool(in >> v), "expected number"); }
    template <class F> void object(F field) {
        expect('{');
        if (take('}'))
            return;
        do {
            auto key = string();
            expect(':');
            field(key);
        } while (take(','));
        expect('}');
    }
    template <class T, class F> void array(T &values, F read) {
        expect('[');
        bool first = true;
        for (auto &v : values) {
            if (!first)
                expect(',');
            first = false;
            read(v);
        }
        expect(']');
    }
    void finish() {
        in >> std::ws;
        require(in.eof(), "trailing input");
    }
};
void read_config(std::istream &file, Config &c) {
    Reader r(file);
    r.object([&](const std::string &k) {
        if (k == "interface_name")
            c.interface_name = r.string();
        else if (k == "rate_hz")
            r.number(c.rate_hz);
        else if (k == "cpu_core")
            r.number(c.cpu_core);
        else if (k == "rt_priority")
            r.number(c.rt_priority);
        else if (k == "inter_motor_wait_us")
            r.number(c.inter_motor_wait_us);
        else if (k == "watchdog_ms")
            r.number(c.watchdog_ms);
        else if (k == "gravity_scale")
            r.number(c.gravity_scale);
        else if (k == "gravity")
            r.array(c.gravity, [&](auto &v) { r.number(v); });
        else if (k == "limits")
            r.object([&](auto key) {
                if (key == "p_max")
                    r.number(c.limits.p_max);
                else if (key == "v_max")
                    r.number(c.limits.v_max);
                else if (key == "t_max")
                    r.number(c.limits.t_max);
                else
                    require(false, "unknown limit " + key);
            });
        else if (k == "motors")
            r.array(c.motors, [&](MotorConfig &m) {
                r.object([&](auto key) {
                    if (key == "id")
                        r.number(m.id);
                    else if (key == "joint_index")
                        r.number(m.joint_index);
                    else if (key == "tx_id")
                        r.number(m.tx_id);
                    else if (key == "rx_id")
                        r.number(m.rx_id);
                    else if (key == "sign")
                        r.number(m.sign);
                    else
                        require(false, "unknown motor field " + key);
                });
            });
        else
            require(false, "unknown field " + k);
    });
    r.finish();
}
} // namespace
Config default_config() {
    Config c;
#ifdef ZT_RK3566_CONTROLLER
    c.cpu_core = 3;
    c.interface_name = "can0";
#else
    c.interface_name = "mock";
#endif
    for (int i = 0; i < 6; ++i)
        c.motors[i] = {i + 1, joint_order[i], i + 1, 0x11 + i, 1};
    return c;
}
void validate(const Config &c) {
    require(!c.interface_name.empty() && c.interface_name.find_first_of("\r\n\t") == std::string::npos,
            "invalid interface name");
    require(c.rate_hz > 0 && c.rate_hz <= 1000000 && c.inter_motor_wait_us > 0, "invalid timing");
    require(c.watchdog_ms > 0, "watchdog_ms must be positive");
    require(c.cpu_core >= -1 && c.rt_priority >= 0 && c.rt_priority <= 99, "invalid thread settings");
    require(std::isfinite(c.gravity_scale), "invalid scale");
    for (double v : c.gravity)
        require(std::isfinite(v), "invalid gravity");
    for (double v : {c.limits.p_max, c.limits.v_max, c.limits.t_max})
        require(v > 0 && std::isfinite(v), "invalid MIT range");
    std::set<int> ids, tx_ids, rx_ids, joints;
    for (const auto &m : c.motors) {
        require(m.id >= 1 && m.id <= 15 && ids.insert(m.id).second, "invalid or duplicate motor id");
        require(m.tx_id >= 0 && m.tx_id <= 0x7ff && tx_ids.insert(m.tx_id).second,
                "invalid or duplicate tx_id");
        require(m.rx_id >= 0 && m.rx_id <= 0x7ff && rx_ids.insert(m.rx_id).second,
                "invalid or duplicate rx_id");
        require(m.joint_index >= 0 && m.joint_index < 6 && joints.insert(m.joint_index).second,
                "invalid or duplicate joint_index");
        require(m.sign == 1 || m.sign == -1, "invalid motor sign");
    }
}
fs::path resolve_default_config_path() {
    if (auto p = env("ZT_CONTROLLER_CONFIG"))
        return p;
    if (fs::exists("./controller.json"))
        return "./controller.json";
    if (fs::exists("/etc/zenith/controller.json"))
        return "/etc/zenith/controller.json";
#ifdef ZT_RK3566_CONTROLLER
    return "/etc/zenith/controller.json";
#else
    return "./controller.json";
#endif
}
Config load_config(fs::path path) {
    Config c = default_config();
    bool required = !path.empty() || env("ZT_CONTROLLER_CONFIG");
    if (path.empty())
        path = resolve_default_config_path();
    if (required || fs::exists(path)) {
        std::ifstream f(path);
        require(bool(f), "cannot open " + path.string());
        read_config(f, c);
    }
    if (auto p = env("ZT_CONTROLLER_IFACE"))
        c.interface_name = p;
    validate(c);
    return c;
}
void save_config(const fs::path &path, const Config &c) {
    validate(c);
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << std::setprecision(17);
    s << "{\n  \"interface_name\": " << std::quoted(c.interface_name)
      << ",\n  \"rate_hz\": " << c.rate_hz << ", \"cpu_core\": " << c.cpu_core
      << ", \"rt_priority\": " << c.rt_priority
      << ",\n  \"inter_motor_wait_us\": " << c.inter_motor_wait_us << ", \"watchdog_ms\": " << c.watchdog_ms
      << ", \"gravity_scale\": " << c.gravity_scale << ",\n  \"gravity\": [" << c.gravity[0] << ", "
      << c.gravity[1] << ", " << c.gravity[2] << "],"
      << "\n  \"limits\": {\"p_max\": " << c.limits.p_max << ", \"v_max\": " << c.limits.v_max
      << ", \"t_max\": " << c.limits.t_max << "},\n  \"motors\": [\n";
    for (auto &m : c.motors) {
        s << "    {\"id\": " << m.id << ", \"tx_id\": " << m.tx_id << ", \"rx_id\": " << m.rx_id
          << ", \"joint_index\": " << m.joint_index << ", \"sign\": " << m.sign
          << "}" << (&m == &c.motors.back() ? "\n" : ",\n");
    }
    s << "  ]\n}\n";
    auto tmp = path.string() + ".XXXXXX";
    auto data = s.str();
    if (path.has_parent_path())
        fs::create_directories(path.parent_path());
    int fd = mkstemp(tmp.data());
    require(fd >= 0, "cannot create file beside " + path.string());
    bool written = write(fd, data.data(), data.size()) == static_cast<ssize_t>(data.size());
    if (close(fd) != 0 || !written || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        require(false, "cannot write " + path.string());
    }
}
} // namespace zenith::controller
