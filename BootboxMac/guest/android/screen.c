// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Bootbox contributors
//
// Android's display and touch on the Mac: takes the frames of the hardware composer's socket and shows them on the
// virtio display (/dev/dri/card0, dumb buffers), and turns the Mac's pointer (a USB tablet) into a touchscreen.
// Keys need nothing: Android reads the USB keyboard itself. Runs in place of /vendor/bin/vncserver.
// The app's buttons arrive on the second console (/dev/hvc1), one line each: "@rotate N" (quarter turns, as Android
// counts them) or a shell command, whose output goes back, ended by a line with \001 and the exit status.
#define _GNU_SOURCE
#include <dirent.h>
#include <drm.h>
#include <drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <linux/vm_sockets.h>
#include <poll.h>
#include "line.h"

#define SCREEN_FOURCC 0x34325258u /* XR24 */

static int W, H, card = -1, touch = -1;
static volatile int turn;                       /* Android's rotation, 0..3 */
static int shown_turn;
static uint32_t crtc, conn, fb[2], pitch;
static uint8_t *map[2];
static size_t map_size;
static struct drm_mode_modeinfo mode;

static void nap(long ms) { struct timespec t = {ms / 1000, ms % 1000 * 1000000L}; nanosleep(&t, NULL); }

static int cmdline_int(const char *key) {
    char b[4096] = {0}; int fd = open("/proc/cmdline", O_RDONLY);
    if (fd < 0) return 0;
    if (read(fd, b, sizeof b - 1) < 0) b[0] = 0;
    close(fd);
    char *p = strstr(b, key);
    return p ? atoi(p + strlen(key)) : 0;
}

/* a point of the upright picture -> the same point of the panel, which Android always draws in landscape */
static void to_panel(int t, int x, int y, int *px, int *py) {
    switch (t) {
    case 1: *px = W - 1 - y; *py = x; break;
    case 2: *px = W - 1 - x; *py = H - 1 - y; break;
    case 3: *px = y; *py = H - 1 - x; break;
    default: *px = x; *py = y;
    }
}

/* ---- display ---- */

static int buffer(int i, uint32_t w, uint32_t h) {
    struct drm_mode_create_dumb c = {.width = w, .height = h, .bpp = 32};
    if (ioctl(card, DRM_IOCTL_MODE_CREATE_DUMB, &c)) return -1;
    struct drm_mode_fb_cmd2 f = {.width = w, .height = h, .pixel_format = SCREEN_FOURCC};
    f.handles[0] = c.handle; f.pitches[0] = pitch = c.pitch;
    struct drm_mode_map_dumb m = {.handle = c.handle};
    if (ioctl(card, DRM_IOCTL_MODE_ADDFB2, &f) || ioctl(card, DRM_IOCTL_MODE_MAP_DUMB, &m)) return -1;
    map[i] = mmap(NULL, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, card, m.offset);
    fb[i] = f.fb_id; map_size = c.size;
    return map[i] == MAP_FAILED ? -1 : 0;
}

/* A mapped buffer keeps the card open, and with it the right to set modes: unmap before closing. */
static void close_display(void) {
    for (int i = 0; i < 2; i++) if (map[i] && map[i] != MAP_FAILED) munmap(map[i], map_size);
    map[0] = map[1] = NULL;
    if (card >= 0) { ioctl(card, DRM_IOCTL_DROP_MASTER, 0); close(card); }
    card = -1;
}

static int open_display(void) {
    int uw = shown_turn & 1 ? H : W, uh = shown_turn & 1 ? W : H;
    for (int i = 0; i < 8 && card < 0; i++) {       /* the virtio display; the other node only hands out memory */
        char p[32], name[32] = {0}; struct drm_version v = {.name_len = sizeof name - 1, .name = name};
        snprintf(p, sizeof p, "/dev/%s/card%d", i < 4 ? "display" : "dri", i % 4);
        card = open(p, O_RDWR | O_CLOEXEC);
        if (card >= 0 && (ioctl(card, DRM_IOCTL_VERSION, &v) || strcmp(name, "virtio_gpu"))) { close(card); card = -1; }
    }
    if (card < 0) return -1;
    uint32_t crtcs[8], conns[8];
    struct drm_mode_card_res r = {.crtc_id_ptr = (uintptr_t)crtcs, .connector_id_ptr = (uintptr_t)conns,
                                  .count_crtcs = 8, .count_connectors = 8};
    if (ioctl(card, DRM_IOCTL_MODE_GETRESOURCES, &r) || !r.count_crtcs || !r.count_connectors) return -1;
    crtc = crtcs[0]; conn = conns[0];
    static struct drm_mode_modeinfo modes[64];
    struct drm_mode_get_connector probe = {.connector_id = conn};
    ioctl(card, DRM_IOCTL_MODE_GETCONNECTOR, &probe);   /* without room for modes: the driver asks the display again */
    struct drm_mode_get_connector g = {.connector_id = conn, .count_modes = 64, .modes_ptr = (uintptr_t)modes};
    if (ioctl(card, DRM_IOCTL_MODE_GETCONNECTOR, &g) || !g.count_modes) return -1;
    if (g.count_modes > 64) g.count_modes = 64;
    int best = 0;                                   /* the mode of Android's own size, else the preferred one */
    for (uint32_t i = 0; i < g.count_modes; i++)
        if (modes[i].hdisplay == uw && modes[i].vdisplay == uh) best = (int)i;
    mode = modes[best];
    ioctl(card, DRM_IOCTL_SET_MASTER, 0);
    if (buffer(0, mode.hdisplay, mode.vdisplay) || buffer(1, mode.hdisplay, mode.vdisplay)) return -1;
    struct drm_mode_crtc s = {.set_connectors_ptr = (uintptr_t)&conn, .count_connectors = 1, .crtc_id = crtc,
                              .fb_id = fb[0], .mode_valid = 1, .mode = mode};
    if (ioctl(card, DRM_IOCTL_MODE_SETCRTC, &s)) { fprintf(stderr, "bootbox-screen: mode %dx%d: %s\n", mode.hdisplay, mode.vdisplay, strerror(errno)); return -1; }
    fprintf(stderr, "bootbox-screen: %dx%d on a %dx%d display\n", W, H, mode.hdisplay, mode.vdisplay);
    return 0;
}

static int back = 1;
/* the app has given the display its new shape */
static void reshape(void) {
    shown_turn = turn;
    for (int i = 0; i < 10; i++) {                  /* the new size takes a moment to arrive */
        close_display();
        while (open_display()) { close_display(); nap(200); }
        if (mode.hdisplay == (shown_turn & 1 ? H : W)) break;
        nap(100);
    }
    back = 1;
}

/* RGBA to XRGB, then flip; the hidden buffer is always written whole, so nothing tears */
static void show(const uint8_t *src, size_t stride) {
    int t = shown_turn, uw = t & 1 ? H : W, uh = t & 1 ? W : H;
    int w = uw < mode.hdisplay ? uw : mode.hdisplay, h = uh < mode.vdisplay ? uh : mode.vdisplay;
    for (int y = 0; y < h; y++) {
        int px, py; to_panel(t, 0, y, &px, &py);
        const uint8_t *s = src + (size_t)py * stride + (size_t)px * 4;
        ptrdiff_t step = t == 0 ? 4 : t == 1 ? (ptrdiff_t)stride : t == 2 ? -4 : -(ptrdiff_t)stride;
        uint32_t *d = (uint32_t *)(map[back] + (size_t)y * pitch);
        if (step == 4) for (int x = 0; x < w; x++) { uint32_t v = ((const uint32_t *)s)[x]; d[x] = (v & 0xff00ff00u) | (v & 0xffu) << 16 | (v >> 16 & 0xffu); }
        else for (int x = 0; x < w; x++, s += step) { uint32_t v = *(const uint32_t *)s; d[x] = (v & 0xff00ff00u) | (v & 0xffu) << 16 | (v >> 16 & 0xffu); }
    }
    struct drm_mode_crtc_page_flip p = {.crtc_id = crtc, .fb_id = fb[back], .flags = DRM_MODE_PAGE_FLIP_EVENT};
    if (ioctl(card, DRM_IOCTL_MODE_PAGE_FLIP, &p) == 0) {
        char ev[256];
        if (read(card, ev, sizeof ev) < 0) nap(1);  /* until it is on the screen */
        back ^= 1;
    } else nap(5);
}

/* ---- composer socket: 64 bytes about the buffer, then its descriptor; "ok" when done with it ---- */

static int get(int fd, void *p, size_t n) {
    for (uint8_t *b = p; n;) {
        ssize_t r = recv(fd, b, n, 0);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        b += r; n -= (size_t)r;
    }
    return 0;
}

static int get_fd(int s) {
    char mark, ctl[CMSG_SPACE(sizeof(int))] = {0};
    struct iovec v = {&mark, 1};
    struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl};
    ssize_t r;
    do r = recvmsg(s, &m, 0); while (r < 0 && errno == EINTR);
    struct cmsghdr *c = r == 1 ? CMSG_FIRSTHDR(&m) : NULL;
    if (!c || c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) return -1;
    int fd; memcpy(&fd, CMSG_DATA(c), sizeof fd);
    return fd;
}

/* does the app draw for this system? (asked once by init, before Android starts) */
static int gpu_check(void) {
    struct sockaddr_vm a = {.svm_family = AF_VSOCK, .svm_cid = VMADDR_CID_HOST, .svm_port = BB_LINE_PORT};
    uint32_t hello[6] = {BB_L_HELLO, 16, BB_LINE_MAGIC, BB_LINE_VERSION, 0, 0}, st[7];
    int s = socket(AF_VSOCK, SOCK_STREAM | SOCK_CLOEXEC, 0); struct pollfd p = {s, POLLIN, 0};
    return s >= 0 && !connect(s, (struct sockaddr *)&a, sizeof a) && write(s, hello, sizeof hello) == sizeof hello &&
           poll(&p, 1, 5000) == 1 && recv(s, st, sizeof st, MSG_WAITALL) == sizeof st && !st[4] && st[6];
}

static void relay(void) {
    int gpu = access("/dev/bbgpu/on", F_OK) == 0;   /* the app shows the frames itself: only answer the composer */
    size_t need = (size_t)W * H * 4;
    for (;; nap(250)) {
        struct sockaddr_un a = {.sun_family = AF_UNIX, .sun_path = "/ipc/hwcomposer.sock"};
        int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) {
            uint32_t meta[16]; int fd;
            while (get(s, meta, sizeof meta) == 0 && (fd = get_fd(s)) >= 0) {
                size_t size = meta[6], stride = (size_t)W * 4;
                void *p = size >= need && !gpu ? mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0) : MAP_FAILED;
                if (turn != shown_turn) reshape();
                if (p != MAP_FAILED) { show(p, stride); munmap(p, size); }
                close(fd);
                if (send(s, "ok", 2, MSG_NOSIGNAL) != 2) break;
            }
        }
        close(s);
    }
}

/* ---- pointer to touch ---- */

static void ev(int type, int code, int value) {
    struct input_event e = {.type = type, .code = code, .value = value};
    if (write(touch, &e, sizeof e) != sizeof e) return;
}

static void axis(int code, int max) {
    struct uinput_abs_setup a = {.code = code, .absinfo = {.maximum = max}};
    ioctl(touch, UI_SET_ABSBIT, code);
    ioctl(touch, UI_ABS_SETUP, &a);
}

/* Android's ueventd does not see devices made after its start in time: create the node here */
static void node(const char *want) {
    DIR *d = opendir("/sys/class/input"); struct dirent *e;
    while (d && (e = readdir(d))) {
        char p[300], n[128] = {0}; unsigned a, b; FILE *f;
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(p, sizeof p, "/sys/class/input/%s/device/name", e->d_name);
        if (!(f = fopen(p, "r"))) continue;
        if (!fgets(n, sizeof n, f)) n[0] = 0;
        fclose(f); n[strcspn(n, "\n")] = 0;
        if (want && strcmp(n, want)) continue;
        snprintf(p, sizeof p, "/sys/class/input/%s/dev", e->d_name);
        if (!(f = fopen(p, "r"))) continue;
        if (fscanf(f, "%u:%u", &a, &b) == 2) {
            mkdir("/dev/input", 0755);
            snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
            if (mknod(p, S_IFCHR | 0660, makedev(a, b)) == 0 && chown(p, 0, 1004) == 0) chmod(p, 0660);
        }
        fclose(f);
    }
    if (d) closedir(d);
}

static void open_touch(void) {
    touch = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    ioctl(touch, UI_SET_PROPBIT, INPUT_PROP_DIRECT);
    ioctl(touch, UI_SET_EVBIT, EV_KEY); ioctl(touch, UI_SET_EVBIT, EV_ABS);
    ioctl(touch, UI_SET_KEYBIT, BTN_TOUCH); ioctl(touch, UI_SET_KEYBIT, BTN_TOOL_FINGER);
    axis(ABS_X, W - 1); axis(ABS_Y, H - 1);
    axis(ABS_MT_SLOT, 9);                           /* not 0: Android would drop to the older touch protocol */
    axis(ABS_MT_TRACKING_ID, 65535); axis(ABS_MT_POSITION_X, W - 1); axis(ABS_MT_POSITION_Y, H - 1);
    struct uinput_setup u = {.id = {.bustype = BUS_VIRTUAL, .vendor = 0x18d1, .product = 0x4e11, .version = 1}};
    strcpy(u.name, "Bootbox Touchscreen");
    ioctl(touch, UI_DEV_SETUP, &u); ioctl(touch, UI_DEV_CREATE);
    nap(250); node(NULL);
}

static int tablet(int *mx, int *my) {
    for (int i = 0; i < 16; i++) {
        char p[64]; unsigned long keys[KEY_MAX / 64 + 1] = {0}; struct input_absinfo x, y;
        snprintf(p, sizeof p, "/dev/input/event%d", i);
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        if ((keys[BTN_LEFT / 64] >> BTN_LEFT % 64 & 1) && !ioctl(fd, EVIOCGABS(ABS_X), &x) &&
            !ioctl(fd, EVIOCGABS(ABS_Y), &y) && x.maximum > 0) {
            *mx = x.maximum; *my = y.maximum; ioctl(fd, EVIOCGRAB, 1);
            return fd;
        }
        close(fd);
    }
    return -1;
}

static void press(int down, int first, int ux, int uy, int id) {
    int x, y; to_panel(turn, ux, uy, &x, &y);
    ev(EV_ABS, ABS_MT_SLOT, 0);
    if (first) { ev(EV_ABS, ABS_MT_TRACKING_ID, id); ev(EV_KEY, BTN_TOUCH, 1); ev(EV_KEY, BTN_TOOL_FINGER, 1); }
    if (down) {
        ev(EV_ABS, ABS_X, x); ev(EV_ABS, ABS_Y, y); ev(EV_ABS, ABS_MT_POSITION_X, x); ev(EV_ABS, ABS_MT_POSITION_Y, y);
    } else { ev(EV_ABS, ABS_MT_TRACKING_ID, -1); ev(EV_KEY, BTN_TOUCH, 0); ev(EV_KEY, BTN_TOOL_FINGER, 0); }
    ev(EV_SYN, SYN_REPORT, 0);
}

static void *pointer(void *arg) {
    (void)arg;
    for (;; nap(500)) {
        int mx = 1, my = 1, fd = tablet(&mx, &my), x = 0, y = 0, down = 0, was = 0, id = 0, wheel = 0;
        struct input_event e;
        if (fd < 0) { node(NULL); continue; }
        while (read(fd, &e, sizeof e) == sizeof e) {
            if (e.type == EV_ABS && e.code == ABS_X) x = (int)((long)e.value * ((turn & 1 ? H : W) - 1) / mx);
            else if (e.type == EV_ABS && e.code == ABS_Y) y = (int)((long)e.value * ((turn & 1 ? W : H) - 1) / my);
            else if (e.type == EV_KEY && e.code == BTN_LEFT) down = e.value;
            else if (e.type == EV_REL && e.code == REL_WHEEL) wheel += e.value;
            else if (e.type == EV_SYN) {
                if (down || was) press(down, down && !was, x, y, id = down && !was ? (id + 1) & 0xffff : id);
                else if (wheel) {                   /* a short swipe where the pointer is */
                    int uh = turn & 1 ? W : H, step = wheel > 0 ? uh / 40 : -uh / 40, yy = y;
                    id = (id + 1) & 0xffff; press(1, 1, x, yy, id);
                    for (int i = 0; i < 4; i++) { nap(6); yy += step; if (yy < 0 || yy >= uh) break; press(1, 0, x, yy, id); }
                    press(0, 0, x, yy, id);
                }
                was = down; wheel = 0;
            }
        }
        close(fd);
    }
    return NULL;
}

/* ---- the app's buttons ---- */

static void *control(void *arg) {
    (void)arg;
    int fd;
    while ((fd = open("/dev/hvc1", O_RDWR | O_CLOEXEC | O_NOCTTY)) < 0) nap(1000);
    struct termios t;
    if (tcgetattr(fd, &t) == 0) { cfmakeraw(&t); tcsetattr(fd, TCSANOW, &t); }
    FILE *in = fdopen(fd, "r"); char line[8192];
    dprintf(fd, "\001ready\n");
    while (fgets(line, sizeof line, in)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        if (sscanf(line, "@rotate %d", &(int){0}) == 1) { turn = atoi(line + 8) & 3; dprintf(fd, "\0010\n"); continue; }
        int status = -1;
        pid_t p = fork();
        if (p == 0) {
            int nul = open("/dev/null", O_RDONLY);
            dup2(nul, 0); dup2(fd, 1); dup2(fd, 2);
            execl("/system/bin/sh", "sh", "-c", line, (char *)NULL);
            _exit(127);
        }
        if (p > 0) waitpid(p, &status, 0);
        dprintf(fd, "\n\001%d\n", WIFEXITED(status) ? WEXITSTATUS(status) : 255);
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--gpu-check")) return !gpu_check();
    freopen("/dev/kmsg", "w", stderr); setvbuf(stderr, NULL, _IOLBF, 0);
    W = cmdline_int("bootbox.width="); H = cmdline_int("bootbox.height=");
    if (W <= 0 || H <= 0) { W = 1280; H = 800; }
    open_touch();
    pthread_t t; pthread_create(&t, NULL, pointer, NULL);
    pthread_create(&t, NULL, control, NULL);
    while (open_display()) { fprintf(stderr, "bootbox-screen: no display: %s\n", strerror(errno)); close_display(); nap(1000); }
    relay();
}
