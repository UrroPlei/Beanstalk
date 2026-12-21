"""Suite QA - Sensores, Calibracao, Matematica, RTC/NTP e Alertas de Umidade."""

from __future__ import annotations

import math
import re
import unittest

from qa_utils import (
    extract_cpp_bool,
    extract_cpp_float,
    extract_cpp_int,
    extract_cpp_int_array,
    extract_cpp_string,
    extract_cpp_token_array,
    is_modular,
    read_text,
    require_modular,
)


def constrain(val: float, low: float, high: float) -> float:
    return max(low, min(high, val))


def calcular_umidade_solo(leitura: int, valor_seco: int, valor_umido: int) -> float:
    umidade = 100.0 * (leitura - valor_seco) / float(valor_umido - valor_seco)
    return constrain(umidade, 0.0, 100.0)


def converter_linear(
    entrada: float, in_min: float, in_max: float, out_min: float, out_max: float
) -> float:
    if in_max == in_min:
        return out_min
    x = constrain(entrada, in_min, in_max)
    return out_min + (x - in_min) * (out_max - out_min) / (in_max - in_min)


class TestSensores(unittest.TestCase):
    """Valida constantes, calibracoes e logica matematica de todos os sensores."""

    @classmethod
    def setUpClass(cls) -> None:
        if is_modular():
            cls.config_src = read_text("config/Configuracao.h")
            cls.sensores_src = read_text("src/Sensores.cpp")
            cls.comunicacao_src = read_text("src/Comunicacao.cpp")
        else:
            cls.config_src = read_text("pe_de_feijao_ota.ino")
            cls.sensores_src = cls.config_src
            cls.comunicacao_src = cls.config_src

    # ------------------------------------------------------------------
    # 1. Sondas de Umidade do Solo (4x ADC 14-bit)
    # ------------------------------------------------------------------
    def test_sondas_solo_constantes_e_pinagem(self) -> None:
        self.assertIn("analogReadResolution(14)", self.sensores_src)

        if is_modular():
            pinos = extract_cpp_token_array(self.config_src, "PIN_SONDA")
            self.assertEqual(pinos, ["A0", "A1", "A2", "A3"])
            adc_seco = extract_cpp_int_array(self.config_src, "ADC_SECO")
            adc_umido = extract_cpp_int_array(self.config_src, "ADC_UMIDO")
            n_amostras = extract_cpp_int(self.config_src, "N_AMOSTRAS_SONDA")
        else:
            adc_seco = extract_cpp_int_array(self.config_src, "SECO")
            adc_umido = extract_cpp_int_array(self.config_src, "UMIDO")
            n_amostras = 20

        self.assertEqual(adc_seco, [15471, 15487, 15469, 15483])
        self.assertEqual(adc_umido, [4095, 4081, 4148, 2200])
        self.assertEqual(n_amostras, 20)

        # Todos os valores devem caber no ADC 14-bit (0..16383) com seco > umido
        for i in range(4):
            self.assertGreater(adc_seco[i], adc_umido[i])
            self.assertLessEqual(adc_seco[i], 16383)
            self.assertGreaterEqual(adc_umido[i], 0)

    def test_sondas_solo_calculo_umidade_e_clamping(self) -> None:
        self.assertIn("constrain(umidade, 0.0f, 100.0f)", self.sensores_src)

        adc_seco = [15471, 15487, 15469, 15483]
        adc_umido = [4095, 4081, 4148, 2200]

        for seco, umido in zip(adc_seco, adc_umido):
            # Exatamente seco -> 0%
            self.assertAlmostEqual(calcular_umidade_solo(seco, seco, umido), 0.0, places=4)
            # Exatamente umido -> 100%
            self.assertAlmostEqual(calcular_umidade_solo(umido, seco, umido), 100.0, places=4)
            # Ponto medio -> ~50%
            meio = (seco + umido) // 2
            self.assertAlmostEqual(calcular_umidade_solo(meio, seco, umido), 50.0, delta=0.1)
            # Acima do seco (clamping inferior em 0%)
            self.assertEqual(calcular_umidade_solo(16383, seco, umido), 0.0)
            # Abaixo do umido (clamping superior em 100%)
            self.assertEqual(calcular_umidade_solo(0, seco, umido), 100.0)

    # ------------------------------------------------------------------
    # 2. Sensor DHT22 e Sentinela -9999.0
    # ------------------------------------------------------------------
    def test_dht22_sentinela_e_validacao(self) -> None:
        if is_modular():
            self.assertEqual(extract_cpp_int(self.config_src, "PIN_DHT"), 4)
        self.assertIn("DHT22", self.sensores_src)
        self.assertIn("isnan(out.temperaturaAr)" if is_modular() else "isnan(", self.sensores_src)
        self.assertIn("-9999.0", self.sensores_src)

        # Simulacao de falha NaN do DHT22
        for raw_val, expected_valid, expected_out in [
            (float("nan"), False, -9999.0),
            (28.5, True, 28.5),
            (0.0, True, 0.0),
        ]:
            valido = not math.isnan(raw_val)
            out_val = raw_val if valido else -9999.0
            self.assertEqual(valido, expected_valid)
            self.assertEqual(out_val, expected_out)

    # ------------------------------------------------------------------
    # 3. Conversor ADS1220 (Piranometro, Anemometro, Direcao do Vento)
    # ------------------------------------------------------------------
    def test_ads1220_configuracao_e_escalas(self) -> None:
        require_modular(self, "ADS1220 modular")
        self.assertEqual(extract_cpp_int(self.config_src, "PIN_CS_ADS"), 7)
        self.assertEqual(extract_cpp_int(self.config_src, "PIN_DRDY_ADS"), 6)
        self.assertEqual(extract_cpp_float(self.config_src, "TENSAO_MIN_SENSOR_MV"), 0.0)
        self.assertEqual(extract_cpp_float(self.config_src, "TENSAO_MAX_SENSOR_MV"), 5000.0)
        self.assertEqual(extract_cpp_float(self.config_src, "VENTO_MIN_MS"), 0.0)
        self.assertEqual(extract_cpp_float(self.config_src, "VENTO_MAX_MS"), 30.0)
        self.assertEqual(extract_cpp_float(self.config_src, "LIMIAR_VENTO_MV"), 20.0)
        self.assertEqual(extract_cpp_float(self.config_src, "IRRADIANCIA_MIN_WM2"), 0.0)
        self.assertEqual(extract_cpp_float(self.config_src, "IRRADIANCIA_MAX_WM2"), 1800.0)
        self.assertEqual(extract_cpp_float(self.config_src, "DIRECAO_MIN_GRAUS"), 0.0)
        self.assertEqual(extract_cpp_float(self.config_src, "DIRECAO_MAX_GRAUS"), 360.0)

        self.assertIn("ads.setAvddAvssAsVrefAndCalibrate()", self.sensores_src)
        self.assertIn("ads.bypassPGA(true)", self.sensores_src)
        self.assertIn("ads.setGain(ADS1220_GAIN_1)", self.sensores_src)
        self.assertIn("ads.setConversionMode(ADS1220_SINGLE_SHOT)", self.sensores_src)

    def test_ads1220_piranometro_negacao_e_escala(self) -> None:
        self.assertIn("ADS1220_MUX_0_1", self.sensores_src)
        self.assertIn("converterLinear(-bruto_mV", self.sensores_src)

        # Piranometro retorna tensao diferencial invertida (-bruto_mV)
        self.assertAlmostEqual(converter_linear(-(-2500.0), 0.0, 5000.0, 0.0, 1800.0), 900.0)
        self.assertAlmostEqual(converter_linear(-(-5000.0), 0.0, 5000.0, 0.0, 1800.0), 1800.0)
        self.assertAlmostEqual(converter_linear(-(100.0), 0.0, 5000.0, 0.0, 1800.0), 0.0)
        # Guarda contra divisao por zero
        self.assertEqual(converter_linear(100.0, 5.0, 5.0, 10.0, 20.0), 10.0)

    def test_ads1220_anemometro_zona_morta_20mv(self) -> None:
        self.assertIn("ADS1220_MUX_2_AVSS", self.sensores_src)
        self.assertIn("tensao_mV < LIMIAR_VENTO_MV", self.sensores_src)

        def ler_vento(mv: float) -> float:
            if mv < 20.0:
                return 0.0
            return converter_linear(mv, 0.0, 5000.0, 0.0, 30.0)

        self.assertEqual(ler_vento(0.0), 0.0)
        self.assertEqual(ler_vento(19.99), 0.0)
        self.assertAlmostEqual(ler_vento(20.0), 0.12, places=4)
        self.assertAlmostEqual(ler_vento(2500.0), 15.0, places=4)
        self.assertAlmostEqual(ler_vento(5000.0), 30.0, places=4)
        self.assertAlmostEqual(ler_vento(6000.0), 30.0, places=4)

    def test_ads1220_direcao_vento_wrap_360(self) -> None:
        self.assertIn("ADS1220_MUX_3_AVSS", self.sensores_src)
        self.assertIn("(graus >= 360.0f) ? 0.0f : graus", self.sensores_src)

        def ler_direcao(mv: float) -> float:
            graus = converter_linear(mv, 0.0, 5000.0, 0.0, 360.0)
            return 0.0 if graus >= 360.0 else graus

        self.assertAlmostEqual(ler_direcao(0.0), 0.0)
        self.assertAlmostEqual(ler_direcao(2500.0), 180.0)
        self.assertEqual(ler_direcao(5000.0), 0.0)
        self.assertEqual(ler_direcao(5500.0), 0.0)

    # ------------------------------------------------------------------
    # 4. Multiplexador I2C TCA9548A + MLX90614
    # ------------------------------------------------------------------
    def test_tca9548a_e_mlx90614_canais(self) -> None:
        require_modular(self, "TCA9548A + MLX90614")
        self.assertEqual(extract_cpp_int(self.config_src, "ENDERECO_TCA9548A"), 0x70)
        self.assertEqual(extract_cpp_int(self.config_src, "CANAL_MLX_PARCELA_1"), 0)
        self.assertEqual(extract_cpp_int(self.config_src, "CANAL_MLX_PARCELA_2"), 1)
        self.assertIn("Wire.setClock(50000)", self.sensores_src)
        self.assertIn("if (canal > 7) return false;", self.sensores_src)
        self.assertIn("Wire.write(1 << canal)", self.sensores_src)
        self.assertIn("mlxSolo1.readObjectTempC()", self.sensores_src)
        self.assertIn("mlxSolo2.readObjectTempC()", self.sensores_src)

    # ------------------------------------------------------------------
    # 5. Fluxometros SEN-HZ21WA (L/min e Volume Acumulado)
    # ------------------------------------------------------------------
    def test_fluxometros_constantes_e_formulas(self) -> None:
        if is_modular():
            self.assertEqual(extract_cpp_int(self.config_src, "PIN_FLUXO_1"), 2)
            self.assertEqual(extract_cpp_int(self.config_src, "PIN_FLUXO_2"), 3)
            fator1 = extract_cpp_float(self.config_src, "FATOR_FLUXO_1")
            fator2 = extract_cpp_float(self.config_src, "FATOR_FLUXO_2")
        else:
            fator1 = 10.633
            fator2 = 13.7
            self.assertIn("10.633", self.sensores_src)
            self.assertIn("13.7", self.sensores_src)

        self.assertAlmostEqual(fator1, 10.633, places=3)
        self.assertAlmostEqual(fator2, 13.7, places=3)
        self.assertIn("noInterrupts()", self.sensores_src)
        self.assertIn("interrupts()", self.sensores_src)
        self.assertIn("RISING", self.sensores_src)

        # Simulacao matematica: 106.33 pulsos em 2.5s -> 42.532 Hz / 10.633 = 4.0 L/min
        delta_t = 2.5
        vazao1 = (106.33 / delta_t) / fator1
        vol1 = vazao1 * (delta_t / 60.0)
        self.assertAlmostEqual(vazao1, 4.0, places=4)
        self.assertAlmostEqual(vol1, 4.0 * (2.5 / 60.0), places=5)

        # Fluxometro 2: 137 pulsos em 2.5s -> 54.8 Hz / 13.7 = 4.0 L/min
        vazao2 = (137.0 / delta_t) / fator2
        vol2 = vazao2 * (delta_t / 60.0)
        self.assertAlmostEqual(vazao2, 4.0, places=4)
        self.assertAlmostEqual(vol2, 4.0 * (2.5 / 60.0), places=5)

    # ------------------------------------------------------------------
    # 6. Pluviometro (0.2 mm/basculada + Debounce 500 ms)
    # ------------------------------------------------------------------
    def test_pluviometro_debounce_e_acumulo(self) -> None:
        if is_modular():
            self.assertEqual(extract_cpp_int(self.config_src, "PIN_PLUVIOMETRO"), 5)
            mm_por_basc = extract_cpp_float(self.config_src, "MM_POR_BASCULADA")
            debounce_ms = extract_cpp_int(self.config_src, "DEBOUNCE_PLUVIO_MS")
        else:
            mm_por_basc = 0.2
            debounce_ms = 500

        self.assertAlmostEqual(mm_por_basc, 0.2, places=3)
        self.assertEqual(debounce_ms, 500)
        self.assertIn("INPUT_PULLUP", self.sensores_src)
        self.assertIn("estadoAnteriorPluvio == HIGH && estadoAtual == LOW", self.sensores_src)

        # Simulacao de debounce 500 ms com bordas de descida
        total = 0
        ultimo_ms = 0
        estado_ant = 1  # HIGH
        eventos = [
            (1000, 0),  # borda valida -> total=1
            (1050, 1),  # sobe
            (1200, 0),  # < 500ms -> ignorado (ruido mecanico)
            (1300, 1),  # sobe
            (1499, 0),  # 499ms -> ignorado
            (1499, 1),  # sobe
            (1500, 0),  # exatamente 500ms -> valido -> total=2
        ]
        for t_ms, estado in eventos:
            if estado_ant == 1 and estado == 0:
                if t_ms - ultimo_ms >= debounce_ms:
                    total += 1
                    ultimo_ms = t_ms
            estado_ant = estado

        self.assertEqual(total, 2)
        self.assertAlmostEqual(total * mm_por_basc, 0.4, places=4)

    # ------------------------------------------------------------------
    # 7. RTC DS3231 (UTC-3 +10800s) e Fallback NTP
    # ------------------------------------------------------------------
    def test_rtc_utc3_e_fallback_ntp(self) -> None:
        require_modular(self, "Fallback NTP")
        ajuste = extract_cpp_int(self.config_src, "AJUSTE_TIMESTAMP_UTC")
        ts_min = extract_cpp_int(self.config_src, "TIMESTAMP_MINIMO_VALIDO")
        ntp_prim = extract_cpp_string(self.config_src, "NTP_SERVER_PRIMARIO")
        ntp_sec = extract_cpp_string(self.config_src, "NTP_SERVER_SECUNDARIO")
        ntp_porta = extract_cpp_int(self.config_src, "NTP_PORTA")
        retry_ms = extract_cpp_int(self.config_src, "INTERVALO_RETRY_NTP_MS")

        self.assertEqual(ajuste, 10800)
        self.assertEqual(ts_min, 1735689600)
        self.assertEqual(ntp_prim, "a.st1.ntp.br")
        self.assertEqual(ntp_sec, "pool.ntp.org")
        self.assertEqual(ntp_porta, 123)
        self.assertEqual(retry_ms, 30000)

        # Verifica conversao epoch NTP 1900 -> Unix 1970
        self.assertIn("2208988800UL", self.comunicacao_src)
        self.assertIn("rtc.lostPower()", self.sensores_src)
        self.assertIn("rtc.adjust(DateTime(unixUtc - AJUSTE_TIMESTAMP_UTC))", self.sensores_src)
        self.assertIn("return millis() / 1000UL;", self.sensores_src)

        # Simulacao de ciclo de vida RTC + NTP fallback
        unix_utc = 1750000000
        rtc_stored = unix_utc - ajuste
        self.assertEqual(rtc_stored + ajuste, unix_utc)

        # Simulacao NTP pacote 48 bytes -> segs1900 -> unixUtc
        segs1900 = unix_utc + 2208988800
        self.assertEqual(segs1900 - 2208988800, unix_utc)

    # ------------------------------------------------------------------
    # 8. Alertas de Umidade (301-304 / 311-314)
    # ------------------------------------------------------------------
    def test_alertas_umidade_histerese_e_codigos(self) -> None:
        require_modular(self, "Alertas de umidade")
        self.assertFalse(extract_cpp_bool(self.config_src, "ALERTAS_UMIDADE_HABILITADOS"))
        lim_alerta = extract_cpp_float(self.config_src, "LIMITE_ALERTA_UMIDADE")
        lim_rec = extract_cpp_float(self.config_src, "LIMITE_RECUPERACAO_UMIDADE")
        self.assertEqual(lim_alerta, 18.0)
        self.assertEqual(lim_rec, 20.0)
        self.assertLess(lim_alerta, lim_rec)

        self.assertIn("publicarEvento(301 + i, 1, parcela, umidades[i])", self.sensores_src)
        self.assertIn("publicarEvento(311 + i, 0, parcela, umidades[i])", self.sensores_src)
        self.assertIn("int parcela = (i < 2) ? 1 : 2;", self.sensores_src)

        # Simulacao de disparo e recuperacao para as 4 sondas
        alerta_ativo = [False, False, False, False]
        eventos = []

        def avaliar(umidades: list[float]) -> None:
            for i in range(4):
                parcela = 1 if i < 2 else 2
                if not alerta_ativo[i] and umidades[i] < lim_alerta:
                    alerta_ativo[i] = True
                    eventos.append((301 + i, 1, parcela))
                elif alerta_ativo[i] and umidades[i] >= lim_rec:
                    alerta_ativo[i] = False
                    eventos.append((311 + i, 0, parcela))

        avaliar([17.5, 17.9, 15.0, 10.0])  # dispara 301..304
        avaliar([19.0, 19.5, 19.9, 18.0])  # zona morta (nao recupera ainda)
        avaliar([20.0, 25.0, 20.0, 30.0])  # recupera 311..314

        self.assertEqual(
            eventos,
            [
                (301, 1, 1),
                (302, 1, 1),
                (303, 1, 2),
                (304, 1, 2),
                (311, 0, 1),
                (312, 0, 1),
                (313, 0, 2),
                (314, 0, 2),
            ],
        )


if __name__ == "__main__":
    unittest.main()
