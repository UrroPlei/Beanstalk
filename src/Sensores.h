#ifndef SENSORES_H
#define SENSORES_H

#include <Arduino.h>

struct DadosSensores {
  uint32_t timestamp;
  float umidadeSolo[4];
  float temperaturaAr;
  int temperaturaArValida;
  float umidadeAr;
  int umidadeArValida;
  float vazao1;
  float vazao2;
  float volumeTotal1;
  float volumeTotal2;
  unsigned long basculadasChuvaTotal;
  unsigned long basculadasChuvaIntervalo;
  float chuvaIntervalo;
  float chuvaAcumulada;
  float velocidadeVento;
  float irradiancia;
  float direcaoVento;
  float tempSolo1;
  float tempSolo2;
};

void inicializarSensores();

uint32_t obterTimestamp();
bool precisaSincronizarNtp();
void aplicarTimestampNtp(uint32_t unixUtc);
void atualizarPluviometro();
void esperarComPluviometro(unsigned long tempoMs);

int lerSonda(int pino);
float calcularUmidade(int leitura, int valorSeco, int valorUmido);
float converterLinear(float entrada, float inMin, float inMax, float outMin, float outMax);

float lerIrradiancia();
float lerVelocidadeVento();
float lerDirecaoVento();
float lerTemperaturaSuperficial(uint8_t canal);

void coletarLeiturasSensores(float deltaT, DadosSensores& out);
void atualizarAlertasUmidade(const float umidades[4]);

#endif // SENSORES_H
