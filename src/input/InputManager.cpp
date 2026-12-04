#include "InputManager.h"
#include "config/BoardConfig.h"
#ifdef WIO_TRACKER_L2
#include "hal/IOExpander.h"
#include "ui/LvInput.h"
#endif

void InputManager::begin(Keyboard* kb, Trackball* tb, TouchInput* touch) {
    _kb = kb;
    _tb = tb;
    _touch = touch;
#ifdef RETIA_BADGE
    pinMode(BADGE_BTN_B, INPUT_PULLUP);      // Back / Esc
    pinMode(BADGE_BTN_BOOT, INPUT_PULLUP);   // Announce (Ctrl+A hotkey)
#endif
#ifdef WIO_TRACKER_L2
    // No keyboard and no trackball on this board: do not poll either HAL (the
    // keyboard poll would be a failed I2C read on every loop).
    _kb = nullptr;
    _tb = nullptr;
    pinMode(BTN_USER, INPUT_PULLUP);
#endif
}

void InputManager::setTrackballSpeed(uint8_t speed) {
    if (speed < 1) speed = 1;
    if (speed > 5) speed = 5;
    _trackballSpeed = speed;
}

int8_t InputManager::trackballThreshold() const {
#ifdef RETIA_BADGE
    // The badge d-pad emits ONE pulse per press (not a pulse train like a real
    // trackball), so require just one to navigate — otherwise a light press
    // doesn't reach the threshold and only hard/bouncy presses register.
    return 1;
#else
    static const int8_t thresholds[] = {5, 4, 3, 2, 1};
    return thresholds[_trackballSpeed - 1];
#endif
}

unsigned long InputManager::trackballRateMs() const {
    static const unsigned long rates[] = {260, 220, 180, 140, 100};
    return rates[_trackballSpeed - 1];
}

void InputManager::update() {
    _hasKey = false;
    _activity = false;
    _strongActivity = false;
    _longPress = false;

    // Poll keyboard
    if (_kb) {
        _kb->update();
        if (_kb->hasEvent()) {
            _keyEvent = _kb->getEvent();
            _hasKey = true;
            _activity = true;
            _strongActivity = true;
        }
    }

    // Poll trackball — convert deltas to nav KeyEvents
    if (_tb) {
        _tb->update();
        if (_tb->hadMovement()) {
            _activity = true;  // Movement is weak — only wakes from dim
        }

        // Generate nav events from trackball movement (click handled below via GPIO).
        // Skip entirely when screen is off so a backpacked device doesn't accumulate
        // phantom up/down/left/right keypresses or wake from movement.
        bool screenOn = !_powerMgr || _powerMgr->isScreenOn();
        if (!_hasKey && screenOn) {
            unsigned long now = millis();

            // Accumulate deltas, clamp to ±20
            _tbAccumX += _tb->lastDeltaX();
            _tbAccumY += _tb->lastDeltaY();
            if (_tbAccumX > 20) _tbAccumX = 20;
            if (_tbAccumX < -20) _tbAccumX = -20;
            if (_tbAccumY > 20) _tbAccumY = 20;
            if (_tbAccumY < -20) _tbAccumY = -20;

            if (now - _lastTbNavTime >= trackballRateMs()) {
                int8_t absX = _tbAccumX < 0 ? -_tbAccumX : _tbAccumX;
                int8_t absY = _tbAccumY < 0 ? -_tbAccumY : _tbAccumY;
                bool yDominant = absY >= absX;
                int8_t threshold = trackballThreshold();

                if (yDominant && absY >= threshold) {
                    _keyEvent = {};
                    if (_tbAccumY < 0) _keyEvent.up = true;
                    else               _keyEvent.down = true;
                    _hasKey = true;
                    _activity = true;
                    _strongActivity = true;
                    _lastTbNavTime = now;
                    _tbAccumX = 0;
                    _tbAccumY = 0;
                }
                else if (!yDominant && absX >= threshold) {
                    _keyEvent = {};
                    if (_tbAccumX < 0) _keyEvent.left = true;
                    else               _keyEvent.right = true;
                    _hasKey = true;
                    _activity = true;
                    _strongActivity = true;
                    _lastTbNavTime = now;
                    _tbAccumX = 0;
                    _tbAccumY = 0;
                }
            }
        }

        // Click / long-press detection via GPIO (deferred click with debounce)
        // Short click fires on button RELEASE; long press fires after hold threshold
        // Debounce: require GPIO HIGH for CLICK_DEBOUNCE_MS before accepting release
        bool clickDown = (digitalRead(TBALL_CLICK) == LOW);

        if (clickDown) {
            _lastClickDownMs = millis();  // Track last time GPIO was LOW
            if (!_clickPending) {
                // Button just went down — start tracking, don't fire yet
                _clickPending = true;
                _longPressFired = false;
                _clickStartMs = millis();
                // Capture screen state BEFORE activity wakes it, so long-press
                // doesn't blank a freshly-woken screen (wake-then-blank ping-pong)
                _clickFromScreenOn = _powerMgr ? _powerMgr->isScreenOn() : true;
                _activity = true;
                _strongActivity = true;  // Click wakes from screen off
            } else if (!_longPressFired && millis() - _clickStartMs >= LONG_PRESS_MS) {
                // Long press threshold reached — only emit if click started screen-on
                if (_clickFromScreenOn) {
                    _longPress = true;
                }
                _longPressFired = true;
                _hasKey = false;  // Suppress any concurrent events
                _activity = true;
                _strongActivity = true;
            }
        } else if (_clickPending) {
            // GPIO is HIGH — only accept release after debounce period
            if (millis() - _lastClickDownMs >= CLICK_DEBOUNCE_MS) {
                _clickPending = false;
                // Suppress wake-click: if the press began with the screen off,
                // the click's job was just to wake the device, not to confirm.
                if (!_longPressFired && !_hasKey && _clickFromScreenOn) {
                    _keyEvent = {};
                    _keyEvent.enter = true;
                    _keyEvent.character = '\n';
                    _hasKey = true;
                    _activity = true;
                    _strongActivity = true;
                    _lastTbNavTime = millis();
                    _tbAccumX = 0;
                    _tbAccumY = 0;
                }
                _longPressFired = false;
            }
            // If GPIO was LOW too recently, ignore — likely bounce
        }
    }

    // Touch activity check — throttled to ~50Hz.
    // Suppressed while screen is off (pocket-carry safety: prevents
    // accidental wakes from pressure on the touch panel).
    if (_touch && (!_powerMgr || _powerMgr->isScreenOn())) {
        unsigned long now = millis();
        if (now - _lastTouchPoll >= TOUCH_POLL_MS) {
            _lastTouchPoll = now;
            _touch->update();
            if (_touch->isTouched()) {
                _activity = true;
                _strongActivity = true;
            }
#ifdef WIO_TRACKER_L2
            updateWioSwipe();
#endif
        }
    }

#ifdef WIO_TRACKER_L2
    updateWioButtons();
#endif

#ifdef RETIA_BADGE
    // Badge hardware buttons beyond the d-pad + A(click):
    //   B (GPIO7)    -> Back / Esc (character 0x1B)
    //   BOOT (GPIO0) -> Announce   (Ctrl+A hotkey)
    // Edge-detected on press with a short debounce; injected as KeyEvents so the
    // existing dispatch (screen handleKey / hotkeys / LVGL) handles them.
    {
        unsigned long now = millis();
        bool bDown = (digitalRead(BADGE_BTN_B) == LOW);
        if (bDown && !_bPrev && (now - _bLastMs > 120)) {
            _bLastMs = now;
            _keyEvent = {};
            _keyEvent.character = 0x1B;   // Esc / Back
            _hasKey = true;
            _activity = true;
            _strongActivity = true;
        }
        _bPrev = bDown;

        bool bootDown = (digitalRead(BADGE_BTN_BOOT) == LOW);
        if (bootDown && !_bootPrev && (now - _bootLastMs > 250)) {
            _bootLastMs = now;
            _keyEvent = {};
            _keyEvent.ctrl = true;
            _keyEvent.character = 'a';    // Ctrl+A hotkey -> Announce
            _hasKey = true;
            _activity = true;
            _strongActivity = true;
        }
        _bootPrev = bootDown;
    }
#endif
}

#ifdef WIO_TRACKER_L2
// A mostly-horizontal drag of SWIPE_MIN_PX becomes one left/right key event
// (the arrow points the way the finger moved). That gives a touch-only board
// the two keys the UI needs besides tapping: adjusting a setting that is being
// edited, and cycling tabs. Fires once per touch, while the finger is still
// down, and cancels the press so that lifting the finger is not also a tap.
void InputManager::updateWioSwipe() {
    if (!_touch->isTouched()) {
        _swipeTracking = false;
        return;
    }
    if (!_swipeTracking) {
        _swipeTracking = true;
        _swipeFired = false;
        _swipeStartX = _touch->x();
        _swipeStartY = _touch->y();
        return;
    }
    if (_swipeFired || _hasKey) return;

    int dx = _touch->x() - _swipeStartX;
    int dy = _touch->y() - _swipeStartY;
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    if (adx < SWIPE_MIN_PX || adx < 2 * ady) return;

    // Sliding across the on-screen keyboard is typing, not a swipe.
    if (LvInput::touchIsOnKeyboard()) {
        _swipeFired = true;
        return;
    }

    _swipeFired = true;
    LvInput::cancelTouch();
    _keyEvent = {};
    if (dx < 0) _keyEvent.left = true;
    else        _keyEvent.right = true;
    Serial.printf("[INPUT] swipe %s\n", dx < 0 ? "left" : "right");
    _hasKey = true;
    _activity = true;
    _strongActivity = true;
}

void InputManager::updateWioButtons() {
    unsigned long now = millis();
    bool screenOn = !_powerMgr || _powerMgr->isScreenOn();

    // USER button (GPIO0, active low). A short press is Back/Esc, sent on
    // release; holding it is the long-press that the trackball click gives on a
    // T-Deck (context actions, "hold to confirm", or screen off). A press that
    // starts with the screen off only wakes the screen.
    bool userDown = (digitalRead(BTN_USER) == LOW);
    if (userDown) {
        _userLastDownMs = now;
        if (!_userPending) {
            _userPending = true;
            _userLongFired = false;
            _userStartMs = now;
            _userFromScreenOn = screenOn;
            _activity = true;
            _strongActivity = true;
        } else if (!_userLongFired && now - _userStartMs >= LONG_PRESS_MS) {
            if (_userFromScreenOn) _longPress = true;
            _userLongFired = true;
            Serial.println("[INPUT] USER held (long-press)");
            _hasKey = false;
            _activity = true;
            _strongActivity = true;
        }
    } else if (_userPending && now - _userLastDownMs >= CLICK_DEBOUNCE_MS) {
        _userPending = false;
        if (!_userLongFired && _userFromScreenOn) {
            _keyEvent = {};
            _keyEvent.character = 0x1B;   // Esc / Back
            _hasKey = true;
            _activity = true;
            _strongActivity = true;
            Serial.println("[INPUT] USER pressed (Back)");
        }
        _userLongFired = false;
    }

    // WAKE button (expander P0): turns the screen off when it is on, and on
    // when it is off. Polled, because it is not on a GPIO.
    if (now - _wakePollMs >= WAKE_POLL_MS) {
        _wakePollMs = now;
        bool wakeDown = IOExpander::wakeButtonPressed();
        if (wakeDown && !_wakePrev) {
            Serial.printf("[INPUT] WAKE pressed (screen %s)\n", screenOn ? "off" : "on");
            if (screenOn && _powerMgr) {
                // Nothing else from this pass may wake the screen straight back up.
                _hasKey = false;
                _longPress = false;
                _activity = false;
                _strongActivity = false;
                _powerMgr->forceScreenOff();
            } else {
                _activity = true;
                _strongActivity = true;
            }
        }
        _wakePrev = wakeDown;
    }
}
#endif  // WIO_TRACKER_L2
