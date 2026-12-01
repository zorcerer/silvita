// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "activity/home_activity.hpp"

#include "view/poster_grid.hpp"
#include "view/ui.hpp"

namespace {
bool isVideoLibrary(const std::string& type) {
    // Library kinds: movies, series, mixed, audiobooks, ebooks, podcasts, manga
    // (OpenAPI Library.type). Unknown kinds are shown rather than hidden.
    return type != "audiobooks" && type != "ebooks" && type != "podcasts" && type != "manga" && type != "music";
}
}  // namespace

HomeActivity::HomeActivity() = default;

HomeActivity::~HomeActivity() { *alive = false; }

brls::View* HomeActivity::createContentView() {
    frame = new ui::Frame();
    auto creds = App::get().session().get();
    frame->setTitle(creds.profileName.empty() ? "Silvita" : "Silvita  " + creds.profileName);
    frame->setContentView(ui::loadingBox("Loading libraries..."));
    return frame;
}

void HomeActivity::onContentAvailable() { load(); }

void HomeActivity::load() {
    runAsync<std::vector<silo::Library>>(
        alive, [] { return App::get().client().libraries(); },
        [this](std::vector<silo::Library> libs) {
            tabs = new brls::TabFrame();
            int count = 0;
            for (const auto& lib : libs) {
                if (!isVideoLibrary(lib.type)) continue;
                tabs->addTab(lib.name, [lib] { return new LibraryGrid(lib); });
                ++count;
            }
            if (count > 0) tabs->addSeparator();
            tabs->addTab("Settings", [this] { return settingsTab(); });
            frame->setContentView(tabs);
            tabs->focusTab(0);
        },
        [this](const silo::SiloError& e) {
            if (e.kind == silo::ErrorKind::SessionExpired) return false;
            auto* box = ui::loadingBox("");
            box->clearViews();
            box->addView(ui::label(errorText(e), 20, true));
            box->addView(ui::button("Try again", [this] {
                frame->setContentView(ui::loadingBox("Loading libraries..."));
                load();
            }, true));
            frame->setContentView(box);
            return true;
        });
}

brls::View* HomeActivity::settingsTab() {
    auto creds = App::get().session().get();
    auto* box = ui::column(30);
    box->setGrow(1);
    box->addView(ui::label("Server", 22));
    box->addView(ui::dimLabel(creds.serverUrl, 16));
    box->addView(ui::dimLabel("Signed in as " + creds.username +
                                  (creds.profileName.empty() ? "" : ", profile " + creds.profileName),
        16));
    auto* switchProfile = ui::button("Switch profile", [] { App::get().showProfiles(); });
    switchProfile->setMarginTop(24);
    switchProfile->setWidth(320);
    box->addView(switchProfile);
    auto* signOut = ui::button("Sign out", [] {
        App::get().apiPool().submit([] {
            App::get().client().logout();
            brls::sync([] { App::get().showLogin("Signed out."); });
        });
    });
    signOut->setWidth(320);
    box->addView(signOut);

    auto* about = ui::dimLabel(std::string("Silvita ") + APP_VERSION +
                                   ", a client for Silo. GPL-3.0-or-later.\n"
                                   "Not affiliated with Silo Media L.L.C.",
        14, true);
    about->setMarginTop(40);
    box->addView(about);
    return box;
}
