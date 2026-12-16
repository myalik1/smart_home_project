#include "../include/SmartHygrometer.h"
#include "../include/HygrometerEmulator.h"
#include "../include/DeviceHeartbeat.h"
#include "../include/GracefulShutdown.h"
#include "../include/MqttMessageSender.h"
#include <chrono>
#include <iostream>

int main() {
    GracefulShutdown::installSignalHandlers();

    MqttMessageSender sender("tcp://localhost:1883", "app_hygro_client");
    SmartHygrometer hygrometer("Hygro1", "H-01", "Hygrometer", "home/hygro1");
    hygrometer.setSender(&sender);

    HygrometerEmulator hygroEmu(&hygrometer, 45.0f);

    {
        GracefulShutdown::ScopedConnectCancelGuard connectGuard(sender);
        sender.connect();
    }
    if (GracefulShutdown::isStopRequested()) {
        sender.disconnect();
        return 0;
    }

    sender.subscribe("home/hygro1/set", [&hygrometer](const std::string&, const std::string& payload) {
        hygrometer.onMessageReceived(payload);
    });

    hygrometer.publishState();

    hygroEmu.start();
    DeviceHeartbeat heartbeat(&hygrometer, std::chrono::seconds(5));
    heartbeat.start();

    std::cout << "[Hygrometer Micro-app] is running. Send SIGINT/SIGTERM to stop...\n";
    GracefulShutdown::waitForShutdown();

    heartbeat.stop();
    hygroEmu.stop();
    sender.disconnect();
    return 0;
}
