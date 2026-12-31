// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The plugin's version. The only place to change before a release: scripts/release/check_version.sh refuses a tag that
// does not match RS_VERSION, so the release workflow stops before publishing anything.
#define RS_VERSION "0.2.0"
// What the GoldHEN loader reads (g_pluginVersion): major in the high word, then minor, then patch: 0.1.0 -> 0x00000100.
#define RS_VERSION_HEX 0x00000200u
// The PS5 fork's own release, what the player reads (the start toast and HOME).
#define RS_PS5_VERSION "1.3.0"
// Where its releases are (features/update/release_check.c). GitHub sends an old name on to the new one.
#define RS_PS5_REPOSITORY "RandomLuckyG/ProsperoSkate"
