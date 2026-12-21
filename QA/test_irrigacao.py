"""Suite QA - Maquina de Estados de Irrigacao, Travas de Seguranca, Comandos e Eventos."""

from __future__ import annotations

import unittest
from dataclasses import dataclass, field
from typing import List, Tuple

from qa_utils import (
    extract_cpp_bool,
    extract_cpp_float,
    extract_cpp_int,
    is_modular,
    read_text,
    require_modular,
)


@dataclass
class SimuladorIrrigacao:
    """Espelho fiel da maquina de estados de src/Irrigacao.cpp para testes comportamentais."""

    rele_ativo_baixo: bool = True
    auto_habilitado_1: bool = False
    auto_habilitado_2: bool = False
    deteccao_falha_fluxo_habilitada: bool = False
    umidade_liga_1: float = 20.0
    umidade_desliga_1: float = 38.0
    umidade_liga_2: float = 20.0
    umidade_desliga_2: float = 38.0
    vazao_minima: float = 0.05
    tempo_graca_ms: int = 10000

    valvula1_aberta: bool = False
    valvula2_aberta: bool = False
    modo_auto_1: bool = False
    modo_auto_2: bool = False
    pino_rele_1_nivel: str = "HIGH"
    pino_rele_2_nivel: str = "HIGH"

    instante_abertura_1: int = 0
    instante_abertura_2: int = 0
    falha_fluxo_1: bool = False
    falha_fluxo_2: bool = False

    logs: List[str] = field(default_factory=list)
    eventos: List[Tuple[int, int, int, float]] = field(default_factory=list)

    def _escrever_rele(self, canal: int, ligar: bool) -> None:
        nivel = "HIGH" if ((not ligar) if self.rele_ativo_baixo else ligar) else "LOW"
        if canal == 1:
            self.pino_rele_1_nivel = nivel
        else:
            self.pino_rele_2_nivel = nivel

    def abrir_v1(self) -> None:
        if self.valvula1_aberta:
            self.logs.append("V1 JA ABERTA")
            return
        self._escrever_rele(1, True)
        self.valvula1_aberta = True
        self.logs.append("V1 ABERTA")

    def fechar_v1(self) -> None:
        self._escrever_rele(1, False)
        if self.valvula1_aberta:
            self.logs.append("V1 FECHADA")
        self.valvula1_aberta = False

    def abrir_v2(self) -> None:
        if self.valvula2_aberta:
            self.logs.append("V2 JA ABERTA")
            return
        self._escrever_rele(2, True)
        self.valvula2_aberta = True
        self.logs.append("V2 ABERTA")

    def fechar_v2(self) -> None:
        self._escrever_rele(2, False)
        if self.valvula2_aberta:
            self.logs.append("V2 FECHADA")
        self.valvula2_aberta = False

    def controle_automatico_1(self, u1: float, u2: float) -> None:
        if not self.modo_auto_1:
            return
        if not self.auto_habilitado_1:
            if self.valvula1_aberta:
                self.fechar_v1()
            self.modo_auto_1 = False
            return
        if u1 <= self.umidade_liga_1 and u2 <= self.umidade_liga_1 and not self.valvula1_aberta:
            self.abrir_v1()
            self.eventos.append((103, 0, 1, (u1 + u2) / 2.0))
        elif u1 >= self.umidade_desliga_1 and u2 >= self.umidade_desliga_1 and self.valvula1_aberta:
            self.fechar_v1()
            self.eventos.append((104, 0, 1, (u1 + u2) / 2.0))

    def controle_automatico_2(self, u3: float, u4: float) -> None:
        if not self.modo_auto_2:
            return
        if not self.auto_habilitado_2:
            if self.valvula2_aberta:
                self.fechar_v2()
            self.modo_auto_2 = False
            return
        if u3 <= self.umidade_liga_2 and u4 <= self.umidade_liga_2 and not self.valvula2_aberta:
            self.abrir_v2()
            self.eventos.append((203, 0, 2, (u3 + u4) / 2.0))
        elif u3 >= self.umidade_desliga_2 and u4 >= self.umidade_desliga_2 and self.valvula2_aberta:
            self.fechar_v2()
            self.eventos.append((204, 0, 2, (u3 + u4) / 2.0))

    def verificar_falha_fluxo(self, agora_ms: int, vazao1: float, vazao2: float) -> None:
        if not self.deteccao_falha_fluxo_habilitada:
            return
        if self.valvula1_aberta:
            if self.instante_abertura_1 == 0:
                self.instante_abertura_1 = agora_ms
            if (
                agora_ms - self.instante_abertura_1 >= self.tempo_graca_ms
                and vazao1 <= self.vazao_minima
                and not self.falha_fluxo_1
            ):
                self.falha_fluxo_1 = True
                self.eventos.append((401, 2, 1, vazao1))
            if vazao1 > self.vazao_minima:
                self.falha_fluxo_1 = False
        else:
            self.instante_abertura_1 = 0
            self.falha_fluxo_1 = False

        if self.valvula2_aberta:
            if self.instante_abertura_2 == 0:
                self.instante_abertura_2 = agora_ms
            if (
                agora_ms - self.instante_abertura_2 >= self.tempo_graca_ms
                and vazao2 <= self.vazao_minima
                and not self.falha_fluxo_2
            ):
                self.falha_fluxo_2 = True
                self.eventos.append((402, 2, 2, vazao2))
            if vazao2 > self.vazao_minima:
                self.falha_fluxo_2 = False
        else:
            self.instante_abertura_2 = 0
            self.falha_fluxo_2 = False

    def processar_comando(self, comando: str) -> None:
        cmd = comando.strip().upper()
        self.logs.append("CMD: " + cmd)
        if cmd == "MODO,1,AUTO":
            if not self.auto_habilitado_1:
                self.modo_auto_1 = False
                self.fechar_v1()
                self.logs.append("ERRO,MODO,1,AUTO_BLOQUEADO")
                return
            self.fechar_v1()
            self.modo_auto_1 = True
            self.logs.append("ACK,MODO,1,AUTO")
        elif cmd == "MODO,1,MANUAL":
            self.fechar_v1()
            self.modo_auto_1 = False
            self.logs.append("ACK,MODO,1,MANUAL")
        elif cmd == "MODO,2,AUTO":
            if not self.auto_habilitado_2:
                self.modo_auto_2 = False
                self.fechar_v2()
                self.logs.append("ERRO,MODO,2,AUTO_BLOQUEADO")
                return
            self.fechar_v2()
            self.modo_auto_2 = True
            self.logs.append("ACK,MODO,2,AUTO")
        elif cmd == "MODO,2,MANUAL":
            self.fechar_v2()
            self.modo_auto_2 = False
            self.logs.append("ACK,MODO,2,MANUAL")
        elif cmd == "VALVULA,1,ON":
            if self.modo_auto_1:
                self.logs.append("ERRO,V1,AUTO_ATIVO")
                return
            estava = self.valvula1_aberta
            self.abrir_v1()
            if not estava and self.valvula1_aberta:
                self.eventos.append((101, 0, 1, 1.0))
            self.logs.append("ACK,VALVULA,1,ON")
        elif cmd == "VALVULA,1,OFF":
            if self.modo_auto_1:
                self.logs.append("ERRO,V1,AUTO_ATIVO")
                return
            estava = self.valvula1_aberta
            self.fechar_v1()
            if estava and not self.valvula1_aberta:
                self.eventos.append((102, 0, 1, 0.0))
            self.logs.append("ACK,VALVULA,1,OFF")
        elif cmd == "VALVULA,2,ON":
            if self.modo_auto_2:
                self.logs.append("ERRO,V2,AUTO_ATIVO")
                return
            estava = self.valvula2_aberta
            self.abrir_v2()
            if not estava and self.valvula2_aberta:
                self.eventos.append((201, 0, 2, 1.0))
            self.logs.append("ACK,VALVULA,2,ON")
        elif cmd == "VALVULA,2,OFF":
            if self.modo_auto_2:
                self.logs.append("ERRO,V2,AUTO_ATIVO")
                return
            estava = self.valvula2_aberta
            self.fechar_v2()
            if estava and not self.valvula2_aberta:
                self.eventos.append((202, 0, 2, 0.0))
            self.logs.append("ACK,VALVULA,2,OFF")
        elif cmd == "VALVULA,TODAS,OFF":
            v1 = self.valvula1_aberta
            v2 = self.valvula2_aberta
            self.modo_auto_1 = False
            self.modo_auto_2 = False
            self.fechar_v1()
            self.fechar_v2()
            if v1:
                self.eventos.append((102, 0, 1, 0.0))
            if v2:
                self.eventos.append((202, 0, 2, 0.0))
            self.logs.append("ACK,VALVULA,TODAS,OFF")
        elif cmd == "STATUS":
            self.logs.append(
                f"STATUS | V1:{int(self.valvula1_aberta)}(M:{int(self.modo_auto_1)}) "
                f"V2:{int(self.valvula2_aberta)}(M:{int(self.modo_auto_2)})"
            )
        else:
            self.logs.append("ERRO,CMD_INVALIDO")


class TestIrrigacao(unittest.TestCase):
    """Valida maquina de estados de irrigacao, travas e comandos."""

    @classmethod
    def setUpClass(cls) -> None:
        if is_modular():
            cls.config_src = read_text("config/Configuracao.h")
            cls.irrig_src = read_text("src/Irrigacao.cpp")
            cls.sensores_src = read_text("src/Sensores.cpp")
        else:
            cls.config_src = read_text("pe_de_feijao_ota.ino")
            cls.irrig_src = cls.config_src
            cls.sensores_src = cls.config_src

    def test_reles_ativo_baixo_e_boot_seguro(self) -> None:
        if is_modular():
            self.assertEqual(extract_cpp_int(self.config_src, "PIN_RELE_1"), 9)
            self.assertEqual(extract_cpp_int(self.config_src, "PIN_RELE_2"), 10)
            self.assertTrue(extract_cpp_bool(self.config_src, "RELE_ATIVO_BAIXO"))
            self.assertIn(
                "digitalWrite(pino, (RELE_ATIVO_BAIXO ? !ligar : ligar) ? HIGH : LOW);",
                self.irrig_src,
            )
            self.assertIn("fecharValvula1();", self.irrig_src)
            self.assertIn("fecharValvula2();", self.irrig_src)

        sim = SimuladorIrrigacao()
        self.assertEqual(sim.pino_rele_1_nivel, "HIGH")
        self.assertEqual(sim.pino_rele_2_nivel, "HIGH")
        sim.abrir_v1()
        self.assertEqual(sim.pino_rele_1_nivel, "LOW")
        sim.fechar_v1()
        self.assertEqual(sim.pino_rele_1_nivel, "HIGH")

    def test_trava_auto_habilitado_desligada_por_padrao(self) -> None:
        if is_modular():
            self.assertFalse(extract_cpp_bool(self.config_src, "AUTO_HABILITADO_1"))
            self.assertFalse(extract_cpp_bool(self.config_src, "AUTO_HABILITADO_2"))
        self.assertIn("ERRO,MODO,1,AUTO_BLOQUEADO", self.irrig_src)
        self.assertIn("ERRO,MODO,2,AUTO_BLOQUEADO", self.irrig_src)

        sim = SimuladorIrrigacao(auto_habilitado_1=False, auto_habilitado_2=False)
        sim.abrir_v1()
        sim.processar_comando("MODO,1,AUTO")
        self.assertFalse(sim.modo_auto_1)
        self.assertFalse(sim.valvula1_aberta)
        self.assertIn("ERRO,MODO,1,AUTO_BLOQUEADO", sim.logs)

        sim.abrir_v2()
        sim.processar_comando("MODO,2,AUTO")
        self.assertFalse(sim.modo_auto_2)
        self.assertFalse(sim.valvula2_aberta)
        self.assertIn("ERRO,MODO,2,AUTO_BLOQUEADO", sim.logs)

    def test_histerese_20_a_38_e_zona_morta(self) -> None:
        if is_modular():
            self.assertEqual(extract_cpp_float(self.config_src, "UMIDADE_LIGA_1"), 20.0)
            self.assertEqual(extract_cpp_float(self.config_src, "UMIDADE_DESLIGA_1"), 38.0)
            self.assertEqual(extract_cpp_float(self.config_src, "UMIDADE_LIGA_2"), 20.0)
            self.assertEqual(extract_cpp_float(self.config_src, "UMIDADE_DESLIGA_2"), 38.0)

        sim = SimuladorIrrigacao(auto_habilitado_1=True, auto_habilitado_2=True)
        sim.processar_comando("MODO,1,AUTO")
        sim.processar_comando("MODO,2,AUTO")
        self.assertTrue(sim.modo_auto_1)
        self.assertTrue(sim.modo_auto_2)

        # Apenas uma sonda <= 20% NAO deve abrir (exige ambas)
        sim.controle_automatico_1(19.0, 21.0)
        self.assertFalse(sim.valvula1_aberta)

        # Ambas <= 20% -> abre e emite evento 103
        sim.controle_automatico_1(18.0, 20.0)
        self.assertTrue(sim.valvula1_aberta)
        self.assertEqual(sim.eventos[-1], (103, 0, 1, 19.0))

        # Zona morta (20..38) mantem aberta
        sim.controle_automatico_1(30.0, 37.9)
        self.assertTrue(sim.valvula1_aberta)

        # Apenas uma sonda >= 38% NAO deve fechar (exige ambas)
        sim.controle_automatico_1(38.0, 37.9)
        self.assertTrue(sim.valvula1_aberta)

        # Ambas >= 38% -> fecha e emite evento 104
        sim.controle_automatico_1(38.0, 40.0)
        self.assertFalse(sim.valvula1_aberta)
        self.assertEqual(sim.eventos[-1], (104, 0, 1, 39.0))

        # Mesmo ciclo para parcela 2 (eventos 203 e 204)
        sim.controle_automatico_2(15.0, 19.0)
        self.assertTrue(sim.valvula2_aberta)
        self.assertEqual(sim.eventos[-1], (203, 0, 2, 17.0))
        sim.controle_automatico_2(39.0, 41.0)
        self.assertFalse(sim.valvula2_aberta)
        self.assertEqual(sim.eventos[-1], (204, 0, 2, 40.0))

    def test_manual_bloqueado_quando_auto_ativo(self) -> None:
        self.assertIn("ERRO,V1,AUTO_ATIVO", self.irrig_src)
        self.assertIn("ERRO,V2,AUTO_ATIVO", self.irrig_src)

        sim = SimuladorIrrigacao(auto_habilitado_1=True, auto_habilitado_2=True)
        sim.processar_comando("MODO,1,AUTO")
        sim.processar_comando("VALVULA,1,ON")
        self.assertFalse(sim.valvula1_aberta)
        self.assertEqual(sim.logs[-1], "ERRO,V1,AUTO_ATIVO")

        sim.processar_comando("MODO,2,AUTO")
        sim.processar_comando("VALVULA,2,OFF")
        self.assertEqual(sim.logs[-1], "ERRO,V2,AUTO_ATIVO")

    def test_parada_emergencia_valvula_todas_off(self) -> None:
        self.assertIn('"VALVULA,TODAS,OFF"', self.irrig_src)
        self.assertIn("ACK,VALVULA,TODAS,OFF", self.irrig_src)

        sim = SimuladorIrrigacao(auto_habilitado_1=True, auto_habilitado_2=True)
        sim.processar_comando("MODO,1,AUTO")
        sim.controle_automatico_1(15.0, 15.0)
        sim.processar_comando("VALVULA,2,ON")
        sim.eventos.clear()

        sim.processar_comando("VALVULA,TODAS,OFF")
        self.assertFalse(sim.modo_auto_1)
        self.assertFalse(sim.modo_auto_2)
        self.assertFalse(sim.valvula1_aberta)
        self.assertFalse(sim.valvula2_aberta)
        self.assertEqual(sim.eventos, [(102, 0, 1, 0.0), (202, 0, 2, 0.0)])
        self.assertEqual(sim.logs[-1], "ACK,VALVULA,TODAS,OFF")

    def test_deteccao_falha_fluxo_graca_10s(self) -> None:
        if is_modular():
            self.assertFalse(
                extract_cpp_bool(self.config_src, "DETECCAO_FALHA_FLUXO_HABILITADA")
            )
            self.assertEqual(
                extract_cpp_float(self.config_src, "VAZAO_MINIMA_COM_VALVULA_ABERTA"), 0.05
            )
            self.assertEqual(extract_cpp_int(self.config_src, "TEMPO_GRACA_FLUXO_MS"), 10000)

        sim = SimuladorIrrigacao(deteccao_falha_fluxo_habilitada=True)
        sim.processar_comando("VALVULA,1,ON")
        sim.processar_comando("VALVULA,2,ON")
        sim.eventos.clear()

        # t = 1000 ms (registra abertura)
        sim.verificar_falha_fluxo(1000, 0.0, 0.0)
        self.assertEqual(sim.eventos, [])

        # t = 10999 ms (9999 ms < 10000 ms -> ainda em graca)
        sim.verificar_falha_fluxo(10999, 0.05, 0.0)
        self.assertEqual(sim.eventos, [])

        # t = 11000 ms (10000 ms >= graca e vazao <= 0.05 -> dispara 401 e 402 uma vez)
        sim.verificar_falha_fluxo(11000, 0.05, 0.0)
        self.assertEqual(sim.eventos, [(401, 2, 1, 0.05), (402, 2, 2, 0.0)])

        # Nao deve repetir evento enquanto falha persistir
        sim.verificar_falha_fluxo(15000, 0.0, 0.0)
        self.assertEqual(len(sim.eventos), 2)

        # Recupera vazao > 0.05 -> limpa latch; nova falha posterior dispara novamente
        sim.verificar_falha_fluxo(16000, 1.2, 0.8)
        self.assertFalse(sim.falha_fluxo_1)
        self.assertFalse(sim.falha_fluxo_2)
        sim.verificar_falha_fluxo(18000, 0.01, 0.8)
        self.assertEqual(sim.eventos[-1], (401, 2, 1, 0.01))

    def test_todos_os_10_comandos_csv_e_comando_invalido(self) -> None:
        comandos_esperados = [
            "MODO,1,AUTO",
            "MODO,1,MANUAL",
            "MODO,2,AUTO",
            "MODO,2,MANUAL",
            "VALVULA,1,ON",
            "VALVULA,1,OFF",
            "VALVULA,2,ON",
            "VALVULA,2,OFF",
            "VALVULA,TODAS,OFF",
            "STATUS",
        ]
        for cmd in comandos_esperados:
            self.assertIn(f'"{cmd}"', self.irrig_src, f"Comando ausente no codigo: {cmd}")
        self.assertIn("ERRO,CMD_INVALIDO", self.irrig_src)

        # Case-insensitivity e trim
        sim = SimuladorIrrigacao(auto_habilitado_1=True, auto_habilitado_2=True)
        sim.processar_comando("  valvula,1,on \r\n")
        self.assertTrue(sim.valvula1_aberta)
        self.assertEqual(sim.eventos[-1], (101, 0, 1, 1.0))
        sim.processar_comando("valvula,1,off")
        self.assertFalse(sim.valvula1_aberta)
        self.assertEqual(sim.eventos[-1], (102, 0, 1, 0.0))
        sim.processar_comando("status")
        self.assertTrue(sim.logs[-1].startswith("STATUS |"))
        sim.processar_comando("COMANDO_DESCONHECIDO")
        self.assertEqual(sim.logs[-1], "ERRO,CMD_INVALIDO")

    def test_catalogo_completo_de_18_codigos_de_evento(self) -> None:
        require_modular(self, "Catalogo de 18 codigos de evento")
        combinado = self.irrig_src + "\n" + self.sensores_src
        for codigo in (101, 102, 103, 104, 201, 202, 203, 204, 401, 402):
            self.assertIn(
                f"publicarEvento({codigo},",
                combinado,
                f"Codigo de evento {codigo} nao encontrado em publicarEvento()",
            )
        # Alertas 301..304 e 311..314 gerados dinamicamente via loop i=0..3
        self.assertIn("publicarEvento(301 + i, 1, parcela, umidades[i])", combinado)
        self.assertIn("publicarEvento(311 + i, 0, parcela, umidades[i])", combinado)


if __name__ == "__main__":
    unittest.main()
