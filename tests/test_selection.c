#include "tgsticker.h"

#include <stdint.h>
#include <stdio.h>

int main(void)
{
    /* 每行用例把输入和预期结果放在一起。字符串中的第一个字符对应第 1 张贴纸。 */
    const struct {
        const char *text;
        const char *expected;
    } cases[] = {
        {NULL, "11111"}, {"1", "10000"}, {"5", "00001"},
        {"1,3-5", "10111"}, {"5,2-4,2,3", "01111"},
        {"2-2", "01000"}, {"1-3,2-5", "11111"}, {"003", "00100"}
    };
    const char *invalid[] = {
        "", "0", "00", "-1", "+1", "6", "1-6", "0-1", "4-2",
        "1-", "1-2-3", "2,,3", "1,", ",2", " ", "1, 2", "1.5",
        "1a", "5\n", "１", "4294967297", "18446744073709551617"
    };

    /* 复用同一个数组，确认上次调用的选择不会泄漏到下一次。 */
    bool selected[5];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (!tg_parse_selection(cases[i].text, 5, selected)) {
            fprintf(stderr, "selection %zu rejected\n", i);
            return 1;
        }
        for (size_t j = 0; j < 5; ++j) {
            if (selected[j] != (cases[i].expected[j] == '1')) {
                fprintf(stderr, "selection %zu failed at index %zu\n", i, j);
                return 1;
            }
        }
    }
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        if (tg_parse_selection(invalid[i], 5, selected) ||
            tg_parse_selection(invalid[i], 5, NULL)) {
            fprintf(stderr, "invalid selection %zu accepted\n", i);
            return 1;
        }
    }

    if (!tg_parse_selection(NULL, 0, NULL) || tg_parse_selection("1", 0, NULL) ||
        !tg_parse_selection("1-4294967295", UINT32_MAX, NULL) ||
        tg_parse_selection("4294967296", UINT32_MAX, NULL) ||
        tg_parse_selection("1-18446744073709551617", UINT32_MAX, NULL)) {
        return 1;
    }
    return 0;
}
