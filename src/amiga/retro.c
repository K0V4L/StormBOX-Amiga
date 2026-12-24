#include "retro.h"
#include "../core/charset.h"
#include <exec/memory.h>
#include <graphics/text.h>
#include <graphics/view.h>
#include <graphics/modeid.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

/* The colours of src/retro.css in the macOS app. */
static const ULONG rgb[C_ICONS] = {
    0x0b1026, 0x1a2347, 0x121936, 0x2b3768, 0x5a6cb8, 0x6b78a8, 0x1a213e, 0xeaeeff, 0xa9b4dc,
    0xff5fae, 0x8a1f63, 0x3fd0d4, 0xffd23f, 0x7bd14b, 0xff7a86
};

struct Screen *retro_own_screen(struct Screen *s, const char *title)
{
    static const WORD pens[] = {-1};
    ULONG mode;

    if (GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH) >= 8)
        return NULL;
    mode = BestModeID(BIDTAG_NominalWidth, 640, BIDTAG_NominalHeight, 512, BIDTAG_Depth, 8,
                      BIDTAG_MonitorID, GetVPModeID(&s->ViewPort) & MONITOR_ID_MASK, TAG_DONE);
    if (mode == (ULONG)INVALID_ID)
        mode = BestModeID(BIDTAG_NominalWidth, 640, BIDTAG_NominalHeight, 512, BIDTAG_Depth, 8, TAG_DONE);
    if (mode == (ULONG)INVALID_ID)
        return NULL;
    return OpenScreenTags(NULL, SA_DisplayID, mode, SA_Depth, 8, SA_Pens, (ULONG)pens, SA_SharePens, TRUE,
                          SA_FullPalette, TRUE, SA_Interleaved, TRUE, SA_Title, (ULONG)title, TAG_DONE);
}

int retro_make_font(Retro *r, int scale)
{
    enum { CHARS = 224 };
    ULONG cell = (ULONG)FONT_W * scale, height = (ULONG)FONT_H * scale;
    ULONG modulo = ((CHARS + 1) * cell + 15) / 16 * 2;
    ULONG bits = modulo * height, i, x, y;
    struct TextFont *f;
    UBYTE *data;
    ULONG *loc;

    r->scale = scale;
    /* Chip memory, because on AGA screens the blitter reads the letters. */
    r->font_size = sizeof *f + (CHARS + 1) * sizeof(ULONG) + bits;
    r->font_memory = AllocMem(r->font_size, MEMF_CHIP | MEMF_CLEAR);
    if (!r->font_memory)
        return 0;
    f = r->font_memory;
    loc = (ULONG *)(f + 1);
    data = (UBYTE *)(loc + CHARS + 1);
    for (i = 0; i <= CHARS; i++) {
        loc[i] = (i * cell) << 16 | cell;
        for (y = 0; y < height; y++) {
            /* The last cell is a box, shown for characters the font does not have. */
            UWORD row = i < CHARS ? font_rows[i][y / scale]
                                  : (y / scale == 4 || y / scale == 16) ? 0x7E00 : y / scale > 4 && y / scale < 16 ? 0x4200 : 0;
            for (x = 0; x < cell; x++)
                if (row & (0x8000 >> (x / scale))) {
                    ULONG bit = i * cell + x;
                    data[y * modulo + (bit >> 3)] |= 0x80 >> (bit & 7);
                }
        }
    }
    f->tf_Message.mn_Node.ln_Type = NT_FONT;
    f->tf_Message.mn_Node.ln_Name = scale == 1 ? "StormRetro.font" : "StormRetro2.font";
    f->tf_Message.mn_Length = (UWORD)r->font_size;
    f->tf_YSize = (UWORD)height;
    f->tf_XSize = (UWORD)cell;
    f->tf_Style = FS_NORMAL;
    f->tf_Flags = FPF_DESIGNED;
    f->tf_Baseline = (UWORD)(FONT_BASELINE * scale);
    f->tf_BoldSmear = 1;
    f->tf_LoChar = 32;
    f->tf_HiChar = 255;
    f->tf_CharData = data;
    f->tf_Modulo = (UWORD)modulo;
    f->tf_CharLoc = loc;
    AddFont(f);
    r->font = f;
    return 1;
}

void retro_free_font(Retro *r)
{
    if (r->font)
        RemFont(r->font);
    if (r->font_memory)
        FreeMem(r->font_memory, r->font_size);
    r->font = NULL;
    r->font_memory = NULL;
}

void retro_get_pens(Retro *r, struct Screen *s)
{
    int i;

    if (r->users++)
        return;
    r->cm = s->ViewPort.ColorMap;
    r->exact = 0;
    for (i = 0; i < COLOR_COUNT; i++) {
        ULONG c = i < C_ICONS ? rgb[i] : i < C_LOGO ? icon_rgb[i - C_ICONS] : logo_rgb[i - C_LOGO], got[3];
        ULONG red = c >> 16, green = c >> 8 & 255, blue = c & 255;
        r->pen[i] = ObtainBestPen(r->cm, red * 0x01010101UL, green * 0x01010101UL, blue * 0x01010101UL,
                                  OBP_Precision, PRECISION_EXACT, TAG_DONE);
        if (r->pen[i] < 0)
            continue;
        GetRGB32(r->cm, r->pen[i], 1, got);
        if (got[0] >> 24 == red && got[1] >> 24 == green && got[2] >> 24 == blue)
            r->exact++;
    }
}

void retro_free_pens(Retro *r)
{
    int i;

    if (!r->users || --r->users)
        return;
    for (i = 0; i < COLOR_COUNT; i++)
        if (r->pen[i] >= 0)
            ReleasePen(r->cm, r->pen[i]);
}

static void pen(Retro *r, struct RastPort *rp, int color)
{
    SetAPen(rp, r->pen[color] < 0 ? 1 : (ULONG)r->pen[color]);
}

static void fill(Retro *r, struct RastPort *rp, int color, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    pen(r, rp, color);
    RectFill(rp, x, y, x + w - 1, y + h - 1);
}

static void text(Retro *r, struct RastPort *rp, int color, int x, int y, int width, const char *s)
{
    int cell = FONT_W * r->scale, n = (int)strlen(s), fits = width / cell;

    if (n > fits)
        n = fits;
    if (n <= 0)
        return;
    SetFont(rp, r->font);
    SetSoftStyle(rp, FS_NORMAL, 255);
    SetDrMd(rp, JAM1);
    pen(r, rp, color);
    Move(rp, x, y + r->font->tf_Baseline);
    Text(rp, (STRPTR)s, (ULONG)n);
}

/* Pixel art: 0 is transparent, 1.. are the colours from `first`. */
static void art(Retro *r, struct RastPort *rp, const unsigned char *data, int cols, int rows, int first, int x, int y, int size)
{
    int row, col;

    for (row = 0; row < rows; row++, data += cols)
        for (col = 0; col < cols;) {
            int c = data[col], run = 1;
            while (col + run < cols && data[col + run] == c)
                run++;
            if (c)
                fill(r, rp, first + c - 1, x + col * size, y + row * size, run * size, size);
            col += run;
        }
}

static void icon(Retro *r, struct RastPort *rp, int which, int x, int y, int size)
{
    art(r, rp, &icon_data[which][0][0], 16, 16, C_ICONS, x, y, size);
}

/* A box with stepped corners. `edge` is the thickness of its frame in theme pixels. */
static void notched(Retro *r, struct RastPort *rp, int frame, int inside, int edge, int x, int y, int w, int h)
{
    int p = 2 * r->scale, e = edge * r->scale;

    fill(r, rp, frame, x + p, y, w - 2 * p, h);
    fill(r, rp, frame, x, y + p, w, h - 2 * p);
    fill(r, rp, inside, x + p + (e > p ? e - p : 0), y + e, w - 2 * (p + (e > p ? e - p : 0)), h - 2 * e);
    fill(r, rp, inside, x + e, y + p + e, w - 2 * e, h - 2 * (p + e));
}

int retro_text_width(const Retro *r, const char *s) { return (int)strlen(s) * FONT_W * r->scale; }
int retro_button_width(const Retro *r, const char *label) { return retro_text_width(r, label) + 40 * r->scale; }
int retro_button_height(const Retro *r) { return 30 * r->scale; }
int retro_card_height(const Retro *r) { return (3 * FONT_H + 12) * r->scale; }
int retro_header_height(const Retro *r) { return (3 * FONT_H + 10) * r->scale; }

void retro_header(Retro *r, struct RastPort *rp, int x, int y, int w, int h, const char *screen)
{
    static const char pangram[] = "Zażółć gęślą jaźń ZAŻÓŁĆ GĘŚLĄ JAŹŃ";
    char line[120];
    int s = r->scale, left = x + (LOGO_W + 18) * s, room = w - (LOGO_W + 26) * s, i, size;

    fill(r, rp, C_PANEL, x, y, w, h);
    fill(r, rp, C_LINE, x, y + h - 2 * s, w, 2 * s);
    art(r, rp, &logo_data[0][0], LOGO_W, LOGO_H, C_LOGO, x + 8 * s, y + (h - LOGO_H * s) / 2, s);
    text(r, rp, C_TURQUOISE, left, y + 4 * s, room, "StormBOX Amiga");
    fill(r, rp, C_ACCENT, left, y + 25 * s, 14 * FONT_W * s, 2 * s);
    utf8_to_latin2(pangram, sizeof pangram - 1, line, sizeof line);
    text(r, rp, C_TEXT, left, y + 27 * s, room, line);
    text(r, rp, C_MUTED, left, y + 49 * s, room, screen);
    /* The whole palette, to compare with the macOS app. */
    size = 10 * s;
    left = x + w - 8 * s - C_LOGO * size;
    if (left > x + (LOGO_W + 18 + 15 * FONT_W) * s)
        for (i = 0; i < C_LOGO; i++)
            fill(r, rp, i, left + i * size, y + 6 * s, size - s, size - s);
}

void retro_button(Retro *r, struct RastPort *rp, int x, int y, int w, int h, int which, const char *label, int pressed)
{
    int s = r->scale, p = 2 * s, down = pressed ? s : 0;

    fill(r, rp, C_BACK, x, y, w, h);
    fill(r, rp, C_FACE, x + p, y, w - 2 * p, h);
    fill(r, rp, C_FACE, x, y + p, w, h - 2 * p);
    fill(r, rp, pressed ? C_DARK : C_LIGHT, x + p, y, w - 2 * p, p);
    if (!pressed)
        fill(r, rp, C_DARK, x + p, y + h - p, w - 2 * p, p);
    icon(r, rp, which, x + 8 * s, y + (h - 16 * s) / 2 + down, s);
    text(r, rp, C_TEXT, x + 30 * s, y + (h - FONT_H * s) / 2 + down, w - 34 * s, label);
}

void retro_card(Retro *r, struct RastPort *rp, int x, int y, int w, int h, const Card *c)
{
    static const int light[] = {C_FACE, C_YELLOW, C_GREEN, C_RED};
    static const char *const word[] = {"-", "...", "OK", "B\xA3\xA1" "D"};
    int s = r->scale, left = x + 50 * s, status = 4 * FONT_W * s, i;

    fill(r, rp, C_BACK, x, y, w, h);
    if (c->state == STATE_BUSY)
        notched(r, rp, C_ACCENT, C_FILL, 2, x, y, w, h);
    else
        notched(r, rp, C_FACE, C_CARD, 2, x, y, w, h);
    icon(r, rp, c->icon, x + 10 * s, y + (h - 32 * s) / 2, 2 * s);
    text(r, rp, C_TEXT, left, y + 5 * s, w - 60 * s - status - 20 * s, c->title);
    for (i = 0; i < 2; i++)
        text(r, rp, i ? C_YELLOW : c->state == STATE_BUSY ? C_TEXT : C_MUTED, left, y + (6 + (i + 1) * FONT_H) * s, w - 58 * s, c->line[i]);
    fill(r, rp, light[c->state], x + w - 20 * s, y + 11 * s, 10 * s, 10 * s);
    text(r, rp, light[c->state] == C_FACE ? C_MUTED : light[c->state],
         x + w - 26 * s - retro_text_width(r, word[c->state]), y + 5 * s, status, word[c->state]);
}

void retro_label(Retro *r, struct RastPort *rp, int x, int y, int w, int h, const char *s)
{
    fill(r, rp, C_BACK, x, y, w, h);
    text(r, rp, C_TEXT, x, y + (h - FONT_H * r->scale) / 2, w, s);
}
