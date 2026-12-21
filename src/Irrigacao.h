#ifndef IRRIGACAO_H
#define IRRIGACAO_H

#include <Arduino.h>

void inicializarIrrigacao();

void abrirValvula1();
void fecharValvula1();
void abrirValvula2();
void fecharValvula2();

bool isValvula1Aberta();
bool isValvula2Aberta();
bool isModoAutomatico1();
bool isModoAutomatico2();

void controleAutomatico1(float u1, float u2);
void controleAutomatico2(float u3, float u4);
void verificarFalhaFluxo(float vazao1, float vazao2);

void processarComando(String comando);

#endif // IRRIGACAO_H
