#include "hmbtn_game.hpp"
#include "ps1_crash_logger.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/input.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <memory>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HMBTN_MAIN", __VA_ARGS__)

namespace {

struct EngineState {
    android_app* app = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    int width = 1280;
    int height = 720;
    bool ready = false;
    hmbtn::GameRuntime game;
};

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
    diag::log("init_egl: eglChooseConfig OK (num_configs=%d)", num_configs);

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
    eglQuerySurface(eng->display, eng->surface, EGL_WIDTH, &eng->width);
    eglQuerySurface(eng->display, eng->surface, EGL_HEIGHT, &eng->height);
    diag::log("init_egl: GLES3 context active (%dx%d), calling game.init", eng->width, eng->height);
    AAssetManager* mgr = (eng->app && eng->app->activity) ? eng->app->activity->assetManager : nullptr;
    diag::log("init_egl: AAssetManager=%p", mgr);
    const bool ok = eng->game.init(mgr, eng->width, eng->height);
    diag::log("init_egl: game.init returned %s", ok ? "true" : "false");
    return ok;
}

void term_egl(EngineState* eng) {
    eng->game.shutdown();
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
            diag::log("APP_CMD_WINDOW_RESIZED");
            if (eng->ready && eng->display != EGL_NO_DISPLAY) {
                eglQuerySurface(eng->display, eng->surface, EGL_WIDTH, &eng->width);
                eglQuerySurface(eng->display, eng->surface, EGL_HEIGHT, &eng->height);
                eng->game.resize(eng->width, eng->height);
            }
            break;
        default:
            break;
    }
}

} // namespace

void android_main(android_app* state) {
    const char* ext_path = (state && state->activity) ? state->activity->externalDataPath : nullptr;
    diag::init_logger(ext_path);
    diag::install_signal_handlers();
    diag::log("android_main: entered (externalDataPath=%s)", ext_path ? ext_path : "(null)");

    auto eng = std::make_unique<EngineState>();
    diag::log("android_main: EngineState allocated on heap (%zu bytes)", sizeof(EngineState));
    eng->app = state;
    state->userData = eng.get();
    state->onAppCmd = handle_cmd;
    state->onInputEvent = handle_input;

    bool logged_first_swap = false;
    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        while (ALooper_pollOnce(eng->ready ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(state, source);
            if (state->destroyRequested != 0) {
                diag::log("android_main: destroyRequested != 0, shutting down");
                term_egl(eng.get());
                return;
            }
        }
        if (eng->ready) {
            eng->game.tick_frame();
            eglSwapBuffers(eng->display, eng->surface);
            if (!logged_first_swap) {
                logged_first_swap = true;
                diag::log("android_main: first eglSwapBuffers completed");
            }
        }
    }
}
