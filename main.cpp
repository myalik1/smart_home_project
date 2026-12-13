#include "include/DeviceManager.h"
#include "include/MqttMessageSender.h"
#include "include/RuleConfigParser.h"
#include "include/RuleEngine.h"
#include "include/SQLiteStorage.h"

#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

namespace {

volatile std::sig_atomic_t g_stopRequested = 0;

void handleSignal(int /*signal*/) {
    g_stopRequested = 1;
}

} // namespace

int main() {
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    const std::string BROKER = "tcp://localhost:1883";
    const std::string CLIENT_ID = "smart_home_app";
    const std::string DB_PATH = "data/smart_home.db";
    const std::string RULES_PATH = "data/rules.json";
    const std::string WILDCARD_TOPIC = "home/#";

    const std::filesystem::path dbParent = std::filesystem::path(DB_PATH).parent_path();
    if (!dbParent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(dbParent, ec);
        if (ec) {
            std::cerr << "[Hub ERROR] Failed to create database directory '"
                      << dbParent.string() << "': " << ec.message() << std::endl;
            return 1;
        }
    }

    auto storage = std::make_shared<SQLiteStorage>();
    if (!storage->open(DB_PATH)) {
        std::cerr << "[Hub ERROR] Failed to open SQLite database '" << DB_PATH
                  << "': " << storage->getLastError() << std::endl;
        return 1;
    }

    MqttMessageSender sender(BROKER, CLIENT_ID);
    DeviceManager manager(&sender);

    if (!manager.attachStorage(storage)) {
        std::cerr << "[Hub ERROR] Failed to initialize telemetry schema in '"
                  << DB_PATH << "': " << storage->getLastError() << std::endl;
        storage->close();
        return 1;
    }

    try {
        sender.connect();
    } catch (const std::exception& e) {
        std::cerr << "[Hub ERROR] MQTT connection failed (" << BROKER
                  << "): " << e.what() << std::endl;
        storage->close();
        return 1;
    }

    // Subscribe after connecting so MQTT broker subscriptions activate immediately,
    // without instantiating local SmartDevice objects.
    manager.enableWildcardCollection(WILDCARD_TOPIC);
    manager.registerExternalDevice("Lamp1", "home/lamp1");
    manager.registerExternalDevice("Plug1", "home/plug1");
    manager.registerExternalDevice("Rad1", "home/radiator1");
    manager.registerExternalDevice("Therm1", "home/therm1");
    manager.registerExternalDevice("Hygro1", "home/hygro1");

    RuleEngine ruleEngine(&manager);
    ruleEngine.onActionExecuted([](const std::string& timerId, const RuleAction& action) {
        const std::string target = !action.targetDevice.empty()
            ? action.targetDevice
            : action.targetTopic;
        std::cout << "[RuleEngine] Executed '" << timerId << "' -> "
                  << target << ": " << action.commandJson << std::endl;
    });

    RuleConfigParser parser;
    std::error_code rulesEc;
    if (std::filesystem::exists(RULES_PATH, rulesEc)) {
        if (parser.loadFromFile(RULES_PATH, ruleEngine)) {
            std::cout << "[Hub] Loaded " << parser.getLastLoadedCount()
                      << " rule(s) from '" << RULES_PATH << "'" << std::endl;
        } else {
            std::cerr << "[Hub WARN] Failed to load rules from '" << RULES_PATH
                      << "': " << parser.getLastError()
                      << " (continuing with 0 rules)" << std::endl;
        }
    } else if (rulesEc) {
        std::cerr << "[Hub WARN] Failed to check rules file '" << RULES_PATH
                  << "': " << rulesEc.message()
                  << " (continuing with 0 rules)" << std::endl;
    } else {
        std::cout << "[Hub] Rules file '" << RULES_PATH
                  << "' not found; starting with 0 rules" << std::endl;
    }

    ruleEngine.start(std::chrono::milliseconds(500));

    std::cout << "[SmartHomeApp Hub] Started."
              << " MQTT=" << BROKER
              << ", Subscription=" << WILDCARD_TOPIC
              << ", DB=" << DB_PATH
              << ", Rules=" << ruleEngine.getTimerCount()
              << " (Ctrl+C to exit)" << std::endl;

    while (!g_stopRequested) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    std::cout << "\n[SmartHomeApp Hub] Shutting down..." << std::endl;
    ruleEngine.stop();
    sender.disconnect();
    storage->close();
    return 0;
}
