// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from Switchfin's view/mpv_core (Apache-2.0), originally by xfangfang
// for wiliwili. Changes for Silvita: Vita GXM render path only, Silvita
// options (hardware H.264, bundled CA file), trimmed state and events.
#pragma once

#include <borealis.hpp>
#include <borealis/core/singleton.hpp>
#include <mpv/client.h>
#include <mpv/render.h>

#include <atomic>
#include <string>

#ifdef BOREALIS_USE_GXM
#include <mpv/render_gxm.h>
#include <nanovg_gxm_utils.h>
#endif

enum class MpvEvent {
    FileStarted,
    FileLoaded,
    PlaybackRestart,  // first frame after load or seek
    Paused,
    Resumed,
    LoadingStart,
    LoadingEnd,
    EndOfFile,
    FileError,
    Stopped,
    Progress,  // playback-time changed by a whole second
};

class MPVCore;

/// Renders the pending mpv frame before each UI frame (main thread).
class MPVRenderTicking : public brls::Ticking {
public:
    explicit MPVRenderTicking(MPVCore* core) : core(core) {}

protected:
    bool onUpdate(brls::Time delta) override;

private:
    MPVCore* core;
    brls::Time pausedElapsed = 0;
};

class MPVCore : public brls::Singleton<MPVCore> {
public:
    MPVCore();
    ~MPVCore() = default;

    void init();
    void clean();

    /// loadfile url replace; `options` like "start=12.5".
    void load(const std::string& url, const std::string& options = "");
    void stop();
    void setPause(bool pause);
    void togglePause();
    void seekAbsolute(double seconds);
    /// Adds a sidecar subtitle (WebVTT/SRT URL) and selects it.
    void addSubtitle(const std::string& url);
    void removeSubtitles();

    bool isPaused() const { return paused; }
    bool isStopped() const { return stopped; }
    double position() const { return playbackTime; }
    double duration() const { return mediaDuration; }
    std::string lastError() const { return errorText; }

    void draw(brls::Rect rect, float alpha = 1.0f);
    void renderPendingFrame();

    brls::Event<MpvEvent>* getEvent() { return &events; }

    /// Path of the CA bundle FFmpeg's TLS uses for https streams.
    static inline std::string CA_FILE;
    static inline std::string CONFIG_DIR;
    /// mpv log level v instead of info.
    static inline bool VERBOSE = false;

private:
    static void onWakeup(void* self);
    static void onUpdate(void* self);
    void eventLoop();
    template <typename... Args>
    void command(Args&&... args) {
        const char* cmd[] = {args..., nullptr};
        if (mpv) mpv_command_async(mpv, 0, cmd);
    }

    mpv_handle* mpv = nullptr;
    mpv_render_context* renderContext = nullptr;
    brls::Event<MpvEvent> events;
    MPVRenderTicking renderTicking{this};
    std::atomic_bool renderPending{false};

    bool paused = false;
    bool stopped = true;
    double playbackTime = 0;
    double mediaDuration = 0;
    int64_t lastWholeSecond = -1;
    std::string errorText;
    brls::Event<bool>::Subscription focusSubscription;

    int blockForTargetTime = 0;
#ifdef BOREALIS_USE_GXM
    int nvgImage = 0;
    mpv_gxm_fbo fbo = {
        .render_target = nullptr,
        .color_surface = nullptr,
        .depth_stencil_surface = nullptr,
        .w = DISPLAY_WIDTH,
        .h = DISPLAY_HEIGHT,
        .format = SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_RGBA,
    };
    int flipY = 1;
    mpv_render_param renderParams[4] = {
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {MPV_RENDER_PARAM_GXM_FBO, &fbo},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &blockForTargetTime},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
#endif
};
