#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrandr.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NEXT(name) ((__typeof__(&name))dlsym(RTLD_NEXT, #name))

static _Atomic Window main_window, title_window, search_window;
static _Atomic long title_deadline;
static _Atomic int title_height;
static _Atomic int min_width, min_height;

// 恢复原来的预加载环境，避免传给浏览器等子进程。
__attribute__((constructor)) static void restore_preload(void)
{
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return;
    exe[n] = 0;
    if (strcmp(exe, "/opt/deepin-wine10-stable/lib/wine/x86_64-unix/wine")) return;
    const char *old = getenv("WXWORK_ORIGINAL_PRELOAD");
    if (old && *old) setenv("LD_PRELOAD", old, 1);
    else unsetenv("LD_PRELOAD");
    unsetenv("WXWORK_ORIGINAL_PRELOAD");
}

static int fits(Display *d, Window root, int x, int y, int width, int height)
{
    int major, minor, count = 0, ok = 0;
    if (width < min_width || height < min_height ||
        !XRRQueryVersion(d, &major, &minor) || (major == 1 && minor < 5)) return 0;
    XRRMonitorInfo *m = XRRGetMonitors(d, root, True, &count);
    for (int i = 0; m && i < count; i++)
        if (x >= m[i].x && y >= m[i].y && height < m[i].height &&
            (long)x + width <= m[i].x + m[i].width &&
            (long)y + height <= m[i].y + m[i].height)
            ok = 1;
    if (m) XRRFreeMonitors(m);
    return ok;
}

static long seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec;
}

static int is_wxwork(Display *d, Window w)
{
    XClassHint c = {0};
    if (!XGetClassHint(d, w, &c)) return 0;
    int match = c.res_name && c.res_class && !strcmp(c.res_name, "wxwork.exe") &&
                !strcmp(c.res_class, "com.qq.weixin.work.deepin");
    XFree(c.res_name);
    XFree(c.res_class);
    return match;
}

static void prepare_main(Display *d, Window w, const char *path)
{
    XSizeHints h;
    Window owner;
    XWindowAttributes a;
    long flags;
    if (!XGetWMNormalHints(d, w, &h, &flags) || !(h.flags & PMinSize) ||
        h.min_width <= h.min_height || h.min_height <= 0 ||
        !XGetWindowAttributes(d, w, &a) || a.map_state != IsUnmapped ||
        a.override_redirect || a.width != h.min_width || a.height != h.min_height ||
        XGetTransientForHint(d, w, &owner) || !is_wxwork(d, w)) return;
    Window root, parent, *children = NULL;
    unsigned count;
    if (!XQueryTree(d, w, &root, &parent, &children, &count)) return;
    if (children) XFree(children);
    if (parent != root) return;

    min_width = h.min_width;
    min_height = h.min_height;
    main_window = w;
    title_deadline = seconds() + 5;
    FILE *f = fopen(path, "r");
    if (!f) return;
    int x, y, width, height, bar, mw, mh;
    if (fscanf(f, "%d%d%d%d%d%d%d", &x, &y, &width, &height, &bar, &mw, &mh) == 7 &&
        mw == min_width && mh == min_height && fits(d, a.root, x, y, width, height)) {
        XMoveResizeWindow(d, w, x, y, width, height);
        if (bar > 0 && bar < min_height / 4) title_height = bar;
    }
    fclose(f);
}

static void prepare_title(Display *d, Window w)
{
    XWindowAttributes a, p;
    Window root, parent, *children = NULL;
    unsigned count;
    if (seconds() >= title_deadline) {
        title_deadline = 0;
        return;
    }
    // 仅识别该版本的临时顶栏占位窗口，实际宽高取自主窗口和上次布局。
    if (!XGetWindowAttributes(d, w, &a) || a.map_state != IsUnmapped ||
        a.x || a.y || a.width != 800 || a.height != 600 ||
        !XQueryTree(d, w, &root, &parent, &children, &count)) return;
    if (children) XFree(children);
    if (parent != main_window || !XGetWindowAttributes(d, parent, &p)) return;
    title_deadline = 0;
    title_window = w;
    int bar = title_height;
    if (bar) XResizeWindow(d, w, p.width, bar);
}

static int has_title(Display *d, Window w)
{
    Atom net_name = XInternAtom(d, "_NET_WM_NAME", True);
    if (net_name != None) {
        Atom type = None;
        int format = 0;
        unsigned long count = 0, after = 0;
        unsigned char *data = NULL;
        if (XGetWindowProperty(d, w, net_name, 0, 64, False, AnyPropertyType,
                               &type, &format, &count, &after, &data) == Success) {
            int non_empty = data && count > 0 && data[0] != '\0';
            if (data) XFree(data);
            if (non_empty) return 1;
        }
    }
    char *name = NULL;
    if (XFetchName(d, w, &name)) {
        int non_empty = name && name[0] != '\0';
        if (name) XFree(name);
        if (non_empty) return 1;
    }
    return 0;
}

static int is_search_card(Display *d, Window w, const XWindowAttributes *a, Window main_root)
{
    Window search = search_window;
    XWindowAttributes s;
    if (!search || w == search || a->width < 200 || a->width > 500 ||
        a->height < 150 || a->height > 800 ||
        !XGetWindowAttributes(d, search, &s) || s.map_state != IsViewable ||
        s.root != main_root)
        return 0;
    int beside = a->x == s.x + s.width || (long)a->x + a->width == s.x;
    int overlap_y = (long)a->y < (long)s.y + s.height && (long)a->y + a->height > s.y;
    return beside && overlap_y && !has_title(d, w);
}

static void attach_search(Display *d, Window w)
{
    Window main = main_window, owner, root, parent, *children = NULL;
    unsigned count;
    XWindowAttributes a, m;
    // 该版本的搜索结果及从中打开的名片不接收焦点，缺少所属窗口时会被主窗口遮挡。
    if (!main || w == main || w == title_window ||
        !XGetWindowAttributes(d, w, &a) || a.map_state != IsUnmapped ||
        a.override_redirect ||
        !XGetWindowAttributes(d, main, &m) || m.map_state != IsViewable ||
        XGetTransientForHint(d, w, &owner)) return;
    int is_search = a.width == 400 && a.x == m.x + 176 && a.y == m.y + 54;
    if (!is_search && !is_search_card(d, w, &a, m.root)) return;
    if (!is_wxwork(d, w) || !XQueryTree(d, w, &root, &parent, &children, &count)) return;
    if (children) XFree(children);
    if (parent != root || root != m.root) return;
    XWMHints *h = XGetWMHints(d, w);
    if (!h) return;
    if ((h->flags & InputHint) && !h->input) {
        if (is_search) search_window = w;
        XSetTransientForHint(d, w, main);
    }
    XFree(h);
}

int XMapWindow(Display *d, Window w)
{
    const char *path = getenv("WXWORK_GEOMETRY");
    if (path && !main_window) prepare_main(d, w, path);
    else if (title_deadline && w != main_window) prepare_title(d, w);
    attach_search(d, w);
    return NEXT(XMapWindow)(d, w);
}

static void learn_title(Display *d, Window w)
{
    XWindowAttributes a;
    if (XGetWindowAttributes(d, w, &a) && !a.x && !a.y && a.width >= min_width &&
        a.height > 0 && a.height < min_height / 4)
        title_height = a.height;
}

int XReparentWindow(Display *d, Window w, Window parent, int x, int y)
{
    Window main = main_window, owner, root, previous, *children = NULL;
    unsigned count;
    // 顶栏移到根窗口时，避免 Muffin 把它当成新对话框并还原主窗。
    if (main && w == title_window && XGetTransientForHint(d, w, &owner) &&
        owner == main && XQueryTree(d, w, &root, &previous, &children, &count)) {
        if (children) XFree(children);
        if (previous == main && parent == root)
            XDeleteProperty(d, w, XA_WM_TRANSIENT_FOR);
    }
    return NEXT(XReparentWindow)(d, w, parent, x, y);
}

static void remember(Display *d, Window w)
{
    if (!w) return;
    if (w == title_window) learn_title(d, w);
    if (w != main_window) return;
    const char *path = getenv("WXWORK_GEOMETRY");
    XWindowAttributes a;
    Window child = title_window;
    if (!path || !XGetWindowAttributes(d, w, &a) || a.map_state != IsViewable ||
        !fits(d, a.root, a.x, a.y, a.width, a.height)) return;
    if (child) learn_title(d, child);
    char *tmp;
    if (asprintf(&tmp, "%s.XXXXXX", path) < 0) return;
    int fd = mkstemp(tmp);
    if (fd >= 0) {
        int n = dprintf(fd, "%d %d %d %d %d %d %d\n", a.x, a.y, a.width, a.height,
                        title_height, min_width, min_height);
        if (!close(fd) && n > 0) rename(tmp, path);
        unlink(tmp);
    }
    free(tmp);
}

int XWithdrawWindow(Display *d, Window w, int screen)
{
    remember(d, w);
    return NEXT(XWithdrawWindow)(d, w, screen);
}

int XUnmapWindow(Display *d, Window w)
{
    remember(d, w);
    return NEXT(XUnmapWindow)(d, w);
}

int XDestroyWindow(Display *d, Window w)
{
    remember(d, w);
    if (w == title_window) title_window = None;
    if (w == search_window) search_window = None;
    if (w == main_window) {
        main_window = title_window = search_window = None;
        title_deadline = title_height = 0;
    }
    return NEXT(XDestroyWindow)(d, w);
}
