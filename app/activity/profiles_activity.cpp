// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "activity/profiles_activity.hpp"

#include "view/ui.hpp"

ProfilesActivity::ProfilesActivity() = default;

ProfilesActivity::~ProfilesActivity() { *alive = false; }

brls::View* ProfilesActivity::createContentView() {
    root = ui::column(40);
    root->setBackgroundColor(ui::color("brls/background"));
    root->setAlignItems(brls::AlignItems::CENTER);
    root->setJustifyContent(brls::JustifyContent::CENTER);

    root->addView(ui::label("Who's watching?", 30));
    list = ui::row();
    list->setMarginTop(30);
    list->setJustifyContent(brls::JustifyContent::CENTER);
    root->addView(list);
    status = ui::dimLabel("Loading profiles...", 16, true);
    status->setMarginTop(24);
    root->addView(status);

    root->registerAction("Sign out", brls::BUTTON_Y, [](brls::View*) {
        App::get().apiPool().submit([] {
            App::get().client().logout();
            brls::sync([] { App::get().showLogin(); });
        });
        return true;
    });
    return root;
}

void ProfilesActivity::onContentAvailable() { load(); }

void ProfilesActivity::load() {
    runAsync<std::vector<silo::Profile>>(
        alive, [] { return App::get().client().profiles(); },
        [this](std::vector<silo::Profile> profiles) {
            if (profiles.empty()) {
                // An account without household profiles uses account scope.
                App::get().session().setProfile("", "", "");
                App::get().showHome();
                return;
            }
            if (profiles.size() == 1 && !profiles[0].hasPin) {
                select(profiles[0], "");
                return;
            }
            status->setText("Press  to sign out");
            list->clearViews();
            for (const auto& p : profiles) {
                std::string text = p.name + (p.hasPin ? "  (PIN)" : "");
                auto* b = ui::button(text, [this, p] { choose(p); }, p.isPrimary);
                b->setMargins(8, 10, 8, 10);
                b->setWidth(200);
                list->addView(b);
            }
            brls::Application::giveFocus(list);
        },
        [this](const silo::SiloError& e) {
            if (e.kind == silo::ErrorKind::SessionExpired) return false;
            status->setText(errorText(e) + "\nPress  to sign out.");
            return true;
        });
}

void ProfilesActivity::choose(const silo::Profile& p) {
    if (p.hasPin) {
        askPin(p);
        return;
    }
    select(p, "");
}

void ProfilesActivity::askPin(const silo::Profile& p) {
    auto alive = this->alive;
    brls::Application::getImeManager()->openForPassword(
        [this, alive, p](std::string pin) {
            if (!*alive || pin.empty()) return;
            status->setText("Checking PIN...");
            runAsync<std::string>(
                alive, [p, pin] { return App::get().client().verifyPin(p.id, pin); },
                [this, p](std::string token) { select(p, token); },
                [this](const silo::SiloError& e) {
                    if (e.kind == silo::ErrorKind::SessionExpired) return false;
                    if (e.kind == silo::ErrorKind::RateLimited)
                        status->setText("Too many incorrect PINs. Try again in " +
                                        std::to_string(std::max(1, e.retryAfterSeconds / 60)) + " minutes.");
                    else
                        status->setText(e.kind == silo::ErrorKind::ProfileLocked ? "Incorrect PIN." : errorText(e));
                    return true;
                });
        },
        "PIN for " + p.name, "", 16, "");
}

void ProfilesActivity::select(const silo::Profile& p, const std::string& token) {
    App::get().session().setProfile(p.id, p.name, token);
    App::get().showHome();
}
