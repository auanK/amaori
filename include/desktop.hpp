#ifndef AMAORI_DESKTOP_HPP
#define AMAORI_DESKTOP_HPP

#include "library.hpp"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace amaori {
inline constexpr int width = 640, height = 480;

// Estimate battery % from live voltage/current using R36H RK817 DT ocv_table
// (bat_res = 100 mOhm). Kernel capacity sysfs gets stuck at 100% on this board.
inline int estimate_battery_pct(int uv, int ua) {
    if (uv < 2500000 || uv > 4600000)
        return -1;
    const int ocv_mv = (uv - (ua / 10)) / 1000;
    constexpr std::array<int, 21> ocv = {
        3165, 3220, 3280, 3330, 3380, 3430, 3480, 3530, 3580, 3630, 3670,
        3710, 3750, 3790, 3830, 3870, 3910, 3950, 3990, 3995, 4000,
    };
    if (ocv_mv <= ocv.front())
        return 0;
    if (ocv_mv >= ocv.back())
        return 100;
    for (size_t i = 1; i < ocv.size(); ++i) {
        if (ocv_mv <= ocv[i]) {
            const int v0 = ocv[i - 1], v1 = ocv[i];
            return static_cast<int>((i - 1) * 5) + (ocv_mv - v0) * 5 / (v1 - v0);
        }
    }
    return 100;
}
inline constexpr std::array shortcuts{
    "Visual Novels", "Games", "Apps", "Files", "Terminal", "Settings"};
inline constexpr std::array shortcuts_pt{"Visual Novels",
                                         "Jogos",
                                         "Aplicativos",
                                         "Arquivos",
                                         "Terminal",
                                         "Configurações"};
static_assert(shortcuts_pt.size() == shortcuts.size());
inline constexpr std::array themes{
    "themes/autumn.json", "themes/courtyard.json", "themes/sakura.json"};

enum class Action {
    Up,
    Down,
    Left,
    Right,
    Accept,
    Back,
    X,
    Y,
    Previous,
    Next,
    Start,
    Select,
    Quit,
    None
};

enum class PowerRequest { None, Poweroff, Reboot, Shell, Launch };

struct FileEntry {
    enum class Kind { Parent, Dir, Image };
    std::string label;
    std::string meta;
    std::filesystem::path path;
    Kind kind = Kind::Image;
    bool is_dir() const {
        return kind == Kind::Parent || kind == Kind::Dir;
    }
};

struct ProcInfo {
    int pid = 0;
    std::string name;
    long rss_kb = 0;
};

struct WifiNet {
    std::string ssid;
    int dbm = 0;
    bool secured = true;
};

struct BtDevice {
    std::string mac;
    std::string name;
    bool paired = false;
    bool connected = false;
};

struct StreamHost {
    std::string ip;
    std::string name;
};

struct MonitorData {
    int cpu_total = 0;
    std::array<int, 4> cpu_core{0, 0, 0, 0};
    int cpu_mhz = 0;
    int cpu_temp_c = 0;
    long mem_used_mb = 0;
    long mem_total_mb = 0;
    long swap_used_mb = 0;
    long swap_total_mb = 0;
    int bat_pct = -1;
    double bat_v = 0.0;
    int bat_ma = 0;
    bool bat_charging = false;
    std::string disk_data;
    std::string uptime;
    std::vector<ProcInfo> procs;
};

struct Desktop {
    int shortcut = 0;
    int theme = 0;
    bool hidden = false;
    bool library = false;
    bool power_menu = false;
    int power_selected = 0;
    PowerRequest power_request = PowerRequest::None;
    std::filesystem::path launch_target;
    std::filesystem::path launch_arg;
    bool browser = false;
    std::filesystem::path browser_dir;
    std::vector<FileEntry> browser_entries;
    int browser_selected = 0;
    int browser_top = 0;
    bool settings_menu = false;
    int settings_selected = 0;
    bool monitor_open = false;
    MonitorData monitor;
    int sys_brightness = 60;
    int sys_volume = 75;
    bool sys_usb_peripheral = false;
    bool sys_wifi_present = false;
    std::string sys_wifi_ssid;
    std::string sys_wifi_ip;
    int sys_wifi_dbm = 0;
    bool sys_bt_present = false;
    bool wifi_open = false;
    std::vector<WifiNet> wifi_nets;
    int wifi_selected = 0;
    std::string wifi_msg;
    bool osk_open = false;
    int osk_purpose = 0; // 0: wifi password, 1: stream host IP
    std::string osk_target_ssid;
    std::string osk_text;
    int osk_row = 0;
    int osk_col = 0;
    int osk_mode = 0; // 0: lower, 1: upper, 2: symbols
    bool bt_open = false;
    std::vector<BtDevice> bt_devices;
    int bt_selected = 0;
    std::string bt_msg;
    bool stream_open = false;
    bool stream_opts_open = false; // false: hosts/apps, true: advanced stream options
    std::vector<StreamHost> stream_hosts;
    std::vector<std::string> stream_apps;
    int stream_selected = 0;
    std::string stream_host_ip;
    std::string stream_host_name;
    int stream_paired = 0; // 0: unknown/offline, 1: unpaired, 2: paired
    std::string stream_pin;
    int stream_pair_pid = -1;
    int stream_res = 0;        // 0: 640x480, 1: 640x360, 2: 854x480, 3: 1280x720
    int stream_fps = 30;
    int stream_bitrate = 3500;
    int stream_codec = 0;      // 0: h264, 1: h265, 2: auto
    bool stream_local_audio = false;
    int stream_packetsize = 0; // 0: auto, 1024, 1392
    int stream_remote = 0;     // 0: auto, 1: no, 2: yes
    bool stream_nosops = true;
    bool stream_quit_after = false;
    bool stream_mouse_emul = true;
    std::string stream_msg;
    bool flip_screen = false;
    bool ui_sounds = true;
    std::string wallpaper;
    std::string osd_kind;
    int osd_value = 0;
    bool osd_visible = false;
    bool mouse_visible = false;
    int mouse_x = 0;
    int mouse_y = 0;
    bool swap_labels = false;
    bool running = true;
    bool portuguese = false;
    const char* accept_key() const {
        return swap_labels ? "B" : "A";
    }
    const char* back_key() const {
        return swap_labels ? "A" : "B";
    }
    const char* title() const {
        return (portuguese ? shortcuts_pt : shortcuts)[shortcut];
    }
    std::filesystem::path root = "local";
    std::filesystem::path settings_path;
    std::array<Library, 3> collections;
    Favorites favorites;
    PlayStats stats;
    void load_settings(const std::filesystem::path& file);
    void save_settings() const;
    void open_browser(const std::filesystem::path& dir);
    void refresh_system_info();
    void refresh_monitor();
    void adjust_brightness(int delta_pct);
    void adjust_volume(int delta_pct);
    void adjust_clock(int delta_minutes);
    void switch_usb_mode();
    void refresh_wifi_status();
    void scan_wifi();
    void connect_wifi(const std::string& ssid, const std::string& psk, bool secured);
    void disconnect_wifi();
    void scan_bt();
    void toggle_bt_device(int idx);
    void remove_bt_device(int idx);
    void scan_stream_hosts();
    void check_stream_host(const std::string& ip);
    void start_stream_pair(const std::string& ip);
    void stop_stream_pair();
    bool poll_stream_pair();
    void unpair_stream_host();
    void quit_stream_app();
    void launch_stream(const std::string& app);
    Library& shelf() {
        return collections.at(shortcut);
    }
    const Library& shelf() const {
        return collections.at(shortcut);
    }
    std::filesystem::path directory() const {
        return root / (shortcut == 0 ? "novels" : shortcut == 1 ? "games" : "apps");
    }
    void handle(Action action);
};
} // namespace amaori
#endif
