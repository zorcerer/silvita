// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include <functional>
#include <string>

namespace ui {

/// AppletFrame (header + button hint bar) whose content can be swapped.
/// AppletFrame whose single content view can be swapped.
/// - The Back action dismisses contentViewStack.back(); an empty stack is
///   undefined behavior (it crashed on the Vita), so the stack always holds
///   exactly the current view.
/// - The replaced view is detached but not freed by AppletFrame; free it here
///   (deferred, so a callback of that view may still be running).
/// - setContentView takes the header title from the new view, which is empty
///   for ours, so the title is applied again.
class Frame : public brls::AppletFrame {
public:
    void setTitle(const std::string& t) {
        title = t;
        brls::AppletFrame::setTitle(t);
    }
    void setContentView(brls::View* view) {
        brls::View* old = contentView;
        brls::AppletFrame::setContentView(view);
        contentViewStack.clear();
        if (view) contentViewStack.push_back(view);
        if (old && old != view) old->freeView();
        brls::AppletFrame::setTitle(title);
    }

private:
    std::string title;
};

inline NVGcolor color(const std::string& key) { return brls::Application::getTheme()[key]; }

inline brls::Label* label(const std::string& text, float size = 20, bool wrap = false) {
    auto* l = new brls::Label();
    l->setText(text);
    l->setFontSize(size);
    l->setIsWrapping(wrap);
    if (!wrap) l->setSingleLine(true);
    return l;
}

inline brls::Label* dimLabel(const std::string& text, float size = 16, bool wrap = false) {
    auto* l = label(text, size, wrap);
    l->setTextColor(nvgRGB(170, 170, 170));  // theme text_disabled is too dim on dark
    return l;
}

inline brls::Button* button(const std::string& text, std::function<void()> onClick, bool primary = false) {
    auto* b = new brls::Button();
    b->setText(text);
    b->setStyle(primary ? &brls::BUTTONSTYLE_PRIMARY : &brls::BUTTONSTYLE_BORDERED);
    b->setFontSize(18);
    b->setMarginTop(8);
#ifdef SILVITA_VITA3K
    b->setShadowVisibility(false);  // see CMakeLists.txt SILVITA_VITA3K
#endif
    b->registerClickAction([onClick](brls::View*) {
        onClick();
        return true;
    });
    b->addGestureRecognizer(new brls::TapGestureRecognizer(b));
    return b;
}

inline brls::Box* column(float padding = 0) {
    auto* b = new brls::Box(brls::Axis::COLUMN);
    if (padding > 0) b->setPadding(padding);
    return b;
}

inline brls::Box* row(float padding = 0) {
    auto* b = new brls::Box(brls::Axis::ROW);
    if (padding > 0) b->setPadding(padding);
    return b;
}

/// "1:02:03" or "2:03".
inline std::string formatTime(double seconds) {
    if (seconds < 0 || seconds != seconds) seconds = 0;
    long s = (long)seconds;
    char buf[32];
    if (s >= 3600)
        snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", s / 3600, (s / 60) % 60, s % 60);
    else
        snprintf(buf, sizeof(buf), "%ld:%02ld", s / 60, s % 60);
    return buf;
}

/// Full-screen centered spinner plus message, used while a screen loads.
inline brls::Box* loadingBox(const std::string& message) {
    auto* b = column();
    b->setGrow(1);
    b->setJustifyContent(brls::JustifyContent::CENTER);
    b->setAlignItems(brls::AlignItems::CENTER);
    b->addView(new brls::ProgressSpinner());
    auto* l = dimLabel(message, 18);
    l->setMarginTop(16);
    b->addView(l);
    return b;
}

}  // namespace ui
