/* Drawing of the Retro theme with graphics.library only, so it works in a MUI class and in a
 * plain window. Texts are ISO 8859-2. */
#ifndef RETRO_H
#define RETRO_H
#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/screens.h>
#include "../gen/art.h"
#include "../gen/logo.h"

enum {
    C_BACK, C_PANEL, C_CARD, C_FACE, C_LINE, C_LIGHT, C_DARK, C_TEXT, C_MUTED, C_ACCENT, C_FILL,
    C_TURQUOISE, C_YELLOW, C_GREEN, C_RED, C_ICONS, C_LOGO = C_ICONS + ICON_COLORS, COLOR_COUNT = C_LOGO + LOGO_COLORS
};
enum { STATE_IDLE, STATE_BUSY, STATE_GOOD, STATE_BAD };

typedef struct {
    LONG pen[COLOR_COUNT];
    int exact;                /* colours the screen shows exactly */
    int scale;                /* 1, or 2 for big screens */
    struct ColorMap *cm;
    struct TextFont *font;
    void *font_memory;
    ULONG font_size;
    int users;
} Retro;

typedef struct {
    int icon, state;
    char title[80];
    char line[2][240];
} Card;

/* A 256-colour screen for the theme when the Workbench has too few colours, or NULL when `s` is
 * good enough or no such screen can be opened. Close it with CloseScreen(). */
struct Screen *retro_own_screen(struct Screen *s, const char *title);

/* The font is made once per program run, the pens belong to a screen. */
int retro_make_font(Retro *r, int scale);
void retro_free_font(Retro *r);
void retro_get_pens(Retro *r, struct Screen *s);
void retro_free_pens(Retro *r);

int retro_text_width(const Retro *r, const char *text);
int retro_button_width(const Retro *r, const char *label);
int retro_button_height(const Retro *r);
int retro_card_height(const Retro *r);
int retro_header_height(const Retro *r);

/* All fill the whole w x h area. */
void retro_header(Retro *r, struct RastPort *rp, int x, int y, int w, int h, const char *screen);
void retro_button(Retro *r, struct RastPort *rp, int x, int y, int w, int h, int icon, const char *label, int pressed);
void retro_card(Retro *r, struct RastPort *rp, int x, int y, int w, int h, const Card *c);
void retro_label(Retro *r, struct RastPort *rp, int x, int y, int w, int h, const char *text);
#endif
