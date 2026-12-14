/* Tests for the opening screen's art (term/tart.c). The planet used to be
 * drawn in double-precision libm, which on the box's FPU-less ARM926 took an
 * estimated 10-25 ms in one block of the call loop. It is now drawn from a
 * precomputed table; these tests hold it to the old drawing pixel for pixel,
 * wherever on the screen it lands, using a copy of the old code below. */
#include <math.h>
#include <string.h>
#include "test.h"
#include "tscr.h"
#include "tart.h"

/* --- the drawing as it was (v0.18.18), kept here as the reference --- */
static int ref_rnd(double v) { return (int)floor(v + 0.5); }

static void ref_ring(tscr *s, int cx, int cy, int r, int front)
{
    int k;
    for (k = 0; k < 240; k++) {
        double t = k * 1.5 * 3.14159265358979 / 180.0;
        int x = ref_rnd(cx + cos(t) * (r + 6)), y = ref_rnd(cy + sin(t) * 3.2 - cos(t) * 1.4);
        if ((sin(t) > 0) != front) continue;
        tscr_dot(s, x, y, cos(t) < -0.3 ? TS_YL : sin(t) > 0.7 ? TS_Y : TS_YL);
    }
}

static void ref_planet(tscr *s, int cx, int cy, int r)
{
    int x, y;
    ref_ring(s, cx, cy, r, 0);
    for (y = cy - r; y <= cy + r; y++)
        for (x = cx - r; x <= cx + r; x++) {
            double dx = x - cx, dy = y - cy, d = sqrt(dx * dx + dy * dy);
            double lx = x - (cx - r * 0.45), ly = y - (cy - r * 0.45), l = sqrt(lx * lx + ly * ly) / (r * 1.6);
            int col, land;
            if (d > r + 0.3) continue;
            col = l < 0.25 ? TS_WH : l < 0.45 ? TS_LC : l < 0.75 ? TS_C : TS_B;
            land = ((x * 7 + y * 13) % 11 < 3) && dx > -r * 0.6 && fabs(dy - dx * 0.4) < r * 0.55 && d < r - 1;
            if (land) col = l < 0.5 ? TS_LG : TS_G;
            tscr_dot(s, x, y, col);
        }
    ref_ring(s, cx, cy, r, 1);
}

static tscr a, b;

static int same_planet(int cx, int cy, int r)
{
    tscr_clear(&a); tscr_clear(&b);
    tscr_box(&a, 2, 3, 30, 12, TS_LB, 1, "under", TS_WH);    /* something under it, */
    tscr_box(&b, 2, 3, 30, 12, TS_LB, 1, "under", TS_WH);    /* left alone where no dot falls */
    ref_planet(&a, cx, cy, r);
    tart_planet(&b, cx, cy, r);
    return memcmp(a.px, b.px, sizeof a.px) == 0 && memcmp(a.c, b.c, sizeof a.c) == 0;
}

int main(void)
{
    int cx, cy, r, bad = 0;
    CHECK(same_planet(15, 15, 8));                        /* the opening screen's own */
    for (cy = -20; cy <= 70; cy++)                        /* anywhere, half off the screen too */
        for (cx = -20; cx <= 100; cx++)
            bad += !same_planet(cx, cy, 8);
    CHECK_EQ_I(bad, 0);
    for (bad = 0, r = 1; r <= 20; r++)                    /* other sizes still draw as before */
        bad += !same_planet(30, 20, r);
    CHECK_EQ_I(bad, 0);
    /* the opening screen's planet sets the pixels it always did: a count to
     * catch a table that draws nothing (the comparison above alone would
     * pass if both drew nothing) */
    tscr_clear(&b); tart_planet(&b, 15, 15, 8);
    for (cx = 0, cy = 0; cx < (int)sizeof b.px; cx++) cy += b.px[cx] != TSCR_NONE;
    CHECK(cy > 200);
    T_REPORT("tart");
}
