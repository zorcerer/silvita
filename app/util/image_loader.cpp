// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from Switchfin's utils/image.cpp (Apache-2.0, dragonflylee and
// xfangfang): the DXT compression path for GXM textures is kept close to the
// original. Changes for Silvita: request bookkeeping, disk cache, transport.
#include "util/image_loader.hpp"

#include <borealis/core/cache_helper.hpp>
#include <dirent.h>
#include <sys/stat.h>

#include <atomic>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <vector>

#include <stb_image.h>
#include <webp/decode.h>

#include "app.hpp"

#ifdef BOREALIS_USE_GXM
#ifndef MAX
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef MIN
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif
#define STB_DXT_IMPLEMENTATION
#include <borealis/extern/nanovg/nanovg_gxm.h>
#include <borealis/extern/nanovg/stb_dxt.h>

static inline uint32_t nearest_po2(uint32_t val) {
    val--;
    val |= val >> 1;
    val |= val >> 2;
    val |= val >> 4;
    val |= val >> 8;
    val |= val >> 16;
    return val + 1;
}

static inline uint64_t morton_1(uint64_t x) {
    x = x & 0x5555555555555555;
    x = (x | (x >> 1)) & 0x3333333333333333;
    x = (x | (x >> 2)) & 0x0F0F0F0F0F0F0F0F;
    x = (x | (x >> 4)) & 0x00FF00FF00FF00FF;
    x = (x | (x >> 8)) & 0x0000FFFF0000FFFF;
    x = (x | (x >> 16)) & 0xFFFFFFFFFFFFFFFF;
    return x;
}

static inline void d2xy_morton(uint64_t d, uint64_t* x, uint64_t* y) {
    *x = morton_1(d);
    *y = morton_1(d >> 1);
}

static inline void extract_block(
    const uint8_t* src, uint32_t stride, uint32_t remaining_w, uint32_t remaining_h, uint8_t* block) {
    if (remaining_w >= 4 && remaining_h >= 4) {
        for (int j = 0; j < 4; j++) {
            memcpy(&block[j * 4 * 4], src, 16);
            src += stride * 4;
        }
        return;
    }
    // Partial edge block: clamp to valid pixels instead of reading past the row.
    uint32_t copy_w = MIN(remaining_w, 4u);
    uint32_t copy_h = MIN(remaining_h, 4u);
    for (uint32_t y = 0; y < 4; y++) {
        const uint8_t* row = src + (y < copy_h ? y : copy_h - 1) * stride * 4;
        uint8_t* drow = &block[y * 16];
        for (uint32_t x = 0; x < 4; x++) memcpy(&drow[x * 4], row + (x < copy_w ? x : copy_w - 1) * 4, 4);
    }
}

static void dxt_compress_ext(
    uint8_t* dst, uint8_t* src, uint32_t w, uint32_t h, uint32_t stride, uint32_t last_size, bool isdxt5) {
    uint8_t block[64];
    uint32_t align_w = MAX(nearest_po2(w), last_size);
    uint32_t align_h = MAX(nearest_po2(h), last_size);
    uint32_t s = MIN(align_w, align_h);
    uint32_t num_blocks = s * s / 16;
    const uint32_t block_size = isdxt5 ? 16 : 8;
    uint64_t d, offs_x, offs_y;
    for (d = 0; d < num_blocks; d++, dst += block_size) {
        d2xy_morton(d, &offs_x, &offs_y);
        if (offs_x * 4 >= h || offs_y * 4 >= w) continue;
        extract_block(src + offs_y * 16 + offs_x * stride * 16, stride, w - offs_y * 4, h - offs_x * 4, block);
        stb_compress_dxt_block(dst, block, isdxt5, STB_DXT_NORMAL);
    }
    if (align_w > align_h) return dxt_compress_ext(dst, src + s * 4, w - s, h, stride, s, isdxt5);
    if (align_w < align_h) return dxt_compress_ext(dst, src + stride * s * 4, w, h - s, stride, s, isdxt5);
}
#endif

namespace ImageLoader {

namespace {

struct Request {
    std::string url;
    std::atomic_bool cancelled{false};
};

std::mutex requestsMutex;
std::unordered_map<brls::Image*, std::shared_ptr<Request>> requests;
std::string cacheDir;
std::mutex cacheMutex;

constexpr size_t kMaxImageBytes = 4 * 1024 * 1024;

// FNV-1a of the URL path: the query only authorizes (images-api.md).
std::string cacheKey(const std::string& url) {
    std::string path = url.substr(0, url.find('?'));
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : path) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[17];
    snprintf(buf, sizeof(buf), "%016llx", (unsigned long long)h);
    return buf;
}

bool readCache(const std::string& key, std::string& out) {
    if (cacheDir.empty()) return false;
    std::ifstream f(cacheDir + "/" + key, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return !out.empty();
}

void writeCache(const std::string& key, const std::string& data) {
    if (cacheDir.empty()) return;
    std::lock_guard<std::mutex> lock(cacheMutex);
    std::string tmp = cacheDir + "/" + key + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << data;
    }
    std::remove((cacheDir + "/" + key).c_str());
    std::rename(tmp.c_str(), (cacheDir + "/" + key).c_str());
}

void finish(brls::Image* view, const std::shared_ptr<Request>& req) {
    std::lock_guard<std::mutex> lock(requestsMutex);
    auto it = requests.find(view);
    if (it != requests.end() && it->second == req) {
        requests.erase(it);
        view->ptrUnlock();
    }
}

void work(brls::Image* view, std::shared_ptr<Request> req) {
    if (req->cancelled) {
        brls::sync([view, req] { finish(view, req); });
        return;
    }
    const std::string key = cacheKey(req->url);
    std::string data;
    if (!readCache(key, data)) {
        silo::HttpRequest hr;
        hr.url = req->url;
        hr.followRedirects = true;
        hr.maxBytes = kMaxImageBytes;
        hr.timeoutSeconds = 20;
        silo::HttpResponse r = App::get().transport().send(hr);
        if (r.netError == silo::NetError::None && r.status == 200) {
            data = std::move(r.body);
            writeCache(key, data);
        }
    }

    int w = 0, h = 0;
    uint8_t* pixels = nullptr;
    bool webp = false;
    if (!data.empty() && !req->cancelled) {
        if (data.size() > 12 && data.compare(0, 4, "RIFF") == 0 && data.compare(8, 4, "WEBP") == 0) {
            pixels = WebPDecodeRGBA((const uint8_t*)data.data(), data.size(), &w, &h);
            webp = true;
        } else {
            int n;
            pixels = stbi_load_from_memory((const unsigned char*)data.data(), (int)data.size(), &w, &h, &n, 4);
        }
    }
    uint8_t* upload = pixels;
#ifdef BOREALIS_USE_GXM
    if (pixels) {
        // DXT5 keeps alpha; 1 byte per pixel in a power-of-two texture.
        size_t size = nearest_po2(w) * nearest_po2(h);
        upload = (uint8_t*)malloc(size);
        if (upload) dxt_compress_ext(upload, pixels, w, h, w, 64, true);
        if (webp)
            WebPFree(pixels);
        else
            stbi_image_free(pixels);
        pixels = nullptr;
    }
#endif
    brls::sync([view, req, upload, w, h, webp] {
        if (!req->cancelled && upload) {
            int tex = brls::TextureCache::instance().getCache(req->url);
            if (tex == 0) {
                NVGcontext* vg = brls::Application::getNVGContext();
#ifdef BOREALIS_USE_GXM
                tex = nvgCreateImageRGBA(vg, w, h, NVG_IMAGE_DXT5 | NVG_IMAGE_LPDDR, upload);
#else
                tex = nvgCreateImageRGBA(vg, w, h, 0, upload);
#endif
                brls::TextureCache::instance().addCache(req->url, tex);
            }
            if (tex > 0) {
                int old = view->getTexture();
                if (old > 0 && old != tex) brls::TextureCache::instance().removeCache(old);
                view->innerSetImage(tex);
            }
        }
#ifdef BOREALIS_USE_GXM
        free(upload);
#else
        if (upload) {
            if (webp)
                WebPFree(upload);
            else
                stbi_image_free(upload);
        }
#endif
        finish(view, req);
    });
}

void trimCache(size_t maxBytes) {
    DIR* d = opendir(cacheDir.c_str());
    if (!d) return;
    struct Entry {
        std::string path;
        time_t mtime;
        size_t size;
    };
    std::vector<Entry> entries;
    size_t total = 0;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        std::string p = cacheDir + "/" + e->d_name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;
        entries.push_back({p, st.st_mtime, (size_t)st.st_size});
        total += st.st_size;
    }
    closedir(d);
    if (total <= maxBytes) return;
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.mtime < b.mtime; });
    for (const auto& e : entries) {
        if (total <= maxBytes * 3 / 4) break;
        std::remove(e.path.c_str());
        total -= e.size;
    }
}

}  // namespace

void init(const std::string& dir, size_t maxBytes) {
    cacheDir = dir;
    mkdir(cacheDir.c_str(), 0777);
    trimCache(maxBytes);
}

void load(brls::Image* view, const std::string& url) {
    if (!view) return;
    cancel(view);
    if (url.empty()) return;
    int tex = brls::TextureCache::instance().getCache(url);
    view->setFreeTexture(false);  // textures belong to the cache
    if (tex > 0) {
        view->innerSetImage(tex);
        return;
    }
    auto req = std::make_shared<Request>();
    req->url = url;
    {
        std::lock_guard<std::mutex> lock(requestsMutex);
        requests[view] = req;
    }
    view->ptrLock();
    App::get().imagePool().submit([view, req] { work(view, req); });
}

void cancel(brls::Image* view) {
    if (!view) return;
    std::shared_ptr<Request> req;
    {
        std::lock_guard<std::mutex> lock(requestsMutex);
        auto it = requests.find(view);
        if (it != requests.end()) {
            req = it->second;
            requests.erase(it);
        }
    }
    if (req) {
        req->cancelled = true;
        view->ptrUnlock();
    }
    int old = view->getTexture();
    if (old > 0) brls::TextureCache::instance().removeCache(old);
    view->clear();
}

}  // namespace ImageLoader
