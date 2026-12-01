// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "activity/login_activity.hpp"

#include "view/ui.hpp"

LoginActivity::LoginActivity(const std::string& message) : message(message) {}

LoginActivity::~LoginActivity() { *alive = false; }

brls::View* LoginActivity::createContentView() {
    auto creds = App::get().session().get();

    auto* root = ui::row();
    root->setBackgroundColor(ui::color("brls/background"));
    root->setJustifyContent(brls::JustifyContent::CENTER);
    root->setAlignItems(brls::AlignItems::CENTER);

    auto* form = ui::column();
    form->setWidth(560);

    auto* title = ui::label("Silvita", 36);
    form->addView(title);
    auto* subtitle = ui::dimLabel("A client for Silo", 18);
    subtitle->setMarginBottom(20);
    form->addView(subtitle);

    server = new brls::InputCell();
    server->init("Server", creds.serverUrl, [](std::string) {}, "https://silo.example.com", "Server address", 256);
    server->setType(brls::InputCellType::URL);
    form->addView(server);

    username = new brls::InputCell();
    username->init("Username", creds.username, [](std::string) {}, "", "Username", 128);
    form->addView(username);

    password = new brls::InputCell();
    password->init("Password", "", [](std::string) {}, "", "Password", 256);
    password->setType(brls::InputCellType::PASSWORD);
    form->addView(password);

    signInButton = ui::button("Sign in", [this] { signIn(); }, true);
    signInButton->setMarginTop(20);
    form->addView(signInButton);

    status = ui::dimLabel(message, 16, true);
    status->setMarginTop(14);
    form->addView(status);

    root->addView(form);
    return root;
}

void LoginActivity::setBusy(bool b) {
    busy = b;
    signInButton->setState(b ? brls::ButtonState::DISABLED : brls::ButtonState::ENABLED);
    signInButton->setText(b ? "Signing in..." : "Sign in");
}

void LoginActivity::signIn() {
    if (busy) return;
    std::string url = silo::Client::normalizeServerUrl(server->getValue());
    std::string user = username->getValue();
    std::string pass = password->getValue();
    if (server->getValue().empty() || user.empty()) {
        status->setText("Enter the server address and your username.");
        return;
    }
    setBusy(true);
    status->setText("Connecting to " + url + " ...");
    runAsync<silo::Account>(
        alive, [url, user, pass] { return App::get().client().login(url, user, pass); },
        [this](silo::Account) {
            setBusy(false);
            App::get().showProfiles();
        },
        [this](const silo::SiloError& e) {
            setBusy(false);
            status->setText(errorText(e));
            return true;
        });
}
