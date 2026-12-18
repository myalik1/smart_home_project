import pytest
from pydantic import ValidationError

from gateway.config import PROJECT_ROOT, Settings, settings
from gateway.main import app

_MANAGED_ENV_VARS = (
    "APP_NAME",
    "APP_VERSION",
    "DEBUG",
    "HOST",
    "PORT",
    "MQTT_BROKER_HOST",
    "MQTT_BROKER_PORT",
    "MQTT_CLIENT_ID",
    "MQTT_TOPIC_PREFIX",
    "SQLITE_DB_PATH",
    "RULES_CONFIG_PATH",
)


def _clear_gateway_env(monkeypatch: pytest.MonkeyPatch) -> None:
    for var in _MANAGED_ENV_VARS:
        monkeypatch.delenv(var, raising=False)


def test_settings_defaults_without_env_file(monkeypatch: pytest.MonkeyPatch) -> None:
    _clear_gateway_env(monkeypatch)
    cfg = Settings(_env_file=None)

    assert cfg.host == "0.0.0.0"
    assert cfg.port == 8001
    assert cfg.debug is False


def test_settings_override_from_environment(monkeypatch: pytest.MonkeyPatch) -> None:
    _clear_gateway_env(monkeypatch)
    monkeypatch.setenv("HOST", "127.0.0.1")
    monkeypatch.setenv("PORT", "9001")
    monkeypatch.setenv("DEBUG", "true")

    cfg = Settings(_env_file=None)

    assert cfg.host == "127.0.0.1"
    assert cfg.port == 9001
    assert cfg.debug is True


@pytest.mark.parametrize("bad_port", ["0", "-1", "65536", "not_a_port"])
def test_settings_rejects_invalid_port(
    monkeypatch: pytest.MonkeyPatch, bad_port: str
) -> None:
    _clear_gateway_env(monkeypatch)
    monkeypatch.setenv("PORT", bad_port)

    with pytest.raises(ValidationError):
        Settings(_env_file=None)


def test_env_example_matches_settings_defaults(monkeypatch: pytest.MonkeyPatch) -> None:
    _clear_gateway_env(monkeypatch)
    defaults = Settings(_env_file=None)
    from_example = Settings(_env_file=str(PROJECT_ROOT / "gateway" / ".env.example"))

    assert from_example.app_name == defaults.app_name
    assert from_example.app_version == defaults.app_version
    assert from_example.debug == defaults.debug
    assert from_example.host == defaults.host
    assert from_example.port == defaults.port
    assert from_example.mqtt_broker_host == defaults.mqtt_broker_host
    assert from_example.mqtt_broker_port == defaults.mqtt_broker_port
    assert from_example.mqtt_client_id == defaults.mqtt_client_id
    assert from_example.mqtt_topic_prefix == defaults.mqtt_topic_prefix
    assert from_example.sqlite_db_path == defaults.sqlite_db_path
    assert from_example.rules_config_path == defaults.rules_config_path


def test_fastapi_app_debug_matches_settings() -> None:
    assert app.debug is settings.debug
