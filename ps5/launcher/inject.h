// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

// printf that also appends to /data/ProsperoSkate/launcher.log: the network connection may drop mid-load.
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// A text progress bar as a notification, at most one every 3 seconds (the game looks frozen meanwhile).
void progress(int percent);
void take_rights(void);
int write_code(pid_t pid, intptr_t addr, const void *data, size_t len);
void notify(const char *text);
// Loads the embedded plugin into the game held at `gate` and calls plugin_load. Restores the gate and lets the
// game continue on every path. Returns 0 if plugin_load returned 0.
int inject_plugin(pid_t pid, intptr_t gate, const uint8_t *gate_bytes, size_t gate_len);
