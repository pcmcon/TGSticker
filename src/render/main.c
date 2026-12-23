/* 仅由核心库启动。标准输入为已校验的 Lottie JSON，标准输出为连续 RGBA 帧。 */
#include <rlottie_capi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/resource.h>
#endif

static unsigned number(const char *s)
{
    char *end;
    unsigned long n = strtoul(s, &end, 10);
    return *end || n > 1024 ? 0 : (unsigned)n;
}

static unsigned char straight(unsigned channel, unsigned alpha)
{
    if (!alpha) return 0;
    /* 撤销预乘前已排除零透明度。加上除数的一半，使整数除法按最接近的值取整。 */
    unsigned n = (channel * 255 + alpha / 2) / alpha;
    return n > 255 ? 255 : (unsigned char)n;
}

static int render(Lottie_Animation *animation, unsigned w, unsigned h,
                  unsigned first, unsigned count)
{
    if (!animation || first + count - 1 > lottie_animation_get_totalframe(animation)) return 1;
    size_t pixels = (size_t)w * h;
    uint32_t *buffer = malloc(pixels * sizeof(*buffer));
    if (!buffer) return 1;
    int status = 0;
    for (unsigned i = 0; i < count; ++i) {
        memset(buffer, 0, pixels * sizeof(*buffer));
        lottie_animation_render(animation, first - 1 + i, buffer, w, h, w * 4);
        /* 先读取完整 ARGB 数值，再原地改成非预乘 RGBA 字节，避免依赖主机字节序。 */
        for (size_t j = 0; j < pixels; ++j) {
            uint32_t color = buffer[j];
            unsigned a = color >> 24;
            unsigned char *p = (unsigned char *)&buffer[j];
            p[0] = straight((color >> 16) & 255, a);
            p[1] = straight((color >> 8) & 255, a);
            p[2] = straight(color & 255, a);
            p[3] = (unsigned char)a;
        }
        if (fwrite(buffer, 4, pixels, stdout) != pixels) {
            status = 1;
            break;
        }
    }
    free(buffer);
    return status || fflush(stdout) != 0;
}

int main(int argc, char **argv)
{
    if (argc != 5) return 1;
    unsigned w = number(argv[1]), h = number(argv[2]);
    unsigned first = number(argv[3]), count = number(argv[4]);
    if (!w || !h || !first || !count || first + count - 1 > 300) return 1;
#ifdef _WIN32
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (_setmode(_fileno(stdin), _O_BINARY) < 0 || _setmode(_fileno(stdout), _O_BINARY) < 0)
        return 1;
#elif defined(__linux__)
    struct rlimit limit = {512u << 20, 512u << 20};
    if (setrlimit(RLIMIT_AS, &limit)) return 1;
#endif
    size_t capacity = (4u << 20) + 1;
    char *json = malloc(capacity);
    if (!json) return 1;
    size_t length = fread(json, 1, capacity, stdin);
    if (!length || length == capacity || ferror(stdin)) {
        free(json);
        return 1;
    }
    json[length] = 0;
    lottie_init();
    Lottie_Animation *animation = lottie_animation_from_data(json, "sticker", "");
    int status = render(animation, w, h, first, count);
    lottie_animation_destroy(animation);
    lottie_shutdown();
    free(json);
    return status;
}
