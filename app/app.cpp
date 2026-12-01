// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "app.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef __PSV__
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/sysmem.h>
#endif

#include "activity/home_activity.hpp"
#include "activity/login_activity.hpp"
#include "activity/profiles_activity.hpp"
#include "util/image_loader.hpp"
#include "view/mpv_core.hpp"
#include "view/ui.hpp"

namespace {

bool fileExists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

std::string readAll(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

/// Checks the stored session at startup; offers retry when offline.
class StartupActivity : public brls::Activity {
public:
    ~StartupActivity() override { *alive = false; }
    brls::View* createContentView() override {
        box = ui::column(40);
        box->setBackgroundColor(ui::color("brls/background"));
        box->setJustifyContent(brls::JustifyContent::CENTER);
        box->setAlignItems(brls::AlignItems::CENTER);
        return box;
    }
    void onContentAvailable() override { check(); }

private:
    void check() {
        box->clearViews();
        box->addView(ui::loadingBox("Connecting to " + App::get().session().get().serverUrl + " ..."));
        runAsync<silo::Account>(
            alive, [] { return App::get().client().me(); },
            [](silo::Account) {
                if (App::get().session().get().profileId.empty())
                    App::get().showProfiles();
                else
                    App::get().showHome();
            },
            [this](const silo::SiloError& e) {
                if (e.kind == silo::ErrorKind::SessionExpired) return false;
                box->clearViews();
                auto* l = ui::label(errorText(e), 20, true);
                l->setHorizontalAlign(brls::HorizontalAlign::CENTER);
                box->addView(l);
                auto* retry = ui::button("Try again", [this] { check(); }, true);
                retry->setWidth(300);
                box->addView(retry);
                auto* other = ui::button("Use another server", [] { App::get().showLogin(); });
                other->setWidth(300);
                box->addView(other);
                brls::Application::giveFocus(retry);
                return true;
            });
    }
    Alive alive = makeAlive();
    brls::Box* box = nullptr;
};

}  // namespace

App& App::get() {
    static App app;
    return app;
}

std::string errorText(const silo::SiloError& e) {
    std::string text = silo::describe(e.kind);
    bool showDetail = e.kind == silo::ErrorKind::Validation || e.kind == silo::ErrorKind::Server ||
                      e.kind == silo::ErrorKind::BadResponse || e.kind == silo::ErrorKind::Conflict ||
                      e.kind == silo::ErrorKind::UnsupportedServer || e.kind == silo::ErrorKind::Tls ||
                      e.kind == silo::ErrorKind::Network;
    std::string detail = e.what();
    if (showDetail && !detail.empty() && detail != text) text += "\n(" + detail + ")";
    if (e.kind == silo::ErrorKind::Tls)
        text += "\nFor a self-signed certificate, copy its CA as ux0:data/Silvita/ca.pem.";
    return text;
}

void App::init() {
#ifdef __PSV__
    dir = "ux0:data/Silvita";
    std::string bundledCa = "app0:resources/cacert.pem";
#else
    const char* home = getenv("HOME");
    dir = std::string(home ? home : ".") + "/.config/Silvita";
    std::string bundledCa = BRLS_ASSET("cacert.pem");
#endif
    mkdir(dir.c_str(), 0777);

    // Bundled Mozilla roots plus an optional user CA for self-signed servers.
    std::string caFile = bundledCa;
    std::string userCa = dir + "/ca.pem";
    if (fileExists(userCa)) {
        caFile = dir + "/cacert-combined.pem";
        std::ofstream out(caFile, std::ios::binary | std::ios::trunc);
        out << readAll(bundledCa) << "\n" << readAll(userCa);
    }

#ifdef __PSV__
    deviceProfile.pstv = sceKernelIsPSVitaTV() != 0;
    SceKernelSystemSwVersion sw;
    memset(&sw, 0, sizeof(sw));
    sw.size = sizeof(sw);
    if (sceKernelGetSystemSwVersion(&sw) == 0) {
        // Keep printable ASCII only: emulators may leave the buffer untouched.
        for (size_t i = 0; i < sizeof(sw.versionString) && sw.versionString[i]; ++i) {
            char c = sw.versionString[i];
            if (c < 0x20 || c > 0x7e) {
                deviceProfile.osVersion.clear();
                break;
            }
            deviceProfile.osVersion += c;
        }
    }
#endif
    deviceProfile.model = deviceProfile.pstv ? "PlayStation TV" : "PS Vita";
    deviceProfile.appVersion = APP_VERSION;

    store = std::make_unique<silo::SessionStore>(dir + "/session.json");
    store->load();
    http = std::make_unique<silo::CurlTransport>(caFile, std::string("Silvita/") + APP_VERSION + " (PS Vita)");
    silo::ClientInfo info;
    info.appName = "Silvita";
    info.appVersion = APP_VERSION;
    info.deviceName = deviceProfile.model;
    info.devicePlatform = "psvita";
    apiClient = std::make_unique<silo::Client>(*http, *store, info);
    apiClient->logger = [](const std::string& line) { brls::Logger::info("api {}", line); };
    brls::Logger::info("device {} firmware {} pstv={}", deviceProfile.model, deviceProfile.osVersion, deviceProfile.pstv);
    brls::Logger::info("CA bundle {}", caFile);

    api = std::make_unique<ThreadPool>(2);
    images = std::make_unique<ThreadPool>(2);
    playback = std::make_unique<ThreadPool>(1);

    ImageLoader::init(dir + "/images", 64 * 1024 * 1024);
    MPVCore::CA_FILE = caFile;
    MPVCore::CONFIG_DIR = dir;
}

void App::shutdown() {
    if (images) images->stop();
    if (api) api->stop();
    if (playback) playback->stop();
}

void App::showLogin(const std::string& message) {
    // Deferred: clear() deletes every activity, including the one whose
    // button handler or async callback is calling this.
    brls::sync([message] {
        brls::Application::clear();
        brls::Application::pushActivity(new LoginActivity(message), brls::TransitionAnimation::NONE);
    });
}

void App::showProfiles() {
    // Deferred: clear() deletes every activity, including the one whose
    // button handler or async callback is calling this.
    brls::sync([] {
        brls::Application::clear();
        brls::Application::pushActivity(new ProfilesActivity(), brls::TransitionAnimation::NONE);
    });
}

void App::showHome() {
    // Deferred: clear() deletes every activity, including the one whose
    // button handler or async callback is calling this.
    brls::sync([] {
        brls::Application::clear();
        brls::Application::pushActivity(new HomeActivity(), brls::TransitionAnimation::NONE);
    });
}

void App::start() {
    if (!store->hasSession()) {
        showLogin();
        return;
    }
    brls::Application::pushActivity(new StartupActivity(), brls::TransitionAnimation::NONE);
}
