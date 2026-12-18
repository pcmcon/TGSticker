#include "tgsticker.h"

#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *valid[] = {
        "Cat_42", "https://t.me/addstickers/Cat_42",
        "HTTPS://T.ME/addstickers/Cat_42/"
    };
    const char *invalid[] = {
        "", " ", "Cat 42", "猫", "Cat/", "Cat-42", "../Cat", "https://t.me/",
        "http://t.me/addstickers/Cat", "https://t.me/addstickers/",
        "https://t.me/addstickers//", "https://t.me/addstickers/Cat//",
        "https://t.me.evil.test/addstickers/Cat", "https://t.me@evil.test/addstickers/Cat",
        "https://evil.test/t.me/addstickers/Cat", "https://t.me:443/addstickers/Cat",
        "https://t.me/addstickers/../Cat", "https://t.me/addstickers/%2fCat",
        "https://t.me/addstickers/Cat?x=1", "https://t.me/addstickers/Cat#part",
        "https://t.me/addstickers/Cat\\file", "https://t.me/addemoji/Cat"
    };
    tg_set_name set;
    for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        if (!tg_parse_link(valid[i], &set) || strcmp(set.name, "Cat_42") != 0) {
            fprintf(stderr, "valid link case %zu failed\n", i);
            return 1;
        }
    }
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        if (tg_parse_link(invalid[i], &set) || strcmp(set.name, "Cat_42") != 0) {
            fprintf(stderr, "invalid link case %zu failed\n", i);
            return 1;
        }
    }

    char boundary[TG_NAME_MAX + 2];
    memset(boundary, 'a', sizeof(boundary));
    boundary[TG_NAME_MAX + 1] = '\0';
    if (tg_parse_link(boundary, &set) || tg_parse_link(NULL, &set) ||
        tg_parse_link("Cat", NULL)) {
        return 1;
    }
    boundary[TG_NAME_MAX] = '\0';
    if (!tg_parse_link(boundary, &set) || strcmp(boundary, set.name) != 0) {
        return 1;
    }
    return 0;
}
