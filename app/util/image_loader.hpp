// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from Switchfin's utils/image (Apache-2.0, dragonflylee and
// xfangfang). Changes for Silvita: Silo artwork URLs, disk cache keyed by
// artwork path, Silvita thread pool and transport.
#pragma once

#include <borealis.hpp>
#include <string>

namespace ImageLoader {

/// Sets up the disk cache in `dir` and trims it to `maxBytes`.
void init(const std::string& dir, size_t maxBytes);

/// Loads `url` (absolute, presigned Silo artwork) into `view`. Main thread only.
/// A later call for the same view replaces the earlier one.
void load(brls::Image* view, const std::string& url);

/// Cancels a pending load and clears the image. Main thread only.
void cancel(brls::Image* view);

}  // namespace ImageLoader
