/* stack.c - window helper: tells the Mac app where the X top-level windows are and in which order, at every change, so it
 * can place the GPU's frames and cut out what covers them. One per session. SPDX-License-Identifier: MIT */
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <linux/vm_sockets.h>
#include <xcb/xcb.h>
#include "line.h"

static int connect_app(void)
{
    struct sockaddr_vm a = { .svm_family = AF_VSOCK, .svm_cid = VMADDR_CID_HOST, .svm_port = BB_LINE_PORT };
    uint32_t hello[6] = { BB_L_HELLO, 16, BB_LINE_MAGIC, BB_LINE_VERSION, 0, 0 };
    int s = socket(AF_VSOCK, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s >= 0 && !connect(s, (struct sockaddr *)&a, sizeof a) && write(s, hello, sizeof hello) == sizeof hello) return s;
    if (s >= 0) close(s);
    return -1;
}

int main(int argc, char **argv)
{
    int s = connect_app();
    if (argc > 1 && !strcmp(argv[1], "--check")) {      /* exit 0 = the app draws for this system */
        uint32_t st[7]; struct pollfd p = { s, POLLIN, 0 };
        return s < 0 || poll(&p, 1, 5000) != 1 || recv(s, st, sizeof st, MSG_WAITALL) != sizeof st || st[4] || !st[6];
    }
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    if (s < 0 || xcb_connection_has_error(c)) return 1;
    xcb_screen_t *scr = xcb_setup_roots_iterator(xcb_get_setup(c)).data;
    uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_change_window_attributes(c, scr->root, XCB_CW_EVENT_MASK, &mask);
    static uint32_t last[4 + 5 * 1024]; size_t last_n = 0;
    for (;;) {
        static uint32_t m[4 + 5 * 1024]; uint32_t n = 0;
        xcb_get_geometry_cookie_t rg = xcb_get_geometry(c, scr->root);
        xcb_query_tree_reply_t *t = xcb_query_tree_reply(c, xcb_query_tree(c, scr->root), NULL);
        xcb_get_geometry_reply_t *r = xcb_get_geometry_reply(c, rg, NULL);
        if (!t || !r) return 0;
        xcb_window_t *w = xcb_query_tree_children(t); int k = xcb_query_tree_children_length(t); if (k > 1024) { w += k - 1024; k = 1024; }
        static xcb_get_geometry_cookie_t g[1024]; static xcb_get_window_attributes_cookie_t a[1024];
        for (int i = 0; i < k; i++) { g[i] = xcb_get_geometry(c, w[i]); a[i] = xcb_get_window_attributes(c, w[i]); }
        m[2] = r->width; m[3] = r->height;
        for (int i = 0; i < k; i++) {
            xcb_get_geometry_reply_t *q = xcb_get_geometry_reply(c, g[i], NULL);
            xcb_get_window_attributes_reply_t *at = xcb_get_window_attributes_reply(c, a[i], NULL);
            if (q && at && at->map_state == XCB_MAP_STATE_VIEWABLE && at->_class == XCB_WINDOW_CLASS_INPUT_OUTPUT) {
                uint32_t *o = m + 4 + 5 * n++, b = q->border_width;
                o[0] = w[i]; o[1] = (uint32_t)(int32_t)q->x; o[2] = (uint32_t)(int32_t)q->y; o[3] = q->width + 2 * b; o[4] = q->height + 2 * b;
            }
            free(q); free(at);
        }
        free(t); free(r);
        m[0] = BB_L_STACK; m[1] = 8 + 20 * n;
        size_t len = 8 + m[1];
        if (len != last_n || memcmp(m, last, len)) {
            if (write(s, m, len) != (ssize_t)len) return 0;
            memcpy(last, m, len); last_n = len;
        }
        xcb_generic_event_t *e = xcb_wait_for_event(c);
        if (!e) return 0;
        do free(e); while ((e = xcb_poll_for_event(c)));
    }
}
