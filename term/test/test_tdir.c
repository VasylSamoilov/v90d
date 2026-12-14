/* tdir.h: the directory filled from the BBS list and the details, searched
 * a slice at a time, a view per caller. */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "tdir.h"

static tdir_t D;

static void bbs(const char *s) { tdir_bbs_line(&D, s, strlen(s)); }
static void info(const char *s) { tdir_info_line(&D, s, strlen(s)); }

/* ---- the sort a slice at a time against the sort all at once ---------- */

static tdir_t S;
static uint16_t want[TDIR_MAX];

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* the boards by name as tdir_sort did it in one go (Shell's method,
 * Ciura's gaps): the order the slices have to end in, ties included */
static void old_sort(const tdir_t *d, uint16_t *o)
{
    static const int gaps[] = { 701, 301, 132, 57, 23, 10, 4, 1 };
    size_t g;
    int i, j;
    for (i = 0; i < d->n; i++) o[i] = (uint16_t)i;
    for (g = 0; g < sizeof gaps / sizeof gaps[0]; g++) {
        int gap = gaps[g];
        for (i = gap; i < d->n; i++) {
            uint16_t t = o[i];
            for (j = i; j >= gap; j -= gap) {
                const char *x = tdir_get(d, o[j - gap], TD_NAME), *y = tdir_get(d, t, TD_NAME);
                for (; *x && low(*x) == low(*y); x++, y++) ;
                if (low((unsigned char)*x) - low((unsigned char)*y) <= 0) break;
                o[j] = o[j - gap];
            }
            o[j] = t;
        }
    }
}

/* sorts S with slices of `budget` comparisons; 1 when it ends in the old
 * order, no slice goes over its budget and the whole costs what one go does */
static int sliced_matches(int budget, uint32_t whole)
{
    int calls = 0, ok = 1, done;
    uint32_t before;
    do {
        before = S.compares;
        done = tdir_sort_step(&S, budget);
        if (S.compares - before > (uint32_t)budget) ok = 0;
        if (!done && S.sorted) ok = 0;                 /* sorted only once it is */
        calls++;
    } while (!done && calls < 10000000);
    if (!S.sorted || memcmp(S.order, want, (size_t)S.n * sizeof want[0]) != 0) ok = 0;
    if (whole && S.compares != whole) ok = 0;
    return ok;
}

static void bbs_late(void)
{
    const char *l = "bbs late 2270000001 h.example !Late Board";   /* '!': before any name */
    tdir_bbs_line(&S, l, strlen(l));
}

static void load_list(FILE *f)
{
    char line[512];
    rewind(f);
    tdir_init(&S);
    while (fgets(line, sizeof line, f)) tdir_bbs_line(&S, line, strlen(line));
}

static void test_sort_slices(void)
{
    static const int budgets[] = { 1, 3, 64, 1000 };
    FILE *f = fopen("../lists/bbs.txt", "r");
    uint32_t seed = 12345, whole;
    size_t b;
    int round;

    if (!f) printf("  (no ../lists/bbs.txt: the shipped list is not sorted here)\n");
    else {
        load_list(f);
        CHECK(S.n > 1000);
        old_sort(&S, want);
        tdir_sort(&S);
        whole = S.compares;
        CHECK(S.sorted && memcmp(S.order, want, (size_t)S.n * sizeof want[0]) == 0);
        printf("  the shipped list: %d boards, %lu comparisons\n", S.n, (unsigned long)whole);
        for (b = 0; b < sizeof budgets / sizeof budgets[0]; b++) {
            load_list(f);
            CHECK(sliced_matches(budgets[b], whole));
        }
        /* a board more in the middle of a sort starts it over */
        load_list(f);
        CHECK(!tdir_sort_step(&S, 500));
        bbs_late();
        CHECK(!S.sorted);
        old_sort(&S, want);
        CHECK(sliced_matches(700, 0));
        CHECK(S.order[0] == S.n - 1);
        fclose(f);
    }

    /* random names from a few letters in both cases: many ties and
     * prefixes, where the order is only what the old sort made it */
    for (round = 0; round < 40; round++) {
        int n = round < 4 ? round : (int)(seed % TDIR_MAX), i;
        tdir_init(&S);
        for (i = 0; i < n; i++) {
            char line[96], name[12];
            int k, len;
            seed = seed * 1103515245u + 12345u;
            len = 1 + (int)(seed >> 16) % 5;
            for (k = 0; k < len; k++) {
                seed = seed * 1103515245u + 12345u;
                name[k] = "abcABC 1"[(seed >> 16) % 8];
            }
            name[k] = '\0';
            if (name[0] == ' ') name[0] = 'x';
            snprintf(line, sizeof line, "bbs b%d 227%07d h.example %s", i, i, name);
            tdir_bbs_line(&S, line, strlen(line));
        }
        CHECK_EQ_I(S.n, n);
        old_sort(&S, want);
        CHECK(sliced_matches(round % 2 ? 1 : 37, 0));
        seed = seed * 1103515245u + 12345u;
    }
}

/* ---- the limits: TDIR_MAX boards, a full pool, a login twice, a
 * description moved to the end of the pool ------------------------------ */

static tdir_t L;
static int fill_no;

static void lbbs(const char *s) { tdir_bbs_line(&L, s, strlen(s)); }
static void linfo(const char *s) { tdir_info_line(&L, s, strlen(s)); }
static unsigned left(void) { return (unsigned)(TDIR_POOL - L.used); }

/* boards with long names until exactly `room` octets of the pool are left */
static void fill_to(unsigned room)
{
    static char line[1200], name[1000];
    int nl;
    do {
        char login[16];
        int ln = snprintf(login, sizeof login, "f%d", fill_no);
        nl = left() - room > 900 ? 400 : (int)(left() - room) - (ln + 1) - 11 - 1;
        memset(name, 'x', (size_t)nl);
        name[nl] = '\0';
        snprintf(line, sizeof line, "bbs %s 227%07d h.example %s", login, fill_no++, name);
        lbbs(line);
    } while (nl == 400);
}

/* every board has its login, number and name, and is found by its login */
static int boards_whole(void)
{
    int i;
    for (i = 0; i < L.n; i++)
        if (!*tdir_get(&L, i, TD_LOGIN) || strlen(tdir_get(&L, i, TD_NUMBER)) != 10 || !*tdir_get(&L, i, TD_NAME) ||
            tdir_find(&L, tdir_get(&L, i, TD_LOGIN)) != i)
            return 0;
    return 1;
}

/* the description of board i ends at the end of the pool */
static int desc_last(int i)
{
    uint32_t at = L.b[i].f[TD_DESC];
    return at && at + strlen(L.pool + at) + 1 == L.used;
}

static void test_limits(void)
{
    static tdir_view v;
    char line[96];
    int i, kept;
    uint32_t used;

    /* TDIR_MAX boards and not one more; each found by its login and number */
    tdir_init(&L);
    for (i = 0; i < TDIR_MAX + 3; i++) {
        snprintf(line, sizeof line, "bbs b%d 227%07d h.example Board %d", i, i, i);
        lbbs(line);
    }
    CHECK_EQ_I(L.n, TDIR_MAX);
    CHECK(boards_whole());
    snprintf(line, sizeof line, "b%d", TDIR_MAX - 1);
    CHECK_EQ_I(tdir_find(&L, line), TDIR_MAX - 1);
    snprintf(line, sizeof line, "b%d", TDIR_MAX);
    CHECK_EQ_I(tdir_find(&L, line), -1);
    snprintf(line, sizeof line, "1 (227) %03d-%04d", (TDIR_MAX - 1) / 10000, (TDIR_MAX - 1) % 10000);
    CHECK_EQ_I(tdir_find(&L, line), TDIR_MAX - 1);
    used = L.used;
    lbbs("bbs extra 2279999999 h.example Too Many");
    CHECK(L.n == TDIR_MAX && L.used == used && tdir_find(&L, "extra") < 0);
    linfo("v90d-bbsinfo 1");
    snprintf(line, sizeof line, "board b%d", TDIR_MAX - 1);
    linfo(line);
    linfo("loc The last one");
    linfo("board extra");                                    /* left out of the list: no details either */
    linfo("loc Nowhere");
    CHECK(L.with_info == 1 && !strcmp(tdir_get(&L, TDIR_MAX - 1, TD_LOC), "The last one"));
    tdir_sort(&L);
    tdir_search(&v, "");
    CHECK(tdir_step(&L, &v, TDIR_MAX) && v.nres == TDIR_MAX);
    snprintf(line, sizeof line, "board %d", TDIR_MAX - 1);
    tdir_search(&v, line);
    tdir_step(&L, &v, TDIR_MAX);
    CHECK(v.nres == 1 && v.res[0] == TDIR_MAX - 1);

    /* a login twice: the first board stays, the second takes no room */
    tdir_init(&L);
    lbbs("bbs same 2270000001 h.example First");
    used = L.used;
    lbbs("bbs same 2270000002 other.example Second");
    lbbs("bbs same 2270000001 h.example First");
    CHECK(L.n == 1 && L.used == used && !strcmp(tdir_get(&L, 0, TD_NAME), "First"));
    CHECK_EQ_I(tdir_find(&L, "227 000 0002"), -1);
    lbbs("bbs samex 2270000002 h.example Other");           /* begins with the login: another one */
    CHECK(L.n == 2 && tdir_find(&L, "Same") == 0 && tdir_find(&L, "SAMEX") == 1);
    linfo("board same");
    linfo("loc A");
    linfo("board same");                                     /* its details twice: the later stay */
    linfo("loc B");
    CHECK(!strcmp(tdir_get(&L, 0, TD_LOC), "B") && !strcmp(tdir_get(&L, 1, TD_LOC), ""));

    /* a full pool: what does not fit is left out */
    tdir_init(&L);
    fill_to(15);
    CHECK_EQ_I(left(), 15);
    kept = L.n;
    CHECK(kept > 700 && boards_whole());
    /* a board left out takes no room, and is never kept in part: here the
     * login and the number would fit but the name would not, then the login
     * and the name but not the number */
    lbbs("bbs big 2271111111 h.example A name longer than what is left");
    CHECK(L.n == kept && left() == 15 && tdir_find(&L, "big") < 0 && tdir_find(&L, "2271111111") < 0);
    lbbs("bbs nonum 2272222222 h.example Bob");
    CHECK(L.n == kept && left() == 15 && tdir_find(&L, "nonum") < 0);
    lbbs("bbs a 2274444444 h.example N");                    /* 2 + 11 + 2: just fits */
    CHECK(L.n == kept + 1 && left() == 0 && tdir_find(&L, "a") == kept);
    lbbs("bbs b 2275555555 h.example M");
    CHECK(L.n == kept + 1 && left() == 0 && boards_whole());
    linfo("board a");
    linfo("loc Here");                                       /* no room: the field stays empty */
    linfo("d Words.");
    CHECK(!strcmp(tdir_get(&L, kept, TD_LOC), "") && !strcmp(tdir_get(&L, kept, TD_DESC), ""));
    tdir_search(&v, "here");
    tdir_step(&L, &v, TDIR_MAX);
    CHECK_EQ_I(v.nres, 0);

    /* a description goes on where it is while it is the last thing in the
     * pool, and is moved to the end first when it is not */
    tdir_init(&L);
    fill_no = 0;
    lbbs("bbs one 2270000001 h.example One");
    lbbs("bbs two 2270000002 h.example Two");
    linfo("board one");
    linfo("d First of one.");
    used = L.used;
    linfo("d Second.");
    CHECK(desc_last(0) && L.used == used + 8);               /* joined in place: only the new words */
    linfo("board two");
    linfo("d First of two.");
    CHECK(!desc_last(0) && desc_last(1));
    linfo("board one");
    linfo("d Third.");                                       /* moved, then joined */
    CHECK(desc_last(0) && !strcmp(tdir_get(&L, 0, TD_DESC), "First of one. Second. Third."));
    CHECK(!strcmp(tdir_get(&L, 1, TD_DESC), "First of two."));
    linfo("d");                                              /* the end of a paragraph */
    linfo("board two");
    linfo("d");                                              /* moved for the break alone */
    CHECK(desc_last(1) && !strcmp(tdir_get(&L, 1, TD_DESC), "First of two.\n"));
    linfo("d Then two.");
    linfo("board one");
    linfo("d Fourth.");
    CHECK(!strcmp(tdir_get(&L, 0, TD_DESC), "First of one. Second. Third.\n\nFourth."));
    CHECK(!strcmp(tdir_get(&L, 1, TD_DESC), "First of two.\n\nThen two."));
    linfo("loc Somewhere");                                  /* another field after it: moved again next time */
    linfo("d Fifth.");
    CHECK(desc_last(0) && !strcmp(tdir_get(&L, 0, TD_DESC), "First of one. Second. Third.\n\nFourth. Fifth."));
    /* no room to move it: the line is left out and the description stays */
    fill_to(20);
    CHECK_EQ_I(left(), 20);
    linfo("board two");
    used = L.used;
    linfo("d More of two.");
    linfo("d");
    CHECK(L.used == used && !strcmp(tdir_get(&L, 1, TD_DESC), "First of two.\n\nThen two."));
    /* room for the words but not for the joint and the end: left out too */
    fill_to(2);
    linfo("board f0");
    linfo("d A");                                            /* a new one: two octets */
    CHECK(left() == 0 && !strcmp(tdir_get(&L, tdir_find(&L, "f0"), TD_DESC), "A"));
    linfo("d B");
    linfo("d");
    CHECK(left() == 0 && !strcmp(tdir_get(&L, tdir_find(&L, "f0"), TD_DESC), "A"));
}

int main(void)
{
    static tdir_view v, w;
    int steps;
    tdir_init(&D);
    bbs("v90d-bbs 2");
    bbs("bbs alcatraz 2272522872 alcatrazbbs.ddns.net:9000 Alcatraz Prison BBS\r");
    bbs("bbs zruspa 2279787720 bbs.zruspas.org Zruspa's BBS");
    bbs("bbs 13thfloor 2271384356 13th.hoyvision.com:6400 13th Floor BBS");
    bbs("bbs alcatraz 2272522872 dup.example Again");          /* a login twice: the first stays */
    bbs("bbs bad 123 x.example Short number");
    bbs("bbs nohost 2270000000");
    CHECK_EQ_I(D.n, 3);
    info("v90d-bbsinfo 1");
    info("board zruspa");
    info("loc Madrid, Spain");
    info("future 1");
    info("d Spanish board.");
    info("sw Synchronet");                                     /* after a d line: the description moves */
    info("d Second line.");
    info("d");
    info("d A paragraph of its own.");
    info("board unknown");
    info("loc Nowhere");
    info("board alcatraz");
    info("sw BBS Express Pro");
    CHECK_EQ_I(D.with_info, 2);
    CHECK(!strcmp(tdir_get(&D, 1, TD_LOC), "Madrid, Spain"));
    CHECK(!strcmp(tdir_get(&D, 1, TD_SW), "Synchronet"));
    CHECK(!strcmp(tdir_get(&D, 1, TD_DESC) + 27, "\n\nA paragraph of its own."));
    CHECK(!strncmp(tdir_get(&D, 1, TD_DESC), "Spanish board. Second line.", 27));   /* one paragraph, as wrapped for the list */
    CHECK(!strcmp(tdir_get(&D, 0, TD_NAME), "Alcatraz Prison BBS") && !strcmp(tdir_get(&D, 0, TD_NUMBER), "2272522872"));
    CHECK(!strcmp(tdir_get(&D, 2, TD_LOC), "") && !strcmp(tdir_get(&D, 9, TD_NAME), ""));

    /* every board, then a search, a slice at a time; two views apart */
    tdir_search(&v, "");
    CHECK(tdir_step(&D, &v, 100) && v.nres == 3);
    CHECK(v.res[0] == 0 && v.res[1] == 1 && v.res[2] == 2);      /* the list's order until sorted */
    tdir_sort(&D);
    tdir_search(&v, "");
    tdir_step(&D, &v, 100);
    CHECK(v.res[0] == 2 && v.res[1] == 0 && v.res[2] == 1);      /* 13th, Alcatraz, Zruspa's */
    tdir_search(&w, "MADRID");
    for (steps = 0; !tdir_step(&D, &w, 1); steps++) ;
    CHECK_EQ_I(steps, 2);
    CHECK(w.nres == 1 && w.res[0] == 1 && v.nres == 3);
    tdir_search(&w, "express");                                /* software */
    tdir_step(&D, &w, 99); CHECK(w.nres == 1 && w.res[0] == 0);
    tdir_search(&w, "second line");                            /* descriptions */
    tdir_step(&D, &w, 99); CHECK(w.nres == 1 && w.res[0] == 1);
    tdir_search(&w, "ddns");                                   /* hosts are not searched: not kept */
    tdir_step(&D, &w, 99); CHECK_EQ_I(w.nres, 0);
    CHECK_EQ_I(tdir_letter(&D, &v, 'z'), 2);
    CHECK_EQ_I(tdir_letter(&D, &v, '#'), 0);
    CHECK_EQ_I(tdir_letter(&D, &v, 'q'), -1);
    CHECK(tdir_file_as("13th") == '#' && tdir_file_as("abc") == 'A');
    test_limits();
    test_sort_slices();
    T_REPORT("tdir");
}
