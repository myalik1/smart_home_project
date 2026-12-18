#pragma once

#include "IMqttClient.h"

#include <mqtt/async_client.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <cstddef>
#include <memory>

class MqttMessageSender : public IMqttClient, public virtual mqtt::callback {
public:
    using MessageCallback = std::function<void(const std::string& topic, const std::string& payload)>;

    MqttMessageSender(const std::string& serverAddress, const std::string& clientId);
    ~MqttMessageSender() override;

    MqttMessageSender(const MqttMessageSender&) = delete;
    MqttMessageSender& operator=(const MqttMessageSender&) = delete;

    void connect();
    void disconnect();
    void cancelConnect();
    bool isConnected() const;

    // maxAttempts == 0 means unlimited retries (default, suitable for Docker startup)
    void setRetryPolicy(int maxAttempts,
                        std::chrono::milliseconds initialDelay = std::chrono::seconds(1),
                        std::chrono::milliseconds maxDelay = std::chrono::seconds(5));

    void sendMessage(const std::string& topic, const std::string& message) override;
    void subscribe(const std::string& topic, MessageCallback callback) override;

    bool hasSubscription(const std::string& topic) const;
    std::vector<std::string> getSubscribedTopics() const;

    static bool topicMatchesFilter(const std::string& filter, const std::string& topic);

protected:
    void connected(const std::string& cause) override;
    void connection_lost(const std::string& cause) override;
    void message_arrived(mqtt::const_message_ptr msg) override;
    void delivery_complete(mqtt::delivery_token_ptr token) override;

private:
    struct IncomingMessage {
        std::string topic;
        std::string payload;
    };

    static constexpr std::size_t kMaxIncomingQueueSize = 1024;

    void startDispatcher();
    void stopDispatcher();
    void dispatchLoop(std::shared_ptr<std::atomic<bool>> stopToken);
    void resubscribeAllAsync();

    std::string serverAddress_;
    std::string clientId_;

    std::atomic<bool> isConnected_{false};
    std::atomic<bool> stopRequested_{false};

    mutable std::mutex retryMutex_;
    std::condition_variable retryCv_;
    int maxConnectAttempts_{0};
    std::chrono::milliseconds initialRetryDelay_{std::chrono::seconds(1)};
    std::chrono::milliseconds maxRetryDelay_{std::chrono::seconds(5)};

    mutable std::mutex subscribersMutex_;
    std::unordered_map<std::string, MessageCallback> subscribers_;

    std::mutex incomingMutex_;
    std::condition_variable incomingCv_;
    std::deque<IncomingMessage> incomingQueue_;
    bool dispatchStop_{false};
    std::shared_ptr<std::atomic<bool>> dispatchStopToken_;
    std::thread dispatchThread_;

    // Declared last so Paho client tears down before mutexes and subscriber map
    mqtt::async_client client_;
};
