/* The loader's decisions, run on the host against the model of the flash
 * controller and chip that the flash driver's own tests use (fw/drv/test). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test.h"
#include "../boot.h"
#include "qspisim.h"

static qspisim S; static uint8_t *before, *ram;
static ld_env E; static ld_result R;
#define RAM_MAX 0x400000u

static void put32be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void put32le(uint8_t *p, uint32_t v) { p[3] = (uint8_t)(v >> 24); p[2] = (uint8_t)(v >> 16); p[1] = (uint8_t)(v >> 8); p[0] = (uint8_t)v; }

/* a legacy U-Boot image at flash offset `at` */
static void put_uimage(uint32_t at, const char *name, uint32_t load, uint32_t n, uint8_t seed)
{
    uint8_t *h = S.mem + at, *d = h + 64; uint32_t i;
    for (i = 0; i < n; i++) d[i] = (uint8_t)(seed + i * 31 + (i >> 8));
    memset(h, 0, 64);
    put32be(h, 0x27051956); put32be(h + 12, n); put32be(h + 16, load); put32be(h + 20, load);
    put32be(h + 24, ld_crc32(0, d, n));
    h[28] = 5; h[29] = 2; h[30] = 2; h[31] = 0;
    strncpy((char *)h + 32, name, 31);
    put32be(h + 4, ld_crc32(0, h, 64));
}
/* the stock partition header in front of a payload of n octets */
static void put_gs(uint32_t at, uint32_t n, uint32_t counter)
{
    uint8_t *h = S.mem + at;
    memset(h, 0, 0x200);
    put32le(h, 0x23C97AF9); put32le(h + 12, n); put32le(h + 0x30, counter);
}
/* one set as the stock upgrade leaves it: loader in core, system in base,
 * the rest of both partitions erased */
static void install(int set, uint32_t image_len, uint8_t seed)
{
    uint32_t core = set ? LD_CORE_B : LD_CORE_A, base = set ? LD_BASE_B : LD_BASE_A;
    memset(S.mem + core, 0xFF, 0x140000); memset(S.mem + base, 0xFF, 0x300000);
    put_gs(core, 64 + 3000, 5); put_uimage(core + 0x200, "v90d-loader", 0xC9000000ul, 3000, 9);
    put_gs(base, 64 + image_len, 5); put_uimage(base + 0x200, "v90d", LD_LOAD, image_len, seed);
}
/* a device tree as the boot loader hands it over, for the set it started */
static uint8_t fdt_a[256], fdt_b[256];
static void make_fdt(uint8_t *f, int set)
{
    memset(f, 0, 256);
    put32be(f, 0xD00DFEED); put32be(f + 4, 256);
    sprintf((char *)f + 80, "gxp_console=0 root=/dev/mtdblock%d bootpartition=%d partgeneration=1 mtdparts=qspi:16k(bootastic)", 6 + set, set);
}
static void fresh(void)
{
    if (S.mem) qspisim_free(&S);
    qspisim_init(&S); qspisim_after_uboot(&S);
    memcpy(S.mem + LD_BOARD_OFF, "9610003725A", 12);
    if (!before) before = malloc(QSPI_SIZE);
    if (!ram) ram = malloc(RAM_MAX);
    memset(ram, 0xEE, RAM_MAX);
    make_fdt(fdt_a, 0); make_fdt(fdt_b, 1);
    memset(&E, 0, sizeof E);
    qspisim_io(&S, &E.io);
    E.ram = ram; E.ram_max = RAM_MAX; E.fdt = fdt_a; E.fdt_max = sizeof fdt_a;
}
static void keep(void) { memcpy(before, S.mem, QSPI_SIZE); }
static int same(uint32_t lo, uint32_t hi) { return memcmp(S.mem + lo, before + lo, hi - lo) == 0; }
/* the flash differs from what it was only inside [lo, hi) */
static int untouched_outside(uint32_t lo, uint32_t hi) { return same(0, lo) && same(hi, QSPI_SIZE); }
static uint32_t word(uint32_t at) { const uint8_t *p = S.mem + at; return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
/* After a start that found nothing it could start: our header is no longer
 * one, and nothing else is written but, where the loader counts the start
 * before it looks for the image (boot.h, LD_COUNT_FIRST), that count. */
static int gave_up(uint32_t core)
{
#if LD_COUNT_FIRST
    return word(core) == 0 && word(core + LD_STATE_OFF) == 0xFFFFFFFEul && same(core + 4, core + LD_STATE_OFF) &&
           untouched_outside(core, core + LD_STATE_OFF + 4);
#else
    return word(core) == 0 && untouched_outside(core, core + 4);
#endif
}

static void test_pieces(void)
{
    uint8_t f[128];
    CHECK_EQ_I(ld_crc32(0, (const uint8_t *)"123456789", 9) == 0xCBF43926ul, 1);
    CHECK_EQ_I(ld_crc32(ld_crc32(0, (const uint8_t *)"1234", 4), (const uint8_t *)"56789", 5) == 0xCBF43926ul, 1);
    make_fdt(fdt_a, 0); make_fdt(fdt_b, 1);
    CHECK_EQ_I(ld_set_from_fdt(fdt_a, 256), 0);
    CHECK_EQ_I(ld_set_from_fdt(fdt_b, 256), 1);
    CHECK_EQ_I(ld_set_from_fdt(0, 256), -1);
    CHECK_EQ_I(ld_set_from_fdt(fdt_b, 90), -1);                 /* the word lies beyond what may be read */
    memcpy(f, fdt_b, 128); f[0] = 0;                            /* not a device tree */
    CHECK_EQ_I(ld_set_from_fdt(f, 128), -1);
    memcpy(f, fdt_b, 128); put32be(f + 4, 100);                 /* the tree says it ends before the word */
    CHECK_EQ_I(ld_set_from_fdt(f, 128), -1);
    memset(f, 0, 128); put32be(f, 0xD00DFEED); put32be(f + 4, 128);
    CHECK_EQ_I(ld_set_from_fdt(f, 128), -1);
    strcpy((char *)f + 40, "bootpartition=7");                  /* not a set we know */
    CHECK_EQ_I(ld_set_from_fdt(f, 128), -1);
    strcpy((char *)f + 113, "bootpartition=");                  /* cut off at the end */
    CHECK_EQ_I(ld_set_from_fdt(f, 128), -1);
    CHECK_EQ_I(ld_tries(0xFFFFFFFFul), 0);
    CHECK_EQ_I(ld_tries(0xFFFFFFFEul), 1);
    CHECK_EQ_I(ld_tries(0xFFFFFFF8ul), 3);
    CHECK_EQ_I(ld_tries(0), 32);
}

/* the two tests the running system's flash tool takes over (fw/tools/nvboot.c) */
static void test_shared_tests(void)
{
    uint8_t *h;
    fresh(); install(0, 5000, 3);
    h = S.mem + LD_BASE_A + LD_GS_HDR;
    CHECK_EQ_I(ld_image_hdr(h), 5000);
    CHECK_EQ_I(ld_loader_hdr(S.mem + LD_CORE_A, S.mem + LD_CORE_A + LD_GS_HDR), 1);
    CHECK_EQ_I(ld_loader_hdr(S.mem + LD_CORE_B, S.mem + LD_CORE_B + LD_GS_HDR), 0);
    CHECK_EQ_I(ld_image_hdr(S.mem + LD_CORE_A + LD_GS_HDR), 0);         /* the loader is no system image */
    CHECK_EQ_I(ld_loader_hdr(S.mem + LD_BASE_A, h), 0);                 /* nor the system a loader */
    put_uimage(LD_BASE_A + LD_GS_HDR, "v90d", LD_LOAD + 4, 5000, 3);    /* built for another address */
    CHECK_EQ_I(ld_image_hdr(h), 0);
    put_uimage(LD_BASE_A + LD_GS_HDR, "v90d", LD_LOAD, 0, 3);           /* empty */
    CHECK_EQ_I(ld_image_hdr(h), 0);
    put_uimage(LD_BASE_A + LD_GS_HDR, "v90d", LD_LOAD, LD_BASE_SIZE - LD_GS_HDR - 64, 3);
    CHECK_EQ_I(ld_image_hdr(h), LD_BASE_SIZE - LD_GS_HDR - 64);
    put_uimage(LD_BASE_A + LD_GS_HDR, "v90d", LD_LOAD, 5000, 3);
    h[40] ^= 1;                                                         /* the header's checksum no longer adds up */
    CHECK_EQ_I(ld_image_hdr(h), 0);
}

static void test_boots(int set)
{
    uint32_t core = set ? LD_CORE_B : LD_CORE_A, base = set ? LD_BASE_B : LD_BASE_A, n = 2161190;
    fresh(); install(set, n, 3); E.fdt = set ? fdt_b : fdt_a; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.why, LD_W_OK); CHECK_EQ_I(R.set, set); CHECK_EQ_I(R.image_set, set);
    CHECK_EQ_I(R.size, n); CHECK_EQ_I(R.tries, 1);
    CHECK(memcmp(ram, S.mem + base + 0x200 + 64, n) == 0);
    CHECK_EQ_I(ram[n], 0xEE);                                   /* not a byte more */
    CHECK(untouched_outside(core + LD_STATE_OFF, core + LD_STATE_OFF + 4));
    CHECK_EQ_I(word(core + LD_STATE_OFF) == 0xFFFFFFFEul, 1);
    CHECK_EQ_I((int)S.bad, 0); CHECK_EQ_I((int)S.erases, 0);
}

static void test_three_starts_then_stock(void)
{
    int i;
    fresh(); install(1, 50000, 4); E.fdt = fdt_b; keep();
    for (i = 1; i <= LD_MAX_TRIES; i++) {
        qspisim_after_uboot(&S);
        ld_run(&E, &R);
        CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.tries, i);
    }
    CHECK(untouched_outside(LD_CORE_B + LD_STATE_OFF, LD_CORE_B + LD_STATE_OFF + 4));
    qspisim_after_uboot(&S);
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_TRIES);
    /* our own header is no longer one; done by programming, never by erasing */
    CHECK_EQ_I(word(LD_CORE_B) == 0, 1); CHECK_EQ_I((int)S.erases, 0);
    CHECK(same(LD_CORE_B + 4, LD_CORE_B + LD_STATE_OFF));
    CHECK(untouched_outside(LD_CORE_B, LD_CORE_B + LD_STATE_OFF + 4));
    CHECK_EQ_I((int)S.bad, 0);
    /* a state word that is rubbish counts as used up */
    fresh(); install(0, 50000, 4); memset(S.mem + LD_CORE_A + LD_STATE_OFF, 0, 4); keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_TRIES); CHECK_EQ_I(word(LD_CORE_A) == 0, 1);
    CHECK(untouched_outside(LD_CORE_A, LD_CORE_A + 4));
}

static void test_bad_image(void)
{
    /* one bit wrong in the system image: back to stock */
    fresh(); install(0, 70000, 5); S.mem[LD_BASE_A + 0x200 + 64 + 12345] ^= 4; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK(gave_up(LD_CORE_A)); CHECK_EQ_I((int)S.bad, 0);
    /* a header that lies about the size must not send the copy over the RAM we were given */
    fresh(); install(0, 70000, 5); put32be(S.mem + LD_BASE_A + 0x200 + 12, 0x7FFFFFF0ul);
    put32be(S.mem + LD_BASE_A + 0x200 + 4, 0); put32be(S.mem + LD_BASE_A + 0x200 + 4, ld_crc32(0, S.mem + LD_BASE_A + 0x200, 64)); keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK_EQ_I(ram[0], 0xEE);
    /* nor an honest one that is larger than the room it was given */
    fresh(); install(0, 70000, 5); E.ram_max = 69999; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK_EQ_I(ram[0], 0xEE);
    /* an image built for another address, or one that is not ours, is not started */
    fresh(); install(0, 70000, 5); put_uimage(LD_BASE_A + 0x200, "v90d", 0xC8000000ul, 70000, 5); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.why, LD_W_NOIMAGE);
    fresh(); install(0, 70000, 5); put_uimage(LD_BASE_A + 0x200, "Linux-3.4.20", LD_LOAD, 70000, 5); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.why, LD_W_NOIMAGE);
    fresh(); install(0, 70000, 5); put_uimage(LD_BASE_A + 0x200, "v90d-loader", LD_LOAD, 70000, 5); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.why, LD_W_NOIMAGE);
    /* our own set's image bad, the other set holds a good one of ours: that one */
    fresh(); install(0, 70000, 5); install(1, 60000, 6); S.mem[LD_BASE_A + 0x200 + 64 + 100] ^= 1; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.set, 0); CHECK_EQ_I(R.image_set, 1); CHECK_EQ_I(R.size, 60000);
    CHECK(memcmp(ram, S.mem + LD_BASE_B + 0x200 + 64, 60000) == 0);
    CHECK(untouched_outside(LD_CORE_A + LD_STATE_OFF, LD_CORE_A + LD_STATE_OFF + 4));
    /* both good: our own set's */
    fresh(); install(0, 70000, 5); install(1, 60000, 6); E.fdt = fdt_b; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.set, 1); CHECK_EQ_I(R.image_set, 1); CHECK_EQ_I(R.size, 60000);
}

static void test_other_hardware(void)
{
    /* a board we never tried: no start, back to stock, no attempt counted */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003713B", 12); keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_BOARD); CHECK_EQ_I(word(LD_CORE_A) == 0, 1);
    CHECK(untouched_outside(LD_CORE_A, LD_CORE_A + 4)); CHECK_EQ_I(ram[0], 0xEE);
    /* a longer name that only starts like ours is another board */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003725AB", 13); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.why, LD_W_BOARD);
    /* the one-port box (HT801), in the two revisions whose flash was read */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9611003610A", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003611C", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* the HT802 V2.1A (issue #26), on the reference unit's flash */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003721A", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* the HT802 V1.5A (issue #48), on the reference unit's flash */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003715A", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* the HT802 V1.5B (issue #131), simulated on the reference flash */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003715B", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* HT802 V1.6C: exact factory part, simulated on the reference flash. */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003716C", 12); keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    CHECK_EQ_I((int)S.bad, 0); CHECK_EQ_I(S.qpi, 1);
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003716D", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_BOARD);
    /* HT802 V3.0A (issue #115), simulated on the reference flash */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003730A", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003730B", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_BOARD);
    /* the HT801 V3.0A (issue #75), on the reference unit's flash */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003630A", 12); keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* the HT813, on the bench unit's flash (a W25Q128FV: quad enable set) */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610006311A", 12);
    S.id[0] = 0xEF; S.id[1] = 0x40; S.id[2] = 0x18; S.need_qe = 1; S.sr2 = 0; keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* the HT813 V1.1E (issue #139), simulated on the same flash */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610006311E", 12);
    S.id[0] = 0xEF; S.id[1] = 0x40; S.id[2] = 0x18; S.need_qe = 1; S.sr2 = 0; keep();
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000);
    /* a Winbond W25Q128FV flash (issue #4's HT802 V1.6A, board 9610003716A):
     * the loader must set the quad-enable bit and enter QPI itself, then boot */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003716A", 12);
    S.id[0] = 0xEF; S.id[1] = 0x40; S.id[2] = 0x18; S.need_qe = 1; S.sr2 = 0; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000); CHECK_EQ_I((int)S.bad, 0);
    CHECK_EQ_I(S.qpi, 1); CHECK_EQ_I((S.sr2 & 0x02) != 0, 1);
    /* a GigaDevice GD25Q128 flash (also quad-enabled in SR2): boots too */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003716A", 12);
    S.id[0] = 0xC8; S.id[1] = 0x40; S.id[2] = 0x18; S.need_qe = 1; S.sr2 = 0; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, 50000); CHECK_EQ_I((int)S.bad, 0);
    /* a flash chip the driver does not know: it stays in single-line mode,
     * our header's sector is erased with plain commands, nothing else */
    fresh(); install(1, 50000, 7); E.fdt = fdt_b; S.id[0] = 0x1C; S.id[1] = 0x70; keep();   /* EN25QH128A: a chip we do not carry */
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_FLASH);
    CHECK_EQ_I((int)S.erases, 1); CHECK_EQ_I(S.last_erase == LD_CORE_B, 1); CHECK_EQ_I(S.qpi, 0);
    CHECK_EQ_I(word(LD_CORE_B) == 0xFFFFFFFFul, 1);
    CHECK(untouched_outside(LD_CORE_B, LD_CORE_B + 0x1000)); CHECK_EQ_I((int)S.bad, 0);
    /* the same, but nothing says which set we are: hands off */
    fresh(); install(1, 50000, 7); E.fdt = 0; S.id[0] = 0x1C; S.id[1] = 0x70; keep();   /* EN25QH128A: a chip we do not carry */
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_FLASH); CHECK(untouched_outside(0, 0));
    /* a controller that never answers ends in a reset, not a hang */
    fresh(); install(0, 50000, 7); S.stuck = 1; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_FLASH); CHECK(untouched_outside(0, 0));
    /* a chip we know that does not come ready while being set up (here a GD
     * whose quad-enable write outlasts the driver's 4 s): handed back to
     * stock like an unknown chip -- once it is done, our header's sector is
     * erased with plain commands -- not left for the stock boot loader to
     * start again and again */
    fresh(); install(0, 50000, 7); memcpy(S.mem + LD_BOARD_OFF, "9610003716A", 12);
    S.id[0] = 0xC8; S.id[1] = 0x40; S.id[2] = 0x18; S.need_qe = 1; S.sr2 = 0; S.sr_busy = 40002; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_FLASH);
    CHECK_EQ_I((int)S.erases, 1); CHECK_EQ_I(S.last_erase == LD_CORE_A, 1);
    CHECK_EQ_I(word(LD_CORE_A) == 0xFFFFFFFFul, 1);
    CHECK(untouched_outside(LD_CORE_A, LD_CORE_A + 0x1000)); CHECK_EQ_I((int)S.bad, 0);
}

static void test_flash_trouble(void)
{
    /* a page program the chip never got (seen on the unit): done again */
    fresh(); install(0, 50000, 8); S.lost_bursts = 1; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(word(LD_CORE_A + LD_STATE_OFF) == 0xFFFFFFFEul, 1);
    CHECK_EQ_I((int)S.resets, 1);
    /* programming does not work at all: an attempt that cannot be counted
     * is not made; the header goes by erasing, the last resort */
    fresh(); install(0, 50000, 8); S.lost_bursts = 1000; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_RECORD);
    CHECK_EQ_I((int)S.erases, 1); CHECK_EQ_I(S.last_erase == LD_CORE_A, 1);
    CHECK(untouched_outside(LD_CORE_A, LD_CORE_A + 0x1000));
#if LD_COUNT_FIRST
    CHECK_EQ_I(ram[0], 0xEE);                                   /* the image was not even read */
#endif
}

/* When is the start on record? The state word as it stands the moment the
 * loader first reads anything of a system image (either set's base). */
static qspi_io real_io; static uint32_t spy_core, spy_state; static int spy_seen;
static void spy_win_read(void *ctx, uint32_t off, uint8_t *buf, uint32_t n)
{
    if (!spy_seen && off >= LD_BASE_A && off < LD_BASE_B + LD_BASE_SIZE) { spy_seen = 1; spy_state = word(spy_core + LD_STATE_OFF); }
    real_io.win_read(ctx, off, buf, n);
}
static void spy(uint32_t core)
{
    if (E.io.win_read != spy_win_read) { real_io = E.io; E.io.win_read = spy_win_read; }
    spy_core = core; spy_seen = 0; spy_state = 0;
}

static void test_count_order(void)
{
    /* the DVF9919's loader: counted before the image is touched, so a hang
     * or a reset while it is copied, checked or started is a counted start
     * (boot.h, LD_COUNT_FIRST); the DVF9918's: counted once the image has
     * checked, as in every release so far */
    int i;
    fresh(); install(1, 50000, 3); E.fdt = fdt_b; keep(); spy(LD_CORE_B);
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.tries, 1); CHECK_EQ_I(spy_seen, 1);
    CHECK_EQ_I(spy_state == (LD_COUNT_FIRST ? 0xFFFFFFFEul : 0xFFFFFFFFul), 1);
    CHECK_EQ_I(word(LD_CORE_B + LD_STATE_OFF) == 0xFFFFFFFEul, 1);
    CHECK(untouched_outside(LD_CORE_B + LD_STATE_OFF, LD_CORE_B + LD_STATE_OFF + 4));
#if LD_COUNT_FIRST
    /* A box that dies in every start while the image is read (a hang and
     * a power cycle, or a reset): only what was on record when the image's
     * first octets were read survives each start. Three starts, then the
     * fourth hands the box back to stock. */
    fresh(); install(0, 50000, 3); keep();
    for (i = 1; i <= LD_MAX_TRIES + 1; i++) {
        qspisim_after_uboot(&S); spy(LD_CORE_A);
        ld_run(&E, &R);
        if (R.action != LD_BOOT) break;
        CHECK_EQ_I(spy_seen, 1); CHECK_EQ_I(spy_state == word(LD_CORE_A + LD_STATE_OFF), 1);
    }
    CHECK_EQ_I(i, LD_MAX_TRIES + 1); CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_TRIES);
    CHECK_EQ_I(word(LD_CORE_A) == 0, 1); CHECK(untouched_outside(LD_CORE_A, LD_CORE_A + LD_STATE_OFF + 4));
#else
    (void)i;
#endif
}

static void test_not_from_flash(void)
{
    /* started from RAM during bring-up: no device tree from the boot
     * loader, no loader of ours in either core. The image is found (here
     * at the place the bring-up build keeps it, the very start of base A)
     * and started; the flash is not written. */
    fresh(); E.fdt = 0;
    put_uimage(LD_BASE_A, "v90d", LD_LOAD, 80000, 1); keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.set, -1); CHECK_EQ_I(R.image_set, 0); CHECK_EQ_I(R.tries, 0);
    CHECK(memcmp(ram, S.mem + LD_BASE_A + 64, 80000) == 0);
    CHECK(untouched_outside(0, 0)); CHECK_EQ_I((int)S.bad, 0);
    /* nothing to start and nothing of ours to give up: reset, flash as it was */
    fresh(); E.fdt = 0; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK(untouched_outside(0, 0));
    /* no device tree, but one core holds our loader: that is our set */
    fresh(); install(1, 50000, 2); E.fdt = 0; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.set, 1); CHECK_EQ_I(R.tries, 1);
    /* the boot loader names a set whose core is not ours (the stock
     * kernel's place): never written, whatever happens */
    fresh(); install(1, 50000, 2); E.fdt = fdt_a;
    put_gs(LD_CORE_A, 64 + 4000, 9); put_uimage(LD_CORE_A + 0x200, "Linux-3.4.20", LD_LOAD, 4000, 1);
    S.mem[LD_BASE_B + 0x200 + 64 + 9] ^= 1; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK(untouched_outside(0, 0));
}

#if LD_DTB_SWAP
/* The DVF9919's loader: the one system image (a zImage with the DVF9918
 * board's tree appended) goes to RAM with this board's tree in that one's
 * place. A stand-in zImage: its header words where the real one has them
 * (0x24 magic, 0x28 linked at 0, 0x2C its end), then a tree. */
static uint8_t tree_new[3000];
static void make_tree(uint8_t *t, uint32_t n, uint8_t seed)
{
    uint32_t i;
    for (i = 0; i < n; i++) t[i] = (uint8_t)(seed + i * 7);
    put32be(t, 0xD00DFEED); put32be(t + 4, n);
}
/* a system image of ours in base of `set`: zImage of z octets, tree of t */
static uint32_t put_system(int set, uint32_t z, uint32_t t, uint8_t seed)
{
    uint32_t base = set ? LD_BASE_B : LD_BASE_A, n = z + t;
    uint8_t *img = malloc(n), *h = S.mem + base + 0x200, *d = h + 64; uint32_t i;
    for (i = 0; i < z; i++) img[i] = (uint8_t)(seed + i * 13 + (i >> 9));
    put32le(img + 0x24, 0x016F2818ul); put32le(img + 0x28, 0); put32le(img + 0x2C, z);
    make_tree(img + z, t, (uint8_t)(seed + 1));
    memset(S.mem + base, 0xFF, 0x300000);
    put_gs(base, 64 + n, 5);
    memcpy(d, img, n); free(img);
    memset(h, 0, 64);
    put32be(h, 0x27051956); put32be(h + 12, n); put32be(h + 16, LD_LOAD); put32be(h + 20, LD_LOAD);
    put32be(h + 24, ld_crc32(0, d, n));
    h[28] = 5; h[29] = 2; h[30] = 2; h[31] = 0;
    strcpy((char *)h + 32, "v90d ht802 0.19.0");
    put32be(h + 4, ld_crc32(0, h, 64));
    return n;
}
/* RAM holds the zImage of `set`'s base, then tree_new, then nothing */
static int ram_is_swapped(int set, uint32_t z, uint32_t t)
{
    uint32_t base = set ? LD_BASE_B : LD_BASE_A;
    return R.size == z + t && memcmp(ram, S.mem + base + 0x200 + 64, z) == 0 && memcmp(ram + z, tree_new, t) == 0 && ram[z + t] == 0xEE;
}

static void test_dtb_swap(void)
{
    int set;
    uint32_t z = 300013;
    make_tree(tree_new, sizeof tree_new, 0x5A);
    /* both sets: started, the board's tree after the zImage, counted, nothing else written */
    for (set = 0; set < 2; set++) {
        uint32_t core = set ? LD_CORE_B : LD_CORE_A;
        fresh(); install(set, 5000, 3); put_system(set, z, 2100, 9); E.fdt = set ? fdt_b : fdt_a;
        E.dtb = tree_new; E.dtb_len = sizeof tree_new; keep();
        ld_run(&E, &R);
        CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.why, LD_W_OK); CHECK_EQ_I(R.set, set); CHECK_EQ_I(R.image_set, set);
        CHECK(ram_is_swapped(set, z, sizeof tree_new)); CHECK_EQ_I(R.tries, 1);
        CHECK(untouched_outside(core + LD_STATE_OFF, core + LD_STATE_OFF + 4));
        CHECK_EQ_I(word(core + LD_STATE_OFF) == 0xFFFFFFFEul, 1); CHECK_EQ_I((int)S.bad, 0);
    }
    /* a tree smaller than the one it replaces: the image gets shorter, no stale octets counted */
    fresh(); install(0, 5000, 3); put_system(0, z, 9000, 4); E.dtb = tree_new; E.dtb_len = sizeof tree_new; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, z + sizeof tree_new);
    CHECK(memcmp(ram + z, tree_new, sizeof tree_new) == 0);
    /* what is not a zImage with exactly one tree behind it is not started;
     * with no other image that is the way back to stock */
    fresh(); install(0, 5000, 3); E.dtb = tree_new; E.dtb_len = sizeof tree_new; keep();   /* random octets, no zImage */
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK(gave_up(LD_CORE_A));
    /* the other set's image, when ours cannot be used */
    fresh(); install(0, 5000, 3); install(1, 5000, 3); put_system(1, z, 2100, 6); E.dtb = tree_new; E.dtb_len = sizeof tree_new; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.set, 0); CHECK_EQ_I(R.image_set, 1); CHECK(ram_is_swapped(1, z, sizeof tree_new));
    /* the board's tree does not fit the room behind the zImage */
    fresh(); install(0, 5000, 3); put_system(0, z, 2100, 4); E.dtb = tree_new; E.dtb_len = sizeof tree_new;
    E.ram_max = z + 2100 + 100; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE);
    CHECK_EQ_I(ram[z + 2100 + 100], 0xEE);
    /* the board's tree is damaged (its length disagrees): nothing is started */
    fresh(); install(0, 5000, 3); put_system(0, z, 2100, 4); E.dtb = tree_new; E.dtb_len = sizeof tree_new - 1; keep();
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE);

    /* the swap alone, on images made in RAM */
    fresh(); E.dtb = tree_new; E.dtb_len = sizeof tree_new;
    put32le(ram + 0x24, 0x016F2818ul); put32le(ram + 0x28, 0); put32le(ram + 0x2C, 4096); make_tree(ram + 4096, 512, 1);
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 512), 4096 + sizeof tree_new);
    put32le(ram + 0x2C, 4096); make_tree(ram + 4096, 512, 1);
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 513), 0);                          /* octets behind the tree */
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 511), 0);                          /* the tree runs past the image */
    put32le(ram + 0x28, 0xC8008000ul);
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 512), 0);                          /* a zImage tied to one address */
    put32le(ram + 0x28, 0); put32le(ram + 0x24, 0x016F2819ul);
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 512), 0);                          /* no zImage */
    put32le(ram + 0x24, 0x016F2818ul); ram[4096] = 0;
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 512), 0);                          /* no tree after it */
    make_tree(ram + 4096, 512, 1); put32le(ram + 0x2C, 0x20);
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 512), 0);                          /* an end inside the header */
    put32le(ram + 0x2C, 0xFFFFFFF0ul);
    CHECK_EQ_I(ld_dtb_swap(&E, 4096 + 512), 0);                          /* an end past the image */
    put32le(ram + 0x2C, 4096);
    CHECK_EQ_I(ld_dtb_swap(&E, 0x30), 0);                                /* too short to hold the header */
    E.dtb = 0;
    CHECK_EQ_I(ld_dtb_swap(&E, 777), 777);                               /* no tree to put in: left as it is */
}
#endif

#ifdef V90D_HT812
/* The HT812: board, tree for the mode of the Ethernet, flash chip, and the
 * way back to the original firmware in the other set. */
static uint8_t tree_rgmii[2500];
static void fresh_812(int set, const char *part, uint32_t reg)
{
    fresh(); install(set, 5000, 3); put_system(set, 300013, 2100, 9); E.fdt = set ? fdt_b : fdt_a;
    /* the original system in the other set */
    {
        uint32_t c = set ? LD_CORE_A : LD_CORE_B, b = set ? LD_BASE_A : LD_BASE_B;
        put_gs(c, 64 + 9000, 4); put_uimage(c + 0x200, "Linux-3.4.20", 0x40008000ul, 9000, 1);
        put_gs(b, 7000, 4);
    }
    memcpy(S.mem + LD_BOARD_OFF, part, 12);
    make_tree(tree_new, sizeof tree_new, 0x5A); make_tree(tree_rgmii, sizeof tree_rgmii, 0xA5);
    ld_pick_tree(&E, reg, tree_new, sizeof tree_new, tree_rgmii, sizeof tree_rgmii);
    keep();
}
static void test_ht812(void)
{
    static const char *const parts[] = { "9610005015B", "9610005015A" };
    uint32_t m, z = 300013; int set, i;
    for (i = 0; i < 2; i++) for (set = 0; set < 2; set++) {
        uint32_t core = set ? LD_CORE_B : LD_CORE_A;
        fresh_812(set, parts[i], 0x82);                                  /* RMII */
        ld_run(&E, &R);
        CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.tries, 1); CHECK(ram_is_swapped(set, z, sizeof tree_new));
        fresh_812(set, parts[i], 0x22);                                  /* RGMII */
        ld_run(&E, &R);
        CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.size, z + sizeof tree_rgmii); CHECK(memcmp(ram + z, tree_rgmii, sizeof tree_rgmii) == 0);
        CHECK(untouched_outside(core + LD_STATE_OFF, core + LD_STATE_OFF + 4)); CHECK_EQ_I((int)S.bad, 0);
        /* three starts nobody confirmed: the fourth gives up its own
         * header, and nothing of the other set has been written */
        for (m = 2; m <= LD_MAX_TRIES; m++) { qspisim_after_uboot(&S); ld_run(&E, &R); CHECK_EQ_I(R.action, LD_BOOT); }
        qspisim_after_uboot(&S); ld_run(&E, &R);
        CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_TRIES); CHECK_EQ_I(word(core) == 0, 1);
        CHECK(untouched_outside(core, core + LD_STATE_OFF + 4));
    }
    /* any other mode: nothing is started, back at the first start */
    for (m = 0; m < 8; m++) if (m != 1 && m != 4) {
        fresh_812(1, parts[0], m << 5 | 2);
        ld_run(&E, &R);
        CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_NOIMAGE); CHECK(gave_up(LD_CORE_B));
    }
    /* the MX25L12833F */
    fresh_812(1, parts[0], 0x22); S.id[0] = 0xC2; S.id[1] = 0x20; S.mx = 1; S.sr1 = 0x40;
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_BOOT); CHECK_EQ_I(R.tries, 1); CHECK_EQ_I((int)S.bad, 0);
    CHECK(untouched_outside(LD_CORE_B + LD_STATE_OFF, LD_CORE_B + LD_STATE_OFF + 4));
    /* the EN25QH128A, which is not carried: back at the first start, with
     * one sector of our own core erased and nothing else written */
    fresh_812(1, parts[0], 0x22); S.id[0] = 0x1C; S.id[1] = 0x70;
    ld_run(&E, &R);
    CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_FLASH); CHECK_EQ_I(word(LD_CORE_B) == 0xFFFFFFFFul, 1);
    CHECK(untouched_outside(LD_CORE_B, LD_CORE_B + QSPI_SECTOR)); CHECK_EQ_I((int)S.bad, 0);
    /* a board that is not in the list */
    fresh_812(1, "9610005040A", 0x22);
    ld_run(&E, &R); CHECK_EQ_I(R.action, LD_RESET); CHECK_EQ_I(R.why, LD_W_BOARD); CHECK_EQ_I(word(LD_CORE_B) == 0, 1);
}
#endif

int main(void)
{
#ifdef V90D_HT812
    test_ht812();
#endif
    test_pieces(); test_shared_tests(); test_boots(0); test_boots(1); test_three_starts_then_stock(); test_bad_image();
    test_other_hardware(); test_flash_trouble(); test_not_from_flash(); test_count_order();
#if LD_DTB_SWAP
    test_dtb_swap();
    T_REPORT("loader (DVF9919: RAM at 0x40000000, device tree swap)");
#else
    T_REPORT("loader");
#endif
}
