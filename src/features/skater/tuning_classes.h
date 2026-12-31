// SPDX-License-Identifier: GPL-3.0-or-later
// The physics numbers the game keeps outside its tuning asset, in data-defined classes (on foot jump and run, push, wallies,
// glide...). Their names, layout and defaults are ReSkate's table (Extension/Trainer/trainer_classes.inc); a live copy has no
// name, so it is found by its defaults in memory. Game thread only, but for the search, which has its own.
#pragma once
#include <cstddef>
#include <string>

std::size_t tuning_class_fields();
std::string tuning_class_id(std::size_t field); // "<class>.<field>", lower case; "" for a number that must not be changed
float tuning_class_stock(std::size_t field);
void tuning_class_want(std::size_t field, float value);
void tuning_class_tick(bool in_world, unsigned skaters); // skaters: a count that grows with each new skater
