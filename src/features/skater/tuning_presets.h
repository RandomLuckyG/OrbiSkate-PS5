// SPDX-License-Identifier: GPL-3.0-or-later
// ReSkate's trainer presets and linked values, copied from Extension/Trainer/trainer_presets.{h,cpp}: the file itself needs its
// PC overlay. Skate 3's numbers are read from the submodule (trainer_skate3.inc).
#pragma once
#include <map>
#include <string_view>
#include <vector>

namespace dingosdk::trainer {
// One rule of a built-in preset. `pattern` is lower-case words that a value's id must all contain; a word starting with '!' must
// be absent. A rule multiplies the stock value, or sets it.
struct PresetRule {
    std::string_view pattern;
    bool multiply{true};
    double amount{1};
    bool curves{}; // the rule is for curve and graph multipliers instead of plain values
    bool exact{};  // `pattern` is one whole id, and it may be a single graph point
};
struct BuiltinPreset {
    std::string_view name, note;
    std::vector<PresetRule> rules;
};
struct Link {
    std::string_view value;  // lower-case id of the value the player edits
    std::string_view drives; // lower-case id of a graph multiplier it scales
};
// The game ignores these named values; the graphs on the right are what it reads. Linking them
// lets "ollie height" and "spin speed" be plain numbers instead of graph multipliers.
inline const std::vector<Link> &value_links() {
    static const std::vector<Link> links{
        {"physicsmode.jumpmaxheight", "physicsjump.maxheightvsspeed x"},
        {"physicsmode.jumpminheight", "physicsjump.minheightvsspeed x"},
        {"physicsairstates.maxspinspeed", "physicsbodyspin.propbodyspinvstime x"},
        {"physicsairstates.maxspinspeed", "physicsbodyspin.pbsvst_easy x"},
        {"physicsairstates.maxspinspeed", "physicsbodyspin.maxdeltavstime x"},
        {"physicsairstates.maxspinspeed", "physicsbodyspin.maxdeltavstimeeasy x"},
        // Pushing: the tuning's top pushing speed only gates whether a push may start. The speeds
        // pushes aim for are the push class's (trainer_classes.h), scaled here by the same ratio.
        {"physicspush.maxpushablespeed", "push.maxpushspeedlight"},
        {"physicspush.maxpushablespeed", "push.maxpushspeedmedium"},
        {"physicspush.maxpushablespeed", "push.maxpushspeedstrong"},
        {"physicspush.maxpushablespeed", "push.minmediumpushoverridespeed"},
        // On foot: the jump height is cut to the highest and lowest jump (measured 2026-10-13: base 3 m rose 1.32 m until the
        // highest jump was raised with it), so both move with it.
        {"jump.basejumpheight", "jump.maxjumpheight"},
        {"jump.basejumpheight", "jump.minjumpheight"},
    };
    return links;
}

// Skate 3's own tuning, for the values this game still has under the same class and field name
// and that differ: this game's tuning grew out of Skate 3's. Hardcore and Easy are Skate 3's
// difficulty settings on top of the same set.
namespace {
struct Skate3Value {
    std::string_view id;
    double value;
};
#include "Extension/Trainer/trainer_skate3.inc"
template <class Rows> std::vector<PresetRule> skate3_rules(const Rows &difficulty) {
    std::map<std::string_view, double> values;
    for (const auto &row : skate3_normal) values[row.id] = row.value;
    for (const auto &row : difficulty) values[row.id] = row.value;
    std::vector<PresetRule> rules;
    for (const auto &[id, value] : values) rules.push_back({id, false, value, false, true});
    return rules;
}
} // namespace

// Patterns are matched against the lower-case ids the game's own data gives its tuning
// (run `trainer dump` for the list), so a preset reaches every value a pattern names in
// whatever build is running and simply skips the ones that build lacks.
inline const std::vector<BuiltinPreset> &builtin_presets() {
    static const std::vector<BuiltinPreset> presets{
        // Rules name values the game was found to read (trainer_used.inc) or linked values
        // (value_links). Jump height comes from the PhysicsJump height graphs; body flips
        // from FlipScalar and FlipMaxSpeed unless PerfectBodyFlips forces exactly one rotation;
        // body spins from the PhysicsBodyspin graphs and MaxAutoBodySpinSpeed. The top pushing
        // speed is the trainer's own doing (set_push_top); the game skips its other push values.
        {"Super Ollie", "Huge ollies: about three times the height at any speed.",
         {{"physicsmode.jumpmaxheight", true, 3.0}, {"physicsmode.jumpminheight", true, 3.0},
          {"physicsjump.absoluteminheight", true, 2.0}, {"physicsjump.jumpybonusmax", true, 3.0},
          {"physicsmode.grindjump", true, 2.5}}},
        {"Grind Pop", "Pops out of grinds, board slides and nose and tail slides go twice as high, quick pops included.",
         {{"physicsmode.grindjump", true, 2.0}}},
        {"Easy Body Flips", "Front flips and back flips start from much lower pops.",
         {{"physicsairstates.minbodyfliptimevsupy", true, 0.3, true}, {"physicsairstates.bodyflipmingrabtimefraction", true, 0.3}}},
        {"Soft Landings", "Land from bigger drops and with more sideways speed before a bail.",
         {{"physicsfootplant.wipeoutmaxlandingspeed", true, 1.5}, {"physicswipeout.maxspeedlandingonboard", true, 1.5}}},
        {"Revert Friction", "Reverts and auto reverts scrub three times the speed, as in the older games.",
         {{"onboard_powerslide.frictionscalar_revert", true, 3.0}, {"onboard_powerslide.frictionscalar_autorevert", true, 3.0}}},
        {"Fast Flips", "Front flips and back flips rotate three times as fast.",
         {{"physicsreckoning.flipscalar", true, 3.0}, {"physicsreckoning.flipmaxspeed", true, 3.0},
          {"physicsmode.perfectbodyflips", false, 0.0}}},
        {"Fast Spins", "Body spins rotate three times as fast.",
         {{"physicsairstates.maxspinspeed", true, 3.0}, {"physicsmode.maxautobodyspinspeed", true, 3.0}}},
        {"Realistic", "Lower pop, slower pushing and rotation, earlier speed wobble, easier to bail.",
         {{"physicsmode.jumpmaxheight", true, 0.75}, {"physicsmode.jumpminheight", true, 0.8},
          {"physicsmode.grindjump", true, 0.8}, {"physicspush.maxpushablespeed !camera", true, 0.75},
          {"physicsmode.speedwobblestartspeed", true, 0.7},
          {"physicsreckoning.flipscalar", true, 0.8}, {"physicsairstates.maxspinspeed", true, 0.75},
          {"physicsmode.maxautobodyspinspeed", true, 0.75}, {"physicsmode.grindlockdist", true, 0.7}, {"jump.basejumpheight", true, 0.85}, {"jump.maxjumpheight", true, 0.85},
          {"locomotion.sprintspeed", true, 0.85}, {"wipeoutfallspeed.", true, 0.8},
          {"physicswipeout.wipeout_ maxspeed", true, 0.8}, {"physicsmode.wipeout_ acceleration", true, 0.8}}},
        // Realistic with the game's help turned down, for players used to skating games without
        // it. Every value Realistic changes goes at least as far (Test/presets_tests.cpp). The
        // rest turn down what Sticky Grinds, Slick Grinds and Hard To Bail turn up, and raise
        // powerslide friction. Grinds still take a fast drop onto a rail: only the distance and
        // angle they lock on from shrink. The amounts are a starting point, not measured. Ollie
        // height is the first rule, so a dial of 0.75 is the preset (`trainer dial <x> hardcore`).
        {"Hardcore", "Realistic with less help: grinds only take a close, lined-up landing, grinds and powerslides lose speed, slower rotation, earlier bails.",
         {{"physicsmode.jumpmaxheight", true, 0.75}, {"physicsmode.jumpminheight", true, 0.8},
          {"physicsmode.grindjump", true, 0.8}, {"physicspush.maxpushablespeed !camera", true, 0.75},
          {"physicsmode.speedwobblestartspeed", true, 0.7},
          {"physicsreckoning.flipscalar", true, 0.7}, {"physicsairstates.maxspinspeed", true, 0.6},
          {"physicsmode.maxautobodyspinspeed", true, 0.5}, {"physicsmode.grindlockdist", true, 0.5}, {"jump.basejumpheight", true, 0.85}, {"jump.maxjumpheight", true, 0.85},
          {"locomotion.sprintspeed", true, 0.85}, {"wipeoutfallspeed.", true, 0.7},
          {"physicswipeout.wipeout_ maxspeed", true, 0.7}, {"physicsmode.wipeout_ acceleration", true, 0.7},
          {"physicstrajectory.grindlandingmaxangle", true, 0.6},
          {"physicsgrind.commonfrictionscalar", true, 1.3}, {"physicsgrind.curbfrictionscalar", true, 1.3},
          {"onboard_powerslide.frictionscalar_slide", true, 1.5},
          {"physicswipeout.wipeout_ force", true, 0.7}, {"physicswipeout.wipeout_ acceleration", true, 0.7},
          {"physicswipeout.wipeout_ maxdisp", true, 0.7}, {"physicswipeout.wipeout_ relativevel", true, 0.7},
          {"physicsmode.wipeoutcheckforbadlanding", false, 1.0}}},
        {"Mega Pop", "Ollies and grind pops go about twice as high.",
         {{"physicsmode.jumpmaxheight", true, 2.0}, {"physicsmode.jumpminheight", true, 1.6},
          {"physicsjump.jumpybonusmax", true, 2.0}, {"physicsmode.grindjump", true, 1.6}}},
        {"Fast", "Every push is 1.8 times as fast.",
         {{"physicspush.maxpushablespeed !camera", true, 1.8}, {"physicspush.maxspeedforautopush", true, 1.8},
          {"physicsmode.speedwobblestartspeed", true, 3.0}}},
        {"Moon Jump", "On foot: jumps about three times as high.",
         {{"jump.basejumpheight", true, 3.0}, {"jump.maxjumpheight", true, 3.0}}},
        {"Fast On Foot", "On foot: sprint nearly twice as fast.",
         {{"locomotion.sprintspeed", true, 1.8}}},
        {"Fast Foot Flips", "On foot: flips in a tuck turn twice as fast.",
         {{"footflip.rollspeedmax", true, 2.0}, {"footflip.rollspeedmin", true, 2.0}}},
        {"Big Wallies", "Wallies pop twice as high off the obstacle.",
         {{"wallie.heightboostpermetre", true, 2.0}, {"wallie.heightboostmax", true, 2.0}}},
        {"Wallie At Speed", "Wallies work at any speed, not only below 11 m/s.",
         {{"wallie.maxspeed", true, 10.0}}},
        {"Easy Wallies", "The pop may come twice as early and still count as a wallie.",
         {{"wallie.windowframes", true, 2.0}, {"wallie.windowframestall", true, 2.0}, {"wallie.windowframesstraight", true, 2.0}}},
        {"Fast Foot Spins", "On foot: spins in a tuck turn twice as fast.",
         {{"footspin.spinspeedmax", true, 2.0}, {"footspin.spinspeedfalloff", true, 2.0}}},
        {"Super Glide", "Spread-eagle falls slowly and steers hard.",
         {{"wipeout.spreadeaglegravity", true, 0.35}, {"wipeout.spreadeagleaircontrolmax", true, 2.0}, {"wipeout.spreadeagleaircontrolmin", true, 2.0}}},
        {"Torpedo Boost", "Torpedo steers and carries much harder, and so does a plain fall.",
         {{"wipeout.torpedoaircontrolmax", true, 2.5}, {"wipeout.defaultaircontrol", true, 2.0}}},
        {"No Speed Wobble", "The board stays steady at any speed.", {{"physicsmode.speedwobblestartspeed", true, 20.0}}},
        {"Auto Push", "Once rolling, the skater keeps gaining speed up to the auto push speed (8 m/s).", {{"physicsmode.autopushenabled", false, 1.0}}},
        {"Hard To Bail", "Much larger impacts are needed before a wipeout.",
         {{"physicswipeout.wipeout_ force", true, 3.0}, {"physicswipeout.wipeout_ acceleration", true, 3.0},
          {"physicswipeout.wipeout_ maxspeed", true, 2.5}, {"physicswipeout.wipeout_ maxdisp", true, 3.0}, {"physicswipeout.wipeout_ relativevel", true, 3.0},
          {"wipeout.on forcelimits", true, 3.0}, {"wipeout.runoutwipeoutforcelimits", true, 3.0},
          {"physicsmode.wipeout_ acceleration", true, 3.0}, {"physicsmode.wipeoutcheckforbadlanding", false, 0.0}}},
        // One value only (the owner's ask, 2026-10-24): the reach from the air, the lock-on speeds and angle and the weight of
        // an edge are sliders of their own below it. Moved with it (0.8.4 to 0.8.6), a turned-up dial steered every pop near a
        // rail or ledge onto it and slowed the skater.
        {"Sticky Grinds", "Grinds lock on from further away.", {{"physicsmode.grindlockdist", true, 2.0}}},
        {"Slick Grinds", "Grinds and slides keep their speed.",
         {{"physicsgrind.commonfrictionscalar", true, 0.4}, {"physicsgrind.curbfrictionscalar", true, 0.4}}},
        {"Smooth Surfaces", "Rough ground rides like polished concrete.", {{"physicsmode.makesurfacessmooth", false, 1.0}}},
        {"Long Wheelbase", "Trucks 10 cm further out at both ends. Takes effect on the next respawn.",
         {{"physicstrucks.truckzposfront", false, 0.0143}, {"physicstrucks.truckzposback", false, 0.0143}}},
        {"Skate 3", "Skate 3's own numbers for everything this game still shares with it: pop, grind pops, pushing, pumping, "
                    "steering, manuals, body spins and flips, bails, and grinds as they were before skate. Normal difficulty.",
         skate3_rules(std::vector<Skate3Value>{})},
        {"Skate 3 Hardcore", "Skate 3 on Hardcore: lower pops, weaker pushes, tight grind lock-on, slow auto spins.",
         skate3_rules(skate3_hardcore)},
        {"Skate 3 Easy", "Skate 3 on Easy: full-height pops, strong pushes, generous grind lock-on.", skate3_rules(skate3_easy)},
        // The tuning part of "Transition feels like Skate 3" (`trainer transition feel skate3`): Skate 3's timers for
        // the lean that ends a coping grind (off, -1, in skate.) and its handplant exit fan.
        // Not its pumping: with the game's legacy pumping forced on nothing pumped at all (owner, 2026-10-11).
        // Not its vert pop and landing numbers (VertJumpAlignMaxGroundNormalY 0.2, NaturalAirMaxDist 0.12, ScoreMiddleBonus
        // 40, MinTimeForTrajectoryToBeValid 0.25): with them and the air grind hold on, 6 of 6 popped airs landed 3 to 4 m
        // out on the deck (0 of them aimed back at the wall), against 5 of 5 back within half a metre on the game's own
        // (owner's log, 2026-10-11). The pop's rule itself is already Skate 3's in skate.: same formula, same 0.08 / 0.25 / 500.
        {"Transition: Skate 3", "Skate 3's numbers for coping grinds and handplants.",
         {{"physicsgrind.copingexitstarttime", false, 0.1, false, true}, {"physicsgrind.fairlysteepexitstarttime", false, 0.8, false, true},
          {"physicshandplant.exitanglerangeend", false, 69.0, false, true}}},
    };
    return presets;
}
} // namespace dingosdk::trainer
