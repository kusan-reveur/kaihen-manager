// SPDX-License-Identifier: GPL-2.0-only
// Software drawing into a 1280x720 RGBA8888 picture. It uses no services, so
// it goes on working while HEN is being replaced.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "blacklist.h"
#include "qr.h"

#define UI_WIDTH 1280
#define UI_HEIGHT 720
#define UI_MENU_BUTTONS 8
#define UI_LIST_ROWS 5
#define UI_FACTS 8 ///< The most of UiView.facts.
#define UI_NOTE_ROWS 14
#define UI_NOTE_STEP 26 ///< The height of one of these rows.
#define UI_RGB(r, g, b) (0xff000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))

/// Begins a line of UiView.text that must not be missed: in another color, below a gap.
#define UI_WARN "\x01"

/// The buttons' symbols, for texts.
#define UI_A "\xee\x83\xa0"
#define UI_B "\xee\x83\xa1"
#define UI_X "\xee\x83\xa2"
#define UI_Y "\xee\x83\xa3"
#define UI_PLUS "\xee\x83\xaf"
/// The end of the hints on most screens.
#define UI_LEAVE UI_B " Back    " UI_PLUS " Exit"

/// The logo's colors, and what goes with them.
#define UI_NIGHT_TOP UI_RGB(29, 44, 77)
#define UI_NIGHT_END UI_RGB(13, 23, 48)
#define UI_WHITE UI_RGB(255, 255, 255)
#define UI_BLUE UI_RGB(59, 140, 255)
#define UI_LIGHT_BLUE UI_RGB(122, 178, 255)
#define UI_TEXT UI_RGB(255, 255, 255)
#define UI_NOTE UI_RGB(222, 230, 246)
#define UI_SOFT UI_RGB(172, 186, 214)
#define UI_GREEN UI_RGB(84, 220, 144)
#define UI_YELLOW UI_RGB(255, 196, 84)
#define UI_RED UI_RGB(255, 130, 122)
/// The selected card or button, and what is on it.
#define UI_SELECTED UI_RGB(33, 102, 222)
#define UI_SELECTED_SOFT UI_RGB(222, 233, 255)
#define UI_SELECTED_ACCENT UI_RGB(160, 202, 255)
#define UI_SELECTED_YELLOW UI_RGB(255, 232, 160)
#define UI_DANGER UI_RGB(196, 48, 52)

/// What a row of UiScreen_List can have at its right, in this order.
typedef enum {
    UiControl_Choose,  ///< A button, only beside UiControl_Info.
    UiControl_Info,    ///< A button for what is known about it.
    UiControl_Update,  ///< A button that installs or updates.
    UiControl_Run,     ///< A button that starts or stops a plugin, or opens an app.
    UiControl_Restart,
    UiControl_Switch,
    UiControl_Delete,
    UiControl_Count
} UiControl;

/// A line of UiScreen_List.
typedef struct {
    char title[96];
    char mark[32]; ///< Beside the title, or empty.
    char note[64]; ///< On the right, or after the title when there are controls.
    char text[256];
    unsigned controls; ///< The sum of 1 << UiControl. With 0 the whole row is a button.
    char button[16];   ///< What UiControl_Update says.
    bool runs;         ///< UiControl_Run stops it.
    bool opens;        ///< UiControl_Run opens it.
    bool on;           ///< UiControl_Switch
    bool toggles;      ///< Without controls: it is a switch, which shows `on`, not the note.
    bool update;       ///< There is one: UiControl_Update stands out.
    bool latest;       ///< There is none: a check after the note. Only with controls.
    bool warns;        ///< The text must not be missed: in another color. Without controls, the mark too.
    const char* section; ///< The heading above it, when another part of the list begins, or null.
} UiRow;

/// A line of UiScreen_List that is only there to be read.
typedef struct {
    char title[40];
    char text[256]; ///< In several lines when it is long.
    bool warns;     ///< As in UiRow.
} UiFact;

/// Everything that the screen shows.
typedef struct {
    const char* installed; ///< Installed version, below the app's name.
    const char* source;    ///< UiScreen_Menu: where kaiHEN comes from.
    const char* app;       ///< UiScreen_Menu: this app's version.
    bool plugins;          ///< UiScreen_Menu: the running kaiHEN can start and stop them.
    const char* update;    ///< UiScreen_Menu: what is known about a new kaiHEN,
    const char* app_update; ///< and about a new version of this app, or null.
    bool update_ready;     ///< There is one: makes the text green.
    bool app_update_ready;
    const char* footer;    ///< Bottom left, or null. In two lines when it is long.
    const Blacklist* blacklist; ///< Shown below the installed version, or null.
    enum { UiScreen_Menu, UiScreen_Busy, UiScreen_List, UiScreen_Offer, UiScreen_Result,
           UiScreen_Info, UiScreen_Start } screen;
    unsigned selected;     ///< The selected button or row.
    const UiRow* rows;     ///< UiScreen_List
    unsigned row_count;
    unsigned first_row;    ///< The topmost one on the screen.
    const UiFact* facts;   ///< UiScreen_List: above the rows, of which all must fit then.
    unsigned fact_count;
    unsigned control;      ///< The selected UiControl of a row that has some.
    const char* hint;      ///< UiScreen_List: what the buttons do, or null for A and B.
    double memory;         ///< UiScreen_List: MB that plugins can still get, as a bar above the footer, or 0.
    const char* title;     ///< The other screens' heading and text. In a list, of its first part.
    const char* text;      ///< Lines end with '\n', and can begin with UI_WARN. Not in UiScreen_Start.
    float fraction;        ///< UiScreen_Busy: 0 to 1, or negative when unknown.
    bool locked;           ///< UiScreen_Busy: the HOME Button is blocked.
    bool good;             ///< UiScreen_Result
    bool closes;           ///< UiScreen_Result: its button ends the app, so B does nothing.
    const char* button;    ///< UiScreen_Result, UiScreen_Info, and UiScreen_Offer's first one.
    const char* other;     ///< UiScreen_Offer's second one.
    bool danger;           ///< UiScreen_Offer: the first one deletes something.
    const char* address;   ///< UiScreen_Info: of the full page, without "https://",
    const QrCode* code;    ///< and the code for it.
    unsigned note_count;   ///< UiScreen_Offer, UiScreen_Info: what uiSetNotes returned, or 0.
    unsigned first_note;   ///< The topmost line of the notes on the screen.
    double seconds;        ///< For the animations.
} UiView;

/// The system's fonts: text, and the button symbols. They are not copied.
bool uiInitialize(const void* text_font, const void* symbol_font);
/// stride is in pixels.
void uiDraw(uint32_t* pixels, size_t stride, const UiView* view);
/// The menu's button beside, above or below another one. x and y are -1, 0 or 1.
unsigned uiMenuMove(unsigned selected, int x, int y);
/// The next of a row's controls to the left or right, for x of -1 or 1. For 0 the same
/// one, or one near it when the row does not have it.
unsigned uiControlMove(const UiRow* row, unsigned control, int x);
/// The control at a point, in the row that uiButtonAt says. Or -1.
int uiControlAt(const UiView* view, int x, int y);
/// Breaks release notes into lines for the screen, and returns their number. The
/// text must stay as it is until the next call.
unsigned uiSetNotes(const char* notes);
/// Whether the point is on the notes.
bool uiIsOnNotes(const UiView* view, int x, int y);
/// The button or row of the view at a point, or -1.
int uiButtonAt(const UiView* view, int x, int y);
