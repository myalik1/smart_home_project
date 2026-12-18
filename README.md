# Smart Home Project

Распределённая система «умного дома», разработанная в рамках учебных дисциплины **ППОИС**. Проект объединяет C++ серверное ядро с движком автоматизации, набор независимых C++ эмуляторов устройств, MQTT-брокер Mosquitto, REST/WebSocket-шлюз на FastAPI и десктопный клиент на Qt 6 Widgets.

- **Трекер задач (Jira):** [Smart Home Project — PPT Board](https://ppois.atlassian.net/jira/software/projects/PPT/summary)
- **Документация подсистем:**
  - [Спецификация REST и WebSocket API (`docs/API.md`)](docs/API.md)
  - [Иерархия устройств (`docs/SmartDevice.md`)](docs/SmartDevice.md)
  - [Эмуляторы устройств (`docs/Emulators.md`)](docs/Emulators.md)

---

## О проекте и архитектура

Система построена по микросервисной событийно-ориентированной схеме с разделением ответственности между слоями:

```text
┌─────────────────────────────────────────────────────────────────────────┐
│                    Qt 6 Desktop Client (SmartHomeGui)                   │
│         Дашборд • Быстрые сценарии • Аналитика • Правила • Диагностика  │
└──────────────────────────┬─────────────────────────▲────────────────────┘
                   REST API (HTTP)            WebSocket (/ws/telemetry)
┌──────────────────────────▼─────────────────────────┴────────────────────┐
│                     FastAPI Gateway (:8001)                             │
│         Валидация команд • Кэш статусов • Чтение SQLite • rules.json    │
└──────────────────┬──────────────────────────┬───────────────────────────┘
                   │ MQTT (home/#, /set)      │ Общий каталог data/
┌──────────────────▼───────────────┐   ┌──────▼───────────────────────────┐
│   Eclipse Mosquitto (:1883)      │   │  data/smart_home.db (SQLite WAL) │
└───────┬──────────────────▲───────┘   │  data/rules.json                 │
        │                  │           └──────▲───────────────────────────┘
        │                  │                  │
┌───────▼──────────────────┴───────┐   ┌──────┴───────────────────────────┐
│   5 C++ микро-приложений         │   │  C++ Hub (SmartHomeApp)          │
│   app_lamp • app_plug •          │   │  DeviceManager • RuleEngine      │
│   app_radiator • app_thermostat  │   │  TelemetryHistoryManager         │
│   • app_hygrometer               │   │  SQLiteStorage • Таймеры         │
└──────────────────────────────────┘   └──────────────────────────────────┘
```

### Поддерживаемые устройства

Все устройства симулируются как отдельные процессы, публикующие телеметрию и heartbeat в MQTT-брокер и принимающие команды управления:

| Устройство | Тип | Топик телеметрии | Топик команд | Возможности |
| :--- | :--- | :--- | :--- | :--- |
| **`Lamp1`** | `Lamp` | `home/lamp1` | `home/lamp1/set` | Включение/выключение, плавная регулировка яркости (`0–100 %`) |
| **`Plug1`** | `Plug` | `home/plug1` | `home/plug1/set` | Включение/выключение, имитация и мониторинг потребляемой мощности (Вт) |
| **`Rad1`** | `Radiator` | `home/radiator1` | `home/radiator1/set` | Включение/выключение, плавное изменение уровня клапана (`0–100 %`), совместная работа с термостатом |
| **`Therm1`** | `Thermostat` | `home/therm1` | `home/therm1/set` | Режимы `OFF` / `HEAT` / `COOL`, целевая и текущая температура (°C), автоматическое управление клапаном `Rad1` |
| **`Hygro1`** | `Hygrometer` | `home/hygro1` | `home/hygro1/set` | Пассивный датчик влажности воздуха (`%`) с естественным дрейфом показаний |

### Ключевые возможности

- **Реальное время и устойчивость:** потоковая доставка телеметрии в GUI через WebSocket, автопереподключение клиентов, отслеживание `Online`/`Offline` по `DeviceHeartbeat` и `SIGTERM`/`SIGINT` graceful shutdown.
- **Автоматизация и таймеры (`RuleEngine`):** поддержка расписаний `point` (ежедневное время), `time_window` (временное окно с `startAction`, `endAction` и опцией `maintainState`), `periodic` (интервальный запуск) и `timestamp` (разовое срабатывание по дате/времени) с учётом часового пояса (`TZ`).
- **История и аналитика:** запись всей телеметрии в SQLite (`WAL`-режим), фильтрация по временным интервалам и визуализация сплайн-графиками (`QtCharts`) с журналом событий.
- **Десктопный Qt 6 клиент (`SmartHomeGui`):** современный светлый интерфейс с боковой навигацией, быстрыми сценариями (`Утро`, `Уют`, `Ночь`), фильтрацией команд по типу устройства при создании правил, диагностикой шлюза и настройкой URL подключения.

---

## Технологический стек

| Слой | Технологии и библиотеки |
| :--- | :--- |
| **C++ бэкенд и эмуляторы** | C++17, CMake (≥ 3.16), Ninja, Eclipse Paho MQTT C/C++ (`paho-mqttpp3`, `paho-mqtt3as`), SQLite3, `nlohmann/json` |
| **API-шлюз** | Python 3.12, FastAPI, Uvicorn, Pydantic v2, `pydantic-settings`, `paho-mqtt` |
| **Десктопный клиент** | C++17, Qt 6 (`Widgets`, `Network`, `WebSockets`, `Charts`), QSS |
| **Инфраструктура и брокер** | Docker (multi-stage), Docker Compose, Eclipse Mosquitto 2.x |
| **Тестирование и CI/CD** | GoogleTest (`ctest`), Qt Test (`QTest`), `pytest` + `httpx`, GitHub Actions (сборка Linux AppImage и Windows portable ZIP) |

---

## Требования

### Для запуска серверной части через Docker (рекомендуемый способ)
- **Docker** ≥ 24.0 и **Docker Compose** v2 (`docker compose`)
- Свободные порты `1883` (MQTT) и `8001` (FastAPI Gateway) — при необходимости переопределяются через `.env`

### Для локальной сборки C++ бэкенда (Linux)
- Компилятор с поддержкой **C++17** (`g++` / `clang++`), **CMake ≥ 3.16**, **Ninja** (опционально)
- Системные библиотеки: `libpaho-mqtt-dev`, `libpaho-mqttpp-dev`, `libsqlite3-dev`, `libssl-dev`, `nlohmann-json3-dev`
- Установленный брокер **Mosquitto** (`mosquitto`, `mosquitto-clients`)

### Для локального запуска FastAPI Gateway
- **Python ≥ 3.11** (рекомендуется 3.12) и зависимости из `gateway/requirements.txt`

### Для сборки или запуска Qt 6 GUI
- **Готовый релиз:** скачать `SmartHomeGui.AppImage` (Linux) или `SmartHomeGui-*.zip` (Windows) из раздела **GitHub Releases** — установка Qt не требуется.
- **Сборка из исходников:** Qt 6 (модули `Widgets`, `Network`, `WebSockets`, `Charts`, для тестов — `Test`) и CMake ≥ 3.16.

---

## Инструкция по запуску

### Способ 1. Серверная часть в Docker Compose + Qt 6 GUI (быстрый старт)

1. Клонируйте репозиторий и при желании настройте часовой пояс и порты в `.env`:

   ```bash
   git clone [https://github.com/myalik1/smart_home_project.git](https://github.com/myalik1/smart_home_project.git)
   cd smart_home_project
   cp .env.example .env
   ```

   По умолчанию в `.env.example` заданы `TZ=Europe/Minsk`, `MQTT_PORT=1883`, `GATEWAY_PORT=8001`. Часовой пояс `TZ` напрямую влияет на локальные расписания `RuleEngine` (`point`, `time_window`).

2. Убедитесь, что локальная служба `mosquitto` не занимает порт `1883` (`sudo systemctl stop mosquitto`), и запустите весь серверный стек (8 контейнеров: `mosquitto`, `hub`, `gateway` и 5 эмуляторов):

   ```bash
   docker compose up --build -d
   docker compose ps
   ```

3. Проверьте готовность шлюза, подключение к брокеру и все 5 устройств:

   ```bash
   curl -s [http://127.0.0.1:8001/api/v1/health](http://127.0.0.1:8001/api/v1/health) | python3 -m json.tool
   ```

   Ожидаемый результат: `"mqtt_connected": true`, `"sqlite_db_exists": true`, в `"online_devices"` перечислены `Lamp1`, `Plug1`, `Rad1`, `Therm1`, `Hygro1`. Swagger UI доступен по адресу `http://127.0.0.1:8001/docs`.

4. Запустите десктопный клиент `SmartHomeGui` (из GitHub Releases или собранный локально — см. ниже). По умолчанию клиент подключается к `http://127.0.0.1:8001`.

5. Остановка контейнеров:

   ```bash
   docker compose down
   ```

---

### Способ 2. Локальная сборка и запуск без Docker (Linux)

> Все команды запуска необходимо выполнять **из корня репозитория**, чтобы `SmartHomeApp` и `gateway` использовали общий каталог `data/` (`data/smart_home.db` и `data/rules.json`).

1. **Запустите Mosquitto:**

   ```bash
   sudo systemctl start mosquitto
   ```

2. **Подготовьте Python-окружение для Gateway:**

   ```bash
   python3 -m venv .venv
   source .venv/bin/activate
   pip install -r gateway/requirements.txt
   ```

3. **Соберите C++ бэкенд и Qt 6 GUI:**

   ```bash
   cmake -S . -B build -G Ninja \
     -DBUILD_BACKEND=ON \
     -DBUILD_BACKEND_TESTS=OFF \
     -DBUILD_GUI=ON \
     -DBUILD_GUI_TESTS=OFF \
     -DCMAKE_BUILD_TYPE=Release
   cmake --build build --parallel
   ```

   *(Если Qt 6 установлен через Qt Online Installer, добавьте `-DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.x/gcc_64"`.)*

4. **Запустите компоненты в отдельных терминалах из корня проекта:**

   - Терминал 1 — FastAPI Gateway:
     ```bash
     source .venv/bin/activate
     python -m gateway.main
     ```
   - Терминал 2 — C++ Хаб (`SmartHomeApp`):
     ```bash
     ./build/SmartHomeApp
     ```
   - Терминал 3 — 5 эмуляторов устройств:
     ```bash
     (
       trap 'kill 0' INT TERM
       ./build/app_lamp &
       ./build/app_plug &
       ./build/app_radiator &
       ./build/app_thermostat &
       ./build/app_hygrometer &
       wait
     )
     ```
   - Терминал 4 — Qt 6 GUI:
     ```bash
     ./build/gui/SmartHomeGui
     ```

### Сборка только Qt 6 GUI

- **Linux:**
  ```bash
  cmake -S . -B build-gui -G Ninja -DBUILD_BACKEND=OFF -DBUILD_GUI=ON -DBUILD_GUI_TESTS=ON
  cmake --build build-gui --parallel
  ./build-gui/gui/SmartHomeGui
  ```
- **Windows (PowerShell, Qt MSVC / MinGW):**
  ```powershell
  cmake -S . -B build-gui -G Ninja `
    -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64" `
    -DBUILD_BACKEND=OFF -DBUILD_GUI=ON -DBUILD_GUI_TESTS=ON
  cmake --build build-gui --parallel
  ```
- **Релизная упаковка GUI:**
  - Linux AppImage: `./scripts/package_gui_linux.sh`
  - Windows portable ZIP: `pwsh -File scripts/package_gui_windows.ps1`

---

## Переменные окружения

| Переменная | Компонент | По умолчанию | Описание |
| :--- | :--- | :--- | :--- |
| `TZ` | Docker / C++ / Python | `Europe/Minsk` | Часовой пояс контейнеров и локальных расписаний `RuleEngine` |
| `MQTT_PORT` | Docker Compose | `1883` | Внешний порт брокера Mosquitto на хосте |
| `GATEWAY_PORT` | Docker Compose | `8001` | Внешний HTTP/WS порт FastAPI Gateway на хосте |
| `MQTT_BROKER_URL` | C++ бэкенд | `tcp://localhost:1883` | Полный URL брокера (имеет приоритет над `HOST`/`PORT`) |
| `MQTT_BROKER_HOST` / `MQTT_BROKER_PORT` | C++ / Gateway | `localhost` / `1883` | Адрес и порт MQTT-брокера |
| `MQTT_CLIENT_ID` | C++ / Gateway | Уникальный для каждого сервиса | Идентификатор MQTT-клиента (не задавайте один на все эмуляторы) |
| `DATA_DIR` | C++ бэкенд | `data` | Базовая директория для `smart_home.db` и `rules.json` |
| `SQLITE_DB_PATH` | C++ / Gateway | `data/smart_home.db` | Явный путь к файлу базы данных SQLite |
| `RULES_CONFIG_PATH` | C++ / Gateway | `data/rules.json` | Явный путь к файлу правил автоматизации |
| `HOST` / `PORT` | Gateway | `0.0.0.0` / `8001` | Адрес и порт HTTP/WebSocket-сервера FastAPI |
| `DEVICE_ONLINE_TIMEOUT_SEC` | Gateway | `10` | Таймаут (в секундах) перехода устройства в статус `Offline` |

---

## Запуск тестов

### C++ бэкенд и Qt 6 GUI (`GoogleTest` + `QtTest`)

```bash
cmake -S . -B build -G Ninja \
  -DBUILD_BACKEND=ON -DBUILD_BACKEND_TESTS=ON \
  -DBUILD_GUI=ON -DBUILD_GUI_TESTS=ON \
  -DENABLE_COVERAGE=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### FastAPI Gateway (`pytest`)

```bash
source .venv/bin/activate
pytest gateway/tests -v
```

---

## Структура репозитория

```text
smart_home_project/
├── include/, src/, main.cpp    # C++ ядро системы, модели устройств, эмуляторы, RuleEngine и хаб SmartHomeApp
├── apps/                       # 5 автономных MQTT микро-приложений устройств (app_*.cpp)
├── gateway/                    # FastAPI REST + WebSocket шлюз, схемы Pydantic, SQLite/MQTT сервисы и pytest-тесты
├── gui/                        # Qt 6 Widgets клиент (SmartHomeGui), ресурсы, стили QSS, .desktop и QtTest
├── docker/                     # Dockerfile.backend, Dockerfile.gateway и конфигурация Mosquitto
├── scripts/                    # Скрипты релизной упаковки GUI (Linux AppImage / Windows ZIP) и MQTT-утилиты
├── tests/                      # Модульные и регрессионные тесты C++ ядра (GoogleTest)
├── docs/                       # Техническая документация (API.md, SmartDevice.md, Emulators.md)
├── data/                       # Рабочие файлы БД SQLite (smart_home.db) и правил (rules.json)
├── .github/workflows/          # GitHub Actions pipeline сборки и публикации релизов Qt GUI
├── CMakeLists.txt              # Корневая конфигурация CMake (бэкенд + GUI)
├── docker-compose.yml          # Оркестрация 8 сервисов серверного контура
└── .env.example                # Шаблон переменных окружения для Docker Compose
```

---

## Команда и распределение задач

Проект выполнен командой из двух разработчиков с ведением задач и планированием релизов на доске [Jira (PPT)](https://ppois.atlassian.net/jira/software/projects/PPT/summary).

### Мялик Кирилл
- **Архитектура и реализация устройств (`SmartDevice`):** базовая иерархия `SmartDevice`, классы `SmartLamp`, `SmartThermostat`, `SmartPlug`, `SmartHygrometer`, `SmartRadiator`, маршрутизация и обработка JSON-команд, юнит-тесты устройств.
- **Подсистема эмуляторов и микро-приложений:** интерфейс `IEmulator`, физические и программные эмуляторы (`ThermostatEmulator`, `RadiatorEmulator`, `PlugEmulator`, `HygrometerEmulator`), периодический `DeviceHeartbeat`, 5 автономных микро-приложений (`apps/app_*.cpp`) и их тесты.
- **Сетевой шлюз FastAPI (`gateway/`):** проектирование и реализация REST API (`/devices`, `/history`, `/rules`, `/health`), потокового WebSocket (`/ws/telemetry`), нормализации DTO и телеметрии (`schemas.py`), неблокирующего чтения SQLite (`db_service.py`), MQTT-сервиса (`mqtt_service.py`) и полного набора `pytest`-тестов.
- **Инфраструктура и контейнеризация:** multi-stage `Dockerfile.backend` и `Dockerfile.gateway`, оркестрация `docker-compose.yml` с `healthcheck` и общим томом `data/`, конфигурация Mosquitto 2.x, поддержка часовых поясов (`TZ`), `.dockerignore` и `.env.example`.
- **Документация и управление проектом:** администрирование доски Jira и подготовка технической документации (`README.md`, `docs/API.md`, `docs/SmartDevice.md`, `docs/Emulators.md`).

### Крюк Иван
- **Серверное C++ ядро и инфраструктура хаба (`SmartHomeApp`):** координация устройств (`DeviceManager`), хранение истории телеметрии в SQLite (`IStorage`, `SQLiteStorage`, `TelemetryHistoryManager`), обёртка MQTT-клиента (`IMqttClient`, `MqttMessageSender`), конфигурация через переменные окружения (`EnvConfig`) и штатное завершение процессов (`GracefulShutdown`).
- **Движок автоматизации и таймеров:** иерархия таймеров (`ITimer`, `OneShotTimer`, `IntervalTimer`), парсер конфигурации (`RuleConfigParser`), движок исполнения правил (`RuleEngine`, `RuleAction`) с горячей перезагрузкой и модульные тесты ядра.
- **Десктопный клиент на Qt 6 (`gui/`):** сетевой слой (`ApiClient`, `WsClient`, `DtoModels`), дашборд с карточками устройств и быстрыми сценариями, вкладка аналитики на `QtCharts`, управление правилами и диагностикой (`RulesAndSettingsWidget`, `AddRuleDialog` с фильтрацией команд по типу устройства), полный визуальный редизайн (`app.qss`, иконки, боковая навигация) и автотесты на `QtTest`.
- **Сборка, релизная упаковка и CI/CD:** рефакторинг корневого и GUI `CMakeLists.txt`, скрипты упаковки `SmartHomeGui` в Linux AppImage (`scripts/package_gui_linux.sh`) и Windows portable ZIP (`scripts/package_gui_windows.ps1`), а также GitHub Actions workflow `.github/workflows/release-gui.yml`.

---

## Лицензия

Проект распространяется под лицензией, указанной в файле [LICENSE](LICENSE).
