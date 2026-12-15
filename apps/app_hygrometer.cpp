#include "../include/SmartHygrometer.h"
#include "../include/HygrometerEmulator.h"
#include "../include/DeviceHeartbeat.h"
#include "../include/MqttMessageSender.h"
#include <chrono>
#include <iostream>

int main() {
    MqttMessageSender sender("tcp://localhost:1883", "app_hygro_client");
    SmartHygrometer hygrometer("Hygro1", "H-01", "Hygrometer", "home/hygro1");
    hygrometer.setSender(&sender);

    HygrometerEmulator hygroEmu(&hygrometer, 45.0f);

    sender.connect();

    sender.subscribe("home/hygro1/set", [&hygrometer](const std::string&, const std::string& payload) {
        hygrometer.onMessageReceived(payload);
    });

    hygrometer.publishState();

    hygroEmu.start();
    DeviceHeartbeat heartbeat(&hygrometer, std::chrono::seconds(5));
    heartbeat.start();

    std::cout << "[Hygrometer Micro-app] is running.\n";
    std::cout << "Press Enter to stop and exit...\n";
    std::cin.get();

    heartbeat.stop();
    hygroEmu.stop();
    sender.disconnect();
    return 0;
}
