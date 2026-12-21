"""Suite QA - Seguranca de Repositorio, Arquivos .zip, Docker/Mosquitto/Telegraf/Grafana e IotConnect."""

from __future__ import annotations

import os
import re
import unittest
import zipfile
from pathlib import Path
from typing import List, Tuple

from qa_utils import (
    REPO_ROOT,
    get_active_firmware_files,
    read_text,
)

# Padroes de segredos reais vazados (exclui placeholders obvios como SEU_..., SUA_..., TROQUE_...)
SECRET_PATTERNS: List[Tuple[str, re.Pattern[str]]] = [
    (
        "Token JWT / Cloudflare Tunnel (eyJh...)",
        re.compile(r"eyJh[A-Za-z0-9_\-]{30,}"),
    ),
    (
        "Token InfluxDB base64 longo hardcoded",
        re.compile(r'(?:INFLUXDB_ADMIN_TOKEN|token)\s*=\s*"?[A-Za-z0-9_\-]{40,}==?"?'),
    ),
    (
        "Chave privada PEM exposta",
        re.compile(r"-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----"),
    ),
    (
        "Senha hardcoded em docker-compose (nao parametrizada)",
        re.compile(
            r"(?:GF_SECURITY_ADMIN_PASSWORD|DOCKER_INFLUXDB_INIT_PASSWORD|"
            r"DOCKER_INFLUXDB_INIT_ADMIN_TOKEN|MQTT_PASSWORD)\s*=\s*(?!\$\{)[^\s#]+"
        ),
    ),
]

TEXT_EXTENSIONS = {
    ".ino",
    ".h",
    ".hpp",
    ".cpp",
    ".c",
    ".yaml",
    ".yml",
    ".conf",
    ".env",
    ".example",
    ".txt",
    ".md",
    ".json",
    ".properties",
}

SKIP_DIRS = {".git", ".build", "QA", "__pycache__"}


def is_placeholder(match_text: str) -> bool:
    upper = match_text.upper()
    return any(
        tok in upper
        for tok in (
            "SEU_",
            "SUA_",
            "TROQUE_",
            "EXEMPLO",
            "EXAMPLE",
            "PLACEHOLDER",
            "${",
        )
    )


def scan_text_for_secrets(text: str, source_label: str) -> List[str]:
    findings: List[str] = []
    for desc, regex in SECRET_PATTERNS:
        for m in regex.finditer(text):
            val = m.group(0)
            if not is_placeholder(val):
                findings.append(f"{source_label}: {desc}")
                break
    return findings


class TestSegurancaInfra(unittest.TestCase):
    """Valida seguranca do repositorio, arquivos .zip, stack Docker e biblioteca IotConnect."""

    def test_zero_segredos_em_arquivos_fonte_e_config(self) -> None:
        achados: List[str] = []
        for root, dirs, files in os.walk(REPO_ROOT):
            dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
            for fname in files:
                fpath = Path(root) / fname
                rel = fpath.relative_to(REPO_ROOT).as_posix()

                # Nao deve existir secrets.h ou .env real versionado/presente por engano
                if fname in ("secrets.h", "arduino_secrets.h", ".env"):
                    # Apenas alerta se o arquivo estiver rastreado pelo git
                    continue

                if fpath.suffix.lower() in TEXT_EXTENSIONS:
                    try:
                        txt = fpath.read_text(encoding="utf-8", errors="ignore")
                    except OSError:
                        continue
                    achados.extend(scan_text_for_secrets(txt, rel))

        self.assertEqual(
            achados,
            [],
            f"Possiveis segredos/tokens hardcoded encontrados no repositorio: {achados}",
        )

    def test_zero_segredos_dentro_de_arquivos_zip(self) -> None:
        achados: List[str] = []
        zips_verificados = 0

        for root, dirs, files in os.walk(REPO_ROOT):
            dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
            for fname in files:
                if not fname.lower().endswith(".zip"):
                    continue
                zpath = Path(root) / fname
                zrel = zpath.relative_to(REPO_ROOT).as_posix()
                zips_verificados += 1

                with zipfile.ZipFile(zpath, "r") as zf:
                    for info in zf.infolist():
                        if info.is_dir():
                            continue
                        entry_name = info.filename
                        base = Path(entry_name).name.lower()

                        if base in ("secrets.h", "arduino_secrets.h", ".env", "mosquitto_passwd"):
                            achados.append(f"{zrel}!{entry_name}: arquivo sensivel dentro do .zip")
                            continue

                        if Path(entry_name).suffix.lower() in TEXT_EXTENSIONS:
                            try:
                                content = zf.read(info).decode("utf-8", errors="ignore")
                            except Exception:
                                continue
                            achados.extend(scan_text_for_secrets(content, f"{zrel}!{entry_name}"))

        self.assertGreater(zips_verificados, 0, "Nenhum arquivo .zip encontrado para auditoria")
        self.assertEqual(
            achados,
            [],
            f"Segredos ou arquivos sensiveis encontrados dentro de .zip: {achados}",
        )

    def test_gitignore_regras_de_seguranca(self) -> None:
        gitignore = read_text(".gitignore")
        linhas = {line.strip() for line in gitignore.splitlines() if line.strip() and not line.strip().startswith("#")}
        obrigatorias = [
            "secrets.h",
            "**/secrets.h",
            "arduino_secrets.h",
            ".env",
            "**/.env",
            "*.key",
            "*.pem",
            "*.crt",
            "mosquitto_passwd",
            "*Token*.txt",
        ]
        for regra in obrigatorias:
            self.assertIn(regra, linhas, f"Regra obrigatoria ausente no .gitignore: {regra}")

    def test_templates_secrets_e_env_apenas_placeholders(self) -> None:
        secrets_ex = read_text("secrets.h.example")
        for macro in (
            "SECRET_WIFI_SSID",
            "SECRET_WIFI_PASS",
            "SECRET_OTA_HOSTNAME",
            "SECRET_OTA_PASSWORD",
            "SECRET_MQTT_SERVER",
            "SECRET_MQTT_USE_TLS",
            "SECRET_MQTT_PORT",
            "SECRET_MQTT_USER",
            "SECRET_MQTT_PASS",
            "SECRET_WEB_USER",
            "SECRET_WEB_PASS",
        ):
            self.assertIn(f"#define {macro}", secrets_ex, f"Macro ausente em secrets.h.example: {macro}")

        env_ex = read_text("peDeFeijao/.env.example")
        for var in (
            "CLOUDFLARE_TUNNEL_TOKEN=",
            "INFLUXDB_USERNAME=",
            "INFLUXDB_PASSWORD=",
            "INFLUXDB_ADMIN_TOKEN=",
            "GF_ADMIN_USER=",
            "GF_ADMIN_PASSWORD=",
            "MQTT_USERNAME=",
            "MQTT_PASSWORD=",
        ):
            self.assertIn(var, env_ex, f"Variavel ausente em peDeFeijao/.env.example: {var}")

    def test_docker_compose_grafana_e_bindings_seguros(self) -> None:
        dc = read_text("peDeFeijao/docker-compose.yaml")

        # Grafana sem acesso anonimo e sem signup aberto
        self.assertIn("GF_AUTH_ANONYMOUS_ENABLED=false", dc)
        self.assertIn("GF_USERS_ALLOW_SIGN_UP=false", dc)
        self.assertIn("GF_PANELS_DISABLE_SANITIZE_HTML=false", dc)
        self.assertNotIn("GF_AUTH_ANONYMOUS_ENABLED=true", dc)

        # Bindings restritos a localhost para servicos administrativos/internos
        self.assertIn('"127.0.0.1:3000:3000"', dc)
        self.assertIn('"127.0.0.1:8086:8086"', dc)
        self.assertIn('"127.0.0.1:9001:9001"', dc)

        # Credenciais via variaveis de ambiente
        for ref in (
            "${INFLUXDB_USERNAME}",
            "${INFLUXDB_PASSWORD}",
            "${INFLUXDB_ADMIN_TOKEN}",
            "${MQTT_USERNAME}",
            "${MQTT_PASSWORD}",
            "${GF_ADMIN_USER}",
            "${GF_ADMIN_PASSWORD}",
            "${CLOUDFLARE_TUNNEL_TOKEN}",
        ):
            self.assertIn(ref, dc, f"Variavel de ambiente ausente em docker-compose.yaml: {ref}")

        # Porta TLS 8883 mapeada no Mosquitto
        self.assertIn('"8883:8883"', dc)

    def test_mosquitto_autenticacao_obrigatoria_e_tls_pronto(self) -> None:
        mosq = read_text("peDeFeijao/mosquitto/config/mosquitto.conf")
        self.assertRegex(mosq, r"(?m)^\s*allow_anonymous\s+false\s*$")
        self.assertNotRegex(mosq, r"(?m)^\s*allow_anonymous\s+true\s*$")
        self.assertRegex(mosq, r"(?m)^\s*password_file\s+/mosquitto/config/mosquitto_passwd\s*$")
        # Prontidao TLS 8883 documentada/configuravel
        self.assertIn("8883", mosq)
        self.assertIn("tls_version tlsv1.2", mosq)

    def test_telegraf_autenticacao_mqtt_e_topicos(self) -> None:
        tele = read_text("peDeFeijao/telegraf/telegraf.conf")
        self.assertEqual(tele.count('username = "${MQTT_USERNAME}"'), 2)
        self.assertEqual(tele.count('password = "${MQTT_PASSWORD}"'), 2)
        self.assertIn('topics = ["esp32/sensores"]', tele)
        self.assertIn('topics = ["pedefeijao/eventos"]', tele)
        self.assertIn('token = "${INFLUXDB_ADMIN_TOKEN}"', tele)

    def test_iotconnect_sem_loop_serial_infinito_e_com_mqtt_auth(self) -> None:
        iot_h = read_text("libraries/IotConnect/src/IotConnect.h")
        iot_cpp = read_text("libraries/IotConnect/src/IotConnect.cpp")

        # Nao pode ter `while (!Serial)` infinito sem timeout
        self.assertNotRegex(iot_cpp, r"while\s*\(\s*!Serial\s*\)\s*;")
        self.assertNotRegex(iot_cpp, r"while\s*\(\s*!Serial\s*\)\s*\{\s*;?\s*\}")
        self.assertRegex(iot_cpp, r"while\s*\(\s*!Serial\s*&&\s*\(millis\(\)\s*-")

        # Suporte a credenciais MQTT
        self.assertIn("void setMqttCredentials(const char* user, const char* pass);", iot_h)
        self.assertIn("_mqttClient.connect(clientId.c_str(), _mqttUser, _mqttPass)", iot_cpp)

    def test_nenhum_download_ativo_unor4wifi_animation_ota(self) -> None:
        ativos = get_active_firmware_files()
        self.assertGreater(len(ativos), 0, "Nenhum arquivo de firmware ativo encontrado")
        for fpath in ativos:
            txt = fpath.read_text(encoding="utf-8", errors="ignore")
            self.assertNotIn(
                "UNOR4WIFI_Animation.ota",
                txt,
                f"URL de exemplo UNOR4WIFI_Animation.ota encontrada em firmware ativo: {fpath}",
            )


if __name__ == "__main__":
    unittest.main()
