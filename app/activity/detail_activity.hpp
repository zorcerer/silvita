// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include "app.hpp"
#include "view/ui.hpp"

/// Item page. Movies and episodes get Play/Resume; series get seasons and
/// episodes.
class DetailActivity : public brls::Activity {
public:
    DetailActivity(std::string contentId, std::string title);
    ~DetailActivity() override;
    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    void load();
    void show(const silo::ItemDetail& d);
    void loadSeasons();
    void loadEpisodes(int seasonNumber);
    void play(const std::string& contentId, const std::string& title, bool fromStart);

    Alive alive = makeAlive();
    std::string contentId;
    std::string title;
    silo::ItemDetail detail;
    std::string selectedFileId;
    ui::Frame* frame = nullptr;
    brls::Box* actions = nullptr;
    brls::Box* seasonRow = nullptr;
    brls::Box* episodeList = nullptr;
    std::vector<silo::Season> seasons;
};
