// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from Switchfin's view/mpv_core.cpp (Apache-2.0), originally by
// xfangfang for wiliwili. The GXM framebuffer setup and the render ticking
// are kept close to the original. Changes for Silvita: options, events.
#include "view/mpv_core.hpp"

#include <clocale>

#include "util/log.hpp"

#ifdef BOREALIS_USE_GXM
#include <borealis/extern/nanovg/nanovg_gxm.h>
#include <borealis/platforms/psv/psv_video.hpp>
#endif

static void checkError(int status) {
    if (status < 0) brls::Logger::error("mpv: {}", mpv_error_string(status));
}

bool MPVRenderTicking::onUpdate(brls::Time delta) {
    // A paused frame is already in the FBO; still render every 100 ms so a
    // seek while paused shows its new frame.
    if (core->isPaused()) {
        pausedElapsed += delta;
        if (pausedElapsed < 100) return true;
    }
    pausedElapsed = 0;
    core->renderPendingFrame();
    return true;
}

void MPVCore::renderPendingFrame() {
    if (!renderContext || !renderPending.exchange(false)) return;
    uint64_t flags = mpv_render_context_update(renderContext);
#ifdef BOREALIS_USE_GXM
    if (flags & MPV_RENDER_UPDATE_FRAME) {
        mpv_render_context_render(renderContext, renderParams);
        mpv_render_context_report_swap(renderContext);
    }
#else
    (void)flags;
#endif
}

void MPVCore::onUpdate(void* self) { static_cast<MPVCore*>(self)->renderPending = true; }

void MPVCore::onWakeup(void* self) {
    auto* core = static_cast<MPVCore*>(self);
    brls::sync([core] { core->eventLoop(); });
}

MPVCore::MPVCore() {
    init();
    brls::Application::getExitEvent()->subscribe([this] { clean(); });
}

void MPVCore::init() {
    std::setlocale(LC_NUMERIC, "C");
    mpv = mpv_create();
    if (!mpv) brls::fatal("mpv_create failed");

    mpv_set_option_string(mpv, "config", "no");
    if (!CONFIG_DIR.empty()) mpv_set_option_string(mpv, "config-dir", CONFIG_DIR.c_str());
    mpv_set_option_string(mpv, "ytdl", "no");
    mpv_set_option_string(mpv, "osd-level", "0");
    mpv_set_option_string(mpv, "video-timing-offset", "0");
    mpv_set_option_string(mpv, "reset-on-next-file", "speed,pause");
    mpv_set_option_string(mpv, "vo", "libmpv");
    mpv_set_option_string(mpv, "audio-channels", "stereo");
#ifdef SILVITA_VITA3K
    // Vita3K here has no audio device; mpv's vita output then loops on a
    // half-initialized mutex. Emulator builds only.
    mpv_set_option_string(mpv, "ao", "null");
#endif
    mpv_set_option_string(mpv, "vd-lavc-threads", "4");
    mpv_set_option_string(mpv, "fbo-format", "rgba8");
    // h264_vita (sceAvcdec) through mpv's hwdec wrapper selection, as Switchfin
    // does on GXM builds.
    mpv_set_option_string(mpv, "hwdec", "auto");
    mpv_set_option_string(mpv, "hwdec-codecs", "h264");
    // Small demuxer cache: the Vita has little RAM.
    mpv_set_option_string(mpv, "cache", "yes");
    mpv_set_option_string(mpv, "demuxer-max-bytes", "24MiB");
    mpv_set_option_string(mpv, "demuxer-max-back-bytes", "4MiB");
    mpv_set_option_string(mpv, "network-timeout", "20");
    mpv_set_option_string(mpv, "sub-auto", "no");
    mpv_set_option_string(mpv, "sub-font-size", "44");
    if (!CA_FILE.empty()) {
        std::string tls = "tls_verify=1,ca_file=" + CA_FILE;
        mpv_set_option_string(mpv, "stream-lavf-o", tls.c_str());
    }
    // HLS: Silo answers 404 for a transcode segment it has not produced within
    // 3-6 s (silo-server internal/playback/transcode.go maxSegmentWait), which
    // happens while a hardware encoder warms up. FFmpeg's default is to skip a
    // failed segment at once (seg_max_retry=0); retry instead, about 90 s in
    // all. One connection at a time (no prefetch) suits the Vita.
    mpv_set_option_string(mpv, "demuxer-lavf-o", "seg_max_retry=15,http_multiple=0");
    mpv_request_log_messages(mpv, VERBOSE ? "v" : "info");

    if (mpv_initialize(mpv) < 0) {
        mpv_terminate_destroy(mpv);
        mpv = nullptr;
        brls::fatal("mpv_initialize failed");
    }

    checkError(mpv_observe_property(mpv, 1, "core-idle", MPV_FORMAT_FLAG));
    checkError(mpv_observe_property(mpv, 2, "pause", MPV_FORMAT_FLAG));
    checkError(mpv_observe_property(mpv, 3, "duration", MPV_FORMAT_DOUBLE));
    checkError(mpv_observe_property(mpv, 4, "playback-time", MPV_FORMAT_DOUBLE));

#ifdef BOREALIS_USE_GXM
    auto* videoContext = dynamic_cast<brls::PsvVideoContext*>(brls::Application::getPlatform()->getVideoContext());
    NVGXMwindow* gxm = videoContext->getWindow();
    NVGcontext* vg = brls::Application::getNVGContext();
    mpv_gxm_init_params gxmParams = {
        .context = gxm->context,
        .shader_patcher = gxm->shader_patcher,
        .buffer_index = 0,
        .msaa = SCE_GXM_MULTISAMPLE_4X,
    };
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_GXM)},
        {MPV_RENDER_PARAM_GXM_INIT_PARAMS, &gxmParams},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    if (!fbo.render_target) {
        int w = DISPLAY_WIDTH, h = DISPLAY_HEIGHT;
        nvgImage = nvgCreateImageRGBA(vg, w, h, 0, nullptr);
        NVGXMtexture* texture = nvgxmImageHandle(vg, nvgImage);
        NVGXMframebufferInitOptions opts = {
            .display_buffer_count = 1,  // must be 1 for a custom FBO
            .scenesPerFrame = 1,
            .render_target = texture,
            .color_format = SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR,
            .color_surface_type = SCE_GXM_COLOR_SURFACE_LINEAR,
            .display_width = w,
            .display_height = h,
            .display_stride = ALIGN(w, 8),
        };
        NVGXMframebuffer* fb = gxmCreateFramebuffer(&opts);
        fbo.render_target = fb->gxm_render_target;
        fbo.color_surface = &fb->gxm_color_surfaces[0].surface;
        fbo.depth_stencil_surface = &fb->gxm_depth_stencil_surface;
        fbo.w = w;
        fbo.h = h;
    }
    if (mpv_render_context_create(&renderContext, mpv, params) < 0) {
        mpv_terminate_destroy(mpv);
        mpv = nullptr;
        brls::fatal("mpv_render_context_create failed");
    }
#endif
    brls::Logger::info("mpv client API {:#x}", mpv_client_api_version());
    mpv_set_wakeup_callback(mpv, onWakeup, this);
    if (renderContext) mpv_render_context_set_update_callback(renderContext, onUpdate, this);
    renderPending = false;
    renderTicking.start();

    // Pause when the Vita suspends or the PS button opens the system menu.
    focusSubscription = brls::Application::getWindowFocusChangedEvent()->subscribe([this](bool focus) {
        static bool wasPlaying = false;
        if (!focus) {
            wasPlaying = !paused && !stopped;
            setPause(true);
        } else if (wasPlaying) {
            setPause(false);
        }
    });
}

void MPVCore::clean() {
    brls::Application::getWindowFocusChangedEvent()->unsubscribe(focusSubscription);
    renderTicking.stop();
    renderPending = false;
    if (mpv) checkError(mpv_command_string(mpv, "quit"));
    if (renderContext) {
        mpv_render_context_free(renderContext);
        renderContext = nullptr;
    }
    if (mpv) {
        mpv_terminate_destroy(mpv);
        mpv = nullptr;
    }
}

void MPVCore::load(const std::string& url, const std::string& options) {
    errorText.clear();
    brls::Logger::info("mpv load {} {}", applog::redact(url), options);
    playbackTime = 0;
    mediaDuration = 0;
    lastWholeSecond = -1;
    // mpv >= 2.3 takes an index before the options argument.
    if (mpv_client_api_version() >= MPV_MAKE_VERSION(2, 3)) {
        const char* cmd[] = {"loadfile", url.c_str(), "replace", "0", options.c_str(), nullptr};
        mpv_command_async(mpv, 0, cmd);
    } else {
        const char* cmd[] = {"loadfile", url.c_str(), "replace", options.c_str(), nullptr};
        mpv_command_async(mpv, 0, cmd);
    }
}

void MPVCore::stop() { command("stop"); }

void MPVCore::setPause(bool pause) { command("set", "pause", pause ? "yes" : "no"); }

void MPVCore::togglePause() { command("cycle", "pause"); }

void MPVCore::seekAbsolute(double seconds) {
    std::string pos = std::to_string(seconds < 0 ? 0 : seconds);
    command("seek", pos.c_str(), "absolute");
}

void MPVCore::addSubtitle(const std::string& url) { command("sub-add", url.c_str(), "select"); }

void MPVCore::removeSubtitles() {
    command("set", "sid", "no");
}

void MPVCore::draw(brls::Rect rect, float alpha) {
    if (!renderContext) return;
#ifdef BOREALIS_USE_GXM
    NVGcontext* vg = brls::Application::getNVGContext();
    NVGpaint img = nvgImagePattern(vg, rect.getMinX(), rect.getMinY(), rect.getWidth(), rect.getHeight(), 0,
        nvgImage, alpha);
    nvgBeginPath(vg);
    nvgRect(vg, rect.getMinX(), rect.getMinY(), rect.getWidth(), rect.getHeight());
    nvgFillPaint(vg, img);
    nvgFill(vg);
#else
    (void)rect;
    (void)alpha;
#endif
}

void MPVCore::eventLoop() {
    while (mpv) {
        mpv_event* event = mpv_wait_event(mpv, 0);
        switch (event->event_id) {
        case MPV_EVENT_NONE: return;
        case MPV_EVENT_SHUTDOWN: return;
        case MPV_EVENT_LOG_MESSAGE: {
            auto* log = static_cast<mpv_event_log_message*>(event->data);
            std::string text = log->text;
            while (!text.empty() && text.back() == '\n') text.pop_back();
            text = applog::redact(text);
            if (log->log_level <= MPV_LOG_LEVEL_ERROR) {
                brls::Logger::error("mpv {}: {}", log->prefix, text);
                errorText = text;
            } else if (log->log_level <= MPV_LOG_LEVEL_WARN) {
                brls::Logger::warning("mpv {}: {}", log->prefix, text);
                if (errorText.empty()) errorText = text;
            } else if (log->log_level <= MPV_LOG_LEVEL_INFO) {
                brls::Logger::info("mpv {}: {}", log->prefix, text);
            } else {
                brls::Logger::debug("mpv {}: {}", log->prefix, text);
            }
            break;
        }
        case MPV_EVENT_START_FILE:
            events.fire(MpvEvent::FileStarted);
            events.fire(MpvEvent::LoadingStart);
            break;
        case MPV_EVENT_FILE_LOADED: {
            char* fmt = mpv_get_property_string(mpv, "file-format");
            char* vcodec = mpv_get_property_string(mpv, "video-codec");
            char* acodec = mpv_get_property_string(mpv, "audio-codec-name");
            brls::Logger::info("mpv file loaded: format={} video={} audio={}", fmt ? fmt : "?",
                vcodec ? vcodec : "?", acodec ? acodec : "?");
            mpv_free(fmt);
            mpv_free(vcodec);
            mpv_free(acodec);
            events.fire(MpvEvent::FileLoaded);
            break;
        }
        case MPV_EVENT_PLAYBACK_RESTART: {
            char* hw = mpv_get_property_string(mpv, "hwdec-current");
            char* dec = mpv_get_property_string(mpv, "video-codec");
            brls::Logger::info("mpv playback started: hwdec={} decoder={}", hw ? hw : "no", dec ? dec : "?");
            mpv_free(hw);
            mpv_free(dec);
        }
            stopped = false;
            events.fire(MpvEvent::PlaybackRestart);
            events.fire(paused ? MpvEvent::Paused : MpvEvent::Resumed);
            break;
        case MPV_EVENT_END_FILE: {
            stopped = true;
            auto* end = static_cast<mpv_event_end_file*>(event->data);
            brls::Logger::info("mpv end file: reason={} error={}", (int)end->reason,
                end->error < 0 ? mpv_error_string(end->error) : "none");
            if (end->reason == MPV_END_FILE_REASON_ERROR) {
                if (errorText.empty()) errorText = mpv_error_string(end->error);
                events.fire(MpvEvent::FileError);
            } else if (end->reason == MPV_END_FILE_REASON_EOF) {
                events.fire(MpvEvent::EndOfFile);
            } else {
                events.fire(MpvEvent::Stopped);
            }
            break;
        }
        case MPV_EVENT_PROPERTY_CHANGE: {
            auto* prop = static_cast<mpv_event_property*>(event->data);
            if (prop->format == MPV_FORMAT_NONE) break;
            switch (event->reply_userdata) {
            case 1:
                events.fire(*(int*)prop->data ? MpvEvent::LoadingStart : MpvEvent::LoadingEnd);
                break;
            case 2:
                paused = *(int*)prop->data;
                if (!stopped) events.fire(paused ? MpvEvent::Paused : MpvEvent::Resumed);
                break;
            case 3: mediaDuration = *(double*)prop->data; break;
            case 4: {
                playbackTime = *(double*)prop->data;
                int64_t whole = (int64_t)playbackTime;
                if (whole != lastWholeSecond) {
                    lastWholeSecond = whole;
                    events.fire(MpvEvent::Progress);
                }
                break;
            }
            default: break;
            }
            break;
        }
        default: break;
        }
    }
}
