#include "hmbtn_game.hpp"
#include "ps1_crash_logger.hpp"
#include "ps1_credit_overlay.hpp"
#include "retro_video.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/input.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HMBTN_MAIN", __VA_ARGS__)

namespace {

const char* state_name(hmbtn::LoadState state) {
    switch (state) {
        case hmbtn::LoadState::Idle: return "Idle";
        case hmbtn::LoadState::Preparing: return "Preparing";
        case hmbtn::LoadState::Prepared: return "Prepared";
        case hmbtn::LoadState::Running: return "Running";
        case hmbtn::LoadState::Error: return "Error";
    }
    return "?";
}

struct EngineState {
    android_app* app = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    int width = 1280;
    int height = 720;
    bool ready = false;
    bool paused = false;
    double measured_fps = 60.0;
    double fps_timer = 0.0;
    unsigned long long fps_frames = 0;
    hmbtn::GameRuntime game;
    retro::VideoRenderer video;
    ps1::CreditOverlay credit;
    double splash_start = 0.0;
    double running_since = 0.0;
    double next_frame = 0.0;
    bool logged_first_swap = false;
    hmbtn::LoadState last_state = hmbtn::LoadState::Idle;
    double last_state_change = 0.0;
    double last_heartbeat = 0.0;
    unsigned long long frames_rendered = 0;
    bool first_frame_logged = false;
    bool prepared_announced = false;
};

double now_seconds() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
}

bool init_egl(EngineState* eng) {
    diag::log("init_egl: start (window=%p)", eng->app ? eng->app->window : nullptr);
    const EGLint attribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_BLUE_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_RED_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    eng->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (eng->display == EGL_NO_DISPLAY) {
        diag::log("init_egl: ERROR eglGetDisplay returned EGL_NO_DISPLAY (err=0x%X)", eglGetError());
        return false;
    }
    EGLint maj = 0, min = 0;
    if (!eglInitialize(eng->display, &maj, &min)) {
        diag::log("init_egl: ERROR eglInitialize failed (err=0x%X)", eglGetError());
        return false;
    }
    diag::log("init_egl: eglInitialize OK (%d.%d)", maj, min);

    EGLConfig config{};
    EGLint num_configs = 0;
    if (!eglChooseConfig(eng->display, attribs, &config, 1, &num_configs) || num_configs == 0) {
        diag::log("init_egl: ERROR eglChooseConfig failed (num=%d, err=0x%X)", num_configs, eglGetError());
        return false;
    }

    eng->surface = eglCreateWindowSurface(eng->display, config, eng->app->window, nullptr);
    if (eng->surface == EGL_NO_SURFACE) {
        diag::log("init_egl: ERROR eglCreateWindowSurface failed (err=0x%X)", eglGetError());
        return false;
    }
    const EGLint ctx_attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    eng->context = eglCreateContext(eng->display, config, EGL_NO_CONTEXT, ctx_attribs);
    if (eng->context == EGL_NO_CONTEXT) {
        diag::log("init_egl: ERROR eglCreateContext failed (err=0x%X)", eglGetError());
        return false;
    }
    if (!eglMakeCurrent(eng->display, eng->surface, eng->surface, eng->context)) {
        diag::log("init_egl: ERROR eglMakeCurrent failed (err=0x%X)", eglGetError());
        return false;
    }
    eglSwapInterval(eng->display, 1);
    eglQuerySurface(eng->display, eng->surface, EGL_WIDTH, &eng->width);
    eglQuerySurface(eng->display, eng->surface, EGL_HEIGHT, &eng->height);
    diag::log("init_egl: GLES3 context active (%dx%d)", eng->width, eng->height);

    AAssetManager* mgr = (eng->app && eng->app->activity) ? eng->app->activity->assetManager : nullptr;
    const char* internal = (eng->app && eng->app->activity)
        ? eng->app->activity->internalDataPath : nullptr;
    if (!internal || !internal[0]) {
        internal = (eng->app && eng->app->activity)
            ? eng->app->activity->externalDataPath : nullptr;
    }
    diag::log("init_egl: AAssetManager=%p internalDataPath=%s", mgr,
              internal ? internal : "(null)");

    const bool video_ok = eng->video.init();
    if (!video_ok) diag::log("init_egl: video renderer init failed");
    const bool credit_ok = eng->credit.init(mgr);
    if (!credit_ok) diag::log("init_egl: credit overlay init failed");
    if (!eng->game.touch_overlay().init()) {
        diag::log("init_egl: touch overlay init failed");
    }

    if (!eng->game.is_started()) {
        eng->splash_start = now_seconds();
        eng->running_since = 0.0;
        eng->next_frame = 0.0;
        eng->last_state = hmbtn::LoadState::Idle;
        eng->last_state_change = eng->splash_start;
        eng->last_heartbeat = eng->splash_start;
        eng->frames_rendered = 0;
        eng->first_frame_logged = false;
        eng->prepared_announced = false;
        if (internal && internal[0]) {
            const bool started = eng->game.start(mgr, internal);
            diag::log("init_egl: GameRuntime::start=%d", started ? 1 : 0);
        } else {
            diag::log("init_egl: no internal data path, cannot provision ISO");
        }
    } else {
        eng->next_frame = now_seconds();
        eng->paused = false;
        eng->game.set_paused(false);
        diag::log("init_egl: resumed existing GameRuntime session without restart");
    }
    return video_ok;
}

void term_egl(EngineState* eng) {
    eng->paused = true;
    eng->game.set_paused(true);
    eng->game.touch_overlay().shutdown();
    eng->video.shutdown();
    eng->credit.shutdown();
    if (eng->display != EGL_NO_DISPLAY) {
        eglMakeCurrent(eng->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (eng->context != EGL_NO_CONTEXT) eglDestroyContext(eng->display, eng->context);
        if (eng->surface != EGL_NO_SURFACE) eglDestroySurface(eng->display, eng->surface);
        eglTerminate(eng->display);
    }
    eng->display = EGL_NO_DISPLAY;
    eng->context = EGL_NO_CONTEXT;
    eng->surface = EGL_NO_SURFACE;
    eng->ready = false;
}

int32_t handle_input(android_app* app, AInputEvent* event) {
    auto* eng = static_cast<EngineState*>(app->userData);
    const int32_t type = AInputEvent_getType(event);

    if (type == AINPUT_EVENT_TYPE_MOTION) {
        const int32_t src = AInputEvent_getSource(event);
        if ((src & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN && eng->width > 0 && eng->height > 0) {
            const int32_t action = AMotionEvent_getAction(event);
            const int32_t masked = action & AMOTION_EVENT_ACTION_MASK;
            const int32_t ptr_idx = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
            const float fw = static_cast<float>(eng->width);
            const float fh = static_cast<float>(eng->height);

            if (masked == AMOTION_EVENT_ACTION_DOWN || masked == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                const int id = AMotionEvent_getPointerId(event, ptr_idx);
                eng->game.touch_overlay().handle_pointer_down(id, AMotionEvent_getX(event, ptr_idx) / fw, AMotionEvent_getY(event, ptr_idx) / fh);
            } else if (masked == AMOTION_EVENT_ACTION_UP || masked == AMOTION_EVENT_ACTION_POINTER_UP) {
                const int id = AMotionEvent_getPointerId(event, ptr_idx);
                eng->game.touch_overlay().handle_pointer_up(id);
            } else if (masked == AMOTION_EVENT_ACTION_CANCEL) {
                eng->game.touch_overlay().clear_all();
            } else if (masked == AMOTION_EVENT_ACTION_MOVE) {
                const size_t count = AMotionEvent_getPointerCount(event);
                for (size_t i = 0; i < count; ++i) {
                    const int id = AMotionEvent_getPointerId(event, i);
                    eng->game.touch_overlay().handle_pointer_move(id, AMotionEvent_getX(event, i) / fw, AMotionEvent_getY(event, i) / fh);
                }
            }
            return 1;
        }
    } else if (type == AINPUT_EVENT_TYPE_KEY) {
        const int32_t key = AKeyEvent_getKeyCode(event);
        const bool down = (AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN);
        auto& pad = eng->game.pad();
        switch (key) {
            case AKEYCODE_DPAD_UP:     pad.set_gamepad_button(ps1::PAD_UP, down); return 1;
            case AKEYCODE_DPAD_DOWN:   pad.set_gamepad_button(ps1::PAD_DOWN, down); return 1;
            case AKEYCODE_DPAD_LEFT:   pad.set_gamepad_button(ps1::PAD_LEFT, down); return 1;
            case AKEYCODE_DPAD_RIGHT:  pad.set_gamepad_button(ps1::PAD_RIGHT, down); return 1;
            case AKEYCODE_BUTTON_A:    pad.set_gamepad_button(ps1::PAD_CROSS, down); return 1;
            case AKEYCODE_BUTTON_B:    pad.set_gamepad_button(ps1::PAD_CIRCLE, down); return 1;
            case AKEYCODE_BUTTON_X:    pad.set_gamepad_button(ps1::PAD_SQUARE, down); return 1;
            case AKEYCODE_BUTTON_Y:    pad.set_gamepad_button(ps1::PAD_TRIANGLE, down); return 1;
            case AKEYCODE_BUTTON_L1:   pad.set_gamepad_button(ps1::PAD_L1, down); return 1;
            case AKEYCODE_BUTTON_L2:   pad.set_gamepad_button(ps1::PAD_L2, down); return 1;
            case AKEYCODE_BUTTON_R1:   pad.set_gamepad_button(ps1::PAD_R1, down); return 1;
            case AKEYCODE_BUTTON_R2:   pad.set_gamepad_button(ps1::PAD_R2, down); return 1;
            case AKEYCODE_BUTTON_START:  pad.set_gamepad_button(ps1::PAD_START, down); return 1;
            case AKEYCODE_BUTTON_SELECT: pad.set_gamepad_button(ps1::PAD_SELECT, down); return 1;
            default: break;
        }
    }
    return 0;
}

void handle_cmd(android_app* app, int32_t cmd) {
    auto* eng = static_cast<EngineState*>(app->userData);
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            diag::log("APP_CMD_INIT_WINDOW (window=%p)", app->window);
            if (app->window != nullptr) {
                eng->ready = init_egl(eng);
            }
            break;
        case APP_CMD_TERM_WINDOW:
            diag::log("APP_CMD_TERM_WINDOW");
            term_egl(eng);
            break;
        case APP_CMD_WINDOW_RESIZED:
            if (eng->ready && eng->display != EGL_NO_DISPLAY) {
                eglQuerySurface(eng->display, eng->surface, EGL_WIDTH, &eng->width);
                eglQuerySurface(eng->display, eng->surface, EGL_HEIGHT, &eng->height);
                diag::log("APP_CMD_WINDOW_RESIZED (%dx%d)", eng->width, eng->height);
            }
            break;
        case APP_CMD_PAUSE:
        case APP_CMD_STOP:
            diag::log("APP_CMD_PAUSE/STOP: pausing emulation in background");
            eng->paused = true;
            eng->game.set_paused(true);
            break;
        case APP_CMD_RESUME:
        case APP_CMD_GAINED_FOCUS:
            if (eng->ready) {
                diag::log("APP_CMD_RESUME/FOCUS: resuming emulation");
                eng->paused = false;
                eng->game.set_paused(false);
                eng->next_frame = now_seconds();
            }
            break;
        case APP_CMD_LOST_FOCUS:
            eng->game.touch_overlay().clear_all();
            break;
        default:
            break;
    }
}

void render_frame(EngineState* eng) {
    if (eng->width <= 0 || eng->height <= 0) return;
    eglQuerySurface(eng->display, eng->surface, EGL_WIDTH, &eng->width);
    eglQuerySurface(eng->display, eng->surface, EGL_HEIGHT, &eng->height);

    glViewport(0, 0, eng->width, eng->height);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const hmbtn::LoadState state = eng->game.state();
    const bool running = state == hmbtn::LoadState::Running;
    const bool have_frame = running && eng->game.has_frame();
    const double now = now_seconds();

    if (have_frame) {
        eng->video.upload(eng->game.frame());
        eng->video.render(eng->width, eng->height, eng->game.av_info().aspect_ratio);
        if (!eng->first_frame_logged) {
            eng->first_frame_logged = true;
            const auto& frame = eng->game.frame();
            diag::log("first video frame uploaded: %ux%u pitch=%zu surface=%dx%d",
                      frame.width, frame.height, frame.pitch, eng->width, eng->height);
        }
        if (eng->running_since <= 0.0) eng->running_since = now;
    }
    eng->frames_rendered++;

    float splash_alpha = 1.0f;
    if (running && eng->running_since > 0.0) {
        const double fade_start = std::max(eng->running_since, eng->splash_start + 1.2);
        const double fade = (now - fade_start) / 0.6;
        splash_alpha = static_cast<float>(std::clamp(1.0 - fade, 0.0, 1.0));
    }

    if (splash_alpha > 0.001f) {
        eng->credit.render_splash(eng->width, eng->height, splash_alpha);
        if (state == hmbtn::LoadState::Preparing) {
            eng->credit.render_loading_bar(eng->width, eng->height, eng->game.progress());
            char line[96];
            const int percent = static_cast<int>(eng->game.progress() * 100.0f);
            std::snprintf(line, sizeof(line), "MENYIAPKAN ISO %d PERSEN", percent);
            eng->game.touch_overlay().render_status_line(eng->width, eng->height, line,
                                                         0.815f, splash_alpha);
        } else if (state == hmbtn::LoadState::Prepared) {
            eng->credit.render_loading_bar(eng->width, eng->height, 1.0f);
            eng->game.touch_overlay().render_status_line(
                eng->width, eng->height, "ISO SIAP - MEMUAT CORE PCSX REARMED", 0.815f,
                splash_alpha);
        } else if (state == hmbtn::LoadState::Error) {
            const std::string error = eng->game.error();
            eng->game.touch_overlay().render_message(
                eng->width, eng->height, error.empty() ? "KESALAHAN TIDAK DIKETAHUI" : error,
                1.0f);
        }
    }

    if (have_frame) {
        eng->credit.render_title_watermark(eng->width, eng->height, 0.85f);
        eng->game.touch_overlay().render(eng->width, eng->height);
    }
}

} // namespace


namespace {
hmbtn::GameRuntime* g_active_runtime = nullptr;

void jni_call_open_picker(android_app* app) {
    if (!app || !app->activity || !app->activity->vm) return;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        attached = true;
    }
    jclass cls = env->GetObjectClass(app->activity->clazz);
    if (cls) {
        jmethodID mid = env->GetStaticMethodID(cls, "launchSaveFilePicker", "()V");
        if (mid) env->CallStaticVoidMethod(cls, mid);
        env->DeleteLocalRef(cls);
    }
    if (attached) vm->DetachCurrentThread();
}

void jni_call_export_download(android_app* app, const std::string& src_path, const char* name) {
    if (!app || !app->activity || !app->activity->vm || src_path.empty()) return;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
        attached = true;
    }
    jclass cls = env->GetObjectClass(app->activity->clazz);
    if (cls) {
        jmethodID mid = env->GetStaticMethodID(
            cls, "exportFileToDownloads", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
        if (mid) {
            jstring jsrc = env->NewStringUTF(src_path.c_str());
            jstring jname = env->NewStringUTF(name);
            jstring jmime = env->NewStringUTF("application/octet-stream");
            env->CallStaticVoidMethod(cls, mid, jsrc, jname, jmime);
            env->DeleteLocalRef(jsrc);
            env->DeleteLocalRef(jname);
            env->DeleteLocalRef(jmime);
        }
        env->DeleteLocalRef(cls);
    }
    if (attached) vm->DetachCurrentThread();
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_id_ps1port_hmbtn_MainActivity_nativeOnSaveFilePicked(JNIEnv* env, jobject, jstring jpath) {
    if (!jpath || !g_active_runtime) return;
    const char* raw = env->GetStringUTFChars(jpath, nullptr);
    if (raw) {
        g_active_runtime->queue_import_save(raw);
        env->ReleaseStringUTFChars(jpath, raw);
    }
}

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    JNIEnv* env = nullptr;
    if (vm && vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK && env) {
        jclass cls = env->FindClass("id/ps1port/hmbtn/MainActivity");
        if (cls) {
            static const JNINativeMethod kMethods[] = {
                {"nativeOnSaveFilePicked", "(Ljava/lang/String;)V",
                 reinterpret_cast<void*>(&Java_id_ps1port_hmbtn_MainActivity_nativeOnSaveFilePicked)}
            };
            env->RegisterNatives(cls, kMethods, 1);
            env->DeleteLocalRef(cls);
        } else {
            env->ExceptionClear();
        }
    }
    return JNI_VERSION_1_6;
}

void android_main(android_app* state) {
    const char* ext_path = (state && state->activity) ? state->activity->externalDataPath : nullptr;
    diag::init_logger(ext_path);
    diag::install_signal_handlers();
    diag::log("android_main: entered (externalDataPath=%s)", ext_path ? ext_path : "(null)");
    if (state && state->activity) {
        diag::log("android_main: sdk=%d internal=%s assets=%p abi_ptr=%zu",
                  state->activity->sdkVersion,
                  state->activity->internalDataPath ? state->activity->internalDataPath : "(null)",
                  state->activity->assetManager, sizeof(void*));
    }

    auto eng = std::make_unique<EngineState>();
    diag::log("android_main: EngineState allocated on heap (%zu bytes)", sizeof(EngineState));
    eng->app = state;
    g_active_runtime = &eng->game;
    state->userData = eng.get();
    state->onAppCmd = handle_cmd;
    state->onInputEvent = handle_input;

    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(eng->ready ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(state, source);
            if (state->destroyRequested != 0) {
                diag::log("android_main: destroyRequested != 0, shutting down");
                g_active_runtime = nullptr;
                eng->game.stop();
                term_egl(eng.get());
                return;
            }
        }
        if (!eng->ready) continue;

        const double now = now_seconds();
        const hmbtn::LoadState load_state = eng->game.state();
        const float progress = eng->game.progress();
        if (load_state != eng->last_state) {
            diag::log("android_main: state %s -> %s (progress=%.1f%%, after %.2fs)",
                      state_name(eng->last_state), state_name(load_state),
                      progress * 100.0f, now - eng->last_state_change);
            eng->last_state = load_state;
            eng->last_state_change = now;
        }
        if (now - eng->last_heartbeat >= 5.0) {
            eng->last_heartbeat = now;
            diag::log("android_main: heartbeat state=%s progress=%.1f%% has_frame=%d "
                      "rendered=%llu",
                      state_name(load_state), progress * 100.0f,
                      eng->game.has_frame() ? 1 : 0,
                      static_cast<unsigned long long>(eng->frames_rendered));
        }

        if (load_state == hmbtn::LoadState::Prepared) {
            if (!eng->prepared_announced) {
                // Make the blocking core load visible instead of leaving the
                // last ISO progress frame on screen without any explanation.
                eng->prepared_announced = true;
                diag::log("android_main: ISO ready, drawing load notice before retro_load_game");
                render_frame(eng.get());
                eglSwapBuffers(eng->display, eng->surface);
            }
            // Deferred core load happens on this GL thread, then the first frame.
            eng->game.tick();
            eng->next_frame = now;
        } else if (load_state == hmbtn::LoadState::Running && !eng->paused) {
            // Handle HUD Save/Load & Developer actions
            const ps1::OverlayAction act = eng->game.touch_overlay().poll_action();
            if (act != ps1::OverlayAction::None) {
                std::string msg;
                if (act == ps1::OverlayAction::QuickSave) {
                    eng->game.quick_save(msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::QuickLoad) {
                    eng->game.quick_load(msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::ImportSaveFile) {
                    eng->game.touch_overlay().set_toast("PILIH FILE .MCR / .SRM / .STATE");
                    jni_call_open_picker(state);
                } else if (act == ps1::OverlayAction::ExportSaveFiles) {
                    std::string mc_p, st_p;
                    if (eng->game.export_saves((state && state->activity && state->activity->externalDataPath) ? state->activity->externalDataPath : "", mc_p, st_p)) {
                        if (!mc_p.empty()) jni_call_export_download(state, mc_p, "HMBTN_MemoryCard.srm");
                        if (!st_p.empty()) jni_call_export_download(state, st_p, "HMBTN_QuickState.state");
                        eng->game.touch_overlay().set_toast("SAVE DIEKSPOR KE DOWNLOADS");
                    } else {
                        eng->game.touch_overlay().set_toast("BELUM ADA DATA SAVE");
                    }
                } else if (act == ps1::OverlayAction::CycleSpeed) {
                    const int sp = eng->game.cycle_speed();
                    char sp_msg[32];
                    std::snprintf(sp_msg, sizeof(sp_msg), "SPEED %dX AKTIF", sp);
                    eng->game.touch_overlay().set_toast(sp_msg);
                } else if (act == ps1::OverlayAction::ToggleFreezeTime) {
                    const bool frozen = eng->game.toggle_freeze_time();
                    eng->game.touch_overlay().set_toast(frozen ? "DEV: WAKTU DIKUNCI (08:00)" : "DEV: WAKTU BERJALAN NORMAL");
                } else if (act == ps1::OverlayAction::CheatMaxGold) {
                    eng->game.apply_dev_cheat(1, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatMaxStamina) {
                    eng->game.apply_dev_cheat(2, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatMaxLumber) {
                    eng->game.apply_dev_cheat(3, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatMaxTools) {
                    eng->game.apply_dev_cheat(4, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatSunnyWeather) {
                    eng->game.apply_dev_cheat(5, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatMaxHearts) {
                    eng->game.apply_dev_cheat(6, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::RepairMemcard) {
                    eng->game.repair_memcard(msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::DumpRam) {
                    std::string ram_p;
                    if (eng->game.dump_ram((state && state->activity && state->activity->externalDataPath) ? state->activity->externalDataPath : "", ram_p)) {
                        jni_call_export_download(state, ram_p, "hmbtn_ps1_ram.bin");
                        eng->game.touch_overlay().set_toast("RAM 2MB DIEKSPOR KE DOWNLOADS");
                    }
                }
            }

            if (eng->next_frame <= 0.0) eng->next_frame = now;
            double fps = eng->game.av_info().fps;
            if (fps < 1.0) fps = 60.0;
            const double interval = 1.0 / fps;
            if (now >= eng->next_frame) {
                const int ticks = eng->game.is_auto_continuing() ? 4 : eng->game.speed_multiplier();
                for (int t = 0; t < ticks; ++t) {
                    eng->game.tick();
                }
                eng->next_frame += interval;
                if (now - eng->next_frame > 0.25) eng->next_frame = now;
            }

            eng->fps_frames++;
            if (eng->fps_timer <= 0.0) eng->fps_timer = now;
            if (now - eng->fps_timer >= 0.5) {
                eng->measured_fps = static_cast<double>(eng->fps_frames) / (now - eng->fps_timer);
                eng->fps_frames = 0;
                eng->fps_timer = now;
            }
            eng->game.touch_overlay().set_telemetry(
                eng->measured_fps, eng->frames_rendered,
                eng->game.speed_multiplier(), eng->game.is_time_frozen());
        }

        render_frame(eng.get());
                eglSwapBuffers(eng->display, eng->surface);
            }
            // Deferred core load happens on this GL thread, then the first frame.
            eng->game.tick();
            eng->next_frame = now;
        } else if (load_state == hmbtn::LoadState::Running && !eng->paused) {
            // Handle HUD Save/Load & Developer actions
            const ps1::OverlayAction act = eng->game.touch_overlay().poll_action();
            if (act != ps1::OverlayAction::None) {
                std::string msg;
                if (act == ps1::OverlayAction::QuickSave) {
                    eng->game.quick_save(msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::QuickLoad) {
                    eng->game.quick_load(msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::ImportSaveFile) {
                    eng->game.touch_overlay().set_toast("PILIH FILE .MCR / .SRM / .STATE");
                    jni_call_open_picker(state);
                } else if (act == ps1::OverlayAction::ExportSaveFiles) {
                    std::string mc_p, st_p;
                    if (eng->game.export_saves((state && state->activity && state->activity->externalDataPath) ? state->activity->externalDataPath : "", mc_p, st_p)) {
                        if (!mc_p.empty()) jni_call_export_download(state, mc_p, "HMBTN_MemoryCard.srm");
                        if (!st_p.empty()) jni_call_export_download(state, st_p, "HMBTN_QuickState.state");
                        eng->game.touch_overlay().set_toast("SAVE DIEKSPOR KE DOWNLOADS");
                    } else {
                        eng->game.touch_overlay().set_toast("BELUM ADA DATA SAVE");
                    }
                } else if (act == ps1::OverlayAction::ToggleSpeed2x) {
                    eng->speed_2x = !eng->speed_2x;
                    eng->game.touch_overlay().set_toast(eng->speed_2x ? "SPEED 2X AKTIF" : "SPEED 1X NORMAL");
                } else if (act == ps1::OverlayAction::CheatMaxGold) {
                    eng->game.apply_dev_cheat(1, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatMaxStamina) {
                    eng->game.apply_dev_cheat(2, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::CheatMaxLumber) {
                    eng->game.apply_dev_cheat(3, msg);
                    eng->game.touch_overlay().set_toast(msg);
                } else if (act == ps1::OverlayAction::DumpRam) {
                    std::string ram_p;
                    if (eng->game.dump_ram((state && state->activity && state->activity->externalDataPath) ? state->activity->externalDataPath : "", ram_p)) {
                        jni_call_export_download(state, ram_p, "hmbtn_ps1_ram.bin");
                        eng->game.touch_overlay().set_toast("RAM 2MB DIEKSPOR KE DOWNLOADS");
                    }
                }
            }

            if (eng->next_frame <= 0.0) eng->next_frame = now;
            double fps = eng->game.av_info().fps;
            if (fps < 1.0) fps = 60.0;
            const double interval = 1.0 / fps;
            if (now >= eng->next_frame) {
                eng->game.tick();
                if (eng->game.is_auto_continuing()) {
                    eng->game.tick();
                    eng->game.tick();
                    eng->game.tick();
                } else if (eng->speed_2x) {
                    eng->game.tick();
                }
                eng->next_frame += interval;
                if (now - eng->next_frame > 0.25) eng->next_frame = now;
            }

            eng->fps_frames++;
            if (eng->fps_timer <= 0.0) eng->fps_timer = now;
            if (now - eng->fps_timer >= 0.5) {
                eng->measured_fps = static_cast<double>(eng->fps_frames) / (now - eng->fps_timer);
                eng->fps_frames = 0;
                eng->fps_timer = now;
            }
            eng->game.touch_overlay().set_telemetry(eng->measured_fps, eng->frames_rendered, eng->speed_2x);
        }

        render_frame(eng.get());
        eglSwapBuffers(eng->display, eng->surface);
        if (!eng->logged_first_swap) {
            eng->logged_first_swap = true;
            diag::log("android_main: first eglSwapBuffers completed (state=%s)",
                      state_name(load_state));
        }
    }
}
