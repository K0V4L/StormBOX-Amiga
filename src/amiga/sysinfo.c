#include "sysinfo.h"
#include <cybergraphics/cybergraphics.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <intuition/screens.h>
#include <proto/cybergraphics.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

struct Library *CyberGfxBase;

void add(char *out, ULONG cap, const char *format, ...)
{
    ULONG n = strlen(out);
    va_list args;

    va_start(args, format);
    if (n < cap)
        vsnprintf(out + n, cap - n, format, args);
    va_end(args);
}

void screen_line(struct Screen *s, char *out, ULONG cap)
{
    ULONG mode = GetVPModeID(&s->ViewPort);
    ULONG depth = GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH);
    const char *kind = GfxBase->ChipRevBits0 & GFXF_AA_LISA ? "AGA" : "ECS/OCS";

    /* Picasso96 provides cybergraphics.library too. */
    if ((CyberGfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 40)) != NULL) {
        if (mode != (ULONG)INVALID_ID && IsCyberModeID(mode)) {
            kind = "RTG";
            depth = GetCyberMapAttr(s->RastPort.BitMap, CYBRMATTR_DEPTH);
        }
        CloseLibrary(CyberGfxBase);
        CyberGfxBase = NULL;
    }
    out[0] = 0;
    add(out, cap, "%dx%d, %lu bit, %s, tryb $%08lx", s->Width, s->Height, (unsigned long)depth, kind, (unsigned long)mode);
}

static void library_line(char *out, ULONG cap, const char *name)
{
    struct Library *l = OpenLibrary((STRPTR)name, 0);

    if (l) {
        add(out, cap, "%s %d.%d\n", name, l->lib_Version, l->lib_Revision);
        CloseLibrary(l);
    } else
        add(out, cap, "%s: brak\n", name);
}

int clock_is_set(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    return ds.ds_Days >= 17532; /* 2026-01-01, counted from 1978-01-01 */
}

void sysinfo(struct Screen *s, char *out, ULONG cap)
{
    static const char *const libs[] = {"muimaster.library", "amisslmaster.library", "bsdsocket.library",
                                       "cybergraphics.library", "Picasso96API.library", "68040.library"};
    UWORD flags = SysBase->AttnFlags;
    char day[LEN_DATSTRING], clock[LEN_DATSTRING], line[120];
    struct DateTime dt;
    ULONG i;

    out[0] = 0;
    add(out, cap, "Kickstart %d.%d, exec %d.%d\n", SysBase->LibNode.lib_Version, SysBase->SoftVer,
        SysBase->LibNode.lib_Version, SysBase->LibNode.lib_Revision);
    add(out, cap, "Procesor: %s, FPU: %s\n",
        flags & AFF_68060 ? "68060" : flags & AFF_68040 ? "68040" : flags & AFF_68030 ? "68030" : flags & AFF_68020 ? "68020" : "68000",
        flags & (AFF_68881 | AFF_68882 | AFF_FPU40) ? "tak" : "nie");
    add(out, cap, "Pamiec: Fast %lu KB, Chip %lu KB\n", (unsigned long)(AvailMem(MEMF_FAST) >> 10), (unsigned long)(AvailMem(MEMF_CHIP) >> 10));
    if (s) {
        screen_line(s, line, sizeof line);
        add(out, cap, "Ekran: %s\n", line);
    }
    memset(&dt, 0, sizeof dt);
    DateStamp(&dt.dat_Stamp);
    dt.dat_Format = FORMAT_INT;
    dt.dat_StrDate = (STRPTR)day;
    dt.dat_StrTime = (STRPTR)clock;
    if (DateToStr(&dt))
        add(out, cap, "Zegar: %s %s%s\n", day, clock, clock_is_set() ? "" : " (zla data!)");
    for (i = 0; i < sizeof libs / sizeof libs[0]; i++)
        library_line(out, cap, libs[i]);
}
