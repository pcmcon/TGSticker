/* 只在专用测试目录模拟耗时的 FFmpeg。若收到父进程的测试凭据则立即失败。 */
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
int main(void)
{
    if (getenv("TG_BOT_TOKEN") || getenv("TG_PROXY_PASSWORD")) return 1;
#ifdef _WIN32
    Sleep(8000);
#else
    sleep(8);
#endif
    return 0;
}
