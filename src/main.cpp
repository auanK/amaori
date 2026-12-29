#include "input.hpp"
#include "renderer.hpp"

#include <SDL_image.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <SDL_syswm.h>
#include <commdlg.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
bool is_local_pad(SDL_GameController* c) {
    if (!c)
        return false;
    const char* name = SDL_GameControllerName(c);
    return name && std::strstr(name, "GO-Super") != nullptr;
}

amaori::Action rotate_local_pad(amaori::Action a) {
    using amaori::Action;
    // Console held 180° upside down: left D-pad becomes right ABXY diamond,
    // right ABXY diamond becomes left D-pad, and L1/R1 swap.
    switch (a) {
        case Action::Up:       return Action::Accept; // right bottom (B)
        case Action::Down:     return Action::X;      // right top (X)
        case Action::Left:     return Action::Back;   // right right (A)
        case Action::Right:    return Action::Y;      // right left (Y)
        case Action::Accept:   return Action::Up;     // left top (Up)
        case Action::X:        return Action::Down;   // left bottom (Down)
        case Action::Back:     return Action::Left;   // left left (Left)
        case Action::Y:        return Action::Right;  // left right (Right)
        case Action::Previous: return Action::Next;
        case Action::Next:     return Action::Previous;
        default:               return a;
    }
}

struct Runtime {
    ~Runtime() {
        TTF_Quit();
        IMG_Quit();
        SDL_Quit();
    }
};

struct Sfx {
    enum Sound { Move, Accept, Back, Launch };
    SDL_AudioDeviceID dev = 0;
    std::vector<Sint16> clips[4];

    static std::vector<Sint16> tone(float f0, float f1, int ms, float amp, float harm = 0.0f) {
        constexpr int sr = 48000;
        const int n = sr * ms / 1000;
        std::vector<Sint16> buf(n);
        float phase = 0.0f;
        for (int i = 0; i < n; ++i) {
            float t = float(i) / float(n);
            float f = f0 + (f1 - f0) * t;
            phase += 2.0f * 3.14159265f * f / float(sr);
            float atk = std::min(1.0f, float(i) / (sr * 0.0025f));
            float env = atk * std::exp(-5.0f * t);
            float s = std::sin(phase) + harm * std::sin(phase * 2.0f);
            buf[i] = static_cast<Sint16>(std::clamp(s * amp * env, -1.0f, 1.0f) * 32000.0f);
        }
        return buf;
    }

    static std::vector<Sint16> chord() {
        constexpr int sr = 48000;
        constexpr int total_ms = 260;
        const int n = sr * total_ms / 1000;
        std::vector<Sint16> buf(n, 0);
        constexpr float notes[3] = {523.25f, 659.25f, 783.99f}; // C5 E5 G5
        for (int k = 0; k < 3; ++k) {
            int off = sr * (k * 50) / 1000;
            float phase = 0.0f;
            for (int i = off; i < n; ++i) {
                float t = float(i - off) / float(n - off);
                phase += 2.0f * 3.14159265f * notes[k] / float(sr);
                float atk = std::min(1.0f, float(i - off) / (sr * 0.004f));
                float env = atk * std::exp(-4.5f * t);
                float v = buf[i] + std::sin(phase) * 0.08f * env * 32000.0f;
                buf[i] = static_cast<Sint16>(std::clamp(v, -32000.0f, 32000.0f));
            }
        }
        return buf;
    }

    void init() {
        if (dev != 0)
            return;
        SDL_AudioSpec want{}, have{};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 1;
        want.samples = 512;
        dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (!dev)
            return;
        clips[Move] = tone(640.0f, 420.0f, 26, 0.09f);
        clips[Accept] = tone(523.25f, 783.99f, 68, 0.12f, 0.15f);
        clips[Back] = tone(440.0f, 293.66f, 62, 0.10f);
        clips[Launch] = chord();
        SDL_PauseAudioDevice(dev, 0);
    }

    void play(Sound s, bool enabled) const {
        if (!enabled || !dev)
            return;
        SDL_ClearQueuedAudio(dev);
        SDL_QueueAudio(dev, clips[s].data(),
                       static_cast<Uint32>(clips[s].size() * sizeof(Sint16)));
    }

    ~Sfx() {
        if (dev)
            SDL_CloseAudioDevice(dev);
    }
};

struct StickState {
    Sint16 x = 0;
    Sint16 y = 0;
    amaori::Action dir = amaori::Action::None;

    amaori::Action update(Uint8 axis, Sint16 value) {
        using amaori::Action;
        constexpr int engage = 16000;
        constexpr int release = 10000;

        if (axis == SDL_CONTROLLER_AXIS_LEFTX || axis == SDL_CONTROLLER_AXIS_RIGHTX)
            x = value;
        else if (axis == SDL_CONTROLLER_AXIS_LEFTY || axis == SDL_CONTROLLER_AXIS_RIGHTY)
            y = value;
        else
            return dir;

        const int ax = std::abs(int(x));
        const int ay = std::abs(int(y));
        const int threshold = (dir == Action::None) ? engage : release;

        if (ax < threshold && ay < threshold) {
            dir = Action::None;
        } else if (ax >= ay) {
            if (ax >= engage || dir == Action::Left || dir == Action::Right)
                dir = (x < 0) ? Action::Left : Action::Right;
        } else {
            if (ay >= engage || dir == Action::Up || dir == Action::Down)
                dir = (y < 0) ? Action::Up : Action::Down;
        }
        return dir;
    }
};

#ifdef _WIN32
void choose_wallpaper(SDL_Window* window, amaori::Renderer& renderer, bool pt) {
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info))
        return;
    wchar_t path[32768]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = info.info.win.window;
    dialog.lpstrTitle = pt ? L"Escolher wallpaper" : L"Choose wallpaper";
    dialog.lpstrFilter = pt ? L"Imagens (PNG, JPEG)\0*.png;*.jpg;*.jpeg\0"
                            : L"Images (PNG, JPEG)\0*.png;*.jpg;*.jpeg\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = 32768;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (GetOpenFileNameW(&dialog)) {
        auto utf8 = std::filesystem::path(path).u8string();
        if (renderer.preview_wallpaper(std::string(utf8.begin(), utf8.end())))
            return;
    } else if (CommDlgExtendedError() == 0) {
        return;
    }
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
                             "Amaori",
                             pt ? "Não foi possível abrir a imagem."
                                : "Could not open the image.",
                             window);
}
#endif

int wait_return() {
    SDL_SetMainReady();
    Runtime runtime;
    if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0)
        return 1;
    using Controller =
        std::unique_ptr<SDL_GameController, decltype(&SDL_GameControllerClose)>;
    std::map<SDL_JoystickID, Controller> controllers;
    SDL_Event event;
    while (SDL_WaitEvent(&event)) {
        if (event.type == SDL_QUIT)
            return 1;
        if (event.type == SDL_CONTROLLERDEVICEADDED) {
            Controller c(SDL_GameControllerOpen(event.cdevice.which),
                         SDL_GameControllerClose);
            if (c)
                controllers.emplace(
                    SDL_JoystickInstanceID(
                        SDL_GameControllerGetJoystick(c.get())),
                    std::move(c));
        } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
            controllers.erase(event.cdevice.which);
        } else if (event.type == SDL_CONTROLLERBUTTONDOWN) {
            if (auto it = controllers.find(event.cbutton.which);
                it != controllers.end() &&
                SDL_GameControllerGetButton(it->second.get(),
                                            SDL_CONTROLLER_BUTTON_BACK) &&
                SDL_GameControllerGetButton(it->second.get(),
                                            SDL_CONTROLLER_BUTTON_START))
                return 0;
        }
    }
    return 1;
}

amaori::PowerRequest run(int scale, amaori::Desktop& desktop) {
    using namespace amaori;
    SDL_SetMainReady();
#ifdef _WIN32
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
    Runtime runtime;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO) != 0)
        throw std::runtime_error(SDL_GetError());
    Sfx sfx;
    sfx.init();
    constexpr int formats = IMG_INIT_PNG | IMG_INIT_JPG;
    if ((IMG_Init(formats) & formats) != formats || TTF_Init() != 0)
        throw std::runtime_error(SDL_GetError());
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("Amaori",
                         SDL_WINDOWPOS_CENTERED,
                         SDL_WINDOWPOS_CENTERED,
                         width * scale,
                         height * scale,
                         0),
        SDL_DestroyWindow);
    if (!window)
        throw std::runtime_error(SDL_GetError());
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> canvas(
        SDL_CreateRenderer(window.get(), -1, 0), SDL_DestroyRenderer);
    if (!canvas || SDL_RenderSetLogicalSize(canvas.get(), width, height) != 0)
        throw std::runtime_error(SDL_GetError());
#ifndef _WIN32
    SDL_ShowCursor(SDL_DISABLE);
    int mice_fd = open("/dev/input/mice", O_RDONLY | O_NONBLOCK);
    unsigned char prev_mice_btn = 0;
#endif
    using Controller =
        std::unique_ptr<SDL_GameController, decltype(&SDL_GameControllerClose)>;
    std::map<SDL_JoystickID, Controller> controllers;
    std::map<SDL_JoystickID, StickState> sticks;
    Renderer renderer(canvas.get());
    int dirty = 3;
    Action held = Action::None;
    bool held_axis = false;
    bool power_combo = false;
    SDL_JoystickID pad = -1;
    Uint8 button = 0;
    Uint64 repeat = 0;
    long long osd_stamp = 0;
    Uint64 osd_until = 0;
    Uint64 monitor_next = 0;
    Uint64 stream_next = 0;
    auto last = std::time(nullptr);
    while (desktop.running) {
        const auto ticks = SDL_GetTicks64();
        if (desktop.monitor_open && ticks >= monitor_next) {
            desktop.refresh_monitor();
            monitor_next = ticks + 1000;
            dirty = 3;
        }
        if (desktop.stream_pair_pid > 0 && ticks >= stream_next) {
            if (desktop.poll_stream_pair())
                dirty = 3;
            stream_next = ticks + 250;
        }
#ifndef _WIN32
        {
            static time_t osd_mtime = 0;
            static long osd_nsec = 0;
            struct stat st{};
            if (stat("/run/amaori-osd", &st) == 0 &&
                (st.st_mtim.tv_sec != osd_mtime || st.st_mtim.tv_nsec != osd_nsec)) {
                const bool first = (osd_mtime == 0 && osd_nsec == 0);
                osd_mtime = st.st_mtim.tv_sec;
                osd_nsec = st.st_mtim.tv_nsec;
                if (first && (std::time(nullptr) - st.st_mtim.tv_sec > 3)) {
                    // Ignore stale OSD left behind before this process started.
                    if (FILE* f = std::fopen("/run/amaori-osd", "r")) {
                        char kind[16]{};
                        int val = 0;
                        long long stamp = 0;
                        if (std::fscanf(f, "%15s %d %lld", kind, &val, &stamp) == 3)
                            osd_stamp = stamp;
                        std::fclose(f);
                    }
                } else if (FILE* f = std::fopen("/run/amaori-osd", "r")) {
                    char kind[16]{};
                    int val = 0;
                    long long stamp = 0;
                    if (std::fscanf(f, "%15s %d %lld", kind, &val, &stamp) == 3 &&
                        stamp != osd_stamp) {
                        osd_stamp = stamp;
                        desktop.osd_kind = kind;
                        desktop.osd_value = val;
                        desktop.osd_visible = true;
                        osd_until = ticks + 1800;
                        dirty = 3;
                    }
                    std::fclose(f);
                }
            }
        }
#endif
        if (desktop.osd_visible && ticks >= osd_until) {
            desktop.osd_visible = false;
            dirty = 3;
        }
#ifndef _WIN32
        if (mice_fd >= 0) {
            signed char pkt[3];
            while (read(mice_fd, pkt, 3) == 3) {
                unsigned char btn = static_cast<unsigned char>(pkt[0]);
                int dx = pkt[1];
                int dy = pkt[2];
                if (dx != 0 || dy != 0) {
                    desktop.mouse_x = std::clamp(desktop.mouse_x + dx, 0, width - 1);
                    desktop.mouse_y = std::clamp(desktop.mouse_y - dy, 0, height - 1);
                    desktop.mouse_visible = true;
                    dirty = 3;
                }
                if ((btn & 1) && !(prev_mice_btn & 1)) {
                    desktop.mouse_visible = true;
                    renderer.click(desktop, desktop.mouse_x, desktop.mouse_y);
                    dirty = 3;
                }
                if ((btn & 2) && !(prev_mice_btn & 2)) {
                    desktop.mouse_visible = true;
                    desktop.handle(Action::Back);
                    dirty = 3;
                }
                prev_mice_btn = btn;
            }
        }
#endif
        if (held != Action::None && ticks >= repeat) {
            desktop.handle(held);
            sfx.play(Sfx::Move, desktop.ui_sounds);
            repeat = ticks + 135;
            dirty = 3;
        }
        auto now = std::time(nullptr);
        if (dirty > 0 || renderer.scrolling() || now / 60 != last / 60) {
            renderer.draw(desktop);
            SDL_RenderPresent(canvas.get());
            last = now;
            if (dirty > 0)
                --dirty;
        }
        SDL_Event event;
        int timeout = (dirty > 0 || renderer.scrolling() || desktop.mouse_visible)
                          ? 14
                          : (desktop.osd_visible || desktop.monitor_open || desktop.stream_pair_pid > 0 ? 150 : 250);
        if (held != Action::None) {
            int remaining = repeat > ticks ? int(repeat - ticks) : 0;
            timeout = std::min(timeout, remaining);
        }
        if (!SDL_WaitEventTimeout(&event, timeout))
            continue;
        do {
            if (event.type == SDL_CONTROLLERDEVICEADDED) {
                Controller controller(
                    SDL_GameControllerOpen(event.cdevice.which),
                    SDL_GameControllerClose);
                if (controller) {
                    auto* joy = SDL_GameControllerGetJoystick(controller.get());
                    char guid[64]{};
                    SDL_JoystickGetGUIDString(
                        SDL_JoystickGetGUID(joy), guid, sizeof(guid));
                    SDL_Log("Controller: %s | GUID: %s",
                            SDL_GameControllerName(controller.get()),
                            guid);
                    auto id = SDL_JoystickInstanceID(joy);
                    controllers.emplace(id, std::move(controller));
                    sticks.try_emplace(id);
                }
            } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
                if (event.cdevice.which == pad) {
                    held = Action::None;
                    held_axis = false;
                }
                controllers.erase(event.cdevice.which);
                sticks.erase(event.cdevice.which);
            } else if (event.type == SDL_CONTROLLERBUTTONUP) {
                if (!held_axis && event.cbutton.which == pad &&
                    event.cbutton.button == button)
                    held = Action::None;
                if (event.cbutton.button == SDL_CONTROLLER_BUTTON_START ||
                    event.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) {
                    auto it = controllers.find(event.cbutton.which);
                    const bool local_flip =
                        desktop.flip_screen && it != controllers.end() &&
                        is_local_pad(it->second.get());
                    const Uint8 start_btn = local_flip
                                                ? SDL_CONTROLLER_BUTTON_BACK
                                                : SDL_CONTROLLER_BUTTON_START;
                    if (event.cbutton.button == start_btn && !power_combo) {
                        desktop.handle(Action::Start);
                        dirty = 3;
                    }
                    if (it == controllers.end() ||
                        (!SDL_GameControllerGetButton(
                             it->second.get(), SDL_CONTROLLER_BUTTON_BACK) &&
                         !SDL_GameControllerGetButton(
                             it->second.get(), SDL_CONTROLLER_BUTTON_START)))
                        power_combo = false;
                }
            } else if (event.type == SDL_CONTROLLERAXISMOTION) {
                auto it = controllers.find(event.caxis.which);
                const bool local_flip =
                    desktop.flip_screen && it != controllers.end() &&
                    is_local_pad(it->second.get());
                const bool want_axis =
                    local_flip
                        ? (event.caxis.axis == SDL_CONTROLLER_AXIS_RIGHTX ||
                           event.caxis.axis == SDL_CONTROLLER_AXIS_RIGHTY)
                        : (event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX ||
                           event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY);
                if (want_axis) {
                    auto& stick = sticks[event.caxis.which];
                    const Sint16 val =
                        local_flip
                            ? (event.caxis.value == -32768 ? Sint16(32767)
                                                           : Sint16(-event.caxis.value))
                            : event.caxis.value;
                    const Action prev = stick.dir;
                    const Action next = stick.update(event.caxis.axis, val);
                    if (next != prev) {
                        if (next == Action::None) {
                            if (held_axis && event.caxis.which == pad) {
                                held = Action::None;
                                held_axis = false;
                            }
                        } else {
                            held = Action::None;
                            held_axis = false;
                            if (desktop.library || desktop.browser) {
                                held = next;
                                held_axis = true;
                                pad = event.caxis.which;
                                repeat = SDL_GetTicks64() + 350;
                            }
                            desktop.handle(next);
                            dirty = 3;
                        }
                    }
                }
            } else if (event.type == SDL_WINDOWEVENT ||
                       event.type == SDL_RENDER_TARGETS_RESET) {
                if (event.type == SDL_WINDOWEVENT &&
                    event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    held = Action::None;
                    held_axis = false;
                }
                dirty = 3;
            } else if (event.type == SDL_RENDER_DEVICE_RESET) {
                renderer = Renderer(canvas.get());
                dirty = 3;
            } else if (event.type == SDL_MOUSEWHEEL && desktop.library) {
                desktop.shelf().scroll(event.wheel.direction ==
                                               SDL_MOUSEWHEEL_FLIPPED
                                           ? -event.wheel.y
                                           : event.wheel.y);
                dirty = 3;
            } else if (event.type == SDL_MOUSEMOTION) {
                desktop.mouse_x = event.motion.x;
                desktop.mouse_y = event.motion.y;
                desktop.mouse_visible = true;
                dirty = 3;
            } else if (event.type == SDL_MOUSEBUTTONDOWN) {
                held = Action::None;
                held_axis = false;
                desktop.mouse_x = event.button.x;
                desktop.mouse_y = event.button.y;
                desktop.mouse_visible = true;
                if (event.button.button == SDL_BUTTON_LEFT)
                    renderer.click(desktop, event.button.x, event.button.y);
                if (event.button.button == SDL_BUTTON_RIGHT && desktop.library)
                    desktop.handle(Action::Back);
                dirty = 3;
            } else if (event.type == SDL_CONTROLLERBUTTONDOWN &&
                       (event.cbutton.button == SDL_CONTROLLER_BUTTON_BACK ||
                        event.cbutton.button == SDL_CONTROLLER_BUTTON_START)) {
                held = Action::None;
                held_axis = false;
                if (auto it = controllers.find(event.cbutton.which);
                    it != controllers.end() &&
                    SDL_GameControllerGetButton(it->second.get(),
                                                SDL_CONTROLLER_BUTTON_BACK) &&
                    SDL_GameControllerGetButton(it->second.get(),
                                                SDL_CONTROLLER_BUTTON_START)) {
                    power_combo = true;
                    desktop.handle(Action::Select);
                    dirty = 3;
                } else {
                    const bool local_flip =
                        desktop.flip_screen &&
                        it != controllers.end() &&
                        is_local_pad(it->second.get());
                    const Uint8 back_btn = local_flip
                                               ? SDL_CONTROLLER_BUTTON_START
                                               : SDL_CONTROLLER_BUTTON_BACK;
                    if (event.cbutton.button == back_btn && desktop.power_menu) {
                        power_combo = true;
                        desktop.handle(Action::Back);
                        dirty = 3;
                    }
                }
            } else if (auto raw_action = translate(event); raw_action != Action::None) {
                bool local_flip = false;
                if (desktop.flip_screen && event.type == SDL_CONTROLLERBUTTONDOWN) {
                    if (auto it = controllers.find(event.cbutton.which);
                        it != controllers.end())
                        local_flip = is_local_pad(it->second.get());
                }
                const Action action =
                    local_flip ? rotate_local_pad(raw_action) : raw_action;
                held = Action::None;
                held_axis = false;
                desktop.mouse_visible = false;
                if ((desktop.library || desktop.browser) &&
                    event.type == SDL_CONTROLLERBUTTONDOWN &&
                    (action == Action::Up || action == Action::Down ||
                     action == Action::Left || action == Action::Right)) {
                    held = action;
                    pad = event.cbutton.which;
                    button = event.cbutton.button;
                    repeat = SDL_GetTicks64() + 350;
                }
#ifdef _WIN32
                if (action == Action::X && !desktop.library)
                    choose_wallpaper(
                        window.get(), renderer, desktop.portuguese);
                else
#endif
                    desktop.handle(action);
                if (desktop.power_request == PowerRequest::Launch) {
                    sfx.play(Sfx::Launch, desktop.ui_sounds);
                    if (desktop.ui_sounds)
                        SDL_Delay(220);
                } else if (action == Action::Accept) {
                    sfx.play(Sfx::Accept, desktop.ui_sounds);
                } else if (action == Action::Back) {
                    sfx.play(Sfx::Back, desktop.ui_sounds);
                } else if (action == Action::Up || action == Action::Down ||
                           action == Action::Left || action == Action::Right ||
                           action == Action::Previous || action == Action::Next) {
                    sfx.play(Sfx::Move, desktop.ui_sounds);
                }
                dirty = 3;
            }
        } while (desktop.running && SDL_PollEvent(&event));
    }
#ifndef _WIN32
    if (mice_fd >= 0)
        close(mice_fd);
#endif
    desktop.stop_stream_pair();
    return desktop.power_request;
}
} // namespace
int main(int argc, char** argv) {
    try {
        amaori::Desktop desktop;
        int scale = 1;
        for (int i = 1; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--wait-return")
                return wait_return();
            else if (arg == "--2x")
                scale = 2;
            else if (arg == "--pt-BR")
                desktop.portuguese = true;
            else if (arg == "--swap-ab")
                desktop.swap_labels = true;
            else if (arg == "--root" && i + 1 < argc)
                desktop.root = argv[++i];
            else if (arg == "--library" && i + 1 < argc) {
                desktop.root = argv[++i];
                desktop.handle(amaori::Action::Accept);
            }
        }
        desktop.load_settings(desktop.root / "settings.json");
        auto fav = desktop.root / "favorites.json";
        if (!desktop.favorites.open(fav))
            SDL_Log("Cannot load %s. Using session favorites.",
                    fav.string().c_str());
        desktop.stats.open(desktop.root / "stats.json");
        if (std::ifstream played("/run/amaori-played"); played) {
            long long sec = 0;
            std::string folder;
            if (played >> sec && std::getline(played >> std::ws, folder) &&
                !folder.empty())
                desktop.stats.record(
                    std::filesystem::path(
                        std::u8string(folder.begin(), folder.end())),
                    sec);
            played.close();
            std::error_code ec;
            std::filesystem::remove("/run/amaori-played", ec);
        }
        switch (run(scale, desktop)) {
            case amaori::PowerRequest::Poweroff:
                return 10;
            case amaori::PowerRequest::Reboot:
                return 11;
            case amaori::PowerRequest::Launch: {
                if (std::ofstream out("/run/amaori-launch"); out) {
                    auto u8 = desktop.launch_target.generic_u8string();
                    out << std::string(u8.begin(), u8.end()) << '\n';
                    if (!desktop.launch_arg.empty()) {
                        auto a8 = desktop.launch_arg.generic_u8string();
                        out << std::string(a8.begin(), a8.end()) << '\n';
                    }
                }
                return 20;
            }
            default:
                return 0;
        }
    } catch (const std::exception& error) {
        SDL_Log("%s", error.what());
        return 1;
    }
}
