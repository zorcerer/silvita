// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "view/poster_grid.hpp"

#include "activity/detail_activity.hpp"
#include "util/image_loader.hpp"
#include "view/ui.hpp"

namespace {
constexpr float kPosterW = 150;
constexpr float kPosterH = 225;
constexpr int kPageSize = 60;
}  // namespace

PosterCell::PosterCell() {
    setAxis(brls::Axis::COLUMN);
    setFocusable(true);
    setCornerRadius(4);
    setHighlightCornerRadius(4);

    poster = new brls::Image();
    poster->setSize(brls::Size(kPosterW, kPosterH));
    poster->setScalingType(brls::ImageScalingType::FILL);
    poster->setCornerRadius(4);
    poster->setBackgroundColor(nvgRGB(60, 60, 60));
    addView(poster);

    title = ui::label("", 15);
    title->setWidth(kPosterW);
    title->setMarginTop(6);
    addView(title);
    subtitle = ui::dimLabel("", 13);
    subtitle->setWidth(kPosterW);
    addView(subtitle);

    addGestureRecognizer(new brls::TapGestureRecognizer(this));
}

PosterCell::~PosterCell() { ImageLoader::cancel(poster); }

RecyclingGridItem* PosterCell::create() { return new PosterCell(); }

void PosterCell::set(const silo::CatalogItem& item) {
    title->setText(item.title);
    std::string sub;
    if (item.type == "series") {
        sub = item.unplayedCount > 0 ? std::to_string(item.unplayedCount) + " unwatched" : "Series";
    } else if (item.year > 0) {
        sub = std::to_string(item.year);
    }
    if (item.played) sub = sub.empty() ? "Watched" : sub + "  Watched";
    subtitle->setText(sub);
    played = item.played;
    progress = (item.durationSeconds > 0 && item.positionSeconds > 0)
                   ? (float)std::min(1.0, item.positionSeconds / item.durationSeconds)
                   : 0;
    ImageLoader::load(poster, item.posterUrl.empty() ? "" : App::get().client().resolve(item.posterUrl));
}

void PosterCell::prepareForReuse() {}

void PosterCell::cacheForReuse() { ImageLoader::cancel(poster); }

void PosterCell::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
    brls::FrameContext* ctx) {
    Box::draw(vg, x, y, width, height, style, ctx);
    float px = poster->getX(), py = poster->getY() + kPosterH - 5;
    if (progress > 0.01f) {
        nvgBeginPath(vg);
        nvgRect(vg, px, py, kPosterW, 5);
        nvgFillColor(vg, nvgRGBA(0, 0, 0, 160));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRect(vg, px, py, kPosterW * progress, 5);
        nvgFillColor(vg, ui::color("brls/accent"));
        nvgFill(vg);
    }
}

class LibraryGrid::Source : public RecyclingGridDataSource {
public:
    explicit Source(LibraryGrid* owner) : owner(owner) {}
    size_t getItemCount() override { return items.size(); }
    RecyclingGridItem* cellForRow(RecyclingView* recycler, size_t index) override {
        auto* cell = static_cast<PosterCell*>(recycler->dequeueReusableCell("Poster"));
        cell->set(items[index]);
        return cell;
    }
    void onItemSelected(brls::Box*, size_t index) override {
        const auto& item = items[index];
        brls::Application::pushActivity(new DetailActivity(item.contentId, item.title));
    }
    void clearData() override { items.clear(); }

    std::vector<silo::CatalogItem> items;
    LibraryGrid* owner;
};

LibraryGrid::LibraryGrid(const silo::Library& library) : library(library) {
    setAxis(brls::Axis::COLUMN);
    setGrow(1);
    grid = new RecyclingGrid();
    grid->setGrow(1);
    grid->spanCount = 5;
    grid->estimatedRowHeight = kPosterH + 70;
    grid->estimatedRowSpace = 16;
    grid->setPadding(20, 30, 20, 30);
    grid->registerCell("Poster", PosterCell::create);
    grid->setDataSource(new Source(this));
    grid->onNextPage([this] { loadNext(); });
    addView(grid);
    loadNext();
}

LibraryGrid::~LibraryGrid() { *alive = false; }

void LibraryGrid::loadNext() {
    if (loading || done) return;
    loading = true;
    std::string id = library.id, c = cursor;
    runAsync<silo::Page>(
        alive, [id, c] { return App::get().client().browse(id, c, kPageSize, App::kPosterWidth); },
        [this](silo::Page page) {
            loading = false;
            auto* source = static_cast<Source*>(grid->getDataSource());
            bool first = cursor.empty();
            for (auto& it : page.items) source->items.push_back(std::move(it));
            cursor = page.nextCursor;
            done = !page.hasMore || cursor.empty();
            if (first) {
                if (source->items.empty()) grid->setEmpty("This library is empty.");
                grid->reloadData();
            } else {
                grid->notifyDataChanged();
            }
        },
        [this](const silo::SiloError& e) {
            loading = false;
            if (e.kind == silo::ErrorKind::SessionExpired) return false;
            if (grid->getItemCount() == 0) grid->setError(errorText(e));
            else brls::Application::notify(errorText(e));
            return true;
        });
}
