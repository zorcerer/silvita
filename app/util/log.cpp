// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#include "util/log.hpp"

#include <borealis/core/logger.hpp>
#include <sys/stat.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace applog {

namespace {
std::FILE* file = nullptr;
std::mutex fileMutex;

const char* levelName(brls::LogLevel level) {
    switch (level) {
    case brls::LogLevel::LOG_ERROR: return "ERROR";
    case brls::LogLevel::LOG_WARNING: return "WARN";
    case brls::LogLevel::LOG_INFO: return "INFO";
    case brls::LogLevel::LOG_DEBUG: return "DEBUG";
    default: return "TRACE";
    }
}
}  // namespace

void openFile(const std::string& dir, bool debug) {
    mkdir(dir.c_str(), 0777);
    const std::string path = dir + "/silvita.log";
    const std::string prev = dir + "/silvita.prev.log";
    std::remove(prev.c_str());
    std::rename(path.c_str(), prev.c_str());
    file = std::fopen(path.c_str(), "w");
    brls::Logger::setLogLevel(debug ? brls::LogLevel::LOG_DEBUG : brls::LogLevel::LOG_INFO);
    if (!file) return;
    // On the Vita borealis prints to the debug console only; its log event
    // reaches every platform, so the file is written from there.
    brls::Logger::getLogEvent()->subscribe(
        [](brls::Logger::TimePoint now, brls::LogLevel level, std::string line) {
            std::lock_guard<std::mutex> lock(fileMutex);
            if (!file) return;
            std::time_t t = std::chrono::system_clock::to_time_t(now);
            std::tm tm = *std::localtime(&t);
            char stamp[16];
            std::strftime(stamp, sizeof(stamp), "%H:%M:%S", &tm);
            std::fprintf(file, "%s %-5s %s\n", stamp, levelName(level), redact(line).c_str());
            std::fflush(file);
        });
}

}  // namespace applog
