#pragma once

#include "SmartDevice.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

class DeviceHeartbeat {
public:
    explicit DeviceHeartbeat(SmartDevice* device,
                             std::chrono::milliseconds interval = std::chrono::seconds(5));
    ~DeviceHeartbeat();

    DeviceHeartbeat(const DeviceHeartbeat&) = delete;
    DeviceHeartbeat& operator=(const DeviceHeartbeat&) = delete;

    void start();
    void stop();
    void tick();

    bool isRunning() const;
    std::chrono::milliseconds getInterval() const;

private:
    SmartDevice* device_;
    std::chrono::milliseconds interval_;

    std::atomic<bool> isRunning_{false};
    std::thread workerThread_;
    std::condition_variable cv_;
    std::mutex cvMutex_;
};
