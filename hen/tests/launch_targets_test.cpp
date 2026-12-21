// Launch target INI parsing, matching, logging and round-trip.
#include <cassert>
#include <cstdio>
#include <cstring>

#include "../source/launch_targets.hpp"

namespace {

void testParseAndConflictRules() {
    constexpr char Text[] =
        "[target.first]\n"
        "title_id = 0400486024dec001\n"
        "keys = L+ZL\n"
        "root_path = /switch/custom_target/\n"
        "[target.other_game]\n"
        "title_id = 0100b8e016f76000\n"
        "keys = L+ZL\n"
        "root_path = /switch/other\n"
        "[target.same_game]\n"
        "title_id = 0400486024decfff\n"
        "keys = L+ZL\n"
        "root_path = /switch/conflict\n"
        "[target.hb]\n"
        "title_id = 0400486024dec000\n"
        "keys = R\n"
        "root_path = /switch/hb\n";
    LaunchTargets targets = {};
    LaunchTargetProblems problems = {};
    parseLaunchTargets(Text, sizeof(Text) - 1, KaihenButton_R,
                       &targets, &problems);
    assert(targets.count == 2);
    assert(targets.targets[0].folder_id == 0x0400486024dec000ull);
    assert(std::strcmp(targets.targets[0].root, "/switch/custom_target") == 0);
    assert(targets.targets[1].folder_id == 0x0100b8e016f76000ull);
    assert(problems.dropped_total == 2 && problems.dropped_count == 2);
    assert(problems.dropped[0].issue == LaunchTargetIssue::Conflict);
    assert(problems.dropped[0].conflicts_with == 0);
    assert(problems.dropped[1].issue == LaunchTargetIssue::SameAsHbloader);
    assert(problems.dropped[1].buttons == KaihenButton_R);
}

void testInvalidAndMissingFields() {
    char too_long[247];
    std::memset(too_long, 'x', sizeof(too_long));
    too_long[0] = '/';
    too_long[246] = '\0';
    char text[1024];
    const int size = std::snprintf(
        text, sizeof(text),
        "[target.badkeys]\ntitle_id = 0400486024dec000\nkeys = L+BAD\n"
        "root_path = /switch/mod\n"
        "[target.missing]\ntitle_id = 0400486024dec000\n"
        "root_path = /switch/mod\n"
        "[target.relative]\ntitle_id = 0400486024dec000\nkeys = L\n"
        "root_path = switch/mod\n"
        "[target.parent]\ntitle_id = 0400486024dec000\nkeys = L\n"
        "root_path = /switch/../mod\n"
        "[target.long]\ntitle_id = 0400486024dec000\nkeys = L\n"
        "root_path = %s\n", too_long);
    assert(size > 0);
    LaunchTargets targets = {};
    LaunchTargetProblems problems = {};
    parseLaunchTargets(text, static_cast<size_t>(size), KaihenButton_R,
                       &targets, &problems);
    assert(!targets.count);
    assert(problems.dropped_total == 5);
    assert(problems.dropped[0].issue == LaunchTargetIssue::InvalidValue);
    assert(problems.dropped[1].issue == LaunchTargetIssue::MissingKey);
}

void testSameAsNonDefaultAndComboOverride() {
    constexpr char Text[] =
        "[target.exact]\ntitle_id = 0400486024dec000\nkeys = ZR\n"
        "root_path = /switch/exact\n"
        "[target.combo]\ntitle_id = 0400486024dec000\nkeys = ZR+L\n"
        "root_path = /switch/combo\n";
    LaunchTargets targets = {};
    LaunchTargetProblems problems = {};
    parseLaunchTargets(Text, sizeof(Text) - 1, KaihenButton_ZR,
                       &targets, &problems);
    assert(targets.count == 1 && targets.targets[0].buttons ==
           (KaihenButton_ZR | KaihenButton_L));
    assert(problems.dropped_count == 1 &&
           problems.dropped[0].issue == LaunchTargetIssue::SameAsHbloader);

    parseLaunchTargets(Text, sizeof(Text) - 1, KaihenButton_R,
                       &targets, &problems);
    assert(targets.count == 2);
}

void testLimitAndMatching() {
    char text[8192] = {};
    size_t used = 0;
    for (unsigned index = 0; index < 17; index++) {
        used += static_cast<size_t>(std::snprintf(
            text + used, sizeof(text) - used,
            "[target.t%u]\ntitle_id = 0400486024d%02x000\nkeys = L\n"
            "root_path = /switch/%u\n", index, index, index));
    }
    LaunchTargets targets = {};
    LaunchTargetProblems problems = {};
    parseLaunchTargets(text, used, KaihenButton_R, &targets, &problems);
    assert(targets.count == MaxLaunchTargets);
    assert(problems.dropped_total == 1 &&
           problems.dropped[0].issue == LaunchTargetIssue::TooMany);

    constexpr char DifferentCombos[] =
        "[target.low]\ntitle_id = 0400486024dec000\nkeys = L\n"
        "root_path = /switch/low\n"
        "[target.high]\ntitle_id = 0400486024ded000\nkeys = L+ZL\n"
        "root_path = /switch/high\n"
        "[target.same]\ntitle_id = 0400486024dee000\nkeys = L+ZL\n"
        "root_path = /switch/same\n";
    parseLaunchTargets(DifferentCombos, sizeof(DifferentCombos) - 1,
                       KaihenButton_R, &targets, &problems);
    LayeredFs::CodeFsLaunchTarget armed[
        LayeredFs::CodeFsLaunchTargetCapacity] = {};
    assert(matchLaunchTargets(targets, 0, armed) == 0);
    assert(matchLaunchTargets(targets, KaihenButton_L, armed) == 1);
    assert(std::strcmp(armed[0].root, "/switch/low") == 0);
    assert(matchLaunchTargets(targets, KaihenButton_L | KaihenButton_ZL,
                               armed) == 3);
    assert(std::strcmp(armed[0].root, "/switch/low") == 0);
    assert(std::strcmp(armed[1].root, "/switch/high") == 0);
    assert(std::strcmp(armed[2].root, "/switch/same") == 0);

    LaunchTargetsManager& manager = launchTargetsManager();
    manager.setTargets(targets);
    const LaunchTargetMatches matches =
        manager.match(KaihenButton_L | KaihenButton_ZL);
    assert(matches.count == 3);
    assert(std::strcmp(matches.entries[0].root, "/switch/low") == 0);

    constexpr char Tie[] =
        "[target.first]\ntitle_id = 0400486024dec000\nkeys = L+ZL\n"
        "root_path = /switch/first\n"
        "[target.second]\ntitle_id = 0400486024decfff\nkeys = L+ZR\n"
        "root_path = /switch/second\n";
    parseLaunchTargets(Tie, sizeof(Tie) - 1, KaihenButton_R,
                       &targets, &problems);
    assert(matchLaunchTargets(targets, KaihenButton_L | KaihenButton_ZL |
                             KaihenButton_ZR, armed) == 1);
    assert(std::strcmp(armed[0].root, "/switch/first") == 0);
}

} // namespace

int main() {
    testParseAndConflictRules();
    testInvalidAndMissingFields();
    testSameAsNonDefaultAndComboOverride();
    testLimitAndMatching();
}
