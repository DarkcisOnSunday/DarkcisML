/*#include "window.h"
#include <string>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

Display* g_Display = nullptr;
Window g_Window;
static Atom wmDeleteMessage;
static bool g_ShouldClose = false;

bool CreateAppWindow(const char* title, int width, int height) {
    g_Display = XOpenDisplay(nullptr);
    if (!g_Display) return false;

    int screen = DefaultScreen(g_Display);
    g_Window = XCreateSimpleWindow(
        g_Display, RootWindow(g_Display, screen),
        10, 10, width, height, 1,
        BlackPixel(g_Display, screen), WhitePixel(g_Display, screen)
    );

    XStoreName(g_Display, g_Window, title);
    XSelectInput(g_Display, g_Window, ExposureMask | KeyPressMask | StructureNotifyMask);
    XMapWindow(g_Display, g_Window);

    wmDeleteMessage = XInternAtom(g_Display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g_Display, g_Window, &wmDeleteMessage, 1);

    return true;
}

bool ProcessAppWindowEvents() {
    while (XPending(g_Display)) {
        XEvent event;
        XNextEvent(g_Display, &event);
        if (event.type == ClientMessage &&
            static_cast<Atom>(event.xclient.data.l[0]) == wmDeleteMessage) {
            g_ShouldClose = true;
        }
    }
    return !g_ShouldClose;
}

void DestroyAppWindow() {
    if (g_Display) {
        XDestroyWindow(g_Display, g_Window);
        XCloseDisplay(g_Display);
        g_Display = nullptr;
    }
}
*/