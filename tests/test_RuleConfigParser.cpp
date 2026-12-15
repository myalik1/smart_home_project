#include <gtest/gtest.h>

#include "../include/RuleConfigParser.h"
#include "../include/RuleEngine.h"
#include "../include/DeviceManager.h"
#include "../include/SmartLamp.h"
#include "MockMqttClient.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>

class RuleConfigParserTest : public ::testing::Test {
protected:
    MockMqttClient mockClient;
    std::unique_ptr<DeviceManager> deviceManager;
    std::unique_ptr<RuleEngine> ruleEngine;
    RuleConfigParser parser;

    void SetUp() override {
        deviceManager = std::make_unique<DeviceManager>(&mockClient);
        ruleEngine = std::make_unique<RuleEngine>(deviceManager.get());

        auto lamp = std::make_shared<SmartLamp>("Lamp1", "L-01", "Lamp", "home/lamp1");
        deviceManager->registerDevice(lamp);
    }

    void TearDown() override {
        ruleEngine->stop();
        mockClient.clear();
    }
};

TEST_F(RuleConfigParserTest, ParsesPointTimerFromJson) {
    const std::string jsonConfig = R"({
        "rules": [
            {
                "id": "morning_lamp",
                "type": "point",
                "time": "08:30:00",
                "repeatDaily": true,
                "enabled": true,
                "action": {
                    "device": "Lamp1",
                    "command": {"command": "ON", "brightness": 100}
                }
            }
        ]
    })";

    EXPECT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine));
    EXPECT_EQ(parser.getLastLoadedCount(), 1u);
    EXPECT_EQ(ruleEngine->getTimerCount(), 1u);

    auto timer = ruleEngine->getTimer("morning_lamp");
    ASSERT_NE(timer, nullptr);
    EXPECT_EQ(timer->getId(), "morning_lamp");
    EXPECT_TRUE(timer->isEnabled());

    RuleAction act = timer->getAction();
    EXPECT_EQ(act.targetDevice, "Lamp1");
    EXPECT_NE(act.commandJson.find("\"command\":\"ON\""), std::string::npos);
}

TEST_F(RuleConfigParserTest, ParsesTimeWindowIntervalTimerFromJson) {
    const std::string jsonConfig = R"([
        {
            "id": "office_hours_climate",
            "type": "time_window",
            "startTime": "09:00:00",
            "endTime": "18:00:00",
            "repeatDaily": true,
            "maintainState": true,
            "maintainIntervalSeconds": 30,
            "startAction": {
                "device": "Lamp1",
                "command": {"command": "ON"}
            },
            "endAction": {
                "device": "Lamp1",
                "command": {"command": "OFF"}
            }
        }
    ])";

    EXPECT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine));
    EXPECT_EQ(parser.getLastLoadedCount(), 1u);
    EXPECT_EQ(ruleEngine->getTimerCount(), 1u);

    auto timer = ruleEngine->getTimer("office_hours_climate");
    ASSERT_NE(timer, nullptr);

    auto intervalTimer = std::dynamic_pointer_cast<IntervalTimer>(timer);
    ASSERT_NE(intervalTimer, nullptr);
    EXPECT_EQ(intervalTimer->getMode(), IntervalTimer::Mode::TIME_OF_DAY_WINDOW);
}

TEST_F(RuleConfigParserTest, ParsesPeriodicTimerFromJson) {
    const std::string jsonConfig = R"({
        "timers": [
            {
                "id": "periodic_check",
                "type": "periodic",
                "intervalMs": 250,
                "maxTicks": 5,
                "action": {
                    "topic": "home/system/ping",
                    "command": {"command": "PING"}
                }
            }
        ]
    })";

    EXPECT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine));
    EXPECT_EQ(parser.getLastLoadedCount(), 1u);
    EXPECT_EQ(ruleEngine->getTimerCount(), 1u);

    auto timer = ruleEngine->getTimer("periodic_check");
    ASSERT_NE(timer, nullptr);
    EXPECT_EQ(timer->getAction().targetTopic, "home/system/ping");
}

TEST_F(RuleConfigParserTest, HandlesMalformedJsonAndMissingFieldsGracefully) {
    // 1. Broken JSON syntax
    EXPECT_FALSE(parser.loadFromString("{broken json", *ruleEngine));
    EXPECT_FALSE(parser.getLastError().empty());

    // 2. Empty string
    EXPECT_FALSE(parser.loadFromString("", *ruleEngine));

    // 3. Invalid root type (e.g. number)
    EXPECT_FALSE(parser.loadFromString("12345", *ruleEngine));

    // 4. Object without rules array
    EXPECT_FALSE(parser.loadFromString(R"({"unrelated": 1})", *ruleEngine));
}

TEST_F(RuleConfigParserTest, ExportToJsonAndFileRoundTrip) {
    auto t0 = std::chrono::system_clock::now();
    ruleEngine->addPointTimer("timer1", t0 + std::chrono::seconds(10), RuleAction("Lamp1", R"({"command":"ON"})"));

    std::string exported = parser.exportToJson(*ruleEngine);
    EXPECT_NE(exported.find("timer1"), std::string::npos);
    EXPECT_NE(exported.find("Lamp1"), std::string::npos);

    std::string tmpFile = "test_rules_temp.json";
    EXPECT_TRUE(parser.saveToFile(tmpFile, *ruleEngine));

    RuleEngine newEngine(deviceManager.get());
    EXPECT_TRUE(parser.loadFromFile(tmpFile, newEngine));
    EXPECT_EQ(newEngine.getTimerCount(), 1u);
    EXPECT_TRUE(newEngine.hasTimer("timer1"));

    std::error_code ec;
    std::filesystem::remove(tmpFile, ec);
}

TEST_F(RuleConfigParserTest, ExportPreservesDynamicTimerValuesWithoutHardcoding) {
    // 1. Time of day point timer
    ruleEngine->addTimeOfDayTimer("tod_timer", 14, 30, 45,
                                  RuleAction("Lamp1", R"({"command":"ON"})"), true);

    // 2. Time window with distinct startAction and endAction
    ruleEngine->addTimeOfDayIntervalTimer("window_timer",
                                          10, 15, 20, 19, 45, 50,
                                          RuleAction("Lamp1", R"({"command":"ON"})"),
                                          RuleAction("Lamp1", R"({"command":"OFF"})"),
                                          true, true, std::chrono::seconds(45));

    // 3. Periodic timer with custom interval and maxTicks
    ruleEngine->addPeriodicTimer("periodic_timer",
                                 std::chrono::milliseconds(350),
                                 RuleAction("Lamp1", R"({"command":"PING"})"),
                                 7);

    std::string exportedJson = parser.exportToJson(*ruleEngine);
    auto root = nlohmann::json::parse(exportedJson);
    ASSERT_TRUE(root.contains("rules"));
    ASSERT_EQ(root["rules"].size(), 3u);

    // Verify round-trip into clean engine
    RuleEngine roundTripEngine(deviceManager.get());
    EXPECT_TRUE(parser.loadFromString(exportedJson, roundTripEngine));
    EXPECT_EQ(roundTripEngine.getTimerCount(), 3u);

    auto windowTimer = std::dynamic_pointer_cast<IntervalTimer>(roundTripEngine.getTimer("window_timer"));
    ASSERT_NE(windowTimer, nullptr);
    EXPECT_EQ(windowTimer->getStartHour(), 10);
    EXPECT_EQ(windowTimer->getStartMin(), 15);
    EXPECT_EQ(windowTimer->getStartSec(), 20);
    EXPECT_EQ(windowTimer->getEndHour(), 19);
    EXPECT_EQ(windowTimer->getEndMin(), 45);
    EXPECT_EQ(windowTimer->getEndSec(), 50);
    EXPECT_EQ(windowTimer->getStartAction().commandJson, R"({"command":"ON"})");
    EXPECT_EQ(windowTimer->getEndAction().commandJson, R"({"command":"OFF"})");
    EXPECT_TRUE(windowTimer->isMaintainState());
    EXPECT_EQ(windowTimer->getMaintainInterval().count(), 45);

    auto periodic = std::dynamic_pointer_cast<IntervalTimer>(roundTripEngine.getTimer("periodic_timer"));
    ASSERT_NE(periodic, nullptr);
    EXPECT_EQ(periodic->getPeriodicInterval().count(), 350);
    EXPECT_EQ(periodic->getMaxTicks(), 7u);
}

TEST_F(RuleConfigParserTest, GracefullyHandlesInvalidTypesInsideRuleObjects) {
    const std::string badTypesJson = R"({
        "rules": [
            {
                "id": "bad_ts_string",
                "type": "point_absolute",
                "timestamp": "this_is_not_a_number",
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            },
            {
                "id": "bad_start_time_number",
                "type": "time_window",
                "startTime": 12345,
                "endTime": "18:00:00",
                "startAction": {"device": "Lamp1", "command": {"command": "ON"}},
                "endAction": {"device": "Lamp1", "command": {"command": "OFF"}}
            },
            {
                "id": "good_timer",
                "type": "point",
                "time": "12:00:00",
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })";

    EXPECT_NO_THROW({
        bool ok = parser.loadFromString(badTypesJson, *ruleEngine);
        EXPECT_TRUE(ok);
    });

    // Only good_timer should be loaded, bad ones safely skipped
    EXPECT_EQ(parser.getLastLoadedCount(), 1u);
    EXPECT_TRUE(ruleEngine->hasTimer("good_timer"));
    EXPECT_FALSE(ruleEngine->hasTimer("bad_ts_string"));
    EXPECT_FALSE(ruleEngine->hasTimer("bad_start_time_number"));
}

TEST_F(RuleConfigParserTest, ParsesTimeWindowWithFallbackActionAsStartAction) {
    const std::string jsonConfig = R"({
        "rules": [
            {
                "id": "window_fallback_start",
                "type": "time_window",
                "startTime": "08:00:00",
                "endTime": "20:00:00",
                "action": {"device": "Lamp1", "command": {"command": "ON"}},
                "endAction": {"device": "Lamp1", "command": {"command": "OFF"}}
            }
        ]
    })";

    ASSERT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine)) << parser.getLastError();
    EXPECT_EQ(parser.getLastLoadedCount(), 1u);

    auto interval = std::dynamic_pointer_cast<IntervalTimer>(ruleEngine->getTimer("window_fallback_start"));
    ASSERT_NE(interval, nullptr);
    EXPECT_EQ(interval->getStartAction().targetDevice, "Lamp1");
    EXPECT_NE(interval->getStartAction().commandJson.find("\"ON\""), std::string::npos);
    EXPECT_NE(interval->getEndAction().commandJson.find("\"OFF\""), std::string::npos);
}

TEST_F(RuleConfigParserTest, PrefersExplicitStartActionOverFallbackActionInTimeWindow) {
    const std::string jsonConfig = R"({
        "rules": [
            {
                "id": "window_explicit_start",
                "type": "time_window",
                "startTime": "08:00:00",
                "endTime": "20:00:00",
                "startAction": {"device": "Lamp1", "command": {"command": "SET_BRIGHTNESS", "value": 80}},
                "action": {"device": "Lamp1", "command": {"command": "ON"}},
                "endAction": {"device": "Lamp1", "command": {"command": "OFF"}}
            }
        ]
    })";

    ASSERT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine)) << parser.getLastError();
    auto interval = std::dynamic_pointer_cast<IntervalTimer>(ruleEngine->getTimer("window_explicit_start"));
    ASSERT_NE(interval, nullptr);
    EXPECT_NE(interval->getStartAction().commandJson.find("SET_BRIGHTNESS"), std::string::npos);
}

TEST_F(RuleConfigParserTest, ParsesPeriodicRuleWithIntervalSecondsAndMaxTicks) {
    const std::string jsonConfig = R"({
        "rules": [
            {
                "id": "periodic_sec_rule",
                "type": "periodic",
                "intervalSeconds": 30,
                "maxTicks": 4,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })";

    ASSERT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine)) << parser.getLastError();
    auto interval = std::dynamic_pointer_cast<IntervalTimer>(ruleEngine->getTimer("periodic_sec_rule"));
    ASSERT_NE(interval, nullptr);
    EXPECT_EQ(interval->getPeriodicInterval().count(), 30000);
    EXPECT_EQ(interval->getMaxTicks(), 4u);
}

TEST_F(RuleConfigParserTest, SkipsPeriodicRulesWithNonPositiveIntervalsOrNegativeMaxTicks) {
    const std::string jsonConfig = R"({
        "rules": [
            {
                "id": "zero_interval_ms",
                "type": "periodic",
                "intervalMs": 0,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            },
            {
                "id": "neg_interval_ms",
                "type": "periodic",
                "intervalMs": -100,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            },
            {
                "id": "zero_interval_sec",
                "type": "periodic",
                "intervalSeconds": 0,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            },
            {
                "id": "neg_max_ticks",
                "type": "periodic",
                "intervalMs": 100,
                "maxTicks": -1,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })";

    EXPECT_TRUE(parser.loadFromString(jsonConfig, *ruleEngine));
    EXPECT_EQ(parser.getLastLoadedCount(), 0u);
    EXPECT_EQ(ruleEngine->getTimerCount(), 0u);
}

TEST_F(RuleConfigParserTest, ReloadFromStringAtomicallyReplacesTimersAndPreservesOnInvalidJson) {
    const std::string initialJson = R"({
        "rules": [
            {
                "id": "r_initial",
                "type": "periodic",
                "intervalMs": 100,
                "maxTicks": 2,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })";
    ASSERT_TRUE(parser.loadFromString(initialJson, *ruleEngine));
    EXPECT_EQ(ruleEngine->getTimerCount(), 1u);

    // Partial or malformed JSON must NOT wipe existing active timers
    EXPECT_FALSE(parser.reloadFromString("{broken json", *ruleEngine));
    EXPECT_FALSE(parser.getLastError().empty());
    EXPECT_EQ(ruleEngine->getTimerCount(), 1u);
    EXPECT_TRUE(ruleEngine->hasTimer("r_initial"));

    // Valid reload atomically replaces timers and rebinds callbacks to live RuleEngine
    const std::string updatedJson = R"({
        "rules": [
            {
                "id": "r_new_active",
                "type": "periodic",
                "intervalMs": 100,
                "maxTicks": 1,
                "action": {"device": "Lamp1", "command": {"command": "OFF"}}
            },
            {
                "id": "r_new_disabled",
                "type": "periodic",
                "intervalMs": 100,
                "enabled": false,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })";
    ASSERT_TRUE(parser.reloadFromString(updatedJson, *ruleEngine)) << parser.getLastError();
    EXPECT_EQ(ruleEngine->getTimerCount(), 2u);
    EXPECT_FALSE(ruleEngine->hasTimer("r_initial"));
    EXPECT_TRUE(ruleEngine->hasTimer("r_new_active"));
    ASSERT_NE(ruleEngine->getTimer("r_new_disabled"), nullptr);
    EXPECT_FALSE(ruleEngine->getTimer("r_new_disabled")->isEnabled());

    const auto t0 = std::chrono::system_clock::now();
    ruleEngine->tick(t0);
    ruleEngine->tick(t0 + std::chrono::milliseconds(100));
    ASSERT_EQ(mockClient.sentMessages.size(), 1u);
    EXPECT_EQ(mockClient.sentMessages[0].topic, "home/lamp1/set");
    EXPECT_EQ(mockClient.sentMessages[0].payload, R"({"command":"OFF"})");
}

TEST_F(RuleConfigParserTest, RuleFileReloaderDetectsCreationModificationPartialWriteAndDeletion) {
    struct TempRulesFile {
        std::filesystem::path path;
        ~TempRulesFile() {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    };

    const auto uniqueTicks = std::chrono::steady_clock::now().time_since_epoch().count();
    TempRulesFile tempFile{
        std::filesystem::temp_directory_path() /
        ("smart_home_hot_reload_" + std::to_string(uniqueTicks) + ".json")
    };
    {
        std::error_code ec;
        std::filesystem::remove(tempFile.path, ec);
    }

    auto writeFile = [&](const std::string& content, int bumpSeconds) {
        std::ofstream out(tempFile.path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out << content;
        out.close();

        std::error_code ec;
        const auto mtime = std::filesystem::last_write_time(tempFile.path, ec);
        if (!ec && bumpSeconds != 0) {
            std::filesystem::last_write_time(
                tempFile.path, mtime + std::chrono::seconds(bumpSeconds), ec);
        }
    };

    RuleFileReloader reloader(tempFile.path.string());

    // 1. Starts cleanly when rules file does not exist yet
    EXPECT_TRUE(reloader.loadInitial(*ruleEngine));
    EXPECT_FALSE(reloader.hasTrackedFile());
    EXPECT_EQ(ruleEngine->getTimerCount(), 0u);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::UNCHANGED);

    // 2. File creation triggers hot-reload and routes new rule actions
    writeFile(R"({
        "rules": [
            {
                "id": "hot_rule_1",
                "type": "periodic",
                "intervalMs": 50,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })", 2);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::RELOADED);
    EXPECT_EQ(reloader.getLastLoadedCount(), 1u);
    EXPECT_TRUE(ruleEngine->hasTimer("hot_rule_1"));
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::UNCHANGED);

    const auto t0 = std::chrono::system_clock::now();
    ruleEngine->tick(t0);
    ruleEngine->tick(t0 + std::chrono::milliseconds(50));
    ASSERT_EQ(mockClient.sentMessages.size(), 1u);
    EXPECT_EQ(mockClient.sentMessages[0].payload, R"({"command":"ON"})");
    mockClient.clear();

    // 3. Partial/broken write logs error and preserves working hot_rule_1, then recovers when complete
    writeFile("{ \"rules\": [", 4);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::ERROR);
    EXPECT_FALSE(reloader.getLastError().empty());
    EXPECT_TRUE(ruleEngine->hasTimer("hot_rule_1"));

    // Completing the write with hot_rule_1 disabled + hot_rule_2 active replaces cleanly
    writeFile(R"({
        "rules": [
            {
                "id": "hot_rule_1",
                "type": "periodic",
                "intervalMs": 50,
                "enabled": false,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            },
            {
                "id": "hot_rule_2",
                "type": "periodic",
                "intervalMs": 50,
                "action": {"device": "Lamp1", "command": {"command": "OFF"}}
            }
        ]
    })", 6);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::RELOADED);
    EXPECT_EQ(reloader.getLastLoadedCount(), 2u);

    const auto t1 = t0 + std::chrono::seconds(1);
    ruleEngine->tick(t1);
    ruleEngine->tick(t1 + std::chrono::milliseconds(50));
    ASSERT_EQ(mockClient.sentMessages.size(), 1u);
    EXPECT_EQ(mockClient.sentMessages[0].payload, R"({"command":"OFF"})");

    // 4. Deleting the file clears active timers
    std::error_code rmEc;
    ASSERT_TRUE(std::filesystem::remove(tempFile.path, rmEc));
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::CLEARED);
    EXPECT_EQ(ruleEngine->getTimerCount(), 0u);
    EXPECT_FALSE(reloader.hasTrackedFile());
}

TEST_F(RuleConfigParserTest, RuleFileReloaderStopsSpammingAfterThreeConsecutiveErrorsOnSameSnapshot) {
    struct TempRulesFile {
        std::filesystem::path path;
        ~TempRulesFile() {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    };

    const auto uniqueTicks = std::chrono::steady_clock::now().time_since_epoch().count();
    TempRulesFile tempFile{
        std::filesystem::temp_directory_path() /
        ("smart_home_antispam_" + std::to_string(uniqueTicks) + ".json")
    };

    auto writeFile = [&](const std::string& content, int bumpSeconds) {
        std::ofstream out(tempFile.path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out << content;
        out.close();

        std::error_code ec;
        const auto mtime = std::filesystem::last_write_time(tempFile.path, ec);
        if (!ec && bumpSeconds != 0) {
            std::filesystem::last_write_time(
                tempFile.path, mtime + std::chrono::seconds(bumpSeconds), ec);
        }
    };

    writeFile(R"({
        "rules": [
            {
                "id": "initial_keep",
                "type": "periodic",
                "intervalMs": 100,
                "action": {"device": "Lamp1", "command": {"command": "ON"}}
            }
        ]
    })", 0);

    RuleFileReloader reloader(tempFile.path.string());
    ASSERT_TRUE(reloader.loadInitial(*ruleEngine));
    ASSERT_TRUE(ruleEngine->hasTimer("initial_keep"));

    // Overwrite with malformed JSON and call checkAndReloadIfModified 4 times without touching file
    writeFile("{ broken json", 2);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::ERROR);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::ERROR);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::ERROR);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::UNCHANGED);
    EXPECT_TRUE(ruleEngine->hasTimer("initial_keep"));

    // Next valid change recovers cleanly
    writeFile(R"({
        "rules": [
            {
                "id": "recovered_rule",
                "type": "periodic",
                "intervalMs": 100,
                "action": {"device": "Lamp1", "command": {"command": "OFF"}}
            }
        ]
    })", 4);
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::RELOADED);
    EXPECT_FALSE(ruleEngine->hasTimer("initial_keep"));
    EXPECT_TRUE(ruleEngine->hasTimer("recovered_rule"));
}

TEST_F(RuleConfigParserTest, RuleFileReloaderForceFlagReloadsEvenWhenMetadataUnchanged) {
    struct TempRulesFile {
        std::filesystem::path path;
        ~TempRulesFile() {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    };

    const auto uniqueTicks = std::chrono::steady_clock::now().time_since_epoch().count();
    TempRulesFile tempFile{
        std::filesystem::temp_directory_path() /
        ("smart_home_force_reload_" + std::to_string(uniqueTicks) + ".json")
    };

    {
        std::ofstream out(tempFile.path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out << R"({
            "rules": [
                {
                    "id": "force_rule",
                    "type": "periodic",
                    "intervalMs": 100,
                    "action": {"device": "Lamp1", "command": {"command": "ON"}}
                }
            ]
        })";
    }

    RuleFileReloader reloader(tempFile.path.string());
    ASSERT_TRUE(reloader.loadInitial(*ruleEngine));
    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine), RuleFileReloader::ReloadResult::UNCHANGED);

    EXPECT_EQ(reloader.checkAndReloadIfModified(*ruleEngine, true), RuleFileReloader::ReloadResult::RELOADED);
    EXPECT_EQ(reloader.getLastLoadedCount(), 1u);
    EXPECT_TRUE(ruleEngine->hasTimer("force_rule"));
}
