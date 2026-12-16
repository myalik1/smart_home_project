#include "include/DeviceManager.h"
#include "include/GracefulShutdown.h"
#include "include/MqttMessageSender.h"
#include "include/RuleConfigParser.h"
#include "include/RuleEngine.h"
#include "include/SQLiteStorage.h"
#include "include/EnvConfig.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

int main() {
    GracefulShutdown::installSignalHandlers();

    const std::string BROKER = EnvConfig::getMqttBrokerUrl();
    const std::string CLIENT_ID = EnvConfig::getMqttClientId("smart_home_app");
    const std::string DB_PATH = EnvConfig::getSqliteDbPath();
    const std::string RULES_PATH = EnvConfig::getRulesConfigPath();
    const std::string WILDCARD_TOPIC = "home/#";
    const std::string RULES_RELOAD_TOPIC = "home/system/rules/reload";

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

    std::atomic<bool> rulesReloadRequested{false};
    MqttMessageSender sender(BROKER, CLIENT_ID);
    DeviceManager manager(&sender);

    if (!manager.attachStorage(storage)) {
        std::cerr << "[Hub ERROR] Failed to initialize telemetry schema in '"
                  << DB_PATH << "': " << storage->getLastError() << std::endl;
        storage->close();
        return 1;
    }

    try {
        GracefulShutdown::ScopedConnectCancelGuard connectGuard(sender);
        sender.connect();
    } catch (const std::exception& e) {
        std::cerr << "[Hub ERROR] MQTT connection failed (" << BROKER
                  << "): " << e.what() << std::endl;
        storage->close();
        return 1;
    }

    if (GracefulShutdown::isStopRequested()) {
        sender.disconnect();
        storage->close();
        return 0;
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

    sender.subscribe(RULES_RELOAD_TOPIC, [&rulesReloadRequested](const std::string&, const std::string&) {
        rulesReloadRequested.store(true);
    });

    RuleFileReloader rulesReloader(RULES_PATH);
    if (rulesReloader.loadInitial(ruleEngine)) {
        if (rulesReloader.hasTrackedFile()) {
            std::cout << "[Hub] Loaded " << rulesReloader.getLastLoadedCount()
                      << " rule(s) from '" << RULES_PATH << "'" << std::endl;
        } else {
            std::cout << "[Hub] Rules file '" << RULES_PATH
                      << "' not found; starting with 0 rules (watching for creation)" << std::endl;
        }
    } else {
        std::cerr << "[Hub WARN] " << rulesReloader.getLastError()
                  << " (continuing with 0 rules)" << std::endl;
    }

    ruleEngine.start(std::chrono::milliseconds(500));

    std::cout << "[SmartHomeApp Hub] Started."
            << " ClientId=" << CLIENT_ID
            << ", MQTT=" << BROKER
            << ", Subscription=" << WILDCARD_TOPIC
            << ", ReloadTopic=" << RULES_RELOAD_TOPIC
            << ", DB=" << DB_PATH
            << ", RulesFile=" << RULES_PATH
            << ", Rules=" << ruleEngine.getTimerCount()
            << " (Ctrl+C to exit)" << std::endl;

    auto lastRulesCheck = std::chrono::steady_clock::now();
    constexpr auto kRulesPollInterval = std::chrono::seconds(1);

    while (!GracefulShutdown::isStopRequested()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        const bool forceReload = rulesReloadRequested.exchange(false);
        const auto now = std::chrono::steady_clock::now();
        if (!forceReload && (now - lastRulesCheck) < kRulesPollInterval) {
            continue;
        }
        lastRulesCheck = now;

        const auto reloadResult = rulesReloader.checkAndReloadIfModified(ruleEngine, forceReload);
        if (reloadResult == RuleFileReloader::ReloadResult::RELOADED) {
            std::cout << "[Hub] Hot-reloaded " << rulesReloader.getLastLoadedCount()
                      << " rule(s) from '" << RULES_PATH << "'" << std::endl;
        } else if (reloadResult == RuleFileReloader::ReloadResult::CLEARED) {
            std::cout << "[Hub] Rules file '" << RULES_PATH
                      << "' removed; active rules cleared" << std::endl;
        } else if (reloadResult == RuleFileReloader::ReloadResult::ERROR) {
            std::cerr << "[Hub WARN] Hot-reload failed for '" << RULES_PATH
                      << "': " << rulesReloader.getLastError()
                      << " (keeping " << ruleEngine.getTimerCount() << " active rule(s))" << std::endl;
        }
    }

    std::cout << "\n[SmartHomeApp Hub] Shutting down..." << std::endl;
    ruleEngine.stop();
    sender.disconnect();
    storage->close();
    return 0;
}
