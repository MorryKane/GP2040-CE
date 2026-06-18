#include "addons/down_transition.h"
#include "storagemanager.h"
#include "pico/time.h"

// =====================================================================
//  Attack-button mask for the "UP-before-DOWN -> reject attacks" rule.
//  Defined here (not in the header) so the header stays minimal.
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
    overlapActive  = false;
    overlapStart   = 0;
    overlapButtons = 0;
    udBlockActive  = false;
}

// Runs every input loop, BEFORE the core gamepad processing (SOCD, d-pad mode,
// analog conversion). Goal: between an opposite pair of down-diagonals the
// game must see a DOWN-only span of ~DOWN_TRANSITION_WINDOW_MS — no more, no
// less. Two things can contribute to that span:
//
//   (a) an L+D+R overlap, which SOCD-neutral already converts to DOWN-only;
//   (b) our suppression of the newly pressed opposite horizontal.
//
// They share ONE budget: the window is timestamped from the moment the
// DOWN-only output actually began. For a direct flip (no overlap) that is the
// release of the old horizontal; for a roll-through it is the overlap entry.
// A fast 3ms roll-through therefore gets ~14ms of added suppression (gap
// guaranteed even if the overlap fell between game samples), while a slow
// 20ms roll-through gets none (no redundant stacking, no eaten diagonal).
void DownTransitionAddon::preprocess()
{
    Gamepad *gamepad = Storage::getInstance().GetGamepad();

    const uint8_t  origDpad = gamepad->state.dpad;      // physical d-pad this loop
    const uint16_t buttons  = gamepad->state.buttons;
    const uint32_t now      = to_ms_since_boot(get_absolute_time());

    const bool up    = origDpad & GAMEPAD_MASK_UP;
    const bool down  = origDpad & GAMEPAD_MASK_DOWN;
    const bool left  = origDpad & GAMEPAD_MASK_LEFT;
    const bool right = origDpad & GAMEPAD_MASK_RIGHT;

    const bool prevUp    = prevDpad & GAMEPAD_MASK_UP;
    const bool prevDown  = prevDpad & GAMEPAD_MASK_DOWN;
    const bool prevLeft  = prevDpad & GAMEPAD_MASK_LEFT;
    const bool prevRight = prevDpad & GAMEPAD_MASK_RIGHT;

    // =================================================================
    //  RULE: block attacks while UP+DOWN are both held, but ONLY when
    //  UP was held BEFORE DOWN. If DOWN was held first, do nothing.
    //  Latch the decision on ENTRY into the both-held state (order can't
    //  be read from a single loop). Independent of F1 below: it only
    //  touches state.buttons, never the d-pad, and uses no F1 state.
    //  LEFT/RIGHT are irrelevant. Inert for any 1<->3 transition.
    // =================================================================
    if (up && down) {
        if (!(prevUp && prevDown)) {
            // Just entered the both-held state: decide order now.
            //   prevUp && !prevDown -> DOWN added after UP -> block.
            //   otherwise (DOWN first, or same-loop press) -> no block.
            udBlockActive = (prevUp && !prevDown);
        }
        // else: still both-held, keep the latched decision.

        if (udBlockActive) {
            gamepad->state.buttons &= ~DOWN_TRANSITION_ATTACK_MASK;
        }
    } else {
        udBlockActive = false;   // not both held -> drop the latch
    }

    // ---- 0. Track the L+D+R overlap ----
    // While L+D+R is held, SOCD-neutral outputs DOWN-only, so the down-only
    // span begins at overlap entry. Snapshot the buttons here too, so a button
    // pressed mid-overlap still cancels the suppression after arming.
    const bool overlapNow = down && left && right;
    if (overlapNow && !overlapActive) {
        overlapActive  = true;
        overlapStart   = now;
        overlapButtons = buttons;
    } else if (!overlapNow) {
        overlapActive = false;   // overlapStart/overlapButtons stay valid for
                                 // the arm logic on this exact loop (see below)
    }

    // ---- 1. Arm: a horizontal was released while DOWN stays held ----
    // Fires on a direct LEFT+DOWN -> RIGHT+DOWN flip (no pure-DOWN frame
    // needed) AND on a roll-through exit (L+D+R -> D+R). The difference is
    // only where the window is timestamped from.
    if (!timerActive && down && prevDown) {
        if (prevLeft && !left) {
            // LEFT released while DOWN held: briefly reject RIGHT.
            timerActive  = true;
            suppressMask = GAMEPAD_MASK_RIGHT;
            if (prevRight) {
                // Roll-through: DOWN-only output (via SOCD) has been running
                // since the overlap began — backdate the window to then.
                timerStart     = overlapStart;
                triggerButtons = overlapButtons;
            } else {
                // Direct flip / clean release: the span starts now.
                timerStart     = now;
                triggerButtons = buttons;
            }
        } else if (prevRight && !right) {
            // RIGHT released while DOWN held: briefly reject LEFT.
            timerActive  = true;
            suppressMask = GAMEPAD_MASK_LEFT;
            if (prevLeft) {
                timerStart     = overlapStart;
                triggerButtons = overlapButtons;
            } else {
                timerStart     = now;
                triggerButtons = buttons;
            }
        }
    }

    // ---- 2. While the window is open: suppress, cancel, or expire ----
    // Note: a roll-through longer than the window arms already-expired and is
    // cancelled right here on the same loop — by design, zero added delay.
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