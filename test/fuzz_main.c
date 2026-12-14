/* The driver of the fuzz targets (ppp/fuzz, cfg/fuzz, srv/fuzz). Test
 * side only, never shipped. Each target is one LLVMFuzzerTestOneInput(),
 * the interface of libFuzzer, so the same file also builds with clang
 * -fsanitize=fuzzer where that runtime is installed (test/fuzz.mk picks
 * it then). This file is for everywhere else:
 *
 *   prog FILE|DIR ...
 *       replay: every file once (make fuzz-smoke). Built with any C99
 *       compiler, with or without the sanitizers.
 *
 *   prog -fuzz SECONDS CORPUS_DIR [SEED_DIR ...] [-max N] [-seed N]
 *       coverage guided, when built with -DFUZZ_GUIDED and the code under
 *       test with -fsanitize-coverage=trace-pc,trace-cmp (gcc or clang,
 *       this file itself without it) and -fsanitize=address,undefined.
 *       Inputs that reach a new edge, or an edge a new number of times
 *       (counted in the buckets 1, 2, 3, 4-7, 8-15, 16-31, 32-127, 128+),
 *       are kept in memory and in CORPUS_DIR; the operands of comparisons
 *       and of memcmp/strcmp and the like are offered back to the
 *       mutations, as libFuzzer does. A sanitizer report, a crash or an
 *       input that runs over 10 s writes the input to crash-HASH or
 *       timeout-HASH beside CORPUS_DIR and ends with status 1.
 *
 * Ours; written for this project. GPL-2.0-only like the rest. */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

#define FZ_FILE_MAX (1u << 20)

/* one run of the target on a copy of exactly n octets, so that the
 * sanitizers see a read past the end */
static void run_one(const uint8_t *d, size_t n)
{
    uint8_t *c = malloc(n ? n : 1);
    if (!c) { perror("malloc"); exit(2); }
    if (n) memcpy(c, d, n);
    LLVMFuzzerTestOneInput(c, n);
    free(c);
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    if (!f) return NULL;
    b = malloc(FZ_FILE_MAX);
    if (!b) { fclose(f); return NULL; }
    *n = fread(b, 1, FZ_FILE_MAX, f);
    fclose(f);
    return b;
}

/* every regular file of a path (a file or a directory, one level) */
typedef void (*file_fn)(const char *path, const uint8_t *d, size_t n, void *ctx);
static int each_file(const char *path, file_fn fn, void *ctx)
{
    struct stat st;
    int count = 0;
    if (stat(path, &st) != 0) return 0;
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);
        struct dirent *e;
        char p[4096];
        if (!dir) return 0;
        while ((e = readdir(dir)) != NULL) {
            if (e->d_name[0] == '.') continue;
            snprintf(p, sizeof p, "%s/%s", path, e->d_name);
            if (stat(p, &st) == 0 && S_ISREG(st.st_mode)) {
                size_t n;
                uint8_t *b = read_file(p, &n);
                if (b) { fn(p, b, n, ctx); free(b); count++; }
            }
        }
        closedir(dir);
    } else if (S_ISREG(st.st_mode)) {
        size_t n;
        uint8_t *b = read_file(path, &n);
        if (b) { fn(path, b, n, ctx); free(b); count++; }
    }
    return count;
}

static void replay_fn(const char *path, const uint8_t *d, size_t n, void *ctx)
{
    (void)path; (void)ctx;
    run_one(d, n);
}

static int replay(int argc, char **argv)
{
    int i, count = 0;
    for (i = 1; i < argc; i++) {
        int k = each_file(argv[i], replay_fn, NULL);
        if (!k) { fprintf(stderr, "%s: nothing to read\n", argv[i]); return 2; }
        count += k;
    }
    printf("%s: %d inputs ok\n", argv[0], count);
    return 0;
}

#ifndef FUZZ_GUIDED

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "-fuzz") == 0) {
        fprintf(stderr, "%s: built for replay only (FUZZ_GUIDED not defined)\n", argv[0]);
        return 2;
    }
    if (argc < 2) { fprintf(stderr, "usage: %s FILE|DIR ...\n", argv[0]); return 2; }
    return replay(argc, argv);
}

#else /* FUZZ_GUIDED */

#include <sanitizer/common_interface_defs.h>

/* ---- coverage ---- */
#define MAP_BITS 16
#define MAP_SIZE (1u << MAP_BITS)
static uint8_t cov_map[MAP_SIZE];       /* this run's edge counts */
static uint8_t cov_seen[MAP_SIZE];      /* buckets ever seen, one bit each */
static uintptr_t cov_prev;
static volatile int in_target;

static uintptr_t hash_pc(uintptr_t pc)
{
    pc ^= pc >> 17; pc *= 0xed5ad4bbu; pc ^= pc >> 11; pc *= 0xac4c1b51u; pc ^= pc >> 15;
    return pc;
}

void __sanitizer_cov_trace_pc(void);
void __sanitizer_cov_trace_pc(void)
{
    uintptr_t cur = hash_pc((uintptr_t)__builtin_return_address(0)) & (MAP_SIZE - 1);
    uint8_t *m = &cov_map[cur ^ cov_prev];
    if (*m != 255) (*m)++;
    cov_prev = cur >> 1;
}

/* ---- comparison operands: a ring the mutations draw from ---- */
#define TORC_N 512
typedef struct { uint64_t a, b; uint8_t w; } torc_t;
static torc_t torc[TORC_N];
static unsigned torc_at;
static void torc_add(uint64_t a, uint64_t b, uint8_t w)
{
    if (!in_target || a == b) return;
    torc[torc_at % TORC_N].a = a; torc[torc_at % TORC_N].b = b; torc[torc_at % TORC_N].w = w;
    torc_at++;
}

#define TOK_N 256
#define TOK_MAX 32
typedef struct { uint8_t d[TOK_MAX]; uint8_t n; } tok_t;
static tok_t tok[TOK_N];
static unsigned tok_at;
static void tok_add(const void *p, size_t n)
{
    if (!in_target || n < 2) return;
    if (n > TOK_MAX) n = TOK_MAX;
    memcpy(tok[tok_at % TOK_N].d, p, n);
    tok[tok_at % TOK_N].n = (uint8_t)n;
    tok_at++;
}

void __sanitizer_cov_trace_cmp1(uint8_t a, uint8_t b);
void __sanitizer_cov_trace_cmp2(uint16_t a, uint16_t b);
void __sanitizer_cov_trace_cmp4(uint32_t a, uint32_t b);
void __sanitizer_cov_trace_cmp8(uint64_t a, uint64_t b);
void __sanitizer_cov_trace_const_cmp1(uint8_t a, uint8_t b);
void __sanitizer_cov_trace_const_cmp2(uint16_t a, uint16_t b);
void __sanitizer_cov_trace_const_cmp4(uint32_t a, uint32_t b);
void __sanitizer_cov_trace_const_cmp8(uint64_t a, uint64_t b);
void __sanitizer_cov_trace_switch(uint64_t val, void *cases);
void __sanitizer_cov_trace_cmpf(float a, float b);
void __sanitizer_cov_trace_cmpd(double a, double b);
void __sanitizer_cov_trace_cmp1(uint8_t a, uint8_t b) { (void)a; (void)b; }
void __sanitizer_cov_trace_cmp2(uint16_t a, uint16_t b) { torc_add(a, b, 2); }
void __sanitizer_cov_trace_cmp4(uint32_t a, uint32_t b) { torc_add(a, b, 4); }
void __sanitizer_cov_trace_cmp8(uint64_t a, uint64_t b) { torc_add(a, b, 8); }
void __sanitizer_cov_trace_const_cmp1(uint8_t a, uint8_t b) { torc_add(a, b, 1); }
void __sanitizer_cov_trace_const_cmp2(uint16_t a, uint16_t b) { torc_add(a, b, 2); }
void __sanitizer_cov_trace_const_cmp4(uint32_t a, uint32_t b) { torc_add(a, b, 4); }
void __sanitizer_cov_trace_const_cmp8(uint64_t a, uint64_t b) { torc_add(a, b, 8); }
void __sanitizer_cov_trace_switch(uint64_t val, void *cases)
{
    const uint64_t *c = cases;          /* count, width in bits, the case values */
    uint64_t i;
    for (i = 0; i < c[0]; i++) torc_add(val, c[2 + i], (uint8_t)(c[1] / 8));
}
void __sanitizer_cov_trace_cmpf(float a, float b) { (void)a; (void)b; }
void __sanitizer_cov_trace_cmpd(double a, double b) { (void)a; (void)b; }

/* the sanitizers' runtime calls these from its memcmp, strcmp ... */
static size_t zlen(const char *s, size_t max) { size_t n = 0; while (n < max && s[n]) n++; return n; }
void __sanitizer_weak_hook_memcmp(void *pc, const void *s1, const void *s2, size_t n, int result)
{
    (void)pc;
    if (result) { tok_add(s1, n); tok_add(s2, n); }
}
void __sanitizer_weak_hook_strncmp(void *pc, const char *s1, const char *s2, size_t n, int result)
{
    (void)pc;
    if (result) { tok_add(s1, zlen(s1, n)); tok_add(s2, zlen(s2, n)); }
}
void __sanitizer_weak_hook_strcmp(void *pc, const char *s1, const char *s2, int result)
{
    (void)pc;
    if (result) { tok_add(s1, zlen(s1, TOK_MAX)); tok_add(s2, zlen(s2, TOK_MAX)); }
}
void __sanitizer_weak_hook_strncasecmp(void *pc, const char *s1, const char *s2, size_t n, int result)
{
    __sanitizer_weak_hook_strncmp(pc, s1, s2, n, result);
}
void __sanitizer_weak_hook_strcasecmp(void *pc, const char *s1, const char *s2, int result)
{
    __sanitizer_weak_hook_strcmp(pc, s1, s2, result);
}
void __sanitizer_weak_hook_strstr(void *pc, const char *s1, const char *s2, char *result)
{
    (void)pc; (void)s1; (void)result;
    tok_add(s2, zlen(s2, TOK_MAX));
}
void __sanitizer_weak_hook_strcasestr(void *pc, const char *s1, const char *s2, char *result)
{
    __sanitizer_weak_hook_strstr(pc, s1, s2, result);
}
void __sanitizer_weak_hook_memmem(void *pc, const void *s1, size_t n1, const void *s2, size_t n2, void *result)
{
    (void)pc; (void)s1; (void)n1; (void)result;
    tok_add(s2, n2);
}

const char *__asan_default_options(void);
const char *__asan_default_options(void) { return "abort_on_error=1:detect_leaks=0:handle_abort=1"; }

/* ---- the corpus ---- */
typedef struct { uint8_t *d; size_t n; } unit_t;
#define CORPUS_MAX 8192
static unit_t corpus[CORPUS_MAX];
static size_t n_corpus;
static size_t max_len = 4096;
static char corpus_dir[3000], out_dir[3000];

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (uint32_t)(rng >> 11);
}
static uint32_t below(uint32_t n) { return n ? rnd() % n : 0; }

static uint64_t fnv(const uint8_t *d, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ull;
    while (n--) { h ^= *d++; h *= 0x100000001b3ull; }
    return h;
}

static void write_unit(const char *dir, const char *prefix, const uint8_t *d, size_t n, char *path, size_t cap)
{
    int fd;
    snprintf(path, cap, "%s/%s%016llx", dir, prefix, (unsigned long long)fnv(d, n));
    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        size_t off = 0;
        while (off < n) { ssize_t w = write(fd, d + off, n - off); if (w <= 0) break; off += (size_t)w; }
        close(fd);
    }
}

/* the input being run, for the death callback and the timeout */
static const uint8_t *cur_d;
static size_t cur_n;

static void dump_current(const char *prefix)
{
    char path[3200];
    if (!cur_d) return;
    write_unit(out_dir, prefix, cur_d, cur_n, path, sizeof path);
    fprintf(stderr, "\n==fuzz== input written to %s (%zu octets)\n", path, cur_n);
}
static void on_death(void) { dump_current("crash-"); }
static void on_alarm(int sig)
{
    (void)sig;
    dump_current("timeout-");
    _exit(1);
}

static uint8_t bucket(uint8_t c)
{
    return c == 0 ? 0 : c == 1 ? 1 : c == 2 ? 2 : c == 3 ? 4 : c < 8 ? 8 : c < 16 ? 16 : c < 32 ? 32 : c < 128 ? 64 : 128;
}

static size_t edges;

/* run d[0..n): 1 if it showed something new */
static int run_guided(const uint8_t *d, size_t n)
{
    uint64_t *w = (uint64_t *)(void *)cov_map;
    size_t i;
    int fresh = 0;
    memset(cov_map, 0, sizeof cov_map);
    cov_prev = 0;
    cur_d = d; cur_n = n;
    alarm(10);
    in_target = 1;
    run_one(d, n);
    in_target = 0;
    alarm(0);
    for (i = 0; i < MAP_SIZE / 8; i++) {
        size_t j;
        if (!w[i]) continue;
        for (j = i * 8; j < i * 8 + 8; j++) {
            uint8_t b = bucket(cov_map[j]);
            if (b & ~cov_seen[j]) {
                if (!cov_seen[j]) edges++;
                cov_seen[j] |= b;
                fresh = 1;
            }
        }
    }
    return fresh;
}

static int add_unit(const uint8_t *d, size_t n, int save)
{
    char path[3200];
    if (n_corpus >= CORPUS_MAX) return 0;
    corpus[n_corpus].d = malloc(n ? n : 1);
    if (!corpus[n_corpus].d) return 0;
    memcpy(corpus[n_corpus].d, d, n);
    corpus[n_corpus].n = n;
    n_corpus++;
    if (save) write_unit(corpus_dir, "", d, n, path, sizeof path);
    return 1;
}

static void seed_fn(const char *path, const uint8_t *d, size_t n, void *ctx)
{
    (void)path; (void)ctx;
    if (n > max_len) n = max_len;
    if (run_guided(d, n)) add_unit(d, n, *(int *)ctx);
}

/* ---- mutations ---- */
static const int64_t interesting[] = { 0, 1, -1, 2, 16, 32, 64, 100, 127, 128, 255, 256, 512, 1000, 1024,
    1500, 4096, 32767, 32768, 65535, 65536, 0x7fffffff, -128, -32768 };

static size_t mutate_once(uint8_t *b, size_t n, size_t cap)
{
    uint32_t k = below(14);
    size_t at, len, i;
    switch (k) {
    case 0:     /* a bit */
        if (!n) break;
        b[below((uint32_t)n)] ^= (uint8_t)(1u << below(8));
        return n;
    case 1:     /* a byte */
        if (!n) break;
        b[below((uint32_t)n)] = (uint8_t)rnd();
        return n;
    case 2: {   /* an interesting value, 1, 2 or 4 octets, either order */
        int64_t v = interesting[below(sizeof interesting / sizeof interesting[0])];
        size_t w = (size_t)1 << below(3);
        int be = (int)below(2);
        if (n < w) break;
        at = below((uint32_t)(n - w + 1));
        for (i = 0; i < w; i++) b[at + i] = (uint8_t)((uint64_t)v >> (8 * (be ? w - 1 - i : i)));
        return n;
    }
    case 3:     /* a byte a little up or down */
        if (!n) break;
        at = below((uint32_t)n);
        b[at] = (uint8_t)(b[at] + (int)below(33) - 16);
        return n;
    case 4:     /* insert random octets */
        len = 1 + below(8);
        if (n + len > cap) break;
        at = below((uint32_t)n + 1);
        memmove(b + at + len, b + at, n - at);
        for (i = 0; i < len; i++) b[at + i] = (uint8_t)(below(4) ? rnd() : b[at ? at - 1 : 0]);
        return n + len;
    case 5:     /* delete a range */
        if (n < 2) break;
        at = below((uint32_t)n);
        len = 1 + below((uint32_t)(n - at < 16 ? n - at : 16));
        memmove(b + at, b + at + len, n - at - len);
        return n - len;
    case 6: {   /* copy a range over another place, or insert it */
        size_t from, to;
        if (n < 2) break;
        from = below((uint32_t)n);
        len = 1 + below((uint32_t)(n - from < 64 ? n - from : 64));
        if (below(2) && n + len <= cap) {
            uint8_t tmp[64];
            to = below((uint32_t)n + 1);
            memcpy(tmp, b + from, len);
            memmove(b + to + len, b + to, n - to);
            memcpy(b + to, tmp, len);
            return n + len;
        }
        to = below((uint32_t)(n - len + 1));
        memmove(b + to, b + from, len);
        return n;
    }
    case 7: {   /* splice with another unit */
        const unit_t *u;
        size_t from;
        if (!n_corpus) break;
        u = &corpus[below((uint32_t)n_corpus)];
        if (!u->n) break;
        from = below((uint32_t)u->n);
        len = 1 + below((uint32_t)(u->n - from));
        at = below((uint32_t)n + 1);
        if (below(2)) {         /* overwrite from at */
            if (at + len > cap) len = cap - at;
            memcpy(b + at, u->d + from, len);
            return at + len > n ? at + len : n;
        }
        if (n + len > cap) len = cap - n;
        memmove(b + at + len, b + at, n - at);
        memcpy(b + at, u->d + from, len);
        return n + len;
    }
    case 8: {   /* a comparison's operand: replace the other one where it stands, or put it in */
        const torc_t *t;
        uint8_t va[8], vb[8];
        size_t w;
        int be;
        if (!torc_at) break;
        t = &torc[below(torc_at < TORC_N ? torc_at : TORC_N)];
        w = t->w ? t->w : 1;
        if (w > 8) w = 8;
        be = (int)below(2);
        for (i = 0; i < w; i++) {
            va[i] = (uint8_t)(t->a >> (8 * (be ? w - 1 - i : i)));
            vb[i] = (uint8_t)(t->b >> (8 * (be ? w - 1 - i : i)));
        }
        if (below(2)) { uint8_t s[8]; memcpy(s, va, 8); memcpy(va, vb, 8); memcpy(vb, s, 8); }
        if (n >= w) {
            size_t start = below((uint32_t)n);
            for (i = 0; i + w <= n; i++) {
                size_t p = (start + i) % (n - w + 1);
                if (memcmp(b + p, va, w) == 0) { memcpy(b + p, vb, w); return n; }
            }
            if (below(2)) { at = below((uint32_t)(n - w + 1)); memcpy(b + at, vb, w); return n; }
        }
        if (n + w > cap) break;
        at = below((uint32_t)n + 1);
        memmove(b + at + w, b + at, n - at);
        memcpy(b + at, vb, w);
        return n + w;
    }
    case 9: {   /* a word from memcmp, strcmp and the like */
        const tok_t *t;
        if (!tok_at) break;
        t = &tok[below(tok_at < TOK_N ? tok_at : TOK_N)];
        if (below(2) && n >= t->n) {
            at = below((uint32_t)(n - t->n + 1));
            memcpy(b + at, t->d, t->n);
            return n;
        }
        if (n + t->n > cap) break;
        at = below((uint32_t)n + 1);
        memmove(b + at + t->n, b + at, n - at);
        memcpy(b + at, t->d, t->n);
        return n + t->n;
    }
    case 10: {  /* a decimal number in the text: another one */
        char num[24];
        size_t s, e, ln;
        long v;
        if (!n) break;
        s = below((uint32_t)n);
        while (s < n && (b[s] < '0' || b[s] > '9')) s++;
        if (s == n) break;
        e = s;
        while (e < n && b[e] >= '0' && b[e] <= '9') e++;
        switch (below(4)) {
        case 0: v = (long)interesting[below(sizeof interesting / sizeof interesting[0])]; break;
        case 1: v = (long)below(10); break;
        case 2: {   /* one to two up or down, away from the ends of a long */
            long d = (long)below(5) - 2;
            size_t q;
            for (v = 0, q = s; q < e; q++)      /* b is not a string: no strtol */
                v = v > (LONG_MAX - 9) / 10 ? LONG_MAX : v * 10 + (b[q] - '0');
            if ((d > 0 && v > LONG_MAX - d) || (d < 0 && v < LONG_MIN - d)) d = -d;
            v += d;
            break;
        }
        default: v = (long)rnd(); break;
        }
        ln = (size_t)snprintf(num, sizeof num, "%ld", v);
        if (n - (e - s) + ln > cap) break;
        memmove(b + s + ln, b + e, n - e);
        memcpy(b + s, num, ln);
        return n - (e - s) + ln;
    }
    case 11:    /* cut the end off */
        if (n < 2) break;
        return 1 + below((uint32_t)n - 1);
    case 12: {  /* a 16-bit field a little up or down (lengths) */
        unsigned v;
        if (n < 2) break;
        at = below((uint32_t)n - 1);
        if (below(2)) { v = (unsigned)(b[at] << 8 | b[at + 1]) + below(9) - 4; b[at] = (uint8_t)(v >> 8); b[at + 1] = (uint8_t)v; }
        else { v = (unsigned)(b[at + 1] << 8 | b[at]) + below(9) - 4; b[at + 1] = (uint8_t)(v >> 8); b[at] = (uint8_t)v; }
        return n;
    }
    default:    /* shuffle a few octets */
        if (n < 2) break;
        at = below((uint32_t)n - 1);
        len = 2 + below((uint32_t)(n - at - 1 < 7 ? n - at - 1 : 7));
        if (at + len > n) len = n - at;
        for (i = len - 1; i > 0; i--) {
            size_t j = below((uint32_t)i + 1);
            uint8_t t = b[at + i]; b[at + i] = b[at + j]; b[at + j] = t;
        }
        return n;
    }
    /* the mutation did not apply: at least change something */
    if (n < cap) { b[n] = (uint8_t)rnd(); return n + 1; }
    return n;
}

static int fuzz(int argc, char **argv)
{
    double seconds;
    uint8_t *buf;
    unsigned long long execs = 0;
    struct timespec t0, t;
    double elapsed = 0, last = 0;
    int i, save = 0, n_seed_dirs = 0;
    const char *seed_dirs[64];

    if (argc < 4) {
        fprintf(stderr, "usage: %s -fuzz SECONDS CORPUS_DIR [SEED_DIR ...] [-max N] [-seed N]\n", argv[0]);
        return 2;
    }
    seconds = atof(argv[2]);
    snprintf(corpus_dir, sizeof corpus_dir, "%s", argv[3]);
    snprintf(out_dir, sizeof out_dir, "%s", argv[3]);
    {   /* crashes go beside the corpus directory */
        char *slash = strrchr(out_dir, '/');
        if (slash) *slash = 0; else snprintf(out_dir, sizeof out_dir, ".");
    }
    mkdir(corpus_dir, 0755);
    rng ^= (uint64_t)time(NULL) * 0x9e3779b97f4a7c15ull ^ (uint64_t)getpid();
    for (i = 4; i < argc; i++) {
        if (strcmp(argv[i], "-max") == 0 && i + 1 < argc) max_len = (size_t)atol(argv[++i]);
        else if (strcmp(argv[i], "-seed") == 0 && i + 1 < argc) rng = (uint64_t)strtoull(argv[++i], NULL, 0) | 1;
        else if (n_seed_dirs < 64) seed_dirs[n_seed_dirs++] = argv[i];
    }
    if (max_len < 16) max_len = 16;
    buf = malloc(max_len);
    if (!buf) return 2;

    __sanitizer_set_death_callback(on_death);
    signal(SIGALRM, on_alarm);
    clock_gettime(CLOCK_MONOTONIC, &t0);

    /* what the corpus directory has from earlier runs, then the seeds */
    each_file(corpus_dir, seed_fn, &save);
    save = 1;
    for (i = 0; i < n_seed_dirs; i++) each_file(seed_dirs[i], seed_fn, &save);
    if (!n_corpus) { buf[0] = 0; add_unit(buf, 0, 0); run_guided(buf, 0); }
    printf("%s: start, %zu units, %zu edges, max %zu octets\n", argv[0], n_corpus, edges, max_len);
    fflush(stdout);

    for (;;) {
        const unit_t *u = &corpus[below((uint32_t)n_corpus)];
        size_t n = u->n > max_len ? max_len : u->n;
        int m, steps = 1 + (int)below(5);
        memcpy(buf, u->d, n);
        for (m = 0; m < steps; m++) n = mutate_once(buf, n, max_len);
        if (run_guided(buf, n)) add_unit(buf, n, 1);
        execs++;
        if ((execs & 255) == 0) {
            clock_gettime(CLOCK_MONOTONIC, &t);
            elapsed = (double)(t.tv_sec - t0.tv_sec) + (double)(t.tv_nsec - t0.tv_nsec) / 1e9;
            if (elapsed - last >= 30 || elapsed >= seconds) {
                printf("%s: #%llu %.0f s, %zu edges, %zu units, %.0f exec/s\n", argv[0], execs, elapsed,
                       edges, n_corpus, execs / (elapsed > 0 ? elapsed : 1));
                fflush(stdout);
                last = elapsed;
            }
            if (elapsed >= seconds) break;
        }
    }
    printf("%s: DONE %llu execs in %.0f s, %zu edges, %zu units, no crash\n", argv[0], execs, elapsed, edges, n_corpus);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "-fuzz") == 0) return fuzz(argc, argv);
    if (argc < 2) { fprintf(stderr, "usage: %s FILE|DIR ... | -fuzz SECONDS CORPUS [SEEDS ...]\n", argv[0]); return 2; }
    return replay(argc, argv);
}

#endif
