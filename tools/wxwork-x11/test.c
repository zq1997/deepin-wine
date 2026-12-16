#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static Display *d;

static Window create(Window parent, int width, int height)
{
    return XCreateSimpleWindow(d, parent, 0, 0, width, height, 0, 0, 0);
}

static void check(Window w, int x, int y, int width, int height)
{
    XWindowAttributes a;
    assert(XGetWindowAttributes(d, w, &a));
    assert(a.map_state == IsViewable && a.x == x && a.y == y);
    assert(a.width == width && a.height == height);
}

static void search_popup(Window main, int input, int offset, Window owner, int attach)
{
    Window popup = create(DefaultRootWindow(d), 400, 775), actual;
    XClassHint app = {"wxwork.exe", "com.qq.weixin.work.deepin"};
    XWMHints hints = {.flags=InputHint, .input=input};
    XSetClassHint(d, popup, &app);
    XSetWMHints(d, popup, &hints);
    XMoveWindow(d, popup, 110 + offset, 90 + 54);
    if (owner) XSetTransientForHint(d, popup, owner);
    XMapWindow(d, popup);
    if (attach || owner) {
        assert(XGetTransientForHint(d, popup, &actual));
        assert(actual == (attach ? main : owner));
    } else assert(!XGetTransientForHint(d, popup, &actual));
    XDestroyWindow(d, popup);
}

static void launch(int min, int restore)
{
    Window root = DefaultRootWindow(d);
    XSizeHints hints = {.flags=PMinSize, .min_width=min, .min_height=560};
    XClassHint app = {"wxwork.exe", "com.qq.weixin.work.deepin"};
    Window other = create(root, min, 560);
    XSetWMNormalHints(d, other, &hints);
    XSetClassHint(d, other, &app);
    XSetTransientForHint(d, other, root);
    XMapWindow(d, other);
    check(other, 0, 0, min, 560);

    Window main = create(root, min, 560);
    XSetWMNormalHints(d, main, &hints);
    XSetClassHint(d, main, &app);
    XMapWindow(d, main);
    if (restore) check(main, 110, 90, 1280, 760);
    else check(main, 0, 0, min, 560);
    XMoveResizeWindow(d, main, 110, 90, 1280, 760);
    Window unrelated = create(other, 800, 600);
    XMapWindow(d, unrelated);
    check(unrelated, 0, 0, 800, 600);
    Window title = create(main, 800, 600);
    XMapWindow(d, title);
    if (restore) check(title, 0, 0, 1280, 32);
    else check(title, 0, 0, 800, 600);
    XResizeWindow(d, title, 1280, 32);
    search_popup(main, False, 176, None, 1);
    search_popup(main, True, 176, None, 0);
    search_popup(main, False, 175, None, 0);
    search_popup(main, False, 176, other, 0);

    Window owner, sibling = create(main, 1280, 32);
    XSetTransientForHint(d, sibling, main);
    XReparentWindow(d, sibling, root, 0, 0);
    assert(XGetTransientForHint(d, sibling, &owner) && owner == main);
    XDestroyWindow(d, sibling);
    XSetTransientForHint(d, title, other);
    XReparentWindow(d, title, root, 0, 0);
    assert(XGetTransientForHint(d, title, &owner) && owner == other);
    XReparentWindow(d, title, main, 0, 0);
    for (int i = 0; i < 3; ++i) {
        XSetTransientForHint(d, title, main);
        XReparentWindow(d, title, root, 0, 0);
        assert(!XGetTransientForHint(d, title, &owner));
        XUnmapWindow(d, title);
        XReparentWindow(d, title, main, 0, 0);
        XSetTransientForHint(d, title, main);
        XMapWindow(d, title);
        assert(XGetTransientForHint(d, title, &owner) && owner == main);
    }
    XDestroyWindow(d, title);
    XUnmapWindow(d, main);
    XDestroyWindow(d, main);
    XDestroyWindow(d, other);
}

int main(void)
{
    d = XOpenDisplay(NULL);
    assert(d);
    launch(960, 0);
    launch(960, 1);
    launch(980, 0);
    launch(980, 1);
    FILE *f = fopen(getenv("WXWORK_GEOMETRY"), "w");
    assert(f);
    fputs("5000 90 1280 760 32 980 560\n", f);
    fclose(f);
    launch(980, 0);
    XCloseDisplay(d);
    puts("X11 startup checks passed");
}
