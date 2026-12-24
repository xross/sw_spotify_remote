// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * The two XK-EVK-XU316 buttons (port 4D bits 0 and 1, low when pressed).
 * Button 0: play/pause on press. Button 1: next on release, or previous if
 * held for HOLD_MS.
 */

#include <xs1.h>
#include "spotify_app.h"

#define SAMPLE_TICKS   (XS1_TIMER_HZ / 50)   // 20 ms, for debouncing
#define HOLD_SAMPLES   (50)                  // 1 s

// Combinable, so that the USB version can run it on one thread with
// token_store()
[[combinable]]
void buttons(in port p_buttons, server interface button_if i_buttons)
{
  timer tmr;
  unsigned t;
  unsigned last = 0x3;    // Both released
  unsigned held = 0;      // Samples button 1 has been held
  int long_press = 0;
  control_t play = CONTROL_NONE, skip = CONTROL_NONE;

  tmr :> t;
  t += SAMPLE_TICKS;
  while (1) {
    select {
      case i_buttons.get() -> control_t control:
        if (play != CONTROL_NONE) {
          control = play;
          play = CONTROL_NONE;
          if (skip != CONTROL_NONE) i_buttons.ready();
        } else {
          control = skip;
          skip = CONTROL_NONE;
        }
        break;

      case tmr when timerafter(t) :> void:
        unsigned now;
        t += SAMPLE_TICKS;
        p_buttons :> now;
        now &= 0x3;

        // Button 0 pressed
        if ((last & 1) && !(now & 1)) {
          play = CONTROL_PLAY_PAUSE;
          i_buttons.ready();
        }

        // Button 1: count while held; previous once held long enough
        if (!(now & 2)) {
          if (++held == HOLD_SAMPLES) {
            long_press = 1;
            skip = CONTROL_PREVIOUS;
            i_buttons.ready();
          }
        } else {
          if (!(last & 2) && !long_press) {
            skip = CONTROL_NEXT;
            i_buttons.ready();
          }
          held = 0;
          long_press = 0;
        }
        last = now;
        break;
    }
  }
}
