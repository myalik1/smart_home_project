import pytest
from pydantic import ValidationError

from gateway.schemas import (
    CommandRequest,
    CommandTypeEnum,
    DeviceTelemetrySchema,
    RuleActionSchema,
    RuleItemSchema,
    RuleTypeEnum,
    ThermostatModeEnum,
)


def test_command_on_off_valid() -> None:
    cmd = CommandRequest(command=CommandTypeEnum.ON)
    assert cmd.to_mqtt_payload() == {"command": "ON"}


def test_command_set_mode_requires_mode_field() -> None:
    with pytest.raises(ValidationError):
        CommandRequest(command=CommandTypeEnum.SET_MODE)

    cmd = CommandRequest(command=CommandTypeEnum.SET_MODE, mode=ThermostatModeEnum.HEAT)
    assert cmd.to_mqtt_payload() == {"command": "SET_MODE", "mode": "HEAT"}


def test_command_numeric_requires_value_and_passes_out_of_range_for_cpp_clamp() -> None:
    with pytest.raises(ValidationError):
        CommandRequest(command=CommandTypeEnum.SET_BRIGHTNESS)

    # Дробное 80.0 для яркости и целое значение клапана приводятся к int
    cmd_lamp = CommandRequest(command=CommandTypeEnum.SET_BRIGHTNESS, value=80.0)
    lamp_payload = cmd_lamp.to_mqtt_payload()
    assert lamp_payload == {"command": "SET_BRIGHTNESS", "value": 80}
    assert isinstance(lamp_payload["value"], int)

    cmd_rad_int = CommandRequest(command=CommandTypeEnum.SET_VALVE_LEVEL, value=60.0)
    rad_int_payload = cmd_rad_int.to_mqtt_payload()
    assert rad_int_payload == {"command": "SET_VALVE_LEVEL", "value": 60}
    assert isinstance(rad_int_payload["value"], int)

    # Значения вне диапазона (150.5) пропускаются для std::clamp в C++
    cmd_rad = CommandRequest(command=CommandTypeEnum.SET_VALVE_LEVEL, value=150.5)
    assert cmd_rad.to_mqtt_payload() == {"command": "SET_VALVE_LEVEL", "value": 150.5}


def test_telemetry_normalization_and_sqlite_conversion() -> None:
    # Проверка маппинга humidity -> currentHumidity и синхронизации valveLevel
    dto = DeviceTelemetrySchema.model_validate(
        {
            "deviceName": "Rad1",
            "deviceType": "Radiator",
            "timestamp": 1762605000123,
            "humidity": 48.5,
            "valveLevel": 65,
        }
    )
    assert dto.currentHumidity == 48.5
    assert dto.targetValveLevel == 65
    assert dto.currentValveLevel == 65
    assert dto.timestampIso is not None

    # Проверка фабричного метода from_sqlite_row
    sqlite_row = {
        "device_name": "Plug1",
        "device_type": "Plug",
        "serial_number": "P-100",
        "timestamp": 1762605005000,
        "is_on": 1,
        "power": 1250.5,
    }
    from_db = DeviceTelemetrySchema.from_sqlite_row(sqlite_row)
    assert from_db.deviceName == "Plug1"
    assert from_db.isOn is True
    assert from_db.currentPower == 1250.5


def test_rule_action_requires_device_or_topic() -> None:
    with pytest.raises(ValidationError):
        RuleActionSchema(command={"command": "ON"})

    with pytest.raises(ValidationError):
        RuleActionSchema(device="   ", topic="", command={"command": "ON"})

    normalized_action = RuleActionSchema(
        device="   ",
        topic=" home/lamp1/set ",
        command={"command": "ON"},
    )
    assert normalized_action.device is None
    assert normalized_action.topic == "home/lamp1/set"

    rule = RuleItemSchema(
        id="rule_1",
        type=RuleTypeEnum.POINT,
        time="08:00:00",
        action=RuleActionSchema(device="Lamp1", command={"command": "ON"}),
    )
    assert rule.id == "rule_1"

def test_thermostat_is_on_fallback_when_missing_in_incoming_json() -> None:
    heat = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Therm1", "deviceType": "Thermostat", "mode": "HEAT"}
    )
    assert heat.isOn is True

    cool = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Therm1", "deviceType": "Thermostat", "mode": "cool"}
    )
    assert cool.isOn is True

    off = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Therm1", "deviceType": "Thermostat", "mode": "OFF"}
    )
    assert off.isOn is False

    explicit = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Therm1", "deviceType": "Thermostat", "mode": "HEAT", "isOn": False}
    )
    assert explicit.isOn is False

def test_rule_item_valid_for_all_rule_types() -> None:
    action = RuleActionSchema(device="Lamp1", command={"command": "ON"})
    end_action = RuleActionSchema(device="Lamp1", command={"command": "OFF"})

    point = RuleItemSchema(id="r_point", type=RuleTypeEnum.POINT, time="07:30:00", action=action)
    assert point.time == "07:30:00"

    tod = RuleItemSchema(id="r_tod", type=RuleTypeEnum.TIME_OF_DAY, time="23:59:59", action=action)
    assert tod.type == RuleTypeEnum.TIME_OF_DAY

    ts_rule = RuleItemSchema(id="r_ts", type=RuleTypeEnum.TIMESTAMP, timestamp=1762605000, action=action)
    assert ts_rule.timestamp == 1762605000

    abs_rule = RuleItemSchema(id="r_abs", type=RuleTypeEnum.POINT_ABSOLUTE, timestamp=1762605000000, action=action)
    assert abs_rule.timestamp == 1762605000000

    win = RuleItemSchema(
        id="r_win",
        type=RuleTypeEnum.TIME_WINDOW,
        startTime="09:00:00",
        endTime="18:00:00",
        startAction=action,
        endAction=end_action,
    )
    assert win.startAction is not None and win.endAction is not None

    periodic_ms = RuleItemSchema(id="r_p_ms", type=RuleTypeEnum.PERIODIC, intervalMs=500, action=action)
    assert periodic_ms.intervalMs == 500

    periodic_sec = RuleItemSchema(
        id="r_p_sec",
        type=RuleTypeEnum.PERIODIC,
        intervalSeconds=60,
        maxTicks=5,
        action=action,
    )
    assert periodic_sec.intervalSeconds == 60
    assert periodic_sec.maxTicks == 5

    win_fallback = RuleItemSchema.model_validate(
        {
            "id": "r_win_fallback",
            "type": "time_window",
            "startTime": "08:00:00",
            "endTime": "20:00:00",
            "action": {"device": "Lamp1", "command": {"command": "ON"}},
            "endAction": {"device": "Lamp1", "command": {"command": "OFF"}},
        }
    )
    assert win_fallback.startAction is not None
    assert win_fallback.startAction.device == "Lamp1"


@pytest.mark.parametrize(
    "payload",
    [
        # whitespace-only id
        {
            "id": "   ",
            "type": "point",
            "time": "08:00:00",
            "action": {"device": "Lamp1", "command": {"command": "ON"}},
        },
        # point / time_of_day missing time or action, or invalid HH:MM:SS
        {"id": "bad_pt_no_time", "type": "point", "action": {"device": "Lamp1", "command": {"command": "ON"}}},
        {"id": "bad_pt_no_act", "type": "point", "time": "08:00:00"},
        {"id": "bad_pt_hour", "type": "time_of_day", "time": "25:00:00", "action": {"device": "Lamp1", "command": {"command": "ON"}}},
        # timestamp / point_absolute missing/negative timestamp or missing action
        {"id": "bad_ts_no_ts", "type": "timestamp", "action": {"device": "Lamp1", "command": {"command": "ON"}}},
        {"id": "bad_ts_neg", "type": "timestamp", "timestamp": -1, "action": {"device": "Lamp1", "command": {"command": "ON"}}},
        {"id": "bad_ts_no_act", "type": "point_absolute", "timestamp": 1762605000},
        # time_window / interval_window missing startTime/endTime/startAction/endAction or invalid time
        {
            "id": "bad_win_no_end_act",
            "type": "time_window",
            "startTime": "09:00:00",
            "endTime": "18:00:00",
            "startAction": {"device": "Lamp1", "command": {"command": "ON"}},
        },
        {
            "id": "bad_win_no_start_act",
            "type": "interval_window",
            "startTime": "09:00:00",
            "endTime": "18:00:00",
            "endAction": {"device": "Lamp1", "command": {"command": "OFF"}},
        },
        {
            "id": "bad_win_no_end_time",
            "type": "time_window",
            "startTime": "09:00:00",
            "startAction": {"device": "Lamp1", "command": {"command": "ON"}},
            "endAction": {"device": "Lamp1", "command": {"command": "OFF"}},
        },
        {
            "id": "bad_win_minute",
            "type": "time_window",
            "startTime": "12:60:00",
            "endTime": "18:00:00",
            "startAction": {"device": "Lamp1", "command": {"command": "ON"}},
            "endAction": {"device": "Lamp1", "command": {"command": "OFF"}},
        },
        # periodic missing interval or action
        {"id": "bad_per_no_int", "type": "periodic", "action": {"device": "Lamp1", "command": {"command": "ON"}}},
        {"id": "bad_per_no_act", "type": "periodic", "intervalSeconds": 10},
    ],
)
def test_rule_item_rejects_incomplete_or_invalid_rules(payload: dict) -> None:
    with pytest.raises(ValidationError):
        RuleItemSchema.model_validate(payload)

def test_radiator_valve_level_normalization_matches_cpp() -> None:
    # 1. Both current and target -> valveLevel tracks currentValveLevel
    t1 = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Rad1", "deviceType": "Radiator", "targetValveLevel": 80, "currentValveLevel": 30}
    )
    assert (t1.valveLevel, t1.currentValveLevel, t1.targetValveLevel) == (30, 30, 80)

    # 2. Explicit currentValveLevel == 0 with non-zero target -> valveLevel stays 0
    t2 = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Rad1", "deviceType": "Radiator", "targetValveLevel": 80, "currentValveLevel": 0}
    )
    assert (t2.valveLevel, t2.currentValveLevel, t2.targetValveLevel) == (0, 0, 80)

    # 3. Only targetValveLevel -> valveLevel falls back to targetValveLevel
    t3 = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Rad1", "deviceType": "Radiator", "targetValveLevel": 75}
    )
    assert (t3.valveLevel, t3.currentValveLevel, t3.targetValveLevel) == (75, 0, 75)

    # 4. Legacy valveLevel only -> fills missing current and target
    t4 = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Rad1", "deviceType": "Radiator", "valveLevel": 65}
    )
    assert (t4.valveLevel, t4.currentValveLevel, t4.targetValveLevel) == (65, 65, 65)

    # 5. Legacy valveLevel + explicit currentValveLevel == 0 -> preserves explicit 0, fills missing target
    t5 = DeviceTelemetrySchema.model_validate(
        {"deviceName": "Rad1", "deviceType": "Radiator", "valveLevel": 65, "currentValveLevel": 0}
    )
    assert (t5.valveLevel, t5.currentValveLevel, t5.targetValveLevel) == (65, 0, 65)

    # 6. All three explicitly provided (including valveLevel == 0) -> preserves all explicit values
    t6 = DeviceTelemetrySchema.model_validate(
        {
            "deviceName": "Rad1",
            "deviceType": "Radiator",
            "valveLevel": 0,
            "currentValveLevel": 25,
            "targetValveLevel": 75,
        }
    )
    assert (t6.valveLevel, t6.currentValveLevel, t6.targetValveLevel) == (0, 25, 75)


def test_radiator_valve_level_from_sqlite_row() -> None:
    full_row = DeviceTelemetrySchema.from_sqlite_row(
        {
            "device_name": "Rad1",
            "device_type": "Radiator",
            "timestamp": 1762605005000,
            "is_on": 1,
            "valve_level": 0,
            "target_valve_level": 80,
            "current_valve_level": 0,
        }
    )
    assert (full_row.valveLevel, full_row.currentValveLevel, full_row.targetValveLevel) == (0, 0, 80)

    legacy_row = DeviceTelemetrySchema.from_sqlite_row(
        {
            "device_name": "Rad1",
            "device_type": "Radiator",
            "timestamp": 1762605006000,
            "is_on": 1,
            "valve_level": 65,
        }
    )
    assert (legacy_row.valveLevel, legacy_row.currentValveLevel, legacy_row.targetValveLevel) == (65, 65, 65)
