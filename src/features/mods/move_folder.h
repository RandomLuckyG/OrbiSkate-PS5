// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The mods of a player of an older release (/data/OrbiSkateMods, or /data/OrbiSkate/mods of the first betas) go to
// /data/ProsperoSkateMods. Once, at start, before anything reads the folder.
void mods_move_folder(void);
// Settings, save and logs of an older release: /data/OrbiSkate to /data/ProsperoSkate. Before the first line of the log. The launcher
// moves the whole folder first (ps5/launcher/main.c); this takes what it could not, file by file.
void data_move_folder(void);
