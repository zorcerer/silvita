// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include <memory>

#include "app.hpp"
#include "view/mpv_core.hpp"

/// Full-screen player driven by a playback protocol v3 session.
class PlayerActivity : public brls::Activity {
public:
    /// `fileId` empty = the server's default version. `fromStart` false lets
    /// the server resume from the profile's saved position.
    PlayerActivity(std::string contentId, std::string title, std::string fileId, bool fromStart);
    ~PlayerActivity() override;
    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    struct State;

    void startAttempt(std::optional<double> startPosition);
    void loadPlan(const silo::Plan& plan, double playerStart);
    void showDecision(const silo::Decision& d, double resumeSource);
    void onMpvEvent(MpvEvent e);
    void sendProgress();
    void requestSeek(double deltaSeconds);
    void applySeek();
    void replanAfterFailure(const std::string& classification = "");
    void openMenu();
    void openAudioMenu();
    void openSubtitleMenu();
    void openQualityMenu();
    void runReplan(std::function<silo::Decision(silo::PlaybackSession&, double)> op, const std::string& message);
    void exitPlayer(bool reachedEnd = false);
    void setStatus(const std::string& text, bool spinner);
    void showOsd(bool show);
    void updateOsd();
    double sourcePosition() const;
    double sourceDuration() const;

    Alive alive = makeAlive();
    std::shared_ptr<State> state;
    std::string contentId, title, fileId;
    bool fromStart;

    brls::Box* root = nullptr;
    brls::Box* osd = nullptr;
    brls::Label* timeLabel = nullptr;
    brls::Label* infoLabel = nullptr;
    brls::Box* statusBox = nullptr;
    brls::Label* statusLabel = nullptr;
    brls::ProgressSpinner* spinner = nullptr;
    class ProgressBar* bar = nullptr;

    brls::Event<MpvEvent>::Subscription mpvSubscription;
    brls::RepeatingTimer progressTimer;
    size_t seekDelay = 0;
    size_t osdDelay = 0;
    size_t firstFrameWatchdog = 0;
    double pendingSeekTarget = -1;  // source seconds
    bool replanning = false;
    bool exiting = false;
    bool firstFrameReported = false;
    bool osdVisible = true;
};
