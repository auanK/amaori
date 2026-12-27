#include "desktop.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

namespace amaori {
namespace {
bool is_image(const std::filesystem::path& path) {
    auto ext = path.extension().string();
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg";
}

std::string format_size(std::uintmax_t bytes) {
    char buf[32];
    if (bytes >= 1024ULL * 1024 * 1024)
        std::snprintf(buf, sizeof(buf), "%.1f GB", double(bytes) / (1024.0 * 1024 * 1024));
    else if (bytes >= 1024ULL * 1024)
        std::snprintf(buf, sizeof(buf), "%.1f MB", double(bytes) / (1024.0 * 1024));
    else if (bytes >= 1024ULL)
        std::snprintf(buf, sizeof(buf), "%llu KB", static_cast<unsigned long long>(bytes / 1024));
    else
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    return buf;
}

int read_sys_int(const char* path, int fallback) {
    FILE* f = std::fopen(path, "r");
    if (!f)
        return fallback;
    int val = fallback;
    if (std::fscanf(f, "%d", &val) != 1)
        val = fallback;
    std::fclose(f);
    return val;
}

void write_sys_int(const char* path, int value) {
    FILE* f = std::fopen(path, "w");
    if (!f)
        return;
    std::fprintf(f, "%d\n", value);
    std::fclose(f);
}
} // namespace

void Desktop::load_settings(const std::filesystem::path& file) {
    settings_path = file;
    std::ifstream input(file);
    if (!input)
        return;
    const auto data = nlohmann::json::parse(input, nullptr, false);
    if (!data.is_object())
        return;
    if (auto it = data.find("theme"); it != data.end() && it->is_number_integer()) {
        int value = it->get<int>();
        if (value >= 0 && value < static_cast<int>(themes.size()))
            theme = value;
    }
    if (auto it = data.find("portuguese"); it != data.end() && it->is_boolean())
        portuguese = it->get<bool>();
    if (auto it = data.find("wallpaper"); it != data.end() && it->is_string())
        wallpaper = it->get<std::string>();
    if (auto it = data.find("flip_screen"); it != data.end() && it->is_boolean())
        flip_screen = it->get<bool>();
    if (auto it = data.find("ui_sounds"); it != data.end() && it->is_boolean())
        ui_sounds = it->get<bool>();
}

void Desktop::save_settings() const {
    if (settings_path.empty())
        return;
    std::error_code error;
    if (settings_path.has_parent_path())
        std::filesystem::create_directories(settings_path.parent_path(), error);
    if (error)
        return;
    auto temporary = settings_path;
    temporary += ".tmp";
    std::ofstream output(temporary);
    if (!output)
        return;
    nlohmann::json data{{"theme", theme},
                        {"portuguese", portuguese},
                        {"wallpaper", wallpaper},
                        {"flip_screen", flip_screen},
                        {"ui_sounds", ui_sounds}};
    output << data.dump(4) << '\n';
    output.close();
    if (!output)
        return;
    std::filesystem::rename(temporary, settings_path, error);
}

void Desktop::open_browser(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::error_code error;
    auto target = fs::weakly_canonical(dir, error);
    if (error || !fs::is_directory(target, error))
        target = fs::current_path(error);
    browser = true;
    browser_dir = target;
    browser_entries.clear();
    browser_selected = 0;
    browser_top = 0;
    if (target.has_parent_path() && target.parent_path() != target)
        browser_entries.push_back({"..", "", target.parent_path(), FileEntry::Kind::Parent});
    std::vector<FileEntry> dirs, files;
    for (fs::directory_iterator it(target, error), end; !error && it != end;
         it.increment(error)) {
        auto name_u8 = it->path().filename().u8string();
        std::string name(name_u8.begin(), name_u8.end());
        if (name.empty() || name[0] == '.')
            continue;
        std::error_code st;
        if (it->is_directory(st)) {
            dirs.push_back({name, "", it->path(), FileEntry::Kind::Dir});
        } else if (it->is_regular_file(st) && is_image(it->path())) {
            auto sz = it->file_size(st);
            files.push_back({name, st ? "" : format_size(sz), it->path(), FileEntry::Kind::Image});
        }
    }
    auto by_label = [](const FileEntry& a, const FileEntry& b) {
        return a.label < b.label;
    };
    std::ranges::sort(dirs, by_label);
    std::ranges::sort(files, by_label);
    browser_entries.insert(browser_entries.end(), dirs.begin(), dirs.end());
    browser_entries.insert(browser_entries.end(), files.begin(), files.end());
}

void Desktop::refresh_system_info() {
    const int max_b = std::max(16, read_sys_int("/sys/class/backlight/backlight/max_brightness", 160));
    const int cur_b = read_sys_int("/sys/class/backlight/backlight/brightness", -1);
    if (cur_b >= 0)
        sys_brightness = std::clamp((cur_b * 100 + max_b / 2) / max_b, 5, 100);
    const int cur_v = read_sys_int("/var/lib/amaori-volume", -1);
    if (cur_v >= 0)
        sys_volume = std::clamp(cur_v, 0, 100);
    sys_usb_peripheral = false;
    if (std::ifstream dm("/proc/device-tree/usb@ff300000/dr_mode"); dm) {
        std::string mode;
        std::getline(dm, mode, '\0');
        sys_usb_peripheral = (mode == "peripheral");
    }
    refresh_wifi_status();
}

namespace {
#ifndef _WIN32
std::string run_capture(const char* cmd) {
    std::string out;
    FILE* p = popen(cmd, "r");
    if (!p)
        return out;
    char buf[256];
    while (std::fgets(buf, sizeof(buf), p))
        out += buf;
    pclose(p);
    return out;
}

int run_argv(std::initializer_list<const char*> args) {
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        std::vector<char*> argv;
        for (const char* a : args)
            argv.push_back(const_cast<char*>(a));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    if (pid > 0) {
        int st = 0;
        waitpid(pid, &st, 0);
        return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }
    return -1;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
        ++i;
    return s.substr(i);
}

std::string escape_wpa(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '"')
            out.push_back('\\');
        out.push_back(c);
    }
    return out;
}
#endif

constexpr std::array<std::array<std::array<char, 10>, 4>, 3> osk_pages = {{
    {{
        {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'},
        {'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p'},
        {'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', '-'},
        {'z', 'x', 'c', 'v', 'b', 'n', 'm', '_', '.', '@'},
    }},
    {{
        {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'},
        {'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P'},
        {'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', '-'},
        {'Z', 'X', 'C', 'V', 'B', 'N', 'M', '_', '.', '@'},
    }},
    {{
        {'!', '@', '#', '$', '%', '^', '&', '*', '(', ')'},
        {'~', '`', '+', '=', '{', '}', '[', ']', '|', '\\'},
        {':', ';', '"', '\'', '<', '>', ',', '?', '/', '!'},
        {'-', '_', '.', '@', '$', '#', '%', '&', '*', '='},
    }},
}};
} // namespace

void Desktop::refresh_wifi_status() {
#ifndef _WIN32
    std::error_code ec;
    sys_wifi_present = std::filesystem::exists("/sys/class/net/wlan0", ec);
    sys_wifi_ssid.clear();
    sys_wifi_ip.clear();
    sys_wifi_dbm = 0;
    if (sys_wifi_present) {
        std::istringstream ln(run_capture("/usr/sbin/iw dev wlan0 link 2>/dev/null"));
        std::string line;
        while (std::getline(ln, line)) {
            line = trim(line);
            if (line.starts_with("SSID: "))
                sys_wifi_ssid = line.substr(6);
            else if (line.starts_with("signal: "))
                sys_wifi_dbm = std::atoi(line.substr(8).c_str());
        }
        std::istringstream ip(run_capture("/usr/sbin/ip -4 -o addr show wlan0 2>/dev/null"));
        std::string tok;
        while (ip >> tok) {
            if (tok == "inet" && (ip >> tok)) {
                auto sl = tok.find('/');
                sys_wifi_ip = (sl == std::string::npos) ? tok : tok.substr(0, sl);
                break;
            }
        }
    }
    sys_bt_present = std::filesystem::exists("/sys/class/bluetooth/hci0", ec);
#endif
}

void Desktop::scan_wifi() {
#ifndef _WIN32
    wifi_nets.clear();
    wifi_selected = 0;
    refresh_wifi_status();
    if (!sys_wifi_present) {
        wifi_msg = portuguese ? "Dongle Wi-Fi não detectado." : "Wi-Fi dongle not detected.";
        return;
    }
    run_argv({"/usr/sbin/rfkill", "unblock", "wifi"});
    run_argv({"/usr/sbin/ip", "link", "set", "wlan0", "up"});
    // Ensure wpa_supplicant is running (never call `iw scan` while it holds rtl8188fu!)
    if (run_argv({"/usr/bin/timeout", "2", "/usr/sbin/wpa_cli", "-i", "wlan0", "ping"}) != 0) {
        run_argv({"/usr/sbin/wpa_supplicant", "-B", "-i", "wlan0",
                  "-c", "/etc/wpa_supplicant/wpa_supplicant.conf",
                  "-P", "/run/wpa_supplicant-wlan0.pid"});
        sleep(1);
    }
    run_argv({"/usr/bin/timeout", "3", "/usr/sbin/wpa_cli", "-i", "wlan0", "scan"});
    sleep(2);
    std::string raw = run_capture("/usr/bin/timeout 4 /usr/sbin/wpa_cli -i wlan0 scan_results 2>/dev/null");
    std::istringstream ss(raw);
    std::string line;
    std::getline(ss, line); // header
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        std::vector<std::string> cols;
        size_t pos = 0;
        for (int c = 0; c < 4; ++c) {
            auto tab = line.find('\t', pos);
            if (tab == std::string::npos)
                break;
            cols.push_back(line.substr(pos, tab - pos));
            pos = tab + 1;
        }
        if (cols.size() < 4 || pos >= line.size())
            continue;
        std::string ssid = trim(line.substr(pos));
        if (ssid.empty() || ssid.starts_with("\\x00"))
            continue;
        int dbm = std::atoi(cols[2].c_str());
        bool secured = cols[3].find("WPA") != std::string::npos ||
                       cols[3].find("WEP") != std::string::npos ||
                       cols[3].find("RSN") != std::string::npos;
        bool updated = false;
        for (auto& existing : wifi_nets) {
            if (existing.ssid == ssid) {
                if (dbm > existing.dbm) {
                    existing.dbm = dbm;
                    existing.secured = secured;
                }
                updated = true;
                break;
            }
        }
        if (!updated)
            wifi_nets.push_back({ssid, dbm, secured});
    }
    std::ranges::sort(wifi_nets, [](const WifiNet& a, const WifiNet& b) {
        return a.dbm > b.dbm;
    });
    if (wifi_nets.size() > 16)
        wifi_nets.resize(16);
    wifi_msg = wifi_nets.empty()
                   ? (portuguese ? "Nenhuma rede encontrada." : "No networks found.")
                   : "";
#endif
}

void Desktop::connect_wifi(const std::string& ssid, const std::string& psk, bool secured) {
#ifndef _WIN32
    std::ofstream out("/etc/wpa_supplicant/wpa_supplicant.conf", std::ios::trunc);
    if (!out) {
        wifi_msg = portuguese ? "Erro ao salvar wpa_supplicant.conf" : "Failed to save config";
        return;
    }
    out << "ctrl_interface=DIR=/run/wpa_supplicant GROUP=netdev\n"
        << "update_config=1\n"
        << "country=BR\n\n"
        << "network={\n"
        << "\tssid=\"" << escape_wpa(ssid) << "\"\n";
    if (secured && !psk.empty()) {
        out << "\tpsk=\"" << escape_wpa(psk) << "\"\n"
            << "\tkey_mgmt=WPA-PSK\n";
    } else {
        out << "\tkey_mgmt=NONE\n";
    }
    out << "}\n";
    out.close();
    chmod("/etc/wpa_supplicant/wpa_supplicant.conf", 0600);
    run_argv({"/opt/amaori/wifi-up.sh", "wlan0"});
    sleep(3);
    refresh_wifi_status();
    if (!sys_wifi_ssid.empty())
        wifi_msg = (portuguese ? "Conectado: " : "Connected: ") + sys_wifi_ssid;
    else
        wifi_msg = portuguese ? "Tentando conectar... aguarde e atualize." : "Connecting... refresh shortly.";
#else
    (void)ssid;
    (void)psk;
    (void)secured;
#endif
}

void Desktop::disconnect_wifi() {
#ifndef _WIN32
    run_argv({"/usr/sbin/wpa_cli", "-i", "wlan0", "terminate"});
    run_argv({"/usr/sbin/ip", "addr", "flush", "dev", "wlan0"});
    refresh_wifi_status();
    wifi_msg = portuguese ? "Desconectado." : "Disconnected.";
#endif
}

void Desktop::scan_bt() {
#ifndef _WIN32
    bt_devices.clear();
    bt_selected = 0;
    refresh_wifi_status();
    if (!sys_bt_present) {
        bt_msg = portuguese ? "Dongle Bluetooth não detectado." : "Bluetooth dongle not detected.";
        return;
    }
    run_argv({"/usr/sbin/rfkill", "unblock", "bluetooth"});
    run_argv({"/usr/bin/bluetoothctl", "power", "on"});
    run_argv({"/usr/bin/timeout", "6", "/usr/bin/bluetoothctl", "scan", "on"});

    auto parse_list = [&](const char* cmd, bool mark_paired) {
        std::istringstream ss(run_capture(cmd));
        std::string line;
        while (std::getline(ss, line)) {
            line = trim(line);
            if (!line.starts_with("Device "))
                continue;
            auto sp = line.find(' ', 7);
            if (sp == std::string::npos)
                continue;
            std::string mac = line.substr(7, sp - 7);
            std::string name = line.substr(sp + 1);
            bool found = false;
            for (auto& d : bt_devices) {
                if (d.mac == mac) {
                    if (mark_paired) d.paired = true;
                    if (!name.empty()) d.name = name;
                    found = true;
                    break;
                }
            }
            if (!found)
                bt_devices.push_back({mac, name, mark_paired, false});
        }
    };
    parse_list("/usr/bin/bluetoothctl paired-devices 2>/dev/null", true);
    parse_list("/usr/bin/bluetoothctl devices 2>/dev/null", false);
    for (auto& d : bt_devices) {
        std::string cmd = std::string("/usr/bin/bluetoothctl info ") + d.mac + " 2>/dev/null";
        if (d.mac.size() == 17) {
            std::string info = run_capture(cmd.c_str());
            if (info.find("Connected: yes") != std::string::npos)
                d.connected = true;
            if (info.find("Paired: yes") != std::string::npos)
                d.paired = true;
        }
    }
    if (bt_devices.size() > 14)
        bt_devices.resize(14);
    bt_msg = bt_devices.empty()
                 ? (portuguese ? "Nenhum dispositivo encontrado." : "No devices found.")
                 : "";
#endif
}

void Desktop::toggle_bt_device(int idx) {
#ifndef _WIN32
    if (idx < 0 || idx >= static_cast<int>(bt_devices.size()))
        return;
    auto& d = bt_devices[idx];
    if (d.connected) {
        run_argv({"/usr/bin/bluetoothctl", "disconnect", d.mac.c_str()});
        d.connected = false;
        bt_msg = (portuguese ? "Desconectado: " : "Disconnected: ") + d.name;
    } else {
        if (!d.paired) {
            run_argv({"/usr/bin/bluetoothctl", "pair", d.mac.c_str()});
            run_argv({"/usr/bin/bluetoothctl", "trust", d.mac.c_str()});
        }
        int rc = run_argv({"/usr/bin/bluetoothctl", "connect", d.mac.c_str()});
        if (rc == 0) {
            d.paired = true;
            d.connected = true;
            bt_msg = (portuguese ? "Conectado: " : "Connected: ") + d.name;
        } else {
            bt_msg = (portuguese ? "Falha ao conectar: " : "Connect failed: ") + d.name;
        }
    }
#else
    (void)idx;
#endif
}

void Desktop::remove_bt_device(int idx) {
#ifndef _WIN32
    if (idx < 0 || idx >= static_cast<int>(bt_devices.size()))
        return;
    run_argv({"/usr/bin/bluetoothctl", "remove", bt_devices[idx].mac.c_str()});
    bt_msg = (portuguese ? "Removido: " : "Removed: ") + bt_devices[idx].name;
    bt_devices.erase(bt_devices.begin() + idx);
    if (bt_selected > 0)
        --bt_selected;
#else
    (void)idx;
#endif
}

void Desktop::refresh_monitor() {
    auto& m = monitor;
    // CPU utilization from /proc/stat deltas
    struct CpuSample {
        unsigned long long idle = 0, total = 0;
    };
    static std::array<CpuSample, 5> prev{};
    static bool has_prev = false;
    if (std::ifstream stat("/proc/stat"); stat) {
        std::string line;
        std::array<CpuSample, 5> cur{};
        while (std::getline(stat, line)) {
            int idx = -1;
            if (line.starts_with("cpu ")) idx = 0;
            else if (line.starts_with("cpu0 ")) idx = 1;
            else if (line.starts_with("cpu1 ")) idx = 2;
            else if (line.starts_with("cpu2 ")) idx = 3;
            else if (line.starts_with("cpu3 ")) idx = 4;
            else if (!line.starts_with("cpu")) break;
            if (idx >= 0) {
                std::istringstream ss(line);
                std::string tag;
                unsigned long long u=0, n=0, s=0, id=0, io=0, irq=0, sirq=0, st=0;
                ss >> tag >> u >> n >> s >> id >> io >> irq >> sirq >> st;
                cur[idx].idle = id + io;
                cur[idx].total = u + n + s + id + io + irq + sirq + st;
            }
        }
        if (has_prev) {
            auto pct = [](const CpuSample& a, const CpuSample& b) {
                unsigned long long dt = b.total > a.total ? b.total - a.total : 0;
                unsigned long long di = b.idle > a.idle ? b.idle - a.idle : 0;
                if (dt == 0) return 0;
                return std::clamp(int((dt - di) * 100ULL / dt), 0, 100);
            };
            m.cpu_total = pct(prev[0], cur[0]);
            for (int c = 0; c < 4; ++c)
                m.cpu_core[c] = pct(prev[c + 1], cur[c + 1]);
        }
        prev = cur;
        has_prev = true;
    }

    int khz = read_sys_int("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", 0);
    m.cpu_mhz = khz / 1000;
    int temp = read_sys_int("/sys/class/thermal/thermal_zone0/temp", 0);
    m.cpu_temp_c = temp > 1000 ? temp / 1000 : temp;

    long mem_total = 0, mem_avail = 0, swap_total = 0, swap_free = 0;
    if (std::ifstream mem("/proc/meminfo"); mem) {
        std::string key, unit;
        long val = 0;
        while (mem >> key >> val) {
            std::getline(mem, unit);
            if (key == "MemTotal:") mem_total = val / 1024;
            else if (key == "MemAvailable:") mem_avail = val / 1024;
            else if (key == "SwapTotal:") swap_total = val / 1024;
            else if (key == "SwapFree:") swap_free = val / 1024;
        }
    }
    m.mem_total_mb = mem_total;
    m.mem_used_mb = std::max(0L, mem_total - mem_avail);
    m.swap_total_mb = swap_total;
    m.swap_used_mb = std::max(0L, swap_total - swap_free);

    // Battery (RK817 fuel-gauge capacity + live voltage/current)
    m.bat_pct = -1;
    m.bat_v = 0.0;
    m.bat_ma = 0;
    m.bat_charging = false;
    int cap = read_sys_int("/sys/class/power_supply/battery/capacity", -1);
    if (cap >= 0 && cap <= 100)
        m.bat_pct = cap;
    int uv = read_sys_int("/sys/class/power_supply/battery/voltage_now", -1);
    if (uv >= 2500000 && uv <= 4600000) {
        m.bat_v = double(uv) / 1000000.0;
        if (FILE* sf = std::fopen("/sys/class/power_supply/battery/status", "r")) {
            char st[32]{};
            if (std::fscanf(sf, "%31s", st) == 1 && st[0] == 'C')
                m.bat_charging = true;
            std::fclose(sf);
        }
        int ua = read_sys_int("/sys/class/power_supply/battery/current_now", 0);
        m.bat_ma = ua / 1000;
    }

    // Uptime
    if (std::ifstream up("/proc/uptime"); up) {
        double secs = 0;
        if (up >> secs) {
            long s = static_cast<long>(secs);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%02ld:%02ld:%02ld",
                          s / 3600, (s % 3600) / 60, s % 60);
            m.uptime = buf;
        }
    }

    // Disk /data
    {
        std::error_code ec;
        auto sp = std::filesystem::space(root, ec);
        if (!ec && sp.capacity > 0) {
            m.disk_data = format_size(sp.available) +
                          (portuguese ? " livres / " : " free / ") +
                          format_size(sp.capacity);
        } else {
            m.disk_data.clear();
        }
    }

    // Top 6 processes by RSS (pure /proc scan, zero fork)
    m.procs.clear();
#ifndef _WIN32
    long page_kb = std::max(1L, sysconf(_SC_PAGESIZE) / 1024);
    std::error_code ec;
    for (std::filesystem::directory_iterator it("/proc", ec), end;
         !ec && it != end; it.increment(ec)) {
        auto name = it->path().filename().string();
        if (name.empty() || !std::isdigit(static_cast<unsigned char>(name[0])))
            continue;
        int pid = std::atoi(name.c_str());
        if (pid <= 0) continue;
        long size_p = 0, rss_p = 0;
        if (std::ifstream sm(it->path() / "statm"); !(sm >> size_p >> rss_p) || rss_p <= 0)
            continue;
        std::string comm;
        if (std::ifstream cm(it->path() / "comm"); std::getline(cm, comm)) {
            while (!comm.empty() && (comm.back() == '\n' || comm.back() == '\r'))
                comm.pop_back();
        }
        if (comm.empty()) continue;
        m.procs.push_back({pid, std::move(comm), rss_p * page_kb});
    }
    std::ranges::sort(m.procs, [](const ProcInfo& a, const ProcInfo& b) {
        return a.rss_kb > b.rss_kb;
    });
    if (m.procs.size() > 6)
        m.procs.resize(6);
#endif
}

void Desktop::adjust_brightness(int delta_pct) {
    sys_brightness = std::clamp(sys_brightness + delta_pct, 5, 100);
    const int max_b = std::max(16, read_sys_int("/sys/class/backlight/backlight/max_brightness", 160));
    const int raw = std::clamp((sys_brightness * max_b + 50) / 100, 8, max_b);
    write_sys_int("/sys/class/backlight/backlight/brightness", raw);
    write_sys_int("/var/lib/amaori-brightness", raw);
}

void Desktop::adjust_volume(int delta_pct) {
    sys_volume = std::clamp(sys_volume + delta_pct, 0, 100);
    write_sys_int("/var/lib/amaori-volume", sys_volume);
#ifndef _WIN32
    int raw = (sys_volume == 0) ? 0 : (157 + (sys_volume * 80 + 50) / 100);
    char arg[32];
    std::snprintf(arg, sizeof(arg), "%d,%d", raw, raw);
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execl("/usr/bin/amixer", "amixer", "-q", "-c", "0", "cset",
              "iface=MIXER,name=Playback Volume", arg, nullptr);
        _exit(127);
    } else if (pid > 0) {
        waitpid(pid, nullptr, 0);
    }
#endif
}

void Desktop::adjust_clock(int delta_minutes) {
#ifndef _WIN32
    std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    if (local.tm_year + 1900 < 2025) {
        local.tm_year = 2026 - 1900;
        local.tm_mon = 11;
        local.tm_mday = 24;
        now = std::mktime(&local);
    }
    timespec ts{};
    ts.tv_sec = now + delta_minutes * 60;
    if (clock_settime(CLOCK_REALTIME, &ts) == 0) {
        pid_t pid = fork();
        if (pid == 0) {
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
            execl("/sbin/hwclock", "hwclock", "-w", nullptr);
            _exit(127);
        } else if (pid > 0) {
            waitpid(pid, nullptr, 0);
        }
    }
#else
    (void)delta_minutes;
#endif
}

void Desktop::switch_usb_mode() {
#ifndef _WIN32
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execl("/opt/amaori/usb-switch.sh", "usb-switch.sh", nullptr);
        _exit(127);
    } else if (pid > 0) {
        int status = 0;
        waitpid(pid, &status, 0);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            power_request = PowerRequest::Reboot;
            running = false;
        }
    }
#endif
}

void Desktop::handle(Action action) {
    if (action == Action::Quit) {
        running = false;
        return;
    }
    if (power_menu) {
        switch (action) {
            case Action::Up:
            case Action::Left:
                power_selected = (power_selected + 2) % 3;
                break;
            case Action::Down:
            case Action::Right:
                power_selected = (power_selected + 1) % 3;
                break;
            case Action::Back:
            case Action::Select:
                power_menu = false;
                break;
            case Action::Accept:
                power_request = power_selected == 0 ? PowerRequest::Poweroff
                              : power_selected == 1 ? PowerRequest::Reboot
                                                    : PowerRequest::Shell;
                power_menu = false;
                running = false;
                break;
            default:
                break;
        }
        return;
    }
    if (action == Action::Select) {
        browser = false;
        settings_menu = false;
        wifi_open = false;
        osk_open = false;
        bt_open = false;
        monitor_open = false;
        power_menu = true;
        power_selected = 0;
        return;
    }
    if (osk_open) {
        switch (action) {
            case Action::Up:
                osk_row = (osk_row + 4) % 5;
                break;
            case Action::Down:
                osk_row = (osk_row + 1) % 5;
                break;
            case Action::Left:
                osk_col = (osk_col + 9) % 10;
                break;
            case Action::Right:
                osk_col = (osk_col + 1) % 10;
                break;
            case Action::Back:
                osk_open = false;
                break;
            case Action::Y:
                if (!osk_text.empty())
                    osk_text.pop_back();
                break;
            case Action::X:
                osk_mode = (osk_mode + 1) % 3;
                break;
            case Action::Start:
                osk_open = false;
                connect_wifi(osk_target_ssid, osk_text, true);
                break;
            case Action::Accept:
                if (osk_row < 4) {
                    char c = osk_pages[osk_mode][osk_row][osk_col];
                    if (osk_text.size() < 64)
                        osk_text.push_back(c);
                } else {
                    if (osk_col <= 2) {
                        osk_mode = (osk_mode + 1) % 3;
                    } else if (osk_col <= 5) {
                        if (osk_text.size() < 64)
                            osk_text.push_back(' ');
                    } else if (osk_col <= 7) {
                        if (!osk_text.empty())
                            osk_text.pop_back();
                    } else {
                        osk_open = false;
                        connect_wifi(osk_target_ssid, osk_text, true);
                    }
                }
                break;
            default:
                break;
        }
        return;
    }
    if (wifi_open) {
        const int extra = sys_wifi_ssid.empty() ? 1 : 2;
        const int count = extra + static_cast<int>(wifi_nets.size());
        switch (action) {
            case Action::Up:
                wifi_selected = (wifi_selected + count - 1) % count;
                break;
            case Action::Down:
                wifi_selected = (wifi_selected + 1) % count;
                break;
            case Action::Back:
                wifi_open = false;
                settings_menu = true;
                refresh_system_info();
                break;
            case Action::Accept:
                if (wifi_selected == 0) {
                    scan_wifi();
                } else if (!sys_wifi_ssid.empty() && wifi_selected == 1) {
                    disconnect_wifi();
                } else {
                    int idx = wifi_selected - extra;
                    if (idx >= 0 && idx < static_cast<int>(wifi_nets.size())) {
                        const auto& net = wifi_nets[idx];
                        if (net.secured) {
                            osk_target_ssid = net.ssid;
                            osk_text.clear();
                            osk_row = 1;
                            osk_col = 0;
                            osk_mode = 0;
                            osk_open = true;
                        } else {
                            connect_wifi(net.ssid, "", false);
                        }
                    }
                }
                break;
            default:
                break;
        }
        return;
    }
    if (bt_open) {
        const int count = 1 + static_cast<int>(bt_devices.size());
        switch (action) {
            case Action::Up:
                bt_selected = (bt_selected + count - 1) % count;
                break;
            case Action::Down:
                bt_selected = (bt_selected + 1) % count;
                break;
            case Action::Back:
                bt_open = false;
                settings_menu = true;
                refresh_system_info();
                break;
            case Action::Y:
                if (bt_selected > 0)
                    remove_bt_device(bt_selected - 1);
                break;
            case Action::Accept:
                if (bt_selected == 0)
                    scan_bt();
                else
                    toggle_bt_device(bt_selected - 1);
                break;
            default:
                break;
        }
        return;
    }
    if (monitor_open) {
        if (action == Action::Back) {
            monitor_open = false;
            settings_menu = true;
            refresh_system_info();
        }
        return;
    }
    if (settings_menu) {
        constexpr int count = 12;
        switch (action) {
            case Action::Up:
                settings_selected = (settings_selected + count - 1) % count;
                break;
            case Action::Down:
                settings_selected = (settings_selected + 1) % count;
                break;
            case Action::Back:
                settings_menu = false;
                break;
            case Action::Left:
            case Action::Right: {
                int dir = (action == Action::Right) ? 1 : -1;
                if (settings_selected == 0) {
                    constexpr int tcount = static_cast<int>(themes.size());
                    theme = (theme + tcount + dir) % tcount;
                    save_settings();
                } else if (settings_selected == 2) {
                    portuguese = !portuguese;
                    save_settings();
                    refresh_system_info();
                } else if (settings_selected == 3) {
                    adjust_brightness(dir * 10);
                } else if (settings_selected == 4) {
                    adjust_volume(dir * 5);
                } else if (settings_selected == 5) {
                    adjust_clock(dir);
                } else if (settings_selected == 7) {
                    flip_screen = !flip_screen;
                    save_settings();
                } else if (settings_selected == 8) {
                    ui_sounds = !ui_sounds;
                    save_settings();
                }
                break;
            }
            case Action::Y:
                if (settings_selected == 1) {
                    wallpaper.clear();
                    save_settings();
                }
                break;
            case Action::Accept:
                if (settings_selected == 0) {
                    constexpr int tcount = static_cast<int>(themes.size());
                    theme = (theme + 1) % tcount;
                    save_settings();
                } else if (settings_selected == 1) {
                    settings_menu = false;
                    std::error_code error;
                    auto wp_dir = root / "wallpapers";
                    open_browser(std::filesystem::is_directory(wp_dir, error)
                                     ? wp_dir
                                     : root);
                } else if (settings_selected == 2) {
                    portuguese = !portuguese;
                    save_settings();
                    refresh_system_info();
                } else if (settings_selected == 3) {
                    adjust_brightness(10);
                } else if (settings_selected == 4) {
                    adjust_volume(5);
                } else if (settings_selected == 5) {
                    adjust_clock(60);
                } else if (settings_selected == 6) {
                    switch_usb_mode();
                } else if (settings_selected == 7) {
                    flip_screen = !flip_screen;
                    save_settings();
                } else if (settings_selected == 8) {
                    ui_sounds = !ui_sounds;
                    save_settings();
                } else if (settings_selected == 9) {
                    settings_menu = false;
                    wifi_open = true;
                    wifi_selected = 0;
                    wifi_msg.clear();
                    refresh_wifi_status();
                } else if (settings_selected == 10) {
                    settings_menu = false;
                    bt_open = true;
                    bt_selected = 0;
                    bt_msg.clear();
                    refresh_wifi_status();
                } else if (settings_selected == 11) {
                    settings_menu = false;
                    monitor_open = true;
                    refresh_monitor();
                }
                break;
            default:
                break;
        }
        return;
    }
    if (browser) {
        constexpr int visible = 7;
        const int total = static_cast<int>(browser_entries.size());
        auto move = [&](int delta) {
            if (total == 0)
                return;
            browser_selected = std::clamp(browser_selected + delta, 0, total - 1);
            if (browser_selected < browser_top)
                browser_top = browser_selected;
            else if (browser_selected >= browser_top + visible)
                browser_top = browser_selected - visible + 1;
        };
        switch (action) {
            case Action::Up:
                move(-1);
                break;
            case Action::Down:
                move(1);
                break;
            case Action::Left:
            case Action::Previous:
                move(-visible);
                break;
            case Action::Right:
            case Action::Next:
                move(visible);
                break;
            case Action::Back:
                browser = false;
                break;
            case Action::Y:
                wallpaper.clear();
                save_settings();
                browser = false;
                break;
            case Action::Accept:
                if (total > 0) {
                    const auto entry = browser_entries[browser_selected];
                    if (entry.is_dir()) {
                        open_browser(entry.path);
                    } else {
                        auto u8 = entry.path.u8string();
                        wallpaper.assign(u8.begin(), u8.end());
                        save_settings();
                        browser = false;
                    }
                }
                break;
            default:
                break;
        }
        return;
    }
    if (!library &&
        (action == Action::Y || (hidden && action == Action::Back))) {
        hidden = !hidden;
        return;
    }
    if (hidden)
        return;
    if (action == Action::Start) {
        portuguese = !portuguese;
        save_settings();
        return;
    }
    if (action == Action::Previous || action == Action::Next) {
        constexpr int count = static_cast<int>(themes.size());
        theme = (theme + count + (action == Action::Next ? 1 : -1)) % count;
        save_settings();
        return;
    }
    if (library) {
        auto& view = shelf();
        switch (action) {
            case Action::Left:
                view.move(-1, 0);
                break;
            case Action::Right:
                view.move(1, 0);
                break;
            case Action::Up:
                view.move(0, -1);
                break;
            case Action::Down:
                view.move(0, 1);
                break;
            case Action::Back:
                if (view.details)
                    view.details = false;
                else
                    library = false;
                break;
            case Action::Accept:
                if (!view.details) {
                    view.details = view.current() != nullptr;
                } else if (auto item = view.current();
                           item && item->has_launch) {
                    launch_target = item->folder / "launch.sh";
                    launch_arg.clear();
                    power_request = PowerRequest::Launch;
                    running = false;
                }
                break;
            case Action::X:
                if (auto item = view.current();
                    item && !favorites.toggle(item->folder))
                    std::fputs(
                        "Could not save favorites. Changes are in memory.\n",
                        stderr);
                break;
            default:
                break;
        }
        return;
    }
    switch (action) {
        case Action::Left:
        case Action::Right: {
            constexpr int count = static_cast<int>(shortcuts.size());
            shortcut =
                (shortcut + count + (action == Action::Left ? -1 : 1)) % count;
            break;
        }
        case Action::X: {
            std::error_code error;
            auto wp_dir = root / "wallpapers";
            open_browser(std::filesystem::is_directory(wp_dir, error) ? wp_dir
                                                                      : root);
            break;
        }
        case Action::Accept:
            if (shortcut < 3) {
                shelf().open(directory());
                library = true;
            } else if (shortcut == 3) {
                launch_target = "/opt/amaori/engines/351Files";
                launch_arg = root;
                power_request = PowerRequest::Launch;
                running = false;
            } else if (shortcut == 4) {
                power_request = PowerRequest::Shell;
                running = false;
            } else if (shortcut == 5) {
                refresh_system_info();
                settings_menu = true;
                settings_selected = 0;
            }
            break;
        default:
            break;
    }
}
} // namespace amaori
