/*
  PROJETO PE DE FEIJAO (Beanstalk) - Arduino UNO R4 WiFi
  Arquitetura modular (Sensores, Irrigacao, Comunicacao, Monitoramento)
  Otimizado para OTA (< 120 KB) + IP Fixo + MQTT Autenticado/TLS + Console Web Basic Auth
*/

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

  logConsole("Sistema Beanstalk Iniciado.");
}

void loop() {
  gerenciarConexoes();
  loopComunicacao();

  atenderWebDebug();
  atualizarPluviometro();
  lerComandosSerial();
  atualizarPluviometro();
  executarCicloMonitoramento();
  atualizarPluviometro();
}
