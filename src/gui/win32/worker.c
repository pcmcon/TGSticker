#include "gui.h"

static bool cancelled(void *context)
{
    gui_job *job = context;
    /* 以原子操作读取主线程设置的取消标志。比较值和替换值均为零，不改变原值。 */
    return InterlockedCompareExchange(&job->cancel, 0, 0) != 0;
}

static void report(void *context, size_t number, const char *filename, tg_result result)
{
    (void)filename;
    gui_job *job = context;
    /* 在混合包的最终状态栏优先展示缺失的动画组件。 */
    if (result.code && (!job->detail || (result.code == TG_UNAVAILABLE &&
        job->source->items[number - 1].media != TG_STATIC))) job->detail = result.message;
    ++job->completed;
    PostMessageW(job->window, WM_TG_PROGRESS, job->completed, (LPARAM)number);
}

static void load_previews(gui_job *job, tg_session *session)
{
    IWICImagingFactory *factory = NULL;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IWICImagingFactory, (void **)&factory))) return;
    size_t count = job->parsed.count;
    if (count > PREVIEW_LIMIT) count = PREVIEW_LIMIT;
    for (size_t i = 0; i < count && !cancelled(job); ++i) {
        tg_sticker *item = &job->parsed.items[i];
        HBITMAP bitmap = NULL;
        if (item->thumbnail_id[0]) {
            tg_thumbnail preview;
            tg_result result = tg_get_thumbnail(session, item, &preview);
            if (!result.code) {
                bitmap = decode_preview(factory, &preview);
                tg_free_thumbnail(&preview);
            } else if (result.code != TG_UNAVAILABLE) {
                job->detail = result.message;
                break;
            }
        }
        /* 消息投递成功后，位图归窗口所有。失败时仍由本线程回收。 */
        if (!PostMessageW(job->window, WM_TG_IMAGE, i, (LPARAM)bitmap)) {
            if (bitmap) DeleteObject(bitmap);
            break;
        }
        if (bitmap) ++job->previews;
    }
    IWICImagingFactory_Release(factory);
}

unsigned __stdcall run_job(void *arg)
{
    gui_job *job = arg;
    /* 核心库不认识窗口类型，只把 context 原样传回本文件的进度和取消回调。 */
    tg_options options = {
        .size = job->size, .fps = job->fps, .frame = job->frame,
        .token = job->token, .format = job->format,
        .proxy_user = job->user[0] ? job->user : NULL, .proxy_password = job->password,
        .context = job, .cancelled = cancelled, .progress = report
    };
    tg_session *session;
    job->result = tg_open(&session, &job->config, &options);
    if (!job->result.code) {
        if (job->kind == JOB_CHECK) {
            job->result = tg_check(session, &job->check);
        } else if (job->kind == JOB_DOWNLOAD) {
            job->result = tg_download(session, job->source, job->selection, &job->summary);
        } else {
            job->result = tg_get_set(session, &job->name, &job->parsed);
            /* 列表在投递后只读，用户可以在缩略图加载期间先勾选。 */
            if (!job->result.code && !cancelled(job) &&
                PostMessageW(job->window, WM_TG_SET, 0, (LPARAM)&job->parsed)) {
                /* COM 的初始化按线程生效。即使界面线程已初始化，预览线程仍须自行初始化和配对清理。 */
                HRESULT initialized = CoInitializeEx(NULL, COINIT_MULTITHREADED);
                if (SUCCEEDED(initialized)) {
                    load_previews(job, session);
                    CoUninitialize();
                }
            }
        }
        tg_close(session);
    }
    if (cancelled(job)) job->result = (tg_result){TG_CANCELLED, "已取消。"};
    SecureZeroMemory(job->token, sizeof(job->token));
    SecureZeroMemory(job->password, sizeof(job->password));
    SecureZeroMemory(job->user, sizeof(job->user));
    /* 终止通知必须排在所有进度消息后，主线程收到后才释放 job。 */
    while (!PostMessageW(job->window, WM_TG_DONE, 0, 0)) {
        if (!IsWindow(job->window)) break;
        Sleep(10);
    }
    return 0;
}
