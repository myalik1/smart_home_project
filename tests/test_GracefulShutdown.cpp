#include <gtest/gtest.h>

#include "../include/GracefulShutdown.h"
#include "../include/MqttMessageSender.h"

#include <chrono>
#include <csignal>
#include <thread>

class GracefulShutdownTest : public ::testing::Test {
protected:
    void SetUp() override {
        GracefulShutdown::reset();
    }

    void TearDown() override {
        GracefulShutdown::reset();
    }
};

TEST_F(GracefulShutdownTest, ResetAndRequestStopToggleState) {
    EXPECT_FALSE(GracefulShutdown::isStopRequested());
    GracefulShutdown::requestStop();
    EXPECT_TRUE(GracefulShutdown::isStopRequested());
    GracefulShutdown::reset();
    EXPECT_FALSE(GracefulShutdown::isStopRequested());
}

TEST_F(GracefulShutdownTest, WaitForShutdownExitsWhenStopRequested) {
    std::thread stopper([]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        GracefulShutdown::requestStop();
    });

    const auto started = std::chrono::steady_clock::now();
    GracefulShutdown::waitForShutdown(std::chrono::milliseconds(15));
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();

    stopper.join();
    EXPECT_TRUE(GracefulShutdown::isStopRequested());
    EXPECT_GE(elapsedMs, 40);
}

TEST_F(GracefulShutdownTest, InstallSignalHandlersCatchesSigIntAndSigTerm) {
    GracefulShutdown::installSignalHandlers();

    ASSERT_EQ(std::raise(SIGINT), 0);
    EXPECT_TRUE(GracefulShutdown::isStopRequested());

    GracefulShutdown::reset();
    ASSERT_EQ(std::raise(SIGTERM), 0);
    EXPECT_TRUE(GracefulShutdown::isStopRequested());
}

TEST_F(GracefulShutdownTest, ConnectCancelGuardInterruptsBlockingMqttConnect) {
    MqttMessageSender sender("tcp://127.0.0.1:19999", "test_shutdown_guard");
    sender.setRetryPolicy(0, std::chrono::milliseconds(20), std::chrono::milliseconds(40));

    std::thread stopper([]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        GracefulShutdown::requestStop();
    });

    {
        GracefulShutdown::ScopedConnectCancelGuard guard(sender, std::chrono::milliseconds(15));
        EXPECT_NO_THROW(sender.connect());
    }

    stopper.join();
    EXPECT_TRUE(GracefulShutdown::isStopRequested());
    EXPECT_FALSE(sender.isConnected());
}
