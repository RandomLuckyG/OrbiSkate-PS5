// SPDX-License-Identifier: GPL-3.0-or-later
// Mods in game (src/modmerge/live.cpp): the launcher's catalog (Thunderstore, ReSkate community) and install, the load
// order in /data/ProsperoSkateMods/mods.json, and the live merge (ReSkate live_mods.cpp) into the patch the game mounted.
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

int  mods_install(const char *mod_id);          // download from the catalog + enable in mods.json; 0 = ok (blocking, call off the game thread)
void mods_request_apply(bool reload_level);     // schedule a live merge on the worker thread
bool mods_busy(void);                           // a merge is running
int  mods_enabled_json(char *out, unsigned n);  // JSON array of enabled mods [{"id":..,"version":..}], returns length or -1

// The rest serves the menu (MODS page), the overlay toast and client_tick. Any thread unless said otherwise.
int mods_status(char *out, unsigned n); // 1 while a merge runs, `out` = "Merging <mod>..."
int mods_take_reload(void);             // client_tick, game thread: 1 once after an applied merge asked for a reload
int mods_job_running(void);             // an install, catalog fetch or apply job is running
int mods_message(char *out, unsigned n); // the last job's result for the menu; returns a serial that grows per message
unsigned mods_serial(void);             // grows whenever the installed mods or mods.json change

// Catalog: fetched on a job thread. state 0 never asked, 1 loading, 2 ready, 3 failed.
typedef struct {
    char id[72]; // Thunderstore full_name, also the mod's folder
    char title[72];
    char owner[48];
    char version[24];
    char description[200];
    unsigned long long size, downloads;
    bool installed;
    char created[20], updated[20]; // ISO dates to the second: they sort as text
    int rating;
    bool pinned;
    unsigned long long categories; // bit i: mods_category(i)
} ModsPackage;
void mods_catalog_request(void);
void mods_refresh(void); // the catalog fetched again, failed icons retried, the installed mods read again
int mods_catalog_state(void);
int mods_catalog_count(void);
int mods_catalog_get(int i, ModsPackage *out); // 0 = ok
void mods_install_async(const char *mod_id);
// What the last merge left out of the mods (PC data the PS4 game has not), a line each; its length, 0 when nothing.
int mods_left_out(char *out, unsigned n);
// 1 with the catalog's version when it is newer than `have` (the catalog must be loaded); install_async updates it.
int mods_update_version(const char *name, const char *have, char *out, unsigned n);
int mods_category(int i, char *out, unsigned n); // Thunderstore category i of the catalog; 0 past the last
void mods_cancel(void); // the download under way (an extraction runs to its end)
// The download queue: mods_install_async adds to it, one job works through it. get: 1 while i is in it.
int mods_queue_count(void);
int mods_queue_get(int i, char *out, unsigned n);
int mods_queued(const char *id); // 1 downloading or waiting
void mods_queue_remove(const char *id);
// The catalog entry's icon: 1 with its PNG's path once on the console, else 0 (and the download is queued).
int mods_icon_path(const char *id, char *out, unsigned n);

// mods.json order (highest priority first) and the mods on disk, as the launcher keeps them.
typedef struct {
    char name[72];
    char version[24];
    bool enabled;
} ModsRow;
int mods_installed(ModsRow *rows, int max);        // reads the disk: not every frame
int mods_set_enabled(const char *name, bool on);   // 0 = ok, -1 busy or failed
int mods_move(const char *name, int delta);        // -1 up (higher priority), +1 down; 0 = ok
void mods_install_builtin(void);                   // plugin start, before the merge: the fork's own mods, once each
int mods_delete(const char *name);                 // removes the mod's folder and its mods.json entry; 0 = ok

#ifdef __cplusplus
}
#endif
