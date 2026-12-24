/* stormtest-cli: the same checks without MUI, for a Shell. WINDOW opens the theme in a plain
 * Intuition window. */
#include "../db/dbtest.h"
#include "net.h"
#include "retro.h"
#include "sysinfo.h"
#include "../core/charset.h"
#include <dos/rdargs.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdio.h>
#include <string.h>

unsigned long __stack = 131072;
static const char version[] __attribute__((used)) = "$VER: stormtest-cli 0.1 (24.12.2026)";

static void ask(const char *prompt, char *out, int cap, int secret)
{
    BPTR in = Input();
    int n = 0;
    UBYTE c;

    Printf("%s", (ULONG)prompt);
    Flush(Output());
    if (secret && IsInteractive(in)) {
        SetMode(in, 1);
        while (Read(in, &c, 1) == 1 && c != '\r' && c != '\n' && c != 3) {
            if ((c == 8 || c == 127) && n)
                n--;
            else if (c >= 32 && c < 127 && n + 1 < cap)
                out[n++] = (char)c;
        }
        SetMode(in, 0);
        PutStr("\n");
    } else {
        while (Read(in, &c, 1) == 1 && c != '\n')
            if (c != '\r' && n + 1 < cap)
                out[n++] = (char)c;
    }
    out[n] = 0;
}

static void say(const char *prefix, const char *latin2)
{
    char ascii[300];

    latin2_to_ascii(latin2, ascii, sizeof ascii);
    Printf("%s%s\n", (ULONG)prefix, (ULONG)ascii);
    Flush(Output());
}

static int net_test(const char *server, const char *ca)
{
    static char user[200], password[200];
    struct MsgPort *port = CreateMsgPort();
    int done = 0, ok = 0;
    NetMsg *m;

    if (!port)
        return 0;
    ask("Adres e-mail: ", user, sizeof user, 0);
    ask("Haslo aplikacji: ", password, sizeof password, 1);
    if (!net_start(port, server, user, password, ca)) {
        PutStr("Nie moge uruchomic procesu sieci\n");
        done = 1;
    }
    memset(password, 0, sizeof password);
    while (!done) {
        ULONG got = Wait(1UL << port->mp_SigBit | SIGBREAKF_CTRL_C);
        if (got & SIGBREAKF_CTRL_C)
            net_abort();
        while ((m = (NetMsg *)GetMsg(port)) != NULL) {
            say(m->kind == NET_STEP ? "  " : m->kind == NET_OK ? "SIEC: OK. " : "SIEC: BLAD. ", m->text);
            if (m->kind != NET_STEP) {
                done = 1;
                ok = m->kind == NET_OK;
                Printf("  %s\n  %s\n", (ULONG)m->library, (ULONG)m->tls);
                if (m->hint[0])
                    say("  ", m->hint);
                if (ok) {
                    Printf("  Wiadomosci: %lu\n", m->mail.messages);
                    say("  Od: ", m->mail.from);
                    say("  Temat: ", m->mail.subject);
                }
            }
            net_free(m);
        }
        if (!net_running())
            done = 1;
    }
    DeleteMsgPort(port);
    return ok;
}

static void draw(Retro *r, struct Window *w)
{
    static const char *const titles[] = {"Ekran i system", "Baza SQLite", "Gmail przez TLS", "Czcionka"};
    static const int icons[] = {ICON_ALL, ICON_FOLDER, ICON_LOCK, ICON_SOURCE};
    struct RastPort *rp = w->RPort;
    int x = w->BorderLeft, y = w->BorderTop, width = w->Width - w->BorderLeft - w->BorderRight, i, bx;
    char line[120];
    Card c;

    screen_line(w->WScreen, line, sizeof line);
    SetAPen(rp, (ULONG)r->pen[C_BACK]);
    RectFill(rp, x, y, x + width - 1, w->Height - w->BorderBottom - 1);
    retro_header(r, rp, x, y, width, retro_header_height(r), line);
    y += retro_header_height(r) + 8;
    for (i = 0, bx = x + 8; i < 3; i++) {
        static const char *const labels[] = {"Pobierz", "Test bazy", "Raport"};
        static const int art[] = {ICON_GET, ICON_CHECK, ICON_EXPORT};
        int bw = retro_button_width(r, labels[i]);
        retro_button(r, rp, bx, y, bw, retro_button_height(r), art[i], labels[i], i == 1);
        bx += bw + 6;
    }
    y += retro_button_height(r) + 8;
    for (i = 0; i < 4; i++) {
        memset(&c, 0, sizeof c);
        c.icon = icons[i];
        c.state = i;
        strcpy(c.title, titles[i]);
        sprintf(c.line[0], "Kolory dokladne: %d z %d", r->exact, COLOR_COUNT);
        strcpy(c.line[1], i == STATE_BAD ? "Podpowiedz, co zrobic" : "");
        retro_card(r, rp, x + 8, y, width - 16, retro_card_height(r), &c);
        y += retro_card_height(r) + 6;
    }
}

static void window(int scale)
{
    static Retro r;
    struct Screen *pub = LockPubScreen(NULL), *own, *s;
    struct Window *w;
    struct IntuiMessage *im;
    int width, height, done = 0;

    if (!pub)
        return;
    own = retro_own_screen(pub, "StormBOX");
    s = own ? own : pub;
    if (retro_make_font(&r, scale)) {
        retro_get_pens(&r, s);
        width = 560 * scale;
        height = retro_header_height(&r) + retro_button_height(&r) + 4 * (retro_card_height(&r) + 6) + 60;
        if (width > s->Width) width = s->Width;
        if (height > s->Height) height = s->Height;
        w = OpenWindowTags(NULL, WA_Title, (ULONG)"StormBOX: motyw Retro", WA_Width, width, WA_Height, height,
                           WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_Activate, TRUE,
                           own ? WA_CustomScreen : WA_PubScreen, (ULONG)s, WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW, TAG_DONE);
        if (w) {
            draw(&r, w);
            while (!done) {
                if (Wait(1UL << w->UserPort->mp_SigBit | SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C)
                    done = 1;
                while ((im = (struct IntuiMessage *)GetMsg(w->UserPort)) != NULL) {
                    if (im->Class == IDCMP_CLOSEWINDOW)
                        done = 1;
                    if (im->Class == IDCMP_REFRESHWINDOW) {
                        BeginRefresh(w);
                        draw(&r, w);
                        EndRefresh(w, TRUE);
                    }
                    ReplyMsg(&im->ExecMessage);
                }
            }
            CloseWindow(w);
        }
        retro_free_pens(&r);
        retro_free_font(&r);
    }
    if (own)
        CloseScreen(own);
    UnlockPubScreen(NULL, pub);
}

int main(void)
{
    enum { WINDOW, SERVER, CAFILE, SCALE, ARGS };
    static char info[2000];
    LONG args[ARGS] = {0};
    struct RDArgs *rd = ReadArgs((STRPTR)"WINDOW/S,SERVER/K,CAFILE/K,SCALE/K/N", args, NULL);
    struct Screen *s;
    DbResult db;
    int ok = 1;

    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"stormtest-cli");
        return RETURN_ERROR;
    }
    if (args[WINDOW])
        window(args[SCALE] && *(LONG *)args[SCALE] == 2 ? 2 : 1);
    else {
        s = LockPubScreen(NULL);
        sysinfo(s, info, sizeof info);
        if (s)
            UnlockPubScreen(NULL, s);
        PutStr((STRPTR)info);
        if (db_test("PROGDIR:", &db))
            Printf("BAZA: OK. SQLite %s, zapis 1000 wiadomosci %ld ms, odczyt %ld ms\n", (ULONG)db.version, db.insert_ms, db.search_ms);
        else {
            Printf("BAZA: BLAD. %s\n", (ULONG)db.error);
            ok = 0;
        }
        if (!net_test(args[SERVER] ? (const char *)args[SERVER] : "imap.gmail.com", (const char *)args[CAFILE]))
            ok = 0;
    }
    FreeArgs(rd);
    return ok ? RETURN_OK : RETURN_WARN;
}
