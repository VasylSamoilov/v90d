/* No block of a line is answered late while the daemon looks after the line
 * chip's receive filter (wideband.c), in private namespaces (run through
 * `unshare -Urnm`, see the Makefile): v90d with a socket pair as each
 * telephone line, and the line driver's slic and slic2 attributes played by
 * files. This program traces the daemon with ptrace() and is the driver: a
 * request takes DRIVER blocks of the line's time. One that waits for its end
 * holds the daemon in its write() for as long, and the blocks that arrive
 * meanwhile are late; one that begins with + is answered in the file later.
 *
 *   ns_late PATH-TO-v90d SCRATCH-DIR */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <linux/ptrace.h>
#include "test.h"
#include "config.h"
#include "rxband.h"

#define BLK     80
#define LINES   2
#define DRIVER  2               /* blocks a request takes: 20 ms */
#define BLOCKS  2600            /* the filter is looked at again after 1000 */
#define DRIVERS "/sys/bus/platform/drivers"
#define PART    DRIVERS "/v90line/line"

/* shared between the process that feeds the lines and the driver */
static struct shared {
    volatile int blocks;        /* sent to the lines so far */
    volatile int held;          /* blocks for which the daemon is still held */
    volatile int asked, writes, late, worst, done, dead, calls;
} *sh;

static uint32_t ram[LINES][RXBAND_WORDS];
static struct { int due, on; char text[64]; } answer[LINES];

static const char *part_path(int p) { return p ? PART "/slic2" : PART "/slic"; }
static void put(int p, const char *t)
{
    int fd = open(part_path(p), O_WRONLY | O_TRUNC);
    CHECK(fd >= 0 && write(fd, t, strlen(t)) == (ssize_t)strlen(t));
    if (fd >= 0) close(fd);
}

/* ---- the lines ---- */

/* One block to every line, then their answers. A daemon that is held gives
 * none: the block is late and the next one is sent. call: line 2 is off hook
 * from the time the filter is being written */
static void feeder(const int *fd, int call)
{
    int owed[LINES] = { 0, 0 }, p, b;
    for (b = 0; b < BLOCKS && !sh->dead; b++) {
        uint8_t o[1 + BLK], in[BLK];
        memset(o + 1, 0xFF, BLK);
        for (p = LINES - 1; p >= 0; p--) {
            o[0] = p == 1 && call && sh->writes >= 3;
            if (o[0]) sh->calls++;
            if (write(fd[p], o, sizeof o) != (ssize_t)sizeof o) sh->dead = 1;
            owed[p]++;
        }
        sh->blocks++;
        while ((owed[0] || owed[1]) && !sh->dead) {
            struct pollfd q[LINES];
            for (p = 0; p < LINES; p++) { q[p].fd = owed[p] ? fd[p] : -1; q[p].events = POLLIN; q[p].revents = 0; }
            if (poll(q, LINES, 1) == 0) {
                if (sh->held <= 0) continue;
                if (owed[0] > sh->worst) sh->worst = owed[0];
                sh->late++; sh->held--;
                break;
            }
            for (p = 0; p < LINES; p++) {
                if (!(q[p].revents & (POLLIN | POLLHUP))) continue;
                if (recv(fd[p], in, sizeof in, MSG_WAITALL) != (ssize_t)sizeof in) sh->dead = 1;
                owed[p]--;
            }
        }
    }
    sh->done = 1;
}

/* ---- the driver ---- */

/* the line whose attribute descriptor fd of the daemon is, or -1 */
static int part_of(pid_t d, int fd)
{
    char l[64], t[200]; ssize_t n; int p;
    snprintf(l, sizeof l, "/proc/%d/fd/%d", (int)d, fd);
    n = readlink(l, t, sizeof t - 1);
    if (n < 0) return -1;
    t[n] = 0;
    for (p = 0; p < LINES; p++) if (strcmp(t, part_path(p)) == 0) return p;
    return -1;
}

static void request(int p, const char *t)
{
    struct timespec nap = { 0, 200000L };
    unsigned a, v = 0; char op; int queued = t[0] == '+';
    if (sscanf(t + queued, "%c %u %x", &op, &a, &v) < 2) { CHECK(0); return; }
    CHECK(a >= RXBAND_BASE && a < RXBAND_BASE + RXBAND_WORDS);
    if (a < RXBAND_BASE || a >= RXBAND_BASE + RXBAND_WORDS) return;
    sh->asked++;
    if (op == 'w') { ram[p][a - RXBAND_BASE] = v; sh->writes++; }
    snprintf(answer[p].text, sizeof answer[p].text, "ram %4u = %08x\n", a, (unsigned)ram[p][a - RXBAND_BASE]);
    if (queued) { put(p, ""); answer[p].due = sh->blocks + DRIVER; answer[p].on = 1; return; }
    sh->held = DRIVER;
    while (sh->held > 0 && !sh->done && !sh->dead) nanosleep(&nap, NULL);
    put(p, answer[p].text);
}

static void run(const char *prog, const char *dir, const char *what, const cfg_t *c, int call)
{
    char log[300], conf[300], err[CFG_ERR_MAX], t[64] = ""; const char *argv[60];
    int n = 0, sv[LINES][2], fd[LINES], i, p, st, part = -1; pid_t d, f; struct rlimit lim;
    memset(sh, 0, sizeof *sh); memset(answer, 0, sizeof answer);
    for (p = 0; p < LINES; p++) { memcpy(ram[p], rxband_filter[0], sizeof ram[p]); put(p, ""); }
    snprintf(conf, sizeof conf, "%s/ns_late.conf", dir);
    snprintf(log, sizeof log, "%s/ns_late.log", dir);
    CHECK_EQ_I(cfg_save(c, conf, err, sizeof err), CFG_OK);
    for (i = 0; i < LINES; i++) CHECK_EQ_I(socketpair(AF_UNIX, SOCK_STREAM, 0, sv[i]), 0);
    argv[n++] = "v90d"; argv[n++] = "-c"; argv[n++] = conf; argv[n++] = "-l"; argv[n++] = "fd:30"; argv[n++] = "-l"; argv[n++] = "fd:31";
    argv[n++] = "-i"; argv[n++] = "lo"; argv[n++] = "-N"; argv[n++] = "/bin/false";
    argv[n++] = "-A"; argv[n++] = ""; argv[n++] = "-D"; argv[n++] = ""; argv[n++] = "-O"; argv[n++] = "";
    argv[n++] = "-b"; argv[n++] = ""; argv[n++] = "-f"; argv[n++] = ""; argv[n++] = "-z"; argv[n++] = ""; argv[n++] = "-u"; argv[n++] = "";
    argv[n++] = "-B"; argv[n++] = "/dev/null"; argv[n++] = "-F"; argv[n++] = "/dev/null"; argv[n] = NULL;
    d = fork();
    if (d == 0) {
        for (i = 0; i < LINES; i++) { close(sv[i][0]); dup2(sv[i][1], 30 + i); close(sv[i][1]); }
        /* an ordinary user may lock less memory than the daemon needs: it runs unlocked */
        lim.rlim_cur = lim.rlim_max = 0; (void)setrlimit(RLIMIT_MEMLOCK, &lim);
        i = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0600); dup2(i, 2); close(i);
        ptrace(PTRACE_TRACEME, 0, NULL, NULL);
        execv(prog, (char *const *)(void *)argv);
        _exit(127);
    }
    f = fork();
    if (f == 0) {
        for (i = 0; i < LINES; i++) { close(sv[i][1]); fd[i] = sv[i][0]; }
        signal(SIGPIPE, SIG_IGN);
        feeder(fd, call);
        _exit(0);
    }
    for (i = 0; i < LINES; i++) { close(sv[i][0]); close(sv[i][1]); }
    CHECK(waitpid(d, &st, 0) == d && WIFSTOPPED(st));
    ptrace(PTRACE_SETOPTIONS, d, NULL, (void *)(long)(PTRACE_O_TRACESYSGOOD | PTRACE_O_EXITKILL));
    ptrace(PTRACE_SYSCALL, d, NULL, NULL);
    /* the lines closed by the feeder's end stop the daemon */
    while (waitpid(d, &st, 0) == d && WIFSTOPPED(st)) {
        int sig = WSTOPSIG(st);
        for (p = 0; p < LINES; p++) if (answer[p].on && sh->blocks >= answer[p].due) { answer[p].on = 0; put(p, answer[p].text); }
        if (sig == (SIGTRAP | 0x80)) {
            struct ptrace_syscall_info si;
            sig = 0;
            if (ptrace(PTRACE_GET_SYSCALL_INFO, d, (void *)sizeof si, &si) > 0) {
                if (si.op == PTRACE_SYSCALL_INFO_ENTRY) {
                    part = -1;
                    if (si.entry.nr == SYS_write && si.entry.args[2] < sizeof t && (part = part_of(d, (int)si.entry.args[0])) >= 0) {
                        struct iovec to = { t, si.entry.args[2] }, from = { (void *)(uintptr_t)si.entry.args[1], si.entry.args[2] };
                        memset(t, 0, sizeof t);
                        CHECK(process_vm_readv(d, &to, 1, &from, 1, 0) > 0);
                    }
                } else if (si.op == PTRACE_SYSCALL_INFO_EXIT && part >= 0) { request(part, t); part = -1; }
            }
        } else if (sig == SIGTRAP) sig = 0;
        ptrace(PTRACE_SYSCALL, d, NULL, (void *)(long)sig);
    }
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    CHECK(waitpid(f, &st, 0) == f && sh->done && !sh->dead);
    printf("  %-44s %d requests to the line driver, %d blocks late, at most %d behind\n", what, sh->asked, sh->late, sh->worst);
    CHECK(sh->writes == LINES * RXBAND_WORDS);
    CHECK(sh->asked >= (call ? 2 : 3) * LINES * RXBAND_WORDS);  /* read, written, and on hook read back */
    if (call) CHECK(sh->calls > 1000);
    for (p = 0; p < LINES; p++) CHECK(memcmp(ram[p], rxband_filter[1], sizeof ram[p]) == 0);
    CHECK_EQ_I(sh->late, 0);
    unlink(conf); unlink(log);
}

int main(int argc, char **argv)
{
    static cfg_t c; int s; struct ifreq ifr;
    if (argc < 3) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    s = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&ifr, 0, sizeof ifr); strcpy(ifr.ifr_name, "lo");
    ioctl(s, SIOCGIFFLAGS, &ifr); ifr.ifr_flags |= IFF_UP;
    CHECK_EQ_I(ioctl(s, SIOCSIFFLAGS, &ifr), 0);
    close(s);
    CHECK_EQ_I(mount("none", "/", NULL, MS_REC | MS_PRIVATE, NULL), 0);
    CHECK_EQ_I(mount("late", DRIVERS, "tmpfs", 0, NULL), 0);
    CHECK(mkdir(DRIVERS "/v90line", 0755) == 0 && mkdir(PART, 0755) == 0);
    CHECK(close(open(part_path(0), O_CREAT | O_WRONLY, 0644)) == 0 && close(open(part_path(1), O_CREAT | O_WRONLY, 0644)) == 0);
    if (t_fails) return 1;
    sh = mmap(NULL, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    CHECK(sh != MAP_FAILED);

    cfg_default(&c);
    c.status_port = 8080; c.opts |= CFG_OPT(CFG_OPT_WIDE_BAND); c.port2.opts = c.opts;
    run(argv[1], argv[2], "both lines on hook", &c, 0);
    run(argv[1], argv[2], "line 2 off hook while the filter is written", &c, 1);
    T_REPORT("ns_late");
}
