#include "../include/SmartThermostat.h"
#include "../include/ThermostatEmulator.h"
#include "../include/DeviceHeartbeat.h"
#include "../include/GracefulShutdown.h"
#include "../include/MqttMessageSender.h"
#include <chrono>
#include <iostream>

int main() {
    GracefulShutdown::installSignalHandlers();

    MqttMessageSender sender("tcp://localhost:1883", "app_thermostat_client");

    SmartThermostat thermostat("Therm1", "T-01", "Thermostat", "home/therm1", "home/radiator1/set");
    thermostat.setSender(&sender);

    ThermostatEmulator thermoEmu(&thermostat, 16.0f);

    {
        GracefulShutdown::ScopedConnectCancelGuard connectGuard(sender);
        sender.connect();
    }
    if (GracefulShutdown::isStopRequested()) {
        sender.disconnect();
        return 0;
    }

    sender.subscribe("home/therm1/set", [&thermostat](const std::string&, const std::string& payload) {
        thermostat.onMessageReceived(payload);
    });

    sender.subscribe("home/radiator1", [&thermostat](const std::string&, const std::string& payload) {
        thermostat.onMessageReceived(payload);
    });

    thermostat.publishState();

    thermoEmu.start();
    DeviceHeartbeat heartbeat(&thermostat, std::chrono::seconds(5));
    heartbeat.start();

    std::cout << "[Thermostat Micro-app] is running. Send SIGINT/SIGTERM to stop...\n";
    GracefulShutdown::waitForShutdown();

    heartbeat.stop();
    thermoEmu.stop();
    sender.disconnect();
    return 0;
}
