# Документация Smart Home API Gateway (v1.0.0)

Сетевой шлюз на базе **FastAPI** обеспечивает двустороннюю связь между клиентскими приложениями (включая Qt 6 клиент `SmartHomeGui`), брокером сообщений **MQTT (Mosquitto)**, базой данных исторической телеметрии **SQLite** (`data/smart_home.db`) и конфигурацией правил автоматизации (`data/rules.json`).

---

## 1. Базовые параметры подключения

- **Базовый URL (REST API):** `http://127.0.0.1:8001` (переопределяется через `HOST` / `PORT` в окружении или `gateway/.env`)
- **Префикс REST API:** `/api/v1`
- **Базовый URL (WebSocket):** `ws://127.0.0.1:8001/ws/telemetry` (алиас: `ws://127.0.0.1:8001/api/v1/ws/telemetry`)
- **Формат данных:** `application/json` (кодировка `UTF-8`)
- **Стиль именования полей DTO:** `camelCase` (совместим с JSON-пакетами C++ устройств и Qt-клиента)
- **Интерактивная документация:**
  - Swagger UI: `http://127.0.0.1:8001/docs`
  - ReDoc: `http://127.0.0.1:8001/redoc`

### Предустановленные устройства

При старте шлюз автоматически регистрирует 5 штатных устройств проекта:

| Имя (`deviceName`) | Тип (`deviceType`) | Топик телеметрии (`topic`) | Топик команд |
| :--- | :--- | :--- | :--- |
| `Lamp1` | `Lamp` | `home/lamp1` | `home/lamp1/set` |
| `Plug1` | `Plug` | `home/plug1` | `home/plug1/set` |
| `Rad1` | `Radiator` | `home/radiator1` | `home/radiator1/set` |
| `Therm1` | `Thermostat` | `home/therm1` | `home/therm1/set` |
| `Hygro1` | `Hygrometer` | `home/hygro1` | `home/hygro1/set` |

---

## 2. Базовые модели данных (DTO)

### 2.1. Объект телеметрии (`DeviceTelemetrySchema`)

Универсальный объект показателей устройства. Возвращается внутри карточек устройств, в ответах истории из SQLite и в потоке WebSocket.

```json
{
  "deviceName": "Therm1",
  "deviceType": "Thermostat",
  "serialNumber": "T-01",
  "timestamp": 1762605000123,
  "timestampIso": "2025-11-08T12:30:00.123000+00:00",
  "isOn": true,
  "currentTemperature": 21.5,
  "targetTemperature": 24.0,
  "currentHumidity": 0.0,
  "currentPower": 0.0,
  "brightness": 0,
  "valveLevel": 0,
  "targetValveLevel": 0,
  "currentValveLevel": 0,
  "mode": "HEAT"
}
```

**Описание полей:**

- `deviceName` (`string`) — уникальное системное имя устройства (`Lamp1`, `Therm1` и т.д.).
- `deviceType` (`string`) — тип устройства (`Lamp`, `Plug`, `Radiator`, `Thermostat`, `Hygrometer`, `Unknown`).
- `serialNumber` (`string | null`, по умолчанию `""`) — серийный номер прибора.
- `timestamp` (`int64`) — временная метка в формате Unix Epoch **в миллисекундах (UTC)**.
- `timestampIso` (`string | null`) — строка даты/времени в формате ISO-8601 UTC (вычисляется автоматически из `timestamp`, если не передана).
- `isOn` (`bool`) — состояние питания устройства. Для `Thermostat` при отсутствии `isOn` во входящем JSON значение вычисляется автоматически по `mode` (`true` при `HEAT`/`COOL`, `false` при `OFF`).
- `currentTemperature` (`float`) — текущая температура в °C (`Thermostat`).
- `targetTemperature` (`float`) — целевая температура в °C (`Thermostat`).
- `currentHumidity` (`float`) — текущая влажность воздуха в `%` (`Hygrometer`; поддерживается входящий алиас `humidity`).
- `currentPower` (`float`) — текущая потребляемая мощность в Ваттах (`Plug`).
- `brightness` (`int`) — уровень яркости `0..100` (`Lamp`).
- `valveLevel`, `currentValveLevel`, `targetValveLevel` (`int`) — положение клапана радиатора `0..100` (`Radiator`). При нормализации `valveLevel` отслеживает `currentValveLevel` (или `targetValveLevel`, если текущий уровень не передан), а legacy-поле `valveLevel` заполняет отсутствующие `currentValveLevel` / `targetValveLevel`.
- `mode` (`string`) — режим работы термостата: `"OFF"`, `"HEAT"`, `"COOL"`.

### 2.2. Карточка состояния устройства (`DeviceStatusResponse`)

Обёртка над телеметрией с метаданными сетевого статуса:

```json
{
  "deviceName": "Lamp1",
  "deviceType": "Lamp",
  "topic": "home/lamp1",
  "isOnline": true,
  "lastSeenMs": 1762605000123,
  "telemetry": { "...DeviceTelemetrySchema..." }
}
```

**Логика статуса `isOnline`:**

1. При старте шлюз предзагружает последние известные состояния из SQLite: `telemetry` и `lastSeenMs` заполнены историческими данными, но **`isOnline` равен `false`**.
2. После получения живого MQTT-сообщения в текущей сессии флаг **`isOnline` переходит в `true`**. Если новые сообщения (включая `DeviceHeartbeat`) не приходят дольше `device_online_timeout_sec` (по умолчанию **10 секунд**), статус автоматически сбрасывается в `false`.
3. Если устройство никогда не публиковало данные и отсутствует в БД, `telemetry` и `lastSeenMs` равны `null`, а `isOnline` — `false`.

---

## 3. Системные эндпоинты (`System`)

### `GET /api/v1/health` (алиас: `GET /health`)

Возвращает диагностическую сводку о состоянии шлюза, подключении к Mosquitto, базе данных SQLite, активных устройствах и WebSocket-клиентах.

- **Код успеха:** `200 OK`

```json
{
  "status": "ok",
  "service": "Smart Home API Gateway",
  "version": "1.0.0",
  "mqtt_broker": "mosquitto:1883",
  "mqtt_connected": true,
  "sqlite_db_path": "/app/data/smart_home.db",
  "sqlite_db_exists": true,
  "telemetry_records_count": 482,
  "rules_config_path": "/app/data/rules.json",
  "registered_devices_count": 5,
  "online_devices": ["Lamp1", "Plug1", "Rad1", "Therm1", "Hygro1"],
  "active_ws_clients": 1
}
```

---

## 4. Управление устройствами (`Devices`)

### 4.1. `GET /api/v1/devices`

Возвращает массив `DeviceStatusResponse` по всем зарегистрированным устройствам из оперативного кэша шлюза.

- **Код успеха:** `200 OK`

```json
[
  {
    "deviceName": "Lamp1",
    "deviceType": "Lamp",
    "topic": "home/lamp1",
    "isOnline": true,
    "lastSeenMs": 1762605010500,
    "telemetry": {
      "deviceName": "Lamp1",
      "deviceType": "Lamp",
      "serialNumber": "L-01",
      "timestamp": 1762605010500,
      "timestampIso": "2025-11-08T12:30:10.500000+00:00",
      "isOn": true,
      "currentTemperature": 0.0,
      "targetTemperature": 0.0,
      "currentHumidity": 0.0,
      "currentPower": 0.0,
      "brightness": 85,
      "valveLevel": 0,
      "targetValveLevel": 0,
      "currentValveLevel": 0,
      "mode": "OFF"
    }
  }
]
```

### 4.2. `GET /api/v1/devices/{device_name}`

Возвращает объект `DeviceStatusResponse` для одного устройства.

- **Path-параметры:** `device_name` (`string`, регистрозависимый: `Lamp1`, `Plug1`, `Rad1`, `Therm1`, `Hygro1`).
- **Коды ответа:**
  - `200 OK` — объект `DeviceStatusResponse`.
  - `404 Not Found` — `{"detail": "Device 'UnknownDev' not found"}`.

### 4.3. `POST /api/v1/devices/{device_name}/command`

Валидирует команду по схеме `CommandRequest` и публикует JSON-пейлоад в топик `<topic>/set` (QoS `1`).

- **Path-параметры:** `device_name` (`string`, обязательный).
- **Тело запроса (`CommandRequest`):**

```json
{
  "command": "SET_BRIGHTNESS",
  "value": 75,
  "mode": null
}
```

#### Справочник команд (`CommandTypeEnum`)

| `command` | Целевые устройства | Обязательные поля | Примечания |
| :--- | :--- | :--- | :--- |
| `"ON"` | Управляемые устройства (`Lamp1`, `Plug1`, `Rad1`) | `command` | Включает устройство |
| `"OFF"` | Управляемые устройства (`Lamp1`, `Plug1`, `Rad1`) | `command` | Выключает устройство |
| `"SET_BRIGHTNESS"` | `Lamp1` | `command`, `value` | Целые `float` (например, `80.0`) приводятся к `int`; выход за `0..100` ограничивается `std::clamp` в C++ |
| `"SET_VALVE_LEVEL"` | `Rad1` | `command`, `value` | Целые `float` (например, `60.0`) приводятся к `int`; уровень открытия клапана `0..100` |
| `"SET_TEMPERATURE"` | `Therm1` | `command`, `value` | Целевая температура в °C (`float`, например `22.5`) |
| `"SET_MODE"` | `Therm1` | `command`, `mode` | Допустимые значения `mode`: `"OFF"`, `"HEAT"`, `"COOL"` |
| `"UPDATE_CURRENT_TEMP"` | `Therm1` | `command`, `value` | Служебное обновление текущей температуры (°C) |
| `"UPDATE_POWER"` | `Plug1` | `command`, `value` | Установка потребляемой мощности в Ваттах (`float`) |
| `"UPDATE_HUMIDITY"` | `Hygro1` | `command`, `value` | Установка показаний влажности в `%` (`float`) |

- **Успешный ответ (`200 OK`, `CommandResponse`):**

```json
{
  "status": "sent",
  "deviceName": "Lamp1",
  "topic": "home/lamp1/set",
  "payload": {
    "command": "SET_BRIGHTNESS",
    "value": 75
  }
}
```

- **Коды ошибок:**
  - `404 Not Found` — устройство не зарегистрировано.
  - `422 Unprocessable Entity` — не пройдена валидация `CommandRequest` (неизвестная команда, отсутствует `mode` для `SET_MODE` или `value` для числовых команд).
  - `503 Service Unavailable` — нет соединения с MQTT-брокером или сбой публикации:
    ```json
    {
      "detail": "MQTT broker is currently unavailable. Command cannot be delivered."
    }
    ```

---

## 5. История телеметрии и графики (`Telemetry History`)

Данные читаются напрямую из таблицы `telemetry_history` базы SQLite (`WAL`-режим).

### 5.1. `GET /api/v1/devices/{device_name}/history`

Поддерживает два режима выборки:

1. **Режим журнала (без `start_ts` и `end_ts`):** последние `limit` записей по убыванию времени (`DESC`).
2. **Режим графика (переданы оба параметра `start_ts` и `end_ts`):** записи из интервала `[start_ts, end_ts]` по возрастанию времени (`ASC`) для прямой отрисовки временного ряда в `QtCharts`.

- **Path-параметры:** `device_name` (`string`, обязательный).
- **Query-параметры:**
  - `limit` (`int`, по умолчанию `100`, диапазон `1..5000`)
  - `start_ts` (`int64`, опциональный, `>= 0`, Unix ms)
  - `end_ts` (`int64`, опциональный, `>= 0`, Unix ms)
- **Примеры запросов:**
  - `GET /api/v1/devices/Therm1/history?limit=50`
  - `GET /api/v1/devices/Therm1/history?start_ts=1762600000000&end_ts=1762605000000&limit=1000`
- **Коды ответа:**
  - `200 OK` — массив `DeviceTelemetrySchema`.
  - `400 Bad Request` — передан только один из `start_ts`/`end_ts` либо `start_ts > end_ts`.
  - `404 Not Found` — устройство неизвестно и кэшу, и базе данных.

### 5.2. `GET /api/v1/history`

Возвращает общую ленту последних записей телеметрии по всем устройствам (`DESC`).

- **Query-параметры:** `limit` (`int`, по умолчанию `100`, диапазон `1..5000`).
- **Код успеха:** `200 OK` — массив `DeviceTelemetrySchema`.

---

## 6. Правила автоматизации и таймеры (`Automation Rules`)

Эндпоинты управляют файлом `data/rules.json`, который читается C++ движком `RuleEngine` (`RuleConfigParser`). Все операции записи синхронизированы через `threading.Lock`, выполняются атомарно (запись в `.tmp` + `os.replace`) и сериализуются с `exclude_none=True`.

### Схема правила (`RuleItemSchema`)

| Тип `type` | Обязательные поля | Опциональные поля |
| :--- | :--- | :--- |
| `"point"` / `"time_of_day"` | `id`, `time` (`HH:MM` или `HH:MM:SS`, `00:00:00..23:59:59`), `action` | `enabled` (по умолчанию `true`), `repeatDaily` |
| `"timestamp"` / `"point_absolute"` | `id`, `timestamp` (`int >= 0`), `action` | `enabled` |
| `"time_window"` / `"interval_window"` | `id`, `startTime`, `endTime`, `startAction` (или фоллбэк `action`), `endAction` | `enabled`, `repeatDaily`, `maintainState` (`bool`), `maintainIntervalSeconds` (`int > 0`) |
| `"periodic"` | `id`, `intervalSeconds` (`> 0`) или `intervalMs` (`> 0`), `action` | `enabled`, `maxTicks` (`int >= 0`) |

В каждом `RuleActionSchema` (`action`, `startAction`, `endAction`) обязательно должно быть указано непустое поле `device` (например, `"Lamp1"`) или прямой MQTT-топик `topic` (например, `"home/lamp1/set"`), а также `command` (JSON-объект или строка). Поле `id` не может быть пустым или состоять из пробелов.

**Пример `time_window`-правила:**

```json
{
  "id": "morning_warmup",
  "type": "time_window",
  "enabled": true,
  "startTime": "07:00:00",
  "endTime": "09:00:00",
  "repeatDaily": true,
  "maintainState": true,
  "startAction": {
    "device": "Therm1",
    "command": {
      "command": "SET_TEMPERATURE",
      "value": 23.5
    }
  },
  "endAction": {
    "device": "Therm1",
    "command": {
      "command": "SET_TEMPERATURE",
      "value": 19.0
    }
  }
}
```

### 6.1. `GET /api/v1/rules`

Возвращает текущий список правил (`RulesConfigSchema`).

- **Код успеха:** `200 OK`

```json
{
  "rules": [
    {
      "id": "night_lamp_off",
      "type": "point",
      "enabled": true,
      "time": "23:30:00",
      "repeatDaily": true,
      "action": {
        "device": "Lamp1",
        "command": {
          "command": "OFF"
        }
      }
    }
  ]
}
```

### 6.2. `PUT /api/v1/rules`

Полностью перезаписывает `data/rules.json` переданным объектом `RulesConfigSchema`.

- **Коды ответа:**
  - `200 OK` — сохранённый `RulesConfigSchema`.
  - `400 Bad Request` — обнаружен дубликат `id` внутри массива `rules`.
  - `422 Unprocessable Entity` — ошибка валидации структуры правил.

### 6.3. `POST /api/v1/rules/items`

Добавляет одно правило (`RuleItemSchema`) в `data/rules.json`.

- **Коды ответа:**
  - `201 Created` — созданный объект `RuleItemSchema`.
  - `409 Conflict` — `{"detail": "Rule with id '...' already exists."}`.
  - `422 Unprocessable Entity` — ошибка валидации полей.

### 6.4. `PATCH /api/v1/rules/items/{rule_id}`

Переключает флаг активности `enabled` конкретного правила без перезаписи остального списка.

- **Тело запроса:** `{"enabled": false}`
- **Коды ответа:**
  - `200 OK` — обновлённый `RuleItemSchema`.
  - `404 Not Found` — правило не найдено.
  - `422 Unprocessable Entity` — ошибка валидации тела запроса.

### 6.5. `DELETE /api/v1/rules/items/{rule_id}`

Удаляет правило по `rule_id`.

- **Коды ответа:**
  - `200 OK` — обновлённый объект `RulesConfigSchema` (`{"rules": [...]}`).
  - `404 Not Found` — правило не найдено.

---

## 7. Потоковая телеметрия в реальном времени (`WebSocket`)

### `WS /ws/telemetry` (алиас: `WS /api/v1/ws/telemetry`)

Канал реального времени для подписки на обновления состояния устройств без периодического HTTP-опроса.

- **Query-параметры:**
  - `device` (`string`, опциональный) — фильтр потока по одному устройству (например, `ws://127.0.0.1:8001/ws/telemetry?device=Therm1`). Без параметра приходят события всех устройств.

### Протокол обмена

1. **Начальный снимок (Initial Snapshot):** сразу после установки соединения сервер отправляет серию отдельных JSON-фреймов для каждого устройства в кэше, у которого есть телеметрия.
2. **Живые обновления (Live Broadcast):** при каждом новом MQTT-пакете в `home/#` валидированный объект `DeviceTelemetrySchema` рассылается всем подходящим подключённым клиентам.
3. **Формат сообщения:** плоский JSON-объект `DeviceTelemetrySchema` (без обёрток):
   ```json
   {
     "deviceName": "Lamp1",
     "deviceType": "Lamp",
     "serialNumber": "L-01",
     "timestamp": 1762605099000,
     "timestampIso": "2025-11-08T12:31:39+00:00",
     "isOn": true,
     "currentTemperature": 0.0,
     "targetTemperature": 0.0,
     "currentHumidity": 0.0,
     "currentPower": 0.0,
     "brightness": 95,
     "valveLevel": 0,
     "targetValveLevel": 0,
     "currentValveLevel": 0,
     "mode": "OFF"
   }
   ```
4. **Keepalive:** текстовый фрейм `"ping"` от клиента возвращает текстовый фрейм `"pong"`.

---

## 8. Типовой сценарий работы клиента (`SmartHomeGui`)

1. **Инициализация:** клиент запрашивает `GET /api/v1/devices`, `GET /api/v1/health`, `GET /api/v1/rules` и открывает `WS /ws/telemetry` с автоматическим экспоненциальным переподключением.
2. **Управление с дашборда:** нажатия кнопок и изменения слайдеров/спинбоксов (с антиспам-дебаунсом) отправляются через `POST /api/v1/devices/{deviceName}/command`. При ответе `503` отображается баннер об отсутствии связи с MQTT-брокером; фактическое обновление состояния возвращается через MQTT → WebSocket.
3. **Аналитика:** графики за выбранный интервал запрашиваются через `GET /api/v1/devices/{deviceName}/history?start_ts=...&end_ts=...&limit=1000`, общая лента событий — через `GET /api/v1/history?limit=100`, а в live-режиме достраиваются по WebSocket.
4. **Правила и диагностика:** таблица правил синхронизируется через `GET`/`POST`/`PATCH`/`DELETE` эндпоинты `/api/v1/rules`, а периодический опрос `GET /api/v1/health` обновляет индикаторы шлюза, брокера и счётчики БД.
