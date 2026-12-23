#include "gui.h"

#include <commdlg.h>
#include <process.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void status(gui_state *s, const wchar_t *message)
{
    SetDlgItemTextW(s->window, ID_STATUS, message);
}

static void status_utf8(gui_state *s, const char *message)
{
    wchar_t text[512];
    from_utf8(message, text, 512);
    status(s, text);
}

static bool get_text(HWND window, int id, char *target, int capacity)
{
    wchar_t wide[4096];
    int length = GetDlgItemTextW(window, id, wide, 4096);
    bool ok = length == GetWindowTextLengthW(GetDlgItem(window, id)) &&
              WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, target, capacity,
                                  NULL, NULL) > 0;
    SecureZeroMemory(wide, sizeof(wide));
    return ok;
}

static void apply_config(gui_state *s)
{
    HWND w = s->window;
    wchar_t text[4096];
    from_utf8(s->config.output, text, 4096);
    SetDlgItemTextW(w, ID_OUTPUT, text);
    from_utf8(s->config.proxy, text, 4096);
    SetDlgItemTextW(w, ID_ADDRESS, text);
    SendDlgItemMessageW(w, ID_PARALLEL, CB_SETCURSEL, s->config.concurrency - 1, 0);
    SendDlgItemMessageW(w, ID_MODE, CB_SETCURSEL, s->config.mode, 0);
    SendDlgItemMessageW(w, ID_CONFLICT, CB_SETCURSEL, s->config.conflict, 0);
    CheckDlgButton(w, ID_KEEP, s->config.keep_original ? BST_CHECKED : BST_UNCHECKED);
    update_controls(s);
}

static void import_config(gui_state *s)
{
    wchar_t path[4096] = {0};
    OPENFILENAMEW picker = {.lStructSize = sizeof(picker), .hwndOwner = s->window,
        .lpstrTitle = L"载入 TGSticker 配置", .lpstrFilter = L"JSON 配置文件\0*.json\0",
        .lpstrFile = path, .nMaxFile = 4096,
        .Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT};
    if (!GetOpenFileNameW(&picker)) return;
    char utf8[4096];
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, -1, utf8, sizeof(utf8),
                             NULL, NULL)) {
        status(s, L"配置文件路径过长或无效。");
        return;
    }
    tg_config config;
    const char *error = tg_config_load(&config, utf8);
    if (!error) error = tg_config_validate(&config);
    if (error) {
        status_utf8(s, error);
        return;
    }
    s->config = config;
    SetDlgItemTextW(s->window, ID_USER, L"");
    SetDlgItemTextW(s->window, ID_PASSWORD, L"");
    apply_config(s);
    status(s, L"已载入配置。不会将凭据写回文件。");
}

static void choose_folder(gui_state *s)
{
    IFileOpenDialog *dialog = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IFileOpenDialog, (void **)&dialog);
    if (FAILED(hr)) {
        status(s, L"无法打开目录选择器，请直接输入保存路径。");
        return;
    }
    DWORD flags;
    IShellItem *folder = NULL;
    PWSTR path = NULL;
    hr = IFileOpenDialog_GetOptions(dialog, &flags);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_SetOptions(dialog, flags | FOS_PICKFOLDERS |
                                        FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_Show(dialog, s->window);
    if (SUCCEEDED(hr)) hr = IFileOpenDialog_GetResult(dialog, &folder);
    if (SUCCEEDED(hr)) hr = IShellItem_GetDisplayName(folder, SIGDN_FILESYSPATH, &path);
    if (SUCCEEDED(hr)) SetDlgItemTextW(s->window, ID_OUTPUT, path);
    else if (hr != HRESULT_FROM_WIN32(ERROR_CANCELLED)) status(s, L"无法获取目录，请手动输入。");
    CoTaskMemFree(path);
    if (folder) IShellItem_Release(folder);
    IFileOpenDialog_Release(dialog);
}

/* 只读取复选框，避免把列表的焦点或蓝色高亮误当成下载选择。 */
static bool collect_selection(gui_state *s, gui_job *job)
{
    HWND grid = GetDlgItem(s->window, ID_GRID);
    size_t capacity = s->set.count * 12 + 1;
    job->selection = calloc(capacity, 1);
    if (!job->selection) return false;
    size_t used = 0;
    for (int i = 0; i < (int)s->set.count; ++i) {
        if (!ListView_GetCheckState(grid, i)) continue;
        int n = snprintf(job->selection + used, capacity - used, "%s%d", used ? "," : "", i + 1);
        if (n < 0 || (size_t)n >= capacity - used) return false;
        used += (size_t)n;
        ++job->total;
    }
    return job->total > 0;
}

static const wchar_t *prepare(gui_state *s, gui_job *job)
{
    HWND w = s->window;
    job->window = w;
    job->config = s->config;
    job->config.concurrency = (unsigned)(SendDlgItemMessageW(w, ID_PARALLEL, CB_GETCURSEL, 0, 0) + 1);
    job->config.mode = (tg_proxy_mode)SendDlgItemMessageW(w, ID_MODE, CB_GETCURSEL, 0, 0);
    if (!get_text(w, ID_TOKEN, job->token, sizeof(job->token))) return L"Token 过长或编码无效。";
    if (job->kind != JOB_CHECK && !*job->token) {
        if (!s->expanded) SendDlgItemMessageW(w, ID_SETTINGS, BM_CLICK, 0, 0);
        SetFocus(GetDlgItem(w, ID_TOKEN));
        return L"请在网络设置中填写 Bot Token。";
    }
    if (job->config.mode == TG_MANUAL) {
        if (!get_text(w, ID_ADDRESS, job->config.proxy, sizeof(job->config.proxy)) ||
            !get_text(w, ID_USER, job->user, sizeof(job->user)) ||
            !get_text(w, ID_PASSWORD, job->password, sizeof(job->password))) {
            return L"代理地址或认证信息过长。";
        }
        if (job->password[0] && !job->user[0]) return L"使用代理密码时请填写代理用户名。";
    }
    if (job->kind == JOB_PARSE) {
        char link[1024];
        if (!get_text(w, ID_LINK, link, sizeof(link)) || !tg_parse_link(link, &job->name))
            return L"请输入有效的贴纸包短名称或 https://t.me/addstickers/ 链接。";
    }
    if (job->kind == JOB_DOWNLOAD) {
        if (!collect_selection(s, job)) return L"请选择要下载的贴纸。";
        if (!get_text(w, ID_OUTPUT, job->config.output, sizeof(job->config.output)) ||
            !job->config.output[0]) return L"请检查保存目录。";
        job->source = &s->set;
        job->config.keep_original = IsDlgButtonChecked(w, ID_KEEP) == BST_CHECKED;
        job->config.conflict = (tg_conflict)SendDlgItemMessageW(w, ID_CONFLICT, CB_GETCURSEL, 0, 0);
        LRESULT index = SendDlgItemMessageW(w, ID_FORMAT, CB_GETCURSEL, 0, 0);
        job->format = index == 1 ? "png" : index == 2 ? "auto" : index == 3 ? "gif" : "original";
#ifdef TG_ENABLE_ANIMATION
        unsigned *fields[] = {&job->size, &job->fps, &job->frame};
        const unsigned limits[] = {1024, 60, 300};
        for (int i = 0; i < 3; ++i) {
            HWND box = GetDlgItem(w, ID_VIDEO_SIZE + i);
            if (!IsWindowEnabled(box) || !GetWindowTextLengthW(box)) continue;
            BOOL valid;
            unsigned value = GetDlgItemInt(w, ID_VIDEO_SIZE + i, &valid, FALSE);
            if (!valid || !value || value > limits[i])
                return L"动画最长边 1–1024，帧率 1–60，帧号 1–300。留空使用默认值。";
            *fields[i] = value;
        }
#endif
    }
    return NULL;
}

static void free_job(gui_job *job)
{
    free(job->selection);
    SecureZeroMemory(job, sizeof(*job));
    free(job);
}

static void start(gui_state *s, job_kind kind)
{
    if (s->job || s->closing) return;
    /* start 返回后线程还要读取任务，因此不能把局部结构体的地址传给线程。 */
    gui_job *job = calloc(1, sizeof(*job));
    if (!job) {
        status(s, L"无法分配任务内存。");
        return;
    }
    job->kind = kind;
    const wchar_t *error = prepare(s, job);
    if (error) {
        status(s, error);
        free_job(job);
        return;
    }
    if (kind == JOB_PARSE) clear_set(s);
    s->job = job;
    update_controls(s);
    SendDlgItemMessageW(s->window, ID_PROGRESS, PBM_SETRANGE32, 0, job->total ? job->total : 1);
    SendDlgItemMessageW(s->window, ID_PROGRESS, PBM_SETPOS, 0, 0);
    status(s, kind == JOB_CHECK ? L"正在测试网络连接…" :
              kind == JOB_PARSE ? L"正在读取贴纸包…" : L"正在下载选中的贴纸…");
    job->thread = (HANDLE)_beginthreadex(NULL, 0, run_job, job, 0, NULL);
    if (!job->thread) {
        s->job = NULL;
        free_job(job);
        update_controls(s);
        status(s, L"无法启动工作线程。");
    }
}

static void describe_result(gui_state *s, const gui_job *job)
{
    wchar_t text[640], reason[256];
    from_utf8(job->detail ? job->detail : job->result.message, reason, 256);
    if (job->result.code == TG_CANCELLED) {
        status(s, s->set.count && job->kind == JOB_PARSE ?
               L"已停止加载预览。仍可下载列表中的贴纸。" : L"已取消，已完成的文件已保留。");
        return;
    }
    if (job->kind == JOB_CHECK) {
        const tg_check_report *r = &job->check;
        wchar_t protocol[16];
        from_utf8(r->proxy_protocol, protocol, 16);
        const wchar_t *proxy = !r->proxy_known ? L"未知" : !r->used_proxy ? L"直连" :
                               r->tunnel ? L"已连接" : L"未建立";
        const wchar_t *auth = !r->auth_attempted ? (r->tls ? L"跳过（未提供 Token）" : L"未执行")
                              : r->authenticated ? L"通过" : L"失败";
        swprintf(text, 640, L"网络：%ls    代理隧道：%ls %ls    TLS：%ls    认证：%ls\n%ls",
                 r->connected ? L"已连接" : L"未连接", proxy, protocol, r->tls ? L"通过" : L"未通过或未执行",
                 auth, reason);
    } else if (job->kind == JOB_PARSE && !job->result.code) {
        swprintf(text, 640, L"共 %u 张，已加载 %u 张预览。%ls%ls",
                 (unsigned)s->set.count, (unsigned)job->previews,
                 s->set.count > PREVIEW_LIMIT ? L"仅预览前 200 张。" : L"",
                 *reason ? reason : L"点击贴纸可切换勾选。");
    } else if (job->kind == JOB_DOWNLOAD && job->completed) {
        swprintf(text, 640, L"已保存 %u，跳过 %u，失败 %u。%ls%ls",
                 (unsigned)job->summary.saved, (unsigned)job->summary.skipped,
                 (unsigned)job->summary.failed, job->summary.retained ? L"已保留原件。" : L"", reason);
    } else {
        status_utf8(s, job->result.message);
        return;
    }
    status(s, text);
}

static void finish(gui_state *s)
{
    gui_job *job = s->job;
    /* 工作线程的最后一次投递已完成，此时不会再等候任何 UI 操作。 */
    WaitForSingleObject(job->thread, INFINITE);
    CloseHandle(job->thread);
    if (job->parsed.items != s->set.items) tg_free_set(&job->parsed);
    if (!s->closing) {
        describe_result(s, job);
        if (!job->result.code) {
            SendDlgItemMessageW(s->window, ID_PROGRESS, PBM_SETPOS, 10000, 0);
        }
    }
    free_job(job);
    s->job = NULL;
    if (s->closing) DestroyWindow(s->window);
    else update_controls(s);
}

static void stop(gui_state *s)
{
    if (!s->job) return;
    InterlockedExchange(&s->job->cancel, 1);
    EnableWindow(GetDlgItem(s->window, ID_CANCEL), FALSE);
    status(s, s->closing ? L"正在停止任务并关闭窗口…" : L"正在取消…");
}

static void command(gui_state *s, int id, int event)
{
    if (id == ID_CANCEL || id == IDCANCEL) {
        stop(s);
    } else if (id == ID_SETTINGS) {
        s->expanded = !s->expanded;
        SetDlgItemTextW(s->window, ID_SETTINGS, s->expanded ? L"收起设置" : L"网络设置");
        layout(s);
    } else if (id == ID_ADDRESS && event == EN_CHANGE) {
        /* 更换代理主机时不能把原代理的凭据发送给新地址。 */
        SetDlgItemTextW(s->window, ID_USER, L"");
        SetDlgItemTextW(s->window, ID_PASSWORD, L"");
    } else if (id == ID_ALL || id == ID_REVERSE || id == ID_NONE) {
        select_items(s, id);
    } else if (!s->job) {
        if (id == ID_PARSE) start(s, JOB_PARSE);
        else if (id == ID_DOWNLOAD) start(s, JOB_DOWNLOAD);
        else if (id == ID_TEST) start(s, JOB_CHECK);
        else if (id == ID_BROWSE) choose_folder(s);
        else if (id == ID_IMPORT) import_config(s);
        else if ((id == ID_MODE || id == ID_FORMAT) && event == CBN_SELCHANGE) {
            update_controls(s);
            if (id == ID_MODE) {
                LRESULT mode = SendDlgItemMessageW(s->window, ID_MODE, CB_GETCURSEL, 0, 0);
                if (mode == TG_MANUAL)
                    status(s, L"代理地址支持 http://、https://、socks5:// 和 socks5h://。"
                              L"使用 socks5h 时由代理解析目标域名。");
                else status(s, L"代理模式已更改，请重新测试连接。");
            }
        } else if ((id == ID_LINK || id == ID_TOKEN) && event == EN_CHANGE && s->set.count) {
            clear_set(s);
            update_controls(s);
            status(s, L"链接或 Token 已更改，请重新解析。");
        }
    }
}

static LRESULT notify(gui_state *s, NMHDR *header)
{
    if (header->idFrom != ID_GRID) return 0;
    HWND grid = header->hwndFrom;
    if (header->code == LVN_ITEMCHANGED && !s->updating) {
        NMLISTVIEW *change = (NMLISTVIEW *)header;
        if ((change->uOldState ^ change->uNewState) & LVIS_STATEIMAGEMASK) update_count(s);
    } else if (header->code == NM_CLICK) {
        NMITEMACTIVATE *action = (NMITEMACTIVATE *)header;
        LVHITTESTINFO hit = {.pt = action->ptAction};
        int index = ListView_HitTest(grid, &hit);
        if (index >= 0 && (hit.flags & (LVHT_ONITEMICON | LVHT_ONITEMLABEL))) {
            bool checked = ListView_GetCheckState(grid, index);
            ListView_SetCheckState(grid, index, !checked);
        }
    } else if (header->code == LVN_KEYDOWN) {
        NMLVKEYDOWN *key = (NMLVKEYDOWN *)header;
        if (key->wVKey == 'A' && GetKeyState(VK_CONTROL) < 0) select_items(s, ID_ALL);
    } else if (header->code == NM_CUSTOMDRAW && !s->set.count) {
        NMCUSTOMDRAW *draw = (NMCUSTOMDRAW *)header;
        if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYPOSTPAINT;
        if (draw->dwDrawStage == CDDS_POSTPAINT) {
            RECT rect;
            GetClientRect(grid, &rect);
            SetBkMode(draw->hdc, TRANSPARENT);
            SetTextColor(draw->hdc, GetSysColor(COLOR_GRAYTEXT));
            DrawTextW(draw->hdc, L"输入贴纸包链接和 Bot Token，点击“解析”查看贴纸。", -1,
                      &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }
    return 0;
}

static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    gui_state *s = (gui_state *)GetWindowLongPtrW(w, GWLP_USERDATA);
    if (msg == WM_CREATE) {
        s = ((CREATESTRUCTW *)lp)->lpCreateParams;
        s->window = w;
        s->expanded = true;
        /* 把创建时传入的状态地址关联到这个窗口。后续消息只需窗口句柄就能找到它。 */
        SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)s);
        if (!create_controls(s)) return -1;
        set_dpi(s, GetDpiForWindow(w));
        tg_config_load(&s->config, NULL);
        apply_config(s);
        update_count(s);
        return 0;
    }
    if (!s) return DefWindowProcW(w, msg, wp, lp);
    switch (msg) {
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED && s->dpi) layout(s);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = (MINMAXINFO *)lp;
        info->ptMinTrackSize.x = MulDiv(680, (int)s->dpi, 96);
        info->ptMinTrackSize.y = MulDiv(510, (int)s->dpi, 96);
        return 0;
    }
    case WM_DPICHANGED: {
        RECT *rect = (RECT *)lp;
        set_dpi(s, LOWORD(wp));
        SetWindowPos(w, NULL, rect->left, rect->top, rect->right - rect->left,
                     rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_COMMAND:
        command(s, LOWORD(wp), HIWORD(wp));
        return 0;
    case WM_NOTIFY:
        return notify(s, (NMHDR *)lp);
    case WM_TG_SET:
        if (!s->job || lp != (LPARAM)&s->job->parsed || s->set.items) return 0;
        show_set(s, (const tg_set *)lp);
        SendDlgItemMessageW(w, ID_PROGRESS, PBM_SETRANGE32, 0,
                            s->set.count > PREVIEW_LIMIT ? PREVIEW_LIMIT : s->set.count);
        if (!s->closing) status(s, L"正在加载预览。可先勾选贴纸，也可以取消预览后直接下载。");
        return 0;
    case WM_TG_IMAGE:
        set_preview(s, wp, (HBITMAP)lp);
        SendDlgItemMessageW(w, ID_PROGRESS, PBM_SETPOS, wp + 1, 0);
        return 0;
    /* wp 是已完成数，lp 是包内原编号。只选第 3 张时，进度可以是 1/1，编号仍为 003。 */
    case WM_TG_PROGRESS: {
        if (!s->job) return 0;
        wchar_t text[128];
        swprintf(text, 128, L"正在下载  %u / %u    贴纸编号 %03u",
                 (unsigned)wp, (unsigned)s->job->total, (unsigned)lp);
        if (!s->closing) status(s, text);
        SendDlgItemMessageW(w, ID_PROGRESS, PBM_SETPOS, wp, 0);
        return 0;
    }
    case WM_TG_DONE:
        if (s->job) finish(s);
        return 0;
    /* 先请求取消并继续处理队列。立刻销毁窗口会让已投递的位图和完成通知无人接收。 */
    case WM_CLOSE:
        if (s->job) {
            s->closing = true;
            stop(s);
        } else DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        clear_set(s);
        ListView_SetImageList(GetDlgItem(w, ID_GRID), NULL, LVSIL_NORMAL);
        if (s->images) ImageList_Destroy(s->images);
        if (s->font) DeleteObject(s->font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND create_main_window(HINSTANCE instance, gui_state *state)
{
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
    if (!InitCommonControlsEx(&controls)) return NULL;
    WNDCLASSW cls = {.lpfnWndProc = window_proc, .hInstance = instance,
        .hIcon = LoadIconW(NULL, IDI_APPLICATION), .hCursor = LoadCursorW(NULL, IDC_ARROW),
        .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = L"TGStickerWindow"};
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return NULL;
    int dpi = (int)GetDpiForSystem();
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int width = MulDiv(820, dpi, 96), height = MulDiv(670, dpi, 96);
    if (width > work.right - work.left) width = work.right - work.left;
    if (height > work.bottom - work.top) height = work.bottom - work.top;
    return CreateWindowExW(0, cls.lpszClassName, L"TGSticker", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           (work.left + work.right - width) / 2, (work.top + work.bottom - height) / 2,
                           width, height, NULL, NULL, instance, state);
}
