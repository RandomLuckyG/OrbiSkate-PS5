// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Asks GitHub once a start whether a newer ProsperoSkate is out (update_check=1). It only tells: nothing is downloaded or installed.
#ifdef __cplusplus
extern "C" {
#endif
int release_check_start(void);          // its own thread; 0 when it could not start
void release_check_again(void);         // the menu's tile
const char *release_check_newer(void);  // "1.3.0" when one is out, else ""
const char *release_check_text(void);   // for the menu, after the version
#ifdef __cplusplus
}
#endif
