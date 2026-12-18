#include "input.hpp"
#include "renderer.hpp"

#include <SDL_image.h>
#include <ctime>
#include <map>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#include <SDL_syswm.h>
#include <commdlg.h>
#endif

namespace {
struct Runtime {
    ~Runtime() {
        TTF_Quit();
        IMG_Quit();
        SDL_Quit();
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

void run(int scale, amaori::Desktop desktop) {
    using namespace amaori;
    SDL_SetMainReady();
#ifdef _WIN32
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
    Runtime runtime;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0)
        throw std::runtime_error(SDL_GetError());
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
    using Controller =
        std::unique_ptr<SDL_GameController, decltype(&SDL_GameControllerClose)>;
    std::map<SDL_JoystickID, Controller> controllers;
    Renderer renderer(canvas.get());
    bool dirty = true;
    auto last = std::time(nullptr);
    while (desktop.running) {
        auto now = std::time(nullptr);
        if (dirty || now / 60 != last / 60) {
            renderer.draw(desktop);
            SDL_RenderPresent(canvas.get());
            last = now;
            dirty = false;
        }
        SDL_Event event;
        if (!SDL_WaitEventTimeout(&event, 1000))
            continue;
        do {
            if (event.type == SDL_CONTROLLERDEVICEADDED) {
                Controller controller(
                    SDL_GameControllerOpen(event.cdevice.which),
                    SDL_GameControllerClose);
                if (controller) {
                    auto id = SDL_JoystickInstanceID(
                        SDL_GameControllerGetJoystick(controller.get()));
                    controllers.emplace(id, std::move(controller));
                }
            } else if (event.type == SDL_CONTROLLERDEVICEREMOVED) {
                controllers.erase(event.cdevice.which);
            } else if (event.type == SDL_WINDOWEVENT ||
                       event.type == SDL_RENDER_TARGETS_RESET) {
                dirty = true;
            } else if (event.type == SDL_RENDER_DEVICE_RESET) {
                renderer = Renderer(canvas.get());
                dirty = true;
            } else if (auto action = translate(event); action != Action::None) {
#ifdef _WIN32
                if (action == Action::X)
                    choose_wallpaper(
                        window.get(), renderer, desktop.portuguese);
                else
#endif
                    desktop.handle(action);
                dirty = true;
            }
        } while (desktop.running && SDL_PollEvent(&event));
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
        amaori::Desktop desktop;
        int scale = 1;
        for (int i = 1; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--2x")
                scale = 2;
            else if (arg == "--pt-BR")
                desktop.portuguese = true;
        }
        run(scale, std::move(desktop));
        return 0;
    } catch (const std::exception& error) {
        SDL_Log("%s", error.what());
        return 1;
    }
}
