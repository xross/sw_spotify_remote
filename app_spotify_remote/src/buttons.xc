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
void buttons(in port p_buttons, chanend c_buttons)
{
  timer tmr;
  unsigned t;
  unsigned last = 0x3;    // Both released
  unsigned held = 0;      // Samples button 1 has been held
  int long_press = 0;

  tmr :> t;
  t += SAMPLE_TICKS;
  while (1) {
    select {
      case tmr when timerafter(t) :> void:
        unsigned now;
        t += SAMPLE_TICKS;
        p_buttons :> now;
        now &= 0x3;

        // Button 0 pressed
        if ((last & 1) && !(now & 1)) {
          c_buttons <: BUTTON_PLAY_PAUSE;
        }

        // Button 1: count while held; previous once held long enough
        if (!(now & 2)) {
          if (++held == HOLD_SAMPLES) {
            long_press = 1;
            c_buttons <: BUTTON_PREVIOUS;
          }
        } else {
          if (!(last & 2) && !long_press) {
            c_buttons <: BUTTON_NEXT;
          }
          held = 0;
          long_press = 0;
        }
        last = now;
        break;
    }
  }
}
