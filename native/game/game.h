#pragma once
// Runs the game until it ends. Needs a window (or an offscreen surface) and the data folders set first.
void game_run();
void game_request_quit();
bool game_quit_requested();
bool game_half_rate();  // 30 pictures a second; the game itself keeps its 60 steps
void game_sound_pause(bool pause);
unsigned game_gl_error();  // first OpenGL error since the last call
