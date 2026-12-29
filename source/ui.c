// SPDX-License-Identifier: GPL-2.0-only
#include "ui.h"
#include "notes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"
#pragma GCC diagnostic pop

typedef struct {
    int x, y, width, height;
} Rect;

typedef struct {
    uint32_t codepoint;
    int size;
    unsigned char* pixels; ///< Null for a space.
    int width, height, left, top;
    float advance;
} Glyph;

static const Rect MenuButtons[UI_MENU_BUTTONS] = {
    {190, 115, 900, 67}, {190, 190, 900, 67}, {190, 265, 900, 67}, {190, 340, 900, 67},
    {190, 415, 900, 67}, {190, 490, 900, 67}, {190, 565, 900, 67}};
static const Rect Panel = {190, 170, 900, 340};
static const Rect OfferButtons[] = {{190, 540, 435, 72}, {655, 540, 435, 72}};
/// The same with release notes.
static const Rect NotesPanel = {90, 116, 1100, 440};
static const Rect NotesButtons[] = {{190, 568, 435, 66}, {655, 568, 435, 66}};
static const Rect NotesArea = {120, 284, 1020, UI_NOTE_ROWS * UI_NOTE_STEP};
#define NOTE_SIZE 20
#define MAX_NOTE_LINE 240 ///< In bytes, without the last character.
static const Rect FirstRow = {190, 164, 900, 84};
#define ROW_STEP 94
static const Rect CloseButton = {490, 540, 300, 72};

static stbtt_fontinfo g_text_font, g_symbol_font;
static Glyph g_glyphs[1024];
static unsigned g_glyph_count;
/// A line of the release notes, as wide as fits.
typedef struct {
    const char* text;
    unsigned length;
    int indent;
    bool heading;
} NoteLine;
static NoteLine g_notes[1024];
static unsigned g_note_count;
static uint32_t* g_pixels;
static size_t g_stride;

static uint32_t mix(uint32_t under, uint32_t over, unsigned alpha) {
    uint32_t result = 0xff000000;
    for (int shift = 0; shift < 24; shift += 8) {
        const unsigned a = under >> shift & 255, b = over >> shift & 255;
        result |= ((a * (255 - alpha) + b * alpha + 127) / 255) << shift;
    }
    return result;
}

static void blend(int x, int y, uint32_t color, unsigned alpha) {
    if (x < 0 || y < 0 || x >= UI_WIDTH || y >= UI_HEIGHT || !alpha) return;
    uint32_t* pixel = &g_pixels[(size_t)y * g_stride + (size_t)x];
    *pixel = mix(*pixel, color, alpha);
}

//-----------------------------------------------------------------------------
// Text
//-----------------------------------------------------------------------------

static uint32_t nextCodepoint(const char** text) {
    const unsigned char* s = (const unsigned char*)*text;
    uint32_t value = *s;
    int extra = value >= 0xf0 ? 3 : value >= 0xe0 ? 2 : value >= 0xc0 ? 1 : 0;
    if (extra) value &= 0x3f >> extra;
    s++;
    for (; extra && (*s & 0xc0) == 0x80; extra--) value = value << 6 | (*s++ & 0x3f);
    *text = (const char*)s;
    return value;
}

/// The glyph stays until the next call.
static const Glyph* findGlyph(uint32_t codepoint, int size) {
    for (unsigned i = 0; i < g_glyph_count; i++)
        if (g_glyphs[i].codepoint == codepoint && g_glyphs[i].size == size) return &g_glyphs[i];
    if (g_glyph_count == sizeof(g_glyphs) / sizeof(g_glyphs[0]))
        while (g_glyph_count) stbtt_FreeBitmap(g_glyphs[--g_glyph_count].pixels, NULL);

    const stbtt_fontinfo* font = &g_text_font;
    if (!stbtt_FindGlyphIndex(font, (int)codepoint) &&
        stbtt_FindGlyphIndex(&g_symbol_font, (int)codepoint)) font = &g_symbol_font;
    const float scale = stbtt_ScaleForPixelHeight(font, (float)size);
    Glyph* glyph = &g_glyphs[g_glyph_count++];
    int advance = 0, bearing = 0;
    glyph->codepoint = codepoint;
    glyph->size = size;
    glyph->pixels = stbtt_GetCodepointBitmap(font, scale, scale, (int)codepoint, &glyph->width,
                                             &glyph->height, &glyph->left, &glyph->top);
    stbtt_GetCodepointHMetrics(font, (int)codepoint, &advance, &bearing);
    glyph->advance = (float)advance * scale;
    return glyph;
}

static float textWidth(const char* text, int size) {
    float width = 0;
    while (*text && *text != '\n') {
        const Glyph* glyph = findGlyph(nextCodepoint(&text), size);
        if (glyph) width += glyph->advance;
    }
    return width;
}

/// Draws one line. y is its baseline.
static void drawText(float x, int y, int size, uint32_t color, const char* text) {
    while (*text && *text != '\n') {
        const Glyph* glyph = findGlyph(nextCodepoint(&text), size);
        if (!glyph) continue;
        const int left = (int)lroundf(x) + glyph->left;
        for (int row = 0; glyph->pixels && row < glyph->height; row++)
            for (int column = 0; column < glyph->width; column++)
                blend(left + column, y + glyph->top + row, color,
                      glyph->pixels[row * glyph->width + column]);
        x += glyph->advance;
    }
}

static void drawCentered(int x, int y, int size, uint32_t color, const char* text) {
    drawText((float)x - textWidth(text, size) / 2, y, size, color, text);
}

/// Draws centered lines, broken at spaces to fit the width.
static void drawLines(int x, int y, int step, int width, int size, uint32_t color,
                      const char* text) {
    char line[256] = "";
    while (*text) {
        const size_t word = strcspn(text, " \n");
        char longer[sizeof(line)];
        const size_t used = strlen(line);
        if (used + word + 2 > sizeof(line)) return;
        memcpy(longer, line, used);
        size_t length = used;
        if (used) longer[length++] = ' ';
        memcpy(longer + length, text, word);
        longer[length + word] = '\0';
        if (used && textWidth(longer, size) > (float)width) {
            drawCentered(x, y, size, color, line);
            y += step;
            memmove(longer, longer + length, word + 1);
        }
        strcpy(line, longer);
        text += word;
        if (*text == '\n' || !*text) {
            drawCentered(x, y, size, color, line);
            y += step;
            line[0] = '\0';
        }
        if (*text) text++;
    }
}

//-----------------------------------------------------------------------------
// Shapes
//-----------------------------------------------------------------------------

/// The distance from a point to a rounded rectangle's edge: negative inside.
static float edgeDistance(Rect r, float radius, float x, float y) {
    const float half_width = (float)r.width / 2, half_height = (float)r.height / 2;
    const float dx = fabsf(x - (float)r.x - half_width) - half_width + radius;
    const float dy = fabsf(y - (float)r.y - half_height) - half_height + radius;
    const float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
    const float inner = dx > dy ? dx : dy;
    return sqrtf(ox * ox + oy * oy) + (inner < 0 ? inner : 0) - radius;
}

static unsigned coverage(float distance) {
    return distance <= -0.5f ? 255 : distance >= 0.5f ? 0 : (unsigned)((0.5f - distance) * 255);
}

static void fillRect(Rect r, float radius, uint32_t color, unsigned alpha) {
    for (int y = r.y; y < r.y + r.height; y++)
        for (int x = r.x; x < r.x + r.width; x++) {
            const bool corner = (float)(x - r.x) < radius || (float)(r.x + r.width - x) <= radius;
            const unsigned part = corner
                ? coverage(edgeDistance(r, radius, (float)x + 0.5f, (float)y + 0.5f)) : 255;
            blend(x, y, color, alpha * part / 255);
        }
}

static void drawFrame(Rect r, float radius, float thickness, uint32_t color) {
    for (int y = r.y; y < r.y + r.height; y++) {
        const bool middle = y > r.y + 24 && y < r.y + r.height - 24;
        for (int x = r.x; x < r.x + r.width; x++) {
            if (middle && x == r.x + 8) x = r.x + r.width - 8;
            const float distance = edgeDistance(r, radius, (float)x + 0.5f, (float)y + 0.5f);
            blend(x, y, color, coverage(fabsf(distance + thickness / 2) - thickness / 2));
        }
    }
}

static void drawCard(Rect r, bool selected) {
    fillRect(r, 12, UI_CARD, 255);
    drawFrame(r, 12, selected ? 4 : 2, selected ? UI_BLUE : UI_LINE);
}

//-----------------------------------------------------------------------------
// Screens
//-----------------------------------------------------------------------------

bool uiInitialize(const void* text_font, const void* symbol_font) {
    const unsigned char* text = text_font;
    const unsigned char* symbols = symbol_font;
    if (!stbtt_InitFont(&g_text_font, text, stbtt_GetFontOffsetForIndex(text, 0)) ||
        !stbtt_InitFont(&g_symbol_font, symbols, stbtt_GetFontOffsetForIndex(symbols, 0)))
        return false;
    return true;
}

static void drawButton(Rect r, bool selected, int size, const char* title) {
    drawCard(r, selected);
    drawCentered(r.x + r.width / 2, r.y + r.height / 2 + size * 3 / 10, size, UI_TEXT, title);
}

/// Draws one line, cut off with dots where it gets too wide.
static void drawShortened(float x, int y, int width, int size, uint32_t color, const char* text) {
    char line[256 + 3];
    size_t length = strlen(text);
    if (length > 255) length = 255;
    memcpy(line, text, length);
    line[length] = '\0';
    while (length && textWidth(line, size) > (float)width) {
        // Not inside a character.
        do length--;
        while (length && ((unsigned char)text[length] & 0xc0) == 0x80);
        strcpy(line + length, "...");
    }
    drawText(x, y, size, color, line);
}

static void drawMenu(const UiView* view) {
    char check[80], choose[80], from[80], app[80];
    snprintf(check, sizeof(check), "The latest release from %.48s", view->source);
    snprintf(choose, sizeof(choose), "Any release from %.48s", view->source);
    snprintf(from, sizeof(from), "Now: %.48s", view->source);
    snprintf(app, sizeof(app), "Now: KaiHEN Manager %.32s", view->app);
    const char* const texts[UI_MENU_BUTTONS][2] = {
        {"Check for update", view->update ? view->update : check},
        {"Choose a version", choose},
        {"Change where kaiHEN comes from", from},
        {"Install from release zip", "A zip on the root of the SD card"},
        {"Backups", "Go back to the kaiHEN that you had, or back it up now"},
        {"Reload kaiHEN", "After replacing its files yourself. This restarts all plugins."},
        {"Update this app", view->app_update ? view->app_update : app}};
    const bool ready[UI_MENU_BUTTONS] = {[0] = view->update_ready,
                                         [UI_MENU_BUTTONS - 1] = view->app_update_ready};
    for (unsigned i = 0; i < UI_MENU_BUTTONS; i++) {
        const Rect r = MenuButtons[i];
        drawCard(r, view->selected == i);
        drawCentered(r.x + r.width / 2, r.y + 31, 27, UI_TEXT, texts[i][0]);
        drawCentered(r.x + r.width / 2, r.y + 55, 19, ready[i] ? UI_GREEN : UI_SOFT, texts[i][1]);
    }
}

static Rect rowRect(unsigned place) {
    Rect r = FirstRow;
    r.y += (int)place * ROW_STEP;
    return r;
}

/// Shows which of the rows are on the screen, when these are not all.
static void drawScrollBar(Rect bar, unsigned first, unsigned shown, unsigned count) {
    if (count <= shown) return;
    const int height = bar.height;
    fillRect(bar, 4, UI_LINE, 255);
    bar.y += height * (int)first / (int)count;
    bar.height = height * (int)shown / (int)count;
    if (bar.height < 16) bar.height = 16;
    fillRect(bar, 4, UI_SOFT, 255);
}

static void drawList(const UiView* view) {
    drawCentered(UI_WIDTH / 2, 144, 28, UI_TEXT, view->title);
    for (unsigned i = 0; i < UI_LIST_ROWS && view->first_row + i < view->row_count; i++) {
        const UiRow* row = &view->rows[view->first_row + i];
        const Rect r = rowRect(i);
        drawCard(r, view->first_row + i == view->selected);
        drawText((float)r.x + 28, r.y + 37, 29, UI_TEXT, row->title);
        drawText((float)r.x + 48 + textWidth(row->title, 29), r.y + 37, 24, UI_GREEN, row->mark);
        drawText((float)(r.x + r.width - 28) - textWidth(row->note, 22), r.y + 37, 22, UI_SOFT,
                 row->note);
        drawShortened((float)r.x + 28, r.y + 68, r.width - 56, 21, UI_SOFT, row->text);
    }
    const int height = (UI_LIST_ROWS - 1) * ROW_STEP + FirstRow.height;
    drawScrollBar((Rect){FirstRow.x + FirstRow.width + 20, FirstRow.y, 8, height}, view->first_row,
                  UI_LIST_ROWS, view->row_count);
}

static void addNote(const char* text, const char* end, int indent, bool heading) {
    static const char Rest[] = "The rest is on GitHub.";
    const unsigned limit = sizeof(g_notes) / sizeof(g_notes[0]);
    if (g_note_count == limit) return;
    g_notes[g_note_count] = g_note_count == limit - 1
        ? (NoteLine){Rest, sizeof(Rest) - 1, 0, true}
        : (NoteLine){text, (unsigned)(end - text), indent, heading};
    g_note_count++;
}

unsigned uiSetNotes(const char* notes) {
    g_note_count = 0;
    while (*notes) {
        const bool heading = *notes == NOTES_HEADING;
        const char* at = notes + heading;
        const char* end = at + strcspn(at, "\n");
        int indent = 0;
        for (; *at == ' '; at++) if (indent < 160) indent += NOTE_SIZE / 2;
        // What follows an item's first line begins below its text.
        const bool bullet = !strncmp(at, NOTES_BULLET, strlen(NOTES_BULLET));
        const int hang = indent + (bullet ? (int)textWidth(NOTES_BULLET, NOTE_SIZE) : 0);
        const char* word = at + (bullet ? strlen(NOTES_BULLET) : 0);
        do {
            // As much as fits, up to a space when there is one.
            const char *next = at, *space = NULL;
            float used = (float)indent;
            while (next < end && next - at < MAX_NOTE_LINE) {
                const char* here = next;
                const Glyph* glyph = findGlyph(nextCodepoint(&next), NOTE_SIZE);
                if (*here == ' ' && here > word) space = here;
                if (glyph) used += glyph->advance;
                if (used > (float)NotesArea.width && here > at) {
                    next = here;
                    break;
                }
            }
            if (next < end && *next != ' ' && space) next = space;
            addNote(at, next, indent, heading);
            for (at = next; at < end && *at == ' '; at++) {}
            word = at;
            indent = hang;
        } while (at < end);
        notes = end + (*end != '\0');
    }
    return g_note_count;
}

/// The question with what the release's authors say about it.
static void drawNotes(const UiView* view) {
    const int center = UI_WIDTH / 2;
    drawCard(NotesPanel, false);
    drawCentered(center, NotesPanel.y + 42, 32, UI_TEXT, view->title);
    drawLines(center, NotesPanel.y + 73, UI_NOTE_STEP, NotesArea.width, NOTE_SIZE, UI_SOFT,
              view->text);
    drawText((float)NotesArea.x, NotesArea.y - 14, NOTE_SIZE, UI_TEXT, "Release notes");
    fillRect((Rect){NotesArea.x, NotesArea.y - 4, NotesArea.width, 2}, 0, UI_LINE, 255);
    for (unsigned i = 0; i < UI_NOTE_ROWS && view->first_note + i < g_note_count; i++) {
        const NoteLine* note = &g_notes[view->first_note + i];
        char line[MAX_NOTE_LINE + 8];
        memcpy(line, note->text, note->length);
        line[note->length] = '\0';
        drawText((float)(NotesArea.x + note->indent), NotesArea.y + 20 + (int)i * UI_NOTE_STEP,
                 NOTE_SIZE, note->heading ? UI_BLUE : UI_TEXT, line);
    }
    drawScrollBar((Rect){NotesArea.x + NotesArea.width + 20, NotesArea.y, 8, NotesArea.height},
                  view->first_note, UI_NOTE_ROWS, view->note_count);
    drawButton(NotesButtons[0], view->selected == 0, 28, view->button);
    drawButton(NotesButtons[1], view->selected == 1, 28, view->other);
}

static void drawProgress(const UiView* view) {
    const Rect track = {Panel.x + 60, Panel.y + 252, Panel.width - 120, 14};
    fillRect(track, 7, UI_LINE, 255);
    Rect bar = track;
    if (view->fraction >= 0) {
        bar.width = (int)((float)track.width * (view->fraction > 1 ? 1 : view->fraction));
    } else {
        bar.width = track.width / 4;
        bar.x += (int)((sin(view->seconds * 2.2) + 1) / 2 * (track.width - bar.width));
    }
    if (bar.width >= 14) fillRect(bar, 7, UI_BLUE, 255);
}

/// Which games can start kaiHEN, on the right. Smaller when it needs more than the
/// width.
static void drawBlacklist(const Blacklist* blacklist, float width) {
    char texts[BLACKLIST_GAMES][64];
    for (int i = 0; i < BLACKLIST_GAMES; i++)
        snprintf(texts[i], sizeof(texts[i]), "%s: %s", blacklist->games[i].name,
                 blacklistWord(blacklist->games[i].status));
    int size = 20;
    for (; size > 12; size--) {
        float all = 24 * (BLACKLIST_GAMES - 1);
        for (int i = 0; i < BLACKLIST_GAMES; i++) all += textWidth(texts[i], size);
        if (all <= width) break;
    }
    float x = UI_WIDTH - 60;
    for (int i = BLACKLIST_GAMES - 1; i >= 0; i--) {
        x -= textWidth(texts[i], size);
        drawText(x, 68, size, blacklist->games[i].status == Blacklist_Blocked ? UI_RED : UI_SOFT,
                 texts[i]);
        x -= 24;
    }
    const char* warning = blacklistWarning(blacklist);
    if (warning) drawText(UI_WIDTH - 60 - textWidth(warning, 20), 93, 20, UI_RED, warning);
}

/// Draws the text at the bottom left, in two lines if it is wider than the space
/// beside the hints. The console's font is wider than those of most computers.
static void drawFooter(const char* text, int width) {
    if (textWidth(text, 21) <= (float)width) {
        drawText(60, 688, 21, UI_SOFT, text);
        return;
    }
    char first[256] = "";
    size_t used = 0;
    for (size_t at = 0; text[at] && at < sizeof(first); at++) {
        if (text[at] != ' ') continue;
        char longer[sizeof(first)];
        memcpy(longer, text, at);
        longer[at] = '\0';
        if (textWidth(longer, 20) > (float)width) break;
        strcpy(first, longer);
        used = at + 1;
    }
    drawText(60, 676, 20, UI_SOFT, first);
    drawShortened(60, 702, width, 20, UI_SOFT, text + used);
}

void uiDraw(uint32_t* pixels, size_t stride, const UiView* view) {
    g_pixels = pixels;
    g_stride = stride;
    for (size_t y = 0; y < UI_HEIGHT; y++)
        for (size_t x = 0; x < UI_WIDTH; x++) pixels[y * stride + x] = UI_BACKGROUND;

    const int center = UI_WIDTH / 2;
    static const char Name[] = "KaiHEN Manager";
    drawText(60, 74, 40, UI_TEXT, Name);
    char version[96] = "kaiHEN ";
    strncat(version, view->installed, sizeof(version) - strlen(version) - 1);
    drawText(UI_WIDTH - 60 - textWidth(version, 24), view->blacklist ? 42 : 72, 24, UI_SOFT,
             version);
    if (view->blacklist)
        drawBlacklist(view->blacklist, UI_WIDTH - 60 - 60 - 30 - textWidth(Name, 40));
    fillRect((Rect){40, 104, UI_WIDTH - 80, 2}, 0, UI_LINE, 255);
    fillRect((Rect){40, 646, UI_WIDTH - 80, 2}, 0, UI_LINE, 255);

    const char* hint = "";
    switch (view->screen) {
    case UiScreen_Menu:
        drawMenu(view);
        hint = "\xee\x83\xa3 Blacklist    \xee\x83\xa0 Select    \xee\x83\xaf Exit";
        break;
    case UiScreen_Busy:
        drawCard(Panel, false);
        drawCentered(center, Panel.y + 80, 38, UI_TEXT, view->title);
        drawLines(center, Panel.y + 150, 37, Panel.width - 100, 25, UI_SOFT, view->text);
        drawProgress(view);
        hint = view->locked ? "Please wait. Do not turn off the console." : "Please wait.";
        break;
    case UiScreen_List:
        drawList(view);
        hint = view->deletable
            ? "\xee\x83\xa2 Delete    \xee\x83\xa0 Select    \xee\x83\xa1 Back"
            : "\xee\x83\xa0 Select    \xee\x83\xa1 Back";
        break;
    case UiScreen_Offer:
        if (view->note_count) {
            drawNotes(view);
            hint = view->note_count > UI_NOTE_ROWS
                ? "Up/Down Scroll    \xee\x83\xa0 Select    \xee\x83\xa1 Back"
                : "\xee\x83\xa0 Select    \xee\x83\xa1 Back";
            break;
        }
        drawCard(Panel, false);
        drawCentered(center, Panel.y + 80, 38, UI_TEXT, view->title);
        drawLines(center, Panel.y + 150, 37, Panel.width - 100, 25, UI_SOFT, view->text);
        drawButton(OfferButtons[0], view->selected == 0, 30, view->button);
        drawButton(OfferButtons[1], view->selected == 1, 30, view->other);
        hint = "\xee\x83\xa0 Select    \xee\x83\xa1 Back";
        break;
    case UiScreen_Result:
        drawCard(Panel, false);
        drawCentered(center, Panel.y + 80, 38, view->good ? UI_GREEN : UI_RED, view->title);
        drawLines(center, Panel.y + 140, 37, Panel.width - 100, 25, UI_SOFT, view->text);
        fillRect(CloseButton, 12, UI_BLUE, 255);
        drawCentered(center, CloseButton.y + 47, 32, UI_WHITE, view->button);
        hint = "\xee\x83\xa0 Select";
        break;
    }
    const float hint_x = UI_WIDTH - 60 - textWidth(hint, 26);
    drawText(hint_x, 690, 26, UI_TEXT, hint);
    if (view->footer) drawFooter(view->footer, (int)hint_x - 60 - 40);
}

static bool contains(Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}

bool uiIsOnNotes(const UiView* view, int x, int y) {
    return view->screen == UiScreen_Offer && view->note_count && contains(NotesArea, x, y);
}

int uiButtonAt(const UiView* view, int x, int y) {
    if (view->screen == UiScreen_Menu || view->screen == UiScreen_Offer) {
        const bool menu = view->screen == UiScreen_Menu;
        const Rect* buttons = menu ? MenuButtons : view->note_count ? NotesButtons : OfferButtons;
        for (int i = 0; i < (menu ? UI_MENU_BUTTONS : 2); i++)
            if (contains(buttons[i], x, y)) return i;
    }
    for (unsigned i = 0; view->screen == UiScreen_List && i < UI_LIST_ROWS &&
         view->first_row + i < view->row_count; i++)
        if (contains(rowRect(i), x, y)) return (int)(view->first_row + i);
    return view->screen == UiScreen_Result && contains(CloseButton, x, y) ? 0 : -1;
}
