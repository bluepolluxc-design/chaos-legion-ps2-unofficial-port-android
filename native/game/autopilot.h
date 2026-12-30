#pragma once
#include <cstdint>
// Hands-free test player: walks to enemies, fights, looks for the places that move a stage on, and explores the rest.
// Off unless a test launch asks for it. 1 = plays by the rules, 2 = life is refilled, 3 = also soul energy, and one hit defeats.
void autopilot_set_mode(int mode);
void autopilot_no_saves();  // go on between stages without saving
int autopilot_state();  // 0 off, 1 playing, 2 paused because someone touches the controls
// Overrides the pad while it is active. Buttons are in the pad's PS2 bit order.
void autopilot_step(uint16_t* buttons, uint8_t* lx, uint8_t* ly);
bool autopilot_is_test();   // a run that starts in the middle: nothing it saves is kept
void autopilot_played();    // answer questions from now on, even without a fight before them
