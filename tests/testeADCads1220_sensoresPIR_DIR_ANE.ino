#include <SPI.h>
#include <ADS1220_WE.h>

// ======================================================
// PINOS ADS1220
// ======================================================

#define ADS1220_CS_PIN   7
#define ADS1220_DRDY_PIN 6

ADS1220_WE ads = ADS1220_WE(ADS1220_CS_PIN, ADS1220_DRDY_PIN);


// ======================================================
// CONFIGURAÇÕES GERAIS
// ======================================================

const int N_AMOSTRAS = 5;


// ======================================================
// PIRANÔMETRO
// ======================================================

// Saída nominal do sensor
const float PIRANOMETRO_MAX_V = 5.0;

// Faixa assumida anteriormente para o sensor
const float IRRADIANCIA_MAX = 1800.0;  // W/m²


// ======================================================
// ANEMÔMETRO
// ======================================================

// Modelo SM5386V
// Saída: 0–5 V
// Faixa: 0–30 m/s

const float ANEMOMETRO_MAX_V = 5.0;
const float VENTO_MAX_MS = 30.0;

// Limiar provisório observado experimentalmente.
// Parado ficou em torno de 14–15 mV.
const float LIMIAR_VENTO_mV = 20.0;


// ======================================================
// DIREÇÃO DO VENTO
// ======================================================

// Saída: 0–5 V
// Faixa: 0–360°

const float DIRECAO_MAX_V = 5.0;
const float DIRECAO_MAX_GRAUS = 360.0;


// ======================================================
// FUNÇÃO PARA LER UM CANAL DO ADS1220
// ======================================================

float lerCanal(ADS1220_MUX canal) {

  ads.setCompareChannels(canal);

  return ads.getVoltage_mV();
}


// ======================================================
// MÉDIA DE N LEITURAS
// ======================================================

float lerMedia(ADS1220_MUX canal, int n) {

  float soma = 0.0;

  for (int i = 0; i < n; i++) {

    soma += lerCanal(canal);

  }

  return soma / n;
}


// ======================================================
// CONVERSÃO DO PIRANÔMETRO
// ======================================================

float calcularIrradiancia(float sinal_mV) {

  float sinal_V = sinal_mV / 1000.0;

  float irradiancia =
    (sinal_V / PIRANOMETRO_MAX_V)
    * IRRADIANCIA_MAX;

  if (irradiancia < 0.0) {
    irradiancia = 0.0;
  }

  if (irradiancia > IRRADIANCIA_MAX) {
    irradiancia = IRRADIANCIA_MAX;
  }

  return irradiancia;
}


// ======================================================
// CONVERSÃO DO ANEMÔMETRO
// ======================================================

float calcularVelocidadeVento(float sinal_mV) {

  // Zona morta provisória
  if (sinal_mV < LIMIAR_VENTO_mV) {
    return 0.0;
  }

  float sinal_V = sinal_mV / 1000.0;

  float velocidade =
    (sinal_V / ANEMOMETRO_MAX_V)
    * VENTO_MAX_MS;

  if (velocidade < 0.0) {
    velocidade = 0.0;
  }

  if (velocidade > VENTO_MAX_MS) {
    velocidade = VENTO_MAX_MS;
  }

  return velocidade;
}


// ======================================================
// CONVERSÃO DA DIREÇÃO DO VENTO
// ======================================================

float calcularDirecao(float sinal_mV) {

  float sinal_V = sinal_mV / 1000.0;

  float graus =
    (sinal_V / DIRECAO_MAX_V)
    * DIRECAO_MAX_GRAUS;

  if (graus < 0.0) {
    graus = 0.0;
  }

  if (graus >= 360.0) {
    graus = 359.99;
  }

  return graus;
}


// ======================================================
// CONVERSÃO PARA PONTO CARDEAL
// 16 DIREÇÕES
// ======================================================

const char* direcaoCardeal(float graus) {

  if (graus >= 348.75 || graus < 11.25) {
    return "N";
  }

  else if (graus < 33.75) {
    return "NNE";
  }

  else if (graus < 56.25) {
    return "NE";
  }

  else if (graus < 78.75) {
    return "ENE";
  }

  else if (graus < 101.25) {
    return "L";
  }

  else if (graus < 123.75) {
    return "ESE";
  }

  else if (graus < 146.25) {
    return "SE";
  }

  else if (graus < 168.75) {
    return "SSE";
  }

  else if (graus < 191.25) {
    return "S";
  }

  else if (graus < 213.75) {
    return "SSO";
  }

  else if (graus < 236.25) {
    return "SO";
  }

  else if (graus < 258.75) {
    return "OSO";
  }

  else if (graus < 281.25) {
    return "O";
  }

  else if (graus < 303.75) {
    return "ONO";
  }

  else if (graus < 326.25) {
    return "NO";
  }

  else {
    return "NNO";
  }
}


// ======================================================
// SETUP
// ======================================================

void setup() {

  Serial.begin(115200);

  delay(1000);

  Serial.println();
  Serial.println("======================================");
  Serial.println("   TESTE ADS1220 + SENSORES");
  Serial.println("======================================");

  // Inicialização do ADS1220
  if (!ads.init()) {

    Serial.println("ERRO: ADS1220 nao encontrado.");

    while (1) {
      delay(1000);
    }
  }

  Serial.println("ADS1220 encontrado.");

  // ====================================================
  // CONFIGURAÇÃO DO ADS1220
  // ====================================================

  ads.setGain(ADS1220_GAIN_1);

  ads.bypassPGA(true);

  ads.setDataRate(ADS1220_DR_LVL_0);

  ads.setConversionMode(ADS1220_SINGLE_SHOT);

  // Usa AVDD - AVSS como referência e calibra
  ads.setAvddAvssAsVrefAndCalibrate();

  Serial.println();

  Serial.print("VREF = ");
  Serial.print(ads.getVRef_V(), 4);
  Serial.println(" V");

  Serial.println();

  Serial.println("Configuracao concluida.");
  Serial.println();

  delay(1000);
}


// ======================================================
// LOOP
// ======================================================

void loop() {

  unsigned long inicio = millis();


  // ====================================================
  // 1. PIRANÔMETRO
  //
  // AIN0 = verde = sinal negativo
  // AIN1 = azul  = sinal positivo
  //
  // ADS1220_MUX_0_1 mede:
  //
  // AIN0 - AIN1
  //
  // Portanto precisamos inverter o sinal:
  //
  // correto = AIN1 - AIN0
  // ====================================================

  float pirBruto_mV =
    lerMedia(ADS1220_MUX_0_1, N_AMOSTRAS);

  float pir_mV = -pirBruto_mV;

  float irradiancia =
    calcularIrradiancia(pir_mV);


  // ====================================================
  // 2. ANEMÔMETRO
  //
  // AIN2 = VOUT azul
  // AVSS = GND comum
  // ====================================================

  float vento_mV =
    lerMedia(ADS1220_MUX_2_AVSS, N_AMOSTRAS);

  float velocidadeVento =
    calcularVelocidadeVento(vento_mV);


  // ====================================================
  // 3. DIREÇÃO DO VENTO
  //
  // AIN3 = saída 0–5 V
  // AVSS = GND comum
  // ====================================================

  float direcao_mV =
    lerMedia(ADS1220_MUX_3_AVSS, N_AMOSTRAS);

  float direcaoGraus =
    calcularDirecao(direcao_mV);

  const char* pontoCardeal =
    direcaoCardeal(direcaoGraus);


  // ====================================================
  // TEMPO TOTAL DE AQUISIÇÃO
  // ====================================================

  unsigned long tempoAquisicao =
    millis() - inicio;


  // ====================================================
  // IMPRESSÃO SERIAL
  // ====================================================

  Serial.println("======================================");


  // ----------------------------------------------------
  // PIRANÔMETRO
  // ----------------------------------------------------

  Serial.println("PIRANOMETRO");

  Serial.print("Bruto AIN0-AIN1: ");
  Serial.print(pirBruto_mV, 3);
  Serial.println(" mV");

  Serial.print("Corrigido AIN1-AIN0: ");
  Serial.print(pir_mV, 3);
  Serial.println(" mV");

  Serial.print("Irradiancia: ");
  Serial.print(irradiancia, 2);
  Serial.println(" W/m2");


  Serial.println();


  // ----------------------------------------------------
  // ANEMÔMETRO
  // ----------------------------------------------------

  Serial.println("ANEMOMETRO");

  Serial.print("Sinal: ");
  Serial.print(vento_mV, 2);
  Serial.print(" mV  |  ");

  Serial.print(vento_mV / 1000.0, 4);
  Serial.println(" V");

  Serial.print("Velocidade: ");
  Serial.print(velocidadeVento, 2);
  Serial.println(" m/s");


  Serial.println();


  // ----------------------------------------------------
  // DIREÇÃO DO VENTO
  // ----------------------------------------------------

  Serial.println("DIRECAO DO VENTO");

  Serial.print("Sinal: ");
  Serial.print(direcao_mV, 2);
  Serial.print(" mV  |  ");

  Serial.print(direcao_mV / 1000.0, 4);
  Serial.println(" V");

  Serial.print("Direcao: ");
  Serial.print(direcaoGraus, 1);
  Serial.print(" graus  |  ");

  Serial.println(pontoCardeal);


  Serial.println();


  // ----------------------------------------------------
  // ADS1220
  // ----------------------------------------------------

  Serial.println("ADS1220");

  Serial.print("VREF: ");
  Serial.print(ads.getVRef_V(), 4);
  Serial.println(" V");

  Serial.print("Tempo de aquisicao: ");
  Serial.print(tempoAquisicao);
  Serial.println(" ms");


  Serial.println("======================================");
  Serial.println();


  delay(1000);
}