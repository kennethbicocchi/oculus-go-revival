#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

// Accept the one observed owner window, including its Android user and
// complete activity name. The Window object's hexadecimal ID changes.
static bool shell_focused(FILE *dump) {
    const char field[] = "mCurrentFocus=";
    const char target[] = " u0 com.oculus.vrshell/com.oculus.vrshell.MainActivity}\n";
    bool match = false;
    char line[1024];
    while (fgets(line, sizeof line, dump)) {
        const char *p = line + strspn(line, " \t");
        if (strncmp(p, field, sizeof field - 1)) continue;
        p += sizeof field - 1;
        if (match || strncmp(p, "Window{", 7)) return false;
        p += 7;
        size_t length = strspn(p, "0123456789abcdefABCDEF");
        if (!length || strcmp(p + length, target)) return false;
        match = true;
    }
    return match && !ferror(dump);
}

// evdev values 0, 1 and 2 mean release, press and repeat.
static bool new_press(bool *held, int value) {
    if (value == 0) *held = false;
    if (value != 1 || *held) return false;
    *held = true;
    return true;
}
