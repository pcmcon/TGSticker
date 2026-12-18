#include "tgsticker.h"

#include <string.h>

static bool is_name_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* 协议和主机名按 ASCII 忽略大小写，路径和包名保留原样。 */
static bool starts_with_host(const char *text, const char *prefix)
{
    while (*prefix != '\0') {
        char c = *text++;
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (c != *prefix++) {
            return false;
        }
    }
    return true;
}

bool tg_parse_link(const char *input, tg_set_name *result)
{
    if (input == NULL || result == NULL) {
        return false;
    }

    const char *name = input;
    const char host[] = "https://t.me/";
    const char path[] = "addstickers/";
    bool is_link = starts_with_host(input, host);
    if (is_link) {
        name += sizeof(host) - 1;
        if (strncmp(name, path, sizeof(path) - 1) != 0) {
            return false;
        }
        name += sizeof(path) - 1;
    }

    size_t length = strlen(name);
    if (is_link && length > 0 && name[length - 1] == '/') {
        --length;
    }
    if (length == 0 || length > TG_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        if (!is_name_char(name[i])) {
            return false;
        }
    }

    memmove(result->name, name, length);
    result->name[length] = '\0';
    return true;
}
