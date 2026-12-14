/* v90nv's CRC-32 (tools/nvimage.c, eight bits at a time) and the loader's
 * (loader/boot.c, four bits at a time) give the same answers: what v90nv
 * says the loader will find depends on it. Host only, no flash. */
#include <string.h>
#include "test.h"
#include "nv.h"

int main(void)
{
    static uint8_t buf[70000];
    uint32_t x = 12345, i, n, cut;
    const uint8_t *nine = (const uint8_t *)"123456789";

    CHECK(nv_crc32(nine, 9) == 0xCBF43926ul);
    CHECK(ld_crc32(0, nine, 9) == 0xCBF43926ul);
    CHECK(nv_crc32_more(nv_crc32_more(0, nine, 4), nine + 4, 5) == 0xCBF43926ul);
    CHECK(nv_crc32(nine, 0) == 0 && ld_crc32(0, nine, 0) == 0);
    for (i = 0; i < sizeof buf; i++) { x = x * 1103515245u + 12345u; buf[i] = (uint8_t)(x >> 16); }
    for (n = 0; n < 300; n++) CHECK(nv_crc32(buf + (n & 7), n) == ld_crc32(0, buf + (n & 7), n));
    for (n = 1000; n <= sizeof buf; n += 6999) {
        uint32_t whole = ld_crc32(0, buf, n);
        CHECK(nv_crc32(buf, n) == whole);
        for (cut = 0; cut <= n; cut += n / 7 + 1)
            CHECK(nv_crc32_more(ld_crc32(0, buf, cut), buf + cut, n - cut) == whole);
    }
    memset(buf, 0xFF, 4096);
    CHECK(nv_crc32(buf, 4096) == ld_crc32(0, buf, 4096));
    T_REPORT("test_nvcrc");
}
