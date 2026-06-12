#include "addons/down_transition.h"
#include "storagemanager.h"
#include "pico/time.h"

// =====================================================================
//  Attack-button mask for the "UP+DOWN -> reject attacks" rule below.
//  Defined here (not in the header) so the header stays untouched.
//
//  Default = the 8 action buttons (B1-B4 + L1/R1/L2/R2).
//  Start/Select (S1/S2), Home (A1/A2) and L3/R3 are intentionally
//  NOT included. Edit this list if your notion of "attack" differs:
//    - 6-button only:  drop L2 / R2
//    - everything:     add S1 | S2 | A1 | A2 | L3 | R3
// =====================================================================
#define DOWN_TRANSITION_ATTACK_MASK                                         \
    (GAMEPAD_MASK_B1 | GAMEPAD_MASK_B2 | GAMEPAD_MASK_B3 | GAMEPAD_MASK_B4 | \
     GAMEPAD_MASK_L1 | GAMEPAD_MASK_R1 | GAMEPAD_MASK_L2 | GAMEPAD_MASK_R2)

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
// analog conversion).
void DownTransitionAddon::preprocess()
{
    Gamepad *gamepad = Storage::getInstance().GetGamepad();

    const uint8_t  origDpad = gamepad->state.dpad;      // physical d-pad this loop
    const uint16_t buttons  = gamepad->state.buttons;   // snapshot (pre-modification)
    const uint32_t now      = to_ms_since_boot(get_absolute_time());

    const bool up    = origDpad & GAMEPAD_MASK_UP;
    const bool down  = origDpad & GAMEPAD_MASK_DOWN;
    const bool left  = origDpad & GAMEPAD_MASK_LEFT;
    const bool right = origDpad & GAMEPAD_MASK_RIGHT;

    const bool prevDown  = prevDpad & GAMEPAD_MASK_DOWN;
    const bool prevLeft  = prevDpad & GAMEPAD_MASK_LEFT;
    const bool prevRight = prevDpad & GAMEPAD_MASK_RIGHT;

    // =================================================================
    //  RULE: UP + DOWN pressed simultaneously (physical, pre-SOCD),
    //  regardless of LEFT/RIGHT -> reject all attack buttons this loop.
    //
    //  Stateless: it bites only while both are physically held. The
    //  instant either direction releases, attacks register normally.
    //  Only buttons are touched; the direction is left to SOCD.
    // =================================================================
    if (up && down) {
        gamepad->state.buttons &= ~DOWN_TRANSITION_ATTACK_MASK;
    }

    // =================================================================
    //  FEATURE 1: flipping LEFT<->RIGHT while DOWN is held forces a
    //  DOWN-only gap by briefly rejecting the opposite horizontal.
    //  The prevRight/prevLeft gates skip arming when SOCD already
    //  manufactured the gap during an L+D+R roll-through overlap.
    // =================================================================
    if (!timerActive && down && prevDown) {
        if (prevLeft && !left && !prevRight) {
            // Was LEFT+DOWN (no RIGHT overlap), LEFT now released: reject RIGHT.
            timerActive    = true;
            timerStart     = now;
            suppressMask   = GAMEPAD_MASK_RIGHT;
            triggerButtons = buttons;
        } else if (prevRight && !right && !prevLeft) {
            // Was RIGHT+DOWN (no LEFT overlap), RIGHT now released: reject LEFT.
            timerActive    = true;
            timerStart     = now;
            suppressMask   = GAMEPAD_MASK_LEFT;
            triggerButtons = buttons;
        }
    }

    // While the window is open: suppress, cancel, or expire.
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

    // ---- Remember the PHYSICAL d-pad (pre-modification) for next loop ----
    prevDpad = origDpad;
}