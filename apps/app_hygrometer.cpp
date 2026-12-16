#include "../include/SmartHygrometer.h"
#include "../include/HygrometerEmulator.h"
#include "../include/DeviceHeartbeat.h"
#include "../include/EnvConfig.h"
#include "../include/GracefulShutdown.h"
#include "../include/MqttMessageSender.h"
#include <chrono>
#include <iostream>
#include <string>

int main() {
    GracefulShutdown::installSignalHandlers();

    const std::string brokerUrl = EnvConfig::getMqttBrokerUrl();
    const std::string clientId = EnvConfig::getMqttClientId("app_hygro_client");

    MqttMessageSender sender(brokerUrl, clientId);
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

    std::cout << "[Hygrometer Micro-app] is running (MQTT=" << brokerUrl
              << "). Send SIGINT/SIGTERM to stop..." << std::endl;
    GracefulShutdown::waitForShutdown();

    heartbeat.stop();
    hygroEmu.stop();
    sender.disconnect();
    return 0;
}
