// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include <borealis.hpp>
#include <borealis/core/cache_helper.hpp>

#include <clocale>
#include <sys/stat.h>

#include "app.hpp"
#include "util/log.hpp"
#include "view/mpv_core.hpp"
#include "view/recycling_grid.hpp"

#ifdef __PSV__
// Newlib heap for mpv, FFmpeg and the UI. Same size Switchfin uses with
// ATTRIBUTE2=12; the rest of user memory stays free for sceVideodec and GXM
// memory blocks, which are not allocated from this heap.
extern "C" {
unsigned int _newlib_heap_size_user = 220 * 1024 * 1024;
unsigned int _pthread_stack_default_user = 2 * 1024 * 1024;
}
#endif

int main(int argc, char* argv[]) {
    std::setlocale(LC_ALL, "C.UTF-8");
    bool debug = false;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "-d") debug = true;
#ifdef __PSV__
    const std::string dataDir = "ux0:data/Silvita";
#else
    const char* home = getenv("HOME");
    const std::string dataDir = std::string(home ? home : ".") + "/.config/Silvita";
#endif
    // A file named "debug" in the data folder turns on verbose logs (mpv -v).
    struct stat st;
    if (stat((dataDir + "/debug").c_str(), &st) == 0) debug = true;
    applog::openFile(dataDir, debug);
    brls::Logger::info("Silvita {} starting", APP_VERSION);
    MPVCore::VERBOSE = debug;

    brls::FontLoader::USER_FONT_PATH = BRLS_ASSET("font/NotoSans-Regular.ttf");
    brls::FontLoader::USER_ICON_PATH = BRLS_ASSET("font/keymap_ps.ttf");

    if (!brls::Application::init()) {
        brls::Logger::error("Unable to init borealis");
        return EXIT_FAILURE;
    }
    brls::Application::getPlatform()->setThemeVariant(brls::ThemeVariant::DARK);
    brls::Application::createWindow("Silvita");
    brls::Application::setGlobalQuit(false);
    // Few textures fit in Vita memory; posters are reloaded from the disk cache.
    brls::TextureCache::instance().cache.setCapacity(40);
    brls::Application::registerXMLView("RecyclingGrid", RecyclingGrid::create);

    App::get().init();
    MPVCore::instance();  // creates the GXM render target once, at startup
    App::get().start();

    while (brls::Application::mainLoop()) {
    }

    App::get().shutdown();
    return EXIT_SUCCESS;
}
