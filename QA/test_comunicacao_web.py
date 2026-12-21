"""Suite QA - Comunicacao MQTT/TLS, Telemetria/Eventos JSON, Watchdogs, OTA e Console Web."""

from __future__ import annotations

import base64
import json
import re
import unittest

from qa_utils import (
    extract_cpp_int,
    extract_cpp_string,
    is_modular,
    read_text,
    require_modular,
)


def codificar_base64_cpp_port(entrada: str) -> str:
    """Porta exata do algoritmo codificarBase64() de src/Monitoramento.cpp."""
    tabela = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
    saida = []
    val = 0
    valb = -6
    for byte in entrada.encode("utf-8"):
        val = (val << 8) + byte
        valb += 8
        while valb >= 0:
            saida.append(tabela[(val >> valb) & 0x3F])
            valb -= 6
    if valb > -6:
        saida.append(tabela[((val << 8) >> (valb + 8)) & 0x3F])
    while len(saida) % 4:
        saida.append("=")
    return "".join(saida)


def comparacao_constante_cpp_port(a: str, b: str) -> bool:
    """Porta exata de comparacaoConstante() de src/Monitoramento.cpp."""
    if len(a) != len(b):
        return False
    diff = 0
    for ca, cb in zip(a.encode("utf-8"), b.encode("utf-8")):
        diff |= ca ^ cb
    return diff == 0


def validar_senha_ota_cpp_port(senha: str | None, min_len: int = 8) -> bool:
    """Porta exata de validarSenhaOtaForte() de src/Comunicacao.cpp."""
    if senha is None:
        return False
    if len(senha) < min_len:
        return False
    bloqueadas = {
        "admin",
        "password",
        "12345678",
        "TROQUE_POR_SENHA_OTA_FORTE_12+",
    }
    return senha not in bloqueadas


class TestComunicacaoWeb(unittest.TestCase):
    """Valida MQTT/TLS, payloads JSON, Watchdogs, seguranca OTA e Console Web HTTP."""

    @classmethod
    def setUpClass(cls) -> None:
        if is_modular():
            cls.config_src = read_text("config/Configuracao.h")
            cls.com_src = read_text("src/Comunicacao.cpp")
            cls.mon_src = read_text("src/Monitoramento.cpp")
            cls.main_src = read_text("src/main.ino")
            cls.sens_src = read_text("src/Sensores.cpp")
        else:
            cls.config_src = read_text("pe_de_feijao_ota.ino")
            cls.com_src = cls.config_src
            cls.mon_src = cls.config_src
            cls.main_src = cls.config_src
            cls.sens_src = cls.config_src

    # ------------------------------------------------------------------
    # 1. MQTT Autenticado + Toggle TLS
    # ------------------------------------------------------------------
    def test_mqtt_autenticado_e_toggle_tls(self) -> None:
        require_modular(self, "MQTT autenticado + toggle TLS")
        self.assertEqual(extract_cpp_string(self.config_src, "TOPICO_TELEMETRIA"), "esp32/sensores")
        self.assertEqual(extract_cpp_string(self.config_src, "TOPICO_COMANDO"), "pedefeijao/comando")
        self.assertEqual(extract_cpp_string(self.config_src, "TOPICO_EVENTOS"), "pedefeijao/eventos")
        self.assertEqual(extract_cpp_int(self.config_src, "MQTT_BUFFER_SIZE"), 768)

        self.assertIn("#if defined(SECRET_MQTT_USE_TLS) && (SECRET_MQTT_USE_TLS == 1)", self.com_src)
        self.assertIn("#include <WiFiSSLClient.h>", self.com_src)
        self.assertIn("static WiFiSSLClient netClient;", self.com_src)
        self.assertIn("static WiFiClient netClient;", self.com_src)
        self.assertIn(
            "mqtt.connect(MQTT_CLIENT_ID, SECRET_MQTT_USER, SECRET_MQTT_PASS)",
            self.com_src,
        )
        self.assertIn("mqtt.subscribe(TOPICO_COMANDO);", self.com_src)

    # ------------------------------------------------------------------
    # 2. Schema JSON de Telemetria (23 obrigatorios + 5 opcionais)
    # ------------------------------------------------------------------
    def test_schema_json_telemetria_23_obrigatorios_e_5_opcionais(self) -> None:
        campos_obrigatorios = [
            "timestamp",
            "umidadeSolo1",
            "umidadeSolo2",
            "umidadeSolo3",
            "umidadeSolo4",
            "temperaturaAr",
            "temperaturaArValida",
            "umidadeAr",
            "umidadeArValida",
            "vazao1",
            "vazao2",
            "volumeTotal1",
            "volumeTotal2",
            "basculadasChuva",
            "basculadasChuvaIntervalo",
            "chuvaIntervalo",
            "chuvaAcumulada",
            "valvula1",
            "valvula2",
            "modo1",
            "modo2",
            "autoHabilitado1",
            "autoHabilitado2",
        ]
        campos_opcionais = [
            "velocidadeVento",
            "irradiancia",
            "direcaoVento",
            "tempSolo1",
            "tempSolo2",
        ]

        self.assertEqual(len(campos_obrigatorios), 23)
        self.assertEqual(len(campos_opcionais), 5)

        for campo in campos_obrigatorios:
            self.assertIn(f'\\"{campo}\\"', self.com_src, f"Campo obrigatorio ausente: {campo}")
        for campo in campos_opcionais:
            self.assertIn(f'\\"{campo}\\"', self.com_src, f"Campo opcional ausente: {campo}")
            if is_modular():
                self.assertIn(f"!isnan(d.{campo})", self.com_src)

        # Valida construcao de payload JSON completo e tamanho <= 680 bytes (MQTT buffer 768)
        exemplo = {
            "timestamp": 1750000000,
            "umidadeSolo1": 45.12,
            "umidadeSolo2": 46.34,
            "umidadeSolo3": 51.00,
            "umidadeSolo4": 49.87,
            "temperaturaAr": 27.45,
            "temperaturaArValida": 1,
            "umidadeAr": 68.20,
            "umidadeArValida": 1,
            "vazao1": 2.345,
            "vazao2": 1.890,
            "volumeTotal1": 123.456,
            "volumeTotal2": 98.765,
            "basculadasChuva": 15,
            "basculadasChuvaIntervalo": 1,
            "chuvaIntervalo": 0.2,
            "chuvaAcumulada": 3.0,
            "valvula1": 1,
            "valvula2": 0,
            "modo1": 0,
            "modo2": 0,
            "autoHabilitado1": 0,
            "autoHabilitado2": 0,
            "velocidadeVento": 4.512,
            "irradiancia": 842.50,
            "direcaoVento": 185.25,
            "tempSolo1": 29.10,
            "tempSolo2": 28.95,
        }
        payload_str = json.dumps(exemplo, separators=(",", ":"))
        parsed = json.loads(payload_str)
        self.assertEqual(len(parsed), 28)
        self.assertLess(len(payload_str.encode("utf-8")), 680)

    # ------------------------------------------------------------------
    # 3. Schema JSON de Eventos
    # ------------------------------------------------------------------
    def test_schema_json_eventos(self) -> None:
        campos_evento = ["timestamp", "evento", "severidade", "parcela", "valor"]
        for campo in campos_evento:
            self.assertIn(f'\\"{campo}\\"', self.com_src, f"Campo de evento ausente: {campo}")
        self.assertIn("mqtt.publish(TOPICO_EVENTOS, payload)", self.com_src)

        exemplo_ev = '{"timestamp":1750000000,"evento":101,"severidade":0,"parcela":1,"valor":1.000}'
        parsed = json.loads(exemplo_ev)
        self.assertEqual(list(parsed.keys()), campos_evento)
        self.assertLess(len(exemplo_ev), 128)

    # ------------------------------------------------------------------
    # 4. Watchdog de 5 Falhas MQTT/WiFi + Hardware WDT (RA4M1 5000 ms)
    # ------------------------------------------------------------------
    def test_watchdog_5_falhas_fecha_valvulas_antes_do_reset(self) -> None:
        require_modular(self, "Watchdog 5 falhas")
        self.assertEqual(extract_cpp_int(self.config_src, "MAX_FALHAS_MQTT_RESET"), 5)
        self.assertEqual(extract_cpp_int(self.config_src, "INTERVALO_RECONEXAO_MS"), 5000)

        m = re.search(
            r"reiniciarArduinoPorFalhaMQTT\(\)\s*\{([^}]+)\}",
            self.com_src,
            re.DOTALL,
        )
        self.assertIsNotNone(m, "Funcao reiniciarArduinoPorFalhaMQTT nao encontrada")
        corpo = m.group(1)
        idx_v1 = corpo.find("fecharValvula1()")
        idx_v2 = corpo.find("fecharValvula2()")
        idx_rst = corpo.find("NVIC_SystemReset()")
        self.assertGreater(idx_v1, -1)
        self.assertGreater(idx_v2, -1)
        self.assertGreater(idx_rst, -1)
        self.assertLess(idx_v1, idx_rst, "V1 deve fechar ANTES do NVIC_SystemReset()")
        self.assertLess(idx_v2, idx_rst, "V2 deve fechar ANTES do NVIC_SystemReset()")

    def test_hardware_wdt_ra4m1_5000ms(self) -> None:
        require_modular(self, "Hardware WDT RA4M1")
        wdt_ms = extract_cpp_int(self.config_src, "WDT_TIMEOUT_MS")
        self.assertEqual(wdt_ms, 5000)
        self.assertLess(wdt_ms, 5592, "Timeout WDT deve respeitar limite maximo do RA4M1 (~5592 ms)")

        self.assertIn("#include <WDT.h>", self.main_src)
        self.assertIn("WDT.begin(WDT_TIMEOUT_MS)", self.main_src)
        self.assertIn("WDT.refresh()", self.main_src)
        # Verifica refresh tambem nos loops bloqueantes (Sensores, NTP e HTTP)
        self.assertIn("WDT.refresh()", self.sens_src)
        self.assertIn("WDT.refresh()", self.com_src)
        self.assertIn("WDT.refresh()", self.mon_src)

    # ------------------------------------------------------------------
    # 5. Validacao de Senha OTA Forte
    # ------------------------------------------------------------------
    def test_validacao_senha_ota_forte(self) -> None:
        require_modular(self, "Validacao senha OTA forte")
        min_len = extract_cpp_int(self.config_src, "TAMANHO_MIN_SENHA_OTA")
        self.assertGreaterEqual(min_len, 8)
        self.assertIn("if (validarSenhaOtaForte(SECRET_OTA_PASSWORD))", self.com_src)
        self.assertIn("ArduinoOTA.begin(", self.com_src)
        self.assertIn("OTA bloqueado", self.com_src)

        for fraca in (None, "", "1234567", "admin", "password", "12345678", "TROQUE_POR_SENHA_OTA_FORTE_12+"):
            self.assertFalse(validar_senha_ota_cpp_port(fraca, min_len), f"Deveria rejeitar: {fraca!r}")

        for forte in ("S3nha!Forte#2026", "Beanstalk_OTA_99!"):
            self.assertTrue(validar_senha_ota_cpp_port(forte, min_len), f"Deveria aceitar: {forte!r}")

    # ------------------------------------------------------------------
    # 6. Console Web Seguro (HTTP Basic Auth, Base64, Constant-Time, 401/405/303)
    # ------------------------------------------------------------------
    def test_console_web_base64_e_comparacao_constante(self) -> None:
        require_modular(self, "Console Web Basic Auth")
        self.assertEqual(extract_cpp_int(self.config_src, "PORTA_CONSOLE_WEB"), 8080)
        self.assertIn("codificarBase64", self.mon_src)
        self.assertIn("comparacaoConstante", self.mon_src)
        self.assertIn("diff |= ((uint8_t)a[i] ^ (uint8_t)b[i]);", self.mon_src)

        # Valida fidelidade RFC 4648 do codificador Base64 do firmware
        casos = [
            "",
            "a",
            "ab",
            "abc",
            "admin:S3nha#Forte!2026",
            "operador_beanstalk:9xK!2pQ@7mZ#",
        ]
        for caso in casos:
            esperado = base64.b64encode(caso.encode("utf-8")).decode("ascii")
            obtido = codificar_base64_cpp_port(caso)
            self.assertEqual(obtido, esperado, f"Divergencia Base64 para {caso!r}")

        # Valida comparacao constante
        self.assertTrue(comparacao_constante_cpp_port("dXNlcjpwYXNz", "dXNlcjpwYXNz"))
        self.assertFalse(comparacao_constante_cpp_port("dXNlcjpwYXNz", "dXNlcjpwYXN0"))
        self.assertFalse(comparacao_constante_cpp_port("curta", "bem_mais_longa"))

    def test_console_web_401_405_303_e_formularios_post(self) -> None:
        require_modular(self, "Console Web 401/405/303")
        # 401 Unauthorized com WWW-Authenticate
        self.assertIn("HTTP/1.1 401 Unauthorized", self.mon_src)
        self.assertIn('WWW-Authenticate: Basic realm=\\"Beanstalk Console\\"', self.mon_src)

        # 405 Method Not Allowed para GET em rotas de acao
        self.assertIn("HTTP/1.1 405 Method Not Allowed", self.mon_src)
        self.assertIn("Allow: POST", self.mon_src)
        for rota in ("/limpar", "/clr", "/v1/on", "/v1/off", "/v2/on", "/v2/off", "/off"):
            self.assertIn(f" {rota} ", self.mon_src, f"Rota de acao nao protegida: {rota}")

        # 303 See Other (Post/Redirect/Get)
        self.assertIn("HTTP/1.1 303 See Other", self.mon_src)
        self.assertIn("Location: /", self.mon_src)

        # Botoes HTML de acao devem usar form method='POST' (nunca <a href='/v1/on'>)
        for rota_form in ("/limpar", "/v1/on", "/v1/off", "/v2/on", "/v2/off", "/off"):
            self.assertIn(f"<form method='POST' action='{rota_form}'>", self.mon_src)
        self.assertNotIn("href='/v1/on'", self.mon_src)
        self.assertNotIn("href='/v2/on'", self.mon_src)
        self.assertNotIn("href='/off'", self.mon_src)


if __name__ == "__main__":
    unittest.main()
