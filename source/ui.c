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

/// The space at the left and right of everything.
#define MARGIN 48
#define FULL_WIDTH (UI_WIDTH - 2 * MARGIN)
#define GAP 14
#define COLUMN_WIDTH ((FULL_WIDTH - GAP) / 2)
#define RIGHT_COLUMN (MARGIN + COLUMN_WIDTH + GAP)
#define LARGE_WIDTH 740
#define RADIUS 18

/// Two columns, of which the first row is higher and begins with the largest one.
static const Rect MenuButtons[UI_MENU_BUTTONS] = {
    {MARGIN, 112, LARGE_WIDTH, 128},
    {MARGIN + LARGE_WIDTH + GAP, 112, FULL_WIDTH - LARGE_WIDTH - GAP, 128},
    {MARGIN, 254, COLUMN_WIDTH, 116}, {RIGHT_COLUMN, 254, COLUMN_WIDTH, 116},
    {MARGIN, 384, COLUMN_WIDTH, 116}, {RIGHT_COLUMN, 384, COLUMN_WIDTH, 116},
    {MARGIN, 514, COLUMN_WIDTH, 116}, {RIGHT_COLUMN, 514, COLUMN_WIDTH, 116}};
static const Rect Panel = {190, 112, 900, 424};
static const Rect OfferButtons[] = {{190, 554, 443, 72}, {647, 554, 443, 72}};
/// The same with release notes: they are on the right, and the question on the left.
static const Rect NotesPanel = {452, 112, 780, 440};
static const Rect NotesButtons[] = {{MARGIN, 566, COLUMN_WIDTH, 66},
                                    {RIGHT_COLUMN, 566, COLUMN_WIDTH, 66}};
static const Rect InfoButton = {MARGIN, 566, FULL_WIDTH, 66};
static const Rect NotesArea = {484, 172, 700, UI_NOTE_ROWS * UI_NOTE_STEP};
#define QUESTION_WIDTH 376
#define NOTE_SIZE 20
#define MAX_NOTE_LINE 240 ///< In bytes, without the last character.
static const Rect FirstRow = {MARGIN, 160, FULL_WIDTH, 82};
#define ROW_STEP 90
#define SECTION_HEIGHT 44 ///< What a heading between two rows needs.
#define SWITCH_WIDTH 66
#define CHECK_SIZE 22 ///< Of the icon for the latest version.
#define SWITCH_HEIGHT 34
/// The facts above the rows: their titles, and what is on the right of these.
#define FACT_TITLE_WIDTH 300
#define FACT_X (MARGIN + FACT_TITLE_WIDTH + 24)
#define FACT_SPACE(size) ((size) / 2) ///< Above and below each.
#define LIST_END 650
/// The controls of a row, below its top. The switch is in the middle of its place.
static const Rect Controls[UiControl_Count] = {
    {936, 15, 132, 52}, {528, 15, 84, 52}, {624, 15, 112, 52}, {748, 15, 112, 52},
    {872, 15, 112, 52}, {998, 15, 150, 52}, {1162, 15, 52, 52}};
/// UiControl_Info in a row with UiControl_Choose.
static const Rect InfoAtEnd = {1082, 15, 132, 52};
static const Rect CloseButton = {490, 554, 300, 72};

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
    // Two of the colors at a time, in 256 steps.
    const unsigned part = alpha + (alpha >> 7);
    const uint32_t both = (under & 0xff00ff) * (256 - part) + (over & 0xff00ff) * part;
    const uint32_t green = (under & 0xff00) * (256 - part) + (over & 0xff00) * part;
    return 0xff000000 | (both >> 8 & 0xff00ff) | (green >> 8 & 0xff00);
}

static void blend(int x, int y, uint32_t color, unsigned alpha) {
    if (x < 0 || y < 0 || x >= UI_WIDTH || y >= UI_HEIGHT || !alpha) return;
    uint32_t* pixel = &g_pixels[(size_t)y * g_stride + (size_t)x];
    *pixel = mix(*pixel, color, alpha);
}

/// Many pixels of a row at once. This is most of the work.
static void blendRow(int y, int from, int to, uint32_t color, unsigned alpha) {
    if (y < 0 || y >= UI_HEIGHT) return;
    if (from < 0) from = 0;
    if (to > UI_WIDTH) to = UI_WIDTH;
    const unsigned part = alpha + (alpha >> 7), rest = 256 - part;
    const uint32_t both = (color & 0xff00ff) * part, green = (color & 0xff00) * part;
    uint32_t* row = &g_pixels[(size_t)y * g_stride];
    for (int x = from; x < to; x++)
        row[x] = 0xff000000 | (((row[x] & 0xff00ff) * rest + both) >> 8 & 0xff00ff) |
            (((row[x] & 0xff00) * rest + green) >> 8 & 0xff00);
}

/// The logo's night sky. It has few colors, so a pattern hides the steps between them.
static void drawBackground(void) {
    static const unsigned char Pattern[4][4] = {
        {8, 136, 40, 168}, {200, 72, 232, 104}, {56, 184, 24, 152}, {248, 120, 216, 88}};
    for (int y = 0; y < UI_HEIGHT; y++) {
        uint32_t colors[4];
        for (int i = 0; i < 4; i++) {
            colors[i] = 0xff000000;
            for (int shift = 0; shift < 24; shift += 8) {
                const int top = UI_NIGHT_TOP >> shift & 255, end = UI_NIGHT_END >> shift & 255;
                const int value = top * 256 + (end - top) * 256 * y / (UI_HEIGHT - 1);
                colors[i] |= (uint32_t)((value + Pattern[y & 3][i]) >> 8) << shift;
            }
        }
        uint32_t* row = &g_pixels[(size_t)y * g_stride];
        for (int x = 0; x < UI_WIDTH; x++) row[x] = colors[x & 3];
    }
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

/// How much of a word fits in the width: at least one character.
static size_t fittingPart(const char* word, size_t length, int width, int size) {
    char part[200];
    if (length >= sizeof(part)) length = sizeof(part) - 1;
    for (;;) {
        // Not inside a character.
        while (length > 1 && ((unsigned char)word[length] & 0xc0) == 0x80) length--;
        memcpy(part, word, length);
        part[length] = '\0';
        if (length <= 1 || textWidth(part, size) <= (float)width) return length;
        length--;
    }
}

/// Draws lines, broken at spaces to fit the width, and returns the y of the next one.
/// x is their left end, or their center. A word that is too wide continues below.
/// Without a color it only measures.
static int drawLines(int x, int y, int step, int width, int size, uint32_t color,
                     bool centered, const char* text) {
    char line[256] = "";
    const uint32_t usual = color;
    const int top = y;
    while (*text) {
        if (*text == UI_WARN[0]) {
            text++;
            if (color) color = UI_YELLOW;
            if (y > top) y += step / 2;
        }
        const size_t word = fittingPart(text, strcspn(text, " \n"), width, size);
        char longer[sizeof(line)];
        const size_t used = strlen(line);
        if (used + word + 2 > sizeof(line)) return y;
        memcpy(longer, line, used);
        size_t length = used;
        if (used) longer[length++] = ' ';
        memcpy(longer + length, text, word);
        longer[length + word] = '\0';
        const bool full = used && textWidth(longer, size) > (float)width;
        if (full) {
            if (color)
                drawText((float)x - (centered ? textWidth(line, size) / 2 : 0), y, size, color, line);
            y += step;
            memmove(longer, longer + length, word + 1);
        }
        strcpy(line, longer);
        text += word;
        if (*text == '\n' || !*text) {
            if (color)
                drawText((float)x - (centered ? textWidth(line, size) / 2 : 0), y, size, color, line);
            y += step;
            line[0] = '\0';
            color = usual;
        }
        if (*text == ' ' || *text == '\n') text++;
    }
    return y;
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

/// The same between y and end: smaller when it is a lot of text.
static void drawTextBlock(int x, int y, int end, int step, int width, int size, uint32_t color,
                          bool centered, const char* text) {
    while (size > 12 && drawLines(x, y, step, width, size, 0, centered, text) - step > end) {
        size--;
        step--;
    }
    drawLines(x, y, step, width, size, color, centered, text);
}

/// The largest size, from size down to smallest, in which the text fits.
static int fittingSize(const char* text, int size, int smallest, int width) {
    while (size > smallest && textWidth(text, size) > (float)width) size--;
    return size;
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
    for (int y = r.y; y < r.y + r.height; y++) {
        const bool edge = (float)(y - r.y) < radius || (float)(r.y + r.height - y) <= radius;
        // The corners, and what is between them.
        const int corner = !edge ? 0 : 2 * radius >= (float)r.width ? r.width : (int)ceilf(radius);
        const int left = r.x + corner, right = r.x + r.width - corner;
        blendRow(y, left, right, color, alpha);
        for (int x = r.x; x < r.x + r.width; x++) {
            if (x == left && left < right) x = right;
            if (x >= r.x + r.width) break;
            blend(x, y, color, alpha * coverage(edgeDistance(r, radius, (float)x + 0.5f,
                                                             (float)y + 0.5f)) / 255);
        }
    }
}

static void drawFrame(Rect r, float radius, float thickness, uint32_t color, unsigned alpha) {
    for (int y = r.y; y < r.y + r.height; y++) {
        const bool middle = y > r.y + 24 && y < r.y + r.height - 24;
        for (int x = r.x; x < r.x + r.width; x++) {
            if (middle && x == r.x + 8) x = r.x + r.width - 8;
            const float distance = edgeDistance(r, radius, (float)x + 0.5f, (float)y + 0.5f);
            blend(x, y, color,
                  coverage(fabsf(distance + thickness / 2) - thickness / 2) * alpha / 255);
        }
    }
}

static void drawCard(Rect r, bool selected) {
    if (selected) {
        fillRect(r, RADIUS, UI_SELECTED, 255);
        return;
    }
    fillRect(r, RADIUS, UI_WHITE, 18);
    drawFrame(r, RADIUS, 2, UI_WHITE, 22);
}

/// A part of a circle with round ends. The angles are in turns, clockwise from the top.
static void drawArc(float x, float y, float radius, float thickness, float from, float length,
                    uint32_t color, unsigned alpha) {
    const float Turn = 6.2831853f, reach = radius + thickness / 2 + 1;
    const float ends[2][2] = {
        {x + radius * sinf(from * Turn), y - radius * cosf(from * Turn)},
        {x + radius * sinf((from + length) * Turn), y - radius * cosf((from + length) * Turn)}};
    for (int py = (int)(y - reach); py <= (int)(y + reach); py++)
        for (int px = (int)(x - reach); px <= (int)(x + reach); px++) {
            const float dx = (float)px + 0.5f - x, dy = (float)py + 0.5f - y;
            float distance = fabsf(sqrtf(dx * dx + dy * dy) - radius);
            if (distance > thickness / 2 + 1) continue;
            float at = atan2f(dx, -dy) / Turn - from;
            at -= floorf(at);
            if (at > length) {
                const float a = hypotf((float)px + 0.5f - ends[0][0], (float)py + 0.5f - ends[0][1]);
                const float b = hypotf((float)px + 0.5f - ends[1][0], (float)py + 0.5f - ends[1][1]);
                distance = a < b ? a : b;
            }
            blend(px, py, color, coverage(distance - thickness / 2) * alpha / 255);
        }
}

/// The square of the distance from a point to a line between two others.
static float lineDistance(float x, float y, const float a[2], const float b[2]) {
    const float dx = b[0] - a[0], dy = b[1] - a[1], square = dx * dx + dy * dy;
    float at = square > 0 ? ((x - a[0]) * dx + (y - a[1]) * dy) / square : 0;
    at = at < 0 ? 0 : at > 1 ? 1 : at;
    const float ox = x - a[0] - at * dx, oy = y - a[1] - at * dy;
    return ox * ox + oy * oy;
}

//-----------------------------------------------------------------------------
// Icons: thick lines with round ends, as in the logo
//-----------------------------------------------------------------------------

/// In an icon of 96 by 96.
#define ICON_GRID 96
typedef struct {
    enum { Stroke_End, Stroke_Line, Stroke_Arc } kind;
    bool accent;             ///< In the logo's blue.
    unsigned char thickness;
    unsigned char count;     ///< Stroke_Line: of its points. One is a dot.
    unsigned char points[8]; ///< x and y of each. Stroke_Arc: x, y, radius, and the
                             ///< start and length in 100ths of a turn.
} Stroke;

typedef enum {
    Icon_Update, Icon_Plugins, Icon_Versions, Icon_Sources, Icon_Zip, Icon_Backups, Icon_Reload, Icon_Logo,
    Icon_Question, Icon_Good, Icon_Bad, Icon_Delete
} Icon;

#define LINE(accent, ...) \
    {Stroke_Line, accent, 11, sizeof((unsigned char[]){__VA_ARGS__}) / 2, {__VA_ARGS__}}
#define ARC(accent, ...) {Stroke_Arc, accent, 11, 0, {__VA_ARGS__}}

/// The first ones are the menu's, in its order.
static const Stroke Icons[][6] = {
    [Icon_Update] = {ARC(false, 48, 48, 40, 0, 100), LINE(true, 48, 68, 48, 30),
                     LINE(true, 32, 44, 48, 28, 64, 44)},
    [Icon_Plugins] = {LINE(false, 20, 42, 20, 32, 76, 32, 76, 42), ARC(false, 48, 42, 28, 25, 50),
                      LINE(true, 34, 9, 34, 18), LINE(true, 62, 9, 62, 18),
                      LINE(true, 48, 84, 48, 88)},
    [Icon_Versions] = {LINE(false, 36, 20, 84, 20), LINE(false, 36, 48, 84, 48),
                       LINE(false, 36, 76, 84, 76), {Stroke_Line, true, 16, 1, {13, 20}},
                       {Stroke_Line, true, 16, 1, {13, 48}}, {Stroke_Line, true, 16, 1, {13, 76}}},
    [Icon_Sources] = {LINE(true, 26, 62, 60, 52, 72, 42, 72, 22), LINE(false, 26, 18, 26, 78),
                      {Stroke_Line, false, 23, 1, {26, 18}}, {Stroke_Line, false, 23, 1, {26, 78}},
                      {Stroke_Line, true, 23, 1, {72, 18}}},
    [Icon_Zip] = {LINE(false, 26, 34, 12, 34, 12, 84), LINE(false, 12, 84, 84, 84, 84, 34, 70, 34),
                  LINE(true, 48, 10, 48, 60), LINE(true, 32, 46, 48, 62, 64, 46)},
    [Icon_Backups] = {ARC(false, 50, 48, 37, 81, 86), LINE(false, 12, 14, 15, 35, 36, 32),
                      LINE(true, 50, 28, 50, 50, 65, 59)},
    [Icon_Reload] = {ARC(false, 48, 48, 36, 79, 38), ARC(true, 48, 48, 36, 29, 38),
                     LINE(false, 84, 12, 82, 33, 61, 30), LINE(true, 12, 84, 14, 63, 35, 66)},
    [Icon_Logo] = {{Stroke_Line, false, 17, 2, {17, 9, 17, 87}},
                   {Stroke_Line, false, 17, 2, {40, 48, 79, 87}},
                   {Stroke_Line, true, 17, 2, {40, 48, 79, 9}},
                   {Stroke_Line, true, 17, 3, {51, 9, 79, 9, 79, 37}}},
    [Icon_Question] = {ARC(true, 48, 48, 40, 0, 100), LINE(false, 48, 71),
                       ARC(false, 48, 37, 12, 75, 62), LINE(false, 48, 54, 48, 50)},
    [Icon_Good] = {ARC(true, 48, 48, 40, 0, 100), LINE(false, 31, 50, 43, 62, 66, 36)},
    [Icon_Bad] = {ARC(true, 48, 48, 40, 0, 100), LINE(false, 48, 27, 48, 51),
                  LINE(false, 48, 69)},
    [Icon_Delete] = {LINE(false, 14, 26, 82, 26), LINE(false, 36, 26, 36, 11, 60, 11, 60, 26),
                     LINE(false, 25, 26, 30, 86, 66, 86, 71, 26)}};

static void drawIcon(int x, int y, int size, Icon icon, uint32_t color, uint32_t accent) {
    const float scale = (float)size / ICON_GRID;
    for (int i = 0; i < 6 && Icons[icon][i].kind != Stroke_End; i++) {
        const Stroke* stroke = &Icons[icon][i];
        const uint32_t ink = stroke->accent ? accent : color;
        const float thickness = (float)stroke->thickness * scale;
        const unsigned char* p = stroke->points;
        if (stroke->kind == Stroke_Arc) {
            drawArc((float)x + p[0] * scale, (float)y + p[1] * scale, p[2] * scale, thickness,
                    p[3] / 100.0f, p[4] / 100.0f, ink, 255);
            continue;
        }
        float points[4][2];
        for (int j = 0; j < stroke->count; j++) {
            points[j][0] = (float)x + p[2 * j] * scale;
            points[j][1] = (float)y + p[2 * j + 1] * scale;
        }
        // Each pixel once, so that a corner is not darker.
        for (int py = y - 4; py < y + size + 4; py++)
            for (int px = x - 4; px < x + size + 4; px++) {
                float nearest = lineDistance((float)px + 0.5f, (float)py + 0.5f, points[0], points[0]);
                for (int j = 1; j < stroke->count; j++) {
                    const float distance = lineDistance((float)px + 0.5f, (float)py + 0.5f,
                                                        points[j - 1], points[j]);
                    if (distance < nearest) nearest = distance;
                }
                if (nearest < (thickness / 2 + 1) * (thickness / 2 + 1))
                    blend(px, py, ink, coverage(sqrtf(nearest) - thickness / 2));
            }
    }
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

static void drawButton(Rect r, bool selected, bool danger, int size, const char* title) {
    if (selected && danger) fillRect(r, RADIUS, UI_DANGER, 255);
    else drawCard(r, selected);
    drawCentered(r.x + r.width / 2, r.y + r.height / 2 + size * 3 / 10, size,
                 danger && !selected ? UI_RED : UI_TEXT, title);
}

static void drawMenu(const UiView* view) {
    char check[80], choose[80], from[80], app[80];
    snprintf(check, sizeof(check), "The latest release from %.48s", view->source);
    snprintf(choose, sizeof(choose), "Any release from %.48s", view->source);
    snprintf(from, sizeof(from), "Now: %.48s", view->source);
    snprintf(app, sizeof(app), "Now: KaiHEN Manager %.32s", view->app);
    const char* const texts[UI_MENU_BUTTONS][2] = {
        {"Check for update", view->update ? view->update : check},
        {"Apps and plugins", view->plugins ? "Install, start, stop or delete them"
         : "They need a newer kaiHEN"},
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
        const bool selected = view->selected == i, large = !i;
        const int icon = large ? 72 : 52, left = large ? 32 : 28;
        const int x = r.x + left + icon + (large ? 32 : 26);
        const int width = r.x + r.width - x - 20;
        const int title = large ? 34 : 27, size = large ? 23 : 19, step = 24;
        drawCard(r, selected);
        drawIcon(r.x + left, r.y + (r.height - icon) / 2, icon, (Icon)i, UI_WHITE,
                 selected ? UI_SELECTED_ACCENT : UI_BLUE);
        // News get a dot too: a color alone is hard to see for some people.
        if (ready[i]) {
            const int dot = large ? 22 : 18;
            fillRect((Rect){r.x + left + icon - dot + 4, r.y + (r.height - icon) / 2 - 4, dot, dot},
                     (float)dot / 2, UI_GREEN, 255);
        }
        const bool two = textWidth(texts[i][1], size) > (float)width;
        const int y = r.y + (large ? 58 : r.height / 2 - (two ? 16 : 6));
        drawText((float)x, y, fittingSize(texts[i][0], title, 18, width), UI_TEXT, texts[i][0]);
        drawTextBlock(x, y + (large ? 36 : two ? 27 : 30), r.y + r.height - 14, step, width, size,
                      selected ? UI_SELECTED_SOFT : ready[i] ? UI_GREEN : i == 1 && !view->plugins
                      ? UI_YELLOW : UI_SOFT, false,
                      texts[i][1]);
    }
}

unsigned uiMenuMove(unsigned selected, int x, int y) {
    // There are two in each row.
    if (y < 0) return selected > 1 ? selected - 2 : selected;
    if (y > 0) return selected + 2 < UI_MENU_BUTTONS ? selected + 2 : selected;
    return x < 0 ? selected & ~1u : x > 0 ? selected | 1 : selected;
}

/// The size of the facts' text, and the height that all of them need: smaller when it is a lot.
static int measureFacts(const UiView* view, int* height) {
    const int most = LIST_END - FirstRow.y - (int)view->row_count * ROW_STEP;
    int size = 23;
    do {
        size--;
        *height = 0;
        for (unsigned i = 0; i < view->fact_count; i++)
            *height += 2 * FACT_SPACE(size) + drawLines(0, 0, size + 6, UI_WIDTH - MARGIN - FACT_X, size,
                                                  0, false, view->facts[i].text);
    } while (*height > most && size > 12);
    return size;
}

/// Without boxes, which would look like buttons.
static void drawFacts(const UiView* view) {
    int height, y = FirstRow.y;
    const int size = measureFacts(view, &height);
    for (unsigned i = 0; i < view->fact_count; i++) {
        const UiFact* fact = &view->facts[i];
        if (i) fillRect((Rect){MARGIN, y, FULL_WIDTH, 1}, 0, UI_WHITE, 34);
        y += FACT_SPACE(size);
        drawShortened(MARGIN, y + size, FACT_TITLE_WIDTH,
                      fittingSize(fact->title, size, 14, FACT_TITLE_WIDTH), UI_SOFT, fact->title);
        y = drawLines(FACT_X, y + size, size + 6, UI_WIDTH - MARGIN - FACT_X, size,
                      fact->warns ? UI_YELLOW : UI_TEXT, false, fact->text) - size + FACT_SPACE(size);
    }
}

/// The row at a place on the screen, from 0. The heading of the first one is the list's title.
static Rect rowRect(const UiView* view, unsigned place) {
    Rect r = FirstRow;
    r.y += (int)place * ROW_STEP;
    if (view->fact_count) {
        int height;
        measureFacts(view, &height);
        r.y += height + GAP;
    }
    for (unsigned i = 1; i <= place; i++)
        if (view->rows[view->first_row + i].section) r.y += SECTION_HEIGHT;
    return r;
}

/// Shows which of the rows are on the screen, when these are not all.
static void drawScrollBar(Rect bar, unsigned first, unsigned shown, unsigned count) {
    if (count <= shown) return;
    const int height = bar.height;
    fillRect(bar, 4, UI_WHITE, 30);
    bar.y += height * (int)first / (int)count;
    bar.height = height * (int)shown / (int)count;
    if (bar.height < 16) bar.height = 16;
    fillRect(bar, 4, UI_BLUE, 255);
}

static Rect controlRect(const UiRow* row, Rect place, unsigned control) {
    const bool at_end = control == UiControl_Info && row->controls & 1u << UiControl_Choose;
    Rect r = at_end ? InfoAtEnd : Controls[control];
    r.y += place.y;
    return r;
}

static void drawSwitch(int x, int y, bool on) {
    fillRect((Rect){x, y, SWITCH_WIDTH, SWITCH_HEIGHT}, SWITCH_HEIGHT / 2, on ? UI_GREEN : UI_WHITE,
             on ? 255 : 64);
    fillRect((Rect){x + (on ? 36 : 4), y + 4, 26, 26}, 13, UI_WHITE, 255);
}

/// The buttons and the switch of a row. selected is one of them, or UiControl_Count.
static void drawControls(Rect r, const UiRow* row, unsigned selected) {
    for (unsigned i = 0; i < UiControl_Count; i++) {
        if (!(row->controls & 1u << i)) continue;
        Rect button = controlRect(row, r, i);
        const int middle = button.x + button.width / 2;
        if (i == UiControl_Switch) button = (Rect){middle - 46, button.y, 92, button.height};
        if (i == selected)
            fillRect(button, 14, i == UiControl_Delete ? UI_DANGER : UI_SELECTED, 255);
        else if (i != UiControl_Switch)
            fillRect(button, 14, i == UiControl_Update && row->update ? UI_GREEN : UI_WHITE,
                     i == UiControl_Update && row->update ? 110 : 26);
        if (i == UiControl_Switch) {
            drawSwitch(middle - SWITCH_WIDTH / 2, button.y + 9, row->on);
        } else if (i == UiControl_Delete) {
            drawIcon(button.x + 13, button.y + 13, 26, Icon_Delete,
                     i == selected ? UI_WHITE : UI_RED, UI_WHITE);
        } else {
            const char* text = i == UiControl_Choose ? "Choose" : i == UiControl_Info ? "Info" :
                i == UiControl_Update ? row->button : i == UiControl_Restart ? "Restart" :
                row->opens ? "Open" : row->runs ? "Stop" : "Start";
            const int size = fittingSize(text, 22, 14, button.width - 16);
            drawCentered(middle, button.y + 34, size, UI_TEXT, text);
        }
    }
}

static void drawList(const UiView* view) {
    const char* title_above = view->title;
    for (unsigned i = 0; i <= view->first_row && i < view->row_count; i++)
        if (view->rows[i].section) title_above = view->rows[i].section;
    drawText(MARGIN, FirstRow.y - 16, 28, UI_TEXT, title_above);
    drawFacts(view);
    bool heading = false;
    int end = FirstRow.y;
    for (unsigned i = 0; i < UI_LIST_ROWS && view->first_row + i < view->row_count; i++) {
        const UiRow* row = &view->rows[view->first_row + i];
        const Rect r = rowRect(view, i);
        end = r.y + r.height;
        if (i && row->section) drawText(MARGIN, r.y - 16, 28, UI_TEXT, row->section);
        // With controls, one of these is selected, and the row only has a frame.
        const bool current = view->first_row + i == view->selected;
        const bool selected = current && !row->controls;
        const uint32_t soft = selected ? UI_SELECTED_SOFT : UI_SOFT;
        const uint32_t yellow = selected ? UI_SELECTED_YELLOW : UI_YELLOW;
        const uint32_t news = row->warns && !row->controls ? yellow : selected ? UI_WHITE : UI_GREEN;
        int right = r.x + r.width - 28 -
            (row->toggles ? SWITCH_WIDTH : (int)textWidth(row->note, 22));
        for (unsigned j = UiControl_Count; j-- > 0;)
            if (row->controls & 1u << j && controlRect(row, r, j).x < right)
                right = controlRect(row, r, j).x;
        const int mark = row->mark[0] ? (int)textWidth(row->mark, 19) + 22 : 0;
        int note = row->controls && row->note[0] ? (int)textWidth(row->note, 20) + 1 : 0;
        if (note > 170) note = 170;
        const int width = right - r.x - 28 - 20 - (mark ? mark + 12 : 0) - (note ? note + 12 : 0) -
            (row->latest ? CHECK_SIZE + 8 : 0);
        const int size = fittingSize(row->title, 28, 18, width);
        int title = (int)textWidth(row->title, size);
        if (title > width) title = width;
        drawCard(r, selected);
        if (current && !selected) drawFrame(r, RADIUS, 3, UI_BLUE, 255);
        drawControls(r, row, current ? view->control : UiControl_Count);
        heading = heading || row->controls & 1u << UiControl_Switch;
        drawShortened((float)r.x + 28, r.y + 38, width, size, UI_TEXT, row->title);
        if (note) {
            drawShortened((float)(r.x + 28 + title + 12), r.y + 38, note, 20, soft, row->note);
            title += 12 + note;
        }
        if (row->latest) {
            drawIcon(r.x + 28 + title + 8, r.y + 20, CHECK_SIZE, Icon_Good, UI_GREEN, UI_GREEN);
            title += 8 + CHECK_SIZE;
        }
        if (mark) {
            const Rect pill = {r.x + 28 + title + 12, r.y + 15, mark, 30};
            fillRect(pill, 15, news, 44);
            drawText((float)pill.x + 11, r.y + 37, 19, news, row->mark);
        }
        if (row->toggles) drawSwitch(right, r.y + (r.height - SWITCH_HEIGHT) / 2, row->on);
        else if (!row->controls) drawText((float)right, r.y + 37, 22, soft, row->note);
        const int below = row->controls || row->toggles ? right - r.x - 48 : r.width - 56;
        drawShortened((float)r.x + 28, r.y + 67, below, row->controls
                      ? fittingSize(row->text, 20, 16, below) : 20,
                      row->warns ? yellow : soft, row->text);
    }
    if (heading)
        drawCentered(Controls[UiControl_Switch].x + Controls[UiControl_Switch].width / 2, 146, 19,
                     UI_SOFT, "Automatic start");
    drawScrollBar((Rect){FirstRow.x + FirstRow.width + 12, FirstRow.y, 8, end - FirstRow.y},
                  view->first_row, UI_LIST_ROWS, view->row_count);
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

/// What the release's authors say about it.
static void drawNotes(const UiView* view) {
    drawCard(NotesPanel, false);
    drawText((float)NotesArea.x, NotesPanel.y + 40, 24, UI_TEXT, "Release notes");
    for (unsigned i = 0; i < UI_NOTE_ROWS && view->first_note + i < g_note_count; i++) {
        const NoteLine* note = &g_notes[view->first_note + i];
        char line[MAX_NOTE_LINE + 8];
        memcpy(line, note->text, note->length);
        line[note->length] = '\0';
        drawText((float)(NotesArea.x + note->indent), NotesArea.y + 20 + (int)i * UI_NOTE_STEP,
                 NOTE_SIZE, note->heading ? UI_LIGHT_BLUE : UI_NOTE, line);
    }
    drawScrollBar((Rect){NotesArea.x + NotesArea.width + 20, NotesArea.y, 8, NotesArea.height},
                  view->first_note, UI_NOTE_ROWS, view->note_count);
}

/// The question, and the notes beside it.
static void drawQuestion(const UiView* view) {
    drawIcon(MARGIN, 120, 64, Icon_Update, UI_WHITE, UI_BLUE);
    const int y = drawLines(MARGIN, 226, 38, QUESTION_WIDTH, 30, UI_TEXT, false, view->title);
    drawTextBlock(MARGIN, y + 6, NotesPanel.y + NotesPanel.height - 6, 27, QUESTION_WIDTH,
                  NOTE_SIZE, UI_SOFT, false, view->text);
    drawNotes(view);
    drawButton(NotesButtons[0], view->selected == 0, view->danger, 28, view->button);
    drawButton(NotesButtons[1], view->selected == 1, false, 28, view->other);
}

/// Dark on bright, as scanners want it, and as large as the space allows.
static void drawCode(int x, int y, int space, const QrCode* code) {
    const int square = code->size ? space / (code->size + 8) : 0;
    if (square < 3) return;
    const int width = square * (code->size + 8);
    fillRect((Rect){x, y, width, width}, 12, UI_WHITE, 255);
    for (int row = 0; row < code->size * square; row++)
        for (int column = 0; column < code->size; column++) {
            const int left = x + (column + 4) * square;
            if (code->dark[row / square][column])
                blendRow(y + 4 * square + row, left, left + square, UI_NIGHT_END, 255);
        }
}

/// A project's latest release notes, and the way to its full page.
static void drawInfo(const UiView* view) {
    const int end = NotesPanel.y + NotesPanel.height;
    int y = drawLines(MARGIN, 144, 38, QUESTION_WIDTH, 30, UI_TEXT, false, view->title);
    y = drawLines(MARGIN, y + 2, 27, QUESTION_WIDTH, NOTE_SIZE, UI_SOFT, false, view->text) - 8;
    const int size = fittingSize(view->address, 19, 13, QUESTION_WIDTH);
    drawShortened(MARGIN, end - 4, QUESTION_WIDTH, size, UI_SOFT, view->address);
    const int space = end - 30 - y;
    drawCode(MARGIN, y, space < 280 ? space : 280, view->code);
    drawNotes(view);
    drawButton(InfoButton, true, false, 28, view->button);
}

/// A ring that closes, or one that turns when nobody knows how long it takes.
static void drawProgress(const UiView* view) {
    const float x = UI_WIDTH / 2, y = Panel.y + 134, radius = 62;
    drawArc(x, y, radius, 14, 0, 1, UI_WHITE, 34);
    if (view->fraction < 0) {
        drawArc(x, y, radius, 14, (float)fmod(view->seconds * 0.8, 1), 0.28f, UI_BLUE, 255);
        return;
    }
    const float part = view->fraction > 1 ? 1 : view->fraction;
    char text[16];
    drawArc(x, y, radius, 14, 0, part, UI_BLUE, 255);
    snprintf(text, sizeof(text), "%d%%", (int)(part * 100 + 0.01f));
    drawCentered((int)x, (int)y + 10, 30, UI_TEXT, text);
}

/// A card with an icon, a title and lines below it. The icon's color tells what it is.
static void drawMessage(const UiView* view, Icon icon, uint32_t accent) {
    drawCard(Panel, false);
    if (view->screen == UiScreen_Busy) drawProgress(view);
    else drawIcon(UI_WIDTH / 2 - 42, Panel.y + 28, 84, icon, UI_WHITE, accent);
    const int title = Panel.y + (view->screen == UiScreen_Busy ? 264 : 166);
    drawCentered(UI_WIDTH / 2, title, fittingSize(view->title, 36, 22, Panel.width - 80), UI_TEXT,
                 view->title);
    drawTextBlock(UI_WIDTH / 2, title + 48, Panel.y + Panel.height - 22, 35, Panel.width - 90, 24,
                  UI_SOFT, true, view->text);
}

/// The logo in a ring that turns, while the app looks for a new version of itself.
static void drawStart(const UiView* view) {
    const int x = UI_WIDTH / 2, y = 290, size = 128;
    drawArc((float)x, (float)y, 128, 12, 0, 1, UI_WHITE, 34);
    drawArc((float)x, (float)y, 128, 12, (float)fmod(view->seconds * 0.8, 1), 0.28f, UI_BLUE, 255);
    drawIcon(x - size / 2, y - size / 2, size, Icon_Logo, UI_WHITE, UI_BLUE);
    drawCentered(x, 500, 44, UI_TEXT, "KaiHEN Manager");
    drawCentered(x, 548, 24, UI_SOFT, view->title);
}

/// Which games can start kaiHEN, on the right. Smaller when it needs more than the
/// width.
static void drawBlacklist(const Blacklist* blacklist, float width) {
    char texts[BLACKLIST_GAMES][64];
    for (int i = 0; i < BLACKLIST_GAMES; i++)
        snprintf(texts[i], sizeof(texts[i]), "%s: %s", blacklist->games[i].name,
                 blacklistWord(blacklist->games[i].status));
    enum { Dot = 10, Beside = 7, Between = 18 };
    int size = 20;
    for (; size > 12; size--) {
        float all = (Dot + Beside) * BLACKLIST_GAMES + Between * (BLACKLIST_GAMES - 1);
        for (int i = 0; i < BLACKLIST_GAMES; i++) all += textWidth(texts[i], size);
        if (all <= width) break;
    }
    float x = UI_WIDTH - MARGIN;
    for (int i = BLACKLIST_GAMES - 1; i >= 0; i--) {
        const BlacklistStatus status = blacklist->games[i].status;
        x -= textWidth(texts[i], size);
        drawText(x, 52, size, status == Blacklist_Blocked ? UI_RED : UI_SOFT, texts[i]);
        x -= Dot + Beside;
        fillRect((Rect){(int)x, 52 - size / 2 - 3, Dot, Dot}, Dot / 2,
                 status == Blacklist_Blocked ? UI_RED :
                 status == Blacklist_Allowed ? UI_GREEN : UI_YELLOW, 255);
        x -= Between;
    }
}

/// Draws the text at the bottom left, in two lines if it is wider than the space
/// beside the hints. The console's font is wider than those of most computers.
static void drawFooter(const char* text, int width) {
    const int size = fittingSize(text, 21, 18, width);
    if (textWidth(text, size) <= (float)width) {
        drawText(MARGIN, 688, size, UI_SOFT, text);
        return;
    }
    drawLines(MARGIN, 676, 26, width, 20, UI_SOFT, false, text);
}

/// A bar like a battery's, as nobody knows how much there is in all. Plugins take some tens of MB.
#define MEMORY_FULL 64.0
/// A new kaiHEN needs about 9 MB beside the old one, or it does not start without a restart.
#define MEMORY_LOW 10.0

static void drawMemory(double megabytes) {
    static const char Label[] = "Free memory";
    const bool low = megabytes < MEMORY_LOW;
    Rect bar = {MARGIN + (int)textWidth(Label, 20) + 16, 664, 220, 10};
    char text[24];
    snprintf(text, sizeof(text), "%.1f MB", megabytes);
    drawText(MARGIN, 676, 20, UI_SOFT, Label);
    drawText((float)(bar.x + bar.width + 16), 676, 20, low ? UI_RED : UI_SOFT, text);
    fillRect(bar, 5, UI_WHITE, 40);
    const double part = megabytes < MEMORY_FULL ? megabytes / MEMORY_FULL : 1;
    bar.width = (int)(bar.width * part);
    if (bar.width < bar.height) bar.width = bar.height;
    fillRect(bar, 5, low ? UI_RED : UI_BLUE, 255);
}

/// The logo, the app's name, the installed kaiHEN, and the blacklist.
static void drawHeader(const UiView* view) {
    static const char Name[] = "KaiHEN Manager";
    const int x = MARGIN + 60 + 20;
    drawIcon(MARGIN, 24, 60, Icon_Logo, UI_WHITE, UI_BLUE);
    drawText((float)x, 54, 33, UI_TEXT, Name);
    int end = UI_WIDTH - MARGIN;
    if (view->blacklist) {
        const char* warning = blacklistWarning(view->blacklist);
        drawBlacklist(view->blacklist, (float)(end - x - 34) - textWidth(Name, 33));
        if (warning) {
            const int size = fittingSize(warning, 20, 15, 720);
            end -= (int)textWidth(warning, size);
            drawText((float)end, 82, size, UI_RED, warning);
        }
    }
    char version[96] = "kaiHEN ";
    strncat(version, view->installed, sizeof(version) - strlen(version) - 1);
    const int width = end - x - 24;
    drawShortened((float)x, 82, width, fittingSize(version, 21, 15, width), UI_SOFT, version);
}

void uiDraw(uint32_t* pixels, size_t stride, const UiView* view) {
    g_pixels = pixels;
    g_stride = stride;
    drawBackground();
    if (view->screen != UiScreen_Start) drawHeader(view);

    const char* hint = "";
    switch (view->screen) {
    case UiScreen_Menu:
        drawMenu(view);
        hint = UI_Y " Blacklist    " UI_A " Select    " UI_PLUS " Exit";
        break;
    case UiScreen_Busy:
        drawMessage(view, Icon_Update, UI_BLUE);
        hint = view->locked ? "Please wait. Do not turn off the console." : "Please wait.";
        break;
    case UiScreen_List:
        drawList(view);
        hint = view->hint ? view->hint : UI_A " Select    " UI_LEAVE;
        break;
    case UiScreen_Offer:
        hint = view->note_count > UI_NOTE_ROWS
            ? "Up/Down Scroll    " UI_A " Select    " UI_LEAVE
            : UI_A " Select    " UI_LEAVE;
        if (view->note_count) {
            drawQuestion(view);
            break;
        }
        drawMessage(view, Icon_Question, view->danger ? UI_RED : UI_BLUE);
        drawButton(OfferButtons[0], view->selected == 0, view->danger, 28, view->button);
        drawButton(OfferButtons[1], view->selected == 1, false, 28, view->other);
        break;
    case UiScreen_Result:
        drawMessage(view, view->good ? Icon_Good : Icon_Bad, view->good ? UI_GREEN : UI_RED);
        drawButton(CloseButton, true, false, 30, view->button);
        hint = view->closes ? UI_A " Select    " UI_PLUS " Exit" : UI_A " Select    " UI_LEAVE;
        break;
    case UiScreen_Info:
        drawInfo(view);
        hint = view->note_count > UI_NOTE_ROWS ? "Up/Down Scroll    " UI_LEAVE : UI_LEAVE;
        break;
    case UiScreen_Start:
        drawStart(view);
        hint = UI_B " Skip    " UI_PLUS " Exit";
        break;
    }
    const float hint_x = UI_WIDTH - MARGIN - textWidth(hint, 25);
    drawText(hint_x, 690, 25, UI_TEXT, hint);
    const int width = (int)hint_x - MARGIN - 40;
    if (view->screen == UiScreen_List && view->memory > 0) {
        drawMemory(view->memory);
        if (view->footer)
            drawText(MARGIN, 702, fittingSize(view->footer, 20, 15, width), UI_SOFT, view->footer);
    } else if (view->footer) {
        drawFooter(view->footer, width);
    }
}

static bool contains(Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}

bool uiIsOnNotes(const UiView* view, int x, int y) {
    return (view->screen == UiScreen_Offer || view->screen == UiScreen_Info) &&
        view->note_count && contains(NotesArea, x, y);
}

unsigned uiControlMove(const UiRow* row, unsigned control, int x) {
    const int now = (int)control;
    if (!x && !(row->controls & 1u << now))
        for (int away = 1; away < UiControl_Count; away++) {
            if (now >= away && row->controls & 1u << (now - away)) return (unsigned)(now - away);
            if (now + away < UiControl_Count && row->controls & 1u << (now + away))
                return (unsigned)(now + away);
        }
    for (int i = now + x; x && i >= 0 && i < UiControl_Count; i += x)
        if (row->controls & 1u << i) return (unsigned)i;
    return x ? uiControlMove(row, control, 0) : control;
}

int uiControlAt(const UiView* view, int x, int y) {
    const int index = view->screen == UiScreen_List ? uiButtonAt(view, x, y) : -1;
    if (index < 0) return -1;
    for (unsigned i = 0; i < UiControl_Count; i++) {
        // As high as the row: easier to touch.
        const Rect r = controlRect(&view->rows[index], (Rect){0}, i);
        if (view->rows[index].controls & 1u << i && x >= r.x - 6 && x < r.x + r.width + 6)
            return (int)i;
    }
    return -1;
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
        if (contains(rowRect(view, i), x, y)) return (int)(view->first_row + i);
    return (view->screen == UiScreen_Result && contains(CloseButton, x, y)) ||
        (view->screen == UiScreen_Info && contains(InfoButton, x, y)) ? 0 : -1;
}
