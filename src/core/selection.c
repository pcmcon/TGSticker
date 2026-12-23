#include "tgsticker.h"

#include <stdint.h>

/* 读取一个十进制编号，将调用方的指针移到分隔符或字符串结尾。 */
static bool read_index(const char **cursor, size_t count, size_t *index)
{
    size_t value = 0;
    const char *p = *cursor;
    while (*p >= '0' && *p <= '9') {
        size_t digit = (size_t)(*p - '0');
        /* 先判断能否乘十再累加，避免溢出后变成合法的小编号。 */
        if (value > (UINT32_MAX - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
        ++p;
    }
    if (value == 0 || value > count) {
        return false;
    }
    /* 两个输出参数一起更新。失败时调用者手里的位置仍指向本次数字的开头。 */
    *index = value;
    *cursor = p;
    return true;
}

bool tg_parse_selection(const char *text, size_t count, bool *selected)
{
    if (selected != NULL) {
        for (size_t i = 0; i < count; ++i) {
            selected[i] = (text == NULL);
        }
    }
    if (text == NULL) {
        return true;
    }

    const char *p = text;
    for (;;) {
        size_t first;
        if (!read_index(&p, count, &first)) {
            return false;
        }
        /* 单个编号也看作起点等于终点的范围，后面可以共用一段标记逻辑。 */
        size_t last = first;
        if (*p == '-') {
            ++p;
            if (!read_index(&p, count, &last) || last < first) {
                return false;
            }
        }

        /* 编号从 1 开始，数组从 0 开始。重复选择只会重复写入 true。 */
        if (selected != NULL) {
            for (size_t i = first - 1; i < last; ++i) {
                selected[i] = true;
            }
        }
        if (*p == '\0') {
            return true;
        }
        if (*p != ',') {
            return false;
        }
        ++p;
    }
}
