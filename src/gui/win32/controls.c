#include "gui.h"

#include <stdio.h>
#include <string.h>

void from_utf8(const char *text, wchar_t *out, int capacity)
{
    if (!text || !MultiByteToWideChar(CP_UTF8, 0, text, -1, out, capacity)) out[0] = 0;
}

static int px(const gui_state *s, int value)
{
    return MulDiv(value, (int)s->dpi, 96);
}

static HWND control(HWND window, int id, const wchar_t *type, const wchar_t *text, DWORD style)
{
    bool edit = !wcscmp(type, WC_EDITW);
    DWORD extra = edit || id == ID_GRID ? WS_EX_CLIENTEDGE : 0;
    if (wcscmp(type, WC_STATICW) && id != ID_PROGRESS) style |= WS_TABSTOP;
    HWND child = CreateWindowExW(extra, type, edit ? L"" : text, WS_CHILD | WS_VISIBLE | style,
                                 0, 0, 0, 0, window, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (child && edit) {
        SendMessageW(child, EM_SETCUEBANNER, TRUE, (LPARAM)text);
        SendMessageW(child, EM_SETLIMITTEXT, id == ID_OUTPUT ? 4095 : id == ID_TOKEN ? 256 : 511, 0);
    }
    return child;
}

static void combo(HWND window, int id, const wchar_t *a, const wchar_t *b, const wchar_t *c)
{
    HWND box = control(window, id, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL);
    SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)a);
    SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)b);
    SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)c);
    SendMessageW(box, CB_SETCURSEL, 0, 0);
}

bool create_controls(gui_state *s)
{
    HWND w = s->window;
    control(w, ID_LINK_LABEL, WC_STATICW, L"贴纸包", SS_CENTERIMAGE);
    control(w, ID_LINK, WC_EDITW, L"粘贴 t.me/addstickers/ 链接或输入短名称", ES_AUTOHSCROLL);
    control(w, ID_PARSE, WC_BUTTONW, L"解析(&P)", BS_DEFPUSHBUTTON);
    control(w, ID_SETTINGS, WC_BUTTONW, L"收起设置", BS_PUSHBUTTON);
    control(w, ID_TOKEN_LABEL, WC_STATICW, L"Bot Token", SS_CENTERIMAGE);
    control(w, ID_TOKEN, WC_EDITW, L"输入机器人 Token，仅在本次运行中使用", ES_PASSWORD | ES_AUTOHSCROLL);
    control(w, ID_PARALLEL_LABEL, WC_STATICW, L"下载并发", SS_CENTERIMAGE);
    HWND parallel = control(w, ID_PARALLEL, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL);
    for (int i = 1; i <= TG_MAX_CONCURRENCY; ++i) {
        wchar_t number[12];
        swprintf(number, 12, L"%d", i);
        SendMessageW(parallel, CB_ADDSTRING, 0, (LPARAM)number);
    }
    control(w, ID_TEST, WC_BUTTONW, L"测试连接", BS_PUSHBUTTON);
    control(w, ID_IMPORT, WC_BUTTONW, L"载入配置…", BS_PUSHBUTTON);
    control(w, ID_PROXY_LABEL, WC_STATICW, L"代理", SS_CENTERIMAGE);
    combo(w, ID_MODE, L"自动（环境变量）", L"手动代理", L"强制直连");
    control(w, ID_ADDRESS, WC_EDITW, L"例如 socks5h://主机:端口", ES_AUTOHSCROLL);
    control(w, ID_USER, WC_EDITW, L"代理用户名", ES_AUTOHSCROLL);
    control(w, ID_PASSWORD, WC_EDITW, L"代理密码", ES_PASSWORD | ES_AUTOHSCROLL);
    control(w, ID_PROXY_HINT, WC_STATICW, L"", SS_CENTERIMAGE | SS_ENDELLIPSIS);
    control(w, ID_TITLE, WC_STATICW, L"贴纸预览", SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX);
    control(w, ID_COUNT, WC_STATICW, L"", SS_RIGHT | SS_CENTERIMAGE);
    control(w, ID_ALL, WC_BUTTONW, L"全选", BS_PUSHBUTTON);
    control(w, ID_REVERSE, WC_BUTTONW, L"反选", BS_PUSHBUTTON);
    control(w, ID_NONE, WC_BUTTONW, L"清空", BS_PUSHBUTTON);
    HWND grid = control(w, ID_GRID, WC_LISTVIEWW, L"", LVS_ICON | LVS_AUTOARRANGE |
                        LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | WS_VSCROLL);
    ListView_SetExtendedListViewStyle(grid, LVS_EX_CHECKBOXES | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(grid, RGB(255, 255, 255));
    ListView_SetTextBkColor(grid, CLR_NONE);
    control(w, ID_FORMAT_LABEL, WC_STATICW, L"输出格式", SS_CENTERIMAGE);
    combo(w, ID_FORMAT, L"原件", L"透明 PNG", L"自动");
#ifdef TG_ENABLE_ANIMATION
    SendDlgItemMessageW(w, ID_FORMAT, CB_ADDSTRING, 0, (LPARAM)L"动态 GIF");
    control(w, ID_VIDEO_LABEL, WC_STATICW, L"动画参数", SS_CENTERIMAGE);
    control(w, ID_VIDEO_SIZE, WC_EDITW, L"最长边（1–1024）", ES_NUMBER);
    control(w, ID_VIDEO_FPS, WC_EDITW, L"GIF 帧率（1–60）", ES_NUMBER);
    control(w, ID_VIDEO_FRAME, WC_EDITW, L"PNG 帧号（1–300）", ES_NUMBER);
#endif
    control(w, ID_KEEP, WC_BUTTONW, L"保留原件", BS_AUTOCHECKBOX);
    control(w, ID_CONFLICT_LABEL, WC_STATICW, L"同名文件", SS_CENTERIMAGE);
    combo(w, ID_CONFLICT, L"跳过", L"覆盖", L"自动重命名");
    control(w, ID_DIR_LABEL, WC_STATICW, L"保存目录", SS_CENTERIMAGE);
    control(w, ID_OUTPUT, WC_EDITW, L"请选择输出目录", ES_AUTOHSCROLL);
    control(w, ID_BROWSE, WC_BUTTONW, L"浏览…", BS_PUSHBUTTON);
    control(w, ID_PROGRESS, PROGRESS_CLASSW, L"", PBS_SMOOTH);
    control(w, ID_DOWNLOAD, WC_BUTTONW, L"下载选中(&D)", BS_PUSHBUTTON);
    control(w, ID_CANCEL, WC_BUTTONW, L"取消", BS_PUSHBUTTON);
    control(w, ID_STATUS, WC_STATICW, L"就绪。测试连接时可以留空 Bot Token。", SS_NOPREFIX);
    for (int id = ID_LINK_LABEL; id < ID_END; ++id) {
        if (!GetDlgItem(w, id)) return false;
    }
    return true;
}

static void proxy_fields(gui_state *s)
{
    HWND w = s->window;
    LRESULT mode = SendDlgItemMessageW(w, ID_MODE, CB_GETCURSEL, 0, 0);
    bool manual = mode == TG_MANUAL;
    for (int id = ID_ADDRESS; id <= ID_PASSWORD; ++id) {
        ShowWindow(GetDlgItem(w, id), s->expanded && manual ? SW_SHOWNA : SW_HIDE);
    }
    SetDlgItemTextW(w, ID_PROXY_HINT, mode == TG_DIRECT ?
        L"忽略代理环境变量，直接连接 Telegram。" :
        L"按环境变量选择代理，未匹配时可直连。");
    ShowWindow(GetDlgItem(w, ID_PROXY_HINT), s->expanded && !manual ? SW_SHOWNA : SW_HIDE);
}

/* 位置用 96 DPI 下的逻辑像素描述，列表吸收窗口高度的变化。 */
static void place(gui_state *s, int id, int x, int y, int width, int height)
{
    MoveWindow(GetDlgItem(s->window, id), px(s, x), px(s, y), px(s, width), px(s, height), TRUE);
}

void layout(gui_state *s)
{
    RECT area;
    GetClientRect(s->window, &area);
    int width = MulDiv(area.right, 96, (int)s->dpi);
    int height = MulDiv(area.bottom, 96, (int)s->dpi);
    int right = width - 16;
    int left = 96;
    int y = 14;
    place(s, ID_LINK_LABEL, 16, y, 78, 27);
    place(s, ID_LINK, left, y + 1, right - left - 200, 25);
    place(s, ID_PARSE, right - 192, y, 88, 28);
    place(s, ID_SETTINGS, right - 96, y, 96, 28);
    y += 36;
    for (int id = ID_TOKEN_LABEL; id <= ID_MODE; ++id) {
        ShowWindow(GetDlgItem(s->window, id), s->expanded ? SW_SHOWNA : SW_HIDE);
    }
    if (s->expanded) {
        place(s, ID_TOKEN_LABEL, 16, y, 78, 27);
        place(s, ID_TOKEN, left, y + 1, right - left - 330, 25);
        place(s, ID_PARALLEL_LABEL, right - 322, y, 66, 27);
        place(s, ID_PARALLEL, right - 254, y + 1, 54, 220);
        place(s, ID_TEST, right - 192, y, 88, 28);
        place(s, ID_IMPORT, right - 96, y, 96, 28);
        y += 36;
        place(s, ID_PROXY_LABEL, 16, y, 78, 27);
        place(s, ID_MODE, left, y + 1, 150, 132);
        place(s, ID_ADDRESS, left + 158, y + 1, right - left - 382, 25);
        place(s, ID_USER, right - 216, y + 1, 104, 25);
        place(s, ID_PASSWORD, right - 104, y + 1, 104, 25);
        place(s, ID_PROXY_HINT, left + 162, y, right - left - 162, 26);
        y += 36;
    }
    place(s, ID_TITLE, 16, y, right - 364, 26);
    place(s, ID_COUNT, right - 346, y, 142, 26);
    place(s, ID_ALL, right - 190, y, 58, 26);
    place(s, ID_REVERSE, right - 124, y, 58, 26);
    place(s, ID_NONE, right - 58, y, 58, 26);
    y += 33;
#ifdef TG_ENABLE_ANIMATION
    height -= 34;
#endif
    place(s, ID_GRID, 16, y, right - 16, height - y - 165);
    y = height - 153;
    place(s, ID_FORMAT_LABEL, 16, y, 78, 27);
    place(s, ID_FORMAT, left, y + 1, 144, 124);
    place(s, ID_KEEP, left + 160, y, 108, 26);
    place(s, ID_CONFLICT_LABEL, right - 220, y, 74, 26);
    place(s, ID_CONFLICT, right - 144, y + 1, 144, 120);
    y += 36;
#ifdef TG_ENABLE_ANIMATION
    place(s, ID_VIDEO_LABEL, 16, y, 78, 27);
    int field = (right - left - 16) / 3;
    place(s, ID_VIDEO_SIZE, left, y, field, 25);
    place(s, ID_VIDEO_FPS, left + field + 8, y, field, 25);
    place(s, ID_VIDEO_FRAME, left + 2 * field + 16, y, field, 25);
    y += 34;
#endif
    place(s, ID_DIR_LABEL, 16, y, 78, 26);
    place(s, ID_OUTPUT, left, y + 1, right - left - 104, 25);
    place(s, ID_BROWSE, right - 96, y, 96, 28);
    y += 38;
    place(s, ID_PROGRESS, 16, y + 6, right - 228, 18);
    place(s, ID_DOWNLOAD, right - 200, y, 112, 30);
    place(s, ID_CANCEL, right - 80, y, 80, 30);
    place(s, ID_STATUS, 16, y + 38, right - 16, 38);
    proxy_fields(s);
}

void update_controls(gui_state *s)
{
    HWND w = s->window;
    bool idle = !s->job;
    bool manual = SendDlgItemMessageW(w, ID_MODE, CB_GETCURSEL, 0, 0) == TG_MANUAL;
    proxy_fields(s);
#ifdef TG_ENABLE_ANIMATION
    LRESULT format = SendDlgItemMessageW(w, ID_FORMAT, CB_GETCURSEL, 0, 0);
#endif
    for (int id = ID_LINK; id <= ID_BROWSE; ++id) {
        bool enabled = idle;
        if (id == ID_SETTINGS || id == ID_TITLE || id == ID_COUNT || id == ID_PROXY_HINT) enabled = true;
        if (id >= ID_ADDRESS && id <= ID_PASSWORD) enabled = idle && manual;
        if (id == ID_GRID || (id >= ID_ALL && id <= ID_NONE)) {
            enabled = (id == ID_GRID || s->set.count) && (idle || s->job->kind == JOB_PARSE);
        }
#ifdef TG_ENABLE_ANIMATION
        if (id == ID_VIDEO_SIZE) enabled = idle && format > 0;
        if (id == ID_VIDEO_FPS) enabled = idle && (format == 3 ||
            (format == 2 && !strcmp(s->config.animated_format, "gif")));
        if (id == ID_VIDEO_FRAME) enabled = idle && format == 1;
#endif
        if (id == ID_KEEP) enabled = idle && SendDlgItemMessageW(w, ID_FORMAT, CB_GETCURSEL, 0, 0) > 0;
        EnableWindow(GetDlgItem(w, id), enabled);
    }
    EnableWindow(GetDlgItem(w, ID_DOWNLOAD), idle && s->selected);
    EnableWindow(GetDlgItem(w, ID_CANCEL), !idle && !s->closing);
}

void update_count(gui_state *s)
{
    HWND grid = GetDlgItem(s->window, ID_GRID);
    s->selected = 0;
    for (int i = 0; i < (int)s->set.count; ++i) {
        if (ListView_GetCheckState(grid, i)) ++s->selected;
    }
    wchar_t text[64];
    swprintf(text, 64, L"已选 %u / %u", (unsigned)s->selected, (unsigned)s->set.count);
    SetDlgItemTextW(s->window, ID_COUNT, text);
    EnableWindow(GetDlgItem(s->window, ID_DOWNLOAD), !s->job && s->selected);
}

void select_items(gui_state *s, int command)
{
    HWND grid = GetDlgItem(s->window, ID_GRID);
    s->updating = true;
    SendMessageW(grid, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < (int)s->set.count; ++i) {
        bool checked = command == ID_ALL || (command == ID_REVERSE && !ListView_GetCheckState(grid, i));
        ListView_SetCheckState(grid, i, checked);
    }
    SendMessageW(grid, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(grid, NULL, TRUE);
    s->updating = false;
    update_count(s);
}

static void draw_preview(gui_state *s, size_t index)
{
    int side = px(s, 72);
    HBITMAP scaled = CopyImage(s->previews[index], IMAGE_BITMAP, side, side, LR_CREATEDIBSECTION);
    if (!scaled || !s->images) {
        if (scaled) DeleteObject(scaled);
        return;
    }
    /* 图像列表复制缩放结果。添加后可销毁临时位图，原预览仍需保留以便 DPI 变化时重绘。 */
    int image = ImageList_Add(s->images, scaled, NULL);
    DeleteObject(scaled);
    if (image < 0) return;
    LVITEMW item = {.mask = LVIF_IMAGE, .iItem = (int)index, .iImage = image};
    ListView_SetItem(GetDlgItem(s->window, ID_GRID), &item);
}

void set_preview(gui_state *s, size_t index, HBITMAP image)
{
    if (!image) return;
    if (index >= s->set.count || index >= PREVIEW_LIMIT || s->closing) {
        DeleteObject(image);
        return;
    }
    s->previews[index] = image;
    draw_preview(s, index);
}

/* 第 0 个图标供未加载、无缩略图或解码失败的条目复用。 */
static void add_placeholder(gui_state *s, int side)
{
    HDC screen = GetDC(s->window);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP image = CreateCompatibleBitmap(screen, side, side);
    ReleaseDC(s->window, screen);
    if (memory && image) {
        HGDIOBJ old_bitmap = SelectObject(memory, image);
        HGDIOBJ old_font = SelectObject(memory, s->font ? s->font : GetStockObject(DEFAULT_GUI_FONT));
        RECT rect = {0, 0, side, side};
        FillRect(memory, &rect, GetSysColorBrush(COLOR_BTNFACE));
        SetBkMode(memory, TRANSPARENT);
        SetTextColor(memory, GetSysColor(COLOR_GRAYTEXT));
        DrawTextW(memory, L"暂无预览", -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(memory, old_font);
        SelectObject(memory, old_bitmap);
        ImageList_Add(s->images, image, NULL);
    }
    if (memory) DeleteDC(memory);
    if (image) DeleteObject(image);
}

static void reset_images(gui_state *s)
{
    HWND grid = GetDlgItem(s->window, ID_GRID);
    int side = px(s, 72);
    HIMAGELIST old = s->images;
    s->images = ImageList_Create(side, side, ILC_COLOR24, 1, 10);
    ListView_SetImageList(grid, s->images, LVSIL_NORMAL);
    if (old) ImageList_Destroy(old);
    if (s->images) add_placeholder(s, side);
    ListView_SetIconSpacing(grid, px(s, 114), px(s, 110));
    for (size_t i = 0; i < PREVIEW_LIMIT; ++i) {
        if (s->previews[i]) draw_preview(s, i);
    }
}

void set_dpi(gui_state *s, UINT dpi)
{
    s->dpi = dpi;
    NONCLIENTMETRICSW metrics = {.cbSize = sizeof(metrics)};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) {
        HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
        if (font) {
            for (int id = ID_LINK_LABEL; id < ID_END; ++id) {
                SendDlgItemMessageW(s->window, id, WM_SETFONT, (WPARAM)font, TRUE);
            }
            if (s->font) DeleteObject(s->font);
            s->font = font;
        }
    }
    reset_images(s);
    layout(s);
}

void clear_set(gui_state *s)
{
    s->updating = true;
    ListView_DeleteAllItems(GetDlgItem(s->window, ID_GRID));
    for (size_t i = 0; i < PREVIEW_LIMIT; ++i) {
        if (s->previews[i]) DeleteObject(s->previews[i]);
        s->previews[i] = NULL;
    }
    if (s->images) {
        ImageList_RemoveAll(s->images);
        add_placeholder(s, px(s, 72));
    }
    tg_free_set(&s->set);
    s->updating = false;
    SetDlgItemTextW(s->window, ID_TITLE, L"贴纸预览");
    update_count(s);
}

void show_set(gui_state *s, const tg_set *set)
{
    HWND grid = GetDlgItem(s->window, ID_GRID);
    /* 接管 items，工作线程随后只读该数组，收到完成通知前不释放。 */
    s->set = *set;
    wchar_t title[512];
    from_utf8(set->title, title, 512);
    SetDlgItemTextW(s->window, ID_TITLE, title);
    s->updating = true;
    for (int i = 0; i < (int)set->count; ++i) {
        wchar_t label[48];
        tg_media type = set->items[i].media;
        swprintf(label, 48, L"%03d  %ls", i + 1, type == TG_STATIC ? L"静态" :
                 type == TG_VIDEO ? L"视频" : L"动画");
        LVITEMW item = {.mask = LVIF_TEXT | LVIF_IMAGE, .iItem = i, .pszText = label,
                        .iImage = 0};
        ListView_InsertItem(grid, &item);
    }
    select_items(s, ID_ALL);
    update_controls(s);
}
