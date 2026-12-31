// SPDX-License-Identifier: GPL-3.0-only
#pragma once

void memory8_start(void); // no game running; does nothing the second time, or while it is turned off
void memory8_tick(void);  // main thread only: the SDK's kernel calls are not made for two threads
int memory8_settled(void); // 0: the last game's memory is still to be put back, do not start another one
int memory8_stop(void);   // 0: ShellCore is as it was, this process may quit
