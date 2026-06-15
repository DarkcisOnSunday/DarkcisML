#include "window.h"

int main() {
    auto window = dcis::AppWindow::CreateAppWindow("DcisML X11 Empty Window", 800, 600);

    if (!window.IsValid())
        return 1;

    while (window.ProcessAppWindowEvents()) {
        dcis::SleepAppMs(16);
    }

    window.DestroyAppWindow();
    return 0;
}
