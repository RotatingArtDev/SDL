/* RAL: Publish Android frame timing to the launcher before each buffer swap. */
#include "../../SDL_internal.h"

#if defined(SDL_VIDEO_DRIVER_ANDROID) && defined(SDL_VIDEO_OPENGL_EGL)

#include "RAL_androidgl.h"

#include <android/log.h>
#include <stdlib.h>
#include <time.h>

/* FPS 计算相关 - 使用滑动窗口平均实现精准稳定的检测 */
#define FPS_SAMPLE_COUNT 5  /* 滑动窗口大小（帧数）- 减小以提高响应速度 */
#define FPS_UPDATE_INTERVAL_NS 100000000LL  /* 更新间隔 100ms（纳秒）- 更频繁更新 */

static Uint64 g_frame_times[FPS_SAMPLE_COUNT] = {0};  /* 帧时间戳环形缓冲 */
static int g_frame_index = 0;                          /* 当前帧索引 */
static int g_frame_count = 0;                          /* 有效帧计数 */
static Uint64 g_last_update_ns = 0;                    /* 上次更新时间 */
static float g_fps_current = 0.0f;                     /* 当前 FPS */
static float g_fps_smoothed = 0.0f;                    /* 平滑后的 FPS */
static float g_frame_time_ms = 0.0f;                   /* 平均帧时间 */
static char g_fps_env_buffer[64] = {0};
static SDL_bool g_fps_initialized = SDL_FALSE;

/* 获取当前时间（纳秒级精度） */
static Uint64 GetTimeNS(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (Uint64)ts.tv_sec * 1000000000ULL + (Uint64)ts.tv_nsec;
}

/* 初始化 FPS 追踪 */
static void InitFPSTracking(void)
{
    if (g_fps_initialized) return;
    g_fps_initialized = SDL_TRUE;

    SDL_memset(g_frame_times, 0, sizeof(g_frame_times));
    g_frame_index = 0;
    g_frame_count = 0;
    g_last_update_ns = GetTimeNS();
    g_fps_current = 0.0f;
    g_fps_smoothed = 0.0f;

    setenv("RAL_FPS", "0", 1);
    setenv("RAL_FRAME_TIME", "0", 1);

    __android_log_print(ANDROID_LOG_INFO, "SDL_FPS",
        "FPS tracking initialized (sample window: %d frames)", FPS_SAMPLE_COUNT);
}

/* 更新 FPS - 使用滑动窗口平均 */
void RAL_AndroidTrackFrame(void)
{
    Uint64 current_ns, elapsed_ns;

    InitFPSTracking();
    current_ns = GetTimeNS();

    /* 记录帧时间到环形缓冲 */
    g_frame_times[g_frame_index] = current_ns;
    g_frame_index = (g_frame_index + 1) % FPS_SAMPLE_COUNT;
    if (g_frame_count < FPS_SAMPLE_COUNT) {
        g_frame_count++;
    }

    /* 检查是否需要更新 FPS 显示 */
    elapsed_ns = current_ns - g_last_update_ns;
    if (elapsed_ns < FPS_UPDATE_INTERVAL_NS) {
        return;
    }
    g_last_update_ns = current_ns;

    /* 计算滑动窗口内的平均 FPS */
    if (g_frame_count >= 2) {
        /* 找到窗口内最老的帧 */
        int oldest_index = (g_frame_index - g_frame_count + FPS_SAMPLE_COUNT) % FPS_SAMPLE_COUNT;
        int newest_index = (g_frame_index - 1 + FPS_SAMPLE_COUNT) % FPS_SAMPLE_COUNT;

        Uint64 oldest_time = g_frame_times[oldest_index];
        Uint64 newest_time = g_frame_times[newest_index];

        if (newest_time > oldest_time) {
            Uint64 window_duration_ns = newest_time - oldest_time;
            int frame_intervals = g_frame_count - 1;

            /* 计算 FPS: (帧数-1) / 时间窗口 */
            g_fps_current = (float)frame_intervals * 1000000000.0f / (float)window_duration_ns;

            /* 计算平均帧时间 (ms) */
            g_frame_time_ms = (float)window_duration_ns / (float)frame_intervals / 1000000.0f;

            /* 指数移动平均平滑 (EMA)，alpha = 0.5 - 更快响应 */
            if (g_fps_smoothed <= 0.0f) {
                g_fps_smoothed = g_fps_current;
            } else {
                g_fps_smoothed = g_fps_smoothed * 0.5f + g_fps_current * 0.5f;
            }
        }
    }

    /* 通过环境变量传递给 Java */
    SDL_snprintf(g_fps_env_buffer, sizeof(g_fps_env_buffer), "%.1f", g_fps_smoothed);
    setenv("RAL_FPS", g_fps_env_buffer, 1);

    SDL_snprintf(g_fps_env_buffer, sizeof(g_fps_env_buffer), "%.2f", g_frame_time_ms);
    setenv("RAL_FRAME_TIME", g_fps_env_buffer, 1);
}

#endif /* SDL_VIDEO_DRIVER_ANDROID && SDL_VIDEO_OPENGL_EGL */
