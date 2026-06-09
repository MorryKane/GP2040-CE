#include "addons/down_transition.h"
#include "storagemanager.h"
#include "pico/time.h"

// Always enabled (personal-mod / hard-coded stage).
bool DownTransitionAddon::available()
{
    return true;
}

void DownTransitionAddon::setup()
{
    prevDpad       = 0;
    timerActive    = false;
    timerStart     = 0;
    suppressMask   = 0;
    triggerButtons = 0;
}

// Runs every input loop, BEFORE the core gamepad processing (SOCD, d-pad mode,
// analog conversion). When the held horizontal is released while DOWN stays
// held, we briefly reject the *opposite* horizontal so the game always sees a
// DOWN-only gap between down-back and down-forward (and vice versa).
void DownTransitionAddon::preprocess()
{
    Gamepad *gamepad = Storage::getInstance().GetGamepad();

    const uint8_t  origDpad = gamepad->state.dpad;      // physical d-pad this loop
    const uint16_t buttons  = gamepad->state.buttons;
    const uint32_t now      = to_ms_since_boot(get_absolute_time());

    const bool down  = origDpad & GAMEPAD_MASK_DOWN;
    const bool left  = origDpad & GAMEPAD_MASK_LEFT;
    const bool right = origDpad & GAMEPAD_MASK_RIGHT;

    const bool prevDown  = prevDpad & GAMEPAD_MASK_DOWN;
    const bool prevLeft  = prevDpad & GAMEPAD_MASK_LEFT;
    const bool prevRight = prevDpad & GAMEPAD_MASK_RIGHT;

    // ---- 1. Arm: a horizontal was released while DOWN stays held ----
    // This fires even on a direct LEFT+DOWN -> RIGHT+DOWN flip (no pure-DOWN
    // frame needed), because it keys off the previous horizontal disappearing.
    if (!timerActive && down && prevDown) {
        if (prevLeft && !left) {
            // Was LEFT+DOWN, LEFT now released: briefly reject RIGHT.
            timerActive    = true;
            timerStart     = now;
            suppressMask   = GAMEPAD_MASK_RIGHT;
            triggerButtons = buttons;
        } else if (prevRight && !right) {
            // Was RIGHT+DOWN, RIGHT now released: briefly reject LEFT.
            timerActive    = true;
            timerStart     = now;
            suppressMask   = GAMEPAD_MASK_LEFT;
            triggerButtons = buttons;
        }
    }

    // ---- 2. While the window is open: suppress, cancel, or expire ----
    if (timerActive) {
        const bool expired = (uint32_t)(now - timerStart) >= DOWN_TRANSITION_WINDOW_MS;

        // "Other input" = anything that isn't DOWN or the suppressed horizontal.
        const uint8_t allowedDirs  = (uint8_t)(GAMEPAD_MASK_DOWN | suppressMask);
        const bool    otherDir     = (origDpad & ~allowedDirs) != 0;
        const bool    otherButton  = (buttons & ~triggerButtons) != 0;
        const bool    downReleased = !down;

        if (expired || downReleased || otherDir || otherButton) {
            // End the window and let everything register normally.
            timerActive = false;
        } else if (origDpad & suppressMask) {
            // Inside the window and the opposite horizontal is pressed: reject it.
            gamepad->state.dpad &= ~suppressMask;
        }
    }

    // ---- 3. Remember the PHYSICAL d-pad (pre-suppression) for next loop ----
    prevDpad = origDpad;
}
