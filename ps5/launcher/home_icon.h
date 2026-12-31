// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// skate.'s picture on the console's home screen: ours with home_icon=1, the game's own again with 0.
// Call only while the game is not running: a changed picture shows after the next restart of the console.
void home_icon_tick(void);
