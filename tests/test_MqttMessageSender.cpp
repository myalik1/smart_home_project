#include <gtest/gtest.h>

#include "../include/MqttMessageSender.h"

#include <chrono>
#include <string>
#include <thread>
#include <vector>
#include <future>
#include <atomic>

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

TEST(MqttMessageSenderTest, IgnoresMessagesAfterDisconnectAndResumesAfterReconnect) {
    TestableMqttMessageSender sender("tcp://127.0.0.1:19999", "test_reconnect_dispatch");
    sender.setRetryPolicy(1, std::chrono::milliseconds(10), std::chrono::milliseconds(10));

    std::atomic<int> callCount{0};
    std::promise<std::string> resumedPromise;
    auto resumedFuture = resumedPromise.get_future();

    sender.subscribe("home/lamp1/set", [&](const std::string&, const std::string& payload) {
        if (callCount.fetch_add(1) == 0) {
            resumedPromise.set_value(payload);
        }
    });

    sender.disconnect();
    sender.injectIncomingMessage("home/lamp1/set", R"({"command":"OFF"})");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(callCount.load(), 0);

    try {
        sender.connect();
    } catch (const std::exception&) {
        // Broker is intentionally unreachable; connect() still restarts the dispatcher
    }

    sender.injectIncomingMessage("home/lamp1/set", R"({"command":"ON"})");
    ASSERT_EQ(resumedFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_EQ(resumedFuture.get(), R"({"command":"ON"})");
    EXPECT_EQ(callCount.load(), 1);

    sender.disconnect();
}

TEST(MqttMessageSenderTest, RestartsDispatcherAfterDisconnectCalledFromCallback) {
    TestableMqttMessageSender sender("tcp://127.0.0.1:19999", "test_self_disconnect_restart");
    sender.setRetryPolicy(1, std::chrono::milliseconds(10), std::chrono::milliseconds(10));

    std::atomic<int> callCount{0};
    std::promise<void> firstDonePromise;
    auto firstDoneFuture = firstDonePromise.get_future();
    std::promise<std::thread::id> secondThreadPromise;
    auto secondThreadFuture = secondThreadPromise.get_future();

    sender.subscribe("home/lamp1/set", [&](const std::string&, const std::string&) {
        const int idx = callCount.fetch_add(1);
        if (idx == 0) {
            sender.disconnect();
            firstDonePromise.set_value();
        } else if (idx == 1) {
            secondThreadPromise.set_value(std::this_thread::get_id());
        }
    });

    const auto callerThreadId = std::this_thread::get_id();
    sender.injectIncomingMessage("home/lamp1/set", R"({"command":"OFF"})");
    ASSERT_EQ(firstDoneFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);

    // Messages arriving while stopped after self-disconnect must be dropped
    sender.injectIncomingMessage("home/lamp1/set", R"({"command":"IGNORED"})");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(callCount.load(), 1);

    try {
        sender.connect();
    } catch (const std::exception&) {
        // Broker is intentionally unreachable; connect() still restarts the dispatcher
    }

    sender.injectIncomingMessage("home/lamp1/set", R"({"command":"ON"})");
    ASSERT_EQ(secondThreadFuture.wait_for(std::chrono::seconds(2)), std::future_status::ready);
    EXPECT_NE(secondThreadFuture.get(), callerThreadId);
    EXPECT_EQ(callCount.load(), 2);

    sender.disconnect();
}
