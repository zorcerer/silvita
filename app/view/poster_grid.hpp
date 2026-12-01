// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include <functional>
#include <vector>

#include "app.hpp"
#include "view/recycling_grid.hpp"

/// Poster with title, subtitle and a progress bar.
class PosterCell : public RecyclingGridItem {
public:
    PosterCell();
    ~PosterCell() override;
    void set(const silo::CatalogItem& item);
    void prepareForReuse() override;
    void cacheForReuse() override;
    void draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
        brls::FrameContext* ctx) override;
    static RecyclingGridItem* create();

private:
    brls::Image* poster;
    brls::Label* title;
    brls::Label* subtitle;
    float progress = 0;  // 0..1
    bool played = false;
};

/// A library's items in a paged poster grid (GET /api/v2/catalog).
class LibraryGrid : public brls::Box {
public:
    explicit LibraryGrid(const silo::Library& library);
    ~LibraryGrid() override;

private:
    class Source;
    void loadNext();

    Alive alive = makeAlive();
    silo::Library library;
    RecyclingGrid* grid;
    std::string cursor;
    bool loading = false;
    bool done = false;
};
