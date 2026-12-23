#ifndef TGSTICKER_H
#define TGSTICKER_H

#include <stdbool.h>
#include <stddef.h>

/** 包名只含允许的 ASCII 字符。数组额外留一个字节存放字符串结束符。 */
enum { TG_NAME_MAX = 64 };

typedef struct {
    char name[TG_NAME_MAX + 1];
} tg_set_name;

/** 从短名称或贴纸链接提取名称。失败时不修改调用方的结果。 */
bool tg_parse_link(const char *input, tg_set_name *result);

/** 解析从 1 开始的编号及闭区间，语法或边界错误返回 false。
 * count 是列表长度。selected 由调用方提供，至少有 count 个 bool。
 * 第 n 张对应 selected[n - 1]。失败时丢弃整个结果。
 * selected 为 NULL 时只做校验，无须分配数组或展开范围。
 * text 为 NULL 表示未指定选择范围，空字符串则是输入错误。
 */
bool tg_parse_selection(const char *text, size_t count, bool *selected);

#endif
