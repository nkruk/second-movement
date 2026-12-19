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

#ifndef ZAZEN_FACE_H_
#define ZAZEN_FACE_H_

/*
 * ZAZEN face
 * A quiet meditation timer, based on the timer face.
 *
 * Sessions can be 30 (default), 20, 35, 40, 45 or 15 minutes long. When a
 * session ends, the watch can signal it in two ways, each switchable on or off:
 *
 *   - Sound: a single, short, soft beep (the quietest volume the firmware
 *     offers), only to mark that the sitting is over. No alarm sequence.
 *   - Light: an attention-catching LED sequence (bursts of green, red and
 *     yellow flashes) that runs for 3, 5 or 10 seconds. Any button stops it.
 *
 * How to use in NORMAL mode:
 *   - Short-press ALARM to cycle the session length: 30, 20, 35, 40, 45, 15 min.
 *   - Long-press ALARM to start the session.
 *   - While running, short-press ALARM to pause or resume, and long-press
 *     ALARM to cancel.
 *   - Long-press LIGHT to enter settings.
 *
 * How to use in SETTINGS mode:
 *   - Short-press LIGHT to move to the next setting:
 *       BEEP  y/n     soft beep at the end of the session
 *       FLASH y/n     LED sequence at the end of the session
 *       SEC   3/5/10  length of the LED sequence in seconds (only if FLASH is y)
 *   - Short-press ALARM to change the blinking value.
 *   - Long-press LIGHT to go back to normal mode.
 *
 * The SIGNAL indicator shows that the beep is on; the BELL indicator shows a
 * session is running (it blinks while paused).
 */

#include "movement.h"

typedef enum {
    zazen_waiting,
    zazen_running,
    zazen_pausing,
    zazen_setting,
} zazen_mode_t;

typedef struct {
    uint32_t target_ts;
    uint32_t now_ts;
    uint16_t paused_left;
    uint8_t pausing_seconds;
    uint8_t watch_face_index;
    uint8_t alert_ticks;            // LED sequence ticks left to play (16 per second)
    uint8_t interval_index : 3;     // index into the session lengths
    uint8_t flash_index : 2;        // index into the LED sequence lengths
    uint8_t settings_page : 2;
    bool sound_enabled : 1;
    bool light_enabled : 1;
    bool swallow_button_up : 1;     // a button press dismissed the alert: ignore its release
    bool is_active : 1;             // this face is in the foreground
    bool pending_beep : 1;          // play the end beep once the face comes to the front
    zazen_mode_t mode : 3;
} zazen_state_t;

void zazen_face_setup(uint8_t watch_face_index, void ** context_ptr);
void zazen_face_activate(void *context);
bool zazen_face_loop(movement_event_t event, void *context);
void zazen_face_resign(void *context);

#define zazen_face ((const watch_face_t){ \
    zazen_face_setup, \
    zazen_face_activate, \
    zazen_face_loop, \
    zazen_face_resign, \
    NULL, \
})

#endif // ZAZEN_FACE_H_
