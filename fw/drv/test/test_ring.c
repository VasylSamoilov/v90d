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
    T_REPORT("test_ring");
}
