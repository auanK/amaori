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
#include <signal.h>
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
    if (auto it = data.find("stream_host"); it != data.end() && it->is_string())
        stream_host_ip = it->get<std::string>();
    if (auto it = data.find("stream_res"); it != data.end() && it->is_number_integer())
        stream_res = std::clamp(it->get<int>(), 0, 3);
    if (auto it = data.find("stream_fps"); it != data.end() && it->is_number_integer()) {
        int v = it->get<int>();
        stream_fps = (v == 60) ? 60 : 30;
    }
    if (auto it = data.find("stream_bitrate"); it != data.end() && it->is_number_integer())
        stream_bitrate = std::clamp(it->get<int>(), 1000, 20000);
    if (auto it = data.find("stream_codec"); it != data.end() && it->is_number_integer())
        stream_codec = std::clamp(it->get<int>(), 0, 2);
    if (auto it = data.find("stream_local_audio"); it != data.end() && it->is_boolean())
        stream_local_audio = it->get<bool>();
    if (auto it = data.find("stream_packetsize"); it != data.end() && it->is_number_integer())
        stream_packetsize = it->get<int>();
    if (auto it = data.find("stream_remote"); it != data.end() && it->is_number_integer())
        stream_remote = std::clamp(it->get<int>(), 0, 2);
    if (auto it = data.find("stream_nosops"); it != data.end() && it->is_boolean())
        stream_nosops = it->get<bool>();
    if (auto it = data.find("stream_quit_after"); it != data.end() && it->is_boolean())
        stream_quit_after = it->get<bool>();
    if (auto it = data.find("stream_mouse_emul"); it != data.end() && it->is_boolean())
        stream_mouse_emul = it->get<bool>();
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
                        {"ui_sounds", ui_sounds},
                        {"stream_host", stream_host_ip},
                        {"stream_res", stream_res},
                        {"stream_fps", stream_fps},
                        {"stream_bitrate", stream_bitrate},
                        {"stream_codec", stream_codec},
                        {"stream_local_audio", stream_local_audio},
                        {"stream_packetsize", stream_packetsize},
                        {"stream_remote", stream_remote},
                        {"stream_nosops", stream_nosops},
                        {"stream_quit_after", stream_quit_after},
                        {"stream_mouse_emul", stream_mouse_emul}};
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

bool is_safe_host(const std::string& s) {
    if (s.empty() || s.size() > 64)
        return false;
    for (char c : s) {
        if (!std::isalnum(static_cast<unsigned char>(c)) &&
            c != '.' && c != '-' && c != ':')
            return false;
    }
    return true;
}

std::string to_lower(std::string s) {
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::pair<int, std::string> run_argv_capture(std::initializer_list<const char*> args) {
    int pfd[2]{-1, -1};
    if (pipe(pfd) != 0)
        return {-1, {}};
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        std::vector<char*> argv;
        for (const char* a : args)
            argv.push_back(const_cast<char*>(a));
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    close(pfd[1]);
    std::string out;
    char buf[256];
    ssize_t n;
    while ((n = read(pfd[0], buf, sizeof(buf))) > 0)
        out.append(buf, static_cast<size_t>(n));
    close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return {WIFEXITED(st) ? WEXITSTATUS(st) : -1, std::move(out)};
}

std::string fetch_sunshine_name(const std::string& ip) {
    if (!is_safe_host(ip))
        return {};
    auto [rc, out] = run_argv_capture({
        "/usr/bin/perl", "-MIO::Socket::INET", "-e",
        "my $s=IO::Socket::INET->new(PeerAddr=>$ARGV[0],PeerPort=>47989,Timeout=>1) or exit 1;"
        "print $s \"GET /serverinfo HTTP/1.0\\r\\nHost: $ARGV[0]\\r\\n\\r\\n\";"
        "local $/; my $r=<$s>; print $1 if defined($r) && $r=~/<hostname>([^<]+)/;",
        ip.c_str()});
    return rc == 0 ? trim(out) : std::string{};
}

constexpr const char* kStreamPairLog = "/tmp/ml-pair.log";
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

void Desktop::scan_stream_hosts() {
#ifndef _WIN32
    stream_hosts.clear();
    stream_apps.clear();
    stream_paired = 0;
    stream_selected = 0;
    // Sweep active LAN /24 subnets + USB RNDIS 10.42.0.1 on TCP 47989 (no avahi needed).
    static constexpr const char* kSweep =
        "use IO::Socket::INET; use IO::Select; use Socket;"
        "my @ips=('10.42.0.1'); my %seen=('10.42.0.1'=>1);"
        "for(`ip -4 -o addr show 2>/dev/null`){"
        "  next if /\\blo\\b/;"
        "  if(/inet (\\d+\\.\\d+\\.\\d+)\\.(\\d+)/ && $1 ne '127.0.0'){"
        "    for my $h (1..254){ my $ip=\"$1.$h\"; next if $seen{$ip}++; push @ips,$ip; }"
        "  }"
        "}"
        "my @found;"
        "while(@ips){"
        "  my @batch=splice(@ips,0,64); my $sel=IO::Select->new(); my %map;"
        "  for my $ip (@batch){"
        "    my $s=IO::Socket::INET->new(PeerAddr=>$ip,PeerPort=>47989,Proto=>'tcp',Blocking=>0);"
        "    if($s){ $sel->add($s); $map{$s}=$ip; }"
        "  }"
        "  my $end=time()+1;"
        "  while($sel->count()){"
        "    my @w=$sel->can_write(0.3);"
        "    last unless @w;"
        "    for my $s (@w){"
        "      $sel->remove($s);"
        "      my $err=unpack('i', getsockopt($s,SOL_SOCKET,SO_ERROR)||pack('i',1));"
        "      push @found,$map{$s} if $err==0;"
        "      close $s;"
        "    }"
        "  }"
        "  close $_ for $sel->handles();"
        "}"
        "for my $ip (@found){"
        "  my $name='';"
        "  if(my $s=IO::Socket::INET->new(PeerAddr=>$ip,PeerPort=>47989,Timeout=>1)){"
        "    print $s \"GET /serverinfo HTTP/1.0\\r\\nHost: $ip\\r\\n\\r\\n\";"
        "    local $/; my $r=<$s>; $name=$1 if defined($r) && $r=~/<hostname>([^<]+)/; close $s;"
        "  }"
        "  print \"$ip\\t$name\\n\";"
        "}";
    auto [rc, out] = run_argv_capture({"/usr/bin/perl", "-e", kSweep});
    (void)rc;
    std::istringstream ss(out);
    std::string line;
    while (std::getline(ss, line)) {
        line = trim(line);
        if (line.empty())
            continue;
        auto tab = line.find('\t');
        std::string ip = trim(tab == std::string::npos ? line : line.substr(0, tab));
        std::string name = tab == std::string::npos ? "" : trim(line.substr(tab + 1));
        if (is_safe_host(ip))
            stream_hosts.push_back({ip, name});
    }
    if (!stream_host_ip.empty()) {
        bool seen = false;
        for (const auto& h : stream_hosts)
            if (h.ip == stream_host_ip) { seen = true; break; }
        if (!seen)
            stream_hosts.push_back({stream_host_ip, stream_host_name});
    }
    stream_msg = stream_hosts.empty()
                     ? (portuguese ? "Nenhum PC com Sunshine encontrado." : "No Sunshine PC found.")
                     : (std::to_string(stream_hosts.size()) +
                        (portuguese ? " PC(s) encontrado(s)." : " PC(s) found."));
#endif
}

void Desktop::check_stream_host(const std::string& raw_ip) {
#ifndef _WIN32
    std::string ip = trim(raw_ip);
    if (!is_safe_host(ip)) {
        stream_msg = portuguese ? "IP inválido." : "Invalid IP.";
        return;
    }
    stream_host_ip = ip;
    stream_apps.clear();
    stream_paired = 0;
    stream_selected = 0;
    save_settings();

    std::string name = fetch_sunshine_name(ip);
    if (name.empty()) {
        // Double-check port reachability before giving up
        auto [prc, pout] = run_argv_capture({
            "/usr/bin/perl", "-MIO::Socket::INET", "-e",
            "my $s=IO::Socket::INET->new(PeerAddr=>$ARGV[0],PeerPort=>47989,Timeout=>1); exit($s?0:1);",
            ip.c_str()});
        (void)pout;
        if (prc != 0) {
            stream_msg = (portuguese ? "PC inacessível: " : "Host unreachable: ") + ip;
            return;
        }
    } else {
        stream_host_name = name;
    }
    bool found = false;
    for (auto& h : stream_hosts) {
        if (h.ip == ip) {
            if (!name.empty()) h.name = name;
            found = true;
            break;
        }
    }
    if (!found)
        stream_hosts.push_back({ip, name});

    std::filesystem::path keys = root / "apps" / "moonlight" / "keys";
    std::error_code ec;
    std::filesystem::create_directories(keys, ec);
    auto [rc, out] = run_argv_capture({
        "/usr/bin/timeout", "5", "/usr/local/bin/moonlight",
        "list", "-keydir", keys.c_str(), ip.c_str()});
    std::string low = to_lower(out);
    if (low.find("must pair") != std::string::npos) {
        stream_paired = 1;
        stream_msg = portuguese ? "Não pareado. Selecione Parear abaixo."
                                : "Not paired. Select Pair below.";
        return;
    }
    if (rc != 0 || low.find("can't connect") != std::string::npos ||
        low.find("failed") != std::string::npos) {
        stream_paired = 0;
        stream_msg = portuguese ? "Erro ao listar apps do Sunshine."
                                : "Failed to list Sunshine apps.";
        return;
    }
    std::istringstream ss(out);
    std::string line;
    while (std::getline(ss, line)) {
        line = trim(line);
        size_t i = 0;
        while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i])))
            ++i;
        if (i > 0 && i + 1 < line.size() && line[i] == '.' && line[i + 1] == ' ') {
            std::string app = trim(line.substr(i + 2));
            if (!app.empty())
                stream_apps.push_back(std::move(app));
        }
    }
    if (stream_apps.empty()) {
        stream_paired = 1;
        stream_msg = portuguese ? "Nenhum app retornado. Tente parear."
                                : "No apps returned. Try pairing.";
    } else {
        stream_paired = 2;
        stream_msg = portuguese ? "Pareado! Escolha um app."
                                : "Paired! Choose an app.";
    }
#else
    (void)raw_ip;
#endif
}

void Desktop::stop_stream_pair() {
#ifndef _WIN32
    if (stream_pair_pid > 0) {
        kill(static_cast<pid_t>(stream_pair_pid), SIGTERM);
        int st = 0;
        for (int i = 0; i < 10; ++i) {
            if (waitpid(static_cast<pid_t>(stream_pair_pid), &st, WNOHANG) != 0)
                break;
            usleep(20000);
        }
        waitpid(static_cast<pid_t>(stream_pair_pid), &st, WNOHANG);
        stream_pair_pid = -1;
    }
    stream_pin.clear();
#endif
}

void Desktop::start_stream_pair(const std::string& raw_ip) {
#ifndef _WIN32
    std::string ip = trim(raw_ip);
    if (!is_safe_host(ip))
        return;
    stop_stream_pair();
    unlink(kStreamPairLog);
    std::filesystem::path keys = root / "apps" / "moonlight" / "keys";
    std::error_code ec;
    std::filesystem::create_directories(keys, ec);
    pid_t pid = fork();
    if (pid == 0) {
        int fd = open(kStreamPairLog, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);
        }
        execl("/usr/bin/stdbuf", "stdbuf", "-o0", "-e0",
              "/usr/local/bin/moonlight", "pair",
              "-keydir", keys.c_str(), ip.c_str(), nullptr);
        _exit(127);
    }
    if (pid > 0) {
        stream_pair_pid = static_cast<int>(pid);
        stream_pin.clear();
        stream_msg = portuguese ? "Iniciando pareamento..." : "Starting pairing...";
        // Wait briefly so the 4-digit PIN is visible immediately
        for (int i = 0; i < 10; ++i) {
            usleep(150000);
            poll_stream_pair();
            if (!stream_pin.empty() || stream_pair_pid <= 0)
                break;
        }
    }
#else
    (void)raw_ip;
#endif
}

bool Desktop::poll_stream_pair() {
#ifndef _WIN32
    if (stream_pair_pid <= 0)
        return false;
    bool changed = false;
    std::string content;
    if (std::ifstream f(kStreamPairLog); f) {
        content.assign(std::istreambuf_iterator<char>(f),
                       std::istreambuf_iterator<char>());
    }
    if (stream_pin.empty() && !content.empty()) {
        auto pos = content.find("PIN");
        if (pos != std::string::npos) {
            auto colon = content.find(':', pos);
            if (colon != std::string::npos) {
                std::string digits;
                for (size_t i = colon + 1; i < content.size() && digits.size() < 4; ++i) {
                    if (std::isdigit(static_cast<unsigned char>(content[i])))
                        digits.push_back(content[i]);
                    else if (!digits.empty())
                        break;
                }
                if (digits.size() == 4) {
                    stream_pin = digits;
                    stream_msg = (portuguese ? "Digite o PIN em https://"
                                             : "Enter PIN at https://") +
                                 stream_host_ip + ":47990/pin";
                    changed = true;
                }
            }
        }
    }
    int st = 0;
    pid_t res = waitpid(static_cast<pid_t>(stream_pair_pid), &st, WNOHANG);
    if (res > 0) {
        stream_pair_pid = -1;
        changed = true;
        int rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        if (rc == 0) {
            stream_pin.clear();
            check_stream_host(stream_host_ip);
        } else {
            stream_pin.clear();
            std::string low = to_lower(content);
            if (low.find("already exists") != std::string::npos)
                stream_msg = portuguese ? "Sessão aberta no PC. Aguarde 10s e tente."
                                        : "Pairing session open on PC. Retry in 10s.";
            else
                stream_msg = portuguese ? "Pareamento cancelado ou falhou."
                                        : "Pairing failed or cancelled.";
        }
    }
    return changed;
#else
    return false;
#endif
}

void Desktop::unpair_stream_host() {
#ifndef _WIN32
    if (!is_safe_host(stream_host_ip))
        return;
    stop_stream_pair();
    std::filesystem::path keys = root / "apps" / "moonlight" / "keys";
    auto [rc, out] = run_argv_capture({
        "/usr/bin/timeout", "5", "/usr/local/bin/moonlight",
        "unpair", "-keydir", keys.c_str(), stream_host_ip.c_str()});
    (void)rc;
    (void)out;
    // Remove local client keys only for clean re-pair if user requested unpair
    std::error_code ec;
    std::filesystem::remove(root / "apps" / "moonlight" / "host.txt", ec);
    stream_apps.clear();
    stream_paired = 1;
    stream_opts_open = false;
    stream_selected = 0;
    stream_msg = portuguese ? "PC despareado. Você pode parear novamente."
                            : "PC unpaired. You can pair again.";
#endif
}

void Desktop::quit_stream_app() {
#ifndef _WIN32
    if (!is_safe_host(stream_host_ip))
        return;
    std::filesystem::path keys = root / "apps" / "moonlight" / "keys";
    auto [rc, out] = run_argv_capture({
        "/usr/bin/timeout", "5", "/usr/local/bin/moonlight",
        "quit", "-keydir", keys.c_str(), stream_host_ip.c_str()});
    (void)out;
    stream_msg = (rc == 0)
                     ? (portuguese ? "App encerrado no PC." : "App closed on PC.")
                     : (portuguese ? "Nenhum app ativo ou falha ao encerrar."
                                   : "No active app or quit failed.");
#endif
}

void Desktop::launch_stream(const std::string& app) {
    if (!is_safe_host(stream_host_ip))
        return;
    static constexpr std::array<int, 4> kW = {640, 640, 854, 1280};
    static constexpr std::array<int, 4> kH = {480, 360, 480, 720};
    static constexpr std::array<const char*, 3> kCodec = {"h264", "h265", "auto"};
    static constexpr std::array<const char*, 3> kRemote = {"auto", "no", "yes"};
    const int ri = std::clamp(stream_res, 0, 3);
    const int ci = std::clamp(stream_codec, 0, 2);
    const int mi = std::clamp(stream_remote, 0, 2);

    std::error_code ec;
    auto dir = root / "apps" / "moonlight";
    std::filesystem::create_directories(dir, ec);
    auto write_val = [&](const char* name, const std::string& val) {
        std::ofstream out(dir / name, std::ios::trunc);
        if (out)
            out << val << '\n';
    };
    write_val("host.txt", stream_host_ip);
    write_val("app.txt", app);
    write_val("fps.txt", std::to_string(stream_fps));
    write_val("bitrate.txt", std::to_string(stream_bitrate));
    {
        std::ofstream cfg(dir / "options.cfg", std::ios::trunc);
        if (cfg) {
            cfg << "WIDTH=" << kW[ri] << '\n'
                << "HEIGHT=" << kH[ri] << '\n'
                << "CODEC=" << kCodec[ci] << '\n'
                << "LOCALAUDIO=" << (stream_local_audio ? 1 : 0) << '\n'
                << "PACKETSIZE=" << stream_packetsize << '\n'
                << "REMOTE=" << kRemote[mi] << '\n'
                << "NOSOPS=" << (stream_nosops ? 1 : 0) << '\n'
                << "QUITAFTER=" << (stream_quit_after ? 1 : 0) << '\n'
                << "NOMOUSEEMUL=" << (stream_mouse_emul ? 0 : 1) << '\n';
        }
    }
    save_settings();
    launch_target = dir / "launch.sh";
    launch_arg.clear();
    power_request = PowerRequest::Launch;
    running = false;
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

    // Battery (IR-compensated voltage_now against R36H RK817 ocv_table)
    m.bat_pct = -1;
    m.bat_v = 0.0;
    m.bat_ma = 0;
    m.bat_charging = false;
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
        m.bat_pct = estimate_battery_pct(uv, ua);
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
        stream_open = false;
        stream_opts_open = false;
        stop_stream_pair();
        monitor_open = false;
        power_menu = true;
        power_selected = 0;
        return;
    }
    if (osk_open) {
        auto commit = [&]() {
            osk_open = false;
            if (osk_purpose == 1)
                check_stream_host(osk_text);
            else
                connect_wifi(osk_target_ssid, osk_text, true);
        };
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
                commit();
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
                        commit();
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
                            osk_purpose = 0;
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
    if (stream_open) {
        if (stream_opts_open) {
            constexpr int count = 12;
            if (stream_selected >= count)
                stream_selected = 0;
            auto adjust_opt = [&](int dir) {
                if (stream_selected == 0) {
                    stream_res = (stream_res + 4 + dir) % 4;
                } else if (stream_selected == 1) {
                    stream_fps = (stream_fps == 30) ? 60 : 30;
                } else if (stream_selected == 2) {
                    constexpr std::array<int, 6> brs = {1500, 2500, 3500, 5000, 8000, 12000};
                    int idx = 2;
                    for (int i = 0; i < 6; ++i)
                        if (brs[i] == stream_bitrate) idx = i;
                    stream_bitrate = brs[(idx + 6 + dir) % 6];
                } else if (stream_selected == 3) {
                    stream_codec = (stream_codec + 3 + dir) % 3;
                } else if (stream_selected == 4) {
                    stream_local_audio = !stream_local_audio;
                } else if (stream_selected == 5) {
                    constexpr std::array<int, 3> pks = {0, 1024, 1392};
                    int idx = 0;
                    for (int i = 0; i < 3; ++i)
                        if (pks[i] == stream_packetsize) idx = i;
                    stream_packetsize = pks[(idx + 3 + dir) % 3];
                } else if (stream_selected == 6) {
                    stream_remote = (stream_remote + 3 + dir) % 3;
                } else if (stream_selected == 7) {
                    stream_nosops = !stream_nosops;
                } else if (stream_selected == 8) {
                    stream_quit_after = !stream_quit_after;
                } else if (stream_selected == 9) {
                    stream_mouse_emul = !stream_mouse_emul;
                }
                save_settings();
            };
            switch (action) {
                case Action::Up:
                    stream_selected = (stream_selected + count - 1) % count;
                    break;
                case Action::Down:
                    stream_selected = (stream_selected + 1) % count;
                    break;
                case Action::Left:
                case Action::Right:
                    if (stream_selected < 10)
                        adjust_opt(action == Action::Right ? 1 : -1);
                    break;
                case Action::Back:
                case Action::X:
                    stream_opts_open = false;
                    stream_selected = 2;
                    break;
                case Action::Accept:
                    if (stream_selected < 10)
                        adjust_opt(1);
                    else if (stream_selected == 10)
                        quit_stream_app();
                    else if (stream_selected == 11)
                        unpair_stream_host();
                    break;
                default:
                    break;
            }
            return;
        }
        const bool pairing = stream_pair_pid > 0;
        const bool apps_mode = !pairing && stream_paired == 2 && !stream_apps.empty();
        const bool pair_mode = !pairing && stream_paired == 1 && !stream_host_ip.empty();
        const int extra = pairing ? 3 : (pair_mode ? 4 : 3);
        const int count = pairing ? 3
                        : apps_mode ? (3 + static_cast<int>(stream_apps.size()))
                                    : (extra + static_cast<int>(stream_hosts.size()));
        if (stream_selected >= count)
            stream_selected = 0;
        switch (action) {
            case Action::Up:
                stream_selected = (stream_selected + count - 1) % count;
                break;
            case Action::Down:
                stream_selected = (stream_selected + 1) % count;
                break;
            case Action::X:
                if (!pairing) {
                    stream_opts_open = true;
                    stream_selected = 0;
                }
                break;
            case Action::Y:
                if (apps_mode) {
                    stream_apps.clear();
                    stream_paired = 0;
                    stream_selected = 0;
                    stream_msg.clear();
                }
                break;
            case Action::Back:
                if (pairing) {
                    stop_stream_pair();
                    stream_msg = portuguese ? "Pareamento cancelado." : "Pairing cancelled.";
                } else {
                    stream_open = false;
                    settings_menu = true;
                    refresh_system_info();
                }
                break;
            case Action::Accept:
                if (pairing) {
                    poll_stream_pair();
                } else if (stream_selected == 0) {
                    scan_stream_hosts();
                } else if (stream_selected == 1) {
                    osk_purpose = 1;
                    osk_target_ssid = portuguese ? "IP do PC (Sunshine)" : "PC IP (Sunshine)";
                    osk_text = stream_host_ip;
                    osk_row = 0;
                    osk_col = 0;
                    osk_mode = 0;
                    osk_open = true;
                } else if (stream_selected == 2) {
                    stream_opts_open = true;
                    stream_selected = 0;
                } else if (apps_mode) {
                    int idx = stream_selected - 3;
                    if (idx >= 0 && idx < static_cast<int>(stream_apps.size()))
                        launch_stream(stream_apps[idx]);
                } else if (pair_mode && stream_selected == 3) {
                    start_stream_pair(stream_host_ip);
                } else {
                    int idx = stream_selected - extra;
                    if (idx >= 0 && idx < static_cast<int>(stream_hosts.size()))
                        check_stream_host(stream_hosts[idx].ip);
                }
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
        constexpr int count = 13;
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
                    stream_open = true;
                    stream_opts_open = false;
                    stream_selected = 0;
                    stream_msg.clear();
                    if (!stream_host_ip.empty()) {
                        bool seen = false;
                        for (const auto& h : stream_hosts)
                            if (h.ip == stream_host_ip) { seen = true; break; }
                        if (!seen)
                            stream_hosts.push_back({stream_host_ip, stream_host_name});
                        check_stream_host(stream_host_ip);
                    }
                } else if (settings_selected == 12) {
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
