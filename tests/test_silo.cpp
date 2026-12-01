// SPDX-License-Identifier: GPL-3.0-or-later
// Host-side tests for the Silo client layer. Build and run: tests/run.sh
#include <atomic>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <thread>

#include "silo/client.hpp"
#include "silo/playback.hpp"
#include "util/redact.hpp"

using namespace silo;
using json = nlohmann::json;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                                  \
    do {                                                                             \
        ++checks;                                                                    \
        if (!(cond)) {                                                               \
            ++failures;                                                              \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK failed: " #cond "\n"; \
        }                                                                            \
    } while (0)

/// Answers requests from a handler; records every request.
class FakeTransport : public Transport {
public:
    std::function<HttpResponse(const HttpRequest&)> handler;
    std::vector<HttpRequest> log;
    std::mutex m;

    HttpResponse send(const HttpRequest& r) override {
        {
            std::lock_guard<std::mutex> lock(m);
            log.push_back(r);
        }
        return handler(r);
    }
    size_t count(const std::string& needle) {
        std::lock_guard<std::mutex> lock(m);
        size_t n = 0;
        for (auto& r : log)
            if (r.url.find(needle) != std::string::npos) ++n;
        return n;
    }
    HttpRequest last(const std::string& needle) {
        std::lock_guard<std::mutex> lock(m);
        for (auto it = log.rbegin(); it != log.rend(); ++it)
            if (it->url.find(needle) != std::string::npos) return *it;
        return {};
    }
};

static HttpResponse ok(json body, long status = 200) {
    HttpResponse r;
    r.status = status;
    r.body = body.dump();
    return r;
}

static HttpResponse problem(long status, const std::string& type) {
    HttpResponse r;
    r.status = status;
    r.body = json{{"type", "https://siloserver.org/problems/" + type}, {"title", type}, {"status", status},
        {"detail", type}, {"instance", "urn:silo:request:x"}}
                 .dump();
    return r;
}

static std::string header(const HttpRequest& r, const std::string& name) {
    for (auto& h : r.headers)
        if (h.first == name) return h.second;
    return {};
}

static std::string tmpDir() {
    static std::string d = [] {
        char tmpl[] = "/tmp/silvita-test-XXXXXX";
        return std::string(mkdtemp(tmpl));
    }();
    return d;
}

static int64_t fakeNow = 1'000'000;

struct Fixture {
    FakeTransport t;
    SessionStore store{tmpDir() + "/session-" + std::to_string(++counter) + ".json"};
    Client client{t, store, ClientInfo{"Silvita", "0.1.0", "PS Vita", "psvita"}, [] { return fakeNow; }};
    static inline int counter = 0;

    void signedIn(int64_t expiresIn = 3600) {
        Credentials c;
        c.serverUrl = "https://silo.example";
        c.username = "alice";
        c.accessToken = "access-1";
        c.accessExpiresAt = fakeNow + expiresIn;
        c.refreshToken = "refresh-1";
        c.profileId = "prof-1";
        store.set(c);
    }
};

static void testNormalize() {
    CHECK(Client::normalizeServerUrl("silo.example") == "https://silo.example");
    CHECK(Client::normalizeServerUrl(" http://10.0.0.5:8096/ ") == "http://10.0.0.5:8096");
    CHECK(Client::normalizeServerUrl("https://x.y/api/v2/") == "https://x.y");
    CHECK(Client::normalizeServerUrl("https://x.y/silo") == "https://x.y/silo");
}

static void testLoginStoresTokensNotPassword() {
    Fixture f;
    f.t.handler = [](const HttpRequest& r) {
        if (r.url == "https://silo.example/api/v2/system/info")
            return ok({{"api_major", 2}, {"server_version", "abc"}, {"contract_digest", "d"}, {"links", json::object()}});
        if (r.url == "https://silo.example/api/v2/auth/login") {
            json body = json::parse(r.body);
            if (body["password"] != "hunter2") return problem(401, "invalid_credentials");
            return ok({{"access_token", "A"}, {"expires_in", 28800}, {"refresh_token", "R"},
                {"user", {{"id", "u1"}, {"username", "alice"}, {"role", "user"}, {"email", ""},
                             {"permissions", json::array()}, {"download_allowed", false},
                             {"password_change_required", false}}}});
        }
        return problem(404, "not_found");
    };
    Account a = f.client.login("https://silo.example", "alice", "hunter2");
    CHECK(a.id == "u1");
    Credentials c = f.store.get();
    CHECK(c.accessToken == "A" && c.refreshToken == "R");
    CHECK(c.accessExpiresAt == fakeNow + 28800);
    // The password never reaches disk.
    std::ifstream in(tmpDir() + "/session-" + std::to_string(Fixture::counter) + ".json");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text.find("hunter2") == std::string::npos);
    CHECK(text.find("\"R\"") != std::string::npos);
    // Login body headers.
    HttpRequest req = f.t.last("/auth/login");
    CHECK(header(req, "Content-Type") == "application/json");
    CHECK(header(req, "X-Silo-Device-Id").size() == 36);
    CHECK(header(req, "Authorization").empty());

    bool threw = false;
    try {
        f.client.login("https://silo.example", "alice", "wrong");
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::InvalidCredentials;
    }
    CHECK(threw);
}

static void testNotSilo() {
    Fixture f;
    f.t.handler = [](const HttpRequest&) {
        HttpResponse r;
        r.status = 404;
        r.body = "<html>nginx</html>";
        return r;
    };
    bool threw = false;
    try {
        f.client.systemInfo("https://nginx.example");
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::NotSilo;
    }
    CHECK(threw);

    f.t.handler = [](const HttpRequest&) { return ok({{"api_major", 1}}); };
    threw = false;
    try {
        f.client.systemInfo("https://old.example");
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::UnsupportedServer;
    }
    CHECK(threw);

    f.t.handler = [](const HttpRequest&) {
        HttpResponse r;
        r.netError = NetError::Tls;
        r.errorText = "SSL peer certificate was not OK";
        return r;
    };
    threw = false;
    try {
        f.client.systemInfo("https://selfsigned.example");
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::Tls;
    }
    CHECK(threw);
}

static void testProfileHeadersAndPin() {
    Fixture f;
    f.signedIn();
    f.store.setProfile("prof-9", "Kid", "ptok");
    f.t.handler = [](const HttpRequest& r) {
        if (r.url.find("/user/libraries") != std::string::npos)
            return ok({{"items", {{{"id", "2"}, {"name", "Shows"}, {"type", "shows"}, {"sort_order", 2},
                                       {"box_sets_enabled", false}},
                                     {{"id", "1"}, {"name", "Movies"}, {"type", "movies"}, {"sort_order", 1},
                                         {"box_sets_enabled", false}}}}});
        if (r.url.find("/verify-pin") != std::string::npos) {
            bool good = json::parse(r.body)["pin"] == "1234";
            json j = {{"valid", good}, {"expires_at", nullptr}};
            if (good) j["profile_token"] = "new-token";
            return ok(j);
        }
        return problem(404, "not_found");
    };
    auto libs = f.client.libraries();
    CHECK(libs.size() == 2 && libs[0].name == "Movies");
    HttpRequest req = f.t.last("/user/libraries");
    CHECK(header(req, "Authorization") == "Bearer access-1");
    CHECK(header(req, "X-Profile-Id") == "prof-9");
    CHECK(header(req, "X-Profile-Token") == "ptok");
    CHECK(f.client.verifyPin("prof-9", "1234") == "new-token");
    bool threw = false;
    try {
        f.client.verifyPin("prof-9", "0000");
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::ProfileLocked;
    }
    CHECK(threw);
    // verify-pin is never retried automatically.
    CHECK(f.t.count("/verify-pin") == 2);
}

static void testProactiveRefresh() {
    Fixture f;
    f.signedIn(30);  // expires inside the 60 s margin
    f.t.handler = [](const HttpRequest& r) {
        if (r.url.find("/auth/refresh") != std::string::npos) {
            CHECK(json::parse(r.body)["refresh_token"] == "refresh-1");
            return ok({{"access_token", "access-2"}, {"expires_in", 28800}, {"refresh_token", "refresh-2"}});
        }
        CHECK(header(r, "Authorization") == "Bearer access-2");
        return ok({{"id", "u1"}, {"username", "alice"}, {"role", "user"}});
    };
    f.client.me();
    CHECK(f.t.count("/auth/refresh") == 1);
    CHECK(f.store.get().refreshToken == "refresh-2");
}

static void testSingleFlightRefreshOn401() {
    Fixture f;
    f.signedIn();
    std::atomic<int> refreshCalls{0};
    f.t.handler = [&](const HttpRequest& r) {
        if (r.url.find("/auth/refresh") != std::string::npos) {
            ++refreshCalls;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            return ok({{"access_token", "access-2"}, {"expires_in", 28800}, {"refresh_token", "refresh-2"}});
        }
        if (header(r, "Authorization") == "Bearer access-1") return problem(401, "token_refresh_required");
        return ok({{"id", "u1"}, {"username", "alice"}, {"role", "admin"}});
    };
    std::vector<std::thread> threads;
    std::atomic<int> okCount{0};
    for (int i = 0; i < 6; ++i)
        threads.emplace_back([&] {
            try {
                if (f.client.me().role == "admin") ++okCount;
            } catch (const std::exception& e) {
                std::cerr << "thread failed: " << e.what() << "\n";
            }
        });
    for (auto& t : threads) t.join();
    CHECK(refreshCalls == 1);
    CHECK(okCount == 6);
}

static void testRefreshRejectedSignsOut() {
    Fixture f;
    f.signedIn();
    f.t.handler = [](const HttpRequest& r) {
        if (r.url.find("/auth/refresh") != std::string::npos) return problem(401, "session_expired");
        return problem(401, "session_expired");
    };
    bool threw = false;
    try {
        f.client.libraries();
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::SessionExpired;
    }
    CHECK(threw);
    CHECK(!f.store.hasSession());
    CHECK(f.store.get().serverUrl == "https://silo.example");  // server and username kept for re-login
}

static void testRefresh503KeepsTokens() {
    Fixture f;
    f.signedIn();
    f.t.handler = [](const HttpRequest& r) {
        if (r.url.find("/auth/refresh") != std::string::npos) {
            HttpResponse x = problem(503, "dependency_unavailable");
            x.headers["retry-after"] = "5";
            return x;
        }
        return problem(401, "invalid_token");
    };
    bool threw = false;
    try {
        f.client.libraries();
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::Unavailable && e.retryAfterSeconds == 5;
    }
    CHECK(threw);
    CHECK(f.store.hasSession());
    CHECK(f.store.get().refreshToken == "refresh-1");
}

static void testResolve() {
    Fixture f;
    f.signedIn();
    CHECK(f.client.resolve("/api/v2/artwork/x.webp?exp=1&sig=2") ==
          "https://silo.example/api/v2/artwork/x.webp?exp=1&sig=2");
    CHECK(f.client.resolve("/stream/abc?st=1") == "https://silo.example/api/v2/stream/abc?st=1");
    CHECK(f.client.resolve("https://cdn.example/p.webp") == "https://cdn.example/p.webp");
}

static void dumpJson(const std::string& name, const json& j) {
    std::ofstream(tmpDir() + "/" + name + ".json") << j.dump(2);
}

static json readFixture(const std::string& rel) {
    std::ifstream in(std::string(SILO_SCHEMA_DIR) + "/" + rel);
    return json::parse(in);
}

static void testPlaybackFlow() {
    Fixture f;
    f.signedIn();
    json decision = readFixture("fixtures/valid/decision_response.json");
    f.t.handler = [&](const HttpRequest& r) {
        if (r.url.find("/playback/capabilities") != std::string::npos)
            return ok({{"installation_id", "inst-1"}, {"revision", "r"}, {"state", "available"}, {"allowed", true},
                {"protocol_versions", {3}}, {"features", {"playback_plan_v3"}}, {"deliveries", json::array()}});
        if (r.url.find("/playback/start") != std::string::npos) return ok(decision, 201);
        if (r.url.find("/replan") != std::string::npos) return ok(decision);
        if (r.url.find("/progress") != std::string::npos) {
            json b = json::parse(r.body);
            if (b["sequence"] == 3) return problem(404, "not_found");
            if (b["sequence"] == 4) return problem(410, "playback_session_ended");
            return ok({{"outcome", "applied"}});
        }
        if (r.method == "DELETE") return ok({{"outcome", "stopped"}, {"stop_id", json::parse(r.body)["stop_id"]}});
        if (r.url.find("/route-events") != std::string::npos) return ok({{"outcome", "accepted"}}, 202);
        return problem(404, "not_found");
    };

    PlaybackSession s(f.client, DeviceProfile{"0.1.0", "3.65", "PCH-2000", false});
    Decision d = s.start("42");
    CHECK(d.playable);
    CHECK(!d.plan.sessionId.empty());
    CHECK(d.plan.streamUrl.rfind("https://silo.example/api/v2/", 0) == 0 || d.plan.streamUrl.rfind("http", 0) == 0);
    CHECK(d.plan.planAttemptKey.rfind("v3:", 0) == 0);

    json startBody = json::parse(f.t.last("/playback/start").body);
    CHECK(startBody["installation_id"] == "inst-1");
    CHECK(startBody["profile_id"] == "prof-1");
    CHECK(!startBody.contains("start_position"));  // resume is the server's call
    CHECK(header(f.t.last("/playback/start"), "X-Profile-Id") == "prof-1");
    dumpJson("start_request", startBody);

    CHECK(s.progress(10.0, false) == PlaybackSession::ProgressResult::Ok);
    json p1 = json::parse(f.t.last("/progress").body);
    dumpJson("progress_request", p1);
    CHECK(p1["sequence"] == 1);
    CHECK(p1["position"].get<double>() == 10.0 + d.plan.timelineOffsetSeconds);
    CHECK(s.progress(20.0, true) == PlaybackSession::ProgressResult::Ok);
    CHECK(json::parse(f.t.last("/progress").body)["is_paused"] == true);

    Decision r = s.replanFailure("decoder_failed", 21.0, "h264_vita init failed");
    CHECK(r.playable);
    json replanBody = json::parse(f.t.last("/replan").body);
    CHECK(replanBody["operation"] == "failure_recovery");
    CHECK(replanBody["attempted_plan_keys"].size() == 1);
    CHECK(replanBody["attempt_count"] == 1);
    dumpJson("replan_request", replanBody);
    s.replanSeek(600.0);
    dumpJson("replan_seek_request", json::parse(f.t.last("/replan").body));
    s.replanTracks(1, TrackRef{"file:42:audio:1", 1}, -1, "", 30.0);
    json trackBody = json::parse(f.t.last("/replan").body);
    CHECK(trackBody["operation"] == "track_change");
    CHECK(!trackBody["selected_tracks"].contains("subtitle"));  // off
    dumpJson("replan_track_request", trackBody);
    s.replanQuality("720p", 32.0);
    json qualityBody = json::parse(f.t.last("/replan").body);
    CHECK(qualityBody["operation"] == "quality_change" && qualityBody["quality_preference"] == "720p");
    dumpJson("replan_quality_request", qualityBody);

    CHECK(s.progress(30.0, false) == PlaybackSession::ProgressResult::SessionGone);
    CHECK(s.progress(31.0, false) == PlaybackSession::ProgressResult::SessionEnded);

    s.stop(40.0, false);
    s.stop(40.0, false);  // second call is a no-op
    CHECK(f.t.count("/playback/" + d.plan.sessionId) >= 1);
    size_t deletes = 0;
    for (auto& q : f.t.log)
        if (q.method == "DELETE") {
            ++deletes;
            dumpJson("stop_request", json::parse(q.body));
        }
    CHECK(deletes == 1);

    // Route events must validate too.
    dumpJson("route_event", json::parse(f.t.last("/route-events").body));
}

static void testTerminalDecision() {
    Fixture f;
    f.signedIn();
    json terminal = {{"protocol_version", 3}, {"outcome", "adaptation_unavailable"}, {"server_features", json::array()},
        {"terminal", {{"reason", "hdr_transcode_unsupported"}, {"message", "No tone map"}, {"retryable", false}}}};
    f.t.handler = [&](const HttpRequest& r) {
        if (r.url.find("/playback/capabilities") != std::string::npos)
            return ok({{"installation_id", "inst-1"}, {"state", "available"}, {"allowed", true},
                {"protocol_versions", {3}}, {"features", json::array()}});
        if (r.url.find("/playback/start") != std::string::npos) return ok(terminal, 201);
        return ok({{"outcome", "accepted"}}, 202);
    };
    PlaybackSession s(f.client, DeviceProfile{"0.1.0", "3.65", "VTE-1000", true});
    Decision d = s.start("7", 0.0);
    CHECK(!d.playable);
    CHECK(d.terminalReason == "hdr_transcode_unsupported");
    CHECK(!s.active());
    json ev = json::parse(f.t.last("/route-events").body);
    CHECK(ev["event"] == "terminal");
    CHECK(!ev.contains("session_id"));
    json startBody = json::parse(f.t.last("/playback/start").body);
    CHECK(startBody["start_position"] == 0.0);
    CHECK(startBody["client_playback_context"]["form_factor"] == "tv");
    dumpJson("terminal_event", ev);
}

static void testUnsupportedServer() {
    Fixture f;
    f.signedIn();
    f.t.handler = [](const HttpRequest&) {
        return ok({{"installation_id", "i"}, {"state", "available"}, {"allowed", true}, {"protocol_versions", {2}},
            {"features", json::array()}});
    };
    PlaybackSession s(f.client, DeviceProfile{});
    bool threw = false;
    try {
        s.start("1");
    } catch (const SiloError& e) {
        threw = e.kind == ErrorKind::UnsupportedServer;
    }
    CHECK(threw);
}

static void testModels() {
    json item = {{"content_id", "c1"}, {"type", "series"}, {"title", "Show"}, {"year", 2020},
        {"poster_url", "/api/v2/artwork/p"}, {"genres", json::array()}, {"keywords", json::array()}, {"status", "matched"},
        {"user_state", {{"played", false}, {"unplayed_count", 3}, {"in_watchlist", false}, {"is_favorite", false},
                           {"not_interested", false}}}};
    CatalogItem c = parseCatalogItem(item);
    CHECK(c.unplayedCount == 3 && c.year == 2020);
    json ep = {{"content_id", "e1"}, {"episode_number", 2}, {"season_number", 1}, {"title", "Pilot"},
        {"runtime", 42}, {"still_url", "/s.webp"},
        {"user_data", {{"played", true}, {"position_seconds", 12.5}, {"in_progress_count", 0}, {"unplayed_count", 0},
                          {"watched_count", 1}}}};
    CatalogItem e = parseCatalogItem(ep);
    CHECK(e.type == "episode" && e.posterUrl == "/s.webp" && e.played && e.positionSeconds == 12.5);
    json watch = {{"content_id", "m1"}, {"title", "Movie"}, {"type", "movie"}, {"subtitles", json::array()},
        {"versions", {{{"file_id", "f9"}, {"bitrate", 4000000}, {"duration_seconds", 5400}, {"codec_video", "h264"},
                          {"codec_audio", "aac"}, {"container", "mp4"}, {"file_size", 1}, {"hdr", false},
                          {"added_at", "2026-01-01T00:00:00.000Z"}, {"marker_segments", json::array()},
                          {"audio_tracks", {{{"codec", "aac"}, {"default", true}, {"language", "en"}}}}}}},
        {"playback_variants", {{{"default_file_id", "f9"}, {"part_count", 1}, {"parts", json::array()}}}},
        {"user_data", {{"position_seconds", 300.0}, {"played", false}, {"in_progress_count", 1},
                          {"unplayed_count", 1}, {"watched_count", 0}}}};
    WatchDetail w = parseWatchDetail(watch);
    CHECK(w.defaultFileId == "f9" && w.positionSeconds == 300.0);
    CHECK(w.versions.size() == 1 && w.versions[0].bitrateKbps == 4000 && w.versions[0].audioTracks[0].index == 0);
}

static void testRedact() {
    using applog::redact;
    CHECK(redact("https://x/api/v2/stream/abc?st=eyJ.a.b&seek=10") == "https://x/api/v2/stream/abc?st=REDACTED&seek=10");
    CHECK(redact("segment/seg_00001.ts?st=abc") == "segment/seg_00001.ts?st=REDACTED");
    CHECK(redact("Opening 'https://h/x?a=1&token=zz' failed") == "Opening 'https://h/x?a=1&token=REDACTED' failed");
    CHECK(redact("Authorization: Bearer abc.def") == "Authorization: Bearer REDACTED");
    CHECK(redact("first=1&last=2") == "first=1&last=2");  // 'st=' inside another key is kept
}

int main() {
    testRedact();
    testNormalize();
    testLoginStoresTokensNotPassword();
    testNotSilo();
    testProfileHeadersAndPin();
    testProactiveRefresh();
    testSingleFlightRefreshOn401();
    testRefreshRejectedSignsOut();
    testRefresh503KeepsTokens();
    testResolve();
    testPlaybackFlow();
    testTerminalDecision();
    testUnsupportedServer();
    testModels();
    std::cout << "SILVITA_TEST_OUT=" << tmpDir() << "\n";
    std::cout << checks - failures << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
