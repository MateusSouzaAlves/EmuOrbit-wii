#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <jni.h>
#include <libretro.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
constexpr char Tag[] = "EmuOrbitDolphin";
constexpr int TextureSize = 1024;
constexpr size_t SampleCapacity = 16384;
constexpr size_t MaxStateBytes = 256u * 1024 * 1024;
constexpr unsigned UprightWiiRemote = RETRO_DEVICE_JOYPAD;
constexpr unsigned ClassicController = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 3);
constexpr unsigned SidewaysWiiRemote = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 1);
constexpr unsigned WiiRemoteWithNunchuk = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_JOYPAD, 2);

struct DiscProfile {
    unsigned controller = ClassicController;
    bool parallel = false;
    const char* cpuClockRate = nullptr;
    bool spiderMan = false;
};

DiscProfile profileForDisc(const std::string& content) {
    std::array<char, 0x74> header{};
    std::ifstream disc(content, std::ios::binary);
    if (!disc.read(header.data(), header.size())) return {};

    const std::string_view bytes(header.data(), header.size());
    const bool rvz = bytes.substr(0, 4) == "RVZ\x01";
    const auto offset = rvz ? 0x58 : 0;
    if (bytes.substr(offset + 0x18, 4) != "\x5d\x1c\x9e\xa3") return {};

    // Use the disc ID because staged imports may be renamed.
    const auto id = bytes.substr(offset, 6);
    // Parallel CPU/GPU is opt-in per tested edition, independent of controller type.
    if (id == "SF8P01") return {SidewaysWiiRemote, true};
    if (id == "SF8E01" || id == "SF8J01") return {SidewaysWiiRemote, false};
    if (id == "SOJP41") return {ClassicController, true};
    // Battle Revolution (Europe) still needs the reduced guest clock during battle.
    if (id == "RPBP01") return {UprightWiiRemote, true, "0.80"};
    if (id == "SEMP4Q") return {WiiRemoteWithNunchuk, false};
    if (id == "R3SP52") return {WiiRemoteWithNunchuk, false, nullptr, true};
    // Galaxy 1 and 2 (Europe): parallel CPU/GPU with the Wii pointer at stock guest speed.
    if (id == "RMGP01" || id == "SB4P01") return {WiiRemoteWithNunchuk, true};
    return {};
}

const char* controllerOption(unsigned controller) {
    if (controller == WiiRemoteWithNunchuk) return "nunchuk";
    if (controller == SidewaysWiiRemote) return "sideways";
    if (controller == UprightWiiRemote) return "upright";
    return "classic";
}

#define DOLPHIN_SYMBOLS(F) \
    F(retro_api_version) F(retro_set_environment) F(retro_set_video_refresh) \
    F(retro_set_audio_sample) F(retro_set_audio_sample_batch) F(retro_set_input_poll) \
    F(retro_set_input_state) F(retro_set_controller_port_device) F(retro_init) F(retro_deinit) \
    F(retro_load_game) F(retro_unload_game) F(retro_get_system_av_info) F(retro_run) \
    F(retro_reset) F(retro_serialize_size) F(retro_serialize) F(retro_unserialize)

void check(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct Session;
std::mutex sessionMutex;
std::atomic<Session*> active{nullptr};

struct Session {
    std::unique_lock<std::mutex> owner{sessionMutex, std::try_to_lock};
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface idle = EGL_NO_SURFACE;
    EGLSurface output = EGL_NO_SURFACE;
    ANativeWindow* window = nullptr;
    GLuint framebuffer = 0, color = 0, depth = 0;
    std::string systemDir, saveDir, content;
    void* library = nullptr;
    retro_hw_render_callback hardware{};
    retro_system_av_info av{};
    std::atomic<bool> stopped{false};
    bool initialized = false, loaded = false, ready = false, published = false;
    unsigned glMinor = 0, width = 0, height = 0, frames = 0;
    bool inputReported = false;
    bool audioReported = false;
    DiscProfile profile;
    bool refreshTiming = false;
    bool fill = false;
    float zoom = 1.0f;
    std::atomic<unsigned> buttons{0};
    std::array<std::atomic<int16_t>, 4> axes{};
    std::mutex audioLock;
    std::array<int16_t, SampleCapacity> samples{};
    size_t count = 0;

#define DECLARE(name) decltype(&name) name##_ = nullptr;
    DOLPHIN_SYMBOLS(DECLARE)
#undef DECLARE

    bool current(EGLSurface surface) const {
        return eglMakeCurrent(display, surface, surface, context) == EGL_TRUE;
    }

    void detach() {
        if (output != EGL_NO_SURFACE) {
            current(idle);
            eglDestroySurface(display, output);
            output = EGL_NO_SURFACE;
        }
        if (window) ANativeWindow_release(window);
        window = nullptr;
    }

    ~Session() {
        if (!published) return;
        if (idle != EGL_NO_SURFACE && context != EGL_NO_CONTEXT) current(idle);
        if (loaded) retro_unload_game_();
        if (ready && hardware.context_destroy) hardware.context_destroy();
        if (initialized) retro_deinit_();
        if (context != EGL_NO_CONTEXT) {
            glDeleteFramebuffers(1, &framebuffer);
            glDeleteTextures(1, &color);
            glDeleteRenderbuffers(1, &depth);
            detach();
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (idle != EGL_NO_SURFACE) eglDestroySurface(display, idle);
            eglDestroyContext(display, context);
        }
        if (display != EGL_NO_DISPLAY) eglTerminate(display);
        eglReleaseThread();
        active.store(nullptr);
        if (library) dlclose(library);
    }

    void createGraphics() {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        check(display != EGL_NO_DISPLAY && eglInitialize(display, nullptr, nullptr), "EGL unavailable");
        const EGLint attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT | EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
        EGLint n = 0;
        check(eglBindAPI(EGL_OPENGL_ES_API) && eglChooseConfig(display, attributes, &config, 1, &n)
            && n > 0, "OpenGL ES 3 unavailable");
        const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        const EGLint pixel[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
        idle = eglCreatePbufferSurface(display, config, pixel);
        check(context != EGL_NO_CONTEXT && idle != EGL_NO_SURFACE && current(idle), "OpenGL context unavailable");
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        check(major >= 3, "OpenGL ES 3 required");
        glMinor = minor;

        glGenFramebuffers(1, &framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glGenTextures(1, &color);
        glBindTexture(GL_TEXTURE_2D, color);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, TextureSize, TextureSize);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glGenRenderbuffers(1, &depth);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, TextureSize, TextureSize);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
        check(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "Dolphin framebuffer unavailable");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    static void log(retro_log_level level, const char* format, ...) {
        if (level < RETRO_LOG_WARN) return;
        va_list args;
        va_start(args, format);
        __android_log_vprint(level == RETRO_LOG_ERROR ? ANDROID_LOG_ERROR : ANDROID_LOG_WARN, Tag, format, args);
        va_end(args);
    }

    static bool environment(unsigned command, void* data) {
        auto* session = active.load();
        if (!session) return false;
        auto& s = *session;
        switch (command) {
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
            *static_cast<const char**>(data) = s.systemDir.c_str();
            return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            *static_cast<const char**>(data) = s.saveDir.c_str();
            return true;
        case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
            *static_cast<unsigned*>(data) = RETRO_HW_CONTEXT_OPENGLES_VERSION;
            return true;
        case RETRO_ENVIRONMENT_SET_HW_RENDER: {
            auto& hw = *static_cast<retro_hw_render_callback*>(data);
            bool supported = hw.context_type == RETRO_HW_CONTEXT_OPENGLES3 ||
                (hw.context_type == RETRO_HW_CONTEXT_OPENGLES_VERSION && hw.version_major == 3 &&
                    hw.version_minor <= s.glMinor);
            if (!supported) return false;
            hw.get_current_framebuffer = []() -> uintptr_t {
                auto* currentSession = active.load();
                return currentSession ? currentSession->framebuffer : 0;
            };
            hw.get_proc_address = [](const char* name) { return eglGetProcAddress(name); };
            s.hardware = hw;
            return true;
        }
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            static_cast<retro_log_callback*>(data)->log = log;
            return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
            *static_cast<unsigned*>(data) = 2;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            auto& var = *static_cast<retro_variable*>(data);
            std::string_view key = var.key ? var.key : "";
            var.value = nullptr;
            if (key == "dolphin_osd_enabled") var.value = "disabled";
            if (key == "dolphin_renderer") var.value = "Hardware";
            if (key == "dolphin_efb_scale") var.value = "1";
            if (key == "dolphin_wiimote_default_device") var.value = controllerOption(s.profile.controller);
            if (key == "dolphin_ir_mode" && (s.profile.controller == WiiRemoteWithNunchuk ||
                s.profile.controller == UprightWiiRemote)) var.value = "0";
            if (key == "emuorbit_spider_man_motion" && s.profile.spiderMan) var.value = "enabled";
            if (key == "dolphin_main_cpu_thread") var.value = s.profile.parallel ? "enabled" : "disabled";
            if (key == "dolphin_sync_gpu" && s.profile.parallel) var.value = "disabled";
            if (key == "dolphin_cpu_clock_rate") var.value = s.profile.cpuClockRate;
            if (key == "dolphin_main_load_game_into_memory") var.value = "disabled";
            return var.value != nullptr;
        }
        case RETRO_ENVIRONMENT_GET_JIT_CAPABLE:
            *static_cast<bool*>(data) = true;
            return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            *static_cast<bool*>(data) = true;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
            *static_cast<bool*>(data) = false;
            return true;
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
            return *static_cast<retro_pixel_format*>(data) == RETRO_PIXEL_FORMAT_XRGB8888;
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
            s.av = *static_cast<retro_system_av_info*>(data);
            return true;
        case RETRO_ENVIRONMENT_SET_GEOMETRY:
            s.av.geometry = *static_cast<retro_game_geometry*>(data);
            // Dolphin can report its settled refresh rate through a geometry-only
            // notification. Query timing after retro_run, outside the callback.
            s.refreshTiming = true;
            return true;
        case RETRO_ENVIRONMENT_SHUTDOWN:
            s.stopped.store(true);
            return true;
        case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
        case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
        case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
            return true;
        default:
            return false;
        }
    }

    static void video(const void* data, unsigned w, unsigned h, size_t) {
        auto* s = active.load();
        if (!s || (data != RETRO_HW_FRAME_BUFFER_VALID && (data || s->frames != 0)) ||
                !w || !h || w > TextureSize || h > TextureSize) return;
        s->width = w;
        s->height = h;
        ++s->frames;
    }

    static size_t audio(const int16_t* pcm, size_t frames) {
        auto* s = active.load();
        if (!s || !pcm) return 0;
        std::lock_guard<std::mutex> lock(s->audioLock);
        size_t accepted = std::min(frames, (s->samples.size() - s->count) / 2);
        std::copy_n(pcm, accepted * 2, s->samples.data() + s->count);
        s->count += accepted * 2;
        return frames;
    }

    static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id) {
        auto* s = active.load();
        if (!s || port != 0) return 0;
        if (device == RETRO_DEVICE_JOYPAD) {
            unsigned buttons = s->buttons.load();
            // The Wii Remote maps R2 to Shake. Also accept the onscreen X.
            constexpr unsigned x = 1u << RETRO_DEVICE_ID_JOYPAD_X;
            if (s->profile.controller != ClassicController && !s->profile.spiderMan && (buttons & x))
                buttons = (buttons & ~x) | (1u << RETRO_DEVICE_ID_JOYPAD_R2);
            if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return static_cast<int16_t>(buttons);
            return id < 16 ? (buttons >> id) & 1u : 0;
        }
        if (device == RETRO_DEVICE_ANALOG && index < 2 && id < 2) return s->axes[index * 2 + id].load();
        return 0;
    }

    void boot(const std::string& path) {
        check(owner.owns_lock(), "Another Wii session is closing");
        profile = profileForDisc(content);
        published = true;
        active.store(this);
        createGraphics();
        // A rejected boot can leave process-wide Dolphin static destructors unsafe to run.
        // Keep the core mapped while releasing each session through the Libretro API.
        library = dlopen(path.c_str(), RTLD_LOCAL | RTLD_NOW | RTLD_NODELETE);
        check(library != nullptr, "Dolphin library unavailable");
#define RESOLVE(name) name##_ = reinterpret_cast<decltype(name##_)>(dlsym(library, #name)); \
        check(name##_ != nullptr, "Missing Dolphin entry point: " #name);
        DOLPHIN_SYMBOLS(RESOLVE)
#undef RESOLVE
        check(retro_api_version_() == RETRO_API_VERSION, "Incompatible Dolphin library");
        retro_set_environment_(environment);
        retro_set_video_refresh_(video);
        retro_set_audio_sample_([](int16_t left, int16_t right) {
            const int16_t pair[] = {left, right};
            audio(pair, 1);
        });
        retro_set_audio_sample_batch_(audio);
        retro_set_input_poll_([] {});
        retro_set_input_state_(input);
        retro_init_();
        initialized = true;
        retro_game_info game{content.c_str(), nullptr, 0, nullptr};
        check(retro_load_game_(&game), "Dolphin rejected Wii content");
        loaded = true;
        check(hardware.context_reset != nullptr, "Dolphin did not request a supported graphics context");
        hardware.context_reset();
        ready = true;
        retro_set_controller_port_device_(0, profile.controller);
        for (unsigned port = 1; port < 4; ++port) retro_set_controller_port_device_(port, RETRO_DEVICE_NONE);
        retro_get_system_av_info_(&av);
        __android_log_print(ANDROID_LOG_INFO, Tag, "Wii ready, GLES 3.%u, %.2f Hz, %.0f Hz audio", glMinor,
                av.timing.fps, av.timing.sample_rate);
        __android_log_print(ANDROID_LOG_INFO, Tag, "Wii controller: %s", controllerOption(profile.controller));
    }

    bool attach(ANativeWindow* next) {
        detach();
        if (!next) return true;
        window = next;
        // The core renders at 1x. Bound only the final blit to the TextureView,
        // preserving its aspect ratio and keeping the separate Android UI at native size.
        const int w = ANativeWindow_getWidth(window), h = ANativeWindow_getHeight(window);
        if (w > h && h > 720) {
            const int targetWidth = (w * 720 / h + 1) & ~1;
            // A backend rejecting the hint simply keeps the default geometry.
            ANativeWindow_setBuffersGeometry(window, targetWidth, 720, 0);
        }
        output = eglCreateWindowSurface(display, config, window, nullptr);
        if (output != EGL_NO_SURFACE && current(output)) {
            eglSwapInterval(display, 0);
            return true;
        }
        detach();
        return false;
    }

    bool present() {
        if (!width || !height) return true;
        EGLint w = 0, h = 0;
        if (!eglQuerySurface(display, output, EGL_WIDTH, &w) ||
            !eglQuerySurface(display, output, EGL_HEIGHT, &h)) return false;
        if (w <= 0 || h <= 0) return true;
        float ratio = av.geometry.aspect_ratio;
        if (!std::isfinite(ratio) || ratio < 1 || ratio > 3) ratio = 4.0f / 3.0f;
        float pictureHeight = fill ? std::max<float>(h, w / ratio) : std::min<float>(h, w / ratio);
        int fitWidth = std::max(1, static_cast<int>(std::round(pictureHeight * ratio * zoom)));
        int fitHeight = std::max(1, static_cast<int>(std::round(pictureHeight * zoom)));
        int left = (w - fitWidth) / 2, bottom = (h - fitHeight) / 2;
        GLint previousDraw, previousRead;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
        GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        const GLfloat black[] = {0, 0, 0, 1};
        glClearBufferfv(GL_COLOR, 0, black);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        int firstY = hardware.bottom_left_origin ? 0 : height;
        int lastY = hardware.bottom_left_origin ? height : 0;
        glBlitFramebuffer(0, firstY, width, lastY, left, bottom, left + fitWidth, bottom + fitHeight,
                GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previousDraw);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, previousRead);
        if (scissor) glEnable(GL_SCISSOR_TEST);
        return eglSwapBuffers(display, output) == EGL_TRUE;
    }
};

std::string toString(JNIEnv* env, jstring value) {
    const char* chars = env->GetStringUTFChars(value, nullptr);
    check(chars != nullptr, "Missing Wii path");
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

Session& from(jlong pointer) { return *reinterpret_cast<Session*>(pointer); }
}

#define JNI_METHOD(name) Java_com_mateussouza_emuorbit_advance_emulator_wii_WiiNative_##name
extern "C" JNIEXPORT jlong JNICALL JNI_METHOD(open)(JNIEnv* env, jclass,
        jstring library, jstring content, jstring system, jstring saves) {
    try {
        auto session = std::make_unique<Session>();
        session->content = toString(env, content);
        session->systemDir = toString(env, system);
        session->saveDir = toString(env, saves);
        session->boot(toString(env, library));
        return reinterpret_cast<jlong>(session.release());
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_WARN, Tag, "Wii session failed: %s", error.what());
        if (!env->ExceptionCheck()) env->ThrowNew(env->FindClass("java/io/IOException"), error.what());
        return 0;
    }
}

extern "C" JNIEXPORT jboolean JNICALL JNI_METHOD(surface)(JNIEnv* env, jclass, jlong pointer, jobject surface) {
    if (!surface) return from(pointer).attach(nullptr);
    auto* window = ANativeWindow_fromSurface(env, surface);
    return window && from(pointer).attach(window);
}

extern "C" JNIEXPORT jint JNICALL JNI_METHOD(frame)(JNIEnv* env, jclass, jlong pointer,
        jint buttons, jint lx, jint ly, jint rx, jint ry, jshortArray pcm) {
    auto& s = from(pointer);
    if (s.stopped.load() || s.output == EGL_NO_SURFACE) return -1;
    if (buttons && !s.inputReported) {
        s.inputReported = true;
        __android_log_print(ANDROID_LOG_INFO, Tag, "Input reached the Wii session");
    }
    s.buttons.store(buttons);
    s.axes[0].store(lx);
    s.axes[1].store(ly);
    s.axes[2].store(rx);
    s.axes[3].store(ry);
    unsigned previousFrames = s.frames;
    s.retro_run_();
    if (s.refreshTiming) {
        retro_system_av_info updated{};
        s.retro_get_system_av_info_(&updated);
        s.av.timing.fps = updated.timing.fps;
        s.refreshTiming = false;
    }
    if (s.stopped.load() || (previousFrames != s.frames && !s.present())) return -1;
    if (previousFrames != s.frames && (s.frames == 1 || s.frames == 120 || s.frames == 600)) {
        __android_log_print(ANDROID_LOG_INFO, Tag, "Presented %u Wii frames (%ux%u)", s.frames, s.width, s.height);
    }
    std::lock_guard<std::mutex> lock(s.audioLock);
    auto count = std::min(static_cast<jsize>(s.count), env->GetArrayLength(pcm));
    if (count > 0) {
        if (!s.audioReported && std::any_of(s.samples.begin(), s.samples.begin() + count,
                [](int16_t sample) { return sample != 0; })) {
            s.audioReported = true;
            __android_log_print(ANDROID_LOG_INFO, Tag, "Wii produced non-silent PCM");
        }
        env->SetShortArrayRegion(pcm, 0, count, s.samples.data());
    }
    s.count = 0;
    return count;
}

extern "C" JNIEXPORT jboolean JNICALL JNI_METHOD(picture)(JNIEnv*, jclass, jlong pointer,
        jboolean fill, jint zoom) {
    auto& s = from(pointer);
    s.fill = fill;
    s.zoom = std::clamp(zoom, 100, 150) / 100.f;
    return s.output == EGL_NO_SURFACE || s.present();
}

extern "C" JNIEXPORT void JNICALL JNI_METHOD(reset)(JNIEnv*, jclass, jlong pointer) {
    from(pointer).retro_reset_();
}

extern "C" JNIEXPORT jboolean JNICALL JNI_METHOD(state)(JNIEnv* env, jclass, jlong pointer,
        jstring path, jboolean save) {
    try {
        auto& s = from(pointer);
        if (s.frames == 0 || s.stopped.load()) return false;
        // Dolphin's state is larger than the JVM heap on some phones. Map the private
        // file directly. Java replaces the previous slot only after the write succeeds.
        int fd = open(toString(env, path).c_str(),
                (save ? O_RDWR | O_TRUNC : O_RDONLY) | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) return false;
        struct stat info{};
        size_t size = 0;
        if (save) {
            size = s.retro_serialize_size_();
        } else if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0) {
            size = static_cast<size_t>(info.st_size);
        }
        bool success = false;
        if (size > 0 && size <= MaxStateBytes && (!save || posix_fallocate(fd, 0, size) == 0)) {
            void* mapped = mmap(nullptr, size, save ? PROT_READ | PROT_WRITE : PROT_READ,
                    save ? MAP_SHARED : MAP_PRIVATE, fd, 0);
            if (mapped != MAP_FAILED) {
                success = save ? s.retro_serialize_(mapped, size) : s.retro_unserialize_(mapped, size);
                munmap(mapped, size);
                if (success && save) success = fsync(fd) == 0;
            }
        }
        close(fd);
        return success;
    } catch (const std::exception& error) {
        if (!env->ExceptionCheck()) env->ThrowNew(env->FindClass("java/io/IOException"), error.what());
        return false;
    }
}

extern "C" JNIEXPORT jint JNICALL JNI_METHOD(sampleRate)(JNIEnv*, jclass, jlong pointer) {
    return from(pointer).av.timing.sample_rate;
}
extern "C" JNIEXPORT jdouble JNICALL JNI_METHOD(fps)(JNIEnv*, jclass, jlong pointer) {
    return from(pointer).av.timing.fps;
}
extern "C" JNIEXPORT void JNICALL JNI_METHOD(close)(JNIEnv*, jclass, jlong pointer) {
    delete reinterpret_cast<Session*>(pointer);
}
