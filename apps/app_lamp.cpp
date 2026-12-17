#include "../include/SmartLamp.h"
#include "../include/DeviceHeartbeat.h"
#include "../include/GracefulShutdown.h"
#include "../include/MqttMessageSender.h"
#include <chrono>
#include <iostream>

int main() {
    GracefulShutdown::installSignalHandlers();

    MqttMessageSender sender("tcp://localhost:1883", "app_lamp_client");
    SmartLamp lamp("Lamp1", "L-01", "Lamp", "home/lamp1");
    lamp.setSender(&sender);

    {
        GracefulShutdown::ScopedConnectCancelGuard connectGuard(sender);
        sender.connect();
    }
    if (GracefulShutdown::isStopRequested()) {
        sender.disconnect();
        return 0;
    }

    sender.subscribe("home/lamp1/set", [&lamp](const std::string&, const std::string& payload) {
        lamp.onMessageReceived(payload);
    });

    lamp.publishState();

    DeviceHeartbeat heartbeat(&lamp, std::chrono::seconds(5));
    heartbeat.start();

    std::cout << "[Smart Lamp Micro-app] is running. Send SIGINT/SIGTERM to stop...\n";
    GracefulShutdown::waitForShutdown();

    heartbeat.stop();
    sender.disconnect();
    return 0;
}
