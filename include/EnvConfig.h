#pragma once

#include <functional>
#include <optional>
#include <string>

/**
 * @brief Environment-variable configuration helpers for C++ backend processes.
 *
 * Broker resolution priority:
 *   1. MQTT_BROKER_URL (prepends "tcp://" if scheme is omitted)
 *   2. MQTT_BROKER_HOST / MQTT_BROKER_PORT (defaults: localhost / 1883)
 *   3. Provided defaultUrl
 *
 * Data path resolution priority:
 *   1. SQLITE_DB_PATH / RULES_CONFIG_PATH
 *   2. DATA_DIR + "/smart_home.db" or "/rules.json"
 *   3. Provided defaultPath
 */
class EnvConfig {
public:
    using LookupFn = std::function<std::optional<std::string>(const std::string&)>;

    static std::optional<std::string> defaultLookup(const std::string& name);

    static std::string getString(
        const std::string& name,
        const std::string& defaultValue,
        const LookupFn& lookup = defaultLookup);

    static std::string getMqttBrokerUrl(
        const std::string& defaultUrl = "tcp://localhost:1883",
        const LookupFn& lookup = defaultLookup);

    static std::string getMqttClientId(
        const std::string& defaultClientId,
        const LookupFn& lookup = defaultLookup);

    static std::string getSqliteDbPath(
        const std::string& defaultPath = "data/smart_home.db",
        const LookupFn& lookup = defaultLookup);

    static std::string getRulesConfigPath(
        const std::string& defaultPath = "data/rules.json",
        const LookupFn& lookup = defaultLookup);
};
