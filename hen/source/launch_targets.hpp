/*
 * Copyright (c) ouncebrew
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2 of the License.
 */
#pragma once

#include "config.hpp"
#include "../../layeredfs/codefs_bindings.hpp"

constexpr char LaunchTargetsPath[] = "/kaihen/config/targets.ini";
constexpr char LaunchTargetsLogPath[] = "/kaihen/config/targets.log";
constexpr size_t MaxLaunchTargets = 16;
constexpr size_t LaunchTargetRootCapacity = 246;
constexpr size_t LaunchTargetsMaxSize = 0x4000;
constexpr size_t LaunchTargetsLogCapacity = 8192;

struct LaunchTarget {
    char name[33];
    u64 folder_id;
    u64 buttons;
    char root[LaunchTargetRootCapacity];
};

struct LaunchTargets {
    LaunchTarget targets[MaxLaunchTargets];
    size_t count;
};

enum class LaunchTargetIssue : u8 {
    MissingKey,
    InvalidValue,
    SameAsHbloader,
    Conflict,
    TooMany,
};

struct DroppedLaunchTarget {
    char name[33];
    LaunchTargetIssue issue;
    u8 conflicts_with;
    u64 folder_id;
    u64 buttons;
};

struct LaunchTargetProblems {
    u32 malformed_lines;
    DroppedLaunchTarget dropped[MaxLaunchTargets];
    size_t dropped_count;
    u32 dropped_total;
};

static_assert(MaxLaunchTargets <= LayeredFs::CodeFsLaunchTargetCapacity);
static_assert(LaunchTargetRootCapacity ==
              sizeof(((LayeredFs::CodeFsLaunchTarget*)nullptr)->root));

void parseLaunchTargets(const char* text, size_t size, u64 hbloader_button,
                        LaunchTargets* targets,
                        LaunchTargetProblems* problems);
Result loadLaunchTargets(Handle filesystem_root, u64 hbloader_button,
                         LaunchTargets* targets,
                         LaunchTargetProblems* problems,
                         bool* changed = nullptr, bool* exists = nullptr);
void writeLaunchTargetsLog(Handle filesystem_root,
                           const LaunchTargets& targets,
                           const LaunchTargetProblems& problems,
                           bool has_hbloader_override_key, bool exists);
size_t matchLaunchTargets(
    const LaunchTargets& targets, u64 held,
    LayeredFs::CodeFsLaunchTarget (&out)[
        LayeredFs::CodeFsLaunchTargetCapacity]);
size_t serializeLaunchTargetLog(const LaunchTargets& targets,
                                const LaunchTargetProblems& problems,
                                char* output, size_t capacity,
                                bool has_hbloader_override_key = true);
