/*
  PROJETO PE DE FEIJAO (Beanstalk) - Arduino UNO R4 WiFi
  Arquitetura modular (Sensores, Irrigacao, Comunicacao, Monitoramento)
  Otimizado para OTA (< 120 KB) + IP Fixo + WDT Hardware (RA4M1) + Fallback NTP
  + MQTT Autenticado/TLS + Console Web (HTTP Basic Auth + POST)
*/

#include <WDT.h>
#include "../config/Configuracao.h"
#include "Sensores.h"
#include "Irrigacao.h"
#include "Comunicacao.h"
#include "Monitoramento.h"

void setup() {
  Serial.begin(115200);

  inicializarIrrigacao();
  inicializarSensores();
  inicializarComunicacao();

  // Ativa Watchdog Timer de hardware (Renesas RA4M1) para recuperar travamentos de I2C/Wi-Fi
  if (WDT.begin(WDT_TIMEOUT_MS)) {
    WDT.refresh();
    logConsole("WDT Hardware OK (5000 ms).");
  } else {
    logConsole("AVISO: Falha ao iniciar WDT Hardware.");
  }

  logConsole("Sistema Beanstalk Iniciado.");
}

void loop() {
  WDT.refresh();
  gerenciarConexoes();
  loopComunicacao();

  atenderWebDebug();
  atualizarPluviometro();
  lerComandosSerial();
  atualizarPluviometro();
  executarCicloMonitoramento();
  atualizarPluviometro();
  WDT.refresh();
}
