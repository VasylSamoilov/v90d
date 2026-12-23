/* tmenu.h: the menu as a caller sees it. Everything it sends is played into
 * a test terminal (vt.h), which must then show exactly the menu's screen;
 * keys come in as a terminal sends them. */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "tmenu.h"
#include "vt.h"

static tdir_t D;
static tmenu_t M;
static vt_t V;
static uint32_t now = 1000;
static uint8_t sent[1 << 20]; static size_t sent_n;     /* everything that went down the line */

static int tonight(void *ctx, int i, char l[20], char v[16], int *c)
{
    (void)ctx;
    if (i == 0) { strcpy(l, "Lines busy"); strcpy(v, "1 of 2"); *c = TS_LG; return 1; }
    if (i == 1) { strcpy(l, "This call"); strcpy(v, "V.90 50666"); *c = TS_YL; return 1; }
    return 0;
}
static int ready, busy;
static int own(void *ctx, int id, tscr *s)
{
    int i;
    (void)ctx;
    if (!ready) return TM_NOT_READY;
    if (busy) {                 /* a colour change in every cell */
        for (i = 0; i < TSCR_COLS * TSCR_ROWS; i++) {
            s->c[i].ch = '#'; s->c[i].fg = (uint8_t)(i & 1 ? TS_R : TS_G); s->c[i].bg = TS_K;
        }
        return -1;
    }
    tscr_put(s, 2, 2, id == TM_OWN ? "YOUR ACCOUNT" : "?", TS_WH, -1);
    return -1;
}
static int who(void *ctx, int i, tmenu_who *r)
{
    (void)ctx;
    if (i > 0) return 0;
    strcpy(r->node, "1"); strcpy(r->who, "Line 1"); strcpy(r->where, "this menu"); strcpy(r->speed, "V.90 50666");
    r->minutes = 2; r->you = 1;
    return 1;
}

/* the line takes everything; the terminal plays it */
static size_t drain(void)
{
    uint8_t b[512]; size_t n, all = 0;
    while ((n = tmenu_output(&M, b, sizeof b)) > 0) {
        vt_play(&V, b, n);
        if (sent_n + n < sizeof sent) { memcpy(sent + sent_n, b, n); sent_n += n; }
        all += n;
    }
    return all;
}
/* the line takes up to cap octets, once */
static size_t take(size_t cap)
{
    static uint8_t b[TM_OUT];
    size_t n = tmenu_output(&M, b, cap < sizeof b ? cap : sizeof b);
    vt_play(&V, b, n);
    if (sent_n + n < sizeof sent) { memcpy(sent + sent_n, b, n); sent_n += n; }
    return n;
}
static void keys(const char *s) { tmenu_input(&M, (const uint8_t *)s, strlen(s), now); }
static void wait_ms(int ms) { int i; for (i = 0; i < ms; i++) { now++; tmenu_poll(&M, now); } }
static int shows(const char *text)          /* the text is somewhere on the caller's screen */
{
    char row[TSCR_COLS + 1]; int y, x;
    for (y = 0; y < TSCR_ROWS; y++) {
        for (x = 0; x < TSCR_COLS; x++) row[x] = (char)V.c[y * TSCR_COLS + x].ch;
        row[TSCR_COLS] = 0;
        if (strstr(row, text)) return 1;
    }
    return 0;
}
static int line_has(const char *s)
{
    size_t i, k = strlen(s);
    for (i = 0; i + k <= sent_n; i++) if (!memcmp(sent + i, s, k)) return 1;
    return 0;
}

static void setup(tmenu_cfg *c)
{
    memset(c, 0, sizeof *c);
    c->title = "NETSTALGIA ONLINE"; c->dialed = "6387825442"; c->connect = "CONNECT 50666/V90/LAPM/V44";
    c->node = "Line 1"; c->speed = "V.90 50666/31200"; c->user = "Line 1";
    c->hello[0] = "Hello. This box answers on two lines.";
    c->items[0] = (tmenu_item){ '1', "Start PPP", "the Internet", TM_PPP };
    c->items[1] = (tmenu_item){ '2', "Who's online", "who is dialed in", TM_WHO };
    c->items[2] = (tmenu_item){ '3', "BBS directory", "3 boards to dial", TM_BBS };
    c->dir = &D; c->dir_source = "from the Telnet BBS Guide"; c->dir_note = "Dial 1-800-BBS-DIAL, then a board's name.";
    c->ppp_addr = "10.77.0.23"; c->ppp_server = "10.77.0.1"; c->ppp_mtu = 1500;
    c->tonight = tonight; c->who = who; c->lines = 2;
    c->items[3] = (tmenu_item){ '4', "Your account", "time, best", TM_OWN };
    c->draw = own;
}

static int drawn;                            /* times the opening screen or the menu was made */
static void count_draws(void *ctx, int screen, tscr *s) { (void)ctx; (void)screen; (void)s; drawn++; }

/* What one block of the line may cost: many keys at once are one screen, a
 * search goes on in parts, and the keys that need its results wait in order */
static void test_block_work(const tmenu_cfg *base)
{
    static tdir_t big;
    tmenu_cfg c = *base;
    int i, board = -1, sel;
    char line[96];

    c.extra = count_draws;
    vt_init(&V);
    tmenu_init(&M, &c, now); keys("y"); wait_ms(5); drain();
    drawn = 0;
    keys("+++++++++++++++++++++++++++++++++++++++++");
    CHECK_EQ_I(drawn, 1);
    drain();
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    sel = M.sel;
    tmenu_init(&M, &c, now); keys("y"); wait_ms(5); drain();
    for (i = 0; i < 41; i++) { keys("+"); drain(); }
    CHECK_EQ_I(M.sel, sel);

    /* 1,000 boards: more than a poll looks at */
    tdir_init(&big);
    for (i = 0; i < 1000; i++) {
        snprintf(line, sizeof line, "bbs b%03d 2270000%03d host%d.example %s %03d", i, i, i, i % 100 == 99 ? "Zebra" : "Board", i);
        tdir_bbs_line(&big, line, strlen(line));
    }
    tdir_sort(&big);
    CHECK_EQ_I(big.n, 1000);
    c = *base; c.dir = &big;
    vt_init(&V);
    tmenu_init(&M, &c, now); keys("y"); wait_ms(5); drain();
    keys("3"); wait_ms(240); drain();
    /* the search, Enter to end the typing, two down, and Enter to open it */
    keys("/zebra\r\x18\x18\r");
    CHECK(M.dirty_search && M.held_n == 3 && M.screen == 5);
    wait_ms(3); CHECK(M.dirty_search);
    wait_ms(20); drain();
    CHECK(!M.dirty_search && !M.held_n);
    CHECK(shows("ZEBRA 299"));
    /* more keys than can wait: all of them count, the search done at once */
    keys("x"); keys("\x1b"); wait_ms(330); drain();
    keys("/board\r");
    for (i = 0; i < TM_HELD + 3; i++) keys("+");
    CHECK(!M.dirty_search && !M.held_n);
    CHECK_EQ_I(M.dsel, TM_HELD + 3);
    /* the operator's prompt: Enter twice at once, the list and then its first */
    c.operator = 1;
    tmenu_init(&M, &c, now); keys("y"); wait_ms(5); drain();
    keys("zebra 7\r"); wait_ms(20); drain();
    CHECK(shows("ZEBRA 799"));
    (void)board;
}

int main(void)
{
    static const char *B[] = { "bbs alcatraz 2272522872 alcatrazbbs.ddns.net:9000 Alcatraz Prison BBS",
                               "bbs zruspa 2279787720 bbs.zruspas.org Zruspa's BBS",
                               "bbs floor13 2271384356 13th.hoyvision.com:6400 13th Floor BBS", NULL };
    static const char *I[] = { "board zruspa", "loc Madrid, Spain", "sw Synchronet", "nodes 4", "new NEW",
                               "upd 2020-04-18", "d A board in Spain.", NULL };
    tmenu_cfg c, base; int i, board = -1; size_t n;

    tdir_init(&D);
    for (i = 0; B[i]; i++) tdir_bbs_line(&D, B[i], strlen(B[i]));
    for (i = 0; I[i]; i++) tdir_info_line(&D, I[i], strlen(I[i]));
    tdir_sort(&D);
    setup(&c);
    base = c;

    /* the opening screen, whole, in colour */
    vt_init(&V);
    tmenu_init(&M, &c, now);
    n = drain();
    printf("    opening screen: %u octets\n", (unsigned)n);
    CHECK(n > 1000 && n < 12000);
    CHECK(!memcmp(sent, "\x1b[0m\x1b[2J", 8));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    CHECK(shows("CONNECT 50666") && shows("ANSI colour?") && shows("O  N  L  I  N  E"));
    CHECK_EQ_I(V.bad, 0);

    /* Y: the menu, whole */
    keys("y"); drain();
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    CHECK(shows("MAIN MENU") && shows("Tonight on the network") && shows("1 of 2"));
    /* an arrow (ANSI) moves the bar, as a few changes */
    sent_n = 0;
    keys("\x1b[B"); n = drain();
    CHECK(n > 0 && n < 400);
    CHECK_EQ_I(M.sel, 1);
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("\x1bOA"); drain();                         /* VT100 application mode */
    CHECK_EQ_I(M.sel, 0);
    keys("\x1b" "B"); drain();                       /* VT52 */
    CHECK_EQ_I(M.sel, 1);
    /* the bar wraps round to Goodbye */
    keys("\x1b[A\x1b[A"); drain();
    CHECK_EQ_I(M.sel, 4);

    /* 2: shown in "Your choice", then Who's online; any key back */
    keys("2"); drain();
    CHECK(shows("Your choice:") && M.screen == 1);
    wait_ms(230); drain();
    CHECK(shows("WHO'S ONLINE") && shows("(you)") && shows("of 2 lines busy"));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("x"); drain();
    CHECK(shows("MAIN MENU"));

    /* 3: the directory, searched, a board's page, connect */
    keys("3"); wait_ms(240); drain();
    CHECK(shows("BBS DIRECTORY") && shows("3 boards") && shows("227-252-2872") && shows("page 1 of 1"));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("z"); drain();                              /* a letter jumps */
    CHECK_EQ_I(M.dsel, 2);
    keys("/mad"); wait_ms(5); drain();
    CHECK(shows("Search: mad") && shows("1 found"));
    keys("\r"); drain();
    CHECK(!M.searching);
    keys("\r"); drain();
    CHECK(shows("ZRUSPA'S BBS") && shows("Madrid, Spain") && shows("Synchronet,  4 nodes") && shows("log in as NEW"));
    CHECK(shows("A board in Spain.") && shows("At the BBS: prompt") && shows("zruspa"));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("c"); 
    CHECK_EQ_I(tmenu_action(&M, &board), TM_ACT_NONE);     /* not before the screen is out */
    drain();
    CHECK(shows("Putting you through to Zruspa's BBS"));
    CHECK_EQ_I(tmenu_action(&M, &board), TM_ACT_DIAL);
    CHECK_EQ_I(board, 1);
    CHECK_EQ_I(tmenu_action(&M, &board), TM_ACT_NONE);     /* once */
    vt_play(&V, (const uint8_t *)"\x1b[2JWelcome to the board", 22);   /* the board's own screens */
    tmenu_back(&M, now); drain();
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    CHECK(shows("BBS DIRECTORY") && shows("1 found"));
    /* Esc: a lone ESC is the key once nothing follows it */
    keys("\x1b"); drain();
    CHECK(shows("1 found"));
    wait_ms(310); drain();
    CHECK(shows("3 boards"));                        /* the search cleared */
    keys("\x1b"); wait_ms(310); drain();
    CHECK(shows("MAIN MENU"));
    CHECK(!line_has("ddns") && !line_has("zruspas.org") && !line_has(":9000"));

    /* 4: an owner's screen whose data comes later */
    ready = 0;
    keys("4"); wait_ms(240); drain();
    CHECK(shows("One moment..."));
    wait_ms(150); drain();
    CHECK(shows("One moment..."));
    ready = 1;
    wait_ms(150); drain();
    CHECK(shows("YOUR ACCOUNT") && !shows("One moment"));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("x"); drain();
    CHECK(shows("MAIN MENU"));

    /* The largest screen the line takes in one piece: an owner's screen
     * with a colour change in every cell, made while part of the screens
     * before it is still waiting. It goes out after them, exactly as
     * tscr_diff makes it. */
    {
        static char want[TM_OUT * 2];
        static tscr before;
        size_t wn, from;
        keys("\x1b[B");
        CHECK(M.out_n > 40 && M.out_n <= TM_OUT / 4);
        sent_n = 0;
        CHECK_EQ_I(take(10), 10);
        busy = 1;
        keys("4");
        before = M.sent;
        from = M.out_n;
        wait_ms(240);
        CHECK(shows("MAIN MENU"));              /* not on the screen yet */
        wn = tscr_diff(&before, &M.cur, 1, want, sizeof want);
        printf("    a colour change in every cell: %u octets\n", (unsigned)wn);
        CHECK(wn > 12000 && wn < sizeof want);
        CHECK_EQ_I(M.out_n, from + wn);
        sent_n = 0; drain();
        CHECK_EQ_I(sent_n, from + wn);
        CHECK(sent_n == from + wn && memcmp(sent + from, want, wn) == 0);
        CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
        CHECK_EQ_I(V.bad, 0);
        busy = 0;
        keys("x"); drain();
        CHECK(shows("MAIN MENU"));
        CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    }
    /* and no second buffer of the ring's size: the line's own storage is
     * the two screens and the ring */
    CHECK(sizeof M < 2 * sizeof(tscr) + TM_OUT + 8192);

    /* 1: the handoff, then PPP */
    keys("1"); wait_ms(230);
    drain();
    CHECK(shows("Starting PPP") && shows("10.77.0.23"));
    CHECK_EQ_I(tmenu_action(&M, NULL), TM_ACT_PPP);
    CHECK_EQ_I(tmenu_action(&M, NULL), TM_ACT_NONE);

    /* a slow line: keys pile up, the screens do not; in the end the caller
     * sees the last one exactly */
    vt_init(&V); sent_n = 0;
    tmenu_init(&M, &c, now); keys("Y");
    for (i = 0; i < 60; i++) { keys(i % 2 ? "\x1b[A" : "\x1b[B\x1b[B"); CHECK(M.out_n <= TM_OUT); }
    drain();
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    printf("    60 key presses on a line that took nothing meanwhile: %u octets in all\n", (unsigned)sent_n);
    /* the clock in the bars, once a minute */
    wait_ms(60000); n = drain();
    CHECK(n > 0 && n < 200);
    CHECK(shows("1:01") == 0 && shows("0:01"));
    /* G: goodbye, then hang up */
    keys("g"); drain();
    CHECK(shows("NO CARRIER"));
    CHECK_EQ_I(tmenu_action(&M, NULL), TM_ACT_HANGUP);

    /* without colour: no escape at all, ever */
    sent_n = 0;
    tmenu_init(&M, &c, now); drain();
    sent_n = 0;
    keys("n"); drain(); keys("3"); wait_ms(240); drain(); keys("+"); drain(); keys("\r"); drain();
    CHECK(sent_n > 0 && !memchr(sent, 0x1b, sent_n));
    CHECK(line_has("MAIN MENU") && line_has("BBS DIRECTORY") && line_has("+- move"));
    for (n = 0; n < sent_n; n++) if (sent[n] >= 0x80 || (sent[n] < 32 && sent[n] != '\r' && sent[n] != '\n')) break;
    CHECK_EQ_I(n, sent_n);                           /* plain ASCII only */
    /* 1-800-BBS-DIAL: the operator. The directory straight after the
     * opening screen, a BBS: line that narrows it as one types */
    c.operator = 1;
    vt_init(&V); sent_n = 0;
    tmenu_init(&M, &c, now); drain();
    CHECK(shows("ANSI colour?"));
    keys("y"); wait_ms(5); drain();
    CHECK(shows("BBS DIRECTORY") && shows("3 boards") && shows("BBS: ") && !shows("MAIN MENU"));
    CHECK(shows("type a board's name or number") && shows("Esc hang up"));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("zru"); wait_ms(5); drain();
    CHECK(shows("BBS: zru") && shows("1 found") && shows("Zruspa's BBS") && !shows("Alcatraz"));
    CHECK_EQ_I(vt_diff(&V, &M.cur), 0);
    keys("\x7f\x7f\x7f"); wait_ms(5); drain();
    CHECK(shows("3 boards"));
    /* a name typed whole: through at once, not to its page */
    keys("Floor13\r"); drain();
    CHECK(shows("Putting you through to 13th Floor BBS"));
    CHECK_EQ_I(tmenu_action(&M, &board), TM_ACT_DIAL);
    CHECK_EQ_I(strcmp(tdir_get(&D, board, TD_LOGIN), "floor13"), 0);
    tmenu_back(&M, now); wait_ms(5); drain();
    CHECK(shows("BBS DIRECTORY") && shows("3 boards") && shows("BBS: "));
    /* a number, with the 1 and dashes */
    keys("1-227-978-7720\r"); drain();
    CHECK(shows("Putting you through to Zruspa's BBS"));
    CHECK_EQ_I(tmenu_action(&M, &board), TM_ACT_DIAL);
    CHECK_EQ_I(strcmp(tdir_get(&D, board, TD_LOGIN), "zruspa"), 0);
    tmenu_back(&M, now); wait_ms(5); drain();
    /* part of a name: Enter opens the board under the bar */
    keys("alca"); wait_ms(5); drain(); keys("\r"); drain();
    CHECK(shows("ALCATRAZ PRISON BBS") && shows("connect to it now"));
    keys("\x1b"); wait_ms(310); drain();
    CHECK(shows("BBS DIRECTORY") && shows("1 found"));
    /* Esc clears the line, Esc on an empty one says goodbye */
    keys("\x1b"); wait_ms(310); drain();
    CHECK(shows("3 boards"));
    keys("\x1b"); wait_ms(310); drain();
    CHECK(shows("NO CARRIER"));
    CHECK_EQ_I(tmenu_action(&M, NULL), TM_ACT_HANGUP);
    /* no match: nothing happens on Enter */
    tmenu_init(&M, &c, now); keys("y"); wait_ms(5); drain();
    keys("nosuchboard"); wait_ms(5); drain(); keys("\r"); drain();
    CHECK(shows("No board matches that") && M.screen == 5);
    CHECK_EQ_I(tmenu_action(&M, NULL), TM_ACT_NONE);
    /* without colour: the typing is echoed, the list follows on Enter */
    sent_n = 0;
    tmenu_init(&M, &c, now); drain();
    sent_n = 0;
    keys("n"); drain();
    CHECK(line_has("BBS DIRECTORY") && line_has("\r\nBBS: ") && line_has("Zruspa's BBS"));
    {   /* one screen, not an empty one and then the list */
        size_t i, screens = 0;
        for (i = 0; i + 13 <= sent_n; i++) if (!memcmp(sent + i, "BBS DIRECTORY", 13)) screens++;
        CHECK_EQ_I((long)screens, 1);
    }
    sent_n = 0;
    keys("zru"); drain();
    CHECK_EQ_I((long)sent_n, 3);                      /* only the echo */
    keys("\r"); wait_ms(5); drain();
    CHECK(line_has("1 found") && line_has("BBS: zru"));
    keys("spa\r"); drain();
    CHECK(line_has("Putting you through to Zruspa's BBS"));
    CHECK(!memchr(sent, 0x1b, sent_n));
    CHECK_EQ_I(tmenu_action(&M, &board), TM_ACT_DIAL);
    /* Keys typed while the line takes nothing are echoed until the ring is
     * full; once most of that has gone the echo wraps round the ring's
     * end, and the screen made then goes out after it, in order. */
    {
        static char want[TM_OUT + 64];
        size_t wn, k = 0;
        tmenu_init(&M, &c, now); drain();
        keys("n"); drain();
        for (i = 0; i < 5000; i++) keys("a\x7f");
        CHECK_EQ_I(M.out_n, TM_OUT);            /* the rest of the echo is lost */
        sent_n = 0;
        CHECK_EQ_I(take(TM_OUT - 1000), TM_OUT - 1000);
        for (i = 0; i < 5; i++) keys("a\x7f");
        keys("zru");
        CHECK(M.out_head + M.out_n > TM_OUT);   /* round the end */
        keys("\r"); wait_ms(5);
        sent_n = 0; drain();
        for (i = 0; i < 250 + 5; i++) { memcpy(want + k, "a\b \b", 4); k += 4; }
        memcpy(want + k, "zru", 3); k += 3;
        wn = tscr_ansi(&M.cur, 0, want + k, sizeof want - k);
        k += wn;
        memcpy(want + k, "BBS: zru", 8); k += 8;
        CHECK(wn > 200 && k < sizeof want);
        CHECK_EQ_I(sent_n, k);
        CHECK(sent_n == k && memcmp(sent, want, k) == 0);
    }
    /* the lookup itself */
    CHECK_EQ_I(tdir_find(&D, "  ZRUSPA "), tdir_find(&D, "zruspa"));
    CHECK(tdir_find(&D, "zruspa") >= 0 && tdir_find(&D, "(227) 978.7720") == tdir_find(&D, "zruspa"));
    CHECK_EQ_I(tdir_find(&D, "227978772"), -1);
    CHECK_EQ_I(tdir_find(&D, "zrusp"), -1);
    CHECK_EQ_I(tdir_find(&D, ""), -1);
    test_block_work(&base);
    T_REPORT("tmenu");
}
