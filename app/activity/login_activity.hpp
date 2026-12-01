// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include "app.hpp"

/// Server address + username + password. The password is only held in memory
/// for the sign-in request.
class LoginActivity : public brls::Activity {
public:
    explicit LoginActivity(const std::string& message = "");
    ~LoginActivity() override;
    brls::View* createContentView() override;

private:
    void signIn();
    void setBusy(bool busy);

    Alive alive = makeAlive();
    std::string message;
    brls::InputCell* server = nullptr;
    brls::InputCell* username = nullptr;
    brls::InputCell* password = nullptr;
    brls::Button* signInButton = nullptr;
    brls::Label* status = nullptr;
    bool busy = false;
};
