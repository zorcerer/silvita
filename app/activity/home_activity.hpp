// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include "app.hpp"
#include "view/ui.hpp"

/// Sidebar with one tab per video library and a settings tab.
class HomeActivity : public brls::Activity {
public:
    HomeActivity();
    ~HomeActivity() override;
    brls::View* createContentView() override;
    void onContentAvailable() override;

private:
    void load();
    brls::View* settingsTab();

    Alive alive = makeAlive();
    ui::Frame* frame = nullptr;
    brls::TabFrame* tabs = nullptr;
};
