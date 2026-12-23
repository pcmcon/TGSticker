#ifndef TG_GUI_H
#define TG_GUI_H

#include <windows.h>
#include <commctrl.h>
#include <wincodec.h>
#include "tg_download.h"

enum {
    /* 布局和启用逻辑按连续的控件编号遍历。新增控件时需同时检查这些编号区间。 */
    ID_LINK_LABEL = 100, ID_LINK, ID_PARSE, ID_SETTINGS,
    ID_TOKEN_LABEL, ID_TOKEN, ID_PARALLEL_LABEL, ID_PARALLEL, ID_TEST, ID_IMPORT,
    ID_PROXY_LABEL, ID_MODE, ID_ADDRESS, ID_USER, ID_PASSWORD, ID_PROXY_HINT,
    ID_TITLE, ID_COUNT, ID_ALL, ID_REVERSE, ID_NONE, ID_GRID,
    ID_FORMAT_LABEL, ID_FORMAT, ID_KEEP, ID_CONFLICT_LABEL, ID_CONFLICT,
#ifdef TG_ENABLE_ANIMATION
    ID_VIDEO_LABEL, ID_VIDEO_SIZE, ID_VIDEO_FPS, ID_VIDEO_FRAME,
#endif
    ID_DIR_LABEL, ID_OUTPUT, ID_BROWSE, ID_PROGRESS, ID_DOWNLOAD, ID_CANCEL,
    ID_STATUS, ID_END
};

/* 从 WM_APP 开始分配应用消息。消息队列只传参数值，不会复制指针指向的对象。 */
enum { WM_TG_SET = WM_APP + 1, WM_TG_IMAGE, WM_TG_PROGRESS, WM_TG_DONE };
enum { PREVIEW_LIMIT = 200, PREVIEW_SIDE = 144 };
typedef enum { JOB_CHECK, JOB_PARSE, JOB_DOWNLOAD } job_kind;

/* 主线程在启动前复制全部输入。工作线程独占会话，取消标志使用原子操作。 */
typedef struct {
    HWND window;
    HANDLE thread;
    LONG cancel;
    job_kind kind;
    tg_config config;
    char token[257], user[512], password[512];
    const char *format;
    unsigned size, fps, frame;
    tg_set_name name;
    tg_set parsed;
    const tg_set *source; /* 只读借用，线程退出前主窗口不替换列表。 */
    char *selection;
    size_t total, completed, previews;
    tg_result result;
    tg_summary summary;
    tg_check_report check;
    const char *detail;
} gui_job;

typedef struct {
    HWND window;
    HFONT font;
    UINT dpi;
    bool expanded, closing, updating;
    tg_config config;
    tg_set set;
    /* 非空表示任务仍归窗口管理。收到完成消息并等线程退出后才释放。 */
    gui_job *job;
    HIMAGELIST images;
    HBITMAP previews[PREVIEW_LIMIT];
    size_t selected;
} gui_state;

HWND create_main_window(HINSTANCE instance, gui_state *state);
unsigned __stdcall run_job(void *arg);
HBITMAP decode_preview(IWICImagingFactory *factory, const tg_thumbnail *thumbnail);
void set_dpi(gui_state *state, UINT dpi);
void from_utf8(const char *text, wchar_t *out, int capacity);
bool create_controls(gui_state *state);
void layout(gui_state *state);
void update_controls(gui_state *state);
void show_set(gui_state *state, const tg_set *set);
void set_preview(gui_state *state, size_t index, HBITMAP image);
void clear_set(gui_state *state);
void select_items(gui_state *state, int command);
void update_count(gui_state *state);

#endif
