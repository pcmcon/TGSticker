#ifndef TG_FILES_H
#define TG_FILES_H

#include <stdio.h>
#include "tg_download.h"

/* 传入 UTF-8 路径。打开失败返回 NULL，成功后由调用方 fclose。 */
FILE *tg_read_file(const char *path);
void tg_sleep_ms(unsigned ms);
bool tg_make_directory(const char *path);
bool tg_exists(const char *path);
typedef enum { PATH_MISSING, PATH_REGULAR, PATH_DIRECTORY, PATH_OTHER } path_kind;
path_kind tg_path_kind(const char *path);
/* 只访问当前目录中的普通文件。回调返回 false 表示停止枚举。 */
typedef bool (*file_visitor)(const char *name, void *context);
bool tg_visit_files(const char *dir, file_visitor visit, void *context);
/* 单列 EXISTS 让上层决定跳过或另取文件名，避免把真正的写入错误当作重名。 */
typedef enum { SAVED, EXISTS, WRITE_ERROR } save_result;
save_result tg_save(const char *path, const unsigned char *data, size_t length,
                    bool replace, const tg_options *options);

#endif
