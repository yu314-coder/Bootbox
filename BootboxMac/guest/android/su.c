// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Bootbox contributors
//
// su for the Mac app's Android, which is rooted. A setuid program would not do: Android starts apps without the right
// to any capability, so uid 0 would be root in name only. Instead a daemon started by init ("su --daemon") runs the
// commands, and this same program is the client that hands it the command, the descriptors and the terminal.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <linux/vm_sockets.h>

#define MAX_DATA (1 << 20)
#define LINE_PORT 7003                                      /* where the Mac app's terminal windows call */
static const char NAME[] = "\0bootbox-su";                  /* abstract: apps reach it from any mount namespace */

struct request { uint32_t uid, argc, envc, size, tty; };    /* then size bytes: directory, arguments, environment */

static int all(int fd, void *p, size_t n, int out) {
    for (char *b = p; n;) {
        ssize_t r = out ? write(fd, b, n) : read(fd, b, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        b += r; n -= (size_t)r;
    }
    return 0;
}

static int address(struct sockaddr_un *a) {
    memset(a, 0, sizeof *a); a->sun_family = AF_UNIX; memcpy(a->sun_path, NAME, sizeof NAME - 1);
    return (int)(offsetof(struct sockaddr_un, sun_path) + sizeof NAME - 1);
}

static int send_fds(int s, const int *fds, int n) {
    char mark = 1, ctl[CMSG_SPACE(3 * sizeof(int))] = {0};
    struct iovec v = {&mark, 1};
    struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = CMSG_SPACE((size_t)n * sizeof(int))};
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN((size_t)n * sizeof(int));
    memcpy(CMSG_DATA(c), fds, (size_t)n * sizeof(int));
    return sendmsg(s, &m, MSG_NOSIGNAL) == 1 ? 0 : -1;
}

static int get_fds(int s, int *fds, int n) {
    char mark, ctl[CMSG_SPACE(3 * sizeof(int))] = {0};
    struct iovec v = {&mark, 1};
    struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl};
    ssize_t r;
    do r = recvmsg(s, &m, MSG_CMSG_CLOEXEC); while (r < 0 && errno == EINTR);
    struct cmsghdr *c = r == 1 ? CMSG_FIRSTHDR(&m) : NULL;
    if (!c || c->cmsg_type != SCM_RIGHTS || c->cmsg_len != CMSG_LEN((size_t)n * sizeof(int))) return -1;
    memcpy(fds, CMSG_DATA(c), (size_t)n * sizeof(int));
    return 0;
}

/* ---- daemon ---- */

static void serve(int s) {
    struct request q; int fds[3], master = -1;
    if (all(s, &q, sizeof q, 0) || q.size > MAX_DATA || q.argc < 1 || q.argc > 4096 || q.envc > 4096) _exit(1);
    char *data = calloc(1, q.size + 1), **argv = calloc(q.argc + 1, sizeof *argv), **envp = calloc(q.envc + 8, sizeof *envp);
    if (!data || !argv || !envp || all(s, data, q.size, 0)) _exit(1);
    char *p = data, *end = data + q.size, *dir = p; uint32_t envc = 0;
    p += strlen(p) + 1;
    for (uint32_t i = 0; i < q.argc; i++) { if (p >= end) _exit(1); argv[i] = p; p += strlen(p) + 1; }
    for (uint32_t i = 0; i < q.envc && p < end; i++, p += strlen(p) + 1)
        if (strncmp(p, "LD_", 3) && strncmp(p, "HOME=", 5) && strncmp(p, "USER=", 5) && strncmp(p, "LOGNAME=", 8) &&
            strncmp(p, "SHELL=", 6) && strncmp(p, "PATH=", 5)) envp[envc++] = p;
    envp[envc++] = "PATH=/product/bin:/apex/com.android.runtime/bin:/apex/com.android.art/bin:/system_ext/bin:/system/bin:/system/xbin:/odm/bin:/vendor/bin:/vendor/xbin";
    envp[envc++] = "SHELL=/system/bin/sh"; envp[envc++] = "HOME=/data";
    envp[envc++] = q.uid ? "USER=shell" : "USER=root"; envp[envc++] = q.uid ? "LOGNAME=shell" : "LOGNAME=root";

    if (q.tty) {                                            /* a terminal of its own; the client carries the text over */
        char name[64]; int zero = 0; unsigned n;
        master = open("/dev/ptmx", O_RDWR | O_NOCTTY | O_CLOEXEC);
        if (master < 0 || ioctl(master, TIOCSPTLCK, &zero) || ioctl(master, TIOCGPTN, &n) || send_fds(s, &master, 1)) _exit(1);
        snprintf(name, sizeof name, "/dev/pts/%u", n);
        fds[0] = open(name, O_RDWR | O_NOCTTY); fds[1] = dup(fds[0]); fds[2] = dup(fds[0]);
        if (fds[0] < 0) _exit(1);
    } else if (get_fds(s, fds, 3)) _exit(1);

    pid_t child = fork();
    if (child == 0) {
        setsid();
        if (q.tty) ioctl(fds[0], TIOCSCTTY, 0);
        for (int i = 0; i < 3; i++) fds[i] = fcntl(fds[i], F_DUPFD, 3);     /* clear of 0-2 before they are filled */
        for (int i = 0; i < 3; i++) dup2(fds[i], i);
        for (int i = 3; i < 64; i++) close(i);
        signal(SIGPIPE, SIG_DFL); signal(SIGCHLD, SIG_DFL);
        if (chdir(dir) && chdir("/")) _exit(1);
        gid_t shell_groups[] = {1004, 1007, 1011, 1015, 1028, 3001, 3002, 3003, 3006};
        if (q.uid == 2000 ? setgroups(9, shell_groups) : setgroups(0, NULL)) _exit(1);
        if (setresgid(q.uid, q.uid, q.uid) || setresuid(q.uid, q.uid, q.uid)) _exit(1);
        execvpe(argv[0], argv, envp);
        dprintf(2, "su: %s: %s\n", argv[0], strerror(errno));
        _exit(errno == ENOENT ? 127 : 126);
    }
    for (int i = 0; i < 3; i++) close(fds[i]);
    if (master >= 0) close(master);
    /* until the command ends; when the client goes away first, so does the command */
    int status = 0; int32_t code = 255;
    while (child > 0) {
        if (waitpid(child, &status, WNOHANG) == child) { code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status); break; }
        struct pollfd f = {s, POLLIN, 0};
        if (poll(&f, 1, 20) > 0) { kill(-child, SIGHUP); kill(-child, SIGCONT); _exit(0); }
    }
    all(s, &code, sizeof code, 1);
    _exit(0);
}

/* A terminal without a terminal: "su --line" takes frames on its input - a kind (0 text, 1 size), a length of two bytes, and
 * that many bytes - and writes what the shell writes. The Terminal app runs it, and each window of the Mac app's gets one. */
static void mac_lines(const char *self) {
    struct sockaddr_vm a = {.svm_family = AF_VSOCK, .svm_cid = VMADDR_CID_ANY, .svm_port = LINE_PORT}, p; socklen_t n;
    int l = socket(AF_VSOCK, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 8)) _exit(0);      /* no such device: no windows */
    for (;;) {
        n = sizeof p; int s = accept4(l, (struct sockaddr *)&p, &n, SOCK_CLOEXEC);
        if (s < 0) { if (errno != EINTR) usleep(100000); continue; }
        if (p.svm_cid == VMADDR_CID_HOST && fork() == 0) {
            dup2(s, 0); dup2(s, 1); dup2(s, 2);
            execl(self, "su", "--line", (char *)NULL); _exit(1);
        }
        close(s);
    }
}

static int daemon_main(void) {
    struct sockaddr_un a; int len = address(&a), l = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (geteuid() || bind(l, (struct sockaddr *)&a, (socklen_t)len) || listen(l, 32)) { perror("su: daemon"); return 1; }
    signal(SIGCHLD, SIG_IGN); signal(SIGPIPE, SIG_IGN); umask(022);
    if (fork() == 0) { close(l); mac_lines("/proc/self/exe"); }
    for (;;) {
        int s = accept4(l, NULL, NULL, SOCK_CLOEXEC);
        if (s < 0) { if (errno != EINTR) usleep(100000); continue; }
        if (fork() == 0) { close(l); signal(SIGCHLD, SIG_DFL); serve(s); }
        close(s);
    }
}

/* ---- client ---- */

static struct termios saved;
static volatile sig_atomic_t resized = 1;
static void on_resize(int n) { (void)n; resized = 1; }
static void restore(void) { tcsetattr(0, TCSAFLUSH, &saved); }

static int terminal(int s) {
    int master;
    if (get_fds(s, &master, 1)) return 1;
    tcgetattr(0, &saved); atexit(restore);
    struct termios raw = saved; cfmakeraw(&raw); tcsetattr(0, TCSAFLUSH, &raw);
    struct sigaction sa = {.sa_handler = on_resize}; sigaction(SIGWINCH, &sa, NULL);
    struct pollfd f[2] = {{0, POLLIN, 0}, {master, POLLIN, 0}};
    char b[4096]; ssize_t n;
    for (;;) {
        if (resized) { struct winsize w; resized = 0; if (!ioctl(0, TIOCGWINSZ, &w)) ioctl(master, TIOCSWINSZ, &w); }
        if (poll(f, 2, -1) < 0) { if (errno == EINTR) continue; break; }
        if (f[1].revents) { n = read(master, b, sizeof b); if (n <= 0) break; if (all(1, b, (size_t)n, 1)) break; }
        if (f[0].revents) { n = read(0, b, sizeof b); if (n <= 0) f[0].fd = -1; else if (all(master, b, (size_t)n, 1)) break; }
    }
    return 0;
}

static int framed(int s) {
    int master;
    if (get_fds(s, &master, 1)) return 1;
    struct pollfd f[2] = {{0, POLLIN, 0}, {master, POLLIN, 0}};
    unsigned char b[65536], h[3]; ssize_t n;
    while (poll(f, 2, -1) >= 0 || errno == EINTR) {
        if (f[1].revents) { n = read(master, b, 16384); if (n <= 0 || all(1, b, (size_t)n, 1)) break; }
        if (f[0].revents) {
            size_t l;
            if (all(0, h, 3, 0) || (l = h[1] | (size_t)h[2] << 8, all(0, b, l, 0))) break;
            if (h[0] == 0) { if (all(master, b, l, 1)) break; }
            else if (h[0] == 1 && l == 4) {
                struct winsize w = {.ws_col = (unsigned short)(b[0] | b[1] << 8), .ws_row = (unsigned short)(b[2] | b[3] << 8)};
                ioctl(master, TIOCSWINSZ, &w);
            }
        }
    }
    return 0;
}

static int user(const char *n, uint32_t *uid) {
    static const struct { const char *name; uint32_t uid; } known[] = {{"root", 0}, {"shell", 2000}, {"system", 1000}};
    for (int i = 0; i < 3; i++) if (!strcmp(n, known[i].name)) { *uid = known[i].uid; return 0; }
    char *end; unsigned long v = strtoul(n, &end, 10);
    if (!*n || *end) return -1;
    *uid = (uint32_t)v; return 0;
}

static void add(char *d, size_t *n, const char *s) {
    size_t l = strlen(s) + 1;
    if (*n + l > MAX_DATA) { fprintf(stderr, "su: the command is too long\n"); exit(1); }
    memcpy(d + *n, s, l); *n += l;
}

int main(int argc, char **argv) {
    const char *shell = "/system/bin/sh"; char *command = NULL, **run = NULL; int runs = 0, login = 0, named = 0, line_mode = 0; uint32_t uid = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--daemon")) return daemon_main();
        if (!strcmp(a, "--line")) {
            setenv("TERM", "xterm-256color", 1); line_mode = 1;
            command = (char *)"cd /sdcard 2>/dev/null; export HOSTNAME=android; app welcome; exec /system/bin/sh"; break;
        }
        if (!strcmp(a, "-v") || !strcmp(a, "--version")) { puts("1.0:Bootbox"); return 0; }
        if (!strcmp(a, "-V")) { puts("100"); return 0; }
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { puts("su [-l] [-s SHELL] [USER] [-c COMMAND | PROGRAM ARGUMENT...]"); return 0; }
        if (!strcmp(a, "-") || !strcmp(a, "-l") || !strcmp(a, "--login")) login = 1;
        else if (!strcmp(a, "-m") || !strcmp(a, "-p") || !strcmp(a, "--preserve-environment") || !strcmp(a, "-mm") || !strcmp(a, "-M") || !strcmp(a, "--mount-master")) continue;
        else if (!strcmp(a, "-s") || !strcmp(a, "--shell")) { if (++i < argc) shell = argv[i]; }
        else if (!strcmp(a, "-c") || !strcmp(a, "--command")) {
            /* `su -c ls -l` and `su -c id root` are both in use: a last word that is a user is one */
            size_t n = 1; int last = argc; uint32_t u;
            if (++i >= argc) { fprintf(stderr, "su: -c needs a command\n"); return 2; }
            if (!named && argc - i == 2 && !user(argv[argc - 1], &u)) { uid = u; last--; }
            for (int k = i; k < last; k++) n += strlen(argv[k]) + 1;
            command = calloc(1, n);
            for (int k = i; k < last; k++) { if (k > i) strcat(command, " "); strcat(command, argv[k]); }
            break;
        }
        else if (a[0] == '-') { fprintf(stderr, "su: unknown option %s\n", a); return 2; }
        else if (!named) { if (user(a, &uid)) { fprintf(stderr, "su: unknown user %s\n", a); return 1; } named = 1; }
        else { run = argv + i; runs = argc - i; break; }
    }
    char *line[4] = {(char *)shell, NULL, NULL, NULL}; int n = 1;
    if (login) line[n++] = "-l";
    if (command) { line[n++] = "-c"; line[n++] = command; }
    if (!run) { run = line; runs = n; }

    static char data[MAX_DATA]; size_t size = 0; char dir[4096];
    struct request q = {.uid = uid, .argc = (uint32_t)runs, .tty = line_mode || (isatty(0) && isatty(1))};
    add(data, &size, getcwd(dir, sizeof dir) ? dir : "/");
    for (int i = 0; i < runs; i++) add(data, &size, run[i]);
    for (char **e = environ; *e; e++, q.envc++) add(data, &size, *e);
    q.size = (uint32_t)size;

    struct sockaddr_un a; int len = address(&a), s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (connect(s, (struct sockaddr *)&a, (socklen_t)len)) { fprintf(stderr, "su: root is not available: %s\n", strerror(errno)); return 1; }
    struct ucred c; socklen_t cl = sizeof c;                /* only a daemon that is root itself gets the terminal */
    if (getsockopt(s, SOL_SOCKET, SO_PEERCRED, &c, &cl) || c.uid) { fprintf(stderr, "su: not the root daemon\n"); return 1; }
    signal(SIGPIPE, SIG_IGN);
    if (all(s, &q, sizeof q, 1) || all(s, data, size, 1)) return 1;
    if (line_mode ? framed(s) : q.tty ? terminal(s) : send_fds(s, (int[]){0, 1, 2}, 3)) { fprintf(stderr, "su: failed\n"); return 1; }
    int32_t code = 255;
    if (all(s, &code, sizeof code, 0)) return 255;
    return code;
}
