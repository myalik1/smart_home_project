#include <gtest/gtest.h>
#include "../include/SmartThermostat.h"
#include "../include/json.hpp"
#include "MockMessageSender.h"

using json = nlohmann::json;

class SmartThermostatTest : public ::testing::Test {
protected:
    SmartThermostat* thermostat;
    MockMessageSender mockSender;

    void SetUp() override {
        thermostat = new SmartThermostat("Therm1", "T-01", "Thermostat", "home/therm1");
        thermostat->setSender(&mockSender);
    }

    void TearDown() override {
        delete thermostat;
    }
};

TEST_F(SmartThermostatTest, ChangesModeAndTemperature) {
    thermostat->onMessageReceived(R"({"command": "SET_MODE", "mode": "HEAT"})");
    json modeResult = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(modeResult["mode"], "HEAT");

    json radCmd = json::parse(mockSender.topicMessages["home/radiator1/set"]);
    EXPECT_EQ(radCmd["command"], "SET_VALVE_LEVEL");
    EXPECT_EQ(radCmd["value"], 100);

    thermostat->onMessageReceived(R"({"command": "SET_TEMPERATURE", "value": 25.5})");
    json tempResult = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(tempResult["targetTemperature"], 25.5f);
}

TEST_F(SmartThermostatTest, ClampsTemperature) {
    thermostat->onMessageReceived(R"({"command": "SET_TEMPERATURE", "value": 50.0})");
    json result = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(result["targetTemperature"], 35.0f);
}

TEST_F(SmartThermostatTest, IgnoresInvalidMode) {
    thermostat->onMessageReceived(R"({"command": "SET_MODE", "mode": "FROST"})");
    EXPECT_TRUE(mockSender.lastMessage.empty());
}

TEST_F(SmartThermostatTest, UpdatesCurrentTemperature) {
    thermostat->onMessageReceived(R"({"command": "UPDATE_CURRENT_TEMP", "value": 24.5})");
    json result = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(result["currentTemperature"], 24.5f);
}

TEST_F(SmartThermostatTest, IgnoresInvalidJson) {
    thermostat->onMessageReceived("invalid_json");
    EXPECT_TRUE(mockSender.lastMessage.empty());
}

TEST_F(SmartThermostatTest, AdvancesPastDotSevenFloatPrecisionBoundary) {
    thermostat->updateCurrentTemperature(20.7f);
    EXPECT_FLOAT_EQ(thermostat->getCurrentTemperature(), 20.7f);

    mockSender.topicMessages.clear();
    thermostat->updateCurrentTemperature(20.815f);
    EXPECT_FLOAT_EQ(thermostat->getCurrentTemperature(), 20.8f);
    ASSERT_TRUE(mockSender.topicMessages.count("home/therm1") > 0);
    json published = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_NEAR(published["currentTemperature"].get<float>(), 20.8f, 0.01f);
}

TEST_F(SmartThermostatTest, PublishesIsOnConsistentWithMode) {
    thermostat->publishState();
    json initialState = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(initialState["mode"], "OFF");
    EXPECT_FALSE(initialState["isOn"].get<bool>());

    thermostat->onMessageReceived(R"({"command": "SET_MODE", "mode": "HEAT"})");
    json heatState = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(heatState["mode"], "HEAT");
    EXPECT_TRUE(heatState["isOn"].get<bool>());

    thermostat->onMessageReceived(R"({"command": "SET_MODE", "mode": "COOL"})");
    json coolState = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(coolState["mode"], "COOL");
    EXPECT_TRUE(coolState["isOn"].get<bool>());

    thermostat->onMessageReceived(R"({"command": "SET_MODE", "mode": "OFF"})");
    json offState = json::parse(mockSender.topicMessages["home/therm1"]);
    EXPECT_EQ(offState["mode"], "OFF");
    EXPECT_FALSE(offState["isOn"].get<bool>());
}
