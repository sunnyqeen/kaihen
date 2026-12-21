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

struct LaunchTargetMatches {
    const LayeredFs::CodeFsLaunchTarget* entries;
    size_t count;
};

class LaunchTargetsManager {
  public:
    LaunchTargets& targets() { return targets_; }
    const LaunchTargets& targets() const { return targets_; }
    LaunchTargetProblems& problems() { return problems_; }
    void setTargets(const LaunchTargets& targets) { targets_ = targets; }
    LayeredFs::CodeFsLaunchTargets& readbackBuffer() { return readback_; }
    char* logBuffer() { return log_buffer_; }
    /// Reuses its result buffer; entries remain valid until the next match().
    LaunchTargetMatches match(u64 held);

  private:
    LaunchTargets targets_ = {};
    LaunchTargetProblems problems_ = {};
    LayeredFs::CodeFsLaunchTargets readback_ = {};
    LayeredFs::CodeFsLaunchTarget matches_[
        LayeredFs::CodeFsLaunchTargetCapacity] = {};
    char log_buffer_[LaunchTargetsLogCapacity] = {};
};

static_assert(MaxLaunchTargets <= LayeredFs::CodeFsLaunchTargetCapacity);
static_assert(LaunchTargetRootCapacity ==
              sizeof(((LayeredFs::CodeFsLaunchTarget*)nullptr)->root));

LaunchTargetsManager& launchTargetsManager();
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
