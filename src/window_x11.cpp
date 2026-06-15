#include "window.h"

#ifndef _WIN32

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <cstring>
#include <vector>
#include <chrono>
#include <thread>

namespace dcis {

struct Impl {
    Display* display = nullptr;
    Window window = 0;
    Atom wmDeleteMessage = 0;
    bool shouldClose = false;

    bool keyDown[256]{};
    bool mouseDown[3]{};

    int mouseX = 0;
    int mouseY = 0;
    int prevMouseX = 0;
    int prevMouseY = 0;
    int mouseDX = 0;
    int mouseDY = 0;
    bool mouseHasPrev = false;

    int winW = 0;
    int winH = 0;

    std::vector<AppEvent> events;
};

static void PushEvent(Impl* impl, const AppEvent& e) {
    impl->events.push_back(e);
}

AppTimePoint GetAppTimeNow() {
    using namespace std::chrono;
    AppTimePoint tp;
    tp.ticks = duration_cast<nanoseconds>(
        steady_clock::now().time_since_epoch()
    ).count();
    return tp;
}

double GetAppTimeSecondsBetween(AppTimePoint a, AppTimePoint b) {
    return double(b.ticks - a.ticks) / 1000000000.0;
}

void SleepAppMs(uint32_t ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

AppWindow::~AppWindow() {
    DestroyAppWindow();
}

AppWindow::AppWindow(AppWindow&& other) noexcept {
    impl_ = other.impl_;
    other.impl_ = nullptr;
}

AppWindow& AppWindow::operator=(AppWindow&& other) noexcept {
    if (this == &other) return *this;
    DestroyAppWindow();
    impl_ = other.impl_;
    other.impl_ = nullptr;
    return *this;
}

AppWindow AppWindow::CreateAppWindow(const char* title, int width, int height) {
    AppWindow w;
    w.impl_ = new Impl();

    Impl* impl = w.impl_;
    impl->display = XOpenDisplay(nullptr);

    if (!impl->display) {
        w.DestroyAppWindow();
        return w;
    }

    int screen = DefaultScreen(impl->display);

    impl->winW = width;
    impl->winH = height;

    impl->window = XCreateSimpleWindow(
        impl->display,
        RootWindow(impl->display, screen),
        100, 100,
        width, height,
        1,
        BlackPixel(impl->display, screen),
        WhitePixel(impl->display, screen)
    );

    if (!impl->window) {
        w.DestroyAppWindow();
        return w;
    }

    XStoreName(impl->display, impl->window, title ? title : "DcisML");

    XSelectInput(
        impl->display,
        impl->window,
        ExposureMask |
        KeyPressMask |
        KeyReleaseMask |
        ButtonPressMask |
        ButtonReleaseMask |
        PointerMotionMask |
        StructureNotifyMask
    );

    impl->wmDeleteMessage = XInternAtom(impl->display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(impl->display, impl->window, &impl->wmDeleteMessage, 1);

    XMapWindow(impl->display, impl->window);
    XFlush(impl->display);

    return w;
}

bool AppWindow::IsValid() const {
    return impl_ && impl_->display && impl_->window;
}

bool AppWindow::ProcessAppWindowEvents() {
    if (!IsValid()) return false;

    impl_->mouseDX = 0;
    impl_->mouseDY = 0;

    while (XPending(impl_->display)) {
        XEvent xev;
        XNextEvent(impl_->display, &xev);

        switch (xev.type) {
        case ClientMessage:
            if ((Atom)xev.xclient.data.l[0] == impl_->wmDeleteMessage) {
                impl_->shouldClose = true;

                AppEvent e;
                e.type = AppEventType::Quit;
                PushEvent(impl_, e);
            }
            break;

        case ConfigureNotify:
            impl_->winW = xev.xconfigure.width;
            impl_->winH = xev.xconfigure.height;

            {
                AppEvent e;
                e.type = AppEventType::Resize;
                e.resize.width = impl_->winW;
                e.resize.height = impl_->winH;
                PushEvent(impl_, e);
            }
            break;

        case MotionNotify:
            if (impl_->mouseHasPrev) {
                impl_->mouseDX += xev.xmotion.x - impl_->prevMouseX;
                impl_->mouseDY += xev.xmotion.y - impl_->prevMouseY;
            } else {
                impl_->mouseHasPrev = true;
            }

            impl_->prevMouseX = xev.xmotion.x;
            impl_->prevMouseY = xev.xmotion.y;
            impl_->mouseX = xev.xmotion.x;
            impl_->mouseY = xev.xmotion.y;

            {
                AppEvent e;
                e.type = AppEventType::MouseMove;
                e.mouseMove.x = impl_->mouseX;
                e.mouseMove.y = impl_->mouseY;
                PushEvent(impl_, e);
            }
            break;

        case ButtonPress:
        case ButtonRelease: {
            bool down = xev.type == ButtonPress;

            AppMouseButton btn = AppMouseButton::Left;
            int index = 0;

            if (xev.xbutton.button == Button1) {
                btn = AppMouseButton::Left;
                index = 0;
            } else if (xev.xbutton.button == Button3) {
                btn = AppMouseButton::Right;
                index = 1;
            } else if (xev.xbutton.button == Button2) {
                btn = AppMouseButton::Middle;
                index = 2;
            } else {
                break;
            }

            impl_->mouseDown[index] = down;
            impl_->mouseX = xev.xbutton.x;
            impl_->mouseY = xev.xbutton.y;

            AppEvent e;
            e.type = down ? AppEventType::MouseDown : AppEventType::MouseUp;
            e.mouseBtn.button = btn;
            e.mouseBtn.x = impl_->mouseX;
            e.mouseBtn.y = impl_->mouseY;
            PushEvent(impl_, e);
            break;
        }

        case KeyPress:
        case KeyRelease: {
            bool down = xev.type == KeyPress;
            KeySym sym = XLookupKeysym(&xev.xkey, 0);
            int key = (int)sym;

            if (key >= 0 && key <= 255)
                impl_->keyDown[key] = down;

            AppEvent e;
            e.type = down ? AppEventType::KeyDown : AppEventType::KeyUp;
            e.key.key = key;
            e.key.repeat = false;
            PushEvent(impl_, e);

            if (down && sym == XK_Escape) {
                impl_->shouldClose = true;

                AppEvent q;
                q.type = AppEventType::Quit;
                PushEvent(impl_, q);
            }

            break;
        }
        }
    }

    return !impl_->shouldClose;
}

bool AppWindow::PollAppEvent(AppEvent& outEvent) {
    if (!impl_ || impl_->events.empty()) return false;

    outEvent = impl_->events.front();
    impl_->events.erase(impl_->events.begin());
    return true;
}

bool AppWindow::IsAppKeyDown(int key) const {
    if (!impl_) return false;
    if (key < 0 || key > 255) return false;
    return impl_->keyDown[key];
}

bool AppWindow::IsAppMouseDown(AppMouseButton button) const {
    if (!impl_) return false;

    int b = (int)button;
    if (b < 0 || b >= 3) return false;

    return impl_->mouseDown[b];
}

void AppWindow::GetAppMousePosition(int& outX, int& outY) const {
    if (!impl_) {
        outX = 0;
        outY = 0;
        return;
    }

    outX = impl_->mouseX;
    outY = impl_->mouseY;
}

void AppWindow::GetAppMouseDelta(int& outX, int& outY) const {
    if (!impl_) {
        outX = 0;
        outY = 0;
        return;
    }

    outX = impl_->mouseDX;
    outY = impl_->mouseDY;
}

void AppWindow::GetAppWindowSize(int& outW, int& outH) const {
    if (!impl_) {
        outW = 0;
        outH = 0;
        return;
    }

    outW = impl_->winW;
    outH = impl_->winH;
}

void AppWindow::PresentAppWindow(const uint32_t* pixels, int width, int height) {
    // Пока no-op. Для теста пустого окна не нужен.
    (void)pixels;
    (void)width;
    (void)height;
}

void AppWindow::DestroyAppWindow() {
    if (!impl_) return;

    if (impl_->display && impl_->window) {
        XDestroyWindow(impl_->display, impl_->window);
        impl_->window = 0;
    }

    if (impl_->display) {
        XCloseDisplay(impl_->display);
        impl_->display = nullptr;
    }

    delete impl_;
    impl_ = nullptr;
}

const char** AppWindow::GetRequiredVulkanInstanceExtensions(
    uint32_t* extensions_count,
    bool debug
) const {
    static const char* extensions[3];

    extensions[0] = "VK_KHR_surface";
    extensions[1] = "VK_KHR_xlib_surface";

    if (debug) {
        extensions[2] = "VK_EXT_debug_utils";
        *extensions_count = 3;
    } else {
        *extensions_count = 2;
    }

    return extensions;
}

bool AppWindow::CreateVulkanSurface(
    void* vkInstance,
    void* allocator,
    void** outSurface
) const {
    // Не реализуем сейчас. Сейчас задача — окно.
    (void)vkInstance;
    (void)allocator;
    (void)outSurface;
    return false;
}

void* AppWindow::GetNativeHwnd() const {
    return impl_ ? (void*)(uintptr_t)impl_->window : nullptr;
}

void* AppWindow::GetNativeHinstance() const {
    return impl_ ? (void*)impl_->display : nullptr;
}

} // namespace dcis

#endif
