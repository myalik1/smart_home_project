from datetime import datetime, timezone
from enum import Enum
from typing import Any, Dict, List, Optional, Union
from pydantic import BaseModel, ConfigDict, Field, model_validator


class DeviceTypeEnum(str, Enum):
    LAMP = "Lamp"
    PLUG = "Plug"
    RADIATOR = "Radiator"
    THERMOSTAT = "Thermostat"
    HYGROMETER = "Hygrometer"


class CommandTypeEnum(str, Enum):
    ON = "ON"
    OFF = "OFF"
    SET_BRIGHTNESS = "SET_BRIGHTNESS"
    SET_TEMPERATURE = "SET_TEMPERATURE"
    SET_MODE = "SET_MODE"
    UPDATE_CURRENT_TEMP = "UPDATE_CURRENT_TEMP"
    SET_VALVE_LEVEL = "SET_VALVE_LEVEL"
    UPDATE_POWER = "UPDATE_POWER"
    UPDATE_HUMIDITY = "UPDATE_HUMIDITY"


class ThermostatModeEnum(str, Enum):
    OFF = "OFF"
    HEAT = "HEAT"
    COOL = "COOL"


class RuleTypeEnum(str, Enum):
    POINT = "point"
    TIME_OF_DAY = "time_of_day"
    POINT_ABSOLUTE = "point_absolute"
    TIMESTAMP = "timestamp"
    TIME_WINDOW = "time_window"
    INTERVAL_WINDOW = "interval_window"
    PERIODIC = "periodic"


class CommandRequest(BaseModel):
    command: CommandTypeEnum = Field(..., description="Тип команды управления")
    value: Optional[float] = Field(default=None, description="Числовое значение параметра")
    mode: Optional[ThermostatModeEnum] = Field(default=None, description="Режим работы термостата")

    @model_validator(mode="after")
    def validate_command_parameters(self) -> "CommandRequest":
        if self.command in (CommandTypeEnum.ON, CommandTypeEnum.OFF):
            return self

        if self.command == CommandTypeEnum.SET_MODE:
            if self.mode is None:
                raise ValueError("Field 'mode' ('OFF', 'HEAT', 'COOL') is required for command 'SET_MODE'")
            return self

        if self.value is None:
            raise ValueError(f"Numeric field 'value' is required for command '{self.command.value}'")

        return self

    def to_mqtt_payload(self) -> Dict[str, Any]:
        payload: Dict[str, Any] = {"command": self.command.value}
        if self.command == CommandTypeEnum.SET_MODE and self.mode is not None:
            payload["mode"] = self.mode.value
        elif self.value is not None:
            if (
                self.command in (CommandTypeEnum.SET_BRIGHTNESS, CommandTypeEnum.SET_VALVE_LEVEL)
                and self.value.is_integer()
            ):
                payload["value"] = int(self.value)
            else:
                payload["value"] = self.value
        return payload


class CommandResponse(BaseModel):
    status: str = "sent"
    deviceName: str
    topic: str
    payload: Dict[str, Any]


class DeviceTelemetrySchema(BaseModel):
    model_config = ConfigDict(populate_by_name=True, extra="ignore")

    deviceName: str = Field(..., description="Уникальное имя устройства (например, Lamp1)")
    deviceType: str = Field(default="Unknown", description="Тип устройства")
    serialNumber: Optional[str] = Field(default="", description="Серийный номер")
    timestamp: int = Field(
        default_factory=lambda: int(datetime.now(timezone.utc).timestamp() * 1000),
        description="Временная метка Unix в миллисекундах (int64 для QDateTime::fromMSecsSinceEpoch)",
    )
    timestampIso: Optional[str] = Field(
        default=None,
        description="Человекочитаемая дата в ISO-8601 (UTC) для удобства отображения и отладки",
    )

    isOn: bool = False
    currentTemperature: float = 0.0
    targetTemperature: float = 0.0
    currentHumidity: float = 0.0
    currentPower: float = 0.0
    brightness: int = 0
    valveLevel: int = 0
    targetValveLevel: int = 0
    currentValveLevel: int = 0
    mode: str = "OFF"

    @model_validator(mode="before")
    @classmethod
    def normalize_incoming_data(cls, data: Any) -> Any:
        if not isinstance(data, dict):
            return data

        normalized = dict(data)

        if "currentHumidity" not in normalized and "humidity" in normalized:
            normalized["currentHumidity"] = normalized["humidity"]

        if "isOn" not in normalized or normalized.get("isOn") is None:
            dev_type = str(normalized.get("deviceType") or "").strip().lower()
            dev_name = str(normalized.get("deviceName") or "").strip().lower()
            if dev_type == "thermostat" or (dev_type in ("", "unknown") and dev_name.startswith("therm")):
                mode_val = normalized.get("mode")
                if isinstance(mode_val, str):
                    normalized["isOn"] = mode_val.strip().upper() != "OFF"

        has_valve = "valveLevel" in normalized and normalized["valveLevel"] is not None
        has_current = "currentValveLevel" in normalized and normalized["currentValveLevel"] is not None
        has_target = "targetValveLevel" in normalized and normalized["targetValveLevel"] is not None

        if has_valve:
            if not has_current:
                normalized["currentValveLevel"] = normalized["valveLevel"]
            if not has_target:
                normalized["targetValveLevel"] = normalized["valveLevel"]
        elif has_current:
            normalized["valveLevel"] = normalized["currentValveLevel"]
        elif has_target:
            normalized["valveLevel"] = normalized["targetValveLevel"]

        return normalized

    @model_validator(mode="after")
    def populate_iso_timestamp(self) -> "DeviceTelemetrySchema":
        if self.timestampIso is None and self.timestamp > 0:
            dt = datetime.fromtimestamp(self.timestamp / 1000.0, tz=timezone.utc)
            self.timestampIso = dt.isoformat()
        return self

    @classmethod
    def from_sqlite_row(cls, row: Dict[str, Any]) -> "DeviceTelemetrySchema":
        """Фабричный метод для конвертации snake_case строки из SQLite telemetry_history в camelCase DTO."""
        is_on_raw = row.get("is_on", 0)
        is_on = str(is_on_raw).lower() in ("1", "true")

        payload: Dict[str, Any] = {
            "deviceName": row.get("device_name", ""),
            "deviceType": row.get("device_type", "Unknown"),
            "serialNumber": row.get("serial_number") or "",
            "timestamp": int(row.get("timestamp", 0)),
            "isOn": is_on,
            "currentTemperature": float(row.get("temperature", 0.0) or 0.0),
            "targetTemperature": float(row.get("target_temperature", 0.0) or 0.0),
            "currentHumidity": float(row.get("humidity", 0.0) or 0.0),
            "currentPower": float(row.get("power", 0.0) or 0.0),
            "brightness": int(row.get("brightness", 0) or 0),
            "mode": row.get("mode") or "OFF",
        }
        if row.get("valve_level") not in (None, ""):
            payload["valveLevel"] = int(row["valve_level"])
        if row.get("target_valve_level") not in (None, ""):
            payload["targetValveLevel"] = int(row["target_valve_level"])
        if row.get("current_valve_level") not in (None, ""):
            payload["currentValveLevel"] = int(row["current_valve_level"])

        return cls.model_validate(payload)


class DeviceStatusResponse(BaseModel):
    deviceName: str
    deviceType: str
    topic: str
    isOnline: bool = False
    lastSeenMs: Optional[int] = None
    telemetry: Optional[DeviceTelemetrySchema] = None


class RuleActionSchema(BaseModel):
    device: Optional[str] = Field(default=None, description="Имя целевого устройства (например, Lamp1)")
    topic: Optional[str] = Field(default=None, description="Прямой MQTT-топик, если устройство не указано")
    command: Union[Dict[str, Any], str] = Field(..., description="JSON-объект или строка команды")

    @model_validator(mode="after")
    def check_target_exists(self) -> "RuleActionSchema":
        self.device = self.device.strip() if self.device and self.device.strip() else None
        self.topic = self.topic.strip() if self.topic and self.topic.strip() else None
        if not self.device and not self.topic:
            raise ValueError("Either 'device' or 'topic' must be specified in RuleAction")
        return self


def _validate_time_of_day(field_name: str, value: str) -> None:
    parts = value.split(":")
    hours = int(parts[0])
    minutes = int(parts[1])
    seconds = int(parts[2]) if len(parts) == 3 else 0
    if not (0 <= hours <= 23 and 0 <= minutes <= 59 and 0 <= seconds <= 59):
        raise ValueError(f"Field '{field_name}' must be a valid time in 00:00:00..23:59:59, got '{value}'")


class RuleItemSchema(BaseModel):
    id: str = Field(..., min_length=1, description="Уникальный идентификатор правила/таймера")
    type: RuleTypeEnum = Field(default=RuleTypeEnum.POINT)
    enabled: bool = True

    time: Optional[str] = Field(default=None, pattern=r"^\d{1,2}:\d{2}(:\d{2})?$")
    repeatDaily: Optional[bool] = None

    timestamp: Optional[int] = Field(default=None, ge=0)

    startTime: Optional[str] = Field(default=None, pattern=r"^\d{1,2}:\d{2}(:\d{2})?$")
    endTime: Optional[str] = Field(default=None, pattern=r"^\d{1,2}:\d{2}(:\d{2})?$")
    maintainState: Optional[bool] = None
    maintainIntervalSeconds: Optional[int] = Field(default=None, gt=0)
    startAction: Optional[RuleActionSchema] = None
    endAction: Optional[RuleActionSchema] = None

    intervalMs: Optional[int] = Field(default=None, gt=0)
    intervalSeconds: Optional[int] = Field(default=None, gt=0)
    maxTicks: Optional[int] = Field(default=None, ge=0)

    action: Optional[RuleActionSchema] = None

    @model_validator(mode="after")
    def validate_fields_for_rule_type(self) -> "RuleItemSchema":
        self.id = self.id.strip()
        if not self.id:
            raise ValueError("Field 'id' must not be empty or whitespace-only")

        if self.type in (RuleTypeEnum.POINT, RuleTypeEnum.TIME_OF_DAY):
            if not self.time:
                raise ValueError(f"Field 'time' is required for rule type '{self.type.value}'")
            _validate_time_of_day("time", self.time)
            if self.action is None:
                raise ValueError(f"Field 'action' is required for rule type '{self.type.value}'")
            return self

        if self.type in (RuleTypeEnum.POINT_ABSOLUTE, RuleTypeEnum.TIMESTAMP):
            if self.timestamp is None:
                raise ValueError(f"Field 'timestamp' is required for rule type '{self.type.value}'")
            if self.action is None:
                raise ValueError(f"Field 'action' is required for rule type '{self.type.value}'")
            return self

        if self.type in (RuleTypeEnum.TIME_WINDOW, RuleTypeEnum.INTERVAL_WINDOW):
            if not self.startTime:
                raise ValueError(f"Field 'startTime' is required for rule type '{self.type.value}'")
            if not self.endTime:
                raise ValueError(f"Field 'endTime' is required for rule type '{self.type.value}'")
            _validate_time_of_day("startTime", self.startTime)
            _validate_time_of_day("endTime", self.endTime)
            if self.startAction is None and self.action is not None:
                self.startAction = self.action
            if self.startAction is None:
                raise ValueError(f"Field 'startAction' is required for rule type '{self.type.value}'")
            if self.endAction is None:
                raise ValueError(f"Field 'endAction' is required for rule type '{self.type.value}'")
            return self

        if self.type == RuleTypeEnum.PERIODIC:
            if self.intervalMs is None and self.intervalSeconds is None:
                raise ValueError("Either 'intervalMs' or 'intervalSeconds' is required for rule type 'periodic'")
            if self.action is None:
                raise ValueError("Field 'action' is required for rule type 'periodic'")
            return self

        return self


class RulesConfigSchema(BaseModel):
    rules: List[RuleItemSchema] = Field(default_factory=list)
