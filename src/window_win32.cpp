#include "window.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <vector>
#include <cmath>
#include <cstring>
#include <chrono>

namespace dcis {

static wchar_t* CharToWChar(const char* text)
{
    if (!text) return nullptr;

    int size_needed = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (size_needed <= 0) return nullptr;

    wchar_t* wtext = new wchar_t[size_needed];
    MultiByteToWideChar(CP_UTF8, 0, text, -1, wtext, size_needed);
    return wtext;
}

// ----------------------------
// Impl
// ----------------------------

struct Impl {
    HINSTANCE instance = nullptr;
    HWND hwnd = nullptr;
    bool shouldClose = false;

    // Input state
    bool keyDown[256]{};
    bool prevKeyDown[256]{};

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

    // Event queue
    std::vector<AppEvent> events;

    // Present: DIBSection
    HBITMAP dib = nullptr;
    HDC memDC = nullptr;
    void* dibPixels = nullptr;
    int dibW = 0;
    int dibH = 0;

    // Present: window backbuffer (DIBSection)
    HBITMAP backDib = nullptr;
    HDC backDC = nullptr;
    void* backPixels = nullptr;
    int backW = 0;
    int backH = 0;
};

// forward
static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

// helper: store/retrieve Impl*
static Impl* GetImpl(HWND hwnd) {
    return reinterpret_cast<Impl*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
}
static void SetImpl(HWND hwnd, Impl* impl) {
    SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(impl));
}

// ----------------------------
// Time API
// ----------------------------

static uint64_t QueryQpc() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (uint64_t)t.QuadPart;
}
static double QueryQpcFreq() {
    static double freq = 0.0;
    if (freq == 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        freq = (double)f.QuadPart;
    }
    return freq;
}

AppTimePoint GetAppTimeNow() {
    AppTimePoint tp;
    tp.ticks = QueryQpc();
    return tp;
}

double GetAppTimeSecondsBetween(AppTimePoint a, AppTimePoint b) {
    return (double)(b.ticks - a.ticks) / QueryQpcFreq();
}

void SleepAppMs(uint32_t ms) {
    ::Sleep(ms);
}

// ----------------------------
// Win32 Present helpers
// ----------------------------

static void EnsureDIB(Impl* impl, int w, int h)
{
    if (impl->dib && impl->dibW == w && impl->dibH == h) return;

    if (impl->dib) { DeleteObject(impl->dib); impl->dib = nullptr; }
    if (!impl->memDC) {
        HDC wndDC = GetDC(impl->hwnd);
        impl->memDC = CreateCompatibleDC(wndDC);
        ReleaseDC(impl->hwnd, wndDC);
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pixels = nullptr;
    HBITMAP dib = CreateDIBSection(impl->memDC, &bmi, DIB_RGB_COLORS, &pixels, nullptr, 0);

    impl->dib = dib;
    impl->dibPixels = pixels;
    impl->dibW = w;
    impl->dibH = h;

    SelectObject(impl->memDC, impl->dib);
}

static void EnsureBackDIB(Impl* impl, int w, int h)
{
    if (impl->backDib && impl->backW == w && impl->backH == h) return;

    if (impl->backDib) { DeleteObject(impl->backDib); impl->backDib = nullptr; }

    if (!impl->backDC) {
        HDC wndDC = GetDC(impl->hwnd);
        impl->backDC = CreateCompatibleDC(wndDC);
        ReleaseDC(impl->hwnd, wndDC);
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pixels = nullptr;
    HBITMAP dib = CreateDIBSection(impl->backDC, &bmi, DIB_RGB_COLORS, &pixels, nullptr, 0);

    impl->backDib = dib;
    impl->backPixels = pixels;
    impl->backW = w;
    impl->backH = h;

    SelectObject(impl->backDC, impl->backDib);
}

// ----------------------------
// AppWindow methods
// ----------------------------

AppWindow::~AppWindow() {
    DestroyAppWindow();
}

AppWindow AppWindow::CreateAppWindow(const char* title, int width, int height)
{
    AppWindow w;
    w.impl_ = new Impl();
    w.impl_->instance = GetModuleHandle(nullptr);
    w.impl_->winW = width;
    w.impl_->winH = height;

    const wchar_t className[] = L"DcisML_AppWindow";

    // Register once (safe to call multiple times)
    WNDCLASSW wc{};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = w.impl_->instance;
    wc.lpszClassName = className;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);

    RegisterClassW(&wc);

    wchar_t* wTitle = CharToWChar(title);

    HWND hwnd = CreateWindowExW(
        0,
        className,
        wTitle ? wTitle : L"DcisML",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT,
        width, height,
        nullptr, nullptr, w.impl_->instance, nullptr
    );

    delete[] wTitle;

    w.impl_->hwnd = hwnd;

    if (!hwnd) {
        w.DestroyAppWindow();
        return w;
    }

    SetImpl(hwnd, w.impl_);

    return w;
}

bool AppWindow::IsValid() const {
    return impl_ && impl_->hwnd;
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

void AppWindow::DestroyAppWindow()
{
    if (!impl_) return;

    if (impl_->memDC) { DeleteDC(impl_->memDC); impl_->memDC = nullptr; }
    if (impl_->dib) { DeleteObject(impl_->dib); impl_->dib = nullptr; }

    if (impl_->backDC) { DeleteDC(impl_->backDC); impl_->backDC = nullptr; }
    if (impl_->backDib) { DeleteObject(impl_->backDib); impl_->backDib = nullptr; }

    if (impl_->hwnd) {
        DestroyWindow(impl_->hwnd);
        impl_->hwnd = nullptr;
    }

    delete impl_;
    impl_ = nullptr;
}

static void PushEvent(Impl* impl, const AppEvent& e) {
    impl->events.push_back(e);
}

bool AppWindow::ProcessAppWindowEvents()
{
    if (!IsValid()) return false;

    // copy prev key state
    std::memcpy(impl_->prevKeyDown, impl_->keyDown, sizeof(impl_->keyDown));

    impl_->mouseDX = 0;
    impl_->mouseDY = 0;

    MSG msg;
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            impl_->shouldClose = true;
            AppEvent e; e.type = AppEventType::Quit;
            PushEvent(impl_, e);
        }

        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    bool escNow = impl_->keyDown[VK_ESCAPE];
    bool escPrev = impl_->prevKeyDown[VK_ESCAPE];
    if (escNow && !escPrev) {
        impl_->shouldClose = true;
        AppEvent e; e.type = AppEventType::Quit;
        PushEvent(impl_, e);
    }

    return !impl_->shouldClose;
}

void* AppWindow::GetNativeHwnd() const {
    return impl_ ? (void*)impl_->hwnd : nullptr;
}

void* AppWindow::GetNativeHinstance() const {
    return impl_ ? (void*)impl_->instance : nullptr;
}

bool AppWindow::PollAppEvent(AppEvent& outEvent)
{
    if (!impl_) return false;
    if (impl_->events.empty()) return false;

    outEvent = impl_->events.front();
    impl_->events.erase(impl_->events.begin());
    return true;
}

bool AppWindow::IsAppKeyDown(int key) const
{
    if (!impl_) return false;
    if (key < 0 || key > 255) return false;
    return impl_->keyDown[key];
}

bool AppWindow::IsAppMouseDown(AppMouseButton button) const
{
    if (!impl_) return false;
    const int b = (int)button;
    if (b < 0 || b >= 3) return false;
    return impl_->mouseDown[b];
}

void AppWindow::GetAppMousePosition(int& outX, int& outY) const
{
    if (!impl_) { outX = 0; outY = 0; return; }
    outX = impl_->mouseX;
    outY = impl_->mouseY;
}

void AppWindow::GetAppMouseDelta(int& outX, int& outY) const
{
    if (!impl_) { outX = 0; outY = 0; return; }
    outX = impl_->mouseDX;
    outY = impl_->mouseDY;
}

void AppWindow::GetAppWindowSize(int& outW, int& outH) const
{
    if (!impl_) { outW = 0; outH = 0; return; }
    outW = impl_->winW;
    outH = impl_->winH;
}

void AppWindow::PresentAppWindow(const uint32_t* pixels, int width, int height)
{
    if (!IsValid()) return;
    if (!pixels || width <= 0 || height <= 0) return;

    EnsureDIB(impl_, width, height);

    uint32_t* dst = (uint32_t*)impl_->dibPixels;
    const uint32_t* src = pixels;

    const int count = width * height;
    for (int i = 0; i < count; i++) {
        uint32_t c = src[i];          // AARRGGBB
        uint32_t a = (c & 0xFF000000);
        uint32_t r = (c & 0x00FF0000) >> 16;
        uint32_t g = (c & 0x0000FF00);
        uint32_t b = (c & 0x000000FF) << 16;
        dst[i] = a | b | g | r;       // AABBGGRR
    }

    RECT rc{};
    GetClientRect(impl_->hwnd, &rc);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    if (winW <= 0 || winH <= 0) return;

    EnsureBackDIB(impl_, winW, winH);

    // letterbox scale
    float sx = (float)winW / (float)width;
    float sy = (float)winH / (float)height;
    float s = (sx < sy) ? sx : sy;

    int dstW = (int)std::lround(width * s);
    int dstH = (int)std::lround(height * s);
    int dstX = (winW - dstW) / 2;
    int dstY = (winH - dstH) / 2;

    // рисуем ВСЁ во внутренний backbuffer окна
    PatBlt(impl_->backDC, 0, 0, winW, winH, BLACKNESS);

    // качество scaling (можно COLORONCOLOR если хочешь “nearest”)
    SetStretchBltMode(impl_->backDC, HALFTONE);
    SetBrushOrgEx(impl_->backDC, 0, 0, nullptr);

    StretchBlt(
        impl_->backDC,
        dstX, dstY, dstW, dstH,
        impl_->memDC,
        0, 0, width, height,
        SRCCOPY
    );

    // и только ОДИН blit в окно
    HDC wndDC = GetDC(impl_->hwnd);
    BitBlt(wndDC, 0, 0, winW, winH, impl_->backDC, 0, 0, SRCCOPY);
    ReleaseDC(impl_->hwnd, wndDC);
}

// ----------------------------
// Win32 message proc
// ----------------------------

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    Impl* impl = GetImpl(hwnd);

    switch (uMsg) {
    case WM_CLOSE:
        if (impl) {
            impl->shouldClose = true;
            AppEvent e; e.type = AppEventType::Quit;
            PushEvent(impl, e);
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_SIZE:
        if (impl) {
            impl->winW = LOWORD(lParam);
            impl->winH = HIWORD(lParam);
            AppEvent e; e.type = AppEventType::Resize;
            e.resize.width = impl->winW;
            e.resize.height = impl->winH;
            PushEvent(impl, e);
        }
        return 0;

    case WM_MOUSEMOVE:
        if (impl) {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);

            if (impl->mouseHasPrev) {
                impl->mouseDX += (x - impl->prevMouseX);
                impl->mouseDY += (y - impl->prevMouseY);
            } else {
                impl->mouseHasPrev = true;
            }

            impl->prevMouseX = x;
            impl->prevMouseY = y;

            impl->mouseX = x;
            impl->mouseY = y;

            AppEvent e; e.type = AppEventType::MouseMove;
            e.mouseMove.x = x;
            e.mouseMove.y = y;
            PushEvent(impl, e);
        }
        return 0;

    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
        if (impl) {
            bool down = (uMsg == WM_LBUTTONDOWN || uMsg == WM_RBUTTONDOWN || uMsg == WM_MBUTTONDOWN);
            AppMouseButton btn = AppMouseButton::Left;
            if (uMsg == WM_RBUTTONDOWN || uMsg == WM_RBUTTONUP) btn = AppMouseButton::Right;
            if (uMsg == WM_MBUTTONDOWN || uMsg == WM_MBUTTONUP) btn = AppMouseButton::Middle;

            impl->mouseDown[(int)btn] = down;

            AppEvent e;
            e.type = down ? AppEventType::MouseDown : AppEventType::MouseUp;
            e.mouseBtn.button = btn;
            e.mouseBtn.x = impl->mouseX;
            e.mouseBtn.y = impl->mouseY;
            PushEvent(impl, e);
        }
        return 0;

    case WM_MOUSEWHEEL:
        if (impl) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            AppEvent e; e.type = AppEventType::MouseWheel;
            e.wheel.delta = delta;
            PushEvent(impl, e);
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (impl) {
            int vk = (int)wParam;
            if (vk >= 0 && vk <= 255) {
                bool wasDown = impl->keyDown[vk];
                impl->keyDown[vk] = true;

                AppEvent e; e.type = AppEventType::KeyDown;
                e.key.key = vk;
                e.key.repeat = wasDown;
                PushEvent(impl, e);
            }
        }
        return 0;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (impl) {
            int vk = (int)wParam;
            if (vk >= 0 && vk <= 255) {
                impl->keyDown[vk] = false;

                AppEvent e; e.type = AppEventType::KeyUp;
                e.key.key = vk;
                e.key.repeat = false;
                PushEvent(impl, e);
            }
        }
        return 0;
    default:
        return DefWindowProcW(hwnd, uMsg, wParam, lParam);
    }
}

#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>

const char** AppWindow::GetRequiredVulkanInstanceExtensions(uint32_t* extentions_count, bool debug) const
{
    static const char* extensions[3];

    extensions[0] = VK_KHR_SURFACE_EXTENSION_NAME;
    extensions[1] = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;

    if (debug) {
        extensions[2] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
        *extentions_count = 3;
    } else {
        *extentions_count = 2;
    }

    return extensions;
}

}

#endif
