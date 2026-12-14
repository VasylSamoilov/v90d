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
    test_sort_slices();
    T_REPORT("tdir");
}
