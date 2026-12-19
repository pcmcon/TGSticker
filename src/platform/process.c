#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const tg_result missing = {TG_UNAVAILABLE,
#ifdef _WIN32
    "未找到 FFmpeg。请把 ffmpeg.exe 放到程序目录或加入 PATH 后重启。"
#else
    "未找到 FFmpeg。请安装 ffmpeg 并加入 PATH。"
#endif
};
static const tg_result failed = {TG_FILE, "FFmpeg 转换失败，请检查 WebM 文件和 libvpx-vp9 支持。"};
static const tg_result cancelled = {TG_CANCELLED, "已取消。"};
static const tg_result timeout = {TG_FILE, "FFmpeg 超过 60 秒，已停止。"};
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

static tg_result launch(char **args, FILE *in, FILE *out, const tg_options *options)
{
    wchar_t exe[32768], command[4096] = L"ffmpeg";
    if (!find_ffmpeg(exe)) return missing;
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
        DuplicateHandle(self, (HANDLE)_get_osfhandle(_fileno(in)), self, &handles[0],
                        GENERIC_READ, TRUE, 0) &&
        DuplicateHandle(self, (HANDLE)_get_osfhandle(_fileno(out)), self, &handles[1],
                        GENERIC_WRITE, TRUE, 0) &&
        UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  handles, sizeof(handles), NULL, NULL)) {
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = handles[0];
        startup.StartupInfo.hStdOutput = handles[1];
        startup.StartupInfo.hStdError = handles[2];
        started = CreateProcessW(exe, command, NULL, NULL, TRUE, CREATE_NO_WINDOW |
            CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, env, NULL,
            &startup.StartupInfo, &pi);
    }
    if (initialized) DeleteProcThreadAttributeList(startup.lpAttributeList);
    free(startup.lpAttributeList);
    for (int i = 0; i < 3; ++i) if (handles[i]) CloseHandle(handles[i]);
    if (!started) return (tg_result){TG_FILE, "无法启动 FFmpeg，请检查程序及权限。"};
    CloseHandle(pi.hThread);
    ULONGLONG start = GetTickCount64();
    tg_result result = failed;
    for (;;) {
        DWORD state = WaitForSingleObject(pi.hProcess, 30);
        if (state == WAIT_OBJECT_0) {
            DWORD code;
            if (GetExitCodeProcess(pi.hProcess, &code) && !code) result = ok;
            break;
        }
        if (options->cancelled && options->cancelled(options->context)) result = cancelled;
        else if (GetTickCount64() - start >= 60000) result = timeout;
        else if (state == WAIT_TIMEOUT) continue;
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
        break;
    }
    CloseHandle(pi.hProcess);
    return result;
}
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static FILE *scratch(void) { return tmpfile(); }

static tg_result launch(char **args, FILE *in, FILE *out, const tg_options *options)
{
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions)) return failed;
    pid_t pid;
    char *env[] = {"LC_ALL=C", NULL};
    int err = EINVAL;
    if (!posix_spawn_file_actions_adddup2(&actions, fileno(in), STDIN_FILENO) &&
        !posix_spawn_file_actions_adddup2(&actions, fileno(out), STDOUT_FILENO) &&
        !posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0))
        err = posix_spawnp(&pid, "ffmpeg", &actions, NULL, args, env);
    posix_spawn_file_actions_destroy(&actions);
    if (err) return err == ENOENT ? missing : failed;
    int status;
    struct timespec start, now, delay = {0, 30000000};
    clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        pid_t done = waitpid(pid, &status, WNOHANG);
        if (done == pid) return WIFEXITED(status) && !WEXITSTATUS(status) ? ok : failed;
        if (done < 0 && errno != EINTR) return failed;
        bool stop = options->cancelled && options->cancelled(options->context);
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (stop || now.tv_sec - start.tv_sec >= 60) {
            kill(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            return stop ? cancelled : timeout;
        }
        nanosleep(&delay, NULL);
    }
}
#endif

tg_result tg_run_ffmpeg(char **args, const tg_bytes *input,
                        const tg_options *options, tg_bytes *output)
{
    /* 以自动删除的文件重定向标准流，避免双向管道互相等待。 */
    FILE *in = scratch(), *out = scratch();
    tg_result result = {TG_FILE, "无法准备 FFmpeg 临时文件。"};
    if (in && out && fwrite(input->data, 1, input->length, in) == input->length &&
        !fflush(in) && !fseek(in, 0, SEEK_SET)) {
        result = launch(args, in, out, options);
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
