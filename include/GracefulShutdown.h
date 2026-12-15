#pragma once

#include "MqttMessageSender.h"

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <mutex>
#include <thread>

/**
 * @brief Signal-driven graceful shutdown helpers for headless backend processes.
 */
class GracefulShutdown {
public:
    class ScopedConnectCancelGuard {
    public:
        explicit ScopedConnectCancelGuard(
            MqttMessageSender& sender,
            std::chrono::milliseconds pollInterval = std::chrono::milliseconds(50))
            : sender_(sender)
            , pollInterval_(pollInterval > std::chrono::milliseconds::zero()
                                ? pollInterval
                                : std::chrono::milliseconds(50))
            , watcher_([this]() { watch(); }) {}

        ~ScopedConnectCancelGuard() {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                done_ = true;
            }
            cv_.notify_all();
            if (watcher_.joinable()) {
                watcher_.join();
            }
        }

        ScopedConnectCancelGuard(const ScopedConnectCancelGuard&) = delete;
        ScopedConnectCancelGuard& operator=(const ScopedConnectCancelGuard&) = delete;

    private:
        void watch() {
            std::unique_lock<std::mutex> lock(mutex_);
            while (!done_) {
                if (GracefulShutdown::isStopRequested()) {
                    lock.unlock();
                    sender_.cancelConnect();
                    return;
                }
                cv_.wait_for(lock, pollInterval_, [this]() { return done_; });
            }
        }

        MqttMessageSender& sender_;
        std::chrono::milliseconds pollInterval_;
        std::mutex mutex_;
        std::condition_variable cv_;
        bool done_{false};
        std::thread watcher_;
    };

    static void signalHandler(int /*signum*/) noexcept {
        stopRequested_ = 1;
    }

    static void installSignalHandlers() noexcept {
        std::signal(SIGINT, signalHandler);
        std::signal(SIGTERM, signalHandler);
#ifdef SIGBREAK
        std::signal(SIGBREAK, signalHandler);
#endif
    }

    static bool isStopRequested() noexcept {
        return stopRequested_ != 0;
    }

    static void requestStop() noexcept {
        stopRequested_ = 1;
    }

    static void reset() noexcept {
        stopRequested_ = 0;
    }

    static void waitForShutdown(
        std::chrono::milliseconds pollInterval = std::chrono::milliseconds(100)) {
        const auto interval = pollInterval > std::chrono::milliseconds::zero()
            ? pollInterval
            : std::chrono::milliseconds(10);
        while (!isStopRequested()) {
            std::this_thread::sleep_for(interval);
        }
    }

private:
    inline static volatile std::sig_atomic_t stopRequested_{0};
};
