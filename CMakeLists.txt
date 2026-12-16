cmake_minimum_required(VERSION 3.16)

project(SmartHome)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(BUILD_BACKEND "Build C++ backend applications and unit tests" ON)
option(BUILD_BACKEND_TESTS "Build C++ backend unit tests" ON)
option(ENABLE_COVERAGE "Enable code coverage flags" OFF)
option(BUILD_GUI "Build Qt 6 desktop GUI application" ON)

enable_testing()

if(BUILD_GUI)
    add_subdirectory(gui)
endif()

if(BUILD_BACKEND)
    find_package(PahoMqttCpp REQUIRED)
    find_package(SQLite3 REQUIRED)
    find_package(Threads REQUIRED)

    if(ENABLE_COVERAGE)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            add_compile_options(--coverage)
            add_link_options(--coverage)
        endif()
    endif()

    add_library(SmartHomeCore STATIC
        src/SmartDevice.cpp
        src/SmartLamp.cpp
        src/SmartThermostat.cpp
        src/SmartPlug.cpp
        src/SmartHygrometer.cpp
        src/SmartRadiator.cpp
        src/ThermostatEmulator.cpp
        src/RadiatorEmulator.cpp
        src/PlugEmulator.cpp
        src/HygrometerEmulator.cpp
        src/DeviceHeartbeat.cpp
        src/MqttMessageSender.cpp
        src/SQLiteStorage.cpp
        src/TelemetryHistoryManager.cpp
        src/DeviceManager.cpp
        src/OneShotTimer.cpp
        src/IntervalTimer.cpp
        src/RuleEngine.cpp
        src/RuleConfigParser.cpp
        src/EnvConfig.cpp
    )
    target_include_directories(SmartHomeCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(SmartHomeCore PUBLIC
        paho-mqttpp3
        paho-mqtt3as
        SQLite::SQLite3
        Threads::Threads
    )

    # Основное приложение
    add_executable(SmartHomeApp main.cpp)
    target_link_libraries(SmartHomeApp PRIVATE SmartHomeCore)

    # 1. Приложение Термостата
    add_executable(app_thermostat apps/app_thermostat.cpp)
    target_link_libraries(app_thermostat PRIVATE SmartHomeCore)

    # 2. Приложение Радиатора
    add_executable(app_radiator apps/app_radiator.cpp)
    target_link_libraries(app_radiator PRIVATE SmartHomeCore)

    # 3. Приложение Розетки
    add_executable(app_plug apps/app_plug.cpp)
    target_link_libraries(app_plug PRIVATE SmartHomeCore)

    # 4. Приложение Гигрометра
    add_executable(app_hygrometer apps/app_hygrometer.cpp)
    target_link_libraries(app_hygrometer PRIVATE SmartHomeCore)

    # 5. Приложение Лампы
    add_executable(app_lamp apps/app_lamp.cpp)
    target_link_libraries(app_lamp PRIVATE SmartHomeCore)

    if(BUILD_BACKEND_TESTS)
        include(FetchContent)
        FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/03597a01ee50ed33e9dfd640b249b4be3799d395.zip
        )
        FetchContent_MakeAvailable(googletest)

        add_executable(smart_home_tests
            tests/test_SmartLamp.cpp
            tests/test_SmartThermostat.cpp
            tests/test_SmartPlug.cpp
            tests/test_SmartHygrometer.cpp
            tests/test_SmartRadiator.cpp
            tests/test_HygrometerEmulator.cpp
            tests/test_PlugEmulator.cpp
            tests/test_RadiatorEmulator.cpp
            tests/test_ThermostatEmulator.cpp
            tests/test_SQLiteStorage.cpp
            tests/test_DeviceManager.cpp
            tests/test_TelemetryHistory.cpp
            tests/test_RuleEngine.cpp
            tests/test_RuleConfigParser.cpp
            tests/test_TimerCoverage.cpp
            tests/test_CommandRouting.cpp
            tests/test_DeviceHeartbeat.cpp
            tests/test_MqttMessageSender.cpp
            tests/test_GracefulShutdown.cpp
            tests/test_EnvConfig.cpp
        )

        target_link_libraries(smart_home_tests PRIVATE SmartHomeCore gtest_main)

        include(GoogleTest)
        gtest_discover_tests(smart_home_tests)
    endif()
endif()
