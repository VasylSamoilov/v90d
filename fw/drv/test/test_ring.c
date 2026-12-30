/* slicring.c against the simulated part: what is written, in which states it
 * rings, and that every end leaves the line in service. */
#include <stdio.h>
#include <string.h>
#include "chipsim.h"
#include "../slicring.h"
#include "test.h"

static chipsim C; static ps_bus B;
static int stuck;               /* the part does not take LINEFEED = 4 */
static int rings;               /* LINEFEED = 4 written */
static void wrote(chipsim *c, uint8_t reg, uint8_t v)
{
    if (reg != PS_LINEFEED) return;
    rings += v == 4;
    if (v == 4 && stuck) c->reg[30] = 1;
}
/* An event sets its bit in registers 18 to 21 only while registers 22 to 25
 * enable it, and reading the register clears it. */
static void event(int irq, uint8_t bits) { C.reg[irq] |= bits & C.reg[irq + 4]; }
static void was_read(chipsim *c, uint8_t reg) { if (reg >= 18 && reg <= 21) c->reg[reg] = 0; }
static void fresh(void)
{
    memset(&C, 0, sizeof C); chipsim_init(&C); chipsim_bus(&C, &B);
    C.reg[0] = 0xC3; C.reg[30] = 1; C.reg[80] = 0x3E; C.reg[34] = 0; C.ram[1547] = 0x00500000; stuck = 0; rings = 0;
    C.on_write = wrote; C.on_read = was_read;
    CHECK_EQ_I(ps_user_mode(&B, 1), 0);
}

/* The end of a burst as measured on an Si32260 (LINEFEED: the state in effect
 * in bits 4 to 6, the one ordered in bits 0 to 2). The mark in RDC_SUM comes
 * 80 ms into a burst. Ordered back to service the part still rings for end_ms,
 * then clears the mark. Ordered to on-hook audio before that it goes there at
 * once, and the mark stays. */
typedef struct { chipsim c; ps_bus b; slic_feed f; uint32_t burst, off; int is, ends, end_ms, starts, looks; } line_t;  /* is: the state in effect */
static uint32_t now;
static line_t L[2];
#define MARK 0x00400000u
static void real_wrote(chipsim *c, uint8_t reg, uint8_t v)
{
    line_t *l = c->user_ctx;
    if (reg == 10 && (((unsigned)(c->reg[5] & 0xE0) << 3) | v) == 1499) l->looks++;
    if (reg != PS_LINEFEED) return;
    if (v == 1 && l->is == 4) { if (!l->ends) l->off = now; l->ends = 1; }
    else { if (v == 4) l->burst = now; l->ends = 0; l->is = v; }
    c->reg[30] = (uint8_t)(l->is << 4 | v);
}
static void part_starts(line_t *l)
{
    chipsim_init(&l->c); chipsim_bus(&l->c, &l->b); l->c.user_ctx = l; l->c.on_write = real_wrote; l->c.on_read = was_read;
    l->c.reg[0] = 0xC3; l->c.reg[30] = 0x11; l->c.reg[80] = 0x3E; l->c.ram[1547] = 0x00500000; l->is = 1; l->ends = 0; l->starts++;
    CHECK_EQ_I(ps_user_mode(&l->b, 1), 0);
}
static void part_runs(line_t *l)
{
    if (l->c.reg[30] == 0x44 && now - l->burst >= 80) l->c.ram[1499] |= MARK;
    if (l->ends && l->end_ms >= 0 && now - l->off >= (uint32_t)l->end_ms) { l->ends = 0; l->is = 1; l->c.reg[30] = 0x11; l->c.ram[1499] &= ~MARK; }
}
static int marked(const line_t *l) { return (l->c.ram[1499] & MARK) != 0; }

/* what a port's thread does with the line, every 10 ms */
static int told[4];
static int step(line_t *l, int audio)
{
    int r;
    now += 10; part_runs(l);
    r = slic_feed_poll(&l->b, &l->f, now, audio);
    told[r]++;
    if (audio && l->c.reg[30] == 0x11 && slic_feed_audio(&l->f)) CHECK_EQ_I(slic_line_state(&l->b, 1), 0);
    if (!audio && l->c.reg[30] == 0x22) CHECK_EQ_I(slic_line_state(&l->b, 0), 0);
    return r;
}
static void steps(line_t *l, int ms, int audio) { for (; ms > 0; ms -= 10) step(l, audio); }
static void burst(line_t *l, int ms)
{
    CHECK_EQ_I(slic_ring_setup(&l->b, SLIC_FAM_3226X, 66), 0); CHECK_EQ_I(slic_ring(&l->b, 1), 0);
    for (; ms > 0; ms -= 10) { now += 10; part_runs(l); }
    CHECK_EQ_I(marked(l), 1);
    CHECK_EQ_I(slic_ring(&l->b, 0), 0); slic_feed_over(&l->f, now);
}
static void lines(int end_ms)
{
    int i;
    memset(L, 0, sizeof L); memset(told, 0, sizeof told);
    for (i = 0; i < 2; i++) { L[i].end_ms = end_ms; part_starts(&L[i]); L[i].starts = 0; }
}

static void test_burst_end(void)
{
    line_t *l = &L[0]; int ms;
    /* the model: without a wait the mark stays, back in service too */
    now = 1000; lines(60);
    burst(l, 1000); CHECK_EQ_I(slic_line_state(&l->b, 1), 0); CHECK_EQ_I(l->c.reg[30], 0x22);
    for (ms = 0; ms < 2000; ms += 10) { now += 10; part_runs(l); }
    CHECK_EQ_I(marked(l), 1); CHECK_EQ_I(slic_line_state(&l->b, 0), 0); now += 1000; part_runs(l); CHECK_EQ_I(marked(l), 1);
    /* and with none ordered it goes within 60 ms */
    lines(60); burst(l, 1000); CHECK_EQ_I(l->c.reg[30], 0x41); now += 60; part_runs(l); CHECK_EQ_I(l->c.reg[30], 0x11); CHECK_EQ_I(marked(l), 0);
    /* with the wait: on-hook audio 60 ms after the burst, the mark gone, also as the clock wraps */
    for (ms = 0; ms < 2; ms++) {
        now = ms ? 0u - 1030u : 1000; lines(60); burst(l, 1000);
        steps(l, 50, 1); CHECK_EQ_I(l->c.reg[30], 0x41); CHECK_EQ_I(slic_feed_audio(&l->f), 0);
        steps(l, 10, 1); CHECK_EQ_I(l->c.reg[30], 0x22); CHECK_EQ_I(marked(l), 0);
        steps(l, 1300, 1); steps(l, 5000, 0); CHECK_EQ_I(l->c.reg[30], 0x11);
        burst(l, 1000); steps(l, 10000, 0);
        CHECK_EQ_I(told[1] + told[2] + told[3], 0); CHECK_EQ_I(l->f.bad, 0);
    }
    /* a slow end, under the limit and over it: then no on-hook audio in this pause, and in the next one again */
    now = 1000; lines(290); burst(l, 1000); steps(l, 290, 1); CHECK_EQ_I(l->c.reg[30], 0x22); CHECK_EQ_I(told[1], 0);
    lines(500); burst(l, 1000); steps(l, 290, 1); CHECK_EQ_I(told[1], 0); steps(l, 10, 1); CHECK_EQ_I(told[1], 1);
    steps(l, 1500, 1); CHECK_EQ_I(l->c.reg[30], 0x11); steps(l, 2500, 0);
    CHECK_EQ_I(told[1], 1); CHECK_EQ_I(told[2], 0);        /* late, but no fault */
    l->end_ms = 60; burst(l, 1000); steps(l, 100, 1); CHECK_EQ_I(l->c.reg[30], 0x22);
}

/* both ports' threads for a time; the part is started again as port 1's thread does it */
static void both(int ms, int in_use, slic_free *w)
{
    int i;
    for (; ms > 0; ms -= 10) {
        for (i = 0; i < 2; i++) { step(&L[i], 0); now -= 10; }
        now += 10;
        if (!slic_free_poll(w, L[0].f.bad || L[1].f.bad, in_use, now)) continue;
        for (i = 0; i < 2; i++) { slic_feed_start(&L[i].f); part_starts(&L[i]); }
    }
}
static void test_feed_fault(void)
{
    slic_free w; line_t *l = &L[1]; int looks;
    memset(&w, 0, sizeof w);
    /* a line at rest is looked at once a second, and when it is answered */
    now = 5000; lines(60); both(3000, 0, &w); looks = l->looks; both(10000, 0, &w); CHECK_EQ_I(l->looks - looks, 10);
    looks = l->looks; l->f.soon = 1; both(10, 0, &w); CHECK_EQ_I(l->looks - looks, 1);
    /* a mark seen once is no fault */
    l->c.ram[1499] = MARK; both(1000, 0, &w); CHECK_EQ_I(l->f.marked, 1); l->c.ram[1499] = 0; both(5000, 0, &w); CHECK_EQ_I(told[2], 0);
    /* left behind: a fault within two looks, told once */
    l->c.ram[1499] = MARK; both(2000, 1, &w); CHECK_EQ_I(told[2], 1); CHECK_EQ_I(l->f.bad, 1); CHECK_EQ_I(slic_feed_audio(&l->f), 0);
    /* a call or a ring on either line: no new start, however long */
    both(60000, 1, &w); CHECK_EQ_I(L[0].starts + L[1].starts, 0); CHECK_EQ_I(told[2], 1);
    /* the pause of 4 s between two rings of the other line is not a free line */
    both(4000, 0, &w); both(2000, 1, &w); both(4000, 0, &w); both(10, 1, &w); CHECK_EQ_I(l->starts, 0);
    both(4990, 0, &w); CHECK_EQ_I(l->starts, 0); both(10, 0, &w); CHECK_EQ_I(l->starts, 1); CHECK_EQ_I(L[0].starts, 1);
    CHECK_EQ_I(l->f.bad, 0); both(20000, 0, &w); CHECK_EQ_I(l->starts, 1); CHECK_EQ_I(told[2], 1);
    /* back at once: no second start, told once, and the line is left alone */
    l->c.ram[1499] = MARK; both(3000, 0, &w); CHECK_EQ_I(told[3], 1); CHECK_EQ_I(l->f.given_up, 1);
    looks = l->looks; both(60000, 0, &w); CHECK_EQ_I(l->starts, 1); CHECK_EQ_I(told[3], 1); CHECK_EQ_I(l->looks, looks);
    /* a burst that ended well in between: a new start again */
    lines(60); l->c.ram[1499] = MARK; both(9000, 0, &w); CHECK_EQ_I(l->starts, 1);
    burst(l, 1000); both(2000, 0, &w); l->c.ram[1499] = MARK; both(9000, 0, &w); CHECK_EQ_I(l->starts, 2); CHECK_EQ_I(told[3], 0);
    /* a burst whose end never comes: late, then a fault, then a new start */
    lines(-1); burst(l, 1000); both(9000, 0, &w); CHECK_EQ_I(told[1], 1); CHECK_EQ_I(told[2], 1); CHECK_EQ_I(l->starts, 1);
    burst(l, 1000); both(9000, 0, &w); CHECK_EQ_I(l->starts, 1); CHECK_EQ_I(told[3], 1);
    /* the part does not answer: not taken for a fault */
    lines(60); l->c.dead = 1; both(5000, 0, &w); CHECK_EQ_I(told[2], 0);
}

int main(void)
{
    fresh();
    /* the preset of the public API at its own voltage, to a volt's rounding */
    C.ram[1560] = 0x00200000;
    CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 66), 0);
    CHECK_EQ_I((long)C.ram[1560], 0);       /* a fixed ringing battery */
    CHECK_EQ_I((long)C.ram[845], 66L * 25301); CHECK_EQ_I((long)C.ram[768], 78L * 1073741);
    CHECK(C.ram[768] <= 0x050AF108u && C.ram[845] <= 0x0019CA3Au);
    CHECK_EQ_I((long)C.ram[749], (long)C.ram[768] / 2); CHECK_EQ_I((long)C.ram[482], (long)C.ram[749]);
    CHECK_EQ_I((long)C.ram[844], 0x07EFE000); CHECK_EQ_I((long)C.ram[1547], 0x00500000);
    CHECK_EQ_I(C.reg[38], 0x80); CHECK_EQ_I(C.reg[80], 0x3E); CHECK_EQ_I(C.reg[30], 1);
    CHECK_EQ_I(rings, 0);
    /* a low voltage: the battery stays the talk battery */
    CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 15), 0);
    CHECK_EQ_I((long)C.ram[845], 0x0005CA7B); CHECK_EQ_I((long)C.ram[768] / 1073741, 60);
    CHECK_EQ_I((long)C.ram[1547], 0x00500000);
    /* the battery of every voltage taken: 60 to 78 V, 8 V or more under the
     * converter's 86 V limit, which is never written */
    {
        int v, taken = 0;
        for (v = -5; v <= 400; v++) {
            C.ram[768] = 0;
            if (slic_ring_setup(&B, SLIC_FAM_3226X, v)) { CHECK_EQ_I((long)C.ram[768], 0); continue; }
            taken++;
            CHECK(C.ram[768] >= 60u * 1073741u && C.ram[768] <= 78u * 1073741u);
            CHECK_EQ_I((long)C.ram[1547], 0x00500000);
        }
        CHECK_EQ_I(taken, 52);
    }
    /* another limit in the part: 89 V and 128 V are above ours, 83 V is too
     * near a 78 V battery and enough for 60 V */
    C.ram[768] = 0; C.ram[845] = 0;
    C.ram[1547] = 0x00600000; CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 15), SLIC_E_RING);
    C.ram[1547] = 0x01300000; CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 15), SLIC_E_RING);
    C.ram[1547] = 0x00400000; CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 66), SLIC_E_RING);
    CHECK_EQ_I((long)C.ram[768], 0); CHECK_EQ_I((long)C.ram[845], 0);
    CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 45), 0); C.ram[1547] = 0x00500000;
    /* refused */
    CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 67), SLIC_E_RING);
    CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 14), SLIC_E_RING);
    CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3217X, 45), SLIC_E_RING);
    C.reg[34] = 2; CHECK_EQ_I(slic_ring_setup(&B, SLIC_FAM_3226X, 45), SLIC_E_RING); CHECK_EQ_I(slic_ring(&B, 1), SLIC_E_RING); C.reg[34] = 0;
    C.reg[30] = 0; CHECK_EQ_I(slic_ring(&B, 1), SLIC_E_RING); CHECK_EQ_I(C.reg[30], 0);
    CHECK_EQ_I(slic_line_state(&B, 0), SLIC_E_RING); CHECK_EQ_I(C.reg[30], 0); C.reg[30] = 1;
    CHECK_EQ_I(rings, 0);
    /* a burst, its answer, its alarm */
    CHECK_EQ_I(slic_ring(&B, 1), 0); CHECK_EQ_I(C.reg[30], 4); CHECK_EQ_I(C.reg[80], 0x3F); CHECK_EQ_I(slic_ring_poll(&B), 0);
    CHECK_EQ_I(slic_ring(&B, 1), SLIC_E_RING); CHECK_EQ_I(slic_line_state(&B, 1), SLIC_E_RING); CHECK_EQ_I(C.reg[30], 4);
    event(19, 1); CHECK_EQ_I(slic_ring_poll(&B), SLIC_RING_TRIP);
    CHECK_EQ_I(slic_ring(&B, 0), 0); CHECK_EQ_I(C.reg[30], 1); CHECK_EQ_I(C.reg[80], 0x3E);
    /* the state bit of register 34 stays set after an answer: the bursts
     * after it are not ended by it, and their own answer is still seen */
    C.reg[34] = 1;
    CHECK_EQ_I(slic_ring(&B, 1), 0); CHECK_EQ_I(slic_ring_poll(&B), 0); CHECK_EQ_I(slic_ring_poll(&B), 0);
    event(19, 1); CHECK_EQ_I(slic_ring_poll(&B), SLIC_RING_TRIP);
    CHECK_EQ_I(slic_ring(&B, 0), 0); C.reg[34] = 0;
    /* an answer or an alarm left from before says nothing of this burst */
    C.reg[19] = 1; C.reg[20] = 3;
    CHECK_EQ_I(slic_ring(&B, 1), 0); CHECK_EQ_I(slic_ring_poll(&B), 0);
    /* a hook change or a digit is not an answer to the ringing */
    event(19, 0x12); CHECK_EQ_I(slic_ring_poll(&B), 0);
    CHECK_EQ_I(slic_ring(&B, 0), 0);
    /* the enables as they were when it does not ring */
    CHECK_EQ_I(C.reg[23], 0); CHECK_EQ_I(C.reg[24], 0);
    CHECK_EQ_I(slic_ring(&B, 1), 0); event(20, 2); CHECK(slic_ring_poll(&B) & SLIC_RING_FAULT);
    C.reg[30] = 0; CHECK_EQ_I(slic_ring_poll(&B), SLIC_RING_FAULT);      /* opened by itself */
    CHECK_EQ_I(slic_ring(&B, 0), 0); CHECK_EQ_I(C.reg[30], 0);          /* and is not closed again here */
    C.reg[30] = 1; stuck = 1; CHECK_EQ_I(slic_ring(&B, 1), SLIC_E_BUS); CHECK_EQ_I(C.reg[30], 1); stuck = 0;
    CHECK_EQ_I(C.reg[23], 0); CHECK_EQ_I(C.reg[24], 0);
    /* on-hook transmission */
    CHECK_EQ_I(slic_line_state(&B, 1), 0); CHECK_EQ_I(C.reg[30], 2);
    CHECK_EQ_I(slic_line_state(&B, 0), 0); CHECK_EQ_I(C.reg[30], 1);
    CHECK_EQ_I(slic_line_state(&B, 1), 0); CHECK_EQ_I(C.reg[30], 2);
    CHECK_EQ_I(slic_ring(&B, 1), 0); CHECK_EQ_I(slic_ring(&B, 0), 0); CHECK_EQ_I(C.reg[30], 1);
    CHECK_EQ_I(C.bad, 0);
    test_burst_end(); test_feed_fault();
    T_REPORT("test_ring");
}
