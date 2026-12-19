/*
 * MIT License
 *
 * Copyright (c) 2026 Nicolás Kruk, based on Andreas Nebinger's timer_face
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zazen_face.h"
#include "watch.h"
#include "watch_utility.h"

// Session lengths in minutes, in the order the ALARM button cycles through them.
static const uint8_t _intervals[] = {30, 20, 35, 40, 45, 15};
#define ZAZEN_NUM_INTERVALS (sizeof(_intervals) / sizeof(_intervals[0]))

// Length of the LED sequence in seconds.
static const uint8_t _flash_seconds[] = {3, 5, 10};
#define ZAZEN_NUM_FLASH_LENGTHS (sizeof(_flash_seconds) / sizeof(_flash_seconds[0]))

// The end-of-session beep: one short, soft note. A6 sits below the piezo's
// loudest range, which keeps it gentle. Override these at build time to tune it.
#ifndef ZAZEN_BEEP_NOTE
#define ZAZEN_BEEP_NOTE BUZZER_NOTE_A6
#endif
#ifndef ZAZEN_BEEP_TICKS
#define ZAZEN_BEEP_TICKS 12     // in 1/64 s, so about 190 ms
#endif
static const int8_t _sound_seq_end[] = {ZAZEN_BEEP_NOTE, ZAZEN_BEEP_TICKS, 0};

// The LED sequence runs at 16 ticks per second. Each second is one burst of
// three quick flashes (green, red, yellow) followed by half a second of dark,
// so the contrast catches the eye even with eyes half closed.
#define ZAZEN_ALERT_TICK_FREQ 16
typedef enum { LED_OFF = 0, LED_GREEN, LED_RED, LED_YELLOW } zazen_led_t;
static const uint8_t _led_pattern[ZAZEN_ALERT_TICK_FREQ] = {
    LED_GREEN, LED_GREEN, LED_OFF,
    LED_RED, LED_RED, LED_OFF,
    LED_YELLOW, LED_YELLOW, LED_OFF,
    LED_OFF, LED_OFF, LED_OFF, LED_OFF, LED_OFF, LED_OFF, LED_OFF,
};

static void _set_led(zazen_led_t color) {
    switch (color) {
        case LED_GREEN:  movement_force_led_on(0x00, 0xFF, 0x00); break;
        case LED_RED:    movement_force_led_on(0xFF, 0x00, 0x00); break;
        case LED_YELLOW: movement_force_led_on(0xFF, 0xFF, 0x00); break;
        default:         movement_force_led_off(); break;
    }
}

static uint32_t _now_ts(void) {
    return watch_utility_date_time_to_unix_time(watch_rtc_get_date_time(), movement_get_current_timezone_offset());
}

static void _start(zazen_state_t *state) {
    state->now_ts = _now_ts();
    if (state->mode == zazen_pausing)
        state->target_ts = state->now_ts + state->paused_left;
    else
        state->target_ts = state->now_ts + _intervals[state->interval_index] * 60;
    watch_date_time_t target_dt = watch_utility_date_time_from_unix_time(state->target_ts, movement_get_current_timezone_offset());
    state->mode = zazen_running;
    movement_schedule_background_task_for_face(state->watch_face_index, target_dt);
}

static void _reset(zazen_state_t *state) {
    state->mode = zazen_waiting;
    movement_cancel_background_task_for_face(state->watch_face_index);
    watch_clear_indicator(WATCH_INDICATOR_BELL);
}

static void _stop_alert(zazen_state_t *state) {
    if (state->alert_ticks == 0) return;
    state->alert_ticks = 0;
    movement_force_led_off();
    movement_request_tick_frequency(1);
}

static void _draw(zazen_state_t *state, uint8_t subsecond) {
    char buf[11];

    if (state->alert_ticks) {
        watch_clear_colon();
        watch_display_text(WATCH_POSITION_BOTTOM, " DONE ");
        watch_display_text(WATCH_POSITION_TOP_RIGHT, "  ");
        return;
    }

    if (state->sound_enabled) watch_set_indicator(WATCH_INDICATOR_SIGNAL);
    else watch_clear_indicator(WATCH_INDICATOR_SIGNAL);

    switch (state->mode) {
        case zazen_pausing:
            if (state->pausing_seconds % 2) watch_clear_indicator(WATCH_INDICATOR_BELL);
            else watch_set_indicator(WATCH_INDICATOR_BELL);
            // only redraw the digits on the first second of the pause
            if (state->pausing_seconds != 1) return;
            // fall through
        case zazen_running: {
            uint32_t delta = state->target_ts > state->now_ts ? state->target_ts - state->now_ts : 0;
            if (state->mode == zazen_running) watch_set_indicator(WATCH_INDICATOR_BELL);
            snprintf(buf, sizeof(buf), "%02u%02u%02u",
                     (unsigned)(delta / 3600), (unsigned)((delta / 60) % 60), (unsigned)(delta % 60));
            watch_set_colon();
            break;
        }
        case zazen_waiting:
            snprintf(buf, sizeof(buf), "00%02u00", _intervals[state->interval_index]);
            watch_set_colon();
            break;
        case zazen_setting:
            watch_clear_colon();
            switch (state->settings_page) {
                case 0:
                    snprintf(buf, sizeof(buf), " BEEP%c", state->sound_enabled ? 'y' : 'n');
                    break;
                case 1:
                    snprintf(buf, sizeof(buf), "FLASH%c", state->light_enabled ? 'y' : 'n');
                    break;
                default:
                    snprintf(buf, sizeof(buf), " SEC%2u", _flash_seconds[state->flash_index]);
                    break;
            }
            // blink the value being edited
            if (subsecond % 2) {
                buf[5] = ' ';
                if (state->settings_page == 2) buf[4] = ' ';
            }
            break;
    }

    watch_display_text(WATCH_POSITION_BOTTOM, buf);
    watch_display_text(WATCH_POSITION_TOP_RIGHT, "  ");
}

static void _next_setting(zazen_state_t *state) {
    state->settings_page = (state->settings_page + 1) % 3;
    // the flash length only matters when the light is on
    if (state->settings_page == 2 && !state->light_enabled) state->settings_page = 0;
}

static void _change_setting(zazen_state_t *state) {
    switch (state->settings_page) {
        case 0:
            state->sound_enabled = !state->sound_enabled;
            break;
        case 1:
            state->light_enabled = !state->light_enabled;
            break;
        default:
            state->flash_index = (state->flash_index + 1) % ZAZEN_NUM_FLASH_LENGTHS;
            break;
    }
}

static void _play_end_beep(void) {
    // Called straight on the buzzer, so the user's alarm volume doesn't apply:
    // this beep is always played at the soft volume.
    watch_buzzer_play_sequence_with_volume((int8_t *)_sound_seq_end, NULL, WATCH_BUZZER_VOLUME_SOFT);
}

static void _session_done(zazen_state_t *state) {
    _reset(state);

    if (!state->light_enabled) {
        if (state->sound_enabled) _play_end_beep();
        return;
    }

    state->alert_ticks = _flash_seconds[state->flash_index] * ZAZEN_ALERT_TICK_FREQ;
    if (state->is_active) {
        // already on screen: start the LED sequence right away
        movement_request_tick_frequency(ZAZEN_ALERT_TICK_FREQ);
        if (state->sound_enabled) _play_end_beep();
        _draw(state, 0);
    } else {
        // Bring this face to the front, so it receives the fast ticks that drive
        // the LED. Switching faces plays the button note, which would cut the beep
        // short, so the beep waits for activation.
        state->pending_beep = state->sound_enabled;
        movement_request_wake();
        movement_move_to_face(state->watch_face_index);
    }
}

void zazen_face_setup(uint8_t watch_face_index, void ** context_ptr) {
    if (*context_ptr == NULL) {
        *context_ptr = malloc(sizeof(zazen_state_t));
        zazen_state_t *state = (zazen_state_t *)*context_ptr;
        memset(*context_ptr, 0, sizeof(zazen_state_t));
        state->watch_face_index = watch_face_index;
        state->interval_index = 0;  // 30 minutes
        state->flash_index = 1;     // 5 seconds
        state->sound_enabled = true;
        state->light_enabled = true;
    }
}

void zazen_face_activate(void *context) {
    zazen_state_t *state = (zazen_state_t *)context;
    watch_display_text_with_fallback(WATCH_POSITION_TOP_LEFT, "ZEN", "ZA");
    watch_set_colon();
    state->is_active = true;
    state->swallow_button_up = false;

    if (state->alert_ticks) {
        movement_request_tick_frequency(ZAZEN_ALERT_TICK_FREQ);
        if (state->pending_beep) {
            state->pending_beep = false;
            _play_end_beep();
        }
        return;
    }

    if (state->mode == zazen_running) {
        state->now_ts = _now_ts();
        watch_set_indicator(WATCH_INDICATOR_BELL);
    } else {
        state->pausing_seconds = 1;
    }
}

bool zazen_face_loop(movement_event_t event, void *context) {
    zazen_state_t *state = (zazen_state_t *)context;
    uint8_t subsecond = event.subsecond;

    // While the LED sequence plays, any button press only dismisses it.
    if (state->alert_ticks) {
        switch (event.event_type) {
            case EVENT_LIGHT_BUTTON_DOWN:
            case EVENT_ALARM_BUTTON_DOWN:
            case EVENT_MODE_BUTTON_DOWN:
                _stop_alert(state);
                state->swallow_button_up = true;
                _draw(state, 0);
                return true;
            case EVENT_TICK: {
                uint8_t total = _flash_seconds[state->flash_index] * ZAZEN_ALERT_TICK_FREQ;
                uint8_t step = (total - state->alert_ticks) % ZAZEN_ALERT_TICK_FREQ;
                _set_led(_led_pattern[step]);
                state->alert_ticks--;
                if (state->alert_ticks == 0) {
                    movement_force_led_off();
                    movement_request_tick_frequency(1);
                }
                _draw(state, 0);
                return true;
            }
            case EVENT_ACTIVATE:
                _draw(state, 0);
                return true;
            case EVENT_TIMEOUT:
            case EVENT_LOW_ENERGY_UPDATE:
                // stay on this face until the sequence is over
                return true;
            default:
                break;
        }
    }

    // Ignore the release (and any long press) of the button that dismissed the alert.
    if (state->swallow_button_up) {
        switch (event.event_type) {
            case EVENT_LIGHT_BUTTON_UP:
            case EVENT_ALARM_BUTTON_UP:
            case EVENT_MODE_BUTTON_UP:
            case EVENT_LIGHT_LONG_UP:
            case EVENT_ALARM_LONG_UP:
            case EVENT_MODE_LONG_UP:
                state->swallow_button_up = false;
                return true;
            case EVENT_LIGHT_LONG_PRESS:
            case EVENT_ALARM_LONG_PRESS:
            case EVENT_MODE_LONG_PRESS:
                return true;
            default:
                break;
        }
    }

    switch (event.event_type) {
        case EVENT_ACTIVATE:
            _draw(state, subsecond);
            break;
        case EVENT_TICK:
            if (state->mode == zazen_running) state->now_ts++;
            else if (state->mode == zazen_pausing) state->pausing_seconds++;
            _draw(state, subsecond);
            break;
        case EVENT_LIGHT_BUTTON_DOWN:
            switch (state->mode) {
                case zazen_running:
                case zazen_pausing:
                    movement_illuminate_led();
                    break;
                case zazen_setting:
                    _next_setting(state);
                    break;
                default:
                    break;
            }
            _draw(state, subsecond);
            break;
        case EVENT_LIGHT_BUTTON_UP:
            // in waiting mode a long press enters settings, so light up on release
            if (state->mode == zazen_waiting) movement_illuminate_led();
            break;
        case EVENT_LIGHT_LONG_PRESS:
            if (state->mode == zazen_waiting) {
                state->mode = zazen_setting;
                state->settings_page = 0;
                movement_request_tick_frequency(4);
            } else if (state->mode == zazen_setting) {
                state->mode = zazen_waiting;
                movement_request_tick_frequency(1);
            }
            _draw(state, subsecond);
            break;
        case EVENT_ALARM_BUTTON_UP:
            switch (state->mode) {
                case zazen_waiting:
                    state->interval_index = (state->interval_index + 1) % ZAZEN_NUM_INTERVALS;
                    break;
                case zazen_running:
                    state->mode = zazen_pausing;
                    state->pausing_seconds = 0;
                    state->paused_left = state->target_ts - state->now_ts;
                    movement_cancel_background_task_for_face(state->watch_face_index);
                    break;
                case zazen_pausing:
                    _start(state);
                    break;
                case zazen_setting:
                    _change_setting(state);
                    subsecond = 0;
                    break;
            }
            _draw(state, subsecond);
            break;
        case EVENT_ALARM_LONG_PRESS:
            switch (state->mode) {
                case zazen_waiting:
                    _start(state);
                    if (movement_button_should_sound()) movement_play_note(BUZZER_NOTE_C7, 50);
                    break;
                case zazen_running:
                case zazen_pausing:
                    _reset(state);
                    if (movement_button_should_sound()) movement_play_note(BUZZER_NOTE_C7, 50);
                    break;
                default:
                    break;
            }
            _draw(state, subsecond);
            break;
        case EVENT_BACKGROUND_TASK:
            _session_done(state);
            break;
        case EVENT_MODE_LONG_PRESS:
        case EVENT_TIMEOUT:
            movement_move_to_face(0);
            break;
        default:
            movement_default_loop_handler(event);
            break;
    }

    return true;
}

void zazen_face_resign(void *context) {
    zazen_state_t *state = (zazen_state_t *)context;
    _stop_alert(state);
    state->is_active = false;
    state->pending_beep = false;
    state->swallow_button_up = false;
    if (state->mode == zazen_setting) {
        state->settings_page = 0;
        state->mode = zazen_waiting;
    }
}
