#include "../include/MqttMessageSender.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

std::vector<std::string> splitTopicLevels(const std::string& topic) {
    std::vector<std::string> levels;
    size_t start = 0;
    while (true) {
        const size_t pos = topic.find('/', start);
        if (pos == std::string::npos) {
            levels.push_back(topic.substr(start));
            break;
        }
        levels.push_back(topic.substr(start, pos - start));
        start = pos + 1;
    }
    return levels;
}

} // namespace

MqttMessageSender::MqttMessageSender(const std::string& serverAddress, const std::string& clientId)
    : serverAddress_(serverAddress)
    , clientId_(clientId)
    , client_(serverAddress, clientId) {
    client_.set_callback(*this);
    startDispatcher();
}

MqttMessageSender::~MqttMessageSender() {
    disconnect();
}

void MqttMessageSender::setRetryPolicy(int maxAttempts,
                                       std::chrono::milliseconds initialDelay,
                                       std::chrono::milliseconds maxDelay) {
    std::lock_guard<std::mutex> lock(retryMutex_);
    maxConnectAttempts_ = std::max(0, maxAttempts);
    initialRetryDelay_ = initialDelay > std::chrono::milliseconds::zero()
        ? initialDelay
        : std::chrono::milliseconds(100);
    maxRetryDelay_ = std::max(initialRetryDelay_, maxDelay);
}

void MqttMessageSender::cancelConnect() {
    {
        std::lock_guard<std::mutex> lock(retryMutex_);
        stopRequested_.store(true);
    }
    retryCv_.notify_all();
}

void MqttMessageSender::connect() {
    startDispatcher();
    {
        std::lock_guard<std::mutex> lock(retryMutex_);
        stopRequested_.store(false);
    }

    mqtt::connect_options connOpts;
    connOpts.set_clean_session(true);
    connOpts.set_keep_alive_interval(20);
    connOpts.set_connect_timeout(std::chrono::seconds(5));
    connOpts.set_automatic_reconnect(1, 5);

    int maxAttempts = 0;
    std::chrono::milliseconds currentDelay{std::chrono::seconds(1)};
    std::chrono::milliseconds maxDelay{std::chrono::seconds(5)};
    {
        std::lock_guard<std::mutex> lock(retryMutex_);
        maxAttempts = maxConnectAttempts_;
        currentDelay = initialRetryDelay_;
        maxDelay = maxRetryDelay_;
    }

    int attempt = 0;
    while (!stopRequested_.load()) {
        ++attempt;
        try {
            std::cout << "[MQTT] Connecting '" << clientId_ << "' to " << serverAddress_
                      << " (attempt " << attempt << ")..." << std::endl;
            client_.connect(connOpts)->wait();
            isConnected_.store(true);
            std::cout << "[MQTT] Connected '" << clientId_ << "' to " << serverAddress_ << std::endl;
            return;
        } catch (const mqtt::exception& e) {
            isConnected_.store(false);
            std::cerr << "[MQTT WARN] Connection failed for '" << clientId_ << "' ("
                      << serverAddress_ << ", attempt " << attempt << "): " << e.what() << std::endl;

            if (maxAttempts > 0 && attempt >= maxAttempts) {
                throw;
            }

            std::cerr << "[MQTT] Retrying in " << currentDelay.count() << " ms..." << std::endl;
            std::unique_lock<std::mutex> lock(retryMutex_);
            if (retryCv_.wait_for(lock, currentDelay, [this]() { return stopRequested_.load(); })) {
                return;
            }
            currentDelay = std::min(currentDelay * 2, maxDelay);
        }
    }
}

void MqttMessageSender::disconnect() {
    cancelConnect();

    try {
        if (client_.is_connected()) {
            client_.disconnect()->wait();
        }
    } catch (const mqtt::exception& e) {
        std::cerr << "[MQTT WARN] Error during disconnect for '" << clientId_
                  << "': " << e.what() << std::endl;
    }

    isConnected_.store(false);
    stopDispatcher();
}

bool MqttMessageSender::isConnected() const {
    return isConnected_.load() && client_.is_connected();
}

void MqttMessageSender::sendMessage(const std::string& topic, const std::string& message) {
    if (!isConnected()) {
        std::cerr << "[MQTT WARN] Client '" << clientId_
                  << "' is disconnected; skipping publish to '" << topic << "'" << std::endl;
        return;
    }

    try {
        auto msg = mqtt::make_message(topic, message);
        msg->set_qos(1);
        client_.publish(msg);
    } catch (const mqtt::exception& e) {
        std::cerr << "[MQTT WARN] Failed to publish to '" << topic
                  << "': " << e.what() << std::endl;
    }
}

void MqttMessageSender::subscribe(const std::string& topic, MessageCallback callback) {
    if (topic.empty()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(subscribersMutex_);
        subscribers_[topic] = std::move(callback);
    }

    // If not yet connected, connected() will restore all saved subscriptions once link is up
    if (!isConnected()) {
        return;
    }

    try {
        client_.subscribe(topic, 1)->wait();
    } catch (const mqtt::exception& e) {
        std::cerr << "[MQTT WARN] Failed to subscribe to '" << topic
                  << "' (will retry on reconnect): " << e.what() << std::endl;
    }
}

bool MqttMessageSender::hasSubscription(const std::string& topic) const {
    std::lock_guard<std::mutex> lock(subscribersMutex_);
    return subscribers_.find(topic) != subscribers_.end();
}

std::vector<std::string> MqttMessageSender::getSubscribedTopics() const {
    std::lock_guard<std::mutex> lock(subscribersMutex_);
    std::vector<std::string> topics;
    topics.reserve(subscribers_.size());
    for (const auto& [topic, _] : subscribers_) {
        topics.push_back(topic);
    }
    return topics;
}

bool MqttMessageSender::topicMatchesFilter(const std::string& filter, const std::string& topic) {
    if (filter.empty() || topic.empty()) {
        return false;
    }
    if (filter == "#") {
        return true;
    }

    const auto filterLevels = splitTopicLevels(filter);
    const auto topicLevels = splitTopicLevels(topic);

    for (size_t i = 0; i < filterLevels.size(); ++i) {
        const std::string& fLevel = filterLevels[i];
        if (fLevel == "#") {
            return (i + 1) == filterLevels.size();
        }
        if (i >= topicLevels.size()) {
            return false;
        }
        if (fLevel != "+" && fLevel != topicLevels[i]) {
            return false;
        }
    }

    return topicLevels.size() == filterLevels.size();
}

void MqttMessageSender::connected(const std::string& cause) {
    isConnected_.store(true);
    std::cout << "[MQTT] Connected callback for '" << clientId_ << "'"
              << (cause.empty() ? "" : (" (" + cause + ")")) << std::endl;
    resubscribeAllAsync();
}

void MqttMessageSender::connection_lost(const std::string& cause) {
    isConnected_.store(false);
    std::cerr << "[MQTT WARN] Connection lost for '" << clientId_ << "'"
              << (cause.empty() ? "" : (": " + cause))
              << " — automatic reconnect active" << std::endl;
}

void MqttMessageSender::startDispatcher() {
    std::lock_guard<std::mutex> lock(incomingMutex_);
    if (dispatchThread_.joinable()) {
        return;
    }
    dispatchStop_ = false;
    dispatchStopToken_ = std::make_shared<std::atomic<bool>>(false);
    incomingQueue_.clear();

    auto stopToken = dispatchStopToken_;
    dispatchThread_ = std::thread([this, stopToken = std::move(stopToken)]() {
        dispatchLoop(std::move(stopToken));
    });
}

void MqttMessageSender::stopDispatcher() {
    std::thread worker;
    {
        std::lock_guard<std::mutex> lock(incomingMutex_);
        dispatchStop_ = true;
        if (dispatchStopToken_) {
            dispatchStopToken_->store(true, std::memory_order_release);
        }
        incomingQueue_.clear();

        if (dispatchThread_.joinable()) {
            if (dispatchThread_.get_id() == std::this_thread::get_id()) {
                dispatchThread_.detach();
            } else {
                worker = std::move(dispatchThread_);
            }
        }
    }
    incomingCv_.notify_all();

    if (worker.joinable()) {
        worker.join();
    }
}

void MqttMessageSender::message_arrived(mqtt::const_message_ptr msg) {
    if (!msg) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(incomingMutex_);
        if (dispatchStop_) {
            return;
        }
        if (incomingQueue_.size() >= kMaxIncomingQueueSize) {
            incomingQueue_.pop_front();
            std::cerr << "[MQTT WARN] Incoming queue full (" << kMaxIncomingQueueSize
                      << ") for '" << clientId_ << "'; dropping oldest message" << std::endl;
        }
        incomingQueue_.push_back({msg->get_topic(), msg->to_string()});
    }
    incomingCv_.notify_one();
}

void MqttMessageSender::dispatchLoop(std::shared_ptr<std::atomic<bool>> stopToken) {
    while (true) {
        if (stopToken->load(std::memory_order_acquire)) {
            return;
        }

        IncomingMessage incoming;
        {
            std::unique_lock<std::mutex> lock(incomingMutex_);
            incomingCv_.wait(lock, [this, &stopToken]() {
                return dispatchStop_
                    || stopToken->load(std::memory_order_acquire)
                    || !incomingQueue_.empty();
            });
            if (dispatchStop_ || stopToken->load(std::memory_order_acquire)) {
                return;
            }
            incoming = std::move(incomingQueue_.front());
            incomingQueue_.pop_front();
        }

        std::vector<MessageCallback> matchedCallbacks;
        {
            std::lock_guard<std::mutex> lock(subscribersMutex_);
            for (const auto& [filter, cb] : subscribers_) {
                if (cb && topicMatchesFilter(filter, incoming.topic)) {
                    matchedCallbacks.push_back(cb);
                }
            }
        }

        for (const auto& cb : matchedCallbacks) {
            if (stopToken->load(std::memory_order_acquire)) {
                return;
            }
            try {
                cb(incoming.topic, incoming.payload);
            } catch (const std::exception& e) {
                std::cerr << "[MQTT ERROR] Exception in callback for topic '" << incoming.topic
                          << "': " << e.what() << std::endl;
            } catch (...) {
                std::cerr << "[MQTT ERROR] Unknown exception in callback for topic '"
                          << incoming.topic << "'" << std::endl;
            }
        }
    }
}

void MqttMessageSender::delivery_complete(mqtt::delivery_token_ptr /*token*/) {}

void MqttMessageSender::resubscribeAllAsync() {
    std::vector<std::string> topics;
    {
        std::lock_guard<std::mutex> lock(subscribersMutex_);
        topics.reserve(subscribers_.size());
        for (const auto& [topic, _] : subscribers_) {
            topics.push_back(topic);
        }
    }

    for (const auto& topic : topics) {
        try {
            client_.subscribe(topic, 1);
            std::cout << "[MQTT] Restored subscription: " << topic << std::endl;
        } catch (const mqtt::exception& e) {
            std::cerr << "[MQTT WARN] Failed to restore subscription '" << topic
                      << "': " << e.what() << std::endl;
        }
    }
}
