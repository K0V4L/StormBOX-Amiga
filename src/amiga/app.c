/* StormTest: checks the four riskiest parts of the planned mail client on a real Amiga: the
 * Retro look in MUI, Polish letters, SQLite and a TLS login to an IMAP server. */
#include "../core/charset.h"
#include "../db/dbtest.h"
#include "net.h"
#include "retro.h"
#include "sysinfo.h"
#include <clib/alib_protos.h>
#include <intuition/classusr.h>
#include <libraries/iffparse.h>
#include <libraries/mui.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>
#include <stdio.h>
#include <string.h>

unsigned long __stack = 131072;
struct Library *MUIMasterBase;
static const char version[] __attribute__((used)) = "$VER: StormTest 0.1 (24.12.2026)";

#define REPORT "PROGDIR:StormTest-raport.txt"
#define TAG_STORM (TAG_USER | 0x53420000UL)

enum { KIND_HEADER, KIND_BUTTON, KIND_CARD, KIND_LABEL };
enum { A_KIND = (int)(TAG_STORM + 1), A_ICON, A_TEXT };
enum { ID_CONNECT = 1, ID_DATABASE, ID_REPORT, ID_SCALE };
enum { CARD_SYSTEM, CARD_DATABASE, CARD_NETWORK, CARD_COUNT };

/* ---- program state ---- */

static Retro retro;
static Card cards[CARD_COUNT];
static char header_line[120];
static Object *card_objects[CARD_COUNT];
static char net_library[80], net_tls[120], net_result[300], net_hint[240], db_line[200];
static unsigned long net_messages;

static void set8(char *out, size_t cap, const char *utf8) { utf8_to_latin2(utf8, strlen(utf8), out, cap); }

static void show(int card, int state, const char *line1, const char *line2)
{
    Card *c = &cards[card];

    c->state = state;
    if (line1)
        snprintf(c->line[0], sizeof c->line[0], "%s", line1);
    if (line2)
        snprintf(c->line[1], sizeof c->line[1], "%s", line2);
    if (card_objects[card])
        MUI_Redraw(card_objects[card], MADF_DRAWOBJECT);
}

static void show8(int card, int state, const char *utf8_1, const char *utf8_2)
{
    char a[240], b[240];

    set8(a, sizeof a, utf8_1);
    set8(b, sizeof b, utf8_2);
    show(card, state, a, b);
}

/* ---- the Retro class: one Area subclass draws every part of the theme ---- */

typedef struct {
    ULONG kind, icon;
    char text[80];
    int card; /* KIND_CARD: index into cards[] */
} View;

static ULONG view_new(struct IClass *cl, Object *obj, struct opSet *msg)
{
    View *v;

    obj = (Object *)DoSuperMethodA(cl, obj, (Msg)msg);
    if (!obj)
        return 0;
    v = INST_DATA(cl, obj);
    v->kind = GetTagData(A_KIND, KIND_LABEL, msg->ops_AttrList);
    v->icon = v->card = (int)GetTagData(A_ICON, 0, msg->ops_AttrList);
    set8(v->text, sizeof v->text, (const char *)GetTagData(A_TEXT, (ULONG)"", msg->ops_AttrList));
    return (ULONG)obj;
}

static ULONG view_minmax(struct IClass *cl, Object *obj, struct MUIP_AskMinMax *msg)
{
    View *v = INST_DATA(cl, obj);
    struct MUI_MinMax *m;
    int w, h, grows = 1;

    DoSuperMethodA(cl, obj, (Msg)msg);
    switch (v->kind) {
    case KIND_HEADER: w = 460 * retro.scale; h = retro_header_height(&retro); break;
    case KIND_BUTTON: w = retro_button_width(&retro, v->text); h = retro_button_height(&retro); grows = 0; break;
    case KIND_CARD: w = 460 * retro.scale; h = retro_card_height(&retro); break;
    default: w = retro_text_width(&retro, v->text); h = FONT_H * retro.scale; grows = 0; break;
    }
    m = msg->MinMaxInfo;
    m->MinWidth += w;
    m->DefWidth += grows ? w + 100 * retro.scale : w;
    m->MaxWidth += grows ? MUI_MAXMAX : w;
    m->MinHeight += h;
    m->DefHeight += h;
    m->MaxHeight += h;
    return 0;
}

static ULONG view_draw(struct IClass *cl, Object *obj, struct MUIP_Draw *msg)
{
    View *v = INST_DATA(cl, obj);
    struct RastPort *rp;
    ULONG pressed = 0;
    int x, y, w, h;

    DoSuperMethodA(cl, obj, (Msg)msg);
    if (!(msg->flags & (MADF_DRAWOBJECT | MADF_DRAWUPDATE)))
        return 0;
    rp = _rp(obj);
    x = _mleft(obj);
    y = _mtop(obj);
    w = _mwidth(obj);
    h = _mheight(obj);
    switch (v->kind) {
    case KIND_HEADER: retro_header(&retro, rp, x, y, w, h, header_line); break;
    case KIND_BUTTON:
        GetAttr(MUIA_Selected, obj, &pressed);
        retro_button(&retro, rp, x, y, w, h, (int)v->icon, v->text, pressed != 0);
        break;
    case KIND_CARD: retro_card(&retro, rp, x, y, w, h, &cards[v->card]); break;
    default: retro_label(&retro, rp, x, y, w, h, v->text);
    }
    return 0;
}

static ULONG view_dispatch(struct IClass *cl __asm("a0"), Object *obj __asm("a2"), Msg msg __asm("a1"))
{
    ULONG r;

    switch (msg->MethodID) {
    case OM_NEW:
        return view_new(cl, obj, (struct opSet *)msg);
    case MUIM_Setup:
        if (!DoSuperMethodA(cl, obj, msg))
            return FALSE;
        retro_get_pens(&retro, _screen(obj));
        return TRUE;
    case MUIM_Cleanup:
        retro_free_pens(&retro);
        break;
    case MUIM_AskMinMax:
        return view_minmax(cl, obj, (struct MUIP_AskMinMax *)msg);
    case MUIM_Draw:
        return view_draw(cl, obj, (struct MUIP_Draw *)msg);
    case OM_SET:
        r = DoSuperMethodA(cl, obj, msg);
        if (FindTagItem(MUIA_Selected, ((struct opSet *)msg)->ops_AttrList))
            MUI_Redraw(obj, MADF_DRAWOBJECT);
        return r;
    }
    return DoSuperMethodA(cl, obj, msg);
}

/* ---- window ---- */

static struct MUI_CustomClass *view_class;
static Object *app, *window, *field_server, *field_user, *field_password;

static Object *view(ULONG kind, ULONG icon, const char *utf8)
{
    ULONG button = kind == KIND_BUTTON;

    return NewObject(view_class->mcc_Class, NULL,
                     A_KIND, kind, A_ICON, icon, A_TEXT, (ULONG)utf8,
                     MUIA_FillArea, FALSE, MUIA_Font, (ULONG)retro.font,
                     button ? MUIA_InputMode : TAG_IGNORE, MUIV_InputMode_RelVerify,
                     button ? MUIA_ShowSelState : TAG_IGNORE, FALSE,
                     button ? MUIA_CycleChain : TAG_IGNORE, 1,
                     TAG_DONE);
}

static Object *field(const char *value, int secret)
{
    return MUI_NewObject(MUIC_String, MUIA_Frame, MUIV_Frame_String, MUIA_String_MaxLen, 200,
                         MUIA_String_Contents, (ULONG)value, MUIA_String_Secret, (ULONG)secret,
                         MUIA_Font, (ULONG)retro.font, MUIA_CycleChain, 1, TAG_DONE);
}

static void on_click(Object *button, ULONG id)
{
    DoMethod(button, MUIM_Notify, MUIA_Pressed, FALSE, (ULONG)app, 2, MUIM_Application_ReturnID, id);
}

/* Takes no reference: MUI disposes of everything with the application. */
static int open_window(struct Screen *own)
{
    /* Colour C_BACK of the theme, as a MUI image specification. */
    static const char back[] = "2:0b0b0b0b,10101010,26262626";
    Object *connect, *database, *report, *scale, *buttons, *fields, *root;
    int i;

    connect = view(KIND_BUTTON, ICON_GET, "Połącz");
    database = view(KIND_BUTTON, ICON_CHECK, "Test bazy");
    report = view(KIND_BUTTON, ICON_EXPORT, "Zapisz raport");
    scale = view(KIND_BUTTON, ICON_ALL, retro.scale == 1 ? "Rozmiar x2" : "Rozmiar x1");
    for (i = 0; i < CARD_COUNT; i++)
        card_objects[i] = view(KIND_CARD, (ULONG)i, "");
    buttons = MUI_NewObject(MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, 6 * retro.scale,
                            MUIA_Group_Child, (ULONG)connect, MUIA_Group_Child, (ULONG)database,
                            MUIA_Group_Child, (ULONG)report, MUIA_Group_Child, (ULONG)scale,
                            MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_DONE), TAG_DONE);
    fields = MUI_NewObject(MUIC_Group, MUIA_Group_Columns, 2, MUIA_Group_Spacing, 4 * retro.scale,
                           MUIA_Group_Child, (ULONG)view(KIND_LABEL, 0, "Serwer IMAP"),
                           MUIA_Group_Child, (ULONG)(field_server = field("imap.gmail.com", 0)),
                           MUIA_Group_Child, (ULONG)view(KIND_LABEL, 0, "Adres e-mail"),
                           MUIA_Group_Child, (ULONG)(field_user = field("", 0)),
                           MUIA_Group_Child, (ULONG)view(KIND_LABEL, 0, "Hasło aplikacji"),
                           MUIA_Group_Child, (ULONG)(field_password = field("", 1)), TAG_DONE);
    root = MUI_NewObject(MUIC_Group, MUIA_Background, (ULONG)back, MUIA_Group_Spacing, 6 * retro.scale,
                         MUIA_InnerLeft, 8, MUIA_InnerRight, 8, MUIA_InnerTop, 8, MUIA_InnerBottom, 8,
                         MUIA_Group_Child, (ULONG)view(KIND_HEADER, 0, ""),
                         MUIA_Group_Child, (ULONG)fields, MUIA_Group_Child, (ULONG)buttons,
                         MUIA_Group_Child, (ULONG)card_objects[CARD_SYSTEM],
                         MUIA_Group_Child, (ULONG)card_objects[CARD_DATABASE],
                         MUIA_Group_Child, (ULONG)card_objects[CARD_NETWORK],
                         MUIA_Group_Child, (ULONG)MUI_NewObject(MUIC_Rectangle, TAG_DONE), TAG_DONE);
    window = MUI_NewObject(MUIC_Window, MUIA_Window_Title, (ULONG)"StormBOX Amiga: program testowy",
                           MUIA_Window_ID, MAKE_ID('S', 'T', 'R', '0' + retro.scale),
                           own ? MUIA_Window_Screen : TAG_IGNORE, (ULONG)own,
                           MUIA_Window_RootObject, (ULONG)root, TAG_DONE);
    app = MUI_NewObject(MUIC_Application, MUIA_Application_Title, (ULONG)"StormTest",
                        MUIA_Application_Version, (ULONG)version, MUIA_Application_Base, (ULONG)"STORMTEST",
                        MUIA_Application_Author, (ULONG)"K0V4L",
                        MUIA_Application_Description, (ULONG)"StormBOX Amiga: test techniczny",
                        MUIA_Application_Window, (ULONG)window, TAG_DONE);
    if (!app)
        return 0;
    DoMethod(window, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (ULONG)app, 2,
             MUIM_Application_ReturnID, MUIV_Application_ReturnID_Quit);
    on_click(connect, ID_CONNECT);
    on_click(database, ID_DATABASE);
    on_click(report, ID_REPORT);
    on_click(scale, ID_SCALE);
    return 1;
}

static int is_open(void)
{
    ULONG open = FALSE;

    GetAttr(MUIA_Window_Open, window, &open);
    return open != FALSE;
}

/* ---- the tests ---- */

static void test_database(void)
{
    DbResult r;

    show8(CARD_DATABASE, STATE_BUSY, "Zapisuję 1000 wiadomości...", "");
    if (db_test("PROGDIR:", &r)) {
        snprintf(db_line, sizeof db_line, "SQLite %s: zapis 1000 wiadomości %ld ms, odczyt %ld ms", r.version, r.insert_ms, r.search_ms);
        show8(CARD_DATABASE, STATE_GOOD, db_line, "Dane wróciły po przerwanym zapisie.");
    } else {
        snprintf(db_line, sizeof db_line, "BŁĄD %s", r.error);
        show8(CARD_DATABASE, STATE_BAD, db_line, "");
    }
}

static void test_network(struct MsgPort *port)
{
    char *server = "", *user = "", *password = "";

    if (net_running())
        return;
    GetAttr(MUIA_String_Contents, field_server, (ULONG *)&server);
    GetAttr(MUIA_String_Contents, field_user, (ULONG *)&user);
    GetAttr(MUIA_String_Contents, field_password, (ULONG *)&password);
    if (!*user || !*password) {
        show8(CARD_NETWORK, STATE_BAD, "Wpisz adres i hasło aplikacji.", "Hasło nie jest zapisywane na dysku ani w raporcie.");
        return;
    }
    show8(CARD_NETWORK, STATE_BUSY, "Start...", "");
    if (!net_start(port, server, user, password, NULL))
        show8(CARD_NETWORK, STATE_BAD, "Nie mogę uruchomić procesu sieci.", "");
}

static void network_message(NetMsg *m)
{
    char line[300];

    if (m->kind == NET_STEP) {
        show(CARD_NETWORK, STATE_BUSY, m->text, "");
        return;
    }
    strcpy(net_library, m->library);
    strcpy(net_tls, m->tls);
    strcpy(net_result, m->text);
    strcpy(net_hint, m->hint);
    net_messages = m->mail.messages;
    if (m->kind == NET_OK) {
        snprintf(line, sizeof line, "Odebrane: %lu. Najnowszy: %s", m->mail.messages, m->mail.subject);
        show(CARD_NETWORK, STATE_GOOD, line, m->tls);
    } else
        show(CARD_NETWORK, STATE_BAD, m->text, m->hint);
}

static void report_line(BPTR fh, const char *name, const char *latin2)
{
    char ascii[320];

    latin2_to_ascii(latin2, ascii, sizeof ascii);
    FPrintf(fh, "%s%s\n", (ULONG)name, (ULONG)ascii);
}

static void save_report(void)
{
    static char info[2000];
    static const char *const states[] = {"nie uruchomiono", "w toku", "OK", "BLAD"};
    struct Screen *s = NULL;
    char text[200];
    BPTR fh = Open((STRPTR)REPORT, MODE_NEWFILE);

    if (!fh) {
        show8(CARD_SYSTEM, STATE_BAD, "Nie mogę zapisać raportu obok programu.", "");
        return;
    }
    GetAttr(MUIA_Window_Screen, window, (ULONG *)&s);
    sysinfo(s, info, sizeof info);
    /* No address, password, sender or subject: the report may be shared. */
    FPrintf(fh, "StormTest 0.1\n\n%s", (ULONG)info);
    FPrintf(fh, "Kolory dokladne: %ld z %ld, rozmiar x%ld\n\n", (LONG)retro.exact, (LONG)COLOR_COUNT, (LONG)retro.scale);
    set8(text, sizeof text, db_line);
    FPrintf(fh, "Baza: %s\n", (ULONG)states[cards[CARD_DATABASE].state]);
    report_line(fh, "  ", text);
    FPrintf(fh, "Siec: %s\n", (ULONG)states[cards[CARD_NETWORK].state]);
    report_line(fh, "  ", net_result);
    report_line(fh, "  ", net_hint);
    FPrintf(fh, "  AmiSSL: %s\n  %s\n  Wiadomosci: %lu\n", (ULONG)net_library, (ULONG)net_tls, net_messages);
    Close(fh);
    show8(CARD_SYSTEM, clock_is_set() ? STATE_GOOD : STATE_BAD, "Raport zapisany: StormTest-raport.txt obok programu.",
          clock_is_set() ? "" : "Zegar Amigi jest źle ustawiony, a to psuje szyfrowanie.");
}

/* ---- main loop ---- */

static ULONG run(struct MsgPort *port)
{
    ULONG id, signals = 0, net = 1UL << port->mp_SigBit;
    NetMsg *m;

    for (;;) {
        id = DoMethod(app, MUIM_Application_NewInput, (ULONG)&signals);
        if (id == (ULONG)MUIV_Application_ReturnID_Quit || id == ID_SCALE)
            return id;
        if (id == ID_CONNECT) test_network(port);
        if (id == ID_DATABASE) test_database();
        if (id == ID_REPORT) save_report();
        if (signals) {
            signals = Wait(signals | net | SIGBREAKF_CTRL_C);
            if (signals & SIGBREAKF_CTRL_C)
                return (ULONG)MUIV_Application_ReturnID_Quit;
        }
        while ((m = (NetMsg *)GetMsg(port)) != NULL) {
            network_message(m);
            net_free(m);
        }
    }
}

/* The process runs code of this program, so it must be gone before the program ends. */
static void finish_network(struct MsgPort *port)
{
    NetMsg *m;

    net_abort();
    while (net_running())
        Delay(5);
    while ((m = (NetMsg *)GetMsg(port)) != NULL)
        net_free(m);
}

static void complain(const char *text)
{
    struct EasyStruct es = {sizeof es, 0, (STRPTR)"StormTest", (STRPTR)text, (STRPTR)"OK"};

    EasyRequestArgs(NULL, &es, NULL, NULL);
}

int main(void)
{
    static const char *const titles[CARD_COUNT] = {"Ekran i system", "Baza SQLite", "Poczta przez TLS"};
    static const int icons[CARD_COUNT] = {ICON_SOURCE, ICON_FOLDER, ICON_LOCK};
    struct MsgPort *port = CreateMsgPort();
    struct Screen *pub, *own = NULL;
    ULONG id = ID_SCALE;
    int scale = 1, i, rc = RETURN_FAIL;
    char text[200];

    MUIMasterBase = OpenLibrary((STRPTR)MUIMASTER_NAME, 19);
    if (!MUIMasterBase)
        complain("Brak MUI (muimaster.library 19 lub nowszej).");
    pub = LockPubScreen(NULL);
    if (MUIMasterBase && port && pub &&
        (view_class = MUI_CreateCustomClass(NULL, MUIC_Area, NULL, sizeof(View), (APTR)view_dispatch)) != NULL) {
        own = retro_own_screen(pub, "StormBOX Amiga");
        screen_line(own ? own : pub, header_line, sizeof header_line);
        scale = (own ? own : pub)->Width >= 1600 && (own ? own : pub)->Height >= 1050 ? 2 : 1;
        for (i = 0; i < CARD_COUNT; i++) {
            cards[i].icon = icons[i];
            strcpy(cards[i].title, titles[i]);
        }
        show8(CARD_DATABASE, STATE_IDLE, "Naciśnij \"Test bazy\".", "");
        show8(CARD_NETWORK, STATE_IDLE, "Wpisz adres i hasło aplikacji, potem naciśnij \"Połącz\".", "");
        while (id == ID_SCALE) {
            id = (ULONG)MUIV_Application_ReturnID_Quit;
            if (!retro_make_font(&retro, scale)) {
                complain("Za malo pamieci Chip na czcionke.");
                break;
            }
            if (open_window(own)) {
                SetAttrs(window, MUIA_Window_Open, TRUE, TAG_DONE);
                if (is_open()) {
                    snprintf(text, sizeof text, "Kolory dokładne: %d z %d%s", retro.exact, COLOR_COUNT, own ? ", własny ekran" : "");
                    show8(CARD_SYSTEM, clock_is_set() ? STATE_GOOD : STATE_BAD, text,
                          clock_is_set() ? "" : "Zegar Amigi jest źle ustawiony, a to psuje szyfrowanie.");
                    id = run(port);
                    rc = RETURN_OK;
                    /* The class draws with the cards, and messages may still redraw them. */
                    finish_network(port);
                    if (cards[CARD_NETWORK].state == STATE_BUSY)
                        show8(CARD_NETWORK, STATE_IDLE, "Przerwano.", "");
                    SetAttrs(window, MUIA_Window_Open, FALSE, TAG_DONE);
                } else {
                    complain("Okno nie miesci sie na ekranie. Uzyj wiekszej rozdzielczosci.");
                    if (scale == 2)
                        id = ID_SCALE; /* back to the small size */
                }
            } else
                complain("MUI nie utworzylo okna.");
            for (i = 0; i < CARD_COUNT; i++)
                card_objects[i] = NULL;
            if (app)
                MUI_DisposeObject(app);
            app = NULL;
            retro_free_font(&retro);
            scale = 3 - scale;
        }
        MUI_DeleteCustomClass(view_class);
    }
    if (own)
        CloseScreen(own);
    if (pub)
        UnlockPubScreen(NULL, pub);
    if (MUIMasterBase)
        CloseLibrary(MUIMasterBase);
    if (port)
        DeleteMsgPort(port);
    return rc;
}
