#pragma once

#include "hal/Keyboard.h"
#include "hal/Trackball.h"
#include "hal/TouchInput.h"
#include "hal/Power.h"

class InputManager {
public:
    void begin(Keyboard* kb, Trackball* tb, TouchInput* touch);
    void setPowerMgr(Power* pm) { _powerMgr = pm; }
    void setTrackballSpeed(uint8_t speed);
    void update();

    // Keyboard events
    bool hasKeyEvent() const { return _hasKey; }
    const KeyEvent& getKeyEvent() const { return _keyEvent; }

    // Any activity (for power wake)
    bool hadActivity() const { return _activity; }
    // Strong activity = keyboard/touch (wakes from screen off)
    // Weak activity = trackball only (wakes from dim, NOT from screen off)
    bool hadStrongActivity() const { return _strongActivity; }

    // Long-press: trackball click held for >= threshold
    bool hadLongPress() const { return _longPress; }

private:
    Keyboard* _kb = nullptr;
    Trackball* _tb = nullptr;
    TouchInput* _touch = nullptr;
    Power* _powerMgr = nullptr;

    bool _hasKey = false;
    KeyEvent _keyEvent;
    bool _activity = false;
    bool _strongActivity = false;
    bool _longPress = false;
    bool _clickPending = false;
    bool _longPressFired = false;
    bool _clickFromScreenOn = true;  // Captured at click DOWN to gate long-press
    unsigned long _clickStartMs = 0;
    unsigned long _lastClickDownMs = 0;
    static constexpr unsigned long LONG_PRESS_MS = 1200;
    static constexpr unsigned long CLICK_DEBOUNCE_MS = 80;

    // Trackball navigation state
    uint8_t _trackballSpeed = 3;
    int8_t _tbAccumX = 0;
    int8_t _tbAccumY = 0;
    unsigned long _lastTbNavTime = 0;
    int8_t trackballThreshold() const;
    unsigned long trackballRateMs() const;

    // Touch polling throttle
    unsigned long _lastTouchPoll = 0;
    static constexpr unsigned long TOUCH_POLL_MS = 20;  // ~50Hz

#ifdef RETIA_BADGE
    // Badge B (Back/Esc) and BOOT (Announce) buttons — edge-detected + debounced.
    bool _bPrev = false;
    bool _bootPrev = false;
    unsigned long _bLastMs = 0;
    unsigned long _bootLastMs = 0;
#endif

#ifdef WIO_TRACKER_L2
    // Wio Tracker L2: USER button (Back, hold = long-press), WAKE button on the
    // I/O expander (screen on/off), and horizontal swipes as left/right keys.
    void updateWioButtons();
    void updateWioSwipe();

    bool _userPending = false;
    bool _userLongFired = false;
    bool _userFromScreenOn = true;
    unsigned long _userStartMs = 0;
    unsigned long _userLastDownMs = 0;

    bool _wakePrev = false;
    unsigned long _wakePollMs = 0;
    static constexpr unsigned long WAKE_POLL_MS = 25;

    bool _swipeTracking = false;
    bool _swipeFired = false;
    int16_t _swipeStartX = 0;
    int16_t _swipeStartY = 0;
    static constexpr int16_t SWIPE_MIN_PX = 60;
#endif
};
