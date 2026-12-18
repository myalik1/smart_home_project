#include "../include/SmartPlug.h"
#include "../include/PlugEmulator.h"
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
    const std::string clientId = EnvConfig::getMqttClientId("app_plug_client");

    MqttMessageSender sender(brokerUrl, clientId);
    SmartPlug plug("Plug1", "P-01", "Plug", "home/plug1");
    plug.setSender(&sender);

    PlugEmulator plgEmu(&plug);

    {
        GracefulShutdown::ScopedConnectCancelGuard connectGuard(sender);
        sender.connect();
    }
    if (GracefulShutdown::isStopRequested()) {
        sender.disconnect();
        return 0;
    }

    sender.subscribe("home/plug1/set", [&plug](const std::string&, const std::string& payload) {
        plug.onMessageReceived(payload);
    });

    plug.publishState();

    plgEmu.start();
    DeviceHeartbeat heartbeat(&plug, std::chrono::seconds(5));
    heartbeat.start();

    std::cout << "[Smart Plug Micro-app] is running (MQTT=" << brokerUrl
              << "). Send SIGINT/SIGTERM to stop..." << std::endl;
    GracefulShutdown::waitForShutdown();

    heartbeat.stop();
    plgEmu.stop();
    sender.disconnect();
    return 0;
}
