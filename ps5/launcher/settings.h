// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifndef DATA_DIR
#define DATA_DIR "/data/ProsperoSkate"
#endif

// A whole number from the plugin's config.ini, or from its menu.ini (the menu's changes), which wins, as in the plugin.
int setting(const char *key, int fallback);
// Keeps a number in menu.ini, every other line as it was. Only while the game is closed: the plugin writes that file too.
int setting_keep(const char *key, int value);
