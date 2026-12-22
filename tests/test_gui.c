#include "gui.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 使用真实窗口过程和控件，但不显示窗口、不操作用户桌面。 */
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "GUI check failed at line %d\n", __LINE__); return 1; \
} } while (0)

static void click(HWND window, int id)
{
    SendDlgItemMessageW(window, id, BM_CLICK, 0, 0);
}

static void choose(HWND w, int id, int index)
{
    SendDlgItemMessageW(w, id, CB_SETCURSEL, index, 0);
    SendMessageW(w, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), (LPARAM)GetDlgItem(w, id));
}

static bool contains(HWND w, const wchar_t *text)
{
    wchar_t line[1024];
    GetDlgItemTextW(w, ID_STATUS, line, 1024);
    return wcsstr(line, text) != NULL;
}

static bool pump(gui_state *s, DWORD timeout)
{
    ULONGLONG deadline = GetTickCount64() + timeout;
    while (s->job && GetTickCount64() < deadline) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (s->job) MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
    return !s->job;
}

/* 可选的布局检查只绘制本测试创建的空白或虚构数据窗口。 */
static bool render(HWND window, const char *file)
{
    RECT rect;
    GetClientRect(window, &rect);
    HDC dc = CreateCompatibleDC(NULL);
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = rect.right;
    info.bmiHeader.biHeight = -rect.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bitmap) {
        DeleteDC(dc);
        return false;
    }
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT full;
    POINT origin = {0, 0};
    GetWindowRect(window, &full);
    ClientToScreen(window, &origin);
    SetViewportOrgEx(dc, full.left - origin.x, full.top - origin.y, NULL);
    SendMessageW(window, WM_PRINT, (WPARAM)dc, PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND);
    GdiFlush();
    png_image image = {0};
    image.version = PNG_IMAGE_VERSION;
    image.width = (png_uint_32)rect.right;
    image.height = (png_uint_32)rect.bottom;
    image.format = PNG_FORMAT_BGRA;
    for (size_t i = 3; i < PNG_IMAGE_SIZE(image); i += 4) ((BYTE *)bits)[i] = 255;
    bool ok = png_image_write_to_file(&image, file, 0, bits, 0, NULL) != 0;
    png_image_free(&image);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return ok;
}

static int smoke(gui_state *s, bool capture)
{
    HWND w = s->window;
    HWND grid = GetDlgItem(w, ID_GRID);
    CHECK(!IsWindowEnabled(GetDlgItem(w, ID_DOWNLOAD)));
    CHECK(GetWindowLongW(GetDlgItem(w, ID_TOKEN), GWL_STYLE) & ES_PASSWORD);
    CHECK(GetWindowLongW(GetDlgItem(w, ID_PASSWORD), GWL_STYLE) & ES_PASSWORD);
    CHECK(!IsWindowEnabled(GetDlgItem(w, ID_ADDRESS)));
    CHECK(SendDlgItemMessageW(w, ID_MODE, CB_GETCURSEL, 0, 0) == TG_AUTO);
    CHECK(SendDlgItemMessageW(w, ID_FORMAT, CB_GETCURSEL, 0, 0) == 0);
    CHECK(SendDlgItemMessageW(w, ID_CONFLICT, CB_GETCURSEL, 0, 0) == TG_SKIP);
    if (capture) CHECK(render(w, "start.png"));
    click(w, ID_SETTINGS);
    CHECK(!s->expanded);
    click(w, ID_SETTINGS);
    choose(w, ID_MODE, TG_MANUAL);
    CHECK(IsWindowEnabled(GetDlgItem(w, ID_USER)));
    SetDlgItemTextW(w, ID_USER, L"test");
    SetDlgItemTextW(w, ID_PASSWORD, L"test");
    SetDlgItemTextW(w, ID_ADDRESS, L"http://localhost:1234");
    CHECK(GetWindowTextLengthW(GetDlgItem(w, ID_PASSWORD)) == 0);
    CHECK(GetWindowTextLengthW(GetDlgItem(w, ID_USER)) == 0);
    choose(w, ID_MODE, TG_DIRECT);
    CHECK(!IsWindowEnabled(GetDlgItem(w, ID_PASSWORD)));
    CHECK(SendDlgItemMessageW(w, ID_PARALLEL, CB_GETCURSEL, 0, 0) == 0);
    choose(w, ID_PARALLEL, 1);
    SetDlgItemTextW(w, ID_LINK, L"example");
    click(w, ID_PARSE);
    CHECK(!s->job && contains(w, L"Token"));

    tg_set fake = {.count = 3, .title = "测试贴纸"};
    fake.items = calloc(fake.count, sizeof(*fake.items));
    CHECK(fake.items);
    fake.items[1].media = TG_ANIMATED;
    fake.items[2].media = TG_VIDEO;
    show_set(s, &fake);
    CHECK(s->selected == 3 && ListView_GetItemCount(grid) == 3);
    click(w, ID_NONE);
    CHECK(s->selected == 0);
    ListView_SetCheckState(grid, 1, TRUE);
    CHECK(s->selected == 1);
    click(w, ID_REVERSE);
    CHECK(s->selected == 2 && !ListView_GetCheckState(grid, 1));
    choose(w, ID_FORMAT, 1);
    CHECK(IsWindowEnabled(GetDlgItem(w, ID_KEEP)));
#ifdef TG_ENABLE_ANIMATION
    CHECK(IsWindowEnabled(GetDlgItem(w, ID_VIDEO_FRAME)));
    CHECK(!IsWindowEnabled(GetDlgItem(w, ID_VIDEO_FPS)));
    choose(w, ID_FORMAT, 3);
    CHECK(!IsWindowEnabled(GetDlgItem(w, ID_VIDEO_FRAME)));
    CHECK(IsWindowEnabled(GetDlgItem(w, ID_VIDEO_FPS)));
    CHECK(IsWindowEnabled(GetDlgItem(w, ID_VIDEO_SIZE)));
#endif
    IWICImagingFactory *factory = NULL;
    CHECK(SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                     &IID_IWICImagingFactory, (void **)&factory)));
    for (int i = 0; i < 2; ++i) {
        unsigned char bytes[4096];
        FILE *f = fopen(i ? "preview.jpg" : "alpha.webp", "rb");
        CHECK(f);
        tg_thumbnail thumb = {bytes, fread(bytes, 1, sizeof(bytes), f)};
        fclose(f);
        HBITMAP image = decode_preview(factory, &thumb);
        CHECK(image);
        set_preview(s, (size_t)i, image);
        thumb.length = 8;
        CHECK(!decode_preview(factory, &thumb));
    }
    IWICImagingFactory_Release(factory);
    CHECK(ImageList_GetImageCount(s->images) == 3);
    SetDlgItemTextW(w, ID_STATUS, L"共 3 张，已加载 2 张预览。点击贴纸可切换勾选。");
    click(w, ID_SETTINGS);
    if (capture) CHECK(render(w, "grid.png"));
    RECT bounds = {0, 0, 1120, 860};
    SendMessageW(w, WM_DPICHANGED, MAKELONG(144, 144), (LPARAM)&bounds);
    CHECK(s->dpi == 144 && s->selected == 2 && ImageList_GetImageCount(s->images) == 3);
    int x, y;
    CHECK(ImageList_GetIconSize(s->images, &x, &y) && x == 108 && y == 108);
    RECT area;
    GetClientRect(grid, &area);
    CHECK(area.right > 900 && area.bottom > 200);
    if (capture) CHECK(render(w, "scaled.png"));
    SetDlgItemTextW(w, ID_LINK, L"other");
    CHECK(!s->set.items && !s->selected);
    SendMessageW(w, WM_CLOSE, 0, 0);
    CHECK(!IsWindow(w));
    return 0;
}

static int integration(gui_state *s)
{
    HWND w = s->window;
    wchar_t value[512];
    CHECK(GetEnvironmentVariableW(L"TG_TEST_PORT", value, 512));
    CHECK(GetEnvironmentVariableW(L"HTTPS_PROXY", value, 512));
    choose(w, ID_MODE, TG_MANUAL);
    SetDlgItemTextW(w, ID_ADDRESS, value);
    SetDlgItemTextW(w, ID_USER, L"local");
    CHECK(GetEnvironmentVariableW(L"TG_PROXY_PASSWORD", value, 512));
    SetDlgItemTextW(w, ID_PASSWORD, value);
    click(w, ID_TEST);
    CHECK(s->job && pump(s, 4000));
    CHECK(contains(w, L"跳过") && contains(w, L"已连接") && contains(w, L"HTTP"));
    /* 更换到 SOCKS5H 后重新输入凭据，后续预览及下载必须全部走新代理。 */
    CHECK(GetEnvironmentVariableW(L"TG_TEST_SOCKS", value, 512));
    CHECK(_putenv_s("TG_TEST_LOCALHOST", "1") == 0);
    SetDlgItemTextW(w, ID_ADDRESS, value);
    CHECK(!GetWindowTextLengthW(GetDlgItem(w, ID_USER)));
    CHECK(!GetWindowTextLengthW(GetDlgItem(w, ID_PASSWORD)));
    SetDlgItemTextW(w, ID_USER, L"local");
    CHECK(GetEnvironmentVariableW(L"TG_PROXY_PASSWORD", value, 512));
    SetDlgItemTextW(w, ID_PASSWORD, value);
    CHECK(GetEnvironmentVariableW(L"TG_BOT_TOKEN", value, 512));
    SetDlgItemTextW(w, ID_TOKEN, value);
    SecureZeroMemory(value, sizeof(value));
    click(w, ID_TEST);
    CHECK(s->job && pump(s, 4000));
    CHECK(contains(w, L"认证：通过") && contains(w, L"SOCKS5H"));

    CHECK(SendDlgItemMessageW(w, ID_PARALLEL, CB_GETCURSEL, 0, 0) == 0);
    choose(w, ID_PARALLEL, 1);
    SetDlgItemTextW(w, ID_LINK, L"example");
    click(w, ID_PARSE);
    CHECK(s->job && pump(s, 4000));
    CHECK(s->selected == 3 && s->previews[0] && s->previews[1] && !s->previews[2]);
    ListView_SetCheckState(GetDlgItem(w, ID_GRID), 1, FALSE);
    CHECK(s->selected == 2);
    choose(w, ID_FORMAT, 1);
    SetDlgItemTextW(w, ID_OUTPUT, L"中文 图包");
    click(w, ID_DOWNLOAD);
    CHECK(s->job && s->job->config.concurrency == 2 && !IsWindowEnabled(GetDlgItem(w, ID_PARALLEL)));
    CHECK(pump(s, 4000));
#ifdef TG_ENABLE_ANIMATION
    CHECK(contains(w, L"已保存 1") && contains(w, L"FFmpeg") && contains(w, L"PATH"));
#else
    CHECK(contains(w, L"已保存 1") && contains(w, L"动画组件"));
#endif
    CHECK(SendDlgItemMessageW(w, ID_PROGRESS, PBM_GETPOS, 0, 0) == 2);
#ifdef TG_ENABLE_ANIMATION
    if (GetEnvironmentVariableW(L"TG_TEST_FFMPEG_DIR", value, 512)) {
        CHECK(SetEnvironmentVariableW(L"PATH", value));
        ListView_SetCheckState(GetDlgItem(w, ID_GRID), 0, FALSE);
#ifdef TG_ENABLE_TGS
        ListView_SetCheckState(GetDlgItem(w, ID_GRID), 1, TRUE);
#endif
        choose(w, ID_FORMAT, 3);
        SetDlgItemTextW(w, ID_VIDEO_SIZE, L"32");
        SetDlgItemTextW(w, ID_VIDEO_FPS, L"10");
        click(w, ID_DOWNLOAD);
        CHECK(s->job && pump(s, 4000));
#ifdef TG_ENABLE_TGS
        CHECK(contains(w, L"已保存 2") && contains(w, L"失败 0"));
#else
        CHECK(contains(w, L"已保存 1") && contains(w, L"失败 0"));
#endif
    }
#endif
    SetDlgItemTextW(w, ID_LINK, L"slow");
    click(w, ID_PARSE);
    CHECK(s->job && !pump(s, 100));
    click(w, ID_CANCEL);
    CHECK(pump(s, 3000) && contains(w, L"已取消"));
    SetDlgItemTextW(w, ID_LINK, L"busy");
    click(w, ID_PARSE);
    CHECK(s->job && pump(s, 4000));
    SetDlgItemTextW(w, ID_OUTPUT, L"取消");
    click(w, ID_DOWNLOAD);
    CHECK(s->job && !pump(s, 300));
    click(w, ID_CANCEL);
    CHECK(pump(s, 1500) && contains(w, L"已取消"));
    click(w, ID_DOWNLOAD);
    CHECK(s->job && !pump(s, 300));
    SendMessageW(w, WM_CLOSE, 0, 0);
    CHECK(s->closing && pump(s, 3000));
    CHECK(!IsWindow(w));
    return 0;
}

int main(int argc, char **argv)
{
    gui_state state = {0};
    CHECK(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)));
    CHECK(create_main_window(GetModuleHandleW(NULL), &state));
    int status = argc > 1 && !strcmp(argv[1], "integration") ?
        integration(&state) : smoke(&state, argc > 1 && !strcmp(argv[1], "render"));
    CoUninitialize();
    return status;
}
