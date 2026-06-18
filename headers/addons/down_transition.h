#ifndef DOWN_TRANSITION_H_
#define DOWN_TRANSITION_H_

#include "gpaddon.h"
#include "GamepadEnums.h"
#include "BoardConfig.h"
#include "enums.pb.h"

// =====================================================================
//  CONFIGURABLE: suppression window length, in milliseconds.
//  This is the ONLY value you normally need to change to tune timing.
// =====================================================================
#ifndef DOWN_TRANSITION_WINDOW_MS
#define DOWN_TRANSITION_WINDOW_MS 17
#endif

// Module name (shown in logs / add-on listing)
#define DownTransitionName "DownTransitionFilter"

class DownTransitionAddon : public GPAddon
{
public:
    virtual bool available();
    virtual void setup();
    virtual void preprocess();
    virtual void process() {}          // unused: all work happens in preprocess()
    virtual void postprocess(bool sent) {}
    virtual void reinit() {}
    virtual void bootProcess() {}
    virtual std::string name() { return DownTransitionName; }

private:
    uint8_t  prevDpad       = 0;       // physical d-pad from the previous loop
    bool     timerActive    = false;   // is a suppression window currently open?
    uint32_t timerStart     = 0;       // ms timestamp when the down-only span began
    uint8_t  suppressMask   = 0;       // GAMEPAD_MASK_LEFT or _RIGHT to reject
    uint16_t triggerButtons = 0;       // button snapshot when the span began

    // L+D+R overlap tracking. While the overlap is held, SOCD-neutral already
    // outputs DOWN-only, so the down-only span effectively starts at overlap
    // entry, not at the moment the old horizontal is released.
    bool     overlapActive  = false;   // currently in L+D+R?
    uint32_t overlapStart   = 0;       // ms timestamp when L+D+R began
    uint16_t overlapButtons = 0;       // button snapshot at overlap entry

    // UP-before-DOWN attack block. Latched true on entry into the both-held
    // state only when UP was already held and DOWN is the new addition;
    // cleared the instant either direction releases.
    bool     udBlockActive  = false;   // block attacks while UP+DOWN held?
};

#endif // DOWN_TRANSITION_H_