#include <gtest/gtest.h>

#include "../include/MqttMessageSender.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>
#include <future>

TEST(MqttMessageSenderTest, TopicMatchesFilterHandlesExactAndWildcards) {
    EXPECT_TRUE(MqttMessageSender::topicMatchesFilter("home/lamp1/set", "home/lamp1/set"));
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("home/lamp1", "home/lamp1/set"));

    // Multi-level wildcard '#'
    EXPECT_TRUE(MqttMessageSender::topicMatchesFilter("#", "home/lamp1/set"));
    EXPECT_TRUE(MqttMessageSender::topicMatchesFilter("home/#", "home"));
    EXPECT_TRUE(MqttMessageSender::topicMatchesFilter("home/#", "home/lamp1"));
    EXPECT_TRUE(MqttMessageSender::topicMatchesFilter("home/#", "home/lamp1/set"));
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("home/#", "home2/lamp1"));
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("home/#/set", "home/lamp1/set"));

    // Single-level wildcard '+'
    EXPECT_TRUE(MqttMessageSender::topicMatchesFilter("home/+/set", "home/lamp1/set"));
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("home/+/set", "home/lamp1"));
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("home/+/set", "home/a/b/set"));

    // Empty edge cases
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("", "home/lamp1"));
    EXPECT_FALSE(MqttMessageSender::topicMatchesFilter("home/lamp1", ""));
}

TEST(MqttMessageSenderTest, DeferredSubscriptionsBeforeConnectAreStoredThreadSafely) {
    MqttMessageSender sender("tcp://127.0.0.1:19999", "test_deferred_subs");
    EXPECT_FALSE(sender.isConnected());

    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&sender, i]() {
            sender.subscribe("home/dev" + std::to_string(i) + "/set",
                             [](const std::string&, const std::string&) {});
        });
    }
    for (auto& t : threads) {
        t.join();
    }

    EXPECT_TRUE(sender.hasSubscription("home/dev0/set"));
    EXPECT_TRUE(sender.hasSubscription("home/dev1/set"));
    EXPECT_TRUE(sender.hasSubscription("home/dev2/set"));
    EXPECT_TRUE(sender.hasSubscription("home/dev3/set"));
    EXPECT_EQ(sender.getSubscribedTopics().size(), 4u);

    // Empty topic is ignored
    sender.subscribe("", [](const std::string&, const std::string&) {});
    EXPECT_EQ(sender.getSubscribedTopics().size(), 4u);
}

TEST(MqttMessageSenderTest, SendMessageAndDisconnectAreSafeWhenDisconnected) {
    MqttMessageSender sender("tcp://127.0.0.1:19999", "test_disconnected_ops");

    EXPECT_FALSE(sender.isConnected());
    EXPECT_NO_THROW(sender.sendMessage("home/lamp1", R"({"isOn":true})"));
    EXPECT_NO_THROW(sender.disconnect());
}

TEST(MqttMessageSenderTest, ConnectRetriesUpToMaxAttemptsAndThrowsWhenBrokerUnavailable) {
    MqttMessageSender sender("tcp://127.0.0.1:19999", "test_bounded_retry");
    sender.setRetryPolicy(2, std::chrono::milliseconds(20), std::chrono::milliseconds(40));

    const auto started = std::chrono::steady_clock::now();
    EXPECT_THROW(sender.connect(), mqtt::exception);
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();

    EXPECT_FALSE(sender.isConnected());
    EXPECT_GE(elapsedMs, 15);
}

TEST(MqttMessageSenderTest, CancelConnectStopsUnlimitedRetryLoopCleanly) {
    MqttMessageSender sender("tcp://127.0.0.1:19999", "test_cancel_retry");
    sender.setRetryPolicy(0, std::chrono::milliseconds(50), std::chrono::milliseconds(100));

    std::thread connector([&sender]() {
        EXPECT_NO_THROW(sender.connect());
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    sender.cancelConnect();
    connector.join();

    EXPECT_FALSE(sender.isConnected());
}

class TestableMqttMessageSender : public MqttMessageSender {
public:
    using MqttMessageSender::MqttMessageSender;

    void injectIncomingMessage(const std::string& topic, const std::string& payload) {
        message_arrived(mqtt::make_message(topic, payload));
    }
};

TEST(MqttMessageSenderTest, DispatchesCallbacksAsynchronouslyOffCallbackThread) {
    TestableMqttMessageSender sender("tcp://127.0.0.1:19999", "test_async_dispatch");

    std::promise<std::thread::id> callbackThreadPromise;
    auto callbackThreadFuture = callbackThreadPromise.get_future();
    std::string receivedPayload;

    sender.subscribe("home/lamp1/set", [&](const std::string&, const std::string& payload) {
        receivedPayload = payload;
        EXPECT_FALSE(sender.isConnected());
        sender.sendMessage("home/lamp1", R"({"isOn":true})");
        callbackThreadPromise.set_value(std::this_thread::get_id());
    });

    const auto callerThreadId = std::this_thread::get_id();
    sender.injectIncomingMessage("home/lamp1/set", R"({"command":"ON"})");

    ASSERT_EQ(callbackThreadFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_NE(callbackThreadFuture.get(), callerThreadId);
    EXPECT_EQ(receivedPayload, R"({"command":"ON"})");

    sender.disconnect();
}
