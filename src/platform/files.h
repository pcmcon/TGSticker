#ifndef TG_FILES_H
#define TG_FILES_H

#include <stdio.h>
#include "tg_download.h"

FILE *tg_read_file(const char *path);
void tg_sleep_ms(unsigned ms);
bool tg_make_directory(const char *path);
bool tg_exists(const char *path);
typedef enum { SAVED, EXISTS, WRITE_ERROR } save_result;
save_result tg_save(const char *path, const unsigned char *data, size_t length,
                    bool replace, const tg_options *options);

#endif
