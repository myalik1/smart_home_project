#include "../include/EnvConfig.h"

#include <cctype>
#include <cstdlib>
#include <filesystem>

namespace {

std::string trim(const std::string& value) {
    size_t start = 0;
    while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) {
        ++start;
    }
    size_t end = value.size();
    while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
        --end;
    }
    return value.substr(start, end - start);
}

std::optional<std::string> lookupTrimmed(
    const std::string& name,
    const EnvConfig::LookupFn& lookup) {
    if (!lookup) {
        return std::nullopt;
    }
    auto raw = lookup(name);
    if (!raw.has_value()) {
        return std::nullopt;
    }
    std::string cleaned = trim(*raw);
    if (cleaned.empty()) {
        return std::nullopt;
    }
    return cleaned;
}

std::optional<int> parseValidPort(const std::string& rawPort) {
    if (rawPort.empty()) {
        return std::nullopt;
    }
    for (char ch : rawPort) {
        if (!std::isdigit(static_cast<unsigned char>(ch))) {
            return std::nullopt;
        }
    }
    try {
        const long long parsed = std::stoll(rawPort);
        if (parsed < 1 || parsed > 65535) {
            return std::nullopt;
        }
        return static_cast<int>(parsed);
    } catch (...) {
        return std::nullopt;
    }
}

std::string resolveDataFilePath(
    const std::string& envVarName,
    const std::string& fileNameInDataDir,
    const std::string& defaultPath,
    const EnvConfig::LookupFn& lookup) {
    if (auto explicitPath = lookupTrimmed(envVarName, lookup)) {
        return *explicitPath;
    }
    if (auto dataDir = lookupTrimmed("DATA_DIR", lookup)) {
        return (std::filesystem::path(*dataDir) / fileNameInDataDir).lexically_normal().string();
    }
    return defaultPath;
}

} // namespace

std::optional<std::string> EnvConfig::defaultLookup(const std::string& name) {
    const char* value = std::getenv(name.c_str());
    if (value == nullptr) {
        return std::nullopt;
    }
    return std::string(value);
}

std::string EnvConfig::getString(
    const std::string& name,
    const std::string& defaultValue,
    const LookupFn& lookup) {
    if (auto value = lookupTrimmed(name, lookup)) {
        return *value;
    }
    return defaultValue;
}

std::string EnvConfig::getMqttBrokerUrl(
    const std::string& defaultUrl,
    const LookupFn& lookup) {
    if (auto url = lookupTrimmed("MQTT_BROKER_URL", lookup)) {
        if (url->find("://") == std::string::npos) {
            return "tcp://" + *url;
        }
        return *url;
    }

    const auto host = lookupTrimmed("MQTT_BROKER_HOST", lookup);
    const auto portStr = lookupTrimmed("MQTT_BROKER_PORT", lookup);
    if (!host.has_value() && !portStr.has_value()) {
        return defaultUrl;
    }

    const std::string resolvedHost = host.value_or("localhost");
    int resolvedPort = 1883;
    if (portStr.has_value()) {
        if (auto parsedPort = parseValidPort(*portStr)) {
            resolvedPort = *parsedPort;
        }
    }

    return "tcp://" + resolvedHost + ":" + std::to_string(resolvedPort);
}

std::string EnvConfig::getMqttClientId(
    const std::string& defaultClientId,
    const LookupFn& lookup) {
    return getString("MQTT_CLIENT_ID", defaultClientId, lookup);
}

std::string EnvConfig::getSqliteDbPath(
    const std::string& defaultPath,
    const LookupFn& lookup) {
    return resolveDataFilePath("SQLITE_DB_PATH", "smart_home.db", defaultPath, lookup);
}

std::string EnvConfig::getRulesConfigPath(
    const std::string& defaultPath,
    const LookupFn& lookup) {
    return resolveDataFilePath("RULES_CONFIG_PATH", "rules.json", defaultPath, lookup);
}
