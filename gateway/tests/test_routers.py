from concurrent.futures import ThreadPoolExecutor
import inspect
from pathlib import Path
import pytest
from gateway.config import settings

from fastapi.routing import APIRoute
from fastapi.testclient import TestClient

from gateway.main import app
from gateway.mqtt_service import mqtt_service
from gateway.routers import devices as devices_router
from gateway.routers import history as history_router
from gateway.routers import rules as rules_router
from gateway.schemas import RuleActionSchema, RuleItemSchema, RuleTypeEnum


def test_health_endpoint(client: TestClient) -> None:
    resp = client.get("/api/v1/health")
    assert resp.status_code == 200
    data = resp.json()
    assert data["status"] == "ok"
    assert data["registered_devices_count"] == 5
    assert "active_ws_clients" in data


def test_devices_and_command_endpoints(client: TestClient) -> None:
    # 1. Список всех 5 дефолтных устройств
    resp_all = client.get("/api/v1/devices")
    assert resp_all.status_code == 200
    assert len(resp_all.json()) == 5

    # 2. Неизвестное устройство -> 404
    assert client.get("/api/v1/devices/UnknownDev").status_code == 404

    # 3. Успешная отправка команды при активном брокере -> 200 OK
    mqtt_service._connected = True
    cmd_ok = client.post(
        "/api/v1/devices/Lamp1/command",
        json={"command": "SET_BRIGHTNESS", "value": 75},
    )
    assert cmd_ok.status_code == 200
    assert cmd_ok.json()["status"] == "sent"
    assert cmd_ok.json()["topic"] == "home/lamp1/set"
    assert cmd_ok.json()["payload"] == {"command": "SET_BRIGHTNESS", "value": 75}

    # 4. Отправка команды при отключенном брокере -> 503 Service Unavailable
    mqtt_service._connected = False
    cmd_offline = client.post("/api/v1/devices/Lamp1/command", json={"command": "ON"})
    assert cmd_offline.status_code == 503


def test_history_router_validation_and_queries(client: TestClient, seed_telemetry_db) -> None:
    seed_telemetry_db(device_name="Therm1", timestamp=1000, temperature=20.0)
    seed_telemetry_db(device_name="Therm1", timestamp=2000, temperature=21.0)

    # Обычный запрос истории (DESC)
    r_desc = client.get("/api/v1/devices/Therm1/history?limit=10")
    assert r_desc.status_code == 200
    assert [item["timestamp"] for item in r_desc.json()] == [2000, 1000]

    # Запрос интервала (ASC)
    r_asc = client.get("/api/v1/devices/Therm1/history?start_ts=1000&end_ts=2000")
    assert r_asc.status_code == 200
    assert [item["timestamp"] for item in r_asc.json()] == [1000, 2000]

    # Ошибка 400, если передан только один из параметров интервала или start_ts > end_ts
    assert client.get("/api/v1/devices/Therm1/history?start_ts=1000").status_code == 400
    assert client.get("/api/v1/devices/Therm1/history?start_ts=3000&end_ts=1000").status_code == 400


def test_rules_crud_endpoints(client: TestClient) -> None:
    # Изначально список правил пуст
    r_get = client.get("/api/v1/rules")
    assert r_get.status_code == 200
    assert r_get.json()["rules"] == []

    rule_item = {
        "id": "night_off",
        "type": "point",
        "enabled": True,
        "time": "23:00:00",
        "repeatDaily": True,
        "action": {"device": "Lamp1", "command": {"command": "OFF"}},
    }

    # Добавление правила -> 201 Created
    r_add = client.post("/api/v1/rules/items", json=rule_item)
    assert r_add.status_code == 201
    assert r_add.json()["id"] == "night_off"

    # Повторное добавление с тем же ID -> 409 Conflict
    assert client.post("/api/v1/rules/items", json=rule_item).status_code == 409

    # Полная перезапись через PUT с дубликатами ID -> 400 Bad Request
    r_dup = client.put("/api/v1/rules", json={"rules": [rule_item, rule_item]})
    assert r_dup.status_code == 400

    # Удаление правила -> 200 OK
    r_del = client.delete("/api/v1/rules/items/night_off")
    assert r_del.status_code == 200
    assert r_del.json()["rules"] == []

    # Повторное удаление несуществующего правила -> 404 Not Found
    assert client.delete("/api/v1/rules/items/night_off").status_code == 404


def test_rules_schema_validation_on_post_endpoint(client: TestClient) -> None:
    # Неполный time_window (без endAction) -> 422
    bad_window_no_end = {
        "id": "bad_win_end",
        "type": "time_window",
        "startTime": "08:00:00",
        "endTime": "10:00:00",
        "startAction": {"device": "Lamp1", "command": {"command": "ON"}},
    }
    assert client.post("/api/v1/rules/items", json=bad_window_no_end).status_code == 422

    # Неполный time_window (без startAction) -> 422
    bad_window_no_start = {
        "id": "bad_win_start",
        "type": "time_window",
        "startTime": "08:00:00",
        "endTime": "10:00:00",
        "endAction": {"device": "Lamp1", "command": {"command": "OFF"}},
    }
    assert client.post("/api/v1/rules/items", json=bad_window_no_start).status_code == 422

    # Неполный periodic (без intervalMs / intervalSeconds) -> 422
    bad_periodic = {
        "id": "bad_periodic",
        "type": "periodic",
        "action": {"device": "Lamp1", "command": {"command": "ON"}},
    }
    assert client.post("/api/v1/rules/items", json=bad_periodic).status_code == 422

    # Валидные time_window и periodic -> 201 Created
    valid_window = {
        "id": "good_window",
        "type": "time_window",
        "startTime": "08:00:00",
        "endTime": "10:00:00",
        "repeatDaily": True,
        "startAction": {"device": "Lamp1", "command": {"command": "ON"}},
        "endAction": {"device": "Lamp1", "command": {"command": "OFF"}},
    }
    assert client.post("/api/v1/rules/items", json=valid_window).status_code == 201

    valid_periodic = {
        "id": "good_periodic",
        "type": "periodic",
        "intervalSeconds": 30,
        "maxTicks": 5,
        "action": {"device": "Lamp1", "command": {"command": "ON"}},
    }
    assert client.post("/api/v1/rules/items", json=valid_periodic).status_code == 201

    # Пробельный device с валидным topic нормализуется до None, а фоллбэк action -> startAction работает и в API
    normalized_topic_rule = {
        "id": "good_topic_window",
        "type": "time_window",
        "startTime": "09:00:00",
        "endTime": "18:00:00",
        "action": {"device": "   ", "topic": " home/lamp1/set ", "command": {"command": "ON"}},
        "endAction": {"topic": "home/lamp1/set", "command": {"command": "OFF"}},
    }
    r_norm = client.post("/api/v1/rules/items", json=normalized_topic_rule)
    assert r_norm.status_code == 201
    norm_body = r_norm.json()
    assert norm_body["startAction"]["device"] is None
    assert norm_body["startAction"]["topic"] == "home/lamp1/set"

def test_http_endpoints_are_synchronous() -> None:
    http_routes = [
        route
        for route in (
            *app.routes,
            *devices_router.router.routes,
            *history_router.router.routes,
            *rules_router.router.routes,
        )
        if isinstance(route, APIRoute)
    ]

    for route in http_routes:
        assert not inspect.iscoroutinefunction(route.endpoint), (
            f"HTTP route {route.path} ({route.endpoint.__name__}) must be a sync def handler"
        )

    checked_paths = {route.path for route in http_routes}
    assert {
        "/health",
        "/api/v1/health",
        "/devices",
        "/devices/{device_name}",
        "/devices/{device_name}/command",
        "/devices/{device_name}/history",
        "/history",
        "/rules",
        "/rules/items",
        "/rules/items/{rule_id}",
    }.issubset(checked_paths)


def test_rules_concurrent_writes_are_thread_safe(client: TestClient) -> None:
    total_rules = 20

    def _create_rule(idx: int) -> str:
        item = RuleItemSchema(
            id=f"concurrent_rule_{idx}",
            type=RuleTypeEnum.POINT,
            time="08:00:00",
            action=RuleActionSchema(device="Lamp1", command={"command": "ON"}),
        )
        created = rules_router.add_rule_item(item)
        return created.id

    with ThreadPoolExecutor(max_workers=8) as pool:
        created_ids = list(pool.map(_create_rule, range(total_rules)))

    assert len(created_ids) == total_rules

    resp = client.get("/api/v1/rules")
    assert resp.status_code == 200
    saved_ids = {item["id"] for item in resp.json()["rules"]}
    assert saved_ids == {f"concurrent_rule_{idx}" for idx in range(total_rules)}

def test_lifespan_creates_separate_rules_directory(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    custom_rules = tmp_path / "nested_rules" / "rules.json"
    monkeypatch.setattr(settings, "rules_config_path", str(custom_rules))
    assert not custom_rules.parent.exists()

    with TestClient(app) as test_client:
        resp = test_client.get("/api/v1/rules")
        assert resp.status_code == 200
        assert resp.json()["rules"] == []

    assert custom_rules.exists()
