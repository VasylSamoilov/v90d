/* The fax page's decoder (faxdec in ../cfg/page.h) against libv90mfax's: the
 * same octets must give the same rows, pixel by pixel, the same rows marked
 * as damaged, and the same end. Whole pages in MH, MR and MMR, and pages
 * damaged at every octet, cut off, or without their beginning. And its PDF
 * (faxpdf): one bits ahead of an MH or MR page are not in it, the rest is, and
 * an MMR page is there as it came.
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

/* the PDF's first image stream, its bits turned back */
static const char pdf_harness[] =
    "module.exports=function(faxdec,faxpdf){\n"
    "const b=require('fs').readFileSync(0);let o=0,n=0,bad=0;\n"
    "const num=()=>{o+=4;return b.readUInt32LE(o-4);};\n"
    "const turn=v=>{let r=0;for(let i=0;i<8;i++)r|=(v>>i&1)<<(7-i);return r;};\n"
    "const pdf=(k,u)=>{const f=Buffer.from(faxpdf([{w:1728,h:24,x:8031,y:7700,k:k,o:Array.from(u)}]));\n"
    " const m=/\\/Length (\\d+)>>stream\\n/.exec(f.toString('latin1')),a=m.index+m[0].length,e=a+Number(m[1]);\n"
    " if(f.toString('latin1',e,e+10)!=='\\nendstream')return [];return Array.from(f.subarray(a,e)).map(turn);};\n"
    "const rows=(k,u)=>{const r=[],d=faxdec(1728,k,(q,y,x)=>r.push([q.join(),y,x]));d.put(u);return JSON.stringify([r,d.end()]);};\n"
    "const bits=u=>{const r=[];for(const v of u)for(let i=0;i<8;i++)r.push(v>>i&1);return r;};\n"
    "const octets=z=>{const r=[];z.forEach((v,i)=>{if(!(i&7))r.push(0);r[i>>3]|=v<<(i&7);});return r;};\n"
    "const fail=(k,t)=>{bad++;console.log('  FAIL pdf '+['MH','MR','MMR'][k]+' '+t);};\n"
    "while(o<b.length){\n"
    " const k=num(),len=num(),u=Array.from(b.subarray(o,o+len)),z=bits(u);o+=len;\n"
    " for(const ones of [0,1,2,3,4,5,6,7,8,1001,9450]){\n"
    "  const page=octets(Array(ones).fill(1).concat(z)),got=pdf(k,page);n++;\n"
    "  if(k===2){if(got.join()!==page.join())fail(k,ones+' ones: not as it came');continue;}\n"
    "  const g=bits(got),at=g.indexOf(1);\n"
    "  if(at<11||at>18)fail(k,ones+' ones: the first one bit is bit '+at);\n"
    "  if(g.slice(at-11,at-11+z.length).join()!==z.join())fail(k,ones+' ones: other bits');\n"
    "  if(rows(k,got)!==rows(k,u))fail(k,ones+' ones: other rows');\n"
    " }\n"
    " const none=Array(300).fill(0x55);n++;if(pdf(k,none).join()!==none.join())fail(k,'without an EOL: not as it came');\n"
    "}\n"
    "console.log('faxpdf: '+n+' files, '+bad+' faults');process.exit(bad||!n?1:0);\n"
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

static char name[512];

/* a node process with this harness and the page's functions from js to end, its input in out */
static int node(const char *dir, const char *harness_js, const char *js, const char *end, const char *call)
{
    char cmd[600];
    FILE *f;
    snprintf(name, sizeof name, "%s/faxdec.js", dir);
    f = fopen(name, "w");
    CHECK(f != NULL);
    if (!f) return -1;
    fputs(harness_js, f);
    fwrite(js, 1, (size_t)(end - js), f);
    fputs(call, f);
    CHECK(fclose(f) == 0);
    snprintf(cmd, sizeof cmd, "node '%s'", name);
    fflush(stdout);
    out = popen(cmd, "w");
    CHECK(out != NULL);
    return out ? 0 : -1;
}

int main(int argc, char **argv)
{
    static uint8_t d[OCTETS], h[OCTETS];
    const char *js = strstr(PAGE_JS, "function faxdec("), *end = js ? strstr(js, "function faxpdf(") : NULL;
    const char *end2 = end ? strstr(end, "function save(") : NULL;
    const char *dir = argc > 1 ? argv[1] : ".";
    int c, st;

    CHECK(js && end && end2);
    if (!js || !end || !end2) T_REPORT("test_faxdec");
    if (system("node --version >/dev/null 2>&1") != 0) {
        puts("test_faxdec: SKIPPED, there is no node to run the page's script");
        return 0;
    }
    signal(SIGPIPE, SIG_IGN);
    if (node(dir, harness, js, end, "\nmodule.exports(faxdec);\n")) T_REPORT("test_faxdec");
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
    if (node(dir, pdf_harness, js, end2, "\nmodule.exports(faxdec,faxpdf);\n")) T_REPORT("test_faxdec");
    for (c = V90MFAX_MH; c <= V90MFAX_MMR; c++) {
        size_t n = page(c, d);
        num((uint32_t)c); num((uint32_t)n);
        fwrite(d, 1, n, out);
    }
    st = pclose(out);
    CHECK(st == 0);
    remove(name);
    T_REPORT("test_faxdec");
}
