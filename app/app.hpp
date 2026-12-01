// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <borealis.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "silo/client.hpp"
#include "silo/curl_transport.hpp"
#include "silo/playback.hpp"
#include "util/thread_pool.hpp"

#ifndef APP_VERSION
#define APP_VERSION "0.0.0"
#endif

/// Process-wide services. Created once in main().
class App {
public:
    static App& get();

    void init();
    void shutdown();

    const std::string& dataDir() const { return dir; }
    silo::Client& client() { return *apiClient; }
    silo::Transport& transport() { return *http; }
    silo::SessionStore& session() { return *store; }
    const silo::DeviceProfile& device() const { return deviceProfile; }
    ThreadPool& apiPool() { return *api; }
    ThreadPool& imagePool() { return *images; }
    /// One thread: PlaybackSession calls must not run concurrently.
    ThreadPool& playbackPool() { return *playback; }

    // Navigation. Each clears the activity stack.
    void showLogin(const std::string& message = "");
    void showProfiles();
    void showHome();
    /// Startup: home when a stored session still works, otherwise login.
    void start();

    /// Poster width in pixels for grids (960x544 screen, 5 columns).
    static constexpr int kPosterWidth = 300;
    static constexpr int kBackdropWidth = 960;

private:
    std::string dir;
    std::unique_ptr<silo::SessionStore> store;
    std::unique_ptr<silo::CurlTransport> http;
    std::unique_ptr<silo::Client> apiClient;
    std::unique_ptr<ThreadPool> api;
    std::unique_ptr<ThreadPool> images;
    std::unique_ptr<ThreadPool> playback;
    silo::DeviceProfile deviceProfile;
};

/// Liveness flag a view hands to background work; set false in its destructor.
using Alive = std::shared_ptr<std::atomic_bool>;
inline Alive makeAlive() { return std::make_shared<std::atomic_bool>(true); }

/// Runs `work` on the API pool and `done`/`fail` on the UI thread, only while
/// `alive` is still true. A SessionExpired failure sends the user to login
/// unless `fail` returns true to say it handled it.
template <typename R>
void runAsync(Alive alive, std::function<R()> work, std::function<void(R)> done,
    std::function<bool(const silo::SiloError&)> fail = nullptr) {
    App::get().apiPool().submit([alive, work = std::move(work), done = std::move(done), fail = std::move(fail)] {
        try {
            R result = work();
            brls::sync([alive, done, result = std::move(result)]() mutable {
                if (*alive) done(std::move(result));
            });
        } catch (const silo::SiloError& e) {
            silo::SiloError err = e;
            brls::sync([alive, fail, err] {
                if (!*alive) return;
                if (fail && fail(err)) return;
                if (err.kind == silo::ErrorKind::SessionExpired) {
                    App::get().showLogin(silo::describe(err.kind));
                    return;
                }
                brls::Application::notify(std::string(silo::describe(err.kind)));
            });
        } catch (const std::exception& e) {
            std::string msg = e.what();
            brls::sync([alive, fail, msg] {
                if (!*alive) return;
                silo::SiloError err(silo::ErrorKind::BadResponse, msg);
                if (fail && fail(err)) return;
                brls::Application::notify(std::string(silo::describe(err.kind)));
            });
        }
    });
}

/// Message for an error: the kind's description, plus the server detail for
/// validation and server errors.
std::string errorText(const silo::SiloError& e);
