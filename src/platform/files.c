#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "files.h"

#include <errno.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static bool wide_path(const char *path, wchar_t *out)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, out, 4608) > 0;
}

FILE *tg_read_file(const char *path)
{
    wchar_t wide[4608];
    return wide_path(path, wide) ? _wfopen(wide, L"rb") : NULL;
}

static bool ensure_dir(const char *path)
{
    wchar_t wide[4608];
    if (!wide_path(path, wide)) return false;
    if (CreateDirectoryW(wide, NULL)) return true;
    DWORD attr = GetFileAttributesW(wide);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

bool tg_exists(const char *path)
{
    wchar_t wide[4608];
    return wide_path(path, wide) && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
}

void tg_sleep_ms(unsigned ms)
{
    Sleep(ms);
}

static FILE *create_temp(const char *path)
{
    wchar_t wide[4608];
    return wide_path(path, wide) ? _wfopen(wide, L"wbx") : NULL;
}

static save_result commit_temp(const char *temp, const char *dest, bool replace)
{
    wchar_t source[4608], target[4608];
    if (!wide_path(temp, source) || !wide_path(dest, target)) return WRITE_ERROR;
    if (MoveFileExW(source, target, replace ? MOVEFILE_REPLACE_EXISTING : 0)) return SAVED;
    DWORD code = GetLastError();
    return code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS ? EXISTS : WRITE_ERROR;
}

static void remove_temp(const char *path)
{
    wchar_t wide[4608];
    if (wide_path(path, wide)) DeleteFileW(wide);
}
#else
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

FILE *tg_read_file(const char *path)
{
    return fopen(path, "rb");
}

static bool ensure_dir(const char *path)
{
    if (mkdir(path, 0755) == 0) return true;
    struct stat info;
    return errno == EEXIST && lstat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

bool tg_exists(const char *path)
{
    struct stat info;
    return lstat(path, &info) == 0;
}

void tg_sleep_ms(unsigned ms)
{
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

static FILE *create_temp(const char *path)
{
    return fopen(path, "wbx");
}

static save_result commit_temp(const char *temp, const char *dest, bool replace)
{
    if (replace) return rename(temp, dest) == 0 ? SAVED : WRITE_ERROR;
    /* link 不覆盖已有路径，也能防止检查文件后另一进程抢先写入。 */
    if (link(temp, dest) != 0) return errno == EEXIST ? EXISTS : WRITE_ERROR;
    unlink(temp);
    return SAVED;
}

static void remove_temp(const char *path)
{
    unlink(path);
}
#endif

bool tg_make_directory(const char *path)
{
    char part[4352];
    if (!*path || strlen(path) >= sizeof(part)) return false;
    strcpy(part, path);
    char *p = part;
#ifdef _WIN32
    for (; *p; ++p) {
        if (*p == '\\') *p = '/';
    }
    p = part;
    if (p[1] == ':') p += 2;
#endif
    while (*p == '/') ++p;
    for (; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (!ensure_dir(part)) return false;
            *p = '/';
            while (p[1] == '/') ++p;
        }
    }
    return ensure_dir(part);
}

save_result tg_save(const char *path, const unsigned char *data, size_t length,
                    bool replace, const tg_options *options)
{
    char temp[4608];
    FILE *file = NULL;
    /* 独占创建，绝不截断上次异常退出或其他进程留下的临时文件。 */
    for (unsigned i = 0; i < 100; ++i) {
        int n = snprintf(temp, sizeof(temp), "%s.%u.part", path, i);
        if (n < 0 || (size_t)n >= sizeof(temp)) return WRITE_ERROR;
        file = create_temp(temp);
        if (file) break;
        if (errno != EEXIST) return WRITE_ERROR;
    }
    if (!file) return WRITE_ERROR;
    bool ok = fwrite(data, 1, length, file) == length;
    if (fclose(file) != 0) ok = false;
    if (options->cancelled && options->cancelled(options->context)) ok = false;
    save_result result = ok ? commit_temp(temp, path, replace) : WRITE_ERROR;
    if (result != SAVED) remove_temp(temp);
    return result;
}
