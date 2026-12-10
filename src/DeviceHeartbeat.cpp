#include "../include/DeviceHeartbeat.h"

DeviceHeartbeat::DeviceHeartbeat(SmartDevice* device, std::chrono::milliseconds interval)
    : device_(device)
    , interval_(interval > std::chrono::milliseconds::zero() ? interval : std::chrono::seconds(5)) {}

DeviceHeartbeat::~DeviceHeartbeat() {
    stop();
}

void DeviceHeartbeat::start() {
    if (device_ == nullptr) {
        return;
    }

    bool expected = false;
    if (!isRunning_.compare_exchange_strong(expected, true)) {
        return;
    }

    workerThread_ = std::thread([this]() {
        while (isRunning_.load()) {
            {
                std::unique_lock<std::mutex> lock(cvMutex_);
                if (cv_.wait_for(lock, interval_, [this]() { return !isRunning_.load(); })) {
                    break;
                }
            }
            tick();
        }
    });
}

void DeviceHeartbeat::stop() {
    {
        std::lock_guard<std::mutex> lock(cvMutex_);
        isRunning_.store(false);
    }
    cv_.notify_all();

    if (workerThread_.joinable()) {
        workerThread_.join();
    }
}

void DeviceHeartbeat::tick() {
    if (device_ != nullptr) {
        device_->publishState();
    }
}

bool DeviceHeartbeat::isRunning() const {
    return isRunning_.load();
}

std::chrono::milliseconds DeviceHeartbeat::getInterval() const {
    return interval_;
}
