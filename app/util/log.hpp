// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <string>

#include "util/redact.hpp"

namespace applog {

/// Sends borealis' logger to <dir>/silvita.log (the previous run is kept as
/// silvita.prev.log). Call before brls::Application::init.
void openFile(const std::string& dir, bool debug);

}  // namespace applog
