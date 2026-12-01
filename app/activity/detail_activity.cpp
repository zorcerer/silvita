// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "activity/detail_activity.hpp"

#include "activity/player_activity.hpp"
#include "util/image_loader.hpp"

namespace {

std::string versionLabel(const silo::FileVersion& v) {
    std::string s = v.resolution.empty() ? "Version" : v.resolution;
    if (!v.codecVideo.empty()) s += " " + v.codecVideo;
    if (!v.codecAudio.empty()) s += " / " + v.codecAudio;
    if (!v.container.empty()) s += " (" + v.container + ")";
    return s;
}

std::string metaLine(const silo::CatalogItem& it) {
    std::string s;
    if (it.year > 0) s += std::to_string(it.year);
    if (it.runtimeMinutes > 0) s += (s.empty() ? "" : "  ") + std::to_string(it.runtimeMinutes) + " min";
    if (it.played) s += (s.empty() ? "" : "  ") + std::string("Watched");
    return s;
}

}  // namespace

DetailActivity::DetailActivity(std::string contentId, std::string title)
    : contentId(std::move(contentId)), title(std::move(title)) {}

DetailActivity::~DetailActivity() { *alive = false; }

brls::View* DetailActivity::createContentView() {
    frame = new ui::Frame();
    frame->setTitle(title);
    frame->setContentView(ui::loadingBox("Loading..."));
    return frame;
}

void DetailActivity::onContentAvailable() { load(); }

void DetailActivity::load() {
    std::string id = contentId;
    runAsync<silo::ItemDetail>(
        alive, [id] { return App::get().client().item(id, App::kPosterWidth, App::kBackdropWidth); },
        [this](silo::ItemDetail d) { show(d); },
        [this](const silo::SiloError& e) {
            if (e.kind == silo::ErrorKind::SessionExpired) return false;
            auto* box = ui::column(40);
            box->addView(ui::label(errorText(e), 20, true));
            box->addView(ui::button("Try again", [this] {
                frame->setContentView(ui::loadingBox("Loading..."));
                load();
            }, true));
            frame->setContentView(box);
            return true;
        });
}

void DetailActivity::show(const silo::ItemDetail& d) {
    detail = d;
    auto* scroll = new brls::ScrollingFrame();
    scroll->setGrow(1);
    auto* page = ui::column(24);

    auto* header = ui::row();
    auto* poster = new brls::Image();
    poster->setSize(brls::Size(180, 270));
    poster->setScalingType(brls::ImageScalingType::FILL);
    poster->setCornerRadius(4);
    poster->setBackgroundColor(nvgRGB(60, 60, 60));
    header->addView(poster);
    ImageLoader::load(poster, d.item.posterUrl.empty() ? "" : App::get().client().resolve(d.item.posterUrl));

    auto* info = ui::column();
    info->setMarginLeft(24);
    info->setGrow(1);
    info->setShrink(1);
    info->addView(ui::label(d.item.title, 28, true));
    std::string meta = metaLine(d.item);
    if (!d.genres.empty()) {
        std::string g;
        for (size_t i = 0; i < d.genres.size() && i < 3; ++i) g += (i ? ", " : "") + d.genres[i];
        meta += (meta.empty() ? "" : "  ") + g;
    }
    info->addView(ui::dimLabel(meta, 16));
    auto* overview = ui::label(d.item.overview, 16, true);
    overview->setMarginTop(12);
    info->addView(overview);

    actions = ui::column();
    actions->setMarginTop(14);
    actions->setWidth(360);
    info->addView(actions);
    header->addView(info);
    page->addView(header);

    if (d.item.type == "series") {
        page->addView([] {
            auto* l = ui::label("Seasons", 22);
            l->setMarginTop(24);
            return l;
        }());
        seasonRow = ui::row();
        seasonRow->setMarginTop(6);
        page->addView(seasonRow);
        episodeList = ui::column();
        episodeList->setMarginTop(16);
        page->addView(episodeList);
        loadSeasons();
    } else {
        std::string itemId = d.item.contentId, itemTitle = d.item.title;
        if (!d.versions.empty()) selectedFileId = d.versions.front().fileId;
        if (d.item.positionSeconds > 5 && !d.item.played) {
            actions->addView(ui::button("Resume from " + ui::formatTime(d.item.positionSeconds),
                [this, itemId, itemTitle] { play(itemId, itemTitle, false); }, true));
            actions->addView(ui::button("Play from start", [this, itemId, itemTitle] { play(itemId, itemTitle, true); }));
        } else {
            actions->addView(ui::button("Play", [this, itemId, itemTitle] { play(itemId, itemTitle, true); }, true));
        }
        if (d.versions.size() > 1) {
            auto* versionButton = ui::button("Version: " + versionLabel(d.versions.front()), [] {});
            versionButton->registerClickAction([this, versionButton](brls::View*) {
                std::vector<std::string> names;
                int selected = 0;
                for (size_t i = 0; i < detail.versions.size(); ++i) {
                    names.push_back(versionLabel(detail.versions[i]));
                    if (detail.versions[i].fileId == selectedFileId) selected = (int)i;
                }
                auto* dd = new brls::Dropdown("Version", names, [this, versionButton](int i) {
                    if (i < 0 || i >= (int)detail.versions.size()) return;
                    selectedFileId = detail.versions[i].fileId;
                    versionButton->setText("Version: " + versionLabel(detail.versions[i]));
                }, selected);
                brls::Application::pushActivity(new brls::Activity(dd));
                return true;
            });
            actions->addView(versionButton);
        } else if (!d.versions.empty()) {
            auto* v = ui::dimLabel(versionLabel(d.versions.front()), 14);
            v->setMarginTop(14);
            actions->addView(v);
        }
    }

    scroll->setContentView(page);
    frame->setContentView(scroll);
    if (actions->getChildren().size() > 0) brls::Application::giveFocus(actions->getChildren()[0]);
}

void DetailActivity::loadSeasons() {
    std::string id = contentId;
    runAsync<std::vector<silo::Season>>(
        alive, [id] { return App::get().client().seasons(id, App::kPosterWidth); },
        [this](std::vector<silo::Season> list) {
            seasons = list;
            seasonRow->clearViews();
            if (list.empty()) {
                seasonRow->addView(ui::dimLabel("No seasons in this library.", 16));
                return;
            }
            for (const auto& s : list) {
                std::string name = s.title.empty() ? "Season " + std::to_string(s.number) : s.title;
                auto* b = ui::button(name, [this, n = s.number] { loadEpisodes(n); });
                b->setMarginRight(10);
                seasonRow->addView(b);
            }
            // Start with the first regular season (specials are season 0).
            int first = list.front().number;
            for (const auto& s : list)
                if (s.number > 0) {
                    first = s.number;
                    break;
                }
            loadEpisodes(first);
            brls::Application::giveFocus(seasonRow);
        });
}

void DetailActivity::loadEpisodes(int seasonNumber) {
    episodeList->clearViews();
    episodeList->addView(ui::dimLabel("Loading episodes...", 16));
    std::string id = contentId;
    runAsync<silo::Page>(
        alive, [id, seasonNumber] { return App::get().client().episodes(id, seasonNumber, App::kPosterWidth); },
        [this](silo::Page page) {
            episodeList->clearViews();
            if (page.items.empty()) episodeList->addView(ui::dimLabel("No episodes.", 16));
            for (const auto& ep : page.items) {
                std::string label = (ep.episodeNumber >= 0 ? std::to_string(ep.episodeNumber) + ". " : "") + ep.title;
                if (ep.played)
                    label += "   (watched)";
                else if (ep.positionSeconds > 5)
                    label += "   (" + ui::formatTime(ep.positionSeconds) + ")";
                std::string epId = ep.contentId, epTitle = ep.title;
                auto* row = ui::button(label, [this, epId, epTitle] { play(epId, epTitle, false); });
                row->setStyle(&brls::BUTTONSTYLE_BORDERLESS);
                row->registerAction("From start", brls::BUTTON_X, [this, epId, epTitle](brls::View*) {
                    play(epId, epTitle, true);
                    return true;
                });
                episodeList->addView(row);
            }
        });
}

void DetailActivity::play(const std::string& id, const std::string& name, bool fromStart) {
    // Movies honor the version picker; episodes use the server's default file.
    std::string file = (id == contentId) ? selectedFileId : "";
    brls::Application::pushActivity(new PlayerActivity(id, name, file, fromStart), brls::TransitionAnimation::NONE);
}
