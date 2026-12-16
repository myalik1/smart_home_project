#include "../include/SmartRadiator.h"
#include "../include/RadiatorEmulator.h"
#include "../include/DeviceHeartbeat.h"
#include "../include/GracefulShutdown.h"
#include "../include/MqttMessageSender.h"
#include <chrono>
#include <iostream>

int main() {
    GracefulShutdown::installSignalHandlers();

    MqttMessageSender sender("tcp://localhost:1883", "app_radiator_client");
    SmartRadiator radiator("Rad1", "R-01", "Radiator", "home/radiator1");
    radiator.setSender(&sender);

    RadiatorEmulator radEmu(&radiator, 10);

    {
        GracefulShutdown::ScopedConnectCancelGuard connectGuard(sender);
        sender.connect();
    }
    if (GracefulShutdown::isStopRequested()) {
        sender.disconnect();
        return 0;
    }

    sender.subscribe("home/radiator1/set", [&radiator](const std::string&, const std::string& payload) {
        radiator.onMessageReceived(payload);
    });

    radiator.publishState();

    radEmu.start();
    DeviceHeartbeat heartbeat(&radiator, std::chrono::seconds(5));
    heartbeat.start();

    std::cout << "[Radiator Micro-app] is running. Send SIGINT/SIGTERM to stop...\n";
    GracefulShutdown::waitForShutdown();

    heartbeat.stop();
    radEmu.stop();
    sender.disconnect();
    return 0;
}
