#include <gtest/gtest.h>

#include "../include/DeviceHeartbeat.h"
#include "../include/SmartLamp.h"
#include "../include/json.hpp"
#include "MockMessageSender.h"

#include <chrono>
#include <thread>

using json = nlohmann::json;

TEST(DeviceHeartbeatTest, TickPublishesCurrentDeviceState) {
    MockMessageSender sender;
    SmartLamp lamp("Lamp1", "L-01", "Lamp", "home/lamp1");
    lamp.setSender(&sender);

    DeviceHeartbeat heartbeat(&lamp, std::chrono::seconds(5));
    EXPECT_FALSE(heartbeat.isRunning());
    EXPECT_EQ(heartbeat.getInterval(), std::chrono::seconds(5));

    heartbeat.tick();
    EXPECT_EQ(sender.callCount, 1);
    EXPECT_EQ(sender.lastTopic, "home/lamp1");

    json payload = json::parse(sender.lastMessage);
    EXPECT_EQ(payload["deviceName"], "Lamp1");
    EXPECT_EQ(payload["isOn"], false);
}

TEST(DeviceHeartbeatTest, HandlesNullDeviceAndNonPositiveIntervalGracefully) {
    DeviceHeartbeat nullHb(nullptr, std::chrono::milliseconds(0));
    EXPECT_EQ(nullHb.getInterval(), std::chrono::seconds(5));

    nullHb.tick();
    nullHb.start();
    EXPECT_FALSE(nullHb.isRunning());
    nullHb.stop();
}

TEST(DeviceHeartbeatTest, PublishesPeriodicallyAndStopsCleanly) {
    MockMessageSender sender;
    SmartLamp lamp("Lamp1", "L-01", "Lamp", "home/lamp1");
    lamp.setSender(&sender);

    DeviceHeartbeat heartbeat(&lamp, std::chrono::milliseconds(40));
    heartbeat.start();
    heartbeat.start(); // Idempotent second call
    EXPECT_TRUE(heartbeat.isRunning());

    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    heartbeat.stop();
    heartbeat.stop(); // Idempotent second call
    EXPECT_FALSE(heartbeat.isRunning());

    const int countAfterStop = sender.callCount;
    EXPECT_GE(countAfterStop, 2);

    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    EXPECT_EQ(sender.callCount, countAfterStop);
}
