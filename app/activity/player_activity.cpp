// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
//
// Protocol rules this screen follows (silo-server playback-protocol-v3.md and
// playback-api.md, see API_NOTES.md section 5):
// - progress every 10 s while the session is open, playing or paused;
// - positions sent to the server are source positions (player + offset);
// - seeks are local when can_seek_anywhere, otherwise a seek_reanchor replan;
// - a playback failure asks for a failure_recovery replan, bounded by the
//   attempt count, and shows the terminal reason when the server gives up;
// - 404 from progress starts a new attempt at the current position, 410 leaves;
// - leaving always sends a stop with the final position.
#include "activity/player_activity.hpp"

#include <cmath>

#include "view/ui.hpp"

namespace {

/// Draws the current mpv frame, letterboxed to the view.
class VideoSurface : public brls::View {
public:
    VideoSurface() {
        setFocusable(false);
        setBackgroundColor(nvgRGB(0, 0, 0));
    }
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) override {
        nvgBeginPath(vg);
        nvgRect(vg, x, y, width, height);
        nvgFillColor(vg, nvgRGB(0, 0, 0));
        nvgFill(vg);
        MPVCore::instance().draw(brls::Rect(x, y, width, height), getAlpha());
    }
};

}  // namespace

/// Thin seek bar.
class ProgressBar : public brls::View {
public:
    ProgressBar() { setHeight(6); }
    float value = 0;
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style, brls::FrameContext*) override {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, width, height, height / 2);
        nvgFillColor(vg, nvgRGBA(255, 255, 255, 60));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, width * std::max(0.f, std::min(1.f, value)), height, height / 2);
        nvgFillColor(vg, ui::color("brls/accent"));
        nvgFill(vg);
    }
};

/// Shared with background tasks so they can outlive the activity.
struct PlayerActivity::State {
    std::unique_ptr<silo::PlaybackSession> session;
    silo::WatchDetail watch;
    silo::Plan plan;  // UI-thread copy of the current plan
};

PlayerActivity::PlayerActivity(std::string contentId, std::string title, std::string fileId, bool fromStart)
    : state(std::make_shared<State>()),
      contentId(std::move(contentId)),
      title(std::move(title)),
      fileId(std::move(fileId)),
      fromStart(fromStart) {}

PlayerActivity::~PlayerActivity() {
    *alive = false;
    progressTimer.stop();
    if (seekDelay) brls::cancelDelay(seekDelay);
    if (osdDelay) brls::cancelDelay(osdDelay);
    if (firstFrameWatchdog) brls::cancelDelay(firstFrameWatchdog);
    MPVCore::instance().getEvent()->unsubscribe(mpvSubscription);
    brls::Application::getPlatform()->disableScreenDimming(false);
}

brls::View* PlayerActivity::createContentView() {
    root = new brls::Box(brls::Axis::COLUMN);
    root->setBackgroundColor(nvgRGB(0, 0, 0));
    root->setWidthPercentage(100);
    root->setHeightPercentage(100);

    auto* surface = new VideoSurface();
    surface->setPositionType(brls::PositionType::ABSOLUTE);
    surface->setPositionTop(0);
    surface->setPositionLeft(0);
    surface->setWidthPercentage(100);
    surface->setHeightPercentage(100);
    root->addView(surface);

    statusBox = ui::column();
    statusBox->setPositionType(brls::PositionType::ABSOLUTE);
    statusBox->setWidthPercentage(100);
    statusBox->setHeightPercentage(100);
    statusBox->setJustifyContent(brls::JustifyContent::CENTER);
    statusBox->setAlignItems(brls::AlignItems::CENTER);
    spinner = new brls::ProgressSpinner();
    statusBox->addView(spinner);
    statusLabel = ui::label("Starting playback...", 20, true);
    statusLabel->setMarginTop(14);
    statusLabel->setHorizontalAlign(brls::HorizontalAlign::CENTER);
    statusLabel->setMaxWidth(900);
    statusBox->addView(statusLabel);
    root->addView(statusBox);

    osd = ui::column(24);
    osd->setPositionType(brls::PositionType::ABSOLUTE);
    osd->setPositionBottom(0);
    osd->setPositionLeft(0);
    osd->setWidthPercentage(100);
    osd->setBackgroundColor(nvgRGBA(0, 0, 0, 170));
    osd->addView(ui::label(title, 22));
    bar = new ProgressBar();
    bar->setMarginTop(12);
    osd->addView(bar);
    auto* line = ui::row();
    line->setMarginTop(8);
    timeLabel = ui::label("0:00 / 0:00", 16);
    line->addView(timeLabel);
    infoLabel = ui::dimLabel("", 14);
    infoLabel->setMarginLeft(24);
    line->addView(infoLabel);
    osd->addView(line);
    osd->addView(ui::dimLabel(
        " pause    back   left/right 10 s   L/R 1 min    audio, subtitles, quality", 13));
    root->addView(osd);

    root->setFocusable(true);
    root->setHideHighlight(true);
    root->registerAction("Back", brls::BUTTON_B, [this](brls::View*) {
        exitPlayer();
        return true;
    }, true);
    root->registerAction("Pause", brls::BUTTON_A, [this](brls::View*) {
        if (state->session && !replanning) MPVCore::instance().togglePause();
        showOsd(true);
        return true;
    }, true);
    root->registerAction("-10s", brls::BUTTON_LEFT, [this](brls::View*) {
        requestSeek(-10);
        return true;
    }, true, true);
    root->registerAction("+10s", brls::BUTTON_RIGHT, [this](brls::View*) {
        requestSeek(10);
        return true;
    }, true, true);
    root->registerAction("-1m", brls::BUTTON_LB, [this](brls::View*) {
        requestSeek(-60);
        return true;
    }, true, true);
    root->registerAction("+1m", brls::BUTTON_RB, [this](brls::View*) {
        requestSeek(60);
        return true;
    }, true, true);
    root->registerAction("Options", brls::BUTTON_Y, [this](brls::View*) {
        openMenu();
        return true;
    }, true);
    root->registerAction("OSD", brls::BUTTON_X, [this](brls::View*) {
        showOsd(!osdVisible);
        return true;
    }, true);
    // Touch is secondary: a tap shows or hides the controls.
    root->addGestureRecognizer(new brls::TapGestureRecognizer(root, [this] { showOsd(!osdVisible); }));
    return root;
}

void PlayerActivity::onContentAvailable() {
    brls::Application::giveFocus(root);
    brls::Application::getPlatform()->disableScreenDimming(true, "Playing video", "Silvita");
    mpvSubscription = MPVCore::instance().getEvent()->subscribe([this](MpvEvent e) { onMpvEvent(e); });
    progressTimer.setCallback([this] { sendProgress(); });
    progressTimer.start(10000);
    startAttempt(fromStart ? std::optional<double>(0.0) : std::nullopt);
}

void PlayerActivity::setStatus(const std::string& text, bool spin) {
    statusLabel->setText(text);
    spinner->setVisibility(spin ? brls::Visibility::VISIBLE : brls::Visibility::GONE);
    statusBox->setVisibility(text.empty() && !spin ? brls::Visibility::GONE : brls::Visibility::VISIBLE);
}

double PlayerActivity::sourcePosition() const {
    return MPVCore::instance().position() + state->plan.timelineOffsetSeconds;
}

double PlayerActivity::sourceDuration() const {
    // Never use the demuxer's duration on an HLS copy: it grows while playing
    // (playback-protocol-v3.md "source.duration_seconds").
    if (state->plan.durationSeconds > 0) return state->plan.durationSeconds;
    if (state->plan.canSeekAnywhere) return MPVCore::instance().duration() + state->plan.timelineOffsetSeconds;
    return 0;
}

void PlayerActivity::startAttempt(std::optional<double> startPosition) {
    setStatus("Starting playback...", true);
    replanning = true;
    auto st = state;
    std::string id = contentId, file = fileId;
    auto device = App::get().device();
    auto alive = this->alive;
    App::get().playbackPool().submit([this, alive, st, id, file, device, startPosition] {
        try {
            if (st->watch.contentId.empty()) st->watch = App::get().client().watch(id);
            std::string chosen = file.empty() ? st->watch.defaultFileId : file;
            if (chosen.empty()) throw silo::SiloError(silo::ErrorKind::NotFound, "This item has no playable file.");
            if (st->session && st->session->active()) st->session->stop(0, true);
            st->session = std::make_unique<silo::PlaybackSession>(App::get().client(), device);
            silo::Decision d = st->session->start(chosen, startPosition);
            brls::sync([this, alive, d] {
                if (*alive) showDecision(d, 0);
            });
        } catch (const silo::SiloError& e) {
            silo::SiloError err = e;
            brls::sync([this, alive, err] {
                if (!*alive) return;
                replanning = false;
                if (err.kind == silo::ErrorKind::SessionExpired) {
                    App::get().showLogin(silo::describe(err.kind));
                    return;
                }
                setStatus(errorText(err) + "\n\nPress  to go back.", false);
            });
        } catch (const std::exception& e) {
            // The pool swallows exceptions; without this the screen waits forever.
            std::string msg = e.what();
            brls::sync([this, alive, msg] {
                if (!*alive) return;
                replanning = false;
                setStatus("Playback could not start: " + msg + "\n\nPress  to go back.", false);
            });
        }
    });
}

void PlayerActivity::showDecision(const silo::Decision& d, double) {
    replanning = false;
    if (!d.playable) {
        brls::Logger::warning("terminal decision: {} {}", d.terminalReason, d.terminalMessage);
        std::string text = "This video cannot be played on this device.";
        if (!d.terminalMessage.empty()) text += "\n" + d.terminalMessage;
        if (!d.terminalReason.empty()) text += "\n(" + d.terminalReason + ")";
        setStatus(text + "\n\nPress  to go back.", false);
        return;
    }
    loadPlan(d.plan, d.plan.playerStartSeconds);
}

void PlayerActivity::loadPlan(const silo::Plan& plan, double playerStart) {
    state->plan = plan;
    firstFrameReported = false;
    setStatus("Loading...", true);
    std::string route = plan.delivery == "original_http" ? "Direct play" : plan.delivery == "server_remux_hls" ? "Remux" : plan.delivery == "server_transcode_hls" ? "Transcode" : plan.delivery;
    if (!plan.activeQuality.empty()) route += "  " + plan.activeQuality;
    infoLabel->setText(route);
    std::string opts;
    if (playerStart > 0.5) opts = "start=" + std::to_string(playerStart);
    brls::Logger::info("plan {} delivery={} container={} quality={} start={:.1f} offset={:.1f} seekable={}",
        plan.planId, plan.delivery, plan.streamContainer, plan.activeQuality, playerStart,
        plan.timelineOffsetSeconds, plan.canSeekAnywhere);
    MPVCore::instance().load(plan.streamUrl, opts);
    showOsd(true);

    // A decoder that rejects the stream can leave mpv retrying without ending
    // the file. No first frame in 45 s counts as a failed route (the protocol
    // keeps the session for 90 s after a plan, playback-protocol-v3.md 2.5).
    if (firstFrameWatchdog) brls::cancelDelay(firstFrameWatchdog);
    auto alive = this->alive;
    // After 12 s, say what mpv last reported, so a stall can be described.
    brls::delay(12000, [this, alive, planId = plan.planId] {
        if (!*alive || firstFrameReported || replanning || exiting || state->plan.planId != planId) return;
        std::string err = MPVCore::instance().lastError();
        setStatus("Still loading..." + (err.empty() ? std::string() : "\n" + err), true);
    });
    firstFrameWatchdog = brls::delay(45000, [this, alive] {
        if (!*alive) return;
        firstFrameWatchdog = 0;
        if (!firstFrameReported && !replanning && !exiting) replanAfterFailure("first_frame_timeout");
    });
}

void PlayerActivity::onMpvEvent(MpvEvent e) {
    switch (e) {
    case MpvEvent::FileLoaded:
        if (!state->plan.subtitleArtifactUrl.empty()) MPVCore::instance().addSubtitle(state->plan.subtitleArtifactUrl);
        break;
    case MpvEvent::PlaybackRestart:
        setStatus("", false);
        if (!firstFrameReported) {
            firstFrameReported = true;
            if (firstFrameWatchdog) brls::cancelDelay(firstFrameWatchdog);
            firstFrameWatchdog = 0;
            auto st = state;
            App::get().playbackPool().submit([st] {
                if (st->session) st->session->event("first_frame");
            });
        }
        updateOsd();
        break;
    case MpvEvent::LoadingStart:
        if (!replanning && !MPVCore::instance().isStopped()) setStatus("", true);
        break;
    case MpvEvent::LoadingEnd:
        if (!replanning) setStatus("", false);
        break;
    case MpvEvent::Progress: updateOsd(); break;
    case MpvEvent::Paused:
        showOsd(true);
        sendProgress();
        break;
    case MpvEvent::Resumed:
        showOsd(true);
        sendProgress();
        break;
    case MpvEvent::FileError: replanAfterFailure(); break;
    case MpvEvent::EndOfFile: exitPlayer(true); break;
    default: break;
    }
}

void PlayerActivity::updateOsd() {
    double pos = sourcePosition(), dur = sourceDuration();
    timeLabel->setText(ui::formatTime(pos) + " / " + (dur > 0 ? ui::formatTime(dur) : std::string("--:--")));
    bar->value = dur > 0 ? (float)(pos / dur) : 0;
}

void PlayerActivity::showOsd(bool show) {
    osdVisible = show;
    osd->setVisibility(show ? brls::Visibility::VISIBLE : brls::Visibility::INVISIBLE);
    if (osdDelay) brls::cancelDelay(osdDelay);
    osdDelay = 0;
    if (show && !MPVCore::instance().isPaused()) {
        auto alive = this->alive;
        osdDelay = brls::delay(4000, [this, alive] {
            if (!*alive) return;
            osdDelay = 0;
            if (!MPVCore::instance().isPaused()) showOsd(false);
        });
    }
}

void PlayerActivity::sendProgress() {
    if (!state->session || replanning || exiting || MPVCore::instance().isStopped()) return;
    double pos = MPVCore::instance().position();
    bool paused = MPVCore::instance().isPaused();
    auto st = state;
    auto alive = this->alive;
    App::get().playbackPool().submit([this, st, alive, pos, paused] {
        if (!st->session) return;
        silo::PlaybackSession::ProgressResult r;
        try {
            r = st->session->progress(pos, paused);
        } catch (const std::exception&) {
            return;  // a missed heartbeat is retried by the next tick
        }
        if (r == silo::PlaybackSession::ProgressResult::Ok || r == silo::PlaybackSession::ProgressResult::Error) return;
        double source = st->session->sourcePosition(pos);
        brls::sync([this, alive, r, source] {
            if (!*alive || exiting) return;
            if (r == silo::PlaybackSession::ProgressResult::SessionEnded) {
                MPVCore::instance().stop();
                setStatus("Playback was stopped by the server.\n\nPress  to go back.", false);
            } else {
                // The session expired (server restart, network gap): start a new attempt here.
                startAttempt(source);
            }
        });
    });
}

void PlayerActivity::requestSeek(double delta) {
    if (!state->session || replanning) return;
    double base = pendingSeekTarget >= 0 ? pendingSeekTarget : sourcePosition();
    double dur = sourceDuration();
    pendingSeekTarget = std::max(0.0, base + delta);
    if (dur > 0) pendingSeekTarget = std::min(pendingSeekTarget, std::max(0.0, dur - 5));
    timeLabel->setText("Seek to " + ui::formatTime(pendingSeekTarget) + (dur > 0 ? " / " + ui::formatTime(dur) : ""));
    bar->value = dur > 0 ? (float)(pendingSeekTarget / dur) : 0;
    showOsd(true);
    if (seekDelay) brls::cancelDelay(seekDelay);
    auto alive = this->alive;
    seekDelay = brls::delay(600, [this, alive] {
        if (!*alive) return;
        seekDelay = 0;
        applySeek();
    });
}

void PlayerActivity::applySeek() {
    double target = pendingSeekTarget;
    pendingSeekTarget = -1;
    if (target < 0) return;
    const silo::Plan& p = state->plan;
    double playerTarget = target - p.timelineOffsetSeconds;
    bool local = p.canSeekAnywhere && playerTarget >= 0;
    if (local) {
        MPVCore::instance().seekAbsolute(playerTarget);
        return;
    }
    // Server-anchored timeline (HLS copy remux): ask for a new anchor.
    runReplan([target](silo::PlaybackSession& s, double) { return s.replanSeek(target); }, "Seeking...");
}

void PlayerActivity::replanAfterFailure(const std::string& reason) {
    if (replanning || exiting || !state->session) return;
    std::string err = MPVCore::instance().lastError();
    std::string classification = !reason.empty() ? reason
                                 : state->plan.delivery == "original_http" ? "direct_play_failed"
                                                                           : "playback_failed";
    brls::Logger::warning("route failed ({}): {}", classification, err);
    runReplan(
        [classification, err](silo::PlaybackSession& s, double pos) {
            return s.replanFailure(classification, pos, err);
        },
        "Playback failed, asking the server for another route...");
}

void PlayerActivity::runReplan(std::function<silo::Decision(silo::PlaybackSession&, double)> op,
    const std::string& message) {
    if (replanning || !state->session) return;
    replanning = true;
    setStatus(message, true);
    double pos = MPVCore::instance().position();
    if (!MPVCore::instance().isStopped()) MPVCore::instance().stop();
    auto st = state;
    auto alive = this->alive;
    App::get().playbackPool().submit([this, st, alive, op, pos] {
        try {
            silo::Decision d = op(*st->session, pos);
            brls::sync([this, alive, d] {
                if (*alive) showDecision(d, 0);
            });
        } catch (const silo::SiloError& e) {
            silo::SiloError err = e;
            double source = st->session->sourcePosition(pos);
            brls::sync([this, alive, err, source] {
                if (!*alive) return;
                replanning = false;
                if (err.kind == silo::ErrorKind::NotFound) {
                    startAttempt(source);  // session gone: new attempt at the same place
                } else if (err.kind == silo::ErrorKind::SessionExpired) {
                    App::get().showLogin(silo::describe(err.kind));
                } else {
                    setStatus(errorText(err) + "\n\nPress  to go back.", false);
                }
            });
        } catch (const std::exception& e) {
            // The pool swallows exceptions; without this the screen waits forever.
            std::string msg = e.what();
            brls::sync([this, alive, msg] {
                if (!*alive) return;
                replanning = false;
                setStatus("Playback failed: " + msg + "\n\nPress  to go back.", false);
            });
        }
    });
}

void PlayerActivity::openMenu() {
    if (!state->session || replanning) return;
    auto* dd = new brls::Dropdown("Options", {"Audio", "Subtitles", "Quality"}, [this](int i) {
        auto alive = this->alive;
        // Open the next menu after this one has closed.
        brls::delay(50, [this, alive, i] {
            if (!*alive) return;
            if (i == 0) openAudioMenu();
            if (i == 1) openSubtitleMenu();
            if (i == 2) openQualityMenu();
        });
    });
    brls::Application::pushActivity(new brls::Activity(dd));
}

void PlayerActivity::openAudioMenu() {
    const silo::Plan& p = state->plan;
    std::string effective = p.raw.value("effective_media_file_id", "");
    const silo::FileVersion* version = nullptr;
    for (const auto& v : state->watch.versions)
        if (v.fileId == effective) version = &v;
    if (!version || version->audioTracks.empty()) {
        brls::Application::notify("No other audio tracks.");
        return;
    }
    std::vector<std::string> names;
    int selected = 0;
    for (const auto& t : version->audioTracks) {
        std::string n = t.title.empty() ? (t.language.empty() ? "Track " + std::to_string(t.index + 1) : t.language) : t.title;
        if (!t.codec.empty()) n += "  " + t.codec;
        if (t.channels > 0) n += " " + std::to_string(t.channels) + "ch";
        if (t.index == p.audio.index) selected = (int)names.size();
        names.push_back(n);
    }
    std::vector<int> indexes;
    for (const auto& t : version->audioTracks) indexes.push_back(t.index);
    auto* dd = new brls::Dropdown("Audio", names, [this, indexes, effective](int i) {
        if (i < 0 || i >= (int)indexes.size()) return;
        int index = indexes[i];
        silo::Plan cur = state->plan;
        if (index == cur.audio.index) return;
        // Track ids are file:{media_file_id}:{kind}:{ordinal} (playback-protocol-v3.md section 8).
        silo::TrackRef audio{"file:" + effective + ":audio:" + std::to_string(index), index};
        runReplan([index, audio, cur](silo::PlaybackSession& s, double pos) {
            return s.replanTracks(index, audio, cur.subtitle.index, cur.subtitle.id, pos);
        }, "Switching audio...");
    }, selected);
    brls::Application::pushActivity(new brls::Activity(dd));
}

void PlayerActivity::openSubtitleMenu() {
    const silo::Plan& p = state->plan;
    std::vector<std::string> names = {"Off"};
    std::vector<silo::SubtitleOption> options = {silo::SubtitleOption{}};
    int selected = 0;
    for (const auto& s : p.subtitles) {
        std::string n = s.label.empty() ? (s.language.empty() ? "Subtitle " + std::to_string(s.combinedIndex + 1) : s.language) : s.label;
        if (s.forced) n += " (forced)";
        if (s.unplayable) n += " (unavailable)";
        if (s.trackId == p.subtitle.id && !p.subtitle.id.empty()) selected = (int)names.size();
        names.push_back(n);
        options.push_back(s);
    }
    if (options.size() == 1) {
        brls::Application::notify("This video has no subtitles.");
        return;
    }
    auto* dd = new brls::Dropdown("Subtitles", names, [this, options](int i) {
        if (i < 0 || i >= (int)options.size()) return;
        const auto& o = options[i];
        if (o.unplayable) {
            brls::Application::notify("This subtitle cannot be shown.");
            return;
        }
        silo::Plan cur = state->plan;
        if (o.trackId == cur.subtitle.id) return;
        runReplan([o, cur](silo::PlaybackSession& s, double pos) {
            return s.replanTracks(cur.audio.index, cur.audio, o.combinedIndex, o.trackId, pos);
        }, i == 0 ? "Turning subtitles off..." : "Switching subtitles...");
    }, selected);
    brls::Application::pushActivity(new brls::Activity(dd));
}

void PlayerActivity::openQualityMenu() {
    const silo::Plan& p = state->plan;
    std::vector<std::string> names = {"Auto"};
    std::vector<std::string> labels = {"auto"};
    int selected = 0;
    for (const auto& q : p.qualities) {
        names.push_back(q.displayName.empty() ? q.label : q.displayName);
        labels.push_back(q.label);
        if (q.label == p.activeQuality) selected = (int)labels.size() - 1;
    }
    if (labels.size() == 1) {
        brls::Application::notify("No other qualities for this video.");
        return;
    }
    auto* dd = new brls::Dropdown("Quality", names, [this, labels](int i) {
        if (i < 0 || i >= (int)labels.size()) return;
        std::string label = labels[i];
        runReplan([label](silo::PlaybackSession& s, double pos) { return s.replanQuality(label, pos); },
            "Changing quality...");
    }, selected);
    brls::Application::pushActivity(new brls::Activity(dd));
}

void PlayerActivity::exitPlayer(bool reachedEnd) {
    if (exiting) return;
    exiting = true;
    progressTimer.stop();
    double pos = reachedEnd ? std::max(0.0, sourceDuration() - state->plan.timelineOffsetSeconds)
                            : MPVCore::instance().position();
    bool paused = MPVCore::instance().isPaused();
    MPVCore::instance().stop();
    auto st = state;
    // The stop finishes in the background; the final sample syncs watch state.
    App::get().playbackPool().submit([st, pos, paused] {
        if (st->session) st->session->stop(pos, paused);
    });
    // popActivity with NONE deletes this activity synchronously. Called from a
    // button action or from inside mpv's event dispatch, that would free the
    // view or the subscriber list still in use, so pop on the next frame.
    auto alive = this->alive;
    brls::sync([alive] {
        if (*alive) brls::Application::popActivity(brls::TransitionAnimation::FADE);
    });
}
