// SPDX-License-Identifier: GPL-2.0-only
#include "notes.h"

#include <stdbool.h>
#include <string.h>

#define MAX_LEVELS 4
#define CUT_OFF "\n\x01The rest is on GitHub."

typedef struct {
    char* text;
    size_t used, limit;
    bool full;
} Output;

static void put(Output* out, const char* text, size_t length) {
    if (out->full || length > out->limit - out->used) {
        out->full = true;
        return;
    }
    memcpy(out->text + out->used, text, length);
    out->used += length;
}

/// Leaves out characters that mean something to the screen, or nothing.
static void putPlain(Output* out, const char* text, size_t length) {
    for (size_t i = 0; i < length; i++)
        if ((unsigned char)text[i] >= ' ' && text[i] != 0x7f) put(out, text + i, 1);
}

static const char* find(const char* text, const char* end, const char* wanted) {
    const size_t length = strlen(wanted);
    for (; (size_t)(end - text) >= length; text++)
        if (!memcmp(text, wanted, length)) return text;
    return NULL;
}

/// The end of a link's name, which can have brackets too, or null.
static const char* closeBracket(const char* text, const char* end) {
    for (int depth = 1; text < end; text++) {
        if (*text == '[') depth++;
        if (*text == ']' && !--depth) return text;
    }
    return NULL;
}

/// Writes a part of a line without the marks for code, bold text and links.
static void putInline(Output* out, const char* text, const char* end, int depth) {
    while (text < end) {
        if (*text == '`') {
            const size_t marks = strspn(text, "`");
            char mark[4] = "```";
            if (marks < 3) mark[marks] = '\0';
            const char* code = text + strlen(mark);
            const char* close = code <= end ? find(code, end, mark) : NULL;
            if (close) {
                putPlain(out, code, (size_t)(close - code));
                text = close + strlen(mark);
                continue;
            }
        } else if (*text == '\\' && text + 1 < end && strchr("\\`*_{}[]()#+-.!<>|~", text[1])) {
            putPlain(out, text + 1, 1);
            text += 2;
            continue;
        } else if (end - text >= 2 && !memcmp(text, "**", 2)) {
            text += 2;
            continue;
        } else if (*text == '[' || (*text == '!' && text + 1 < end && text[1] == '[')) {
            const char* name = text + (*text == '!' ? 2 : 1);
            const char* close = closeBracket(name, end);
            const char* address = close && close + 1 < end && close[1] == '('
                ? find(close, end, ")") : NULL;
            if (address && depth < 3) {
                putInline(out, name, close, depth + 1);
                text = address + 1;
                continue;
            }
        } else if (*text == '<' && end - text > 5 && !memcmp(text, "<http", 5)) {
            const char* close = find(text, end, ">");
            if (close) {
                putPlain(out, text + 1, (size_t)(close - text - 1));
                text = close + 1;
                continue;
            }
        }
        putPlain(out, text++, 1);
    }
}

/// Whether the line is only a rule, such as "---".
static bool isRule(const char* text, const char* end) {
    int marks = 0;
    const char mark = text < end ? *text : '\0';
    if (!mark || !strchr("-*_", mark)) return false;
    for (; text < end; text++) {
        if (*text == mark) marks++;
        else if (*text != ' ') return false;
    }
    return marks >= 3;
}

static void putLine(Output* out, const char* text, const char* end, bool code) {
    int spaces = 0;
    for (; text < end && (*text == ' ' || *text == '\t'); text++) spaces += *text == '\t' ? 4 : 1;
    if (code) {
        for (; spaces > 0 && text < end; spaces--) put(out, " ", 1);
        putPlain(out, text, (size_t)(end - text));
        return;
    }
    while (text < end && *text == '>')
        for (text++; text < end && *text == ' '; text++) {}
    if (isRule(text, end)) return;
    // A box, as in "> [!WARNING]".
    const bool box = end - text > 3 && !memcmp(text, "[!", 2) && end[-1] == ']';
    const size_t level = strspn(text, "#");
    if (box || (level && level <= 6 && text + level < end && text[level] == ' ')) {
        const char heading = NOTES_HEADING;
        text += box ? 2 : level;
        while (text < end && *text == ' ') text++;
        put(out, &heading, 1);
        putInline(out, text, box ? end - 1 : end, 0);
        return;
    }
    if (end - text >= 2 && strchr("-*+", *text) && text[1] == ' ') {
        for (int i = 0; i < spaces / 2 && i < MAX_LEVELS; i++) put(out, "  ", 2);
        put(out, NOTES_BULLET, strlen(NOTES_BULLET));
        for (text++; text < end && *text == ' '; text++) {}
    }
    putInline(out, text, end, 0);
}

void notesRead(const char* markdown, char* text, size_t size) {
    Output out = {text, 0, size - sizeof(CUT_OFF), false};
    bool code = false, blank = false, heading = false;
    while (*markdown && !out.full) {
        const char* end = markdown + strcspn(markdown, "\r\n");
        const char* next = end + (*end == '\r');
        next += *next == '\n';
        const char* first = markdown + strspn(markdown, " \t");
        // Comments are for the people who write the notes.
        if (!code && !strncmp(first, "<!--", 4)) {
            const char* close = strstr(first, "-->");
            markdown = close ? close + 3 : first + strlen(first);
            continue;
        }
        if (!strncmp(first, "```", 3) || !strncmp(first, "~~~", 3)) {
            code = !code;
            markdown = next;
            continue;
        }
        const size_t before = out.used;
        // One empty line at most, and none at the beginning or below a heading.
        if (blank && before && !heading) put(&out, "\n", 1);
        const size_t start = out.used;
        putLine(&out, markdown, end, code);
        const bool empty = out.used == start && !out.full;
        blank = empty;
        if (empty) {
            out.used = before;
        } else {
            heading = text[start] == NOTES_HEADING;
            put(&out, "\n", 1);
        }
        markdown = next;
    }
    if (out.full) {
        // The last character may not be whole.
        size_t last = out.used;
        while (last && ((unsigned char)text[last - 1] & 0xc0) == 0x80) last--;
        if (last && (unsigned char)text[last - 1] >= 0xc0) out.used = last - 1;
    }
    while (out.used && strchr(" \n", text[out.used - 1])) out.used--;
    strcpy(text + out.used, out.full ? CUT_OFF : "");
}
