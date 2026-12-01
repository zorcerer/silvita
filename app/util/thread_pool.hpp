// SPDX-License-Identifier: GPL-3.0-or-later
// Silvita, a client for Silo.
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <pthread.h>
#include <vector>

/// Fixed-size worker pool. Network and decode work runs here, never on the UI
/// thread; results go back with brls::sync.
class ThreadPool {
public:
    explicit ThreadPool(size_t workers) {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        // TLS handshakes (mbedTLS) and image decoding need more than the default stack.
        pthread_attr_setstacksize(&attr, 512 * 1024);
        for (size_t i = 0; i < workers; ++i) {
            pthread_t t;
            if (pthread_create(&t, &attr, &ThreadPool::entry, this) == 0) threads.push_back(t);
        }
        pthread_attr_destroy(&attr);
    }
    ~ThreadPool() { stop(); }

    void submit(std::function<void()> task) {
        {
            std::lock_guard<std::mutex> lock(m);
            if (stopping) return;
            tasks.push_back(std::move(task));
        }
        cv.notify_one();
    }

    /// Drops queued tasks that have not started.
    void clearQueue() {
        std::lock_guard<std::mutex> lock(m);
        tasks.clear();
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(m);
            if (stopping) return;
            stopping = true;
            tasks.clear();
        }
        cv.notify_all();
        for (auto& t : threads) pthread_join(t, nullptr);
        threads.clear();
    }

private:
    static void* entry(void* self) {
        static_cast<ThreadPool*>(self)->loop();
        return nullptr;
    }

    void loop() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(m);
                cv.wait(lock, [this] { return stopping || !tasks.empty(); });
                if (stopping) return;
                task = std::move(tasks.front());
                tasks.pop_front();
            }
            try {
                task();
            } catch (...) {
                // Tasks report their own errors; never let one kill a worker.
            }
        }
    }

    std::vector<pthread_t> threads;
    std::deque<std::function<void()>> tasks;
    std::mutex m;
    std::condition_variable cv;
    bool stopping = false;
};
