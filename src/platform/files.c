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

path_kind tg_path_kind(const char *path)
{
    wchar_t wide[4608];
    if (!wide_path(path, wide)) return PATH_OTHER;
    DWORD attr = GetFileAttributesW(wide);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? PATH_MISSING : PATH_OTHER;
    }
    if (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) return PATH_OTHER;
    return attr & FILE_ATTRIBUTE_DIRECTORY ? PATH_DIRECTORY : PATH_REGULAR;
}

bool tg_visit_files(const char *dir, file_visitor visit, void *context)
{
    char pattern[4608];
    wchar_t wide[4608];
    int n = snprintf(pattern, sizeof(pattern), "%s/*", dir);
    if (n < 0 || (size_t)n >= sizeof(pattern) || !wide_path(pattern, wide)) return false;
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(wide, &entry);
    if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool ok = true;
    for (;;) {
        if (!(entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                                        FILE_ATTRIBUTE_DEVICE))) {
            char name[1024];
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, entry.cFileName, -1,
                                     name, sizeof(name), NULL, NULL)) {
                ok = false;
                break;
            }
            if (!visit(name, context)) break;
        }
        if (!FindNextFileW(search, &entry)) {
            ok = GetLastError() == ERROR_NO_MORE_FILES;
            break;
        }
    }
    FindClose(search);
    return ok;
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
#include <dirent.h>
#include <fcntl.h>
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

path_kind tg_path_kind(const char *path)
{
    struct stat info;
    if (lstat(path, &info) != 0) return errno == ENOENT ? PATH_MISSING : PATH_OTHER;
    if (S_ISDIR(info.st_mode)) return PATH_DIRECTORY;
    return S_ISREG(info.st_mode) ? PATH_REGULAR : PATH_OTHER;
}

bool tg_visit_files(const char *dir, file_visitor visit, void *context)
{
    DIR *stream = opendir(dir);
    if (!stream) return false;
    bool ok = true;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry) {
            ok = errno == 0;
            break;
        }
        struct stat info;
        if (fstatat(dirfd(stream), entry->d_name, &info, AT_SYMLINK_NOFOLLOW) != 0) {
            ok = false;
            break;
        }
        if (S_ISREG(info.st_mode) && !visit(entry->d_name, context)) break;
    }
    closedir(stream);
    return ok;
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

bool tg_exists(const char *path)
{
    return tg_path_kind(path) != PATH_MISSING;
}

bool tg_make_directory(const char *path)
{
    /* 在副本中把分隔符暂时换成空字符，逐级创建父目录，不改动调用方的路径。 */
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
    /* 缓冲写入可能到关闭文件时才报错。此时也不能用临时文件替换旧成品。 */
    if (fclose(file) != 0) ok = false;
    if (options->cancelled && options->cancelled(options->context)) ok = false;
    save_result result = ok ? commit_temp(temp, path, replace) : WRITE_ERROR;
    if (result != SAVED) remove_temp(temp);
    return result;
}
