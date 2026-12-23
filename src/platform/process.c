#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "process.h"
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static const tg_result missing = {TG_UNAVAILABLE,
#ifdef _WIN32
    "未找到 FFmpeg。请把 ffmpeg.exe 放到程序目录或加入 PATH 后重启。"
#else
    "未找到 FFmpeg。请安装 ffmpeg 并加入 PATH。"
#endif
};
static const tg_result failed = {TG_FILE, "FFmpeg 转换失败，请检查媒体文件、解码器及滤镜支持。"};
static const tg_result cancelled = {TG_CANCELLED, "已取消。"};
static const tg_result timeout = {TG_FILE, "动画转换超过 60 秒，已停止。"};
static const tg_result no_renderer = {TG_UNAVAILABLE, "未找到 tg-render，请检查便携包是否完整。"};
static const tg_result render_error = {TG_FILE, "TGS 渲染失败，请检查动画及渲染组件。"};
static const tg_result ok = {TG_OK, NULL};

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>

static bool find_ffmpeg(wchar_t *path)
{
    DWORD n = GetModuleFileNameW(NULL, path, 32768);
    if (!n || n >= 32768) return false;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (slash && slash - path < 32754) {
        wcscpy(slash + 1, L"ffmpeg.exe");
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return true;
    }
    /* 不使用默认搜索顺序，避免从贴纸所在的工作目录加载程序。 */
    wchar_t *dirs = malloc(32768 * sizeof(*dirs));
    if (!dirs) return false;
    n = GetEnvironmentVariableW(L"PATH", dirs, 32768);
    bool found = false;
    if (n && n < 32768) {
        for (wchar_t *p = dirs; p && *p;) {
            wchar_t *next = wcschr(p, L';');
            if (next) *next++ = 0;
            size_t len = wcslen(p);
            if (len >= 2 && *p == L'"' && p[len - 1] == L'"') {
                p[len - 1] = 0;
                ++p;
            }
            if (p[0] && p[1] == L':' && (p[2] == L'\\' || p[2] == L'/') && len < 32754) {
                swprintf(path, 32768, L"%ls\\ffmpeg.exe", p);
                if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
                    found = true;
                    break;
                }
            }
            p = next;
        }
    }
    free(dirs);
    return found;
}

static FILE *scratch(void)
{
    wchar_t dir[MAX_PATH], name[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, dir);
    if (!n || n >= MAX_PATH - 48) return NULL;
    static LONG serial;
    for (int i = 0; i < 32; ++i) {
        swprintf(name, MAX_PATH, L"%lstgsticker-%lu-%ld.tmp", dir, GetCurrentProcessId(),
                 InterlockedIncrement(&serial));
        HANDLE file = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                                  FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) continue;
            return NULL;
        }
        int fd = _open_osfhandle((intptr_t)file, _O_BINARY | _O_RDWR);
        if (fd < 0) { CloseHandle(file); return NULL; }
        FILE *stream = _fdopen(fd, "w+b");
        if (!stream) _close(fd);
        return stream;
    }
    return NULL;
}

typedef HANDLE stream_handle;
typedef struct {
    HANDLE process, job;
} child;

static stream_handle file_handle(FILE *file)
{
    return (HANDLE)_get_osfhandle(_fileno(file));
}

static tg_result start_child(child *task, char **args, bool renderer, HANDLE in, HANDLE out)
{
    wchar_t exe[32768], command[4096] = L"ffmpeg";
    if (renderer) {
        DWORD len = GetModuleFileNameW(NULL, exe, 32768);
        if (!len || len >= 32750) return no_renderer;
        wchar_t *slash = wcsrchr(exe, L'\\');
        if (!slash) return no_renderer;
        wcscpy(slash + 1, L"tg-render.exe");
        if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) return no_renderer;
        wcscpy(command, L"tg-render");
    } else if (!find_ffmpeg(exe)) return missing;
    /* 参数只含固定滤镜和经过范围检查的数字。显式指定 exe，禁止 shell 解释。 */
    for (size_t i = 1; args[i]; ++i) {
        if (strpbrk(args[i], "\" \t\r\n") || wcslen(command) + strlen(args[i]) + 2 > 4096)
            return failed;
        wcscat(command, L" ");
        if (!MultiByteToWideChar(CP_UTF8, 0, args[i], -1, command + wcslen(command),
                                 (int)(4096 - wcslen(command)))) return failed;
    }
    wchar_t env[1024] = L"SystemRoot=";
    DWORD n = GetWindowsDirectoryW(env + 11, 1012);
    if (!n || n >= 1012) return failed;
    HANDLE self = GetCurrentProcess(), handles[3] = {0};
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    handles[2] = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             &sa, OPEN_EXISTING, 0, NULL);
    if (handles[2] == INVALID_HANDLE_VALUE) return failed;
    STARTUPINFOEXW startup = {0};
    PROCESS_INFORMATION pi = {0};
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &bytes);
    startup.lpAttributeList = malloc(bytes);
    bool initialized = startup.lpAttributeList &&
        InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &bytes);
    BOOL started = FALSE;
    /* 只继承这三个句柄，网络套接字和主窗口资源不会交给子进程。 */
    if (initialized &&
        DuplicateHandle(self, in, self, &handles[0],
                        GENERIC_READ, TRUE, 0) &&
        DuplicateHandle(self, out, self, &handles[1],
                        GENERIC_WRITE, TRUE, 0) &&
        UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  handles, sizeof(handles), NULL, NULL)) {
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = handles[0];
        startup.StartupInfo.hStdOutput = handles[1];
        startup.StartupInfo.hStdError = handles[2];
        started = CreateProcessW(exe, command, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED |
            CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, env, NULL,
            &startup.StartupInfo, &pi);
    }
    if (initialized) DeleteProcThreadAttributeList(startup.lpAttributeList);
    free(startup.lpAttributeList);
    for (int i = 0; i < 3; ++i) if (handles[i]) CloseHandle(handles[i]);
    if (!started) return renderer ? render_error : failed;
    task->process = pi.hProcess;
    if (renderer) {
        /* 先设置渲染进程的内存上限，再允许第三方解析器读取输入。 */
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY |
                                                 JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        limits.ProcessMemoryLimit = 512u << 20;
        task->job = CreateJobObjectW(NULL, NULL);
        if (!task->job || !SetInformationJobObject(task->job, JobObjectExtendedLimitInformation,
                &limits, sizeof(limits)) || !AssignProcessToJobObject(task->job, pi.hProcess)) {
            CloseHandle(pi.hThread);
            return render_error;
        }
    }
    DWORD resumed = ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    return resumed == (DWORD)-1 ? (renderer ? render_error : failed) : ok;
}

static void finish_child(child *task, bool stop)
{
    if (task->process) {
        if (stop) {
            TerminateProcess(task->process, 1);
            WaitForSingleObject(task->process, INFINITE);
        }
        CloseHandle(task->process);
        task->process = NULL;
    }
    if (task->job) {
        CloseHandle(task->job);
        task->job = NULL;
    }
}

/* 0 运行中，1 正常退出，-1 失败。 */
static int poll_child(child *task)
{
    if (!task->process) return 1;
    DWORD state = WaitForSingleObject(task->process, 0), code;
    if (state == WAIT_TIMEOUT) return 0;
    if (state != WAIT_OBJECT_0) return -1;
    bool success = GetExitCodeProcess(task->process, &code) && !code;
    finish_child(task, false);
    return success ? 1 : -1;
}

static unsigned long long ticks(void) { return GetTickCount64(); }
static void pause_child_check(void) { Sleep(20); }
static bool make_pipe(HANDLE ends[2]) { return CreatePipe(&ends[0], &ends[1], NULL, 0); }
static void close_stream(HANDLE handle) { CloseHandle(handle); }
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

typedef int stream_handle;
typedef struct { pid_t pid; } child;

static FILE *scratch(void)
{
    FILE *file = tmpfile();
    if (file && fcntl(fileno(file), F_SETFD, FD_CLOEXEC) < 0) {
        fclose(file);
        return NULL;
    }
    return file;
}
static stream_handle file_handle(FILE *file) { return fileno(file); }
static bool make_pipe(int ends[2])
{
    if (pipe(ends)) return false;
    if (!fcntl(ends[0], F_SETFD, FD_CLOEXEC) && !fcntl(ends[1], F_SETFD, FD_CLOEXEC))
        return true;
    close(ends[0]);
    close(ends[1]);
    return false;
}
static void close_stream(int fd) { close(fd); }

static tg_result start_child(child *task, char **args, bool renderer, int in, int out)
{
    char path[4096];
    if (renderer) {
#ifdef __APPLE__
        uint32_t size = sizeof(path);
        if (_NSGetExecutablePath(path, &size)) return no_renderer;
#else
        ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
        if (length < 0 || (size_t)length >= sizeof(path)) return no_renderer;
        path[length] = 0;
#endif
        char *slash = strrchr(path, '/');
        if (!slash || slash - path > (ptrdiff_t)sizeof(path) - 12) return no_renderer;
        strcpy(slash + 1, "tg-render");
    }
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions)) return failed;
    char *env[] = {"LC_ALL=C", NULL};
    int err = EINVAL;
    pid_t pid;
    if (!posix_spawn_file_actions_adddup2(&actions, in, STDIN_FILENO) &&
        !posix_spawn_file_actions_adddup2(&actions, out, STDOUT_FILENO) &&
        !posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0))
        err = posix_spawnp(&pid, renderer ? path : "ffmpeg", &actions, NULL, args, env);
    posix_spawn_file_actions_destroy(&actions);
    if (err == ENOENT) return renderer ? no_renderer : missing;
    if (err) return renderer ? render_error : failed;
    task->pid = pid;
    return ok;
}

static void finish_child(child *task, bool stop)
{
    if (task->pid && stop) {
        kill(task->pid, SIGKILL);
        while (waitpid(task->pid, NULL, 0) < 0 && errno == EINTR) {}
    }
    task->pid = 0;
}

static int poll_child(child *task)
{
    if (!task->pid) return 1;
    int status;
    pid_t done = waitpid(task->pid, &status, WNOHANG);
    if (!done || (done < 0 && errno == EINTR)) return 0;
    finish_child(task, false);
    return done > 0 && WIFEXITED(status) && !WEXITSTATUS(status) ? 1 : -1;
}

static unsigned long long ticks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void pause_child_check(void)
{
    struct timespec delay = {0, 20000000};
    nanosleep(&delay, NULL);
}
#endif

static tg_result launch(char **renderer, char **encoder, FILE *in, FILE *out,
                        const tg_options *options)
{
    child render = {0}, encode = {0};
    stream_handle input = file_handle(in), output = file_handle(out);
    tg_result result = ok;
    if (renderer && encoder) {
        /* 两个子进程直接传递像素。父进程及时关闭自己的管道端，才能收到 EOF。 */
        stream_handle ends[2];
        if (!make_pipe(ends)) return (tg_result){TG_FILE, "无法创建动画管道。"};
        result = start_child(&render, renderer, true, input, ends[1]);
        if (!result.code) result = start_child(&encode, encoder, false, ends[0], output);
        close_stream(ends[1]);
        close_stream(ends[0]);
    } else if (renderer) result = start_child(&render, renderer, true, input, output);
    else result = start_child(&encode, encoder, false, input, output);

    /* 用单调时钟计算两个进程共用的等待时限，不受系统日期调整影响。 */
    unsigned long long start = ticks();
    while (!result.code) {
        /* 未启动或已正常结束的进程视为完成。只要一方失败，就退出轮询并回收另一方。 */
        int a = poll_child(&render), b = poll_child(&encode);
        if (options->cancelled && options->cancelled(options->context)) result = cancelled;
        else if (a < 0) result = render_error;
        else if (b < 0) result = failed;
        else if (a && b) break;
        else if (ticks() - start >= 60000) result = timeout;
        else pause_child_check();
    }
    finish_child(&render, true);
    finish_child(&encode, true);
    return result;
}

tg_result tg_run_media(char **renderer, char **encoder, const tg_bytes *input,
                        const tg_options *options, tg_bytes *output)
{
    /* 输入和最终输出使用自动删除的文件。渲染器和编码器之间的原始帧仅走管道。 */
    if (!renderer && !encoder) return (tg_result){TG_INTERNAL, "缺少媒体处理命令。"};
    FILE *in = scratch(), *out = scratch();
    tg_result result = {TG_FILE, "无法准备媒体临时文件。"};
    if (in && out && fwrite(input->data, 1, input->length, in) == input->length &&
        !fflush(in) && !fseek(in, 0, SEEK_SET)) {
        result = launch(renderer, encoder, in, out, options);
        if (!result.code) {
            long size = fseek(out, 0, SEEK_END) ? -1 : ftell(out);
            if (!size) result = (tg_result){TG_FILE, "帧号越界或视频没有可用帧。"};
            else if (size < 0 || size >= 32 * 1024 * 1024 || fseek(out, 0, SEEK_SET))
                result = (tg_result){TG_FILE, "无法读取转换结果或输出达到 32 MiB 上限。"};
            else {
                unsigned char *data = malloc((size_t)size);
                if (data && fread(data, 1, (size_t)size, out) == (size_t)size)
                    *output = (tg_bytes){data, (size_t)size};
                else {
                    free(data);
                    result = failed;
                }
            }
        }
    }
    if (in) fclose(in);
    if (out) fclose(out);
    return result;
}
