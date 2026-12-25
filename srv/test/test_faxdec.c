/* The fax page's decoder (faxdec in ../cfg/page.h) against libv90mfax's: the
 * same octets must give the same rows, pixel by pixel, the same rows marked
 * as damaged, and the same end. Whole pages in MH, MR and MMR, and pages
 * damaged at every octet, cut off, or without their beginning.
 *
 * The library's side runs here and goes to a node process that runs the
 * script. Without node there is nothing to run it: the test says so and
 * passes. */
#include <v90mfax.h>
#include "../../cfg/page.h"
#include "../../test/test.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 1728
#define ROWS 24
#define OCTETS 16384

static const char harness[] =
    "module.exports=function(faxdec){\n"
    "const b=require('fs').readFileSync(0);let o=0,n=0,bad=0;\n"
    "const num=()=>{o+=4;return b.readUInt32LE(o-4);};\n"
    "while(o<b.length){\n"
    " const w=num(),k=num(),kind=num(),at=num(),len=num(),u=b.subarray(o,o+len);o+=len;\n"
    " const whole=num(),rows=num(),got=[];\n"
    " const row=(r,y,x)=>{const p=new Uint8Array(w>>3);\n"
    "  for(let i=0;i<r.length;i+=2)for(let q=r[i],e=i+1<r.length?r[i+1]:w;q<e;q++)p[q>>3]|=128>>(q&7);\n"
    "  let h=2166136261;for(const v of p)h=Math.imul(h^v,16777619)>>>0;got.push([x?1:0,h,y]);};\n"
    " const d=faxdec(w,k,row);\n"
    " for(let i=0,s=1;i<len;i+=s,s=s%89+7)d.put(u.subarray(i,i+s));\n"
    " d.end();const e=d.end();let why='',marks=0;\n"
    " for(let i=0;i<rows;i++){const m=num(),h=num();marks+=m;\n"
    "  if(!why&&(!got[i]||got[i][0]!==m||got[i][1]!==h||got[i][2]!==i))why='row '+i+(got[i]?got[i][0]!==m?' mark':' pixels':' missing');}\n"
    " if(!why&&(got.length!==rows||e.rows!==rows||e.bad!==marks||(e.ended?1:0)!==whole))why='end: rows '+e.rows+' for '+rows+', bad '+e.bad+' for '+marks+', ended '+e.ended;\n"
    " n++;if(why&&bad++<20)console.log('  FAIL '+['MH','MR','MMR'][k]+' damage '+kind+' at '+at+': '+why);\n"
    "}\n"
    "console.log('faxdec: '+n+' pages compared, '+bad+' differ');process.exit(bad||!n?1:0);\n"
    "};\n";

static FILE *out;
static struct { uint32_t bad, hash; } rows[OCTETS * 8];
static uint32_t nrows;

static void num(uint32_t v)
{
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    fwrite(b, 1, 4, out);
}

static void on_row(void *user, const uint8_t *row, int bad)
{
    uint32_t h = 2166136261u;
    int i;
    (void)user;
    for (i = 0; i < W / 8; i++) h = (h ^ row[i]) * 16777619u;
    if (nrows < sizeof rows / sizeof *rows) { rows[nrows].bad = bad != 0; rows[nrows].hash = h; }
    nrows++;
}

/* one page as the library has it; kind and at only name it in a message */
static void one(int coding, uint32_t kind, uint32_t at, const uint8_t *d, size_t n)
{
    static v90mfax_dec_t *dec;
    uint32_t i;
    int whole;
    if (!dec) dec = malloc(v90mfax_dec_size());
    nrows = 0;
    CHECK(dec && v90mfax_dec_init(dec, coding, W, on_row, NULL) == V90MFAX_OK);
    whole = v90mfax_dec_write(dec, d, n);
    v90mfax_dec_end(dec, NULL);
    CHECK(nrows <= sizeof rows / sizeof *rows);
    num(W); num((uint32_t)coding); num(kind); num(at); num((uint32_t)n);
    fwrite(d, 1, n, out);
    num((uint32_t)whole); num(nrows);
    for (i = 0; i < nrows; i++) { num(rows[i].bad); num(rows[i].hash); }
}

static uint32_t seed = 1;
static uint32_t rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 16; }

/* a page: empty rows, rows that start and end black, rows like the one
 * above them with an edge moved, and new ones */
static size_t page(int coding, uint8_t *d)
{
    v90mfax_enc_t *e = v90mfax_enc_create(coding, W, 7700);
    uint8_t row[W / 8];
    size_t n = 0;
    int y, i;
    CHECK(e != NULL);
    memset(row, 0, sizeof row);
    for (y = 0; y < ROWS; y++) {
        if (y % 8 == 0) memset(row, 0, sizeof row);
        else if (y % 8 == 1) for (i = 0; i < 9; i++) row[rnd() % sizeof row] = (uint8_t)rnd();
        else if (y % 8 == 5) { row[0] |= 0xC0; row[sizeof row - 1] |= 0x0F; }
        else row[rnd() % sizeof row] ^= (uint8_t)(1u << rnd() % 8);
        n += (size_t)v90mfax_enc_row(e, row, d + n, OCTETS - n);
    }
    n += (size_t)v90mfax_enc_end(e, d + n, OCTETS - n);
    v90mfax_enc_destroy(e);
    return n;
}

int main(int argc, char **argv)
{
    static uint8_t d[OCTETS], h[OCTETS];
    const char *js = strstr(PAGE_JS, "function faxdec("), *end = js ? strstr(js, "function faxpdf(") : NULL;
    const char *dir = argc > 1 ? argv[1] : ".";
    char name[512], cmd[600];
    int c, st;
    FILE *f;

    CHECK(js && end);
    if (!js || !end) T_REPORT("test_faxdec");
    if (system("node --version >/dev/null 2>&1") != 0) {
        puts("test_faxdec: SKIPPED, there is no node to run the page's script");
        return 0;
    }
    snprintf(name, sizeof name, "%s/faxdec.js", dir);
    f = fopen(name, "w");
    CHECK(f != NULL);
    if (!f) T_REPORT("test_faxdec");
    fwrite(harness, 1, sizeof harness - 1, f);
    fwrite(js, 1, (size_t)(end - js), f);
    fputs("\nmodule.exports(faxdec);\n", f);
    CHECK(fclose(f) == 0);

    signal(SIGPIPE, SIG_IGN);
    snprintf(cmd, sizeof cmd, "node '%s'", name);
    fflush(stdout);
    out = popen(cmd, "w");
    CHECK(out != NULL);
    if (!out) T_REPORT("test_faxdec");
    for (c = V90MFAX_MH; c <= V90MFAX_MMR; c++) {
        static const uint8_t flip[] = { 0x5A, 0xFF, 0x01, 0x80 };
        size_t n = page(c, d), i, k;
        CHECK(n > 200 && n < OCTETS);
        one(c, 0, 0, d, n);
        for (i = 0; i < n; i++) {
            for (k = 0; k < sizeof flip; k++) {
                d[i] ^= flip[k];
                one(c, flip[k], (uint32_t)i, d, n);
                d[i] ^= flip[k];
            }
            /* five octets of zeros or of ones, an EOL among them or a false one made */
            for (k = 0; k < 2; k++) {
                memcpy(h, d, n);
                memset(h + i, k ? 0xFF : 0, n - i < 5 ? n - i : 5);
                one(c, 1000 + (uint32_t)k, (uint32_t)i, h, n);
            }
            one(c, 2000, (uint32_t)i, d, i);            /* cut off */
            one(c, 2001, (uint32_t)i, d + i, n - i);    /* its beginning lost */
        }
        /* no page at all */
        for (i = 0; i < 200; i++) {
            for (k = 0; k < 300; k++) h[k] = (uint8_t)(rnd() & (i & 1 ? rnd() : 0xFFu));
            one(c, 3000, (uint32_t)i, h, 300);
        }
    }
    st = pclose(out);
    CHECK(st == 0);
    remove(name);
    T_REPORT("test_faxdec");
}
