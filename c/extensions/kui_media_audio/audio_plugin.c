// ===========================================================================
// kui_media_audio.dll — Audio playback plugin using miniaudio
//
// Pure-C implementation of the ABI declared in kui/media/kui_media_api.h.
// The plugin does not link KUI or kui_c.dll; the host resolves these exports
// dynamically through the independent kui_media_* protocol.
// ===========================================================================

#define KUI_MEDIA_BUILDING_DLL 1
#include <kui/media/kui_media_api.h>

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>   /* MultiByteToWideChar：路径从 UTF-8 转成 UTF-16 */
#endif

enum {
    KUI_MEDIA_AUDIO_MAX_PLAYERS = 16,
    KUI_MEDIA_AUDIO_ERROR_CAPACITY = 1024
};

static const float KUI_MEDIA_AUDIO_VOLUME_MIN = 0.0f;
static const float KUI_MEDIA_AUDIO_VOLUME_MAX = 1.0f;

// ---------------------------------------------------------------------------
// Global engine (singleton, lazy init)
// ---------------------------------------------------------------------------
static ma_engine g_engine;
static ma_device g_device;
static ma_spinlock g_engineLock = 0;
/* 串行化 ma_sound 的初始化（见 kui_media_audio_load）。进程内第一次建引擎时初始化，之后一直留着（卸载插件时随进程回收）。 */
static ma_mutex g_loadMutex;
static ma_bool32 g_loadMutexInit = MA_FALSE;
static ma_atomic_bool32 g_engineInit = {0};
static ma_atomic_bool32 g_noDeviceMode = {0};
static ma_atomic_bool32 g_deviceInit = {0};
static ma_atomic_bool32 g_shuttingDown = {0};
static ma_atomic_bool32 g_deviceThreadRunning = {0};
static ma_atomic_int32 g_playerCount = {0};
static ma_thread g_deviceThread;
static ma_bool32 g_deviceThreadCreated = MA_FALSE;

static float* g_scratchBuffer = NULL;
static size_t g_scratchCapacity = 0;

/* 无设备模式的虚拟设备时钟状态，见 kui_media_audio_tick。 */
static ma_spinlock g_pumpLock = 0;
static ma_timer g_pumpTimer;
static ma_bool32 g_pumpTimerInit = MA_FALSE;
static double g_lastPumpSeconds = -1.0;   /* 上一次推进的时刻（g_pumpTimer 起算的秒）；< 0 = 还没推进过 */
static double g_pumpFrameDebt = 0.0;      /* 已经过去、但还不够一个采样帧的零头 */

/* 读进程「当前」的环境变量（UTF-8，调用方 free）；没有这个变量返回 NULL。
 * Windows 上 CRT 的 getenv 读的是 C 运行库启动时从系统环境块拷的那份副本：宿主进程启动后用
 * SetEnvironmentVariableW / Go os.Setenv / Rust env::set_var 设的值它看不到（只有 CRT 自己的 _putenv 才同步），
 * 插件是独立 DLL、有自己的 CRT 视图，所以直接读系统环境块
 * （T-BUG-EXTENSION-PLUGINS-ENV-CRT-COPY，与引擎内部的 kui::readEnv 同口径；插件不链接 kui 内部符号，各带一份）。
 * 其它平台 getenv 本来就是进程当前环境，拷出值即可。 */
static char* readEnvDup(const char* name) {
#ifdef _WIN32
    wchar_t wideName[128];
    int attempt;
    if (MultiByteToWideChar(CP_UTF8, 0, name, -1, wideName, 128) <= 0) return NULL;
    for (attempt = 0; attempt < 4; ++attempt) {
        DWORD capacity = GetEnvironmentVariableW(wideName, NULL, 0); /* 含结尾 NUL；0 = 没有这个变量 */
        wchar_t* wide;
        DWORD copied;
        int utf8Length;
        char* utf8;
        if (capacity == 0) return NULL;
        wide = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)capacity);
        if (wide == NULL) return NULL;
        copied = GetEnvironmentVariableW(wideName, wide, capacity);
        if (copied >= capacity) { /* 两次调用之间值被别的线程改长了，重读 */
            free(wide);
            continue;
        }
        wide[copied] = L'\0';
        utf8Length = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
        utf8 = utf8Length > 0 ? (char*)malloc((size_t)utf8Length) : NULL;
        if (utf8 != NULL) {
            WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, utf8Length, NULL, NULL);
        }
        free(wide);
        return utf8;
    }
    return NULL;
#else
    const char* value = getenv(name);
    size_t length;
    char* copy;
    if (value == NULL) return NULL;
    length = strlen(value);
    copy = (char*)malloc(length + 1);
    if (copy != NULL) memcpy(copy, value, length + 1);
    return copy;
#endif
}

static ma_bool32 noDeviceRequested(void) {
    char* value = readEnvDup("KUI_MEDIA_NO_DEVICE");
    ma_bool32 requested = value != NULL && value[0] != '\0' && value[0] != '0';
    free(value);
    return requested;
}

/* 路径是 UTF-8（KUI 的 C ABI 与引擎边界约定）。miniaudio 的窄字符接口在 Windows 上按 ANSI 代码页
 * 打开文件，含中文等非 ASCII 字符的目录 / 文件名会被曲解成另一个名字、打不开
 * （T-BUG-WIN-NARROW-FILE-OPEN-NON-ASCII-PATH）：Windows 上先转 UTF-16 走 *_w 接口。
 * 不是合法 UTF-8 的字节串（遗留调用方传来的 ANSI 路径）退回按 ANSI 解释，行为与修复前一致。 */
static ma_result initSoundFromUtf8Path(ma_sound* sound, const char* path) {
#ifdef _WIN32
    UINT codePage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int wideLength = MultiByteToWideChar(codePage, flags, path, -1, NULL, 0);
    if (wideLength <= 0) {
        codePage = CP_ACP;
        flags = 0;
        wideLength = MultiByteToWideChar(codePage, flags, path, -1, NULL, 0);
    }
    if (wideLength > 0) {
        wchar_t* widePath = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)wideLength);
        if (widePath != NULL) {
            ma_result result;
            MultiByteToWideChar(codePage, flags, path, -1, widePath, wideLength);
            result = ma_sound_init_from_file_w(&g_engine, widePath, 0, NULL, NULL, sound);
            free(widePath);
            return result;
        }
    }
#endif
    return ma_sound_init_from_file(&g_engine, path, 0, NULL, NULL, sound);
}

static float clampFloat(float value, float minimum, float maximum) {
    if (value < minimum) return minimum;
    if (value > maximum) return maximum;
    return value;
}

static void audioDataCallback(ma_device* device, void* output,
                              const void* input, ma_uint32 frameCount) {
    ma_engine* engine;
    (void)input;
    engine = (ma_engine*)device->pUserData;
    if (engine != NULL) {
        ma_engine_read_pcm_frames(engine, output, frameCount, NULL);
    }
}

static ma_thread_result MA_THREADCALL deviceInitThread(void* userData) {
    ma_device_config config;
    (void)userData;

    if (ma_atomic_bool32_get(&g_shuttingDown)) {
        ma_atomic_bool32_set(&g_deviceThreadRunning, MA_FALSE);
        return 0;
    }

    config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = ma_engine_get_channels(&g_engine);
    config.sampleRate = ma_engine_get_sample_rate(&g_engine);
    config.dataCallback = audioDataCallback;
    config.pUserData = &g_engine;

    if (ma_device_init(NULL, &config, &g_device) == MA_SUCCESS) {
        if (ma_atomic_bool32_get(&g_shuttingDown)) {
            ma_device_uninit(&g_device);
        } else if (ma_device_start(&g_device) == MA_SUCCESS) {
            ma_atomic_bool32_set(&g_noDeviceMode, MA_FALSE);
            ma_atomic_bool32_set(&g_deviceInit, MA_TRUE);
        } else {
            ma_device_uninit(&g_device);
        }
    }

    ma_atomic_bool32_set(&g_deviceThreadRunning, MA_FALSE);
    return 0;
}

static ma_bool32 ensureEngine(void) {
    ma_engine_config config;
    ma_result result;

    if (ma_atomic_bool32_get(&g_engineInit)) return MA_TRUE;

    ma_spinlock_lock(&g_engineLock);
    if (ma_atomic_bool32_get(&g_engineInit)) {
        ma_spinlock_unlock(&g_engineLock);
        return MA_TRUE;
    }

    config = ma_engine_config_init();
    config.noDevice = MA_TRUE;
    config.channels = 2;
    config.sampleRate = 48000;
    result = ma_engine_init(&config, &g_engine);
    if (result != MA_SUCCESS) {
        ma_spinlock_unlock(&g_engineLock);
        return MA_FALSE;
    }

    if (!g_loadMutexInit && ma_mutex_init(&g_loadMutex) == MA_SUCCESS) g_loadMutexInit = MA_TRUE;

    ma_atomic_bool32_set(&g_noDeviceMode, MA_TRUE);
    ma_atomic_bool32_set(&g_engineInit, MA_TRUE);
    ma_atomic_bool32_set(&g_shuttingDown, MA_FALSE);

    if (!noDeviceRequested()) {
        ma_atomic_bool32_set(&g_deviceThreadRunning, MA_TRUE);
        result = ma_thread_create(&g_deviceThread, ma_thread_priority_default, 0,
                                  deviceInitThread, NULL, NULL);
        if (result == MA_SUCCESS) {
            g_deviceThreadCreated = MA_TRUE;
        } else {
            ma_atomic_bool32_set(&g_deviceThreadRunning, MA_FALSE);
        }
    }

    ma_spinlock_unlock(&g_engineLock);
    return MA_TRUE;
}

// ---------------------------------------------------------------------------
// Player implementation
// ---------------------------------------------------------------------------
typedef struct AudioPlayerImpl {
    ma_sound sound;
    ma_bool32 soundLoaded;
    ma_bool32 hasError;
    float volume;
    ma_bool32 muted;
    ma_bool32 looping;
    char errorMessage[KUI_MEDIA_AUDIO_ERROR_CAPACITY];
} AudioPlayerImpl;

static AudioPlayerImpl* validate(KuiAudioPlayer player) {
    return (AudioPlayerImpl*)player;
}

KUI_MEDIA_API KuiMediaPluginInfo kui_media_pluginInfo(void) {
    KuiMediaPluginInfo info;
    info.major = 0;
    info.minor = 1;
    info.patch = 0;
    info.name = "kui_media_audio";
    return info;
}

KUI_MEDIA_API void kui_media_shutdown(void) {
    int i;
    ma_atomic_bool32_set(&g_shuttingDown, MA_TRUE);

    for (i = 0; i < 3000 && ma_atomic_bool32_get(&g_deviceThreadRunning); ++i) {
        ma_sleep(1);
    }

    // Joining an already-finished thread releases its platform handle without
    // risking an unbounded wait on a device driver still inside init.
    if (g_deviceThreadCreated &&
        !ma_atomic_bool32_get(&g_deviceThreadRunning)) {
        ma_thread_wait(&g_deviceThread);
        g_deviceThreadCreated = MA_FALSE;
    }

    ma_spinlock_lock(&g_engineLock);
    if (ma_atomic_bool32_get(&g_deviceInit)) {
        ma_device_uninit(&g_device);
        ma_atomic_bool32_set(&g_deviceInit, MA_FALSE);
    }
    if (ma_atomic_bool32_get(&g_engineInit)) {
        ma_engine_uninit(&g_engine);
        ma_atomic_bool32_set(&g_engineInit, MA_FALSE);
    }
    free(g_scratchBuffer);
    g_scratchBuffer = NULL;
    g_scratchCapacity = 0;
    g_lastPumpSeconds = -1.0;
    g_pumpFrameDebt = 0.0;
    ma_atomic_bool32_set(&g_noDeviceMode, MA_TRUE);
    ma_spinlock_unlock(&g_engineLock);
}

KUI_MEDIA_API const char* kui_media_getError(void* player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL) return "null player handle";
    return impl->errorMessage;
}

KUI_MEDIA_API KuiAudioPlayer kui_media_audio_create(void) {
    AudioPlayerImpl* impl;
    if (!ensureEngine()) return NULL;
    if (ma_atomic_int32_get(&g_playerCount) >= KUI_MEDIA_AUDIO_MAX_PLAYERS) {
        return NULL;
    }

    impl = (AudioPlayerImpl*)calloc(1, sizeof(*impl));
    if (impl == NULL) return NULL;
    impl->volume = 1.0f;
    ma_atomic_int32_fetch_add(&g_playerCount, 1);
    return (KuiAudioPlayer)impl;
}

KUI_MEDIA_API void kui_media_audio_destroy(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL) return;
    if (impl->soundLoaded) {
        ma_sound_stop(&impl->sound);
        ma_sound_uninit(&impl->sound);
    }
    free(impl);
    ma_atomic_int32_fetch_sub(&g_playerCount, 1);
}

/* 宿主可以在它的工作线程里调 load（kui_media_api.h 里 kui_media_*_loadThreadSafe 的契约，
 * T-PERF-MEDIA-METADATA-LOAD-RUNS-ON-MAIN-THREAD-IN-ONE-FRAME）：load 只碰这个播放器自己的状态，加上共享的 ma_engine 上
 * 初始化一个 ma_sound——miniaudio 的 sound 初始化 / 销毁本来就和设备线程的混音并发（ma_node 的挂接 / 摘除是线程安全的），
 * 换到宿主的工作线程只是多了一个并发的调用线程。例外是资源管理器对「同一个文件的并发同步加载」不安全（后到的不等先到的读完，
 * 返回 MA_INVALID_ARGS），所以 load 里串行化了 ma_sound 的初始化（g_loadMutex）。destroy 同样不需要主线程
 * （装载中被放弃的播放器由宿主的工作线程销毁）。 */
KUI_MEDIA_API int kui_media_audio_loadThreadSafe(void) { return 1; }

KUI_MEDIA_API KuiMediaError kui_media_audio_load(KuiAudioPlayer player,
                                                  const char* path) {
    AudioPlayerImpl* impl = validate(player);
    ma_result result;
    if (impl == NULL) return KUI_MEDIA_ERR_BUSY;
    if (path == NULL || path[0] == '\0') return KUI_MEDIA_ERR_INVALID;

    if (impl->soundLoaded) {
        ma_sound_stop(&impl->sound);
        ma_sound_uninit(&impl->sound);
        impl->soundLoaded = MA_FALSE;
    }
    impl->hasError = MA_FALSE;
    impl->errorMessage[0] = '\0';

    /* 同一个文件的两次「同步」加载同时进行时，miniaudio 的资源管理器不会让后到的等先到的读完（节点还是 MA_BUSY 它就往下走，
     * 返回 MA_INVALID_ARGS）。宿主现在在工作线程里并行装载多个 <audio>（它们常常指向同一个文件），所以 ma_sound 的初始化在这里串行：
     * 仍然是在后台线程里读文件、不卡主线程，只是后台的几次装载排队。 */
    if (g_loadMutexInit) ma_mutex_lock(&g_loadMutex);
    result = initSoundFromUtf8Path(&impl->sound, path);
    if (g_loadMutexInit) ma_mutex_unlock(&g_loadMutex);
    if (result != MA_SUCCESS) {
        impl->hasError = MA_TRUE;
        snprintf(impl->errorMessage, sizeof(impl->errorMessage),
                 "Failed to load audio file: %s (ma_result=%d)",
                 path, (int)result);
        if (result == MA_DOES_NOT_EXIST || result == MA_ACCESS_DENIED) {
            return KUI_MEDIA_ERR_FILE;
        }
        if (result == MA_NO_BACKEND || result == MA_NO_DEVICE) {
            return KUI_MEDIA_ERR_AUDIO;
        }
        return KUI_MEDIA_ERR_CODEC;
    }

    impl->soundLoaded = MA_TRUE;
    ma_sound_set_volume(&impl->sound, impl->muted ? 0.0f : impl->volume);
    ma_sound_set_looping(&impl->sound,
                         impl->looping ? MA_TRUE : MA_FALSE);
    return KUI_MEDIA_OK;
}

KUI_MEDIA_API void kui_media_audio_play(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL || !impl->soundLoaded) return;
    if (ma_sound_at_end(&impl->sound)) {
        ma_sound_seek_to_pcm_frame(&impl->sound, 0);
    }
    ma_sound_start(&impl->sound);
}

KUI_MEDIA_API void kui_media_audio_pause(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl != NULL && impl->soundLoaded) ma_sound_stop(&impl->sound);
}

KUI_MEDIA_API void kui_media_audio_stop(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL || !impl->soundLoaded) return;
    ma_sound_stop(&impl->sound);
    ma_sound_seek_to_pcm_frame(&impl->sound, 0);
}

KUI_MEDIA_API int kui_media_audio_isPlaying(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    return impl != NULL && impl->soundLoaded &&
           ma_sound_is_playing(&impl->sound) ? 1 : 0;
}

KUI_MEDIA_API int kui_media_audio_isEnded(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    return impl != NULL && impl->soundLoaded &&
           ma_sound_at_end(&impl->sound) ? 1 : 0;
}

KUI_MEDIA_API int kui_media_audio_hasError(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    return impl == NULL || impl->hasError ? 1 : 0;
}

KUI_MEDIA_API double kui_media_audio_getTime(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    float cursor = 0.0f;
    if (impl == NULL || !impl->soundLoaded) return 0.0;
    ma_sound_get_cursor_in_seconds(&impl->sound, &cursor);
    return (double)cursor;
}

KUI_MEDIA_API void kui_media_audio_seek(KuiAudioPlayer player,
                                        double seconds) {
    AudioPlayerImpl* impl = validate(player);
    float length = 0.0f;
    ma_uint32 sampleRate;
    ma_uint64 frame;
    if (impl == NULL || !impl->soundLoaded) return;
    ma_sound_get_length_in_seconds(&impl->sound, &length);
    if (seconds < 0.0) seconds = 0.0;
    if (seconds > (double)length) seconds = (double)length;
    sampleRate = ma_engine_get_sample_rate(&g_engine);
    frame = (ma_uint64)(seconds * sampleRate);
    ma_sound_seek_to_pcm_frame(&impl->sound, frame);
}

KUI_MEDIA_API double kui_media_audio_getDuration(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    float length = 0.0f;
    if (impl == NULL || !impl->soundLoaded) return 0.0;
    ma_sound_get_length_in_seconds(&impl->sound, &length);
    return (double)length;
}

KUI_MEDIA_API void kui_media_audio_setVolume(KuiAudioPlayer player, float volume) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL) return;
    impl->volume = clampFloat(volume, KUI_MEDIA_AUDIO_VOLUME_MIN,
                             KUI_MEDIA_AUDIO_VOLUME_MAX);
    if (impl->soundLoaded && !impl->muted) {
        ma_sound_set_volume(&impl->sound, impl->volume);
    }
}

KUI_MEDIA_API float kui_media_audio_getVolume(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    return impl != NULL ? impl->volume : 1.0f;
}

KUI_MEDIA_API void kui_media_audio_setMuted(KuiAudioPlayer player, int muted) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL) return;
    impl->muted = muted != 0 ? MA_TRUE : MA_FALSE;
    if (impl->soundLoaded) {
        ma_sound_set_volume(&impl->sound,
                            impl->muted ? 0.0f : impl->volume);
    }
}

KUI_MEDIA_API int kui_media_audio_isMuted(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    return impl != NULL && impl->muted ? 1 : 0;
}

KUI_MEDIA_API void kui_media_audio_setLooping(KuiAudioPlayer player, int loop) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL) return;
    impl->looping = loop != 0 ? MA_TRUE : MA_FALSE;
    if (impl->soundLoaded) {
        ma_sound_set_looping(&impl->sound, impl->looping);
    }
}

KUI_MEDIA_API int kui_media_audio_isLooping(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    return impl != NULL && impl->looping ? 1 : 0;
}

KUI_MEDIA_API void kui_media_audio_setPan(KuiAudioPlayer player, float pan) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL || !impl->soundLoaded) return;
    ma_sound_set_pan(&impl->sound, clampFloat(pan, -1.0f, 1.0f));
}

KUI_MEDIA_API float kui_media_audio_getPan(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL || !impl->soundLoaded) return 0.0f;
    return ma_sound_get_pan(&impl->sound);
}

KUI_MEDIA_API void kui_media_audio_setPitch(KuiAudioPlayer player, float pitch) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL || !impl->soundLoaded) return;
    ma_sound_set_pitch(&impl->sound, clampFloat(pitch, 0.1f, 4.0f));
}

KUI_MEDIA_API float kui_media_audio_getPitch(KuiAudioPlayer player) {
    AudioPlayerImpl* impl = validate(player);
    if (impl == NULL || !impl->soundLoaded) return 1.0f;
    return ma_sound_get_pitch(&impl->sound);
}

/* 无设备模式（KUI_MEDIA_NO_DEVICE=1，或没有声卡 / 设备没起来时的回落）的「虚拟设备」：
 * 没有设备线程拉数据，播放位置靠宿主 tick 去泵进程级的混音引擎。tick 是按播放器登记的（宿主每帧对每个在播的
 * <audio> 与每个在播的 AudioManager 槽位各调一次），但引擎只有一个：以前每次调用都按 dt 读一份 PCM，
 * N 个播放器同时在播，位置就比真实时间快 N 倍（T-BUG-NO-DEVICE-AUDIO-CLOCK-PUMPED-PER-PLAYER）。
 * 现在虚拟设备像真实设备一样跟着单调时钟走：每次调用只推进「自上次推进以来真实经过的时间」，同一帧里的 N 次调用
 * 合起来仍是一帧的时间；不足一个采样帧的零头记在 g_pumpFrameDebt 里滚到下次，位置不会因取整而偏慢。
 * 超过 KUI_NO_DEVICE_IDLE_GAP 没人 tick（窗口空闲、全部暂停）算虚拟设备停过：这一步改用宿主给的 dt（宿主按真实秒数传，
 * 离谱的值退回 1/60 秒），不把空闲的那段时间一口气算成播放时间。 */
#define KUI_NO_DEVICE_IDLE_GAP 0.5
#define KUI_NO_DEVICE_MAX_HOST_STEP 0.25
#define KUI_NO_DEVICE_PUMP_CHUNK_FRAMES 4096

KUI_MEDIA_API void kui_media_audio_tick(KuiAudioPlayer player, double dt) {
    ma_uint32 sampleRate;
    ma_uint32 channels;
    ma_uint64 framesToRead;
    size_t needed;
    float* resized;
    double now;
    double elapsed;
    (void)player;

    if (!ma_atomic_bool32_get(&g_noDeviceMode) ||
        !ma_atomic_bool32_get(&g_engineInit)) {
        return;
    }

    ma_spinlock_lock(&g_pumpLock);
    if (!g_pumpTimerInit) {
        ma_timer_init(&g_pumpTimer);
        g_pumpTimerInit = MA_TRUE;
    }
    now = ma_timer_get_time_in_seconds(&g_pumpTimer);
    elapsed = g_lastPumpSeconds >= 0.0 ? now - g_lastPumpSeconds : -1.0;
    g_lastPumpSeconds = now;
    if (elapsed < 0.0 || elapsed > KUI_NO_DEVICE_IDLE_GAP) {
        elapsed = (dt > 0.0 && dt <= KUI_NO_DEVICE_MAX_HOST_STEP) ? dt : 1.0 / 60.0;
        g_pumpFrameDebt = 0.0;
    }

    sampleRate = ma_engine_get_sample_rate(&g_engine);
    channels = ma_engine_get_channels(&g_engine);
    g_pumpFrameDebt += elapsed * (double)sampleRate;
    framesToRead = (ma_uint64)g_pumpFrameDebt;
    g_pumpFrameDebt -= (double)framesToRead;

    needed = (size_t)KUI_NO_DEVICE_PUMP_CHUNK_FRAMES * channels;
    if (framesToRead > 0 && g_scratchCapacity < needed) {
        resized = (float*)realloc(g_scratchBuffer, needed * sizeof(float));
        if (resized == NULL) {
            ma_spinlock_unlock(&g_pumpLock);
            return;
        }
        g_scratchBuffer = resized;
        g_scratchCapacity = needed;
    }
    while (framesToRead > 0) {
        ma_uint64 chunk = framesToRead > KUI_NO_DEVICE_PUMP_CHUNK_FRAMES
                              ? KUI_NO_DEVICE_PUMP_CHUNK_FRAMES : framesToRead;
        ma_engine_read_pcm_frames(&g_engine, g_scratchBuffer, chunk, NULL);
        framesToRead -= chunk;
    }
    ma_spinlock_unlock(&g_pumpLock);
}
