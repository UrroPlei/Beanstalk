#ifndef COMUNICACAO_H
#define COMUNICACAO_H

#include <Arduino.h>
#include "Sensores.h"

void inicializarComunicacao();
void gerenciarConexoes();
void loopComunicacao();
void pollarOTA();

bool isMqttConectado();
bool isOtaIniciado();
String obterIpLocal();

void publicarEvento(int evento, int severidade, int parcela, float valor);
bool publicarTelemetria(const DadosSensores& dados);

#endif // COMUNICACAO_H
