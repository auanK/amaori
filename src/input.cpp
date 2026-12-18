#include "input.hpp"

namespace amaori {
Action translate(const SDL_Event& event) {
    if (event.type == SDL_QUIT)
        return Action::Quit;
    if (event.type == SDL_KEYDOWN) {
        auto key = event.key.keysym.sym;
        if (event.key.repeat && key != SDLK_UP && key != SDLK_DOWN &&
            key != SDLK_LEFT && key != SDLK_RIGHT)
            return Action::None;
        switch (key) {
            case SDLK_UP:
                return Action::Up;
            case SDLK_DOWN:
                return Action::Down;
            case SDLK_LEFT:
                return Action::Left;
            case SDLK_RIGHT:
                return Action::Right;
            case SDLK_RETURN:
                return Action::Accept;
            case SDLK_ESCAPE:
                return Action::Back;
            case SDLK_x:
                return Action::X;
            case SDLK_y:
                return Action::Y;
            case SDLK_q:
                return Action::Previous;
            case SDLK_e:
                return Action::Next;
            case SDLK_F1:
                return Action::Start;
            case SDLK_F2:
                return Action::Select;
        }
    }
    if (event.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (event.cbutton.button) {
            case SDL_CONTROLLER_BUTTON_DPAD_UP:
                return Action::Up;
            case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
                return Action::Down;
            case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
                return Action::Left;
            case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
                return Action::Right;
            case SDL_CONTROLLER_BUTTON_A:
                return Action::Accept;
            case SDL_CONTROLLER_BUTTON_B:
                return Action::Back;
            case SDL_CONTROLLER_BUTTON_X:
                return Action::X;
            case SDL_CONTROLLER_BUTTON_Y:
                return Action::Y;
            case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
                return Action::Previous;
            case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
                return Action::Next;
            case SDL_CONTROLLER_BUTTON_START:
                return Action::Start;
            case SDL_CONTROLLER_BUTTON_BACK:
                return Action::Select;
        }
    }
    return Action::None;
}
} // namespace amaori
