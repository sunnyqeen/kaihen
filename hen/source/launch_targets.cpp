/*
 * Copyright (c) ouncebrew
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms and conditions of the GNU General Public License,
 * version 2 of the License.
 */
#include "launch_targets.hpp"

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include "ini_text.hpp"
#include "../../layeredfs/program_id.hpp"
#include "../../layeredfs/storage_bindings.hpp"

namespace {

using IniText::Text;
using IniText::trim;
using IniText::withoutComment;

constexpr u64 KnownButtons =
    KaihenButton_A | KaihenButton_B | KaihenButton_X | KaihenButton_Y |
    KaihenButton_StickL | KaihenButton_StickR | KaihenButton_L |
    KaihenButton_R | KaihenButton_ZL | KaihenButton_ZR |
    KaihenButton_Plus | KaihenButton_Minus | KaihenButton_Left |
    KaihenButton_Up | KaihenButton_Right | KaihenButton_Down;

struct Section {
    char name[33];
    u64 title_id;
    u64 buttons;
    char root[LaunchTargetRootCapacity];
    bool has_title;
    bool has_buttons;
    bool has_root;
    bool invalid;
    bool active;
};

bool validNameChar(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.';
}

void copyText(char* output, size_t capacity, Text text) {
    if (!capacity) return;
    const size_t count = text.size < capacity - 1 ? text.size : capacity - 1;
    std::memcpy(output, text.data, count);
    output[count] = '\0';
}

bool parseCombo(Text text, u64* buttons) {
    if (!text.size) return false;
    u64 mask = 0;
    size_t start = 0;
    while (start < text.size) {
        size_t end = start;
        while (end < text.size && text.data[end] != '+') end++;
        if (end == start) return false;
        u64 button = 0;
        if (!IniText::parseButton({text.data + start, end - start}, &button) ||
            (mask & button))
            return false;
        mask |= button;
        start = end + 1;
    }
    if (text.data[text.size - 1] == '+') return false;
    *buttons = mask;
    return true;
}

bool normalizeRoot(Text value, char (&output)[LaunchTargetRootCapacity]) {
    if (!value.size || value.data[0] != '/') return false;
    if (value.size > LaunchTargetRootCapacity) return false;
    for (size_t index = 0; index < value.size; index++) {
        const char ch = value.data[index];
        if (ch == ':' || ch == '\\' || ch < 0x20) return false;
        if (ch == '/' && index + 1 < value.size &&
            value.data[index + 1] == '/') return false;
        if (ch == '.' &&
            (index == 0 || value.data[index - 1] == '/') &&
            index + 1 < value.size && value.data[index + 1] == '.' &&
            (index + 2 == value.size || value.data[index + 2] == '/'))
            return false;
    }
    size_t length = value.size;
    while (length > 1 && value.data[length - 1] == '/') length--;
    if (length >= LaunchTargetRootCapacity || length == 1) return false;
    std::memcpy(output, value.data, length);
    output[length] = '\0';
    return true;
}

void drop(LaunchTargetProblems* problems, Text name, LaunchTargetIssue issue,
          u64 folder_id = 0, u64 buttons = 0, u8 conflict = 0xff) {
    problems->dropped_total++;
    if (problems->dropped_count == MaxLaunchTargets) return;
    DroppedLaunchTarget& dropped = problems->dropped[problems->dropped_count++];
    copyText(dropped.name, sizeof(dropped.name), name);
    dropped.issue = issue;
    dropped.conflicts_with = conflict;
    dropped.folder_id = folder_id;
    dropped.buttons = buttons;
}

struct Writer {
    char* output;
    size_t capacity;
    size_t used = 0;
    bool failed = false;

    void append(const char* text, size_t size) {
        if (failed || size > capacity - used) {
            failed = true;
            return;
        }
        std::memcpy(output + used, text, size);
        used += size;
    }
    void append(const char* text) { append(text, std::strlen(text)); }
    void format(const char* format, ...) {
        if (failed) return;
        va_list args;
        va_start(args, format);
        const int length = std::vsnprintf(output + used, capacity - used,
                                          format, args);
        va_end(args);
        if (length < 0 || static_cast<size_t>(length) >= capacity - used) {
            failed = true;
            return;
        }
        used += static_cast<size_t>(length);
    }
    size_t finish() {
        if (failed || used >= capacity) {
            if (capacity) output[0] = '\0';
            return 0;
        }
        output[used] = '\0';
        return used;
    }
};

void writeCombo(Writer& writer, u64 mask) {
    bool first = true;
    for (unsigned bit = 0; bit < 16; bit++) {
        const u64 button = 1ull << bit;
        if (!(mask & button)) continue;
        const char* name = IniText::buttonName(button);
        if (!name) {
            writer.failed = true;
            return;
        }
        if (!first) writer.append("+");
        writer.append(name);
        first = false;
    }
}

} // namespace

LaunchTargetsManager& launchTargetsManager() {
    static LaunchTargetsManager manager;
    return manager;
}

void parseLaunchTargets(const char* text, size_t size, u64 hbloader_button,
                        LaunchTargets* targets,
                        LaunchTargetProblems* problems) {
    if (!targets || !problems) return;
    *targets = {};
    *problems = {};
    Section current = {};
    Text current_name = {"", 0};
    auto finishSection = [&]() {
        if (!current.active) return;
        if (current.invalid) {
            drop(problems, current_name, LaunchTargetIssue::InvalidValue,
                 current.title_id ? LayeredFs::contentsFolderId(current.title_id) : 0,
                 current.buttons);
            return;
        }
        if (!current.has_title || !current.has_buttons || !current.has_root) {
            drop(problems, current_name, LaunchTargetIssue::MissingKey,
                 current.title_id ? LayeredFs::contentsFolderId(current.title_id) : 0,
                 current.buttons);
            return;
        }
        if (current.buttons == hbloader_button) {
            drop(problems, current_name, LaunchTargetIssue::SameAsHbloader,
                 LayeredFs::contentsFolderId(current.title_id),
                 current.buttons);
            return;
        }
        const u64 folder_id = LayeredFs::contentsFolderId(current.title_id);
        for (size_t index = 0; index < targets->count; index++) {
            const LaunchTarget& prior = targets->targets[index];
            if (prior.folder_id == folder_id &&
                prior.buttons == current.buttons) {
                drop(problems, current_name, LaunchTargetIssue::Conflict,
                     folder_id, current.buttons, static_cast<u8>(index));
                return;
            }
        }
        if (targets->count == MaxLaunchTargets) {
            drop(problems, current_name, LaunchTargetIssue::TooMany,
                 folder_id, current.buttons);
            return;
        }
        LaunchTarget& target = targets->targets[targets->count++];
        std::memcpy(target.name, current.name, sizeof(target.name));
        target.folder_id = folder_id;
        target.buttons = current.buttons;
        std::memcpy(target.root, current.root, sizeof(target.root));
    };

    size_t position = 0;
    while (position < size) {
        size_t end = position;
        while (end < size && text[end] != '\n') end++;
        const Text line = trim(withoutComment({text + position, end - position}));
        position = end + 1;
        if (!line.size || line.data[0] == '#') continue;
        if (line.data[0] == '[') {
            finishSection();
            current = {};
            current_name = {"", 0};
            if (line.size < 2 || line.data[line.size - 1] != ']') {
                problems->malformed_lines++;
                continue;
            }
            const Text section = trim({line.data + 1, line.size - 2});
            constexpr char Prefix[] = "target.";
            if (section.size <= sizeof(Prefix) - 1 ||
                std::memcmp(section.data, Prefix, sizeof(Prefix) - 1) != 0)
                continue;
            current_name = {section.data + sizeof(Prefix) - 1,
                            section.size - (sizeof(Prefix) - 1)};
            current.active = true;
            bool valid_name = current_name.size > 0 &&
                current_name.size <= 32;
            for (size_t index = 0; index < current_name.size; index++)
                valid_name = valid_name && validNameChar(current_name.data[index]);
            copyText(current.name, sizeof(current.name), current_name);
            current.invalid = !valid_name;
            continue;
        }
        const char* equals = static_cast<const char*>(
            std::memchr(line.data, '=', line.size));
        if (!equals) {
            problems->malformed_lines++;
            continue;
        }
        if (!current.active) continue;
        const Text key = trim({line.data,
                               static_cast<size_t>(equals - line.data)});
        const Text value = trim({equals + 1,
                                 static_cast<size_t>(line.data + line.size -
                                                     equals - 1)});
        if (key.equals("title_id")) {
            u64 title_id = 0;
            if (!IniText::parseProgramId(value, &title_id) ||
                !LayeredFs::isApplicationProgramId(title_id)) {
                current.invalid = true;
            } else {
                current.title_id = title_id;
                current.has_title = true;
            }
        } else if (key.equals("keys")) {
            u64 buttons = 0;
            if (!parseCombo(value, &buttons) || (buttons & ~KnownButtons)) {
                current.invalid = true;
            } else {
                current.buttons = buttons;
                current.has_buttons = true;
            }
        } else if (key.equals("root_path")) {
            if (!normalizeRoot(value, current.root)) {
                current.invalid = true;
            } else {
                current.has_root = true;
            }
        }
    }
    finishSection();
}

size_t matchLaunchTargets(
    const LaunchTargets& targets, u64 held,
    LayeredFs::CodeFsLaunchTarget (&out)[
        LayeredFs::CodeFsLaunchTargetCapacity]) {
    std::memset(out, 0, sizeof(out));
    u64 chosen_buttons[LayeredFs::CodeFsLaunchTargetCapacity] = {};
    size_t count = 0;
    const size_t bounded = targets.count < MaxLaunchTargets
        ? targets.count : MaxLaunchTargets;
    for (size_t index = 0; index < bounded; index++) {
        const LaunchTarget& target = targets.targets[index];
        if (!target.buttons || (held & target.buttons) != target.buttons)
            continue;
        size_t existing = 0;
        for (; existing < count; existing++)
            if (out[existing].folder_id == target.folder_id) break;
        if (existing < count) {
            if (__builtin_popcountll(target.buttons) <=
                __builtin_popcountll(chosen_buttons[existing]))
                continue;
        } else {
            if (count == LayeredFs::CodeFsLaunchTargetCapacity) break;
            existing = count++;
        }
        out[existing].folder_id = target.folder_id;
        std::memcpy(out[existing].root, target.root,
                    sizeof(out[existing].root));
        chosen_buttons[existing] = target.buttons;
    }
    return count;
}

LaunchTargetMatches LaunchTargetsManager::match(u64 held) {
    const size_t count = matchLaunchTargets(targets_, held, matches_);
    return {matches_, count};
}

size_t serializeLaunchTargetLog(const LaunchTargets& targets,
                                const LaunchTargetProblems& problems,
                                char* output, size_t capacity,
                                bool has_hbloader_override_key) {
    if (!output || !capacity) return 0;
    Writer writer{output, capacity};
    writer.format("targets.ini: %zu targets loaded, %u dropped\n",
                  targets.count, problems.dropped_total);
    for (size_t index = 0; index < targets.count &&
                            index < MaxLaunchTargets; index++) {
        const LaunchTarget& target = targets.targets[index];
        writer.format("loaded %s: %016llx ", target.name,
                      static_cast<unsigned long long>(target.folder_id));
        writeCombo(writer, target.buttons);
        writer.format(" -> %s\n", target.root);
    }
    const size_t dropped_count = problems.dropped_count < MaxLaunchTargets
        ? problems.dropped_count : MaxLaunchTargets;
    for (size_t index = 0; index < dropped_count; index++) {
        const DroppedLaunchTarget& dropped = problems.dropped[index];
        writer.format("dropped %s: ", dropped.name);
        switch (dropped.issue) {
        case LaunchTargetIssue::MissingKey:
            writer.append("section is missing a required key\n");
            break;
        case LaunchTargetIssue::InvalidValue:
            writer.append("a value is invalid\n");
            break;
        case LaunchTargetIssue::SameAsHbloader:
            writer.append("keys ");
            writeCombo(writer, dropped.buttons);
            writer.append(" are the hbmenu button (");
            writer.append(has_hbloader_override_key
                ? "[hbloader] override_key)\n"
                : "built-in default; set [hbloader] override_key in kaihen.ini to change it)\n");
            break;
        case LaunchTargetIssue::Conflict: {
            writer.append("keys ");
            writeCombo(writer, dropped.buttons);
            writer.format(" and game %016llx are already used by ",
                          static_cast<unsigned long long>(dropped.folder_id));
            const size_t prior = dropped.conflicts_with;
            writer.format("%s\n", prior < targets.count &&
                          prior < MaxLaunchTargets
                              ? targets.targets[prior].name : "an earlier target");
            break;
        }
        case LaunchTargetIssue::TooMany:
            writer.format("limit of %zu targets reached\n", MaxLaunchTargets);
            break;
        }
    }
    return writer.finish();
}
