#include <gtest/gtest.h>

#include "../include/EnvConfig.h"

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

namespace {

EnvConfig::LookupFn makeMapLookup(const std::unordered_map<std::string, std::string>& envMap) {
    return [envMap](const std::string& key) -> std::optional<std::string> {
        auto it = envMap.find(key);
        if (it == envMap.end()) {
            return std::nullopt;
        }
        return it->second;
    };
}

class ScopedEnvVar {
public:
    ScopedEnvVar(std::string name, const std::string& value)
        : name_(std::move(name)) {
        if (const char* existing = std::getenv(name_.c_str())) {
            hadPrevious_ = true;
            previousValue_ = existing;
        }
        setEnv(name_, value);
    }

    ~ScopedEnvVar() {
        if (hadPrevious_) {
            setEnv(name_, previousValue_);
        } else {
            unsetEnv(name_);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    static void setEnv(const std::string& name, const std::string& value) {
#if defined(_WIN32)
        _putenv_s(name.c_str(), value.c_str());
#else
        setenv(name.c_str(), value.c_str(), 1);
#endif
    }

    static void unsetEnv(const std::string& name) {
#if defined(_WIN32)
        _putenv_s(name.c_str(), "");
#else
        unsetenv(name.c_str());
#endif
    }

    std::string name_;
    bool hadPrevious_ = false;
    std::string previousValue_;
};

} // namespace

TEST(EnvConfigTest, ReturnsDefaultsWhenEnvironmentIsEmpty) {
    const auto lookup = makeMapLookup({});

    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", lookup), "tcp://localhost:1883");
    EXPECT_EQ(EnvConfig::getMqttClientId("smart_home_app", lookup), "smart_home_app");
    EXPECT_EQ(EnvConfig::getSqliteDbPath("data/smart_home.db", lookup), "data/smart_home.db");
    EXPECT_EQ(EnvConfig::getRulesConfigPath("data/rules.json", lookup), "data/rules.json");
}

TEST(EnvConfigTest, PrefersMqttBrokerUrlAndPrependsTcpSchemeWhenMissing) {
    const auto withScheme = makeMapLookup({
        {"MQTT_BROKER_URL", "  tcp://mosquitto:1883  "},
        {"MQTT_BROKER_HOST", "ignored-host"},
        {"MQTT_BROKER_PORT", "2883"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", withScheme), "tcp://mosquitto:1883");

    const auto withoutScheme = makeMapLookup({
        {"MQTT_BROKER_URL", "mosquitto:1883"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", withoutScheme), "tcp://mosquitto:1883");

    const auto sslScheme = makeMapLookup({
        {"MQTT_BROKER_URL", "ssl://broker.local:8883"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", sslScheme), "ssl://broker.local:8883");
}

TEST(EnvConfigTest, BuildsBrokerUrlFromHostAndPortAndValidatesPort) {
    const auto hostAndPort = makeMapLookup({
        {"MQTT_BROKER_URL", "   "},
        {"MQTT_BROKER_HOST", " mosquitto "},
        {"MQTT_BROKER_PORT", " 1884 "},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", hostAndPort), "tcp://mosquitto:1884");

    const auto hostOnly = makeMapLookup({
        {"MQTT_BROKER_HOST", "mqtt.internal"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", hostOnly), "tcp://mqtt.internal:1883");

    const auto portOnly = makeMapLookup({
        {"MQTT_BROKER_PORT", "1885"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", portOnly), "tcp://localhost:1885");

    const auto invalidPort = makeMapLookup({
        {"MQTT_BROKER_HOST", "mosquitto"},
        {"MQTT_BROKER_PORT", "not_a_port"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", invalidPort), "tcp://mosquitto:1883");

    const auto outOfRangePort = makeMapLookup({
        {"MQTT_BROKER_HOST", "mosquitto"},
        {"MQTT_BROKER_PORT", "70000"},
    });
    EXPECT_EQ(EnvConfig::getMqttBrokerUrl("tcp://localhost:1883", outOfRangePort), "tcp://mosquitto:1883");
}

TEST(EnvConfigTest, ResolvesDataPathsWithDirectOverrideAndDataDirFallback) {
    const auto fromDataDir = makeMapLookup({
        {"DATA_DIR", "/app/data/"},
    });
    EXPECT_EQ(
        std::filesystem::path(EnvConfig::getSqliteDbPath("data/smart_home.db", fromDataDir)),
        std::filesystem::path("/app/data/smart_home.db"));
    EXPECT_EQ(
        std::filesystem::path(EnvConfig::getRulesConfigPath("data/rules.json", fromDataDir)),
        std::filesystem::path("/app/data/rules.json"));

    const auto explicitOverrides = makeMapLookup({
        {"DATA_DIR", "/app/data"},
        {"SQLITE_DB_PATH", " /var/lib/smarthome/custom.db "},
        {"RULES_CONFIG_PATH", " /etc/smarthome/rules.json "},
    });
    EXPECT_EQ(EnvConfig::getSqliteDbPath("data/smart_home.db", explicitOverrides), "/var/lib/smarthome/custom.db");
    EXPECT_EQ(EnvConfig::getRulesConfigPath("data/rules.json", explicitOverrides), "/etc/smarthome/rules.json");

    const auto blankOverridesFallBackToDataDir = makeMapLookup({
        {"DATA_DIR", "/srv/smarthome"},
        {"SQLITE_DB_PATH", "   "},
        {"RULES_CONFIG_PATH", ""},
    });
    EXPECT_EQ(
        std::filesystem::path(EnvConfig::getSqliteDbPath("data/smart_home.db", blankOverridesFallBackToDataDir)),
        std::filesystem::path("/srv/smarthome/smart_home.db"));
    EXPECT_EQ(
        std::filesystem::path(EnvConfig::getRulesConfigPath("data/rules.json", blankOverridesFallBackToDataDir)),
        std::filesystem::path("/srv/smarthome/rules.json"));
}

TEST(EnvConfigTest, ResolvesMqttClientIdAndTrimsWhitespace) {
    const auto custom = makeMapLookup({{"MQTT_CLIENT_ID", "  hub_container_1  "}});
    EXPECT_EQ(EnvConfig::getMqttClientId("smart_home_app", custom), "hub_container_1");

    const auto blank = makeMapLookup({{"MQTT_CLIENT_ID", "   "}});
    EXPECT_EQ(EnvConfig::getMqttClientId("smart_home_app", blank), "smart_home_app");
}

TEST(EnvConfigTest, ReadsRealProcessEnvironmentVariables) {
    ScopedEnvVar brokerGuard("MQTT_BROKER_URL", "tcp://mosquitto-test:1883");
    ScopedEnvVar clientGuard("MQTT_CLIENT_ID", "hub_env_test");
    ScopedEnvVar dbGuard("SQLITE_DB_PATH", "/tmp/smarthome_test.db");
    ScopedEnvVar rulesGuard("RULES_CONFIG_PATH", "/tmp/smarthome_rules.json");

    EXPECT_EQ(EnvConfig::getMqttBrokerUrl(), "tcp://mosquitto-test:1883");
    EXPECT_EQ(EnvConfig::getMqttClientId("smart_home_app"), "hub_env_test");
    EXPECT_EQ(EnvConfig::getSqliteDbPath(), "/tmp/smarthome_test.db");
    EXPECT_EQ(EnvConfig::getRulesConfigPath(), "/tmp/smarthome_rules.json");
}
