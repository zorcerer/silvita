// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include "app.hpp"

/// "Who's watching?" One profile is picked silently; PIN profiles ask for the
/// PIN through the system keyboard.
class ProfilesActivity : public brls::Activity {
public:
    ProfilesActivity();
    ~ProfilesActivity() override;
    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    void load();
    void choose(const silo::Profile& p);
    void askPin(const silo::Profile& p);
    void select(const silo::Profile& p, const std::string& token);

    Alive alive = makeAlive();
    brls::Box* root = nullptr;
    brls::Box* list = nullptr;
    brls::Label* status = nullptr;
};
