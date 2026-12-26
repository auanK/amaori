#ifndef AMAORI_INPUT_HPP
#define AMAORI_INPUT_HPP
#include "desktop.hpp"

#include <SDL.h>
namespace amaori {
Action translate(const SDL_Event& event);
}
#endif
