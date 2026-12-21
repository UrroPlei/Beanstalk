#include "Irrigacao.h"
#include "../config/Configuracao.h"
#include "Comunicacao.h"
#include "Monitoramento.h"

// ---------------- ESTADO INTERNO ----------------
static bool valvula1Aberta = false;
static bool valvula2Aberta = false;
static bool modoAutomatico1 = false;
static bool modoAutomatico2 = false;

static unsigned long instanteAberturaValvula1 = 0;
static unsigned long instanteAberturaValvula2 = 0;
static bool falhaFluxo1Ativa = false;
static bool falhaFluxo2Ativa = false;

static void escreverRele(int pino, bool ligar) {
  digitalWrite(pino, (RELE_ATIVO_BAIXO ? !ligar : ligar) ? HIGH : LOW);
}

// ---------------- INICIALIZACAO ----------------
void inicializarIrrigacao() {
  pinMode(PIN_RELE_1, OUTPUT);
  pinMode(PIN_RELE_2, OUTPUT);
  fecharValvula1();
  fecharValvula2();
}

// ---------------- CONTROLE DE VALVULAS ----------------
void abrirValvula1() {
  if (valvula1Aberta) {
    logConsole("V1 JA ABERTA");
    return;
  }
  escreverRele(PIN_RELE_1, true);
  valvula1Aberta = true;
  logConsole("V1 ABERTA");
}

void fecharValvula1() {
  escreverRele(PIN_RELE_1, false);
  if (valvula1Aberta) logConsole("V1 FECHADA");
  valvula1Aberta = false;
}

void abrirValvula2() {
  if (valvula2Aberta) {
    logConsole("V2 JA ABERTA");
    return;
  }
  escreverRele(PIN_RELE_2, true);
  valvula2Aberta = true;
  logConsole("V2 ABERTA");
}

void fecharValvula2() {
  escreverRele(PIN_RELE_2, false);
  if (valvula2Aberta) logConsole("V2 FECHADA");
  valvula2Aberta = false;
}

bool isValvula1Aberta()  { return valvula1Aberta; }
bool isValvula2Aberta()  { return valvula2Aberta; }
bool isModoAutomatico1() { return modoAutomatico1; }
bool isModoAutomatico2() { return modoAutomatico2; }

// ---------------- CONTROLE AUTOMATICO ----------------
void controleAutomatico1(float u1, float u2) {
  if (!modoAutomatico1) return;
  if (!AUTO_HABILITADO_1) {
    if (valvula1Aberta) fecharValvula1();
    modoAutomatico1 = false;
    return;
  }
  if (u1 <= UMIDADE_LIGA_1 && u2 <= UMIDADE_LIGA_1 && !valvula1Aberta) {
    abrirValvula1();
    publicarEvento(103, 0, 1, (u1 + u2) / 2.0f);
  } else if (u1 >= UMIDADE_DESLIGA_1 && u2 >= UMIDADE_DESLIGA_1 && valvula1Aberta) {
    fecharValvula1();
    publicarEvento(104, 0, 1, (u1 + u2) / 2.0f);
  }
}

void controleAutomatico2(float u3, float u4) {
  if (!modoAutomatico2) return;
  if (!AUTO_HABILITADO_2) {
    if (valvula2Aberta) fecharValvula2();
    modoAutomatico2 = false;
    return;
  }
  if (u3 <= UMIDADE_LIGA_2 && u4 <= UMIDADE_LIGA_2 && !valvula2Aberta) {
    abrirValvula2();
    publicarEvento(203, 0, 2, (u3 + u4) / 2.0f);
  } else if (u3 >= UMIDADE_DESLIGA_2 && u4 >= UMIDADE_DESLIGA_2 && valvula2Aberta) {
    fecharValvula2();
    publicarEvento(204, 0, 2, (u3 + u4) / 2.0f);
  }
}

// ---------------- DETECCAO DE FALHA DE FLUXO ----------------
void verificarFalhaFluxo(float vazao1, float vazao2) {
  if (!DETECCAO_FALHA_FLUXO_HABILITADA) return;
  unsigned long agora = millis();

  if (valvula1Aberta) {
    if (instanteAberturaValvula1 == 0) instanteAberturaValvula1 = agora;
    if (agora - instanteAberturaValvula1 >= TEMPO_GRACA_FLUXO_MS &&
        vazao1 <= VAZAO_MINIMA_COM_VALVULA_ABERTA && !falhaFluxo1Ativa) {
      falhaFluxo1Ativa = true;
      publicarEvento(401, 2, 1, vazao1);
    }
    if (vazao1 > VAZAO_MINIMA_COM_VALVULA_ABERTA) falhaFluxo1Ativa = false;
  } else {
    instanteAberturaValvula1 = 0;
    falhaFluxo1Ativa = false;
  }

  if (valvula2Aberta) {
    if (instanteAberturaValvula2 == 0) instanteAberturaValvula2 = agora;
    if (agora - instanteAberturaValvula2 >= TEMPO_GRACA_FLUXO_MS &&
        vazao2 <= VAZAO_MINIMA_COM_VALVULA_ABERTA && !falhaFluxo2Ativa) {
      falhaFluxo2Ativa = true;
      publicarEvento(402, 2, 2, vazao2);
    }
    if (vazao2 > VAZAO_MINIMA_COM_VALVULA_ABERTA) falhaFluxo2Ativa = false;
  } else {
    instanteAberturaValvula2 = 0;
    falhaFluxo2Ativa = false;
  }
}

// ---------------- INTERPRETADOR DE COMANDOS ----------------
void processarComando(String comando) {
  comando.trim();
  comando.toUpperCase();
  logConsole("CMD: " + comando);

  if (comando == "MODO,1,AUTO") {
    if (!AUTO_HABILITADO_1) {
      modoAutomatico1 = false;
      fecharValvula1();
      logConsole("ERRO,MODO,1,AUTO_BLOQUEADO");
      return;
    }
    fecharValvula1();
    modoAutomatico1 = true;
    logConsole("ACK,MODO,1,AUTO");
  } else if (comando == "MODO,1,MANUAL") {
    fecharValvula1();
    modoAutomatico1 = false;
    logConsole("ACK,MODO,1,MANUAL");
  } else if (comando == "MODO,2,AUTO") {
    if (!AUTO_HABILITADO_2) {
      modoAutomatico2 = false;
      fecharValvula2();
      logConsole("ERRO,MODO,2,AUTO_BLOQUEADO");
      return;
    }
    fecharValvula2();
    modoAutomatico2 = true;
    logConsole("ACK,MODO,2,AUTO");
  } else if (comando == "MODO,2,MANUAL") {
    fecharValvula2();
    modoAutomatico2 = false;
    logConsole("ACK,MODO,2,MANUAL");
  } else if (comando == "VALVULA,1,ON") {
    if (modoAutomatico1) {
      logConsole("ERRO,V1,AUTO_ATIVO");
      return;
    }
    bool estava = valvula1Aberta;
    abrirValvula1();
    if (!estava && valvula1Aberta) publicarEvento(101, 0, 1, 1.0f);
    logConsole("ACK,VALVULA,1,ON");
  } else if (comando == "VALVULA,1,OFF") {
    if (modoAutomatico1) {
      logConsole("ERRO,V1,AUTO_ATIVO");
      return;
    }
    bool estava = valvula1Aberta;
    fecharValvula1();
    if (estava && !valvula1Aberta) publicarEvento(102, 0, 1, 0.0f);
    logConsole("ACK,VALVULA,1,OFF");
  } else if (comando == "VALVULA,2,ON") {
    if (modoAutomatico2) {
      logConsole("ERRO,V2,AUTO_ATIVO");
      return;
    }
    bool estava = valvula2Aberta;
    abrirValvula2();
    if (!estava && valvula2Aberta) publicarEvento(201, 0, 2, 1.0f);
    logConsole("ACK,VALVULA,2,ON");
  } else if (comando == "VALVULA,2,OFF") {
    if (modoAutomatico2) {
      logConsole("ERRO,V2,AUTO_ATIVO");
      return;
    }
    bool estava = valvula2Aberta;
    fecharValvula2();
    if (estava && !valvula2Aberta) publicarEvento(202, 0, 2, 0.0f);
    logConsole("ACK,VALVULA,2,OFF");
  } else if (comando == "VALVULA,TODAS,OFF") {
    bool v1 = valvula1Aberta;
    bool v2 = valvula2Aberta;
    modoAutomatico1 = false;
    modoAutomatico2 = false;
    fecharValvula1();
    fecharValvula2();
    if (v1) publicarEvento(102, 0, 1, 0.0f);
    if (v2) publicarEvento(202, 0, 2, 0.0f);
    logConsole("ACK,VALVULA,TODAS,OFF");
  } else if (comando == "STATUS") {
    char st[112];
    snprintf(st, sizeof(st), "STATUS | V1:%d(M:%d) V2:%d(M:%d) | MQTT:%d | IP:%s",
             valvula1Aberta ? 1 : 0, modoAutomatico1 ? 1 : 0,
             valvula2Aberta ? 1 : 0, modoAutomatico2 ? 1 : 0,
             isMqttConectado() ? 1 : 0, obterIpLocal().c_str());
    logConsole(st);
  } else {
    logConsole("ERRO,CMD_INVALIDO");
  }
}
