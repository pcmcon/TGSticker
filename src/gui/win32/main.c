#include "gui.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR arguments, int show)
{
    (void)previous;
    (void)arguments;
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) return 1;
    gui_state state = {0};
    HWND window = create_main_window(instance, &state);
    if (!window) {
        MessageBoxW(NULL, L"无法创建 TGSticker 主窗口。", L"TGSticker", MB_ICONERROR);
        CoUninitialize();
        return 1;
    }
    ShowWindow(window, show);
    UpdateWindow(window);
    SetFocus(GetDlgItem(window, ID_LINK));

    MSG message;
    int received;
    while ((received = GetMessageW(&message, NULL, 0, 0)) > 0) {
        if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN &&
            message.hwnd == GetDlgItem(window, ID_LINK)) {
            SendDlgItemMessageW(window, ID_PARSE, BM_CLICK, 0, 0);
        } else if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    CoUninitialize();
    return received < 0 ? 1 : (int)message.wParam;
}
