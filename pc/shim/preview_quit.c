#include <SDL.h>

#include "battle_preview.h"

void previewQuitOnEscape(void) {
    const Uint8 *keys = SDL_GetKeyboardState(NULL);

    if (keys != NULL && keys[SDL_SCANCODE_ESCAPE]) {
        SDL_Event ev;

        SDL_zero(ev);
        ev.type = SDL_QUIT; /* what closing the window does (PsyX_Exit) */
        SDL_PushEvent(&ev);
    }
}
