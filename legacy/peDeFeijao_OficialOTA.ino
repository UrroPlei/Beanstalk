/*
  PROJETO PÃ‰ DE FEIJÃƒO
  Arduino UNO R4 WiFi

  Sensores/atuadores atuais:
  - RTC DS3231
  - DHT22
  - 4x sondas resistivas de umidade do solo
  - 2x fluxÃ´metros SEN-HZ21WA
  - 2x relÃ©s / vÃ¡lvulas solenoides 12 V
  - PluviÃ´metro de bÃ¡scula (0,2 mm/basculada) no D5

  Sensores instalados / habilitados:
  - ADS1220 via SPI:
      AIN0 (verde, sinal -) / AIN1 (azul, sinal +) -> piranÃ´metro diferencial
      AIN2 / AVSS       -> anemÃ´metro (velocidade do vento)
      AIN3 / AVSS       -> direÃ§Ã£o do vento
  - TCA9548A + 2x GY-906 / MLX90614:
      canal 0 (SD0/SC0 = sda/scl) -> temperatura superficial Parcela 1
      canal 1 (SD1/SC1 = sda/scl) -> temperatura superficial Parcela 2

  MQTT:
  - Telemetria: tÃ³pico configurado no portal IotConnect (esp32/sensores)
  - Comandos:   pedefeijao/comando
  - Eventos:    pedefeijao/eventos

  IMPORTANTE:
  - AUTO permanece bloqueado.
  - ADS1220 e TCA9548A/MLX90614 estÃ£o HABILITADOS por software.
  - Escalas atualmente adotadas: anemÃ´metro 0-5 V = 0-30 m/s;
    direÃ§Ã£o 0-5 V = 0-360Â°; piranÃ´metro 0-5 V = 0-1800 W/mÂ².
  - PluviÃ´metro: 0,2 mm por basculada.
*/

#include <IotConnect.h>
#include <Wire.h>
#include <SPI.h>
#include <RTClib.h>
#include <DHT.h>
#include <ADS1220_WE.h>
#include <Adafruit_MLX90614.h>
#include <OTAUpdate.h>
#include "root_ca.h"

// ProtÃ³tipos do pluviÃ´metro (usados tambÃ©m nas rotinas de aquisiÃ§Ã£o)
void atualizarPluviometro();
void esperarComPluviometro(unsigned long tempoMs);
void atualizarFirmwareOTA();

// IOT / MQTT
IotConnect iot;

const char* TOPICO_COMANDO = "pedefeijao/comando";
const char* TOPICO_EVENTOS = "pedefeijao/eventos";

// RTC
RTC_DS3231 rtc;

// DS3231 armazenado em America/Recife (UTC-3).
const uint32_t AJUSTE_TIMESTAMP_UTC = 3UL * 60UL * 60UL;

uint32_t obterTimestamp() {
  DateTime agora = rtc.now();
  return agora.unixtime() + AJUSTE_TIMESTAMP_UTC;
}

// SONDAS DE UMIDADE DO SOLO
const int PIN_SONDA_1 = A0;
const int PIN_SONDA_2 = A1;
const int PIN_SONDA_3 = A2;
const int PIN_SONDA_4 = A3;

//Calibracao sondas umidade solo
int ADC_SECO[4]  = {15471, 15487, 15469, 15483};
int ADC_UMIDO[4] = {4095, 4081, 4148, 2200};

// Leitura
const int N_AMOSTRAS = 20;
int lerSonda(int pino) {
  unsigned long soma = 0;
  for (int i = 0; i < N_AMOSTRAS; i++) {
    soma += analogRead(pino);
    esperarComPluviometro(5);
  }
  return soma / N_AMOSTRAS;
}

float calcularUmidade(int leitura, int valorSeco, int valorUmido) {
  float umidade = 100.0f * (leitura - valorSeco) / (float)(valorUmido - valorSeco);
  return constrain(umidade, 0.0f, 100.0f);
}

// DHT22
#define PIN_DHT 4
#define TIPO_DHT DHT22

DHT dht(PIN_DHT, TIPO_DHT);

// ADS1220 - PIRANÃ”METRO + VELOCIDADE + DIREÃ‡ÃƒO DO VENTO
#define CS_ADS   7
#define DRDY_ADS 6

ADS1220_WE ads = ADS1220_WE(&SPI, CS_ADS, DRDY_ADS);

// Sensores jÃ¡ instalados fisicamente.
const bool SENSORES_ADS1220_HABILITADOS = true;

bool adsDisponivel = false;

/*
  Mapeamento atual do ADS1220:

  PiranÃ´metro:
    AIN0 = entrada positiva
    AIN1 = entrada negativa
    leitura = AIN0 - AIN1 (diferencial)

  AnemÃ´metro:
    AIN2 = sinal
    referÃªncia = AVSS

  DireÃ§Ã£o do vento:
    AIN3 = sinal
    referÃªncia = AVSS
*/

// ESCALAS ANALÃ“GICAS
const float TENSAO_MIN_SENSOR_MV = 0.0f;
const float TENSAO_MAX_SENSOR_MV = 5000.0f;

// AnemÃ´metro
const float VENTO_MIN_MS = 0.0f;
const float VENTO_MAX_MS = 30.0f;
const float LIMIAR_VENTO_MV = 20.0f; // rotor parado ficou ~15 mV nos testes

// PiranÃ´metro
const float IRRADIANCIA_MIN_WM2 = 0.0f;
const float IRRADIANCIA_MAX_WM2 = 1800.0f;

// DireÃ§Ã£o do vento
const float DIRECAO_MIN_GRAUS = 0.0f;
const float DIRECAO_MAX_GRAUS = 360.0f;

float converterLinear(float entrada, float inMin, float inMax, float outMin, float outMax) {
  if (inMax == inMin) {
    return outMin;
  }

  float x = constrain(entrada, inMin, inMax);
  return outMin + (x - inMin) * (outMax - outMin) / (inMax - inMin);
}

/*
  LÃª uma configuraÃ§Ã£o do multiplexador interno do ADS1220.

  Neste projeto:
    ADS1220_MUX_0_1    -> AIN0 - AIN1  (piranÃ´metro diferencial)
    ADS1220_MUX_2_AVSS -> AIN2 - AVSS  (velocidade do vento)
    ADS1220_MUX_3_AVSS -> AIN3 - AVSS  (direÃ§Ã£o do vento)

  ApÃ³s a troca do MUX, a primeira conversÃ£o Ã© descartada.
*/
float lerADS1220(ADS1220_MUX mux, int numeroAmostras = 5) {
  if (!adsDisponivel) {
    return NAN;
  }

  ads.setCompareChannels(mux);
  esperarComPluviometro(10);

  // Descarta a primeira conversÃ£o apÃ³s mudar o MUX.
  atualizarPluviometro();
  (void)ads.getVoltage_mV();
  atualizarPluviometro();

  float soma = 0.0f;
  int validas = 0;

  for (int i = 0; i < numeroAmostras; i++) {
    atualizarPluviometro();
    float valor = ads.getVoltage_mV();
    atualizarPluviometro();
    if (!isnan(valor)) {
      soma += valor;
      validas++;
    }
    esperarComPluviometro(5);
  }

  if (validas == 0) {
    return NAN;
  }

  return soma / validas;
}

float lerIrradiancia() {
  // LigaÃ§Ã£o fÃ­sica validada:
  // AIN0 = verde (sinal -) e AIN1 = azul (sinal +).
  // O MUX_0_1 mede AIN0 - AIN1, entÃ£o invertemos o sinal.
  float bruto_mV = lerADS1220(ADS1220_MUX_0_1);

  if (isnan(bruto_mV)) {
    return NAN;
  }

  float tensao_mV = -bruto_mV;

  return converterLinear(
    tensao_mV,
    TENSAO_MIN_SENSOR_MV,
    TENSAO_MAX_SENSOR_MV,
    IRRADIANCIA_MIN_WM2,
    IRRADIANCIA_MAX_WM2
  );
}

float lerVelocidadeVento() {
  // AnemÃ´metro no AIN2, leitura single-ended em relaÃ§Ã£o ao AVSS.
  float tensao_mV = lerADS1220(ADS1220_MUX_2_AVSS);

  if (isnan(tensao_mV)) {
    return NAN;
  }

  // Nos testes com o rotor parado a saÃ­da ficou em torno de 15 mV.
  if (tensao_mV < LIMIAR_VENTO_MV) {
    return 0.0f;
  }

  return converterLinear(
    tensao_mV,
    TENSAO_MIN_SENSOR_MV,
    TENSAO_MAX_SENSOR_MV,
    VENTO_MIN_MS,
    VENTO_MAX_MS
  );
}

float lerDirecaoVento() {
  // DireÃ§Ã£o do vento no AIN3, leitura single-ended em relaÃ§Ã£o ao AVSS.
  float tensao_mV = lerADS1220(ADS1220_MUX_3_AVSS);

  if (isnan(tensao_mV)) {
    return NAN;
  }

  float graus = converterLinear(
    tensao_mV,
    TENSAO_MIN_SENSOR_MV,
    TENSAO_MAX_SENSOR_MV,
    DIRECAO_MIN_GRAUS,
    DIRECAO_MAX_GRAUS
  );

  // Evita publicar 360Â°; 360Â° equivale a 0Â°.
  if (graus >= 360.0f) {
    graus = 0.0f;
  }

  return graus;
}

// MLX90614 / GY-906 - TEMPERATURA SUPERFICIAL
/*
  Os dois GY-906 normalmente saem de fÃ¡brica com o MESMO endereÃ§o I2C
  (0x5A). A soluÃ§Ã£o sugerida Ã© usar um TCA9548A.

  TCA canal 0 (SD0/SDA + SC0/SCL) -> GY-906 Parcela 1
  TCA canal 1 (SD1/SDA + SC1/SCL) -> GY-906 Parcela 2
*/
const uint8_t ENDERECO_TCA9548A = 0x70;
const uint8_t CANAL_MLX_PARCELA_1 = 0; //(SD0/SC0 = CANAL 0)
const uint8_t CANAL_MLX_PARCELA_2 = 1; //(SD1/SC1 = CANAL 1)
// TCA9548A e os dois GY-906 jÃ¡ estÃ£o instalados fisicamente.
const bool SENSORES_MLX90614_HABILITADOS = true;

Adafruit_MLX90614 mlxSolo1;
Adafruit_MLX90614 mlxSolo2;

bool tcaDisponivel = false;
bool mlxSolo1Disponivel = false;
bool mlxSolo2Disponivel = false;

bool tcaSelecionar(uint8_t canal) {
  if (canal > 7) {
    return false;
  }
  Wire.beginTransmission(ENDERECO_TCA9548A);
  Wire.write(1 << canal);
  return Wire.endTransmission() == 0;
}

bool detectarTCA9548A() {
  Wire.beginTransmission(ENDERECO_TCA9548A);
  return Wire.endTransmission() == 0;
}

float lerTemperaturaSuperficial1() {
  if (!tcaDisponivel || !mlxSolo1Disponivel) {
    return NAN;
  }
  if (!tcaSelecionar(CANAL_MLX_PARCELA_1)) {
    return NAN;
  }
  float t = mlxSolo1.readObjectTempC();
  if (isnan(t)) {
    return NAN;
  }
  return t;
}

float lerTemperaturaSuperficial2() {
  if (!tcaDisponivel || !mlxSolo2Disponivel) {
    return NAN;
  }
  if (!tcaSelecionar(CANAL_MLX_PARCELA_2)) {
    return NAN;
  }
  float t = mlxSolo2.readObjectTempC();
  if (isnan(t)) {
    return NAN;
  }
  return t;
}

// FLUXÃ”METROS
const int PIN_FLUXO_1 = 2;
const int PIN_FLUXO_2 = 3;
// Inicializador dos pulsos - zerado
volatile unsigned long pulsosFluxo1 = 0;
volatile unsigned long pulsosFluxo2 = 0;
// Calibracao SEN-HZ21WA: F(Hz) = 10 x Q(L/min)
const float FATOR_FLUXO_1 = 10.633f;
const float FATOR_FLUXO_2 = 13.7f;
// Variaveis calculo do volume total
float volumeTotal1 = 0.0f;
float volumeTotal2 = 0.0f;
//Contador de pulsos
void contarPulsoFluxo1() {
  pulsosFluxo1++;
}
void contarPulsoFluxo2() {
  pulsosFluxo2++;
}

// PLUVIÃ”METRO DE BÃSCULA
// LigaÃ§Ã£o: um fio no D5 e o outro no GND. Entrada com pull-up interno.
// No UNO R4 WiFi, D5 nÃ£o Ã© pino de interrupÃ§Ã£o externa; por isso a leitura
// Ã© feita por polling rÃ¡pido e repetida durante as rotinas de aquisiÃ§Ã£o.
const int PIN_PLUVIOMETRO = 5;
const float MM_POR_BASCULADA = 0.2f;
const unsigned long DEBOUNCE_PLUVIO_MS = 500UL;

unsigned long basculadasChuvaTotal = 0;
unsigned long basculadasChuvaPublicadas = 0;
unsigned long ultimoPulsoChuvaMs = 0;
int estadoAnteriorPluvio = HIGH;

void atualizarPluviometro() {
  int estadoAtual = digitalRead(PIN_PLUVIOMETRO);

  // Detecta o fechamento do reed switch: HIGH -> LOW.
  if (estadoAnteriorPluvio == HIGH && estadoAtual == LOW) {
    unsigned long agora = millis();

    if (agora - ultimoPulsoChuvaMs >= DEBOUNCE_PLUVIO_MS) {
      basculadasChuvaTotal++;
      ultimoPulsoChuvaMs = agora;

      Serial.print("PLUVIO: basculada detectada | total = ");
      Serial.print(basculadasChuvaTotal);
      Serial.print(" | chuva = ");
      Serial.print(basculadasChuvaTotal * MM_POR_BASCULADA, 1);
      Serial.println(" mm");
    }
  }

  estadoAnteriorPluvio = estadoAtual;
}

void esperarComPluviometro(unsigned long tempoMs) {
  unsigned long inicio = millis();
  while (millis() - inicio < tempoMs) {
    atualizarPluviometro();
    delay(1);
  }
}

// RELÃ‰S / VÃLVULAS
const int PIN_RELE_1 = 9;
const int PIN_RELE_2 = 10;
const bool RELE_ATIVO_BAIXO = true;
bool valvula1Aberta = false;
bool valvula2Aberta = false;

void escreverRele(int pino, bool ligar) {
  if (RELE_ATIVO_BAIXO) {
    digitalWrite(pino, ligar ? LOW : HIGH);
  }
  else {
    digitalWrite(pino, ligar ? HIGH : LOW);
  }
}

void abrirValvula1() {
  if (valvula1Aberta) {
    Serial.println("VALVULA 1 JA ESTA ABERTA");
    return;
  }
  escreverRele(PIN_RELE_1, true);
  valvula1Aberta = true;
  Serial.println("VALVULA 1 ABERTA");
}

void fecharValvula1() {
  escreverRele(PIN_RELE_1, false);
  if (valvula1Aberta) {
    Serial.println("VALVULA 1 FECHADA");
  }
  valvula1Aberta = false;
}

void abrirValvula2() {
  if (valvula2Aberta) {
    Serial.println("VALVULA 2 JA ESTA ABERTA");
    return;
  }
  escreverRele(PIN_RELE_2, true);
  valvula2Aberta = true;
  Serial.println("VALVULA 2 ABERTA");
}

void fecharValvula2() {
  escreverRele(PIN_RELE_2, false);
  if (valvula2Aberta) {
    Serial.println("VALVULA 2 FECHADA");
  }
  valvula2Aberta = false;
}

// MODOS / AUTOMÃTICO
bool modoAutomatico1 = false;
bool modoAutomatico2 = false;

/*
  NÃƒO ALTERAR PARA TRUE AINDA.
*/
const bool AUTO_HABILITADO_1 = false;
const bool AUTO_HABILITADO_2 = false;

// Parametros de umidade das sondas para controle
const float UMIDADE_LIGA_1 = 20.0f;
const float UMIDADE_DESLIGA_1 = 38.0f;
const float UMIDADE_LIGA_2 = 20.0f;
const float UMIDADE_DESLIGA_2 = 38.0f;

// EVENTOS E ALERTAS
/*
  severidade:
  0 = INFO
  1 = ALERTA
  2 = FALHA

  cÃ³digos:
  101 = vÃ¡lvula 1 aberta manualmente
  102 = vÃ¡lvula 1 fechada manualmente
  103 = irrigaÃ§Ã£o automÃ¡tica 1 iniciada
  104 = irrigaÃ§Ã£o automÃ¡tica 1 concluÃ­da

  201 = vÃ¡lvula 2 aberta manualmente
  202 = vÃ¡lvula 2 fechada manualmente
  203 = irrigaÃ§Ã£o automÃ¡tica 2 iniciada
  204 = irrigaÃ§Ã£o automÃ¡tica 2 concluÃ­da

  301..304 = sonda abaixo do ponto de murcha
  311..314 = sonda recuperada

  401 = possÃ­vel falha de fluxo IrrigaÃ§Ã£o 1
  402 = possÃ­vel falha de fluxo IrrigaÃ§Ã£o 2
*/

// Limite visual jÃ¡ usado no dashboard.
const float LIMITE_ALERTA_UMIDADE = 18.0f;

// Histerese para evitar liga/desliga repetitivo do alerta.
const float LIMITE_RECUPERACAO_UMIDADE = 20.0f;

/*
  Deixei FALSE atÃ© confirmar em campo que as quatro sondas estÃ£o
  conectadas e com leitura coerente. Isso evita registrar alertas
  falsos de uma sonda desconectada/seca durante a bancada.
*/
const bool ALERTAS_UMIDADE_HABILITADOS = false;

bool alertaUmidadeAtivo[4] = {false, false, false, false};
/*
  DetecÃ§Ã£o de falha de fluxo fica pronta, mas bloqueada
  atÃ© validaÃ§Ã£o fÃ­sica dos fluxÃ´metros.
*/
const bool DETECCAO_FALHA_FLUXO_HABILITADA = false;

const float VAZAO_MINIMA_COM_VALVULA_ABERTA = 0.05f;
const unsigned long TEMPO_GRACA_FLUXO_MS = 10000UL;

unsigned long instanteAberturaValvula1 = 0;
unsigned long instanteAberturaValvula2 = 0;

bool falhaFluxo1Ativa = false;
bool falhaFluxo2Ativa = false;

void publicarEvento(int evento, int severidade, int parcela, float valor) {
  uint32_t timestamp = obterTimestamp();
  //Iniciando JSON eventos
  String payload = "{";

  payload += "\"timestamp\":";
  payload += String(timestamp);
  payload += ",";

  payload += "\"evento\":";
  payload += String(evento);
  payload += ",";

  payload += "\"severidade\":";
  payload += String(severidade);
  payload += ",";

  payload += "\"parcela\":";
  payload += String(parcela);
  payload += ",";

  payload += "\"valor\":";
  payload += String(valor, 3);

  payload += "}";

  Serial.print("EVENTO [");
  Serial.print(TOPICO_EVENTOS);
  Serial.print("]: ");
  Serial.println(payload);

  if (!iot.isConnected()) {
    Serial.println(
      "EVENTO NAO PUBLICADO: MQTT desconectado."
    );
    return;
  }
  bool ok = iot.publish(TOPICO_EVENTOS, payload.c_str());
  Serial.println(ok ? "EVENTO MQTT: OK" : "EVENTO MQTT: FALHOU");
}

void atualizarAlertaSonda(int indice, float umidade) {
  if (!ALERTAS_UMIDADE_HABILITADOS) {
    return;
  }
  if (indice < 0 || indice > 3) {
    return;
  }
  int codigoAlerta = 301 + indice;
  int codigoRecuperacao = 311 + indice;
  // Sondas 1 e 2 -> Parcela 1
  // Sondas 3 e 4 -> Parcela 2
  int parcela = (indice < 2) ? 1 : 2;
  if (!alertaUmidadeAtivo[indice] && umidade < LIMITE_ALERTA_UMIDADE) {
    alertaUmidadeAtivo[indice] = true;
    publicarEvento(codigoAlerta, 1, parcela, umidade);
  }
  else if (alertaUmidadeAtivo[indice] && umidade >= LIMITE_RECUPERACAO_UMIDADE) {
    alertaUmidadeAtivo[indice] = false;
    publicarEvento(codigoRecuperacao, 0, parcela, umidade);
  }
}

void verificarFalhaFluxo(float vazao1, float vazao2) {
  if (!DETECCAO_FALHA_FLUXO_HABILITADA) {
    return;
  }
  unsigned long agora = millis();
  // IrrigaÃ§Ã£o 1
  if (valvula1Aberta) {
    if (instanteAberturaValvula1 == 0) {
      instanteAberturaValvula1 = agora;
    }
    if (agora - instanteAberturaValvula1 >= TEMPO_GRACA_FLUXO_MS && vazao1 <= VAZAO_MINIMA_COM_VALVULA_ABERTA && !falhaFluxo1Ativa) {
      falhaFluxo1Ativa = true;
      publicarEvento(401, 2, 1, vazao1);
    }
    if (vazao1 > VAZAO_MINIMA_COM_VALVULA_ABERTA) {
      falhaFluxo1Ativa = false;
    }
  }
  else {
    instanteAberturaValvula1 = 0;
    falhaFluxo1Ativa = false;
  }

  // IrrigaÃ§Ã£o 2
  if (valvula2Aberta) {
    if (instanteAberturaValvula2 == 0) {
      instanteAberturaValvula2 = agora;
    }
    if (agora - instanteAberturaValvula2 >= TEMPO_GRACA_FLUXO_MS && vazao2 <= VAZAO_MINIMA_COM_VALVULA_ABERTA && !falhaFluxo2Ativa) {
      falhaFluxo2Ativa = true;
      publicarEvento(402, 2, 2, vazao2);
    }
    if (vazao2 > VAZAO_MINIMA_COM_VALVULA_ABERTA) {
      falhaFluxo2Ativa = false;
    }
  }
  else {
    instanteAberturaValvula2 = 0;
    falhaFluxo2Ativa = false;
  }
}

// CONTROLE AUTOMÃTICO
void controleAutomatico1(float umidade1, float umidade2) {
  if (!modoAutomatico1) {
    return;
  }
  if (!AUTO_HABILITADO_1) {
    if (valvula1Aberta) {
      Serial.println("SEGURANCA: AUTO 1 BLOQUEADO");
      fecharValvula1();
    }
    modoAutomatico1 = false;
    return;
  }
  if (umidade1 <= UMIDADE_LIGA_1 && umidade2 <= UMIDADE_LIGA_1) {
    if (!valvula1Aberta) {
      Serial.println("AUTO 1: ABRINDO VALVULA 1");
      abrirValvula1();
      publicarEvento(103, 0, 1, (umidade1 + umidade2) / 2.0f);
    }
    return;
  }
  if (umidade1 >= UMIDADE_DESLIGA_1 && umidade2 >= UMIDADE_DESLIGA_1) {
    if (valvula1Aberta) {
      Serial.println("AUTO 1: FECHANDO VALVULA 1");
      fecharValvula1();
      publicarEvento(104, 0, 1, (umidade1 + umidade2) / 2.0f);
    }
    return;
  }
  // Entre 20 e 38 % mantÃ©m o estado atual.
}

void controleAutomatico2(float umidade3, float umidade4) {
  if (!modoAutomatico2) {
    return;
  }
  if (!AUTO_HABILITADO_2) {
    if (valvula2Aberta) {
      Serial.println("SEGURANCA: AUTO 2 BLOQUEADO");
      fecharValvula2();
    }
    modoAutomatico2 = false;
    return;
  }
  if (umidade3 <= UMIDADE_LIGA_2 && umidade4 <= UMIDADE_LIGA_2) {
    if (!valvula2Aberta) {
      Serial.println("AUTO 2: ABRINDO VALVULA 2");
      abrirValvula2();
      publicarEvento(203, 0, 2, (umidade3 + umidade4) / 2.0f);
    }
    return;
  }
  if (umidade3 >= UMIDADE_DESLIGA_2 && umidade4 >= UMIDADE_DESLIGA_2) {
    if (valvula2Aberta) {
      Serial.println("AUTO 2: FECHANDO VALVULA 2");
      fecharValvula2();
      publicarEvento(204, 0, 2, (umidade3 + umidade4) / 2.0f);
    }
    return;
  }
}

// COMANDOS
void processarComando(String comando) {
  comando.trim();
  comando.toUpperCase();
  Serial.println();
  Serial.print("Processando comando: ");
  Serial.println(comando);

  // ---------------- MODO 1 AUTO ----------------
  if (comando == "MODO,1,AUTO") {
    if (!AUTO_HABILITADO_1) {
      modoAutomatico1 = false;
      fecharValvula1();
      Serial.println("ERRO,MODO,1,AUTO_NAO_HABILITADO");
      Serial.println("Irrigacao 1 permanece em MANUAL.");
      return;
    }
    fecharValvula1();
    modoAutomatico1 = true;
    Serial.println("ACK,MODO,1,AUTO");
  }

  // ---------------- MODO 1 MANUAL ----------------
  else if (comando == "MODO,1,MANUAL") {
    fecharValvula1();
    modoAutomatico1 = false;
    Serial.println("ACK,MODO,1,MANUAL");
  }

  // ---------------- MODO 2 AUTO ----------------
  else if (comando == "MODO,2,AUTO") {
    if (!AUTO_HABILITADO_2) {
      modoAutomatico2 = false;
      fecharValvula2();
      Serial.println("ERRO,MODO,2,AUTO_NAO_HABILITADO");
      Serial.println("Irrigacao 2 permanece em MANUAL.");
      return;
    }
    fecharValvula2();
    modoAutomatico2 = true;
    Serial.println("ACK,MODO,2,AUTO");
  }

  // ---------------- MODO 2 MANUAL ----------------
  else if (comando == "MODO,2,MANUAL") {
    fecharValvula2();
    modoAutomatico2 = false;
    Serial.println("ACK,MODO,2,MANUAL");
  }

  // ---------------- VÃLVULA 1 ON ----------------
  else if (comando == "VALVULA,1,ON") {
    if (modoAutomatico1) {
      Serial.println("ERRO,VALVULA,1,CONTROLE_MANUAL_BLOQUEADO");
      return;
    }
    bool estavaAberta = valvula1Aberta;
    abrirValvula1();
    if (!estavaAberta && valvula1Aberta) {
      publicarEvento(101, 0, 1, 1.0f);
    }
    Serial.println("ACK,VALVULA,1,ON");
  }

  // ---------------- VÃLVULA 1 OFF ----------------
  else if (comando == "VALVULA,1,OFF") {
    if (modoAutomatico1) {
      Serial.println("ERRO,VALVULA,1,CONTROLE_MANUAL_BLOQUEADO");
      return;
    }
    bool estavaAberta = valvula1Aberta;
    fecharValvula1();
    if (estavaAberta && !valvula1Aberta) {
      publicarEvento(102, 0, 1, 0.0f);
    }
    Serial.println("ACK,VALVULA,1,OFF");
  }

  // ---------------- VÃLVULA 2 ON ----------------
  else if (comando == "VALVULA,2,ON") {
    if (modoAutomatico2) {
      Serial.println("ERRO,VALVULA,2,CONTROLE_MANUAL_BLOQUEADO");
      return;
    }
    bool estavaAberta = valvula2Aberta;
    abrirValvula2();
    if (!estavaAberta && valvula2Aberta) {
      publicarEvento(201, 0, 2, 1.0f);
    }
    Serial.println("ACK,VALVULA,2,ON");
  }

  // ---------------- VÃLVULA 2 OFF ----------------
  else if (comando == "VALVULA,2,OFF") {
    if (modoAutomatico2) {
      Serial.println("ERRO,VALVULA,2,CONTROLE_MANUAL_BLOQUEADO");
      return;
    }
    bool estavaAberta = valvula2Aberta;
    fecharValvula2();
    if (estavaAberta && !valvula2Aberta) {
      publicarEvento(202, 0, 2, 0.0f);
    }
    Serial.println("ACK,VALVULA,2,OFF");
  }

  // ---------------- FECHAR TODAS ----------------
  else if (
    comando == "VALVULA,TODAS,OFF") {
    bool v1EstavaAberta = valvula1Aberta;
    bool v2EstavaAberta = valvula2Aberta;
    modoAutomatico1 = false;
    modoAutomatico2 = false;
    fecharValvula1();
    fecharValvula2();
    if (v1EstavaAberta) {
      publicarEvento(102, 0, 1, 0.0f);
    }
    if (v2EstavaAberta) {
      publicarEvento(202, 0, 2, 0.0f);
    }
    Serial.println("ACK,VALVULA,TODAS,OFF");
    Serial.println("SEGURANCA: AMBAS AS IRRIGACOES EM MANUAL");
  }

  // ---------------- STATUS ----------------
  else if (comando == "STATUS") {
    Serial.println();
    Serial.println("=========== STATUS ===========");
    Serial.print("Valvula 1: ");
    Serial.println(valvula1Aberta ? "ABERTA" : "FECHADA");
    Serial.print("Modo 1: ");
    Serial.println(modoAutomatico1 ? "AUTO" : "MANUAL");
    Serial.print("Auto 1: ");
    Serial.println(AUTO_HABILITADO_1 ? "HABILITADO" : "BLOQUEADO");
    Serial.print("Valvula 2: ");
    Serial.println(valvula2Aberta ? "ABERTA" : "FECHADA");
    Serial.print("Modo 2: ");
    Serial.println(modoAutomatico2 ? "AUTO" : "MANUAL");
    Serial.print("Auto 2: ");
    Serial.println(AUTO_HABILITADO_2 ? "HABILITADO" : "BLOQUEADO");
    Serial.println("==============================");
  }

  // ---------------- INVÃLIDO ----------------
  else {
    Serial.print("ERRO,COMANDO_DESCONHECIDO,");
    Serial.println(comando);
  }
}

void lerComandosSerial() {
  if (Serial.available() > 0) {
    String comando = Serial.readStringUntil('\n');
    processarComando(comando);
  }
}

void aoReceberComandoMQTT(String payload) {
  Serial.println();
  Serial.println("================================");
  Serial.println("COMANDO MQTT RECEBIDO");
  Serial.print("Topico: ");
  Serial.println(TOPICO_COMANDO);
  Serial.print("Payload: ");
  Serial.println(payload);
  Serial.println("================================");
  processarComando(payload);
}

// UTILITÃRIOS
static const char OTA_FILE_LOCATION[] =
  "URL_OTA_DESABILITADA_EM_LEGACY";

void atualizarFirmwareOTA() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("OTA: Wi-Fi nao conectado.");
    return;
  }

  OTAUpdate ota;
  int ret = ota.begin("/update.bin");
  if (ret != OTAUpdate::OTA_ERROR_NONE) {
    Serial.print("OTA: erro ao iniciar (");
    Serial.print(ret);
    Serial.println(").");
    return;
  }

  ret = ota.setCACert(root_ca);
  if (ret != OTAUpdate::OTA_ERROR_NONE) {
    Serial.print("OTA: erro ao configurar certificado (");
    Serial.print(ret);
    Serial.println(").");
    return;
  }

  int otaSize = ota.download(OTA_FILE_LOCATION, "/update.bin");
  if (otaSize <= 0) {
    Serial.print("OTA: erro ao baixar (");
    Serial.print(otaSize);
    Serial.println(").");
    return;
  }

  ret = ota.verify();
  if (ret != OTAUpdate::OTA_ERROR_NONE) {
    Serial.print("OTA: erro ao verificar (");
    Serial.print(ret);
    Serial.println(").");
    return;
  }

  ret = ota.update("/update.bin");
  if (ret != OTAUpdate::OTA_ERROR_NONE) {
    Serial.print("OTA: erro ao atualizar (");
    Serial.print(ret);
    Serial.println(").");
  }
}

int estadoNumerico(bool estado) {
  return estado ? 1 : 0;
}

void setup() {
  Serial.begin(115200);

  // ADC interno do UNO R4
  analogReadResolution(14);

  // I2C
  Wire.begin();
  Wire.setClock(50000); // validado com os GY-906 / MLX90614

  // SPI
  SPI.begin();

  // DHT22
  dht.begin();

  // ---------------- RTC ----------------
  if (!rtc.begin()) {
    Serial.println("ERRO: RTC DS3231 nao encontrado.");
    while (1) {
      delay(1000);
    }
  }
  /*
    NÃ£o sobrescreve o relÃ³gio a cada boot.
    SÃ³ corrige com horÃ¡rio da compilaÃ§Ã£o se o RTC tiver perdido energia.
  */
  if (rtc.lostPower()) {
    Serial.println("RTC perdeu a hora. Ajustando...");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    Serial.println("RTC ajustado.");
  }

  // ---------------- ADS1220 ----------------
  if (SENSORES_ADS1220_HABILITADOS) {
    Serial.println();
    Serial.println("Inicializando ADS1220...");
    if (ads.init()) {
      adsDisponivel = true;
      ads.setAvddAvssAsVrefAndCalibrate();
      ads.bypassPGA(true);
      ads.setGain(ADS1220_GAIN_1);
      ads.setDataRate(ADS1220_DR_LVL_0);
      ads.setConversionMode(ADS1220_SINGLE_SHOT);
      Serial.println("ADS1220 configurado.");
      Serial.print("VRef calibrada: ");
      Serial.println(ads.getVRef_V(), 4);
    }
    else {
      Serial.println("AVISO: ADS1220 nao encontrado.");
    }
  }
  else {
    Serial.println("ADS1220: BLOQUEADO ATE INSTALACAO");
  }

  // ---------------- MLX90614 ----------------
  if (SENSORES_MLX90614_HABILITADOS) {
    Serial.println();
    Serial.println("Inicializando TCA9548A + MLX90614...");
    tcaDisponivel = detectarTCA9548A();
    if (!tcaDisponivel) {
      Serial.println("AVISO: TCA9548A nao encontrado.");
    }
    else {
      if (tcaSelecionar(CANAL_MLX_PARCELA_1)) {
        mlxSolo1Disponivel = mlxSolo1.begin();
      }
      if (tcaSelecionar(CANAL_MLX_PARCELA_2)) {
        mlxSolo2Disponivel = mlxSolo2.begin();
      }
      Serial.print("MLX Parcela 1: ");
      Serial.println(mlxSolo1Disponivel ? "OK" : "NAO ENCONTRADO");
      Serial.print("MLX Parcela 2: ");
      Serial.println(mlxSolo2Disponivel ? "OK" : "NAO ENCONTRADO");
    }
  }
  else {
    Serial.println("MLX90614: BLOQUEADO ATE INSTALACAO");
  }

  // ---------------- FLUXÃ”METROS ----------------
  pinMode(PIN_FLUXO_1, INPUT);
  pinMode(PIN_FLUXO_2, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_FLUXO_1), contarPulsoFluxo1, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_FLUXO_2), contarPulsoFluxo2, RISING);

  // ---------------- PLUVIÃ”METRO ----------------
  pinMode(PIN_PLUVIOMETRO, INPUT_PULLUP);
  estadoAnteriorPluvio = digitalRead(PIN_PLUVIOMETRO);

  // ---------------- RELÃ‰S ----------------
  pinMode(PIN_RELE_1, OUTPUT);
  pinMode(PIN_RELE_2, OUTPUT);

  modoAutomatico1 = false;
  modoAutomatico2 = false;

  fecharValvula1();
  fecharValvula2();

  // ---------------- IOT ----------------
  Serial.println();
  Serial.println("Inicializando IoT...");
  iot.begin("ArduinoR4-Setup");
  iot.onCommand(TOPICO_COMANDO, aoReceberComandoMQTT);
  atualizarFirmwareOTA();

  delay(2000);

  Serial.println();
  Serial.println("Monitoramento Projeto Pe de Feijao");
  Serial.println("================================");
  Serial.println("TELEMETRIA NUMERICA ATIVADA");
  Serial.println("EVENTOS MQTT ATIVADOS");
  Serial.println(AUTO_HABILITADO_1 ? "AUTO 1: HABILITADO" : "AUTO 1: BLOQUEADO PARA TESTE");
  Serial.println(AUTO_HABILITADO_2 ? "AUTO 2: HABILITADO" : "AUTO 2: BLOQUEADO PARA TESTE");
  Serial.println("================================");
}

void loop() {
  atualizarPluviometro();
  iot.loop();
  atualizarPluviometro();
  lerComandosSerial();
  atualizarPluviometro();
  monitoramento();
  atualizarPluviometro();
}

// AQUISIÃ‡ÃƒO / MONITORAMENTO
const unsigned long INTERVALO = 2500UL;
unsigned long tempoAnterior = 0;

void monitoramento() {
  unsigned long tempoAtual = millis();
  if (tempoAtual - tempoAnterior < INTERVALO) {
    return;
  }
  unsigned long deltaTms = tempoAtual - tempoAnterior;
  float deltaT = deltaTms / 1000.0f;
  tempoAnterior = tempoAtual;

  // ---------------- SONDAS ----------------
  int sonda1 = lerSonda(PIN_SONDA_1);
  int sonda2 = lerSonda(PIN_SONDA_2);
  int sonda3 = lerSonda(PIN_SONDA_3);
  int sonda4 = lerSonda(PIN_SONDA_4);

  float umidade1 = calcularUmidade(sonda1, ADC_SECO[0], ADC_UMIDO[0]);
  float umidade2 = calcularUmidade(sonda2, ADC_SECO[1], ADC_UMIDO[1]);
  float umidade3 = calcularUmidade(sonda3, ADC_SECO[2], ADC_UMIDO[2]);
  float umidade4 = calcularUmidade(sonda4, ADC_SECO[3], ADC_UMIDO[3]);

  // Alertas apenas em transiÃ§Ã£o.
  atualizarAlertaSonda(0, umidade1);
  atualizarAlertaSonda(1, umidade2);
  atualizarAlertaSonda(2, umidade3);
  atualizarAlertaSonda(3, umidade4);

  // ---------------- AUTO ----------------
  controleAutomatico1(umidade1, umidade2);
  controleAutomatico2(umidade3, umidade4);

  // ---------------- DHT22 ----------------
  atualizarPluviometro();
  float temperaturaAr = dht.readTemperature();
  atualizarPluviometro();
  float umidadeAr = dht.readHumidity();
  atualizarPluviometro();

  int temperaturaArValida = 1;
  int umidadeArValida = 1;

  if (isnan(temperaturaAr)) {
    temperaturaAr = -9999.0f;
    temperaturaArValida = 0;
  }

  if (isnan(umidadeAr)) {
    umidadeAr = -9999.0f;
    umidadeArValida = 0;
  }

  // ---------------- FLUXÃ”METROS ----------------
  noInterrupts();
  unsigned long contagem1 = pulsosFluxo1;
  unsigned long contagem2 = pulsosFluxo2;

  pulsosFluxo1 = 0;
  pulsosFluxo2 = 0;

  interrupts();

  atualizarPluviometro();
  unsigned long basculadasChuvaSnapshot = basculadasChuvaTotal;

  float frequencia1 = contagem1 / deltaT;
  float frequencia2 = contagem2 / deltaT;

  float vazao1 = frequencia1 / FATOR_FLUXO_1;
  float vazao2 = frequencia2 / FATOR_FLUXO_2;

  volumeTotal1 += vazao1 * (deltaT / 60.0f);
  volumeTotal2 += vazao2 * (deltaT / 60.0f);

  verificarFalhaFluxo(vazao1, vazao2);

  // ---------------- PLUVIÃ”METRO ----------------
  unsigned long basculadasIntervalo = basculadasChuvaSnapshot - basculadasChuvaPublicadas;
  basculadasChuvaPublicadas = basculadasChuvaSnapshot;

  float chuvaIntervalo = basculadasIntervalo * MM_POR_BASCULADA;
  float chuvaAcumulada = basculadasChuvaSnapshot * MM_POR_BASCULADA;

  // ---------------- NOVOS SENSORES ----------------
  float velocidadeVento = NAN;
  float irradiancia = NAN;
  float direcaoVento = NAN;
  float tempSolo1 = NAN;
  float tempSolo2 = NAN;

  bool velocidadeVentoValida = false;
  bool irradianciaValida = false;
  bool direcaoVentoValida = false;
  bool tempSolo1Valida = false;
  bool tempSolo2Valida = false;

  if (SENSORES_ADS1220_HABILITADOS && adsDisponivel) {
    // Ordem de leitura do MUX:
    // AIN0-AIN1 -> irradiÃ¢ncia
    // AIN2      -> velocidade
    // AIN3      -> direÃ§Ã£o
    irradiancia = lerIrradiancia();
    velocidadeVento = lerVelocidadeVento();
    direcaoVento = lerDirecaoVento();

    irradianciaValida = !isnan(irradiancia);
    velocidadeVentoValida = !isnan(velocidadeVento);
    direcaoVentoValida = !isnan(direcaoVento);
  }

  if (SENSORES_MLX90614_HABILITADOS && tcaDisponivel) {
    tempSolo1 = lerTemperaturaSuperficial1();
    tempSolo2 = lerTemperaturaSuperficial2();

    tempSolo1Valida = !isnan(tempSolo1);
    tempSolo2Valida = !isnan(tempSolo2);
  }

  // ---------------- TIMESTAMP ----------------
  uint32_t timestamp = obterTimestamp();

  // ---------------- ESTADOS ----------------
  int estadoValvula1 = estadoNumerico(valvula1Aberta);
  int estadoValvula2 = estadoNumerico(valvula2Aberta);

  int estadoModo1 = estadoNumerico(modoAutomatico1);
  int estadoModo2 = estadoNumerico(modoAutomatico2);

  int estadoAutoHabilitado1 = estadoNumerico(AUTO_HABILITADO_1);
  int estadoAutoHabilitado2 =estadoNumerico(AUTO_HABILITADO_2);

  // ---------------- JSON ----------------
  String payload = "{";
  payload += "\"timestamp\":";
  payload += String(timestamp);
  payload += ",";

  payload += "\"umidadeSolo1\":";
  payload += String(umidade1, 2);
  payload += ",";
  payload += "\"umidadeSolo2\":";
  payload += String(umidade2, 2);
  payload += ",";
  payload += "\"umidadeSolo3\":";
  payload += String(umidade3, 2);
  payload += ",";
  payload += "\"umidadeSolo4\":";
  payload += String(umidade4, 2);
  payload += ",";

  payload += "\"temperaturaAr\":";
  payload += String(temperaturaAr,2);
  payload += ",";
  payload += "\"temperaturaArValida\":";
  payload += String(temperaturaArValida);
  payload += ",";

  payload += "\"umidadeAr\":";
  payload += String(umidadeAr,2);
  payload += ",";
  payload += "\"umidadeArValida\":";
  payload += String(umidadeArValida);
  payload += ",";

  payload += "\"vazao1\":";
  payload += String(vazao1,3);
  payload += ",";
  payload += "\"vazao2\":";
  payload += String(vazao2,3);
  payload += ",";

  payload += "\"volumeTotal1\":";
  payload += String(volumeTotal1,3);
  payload += ",";
  payload += "\"volumeTotal2\":";
  payload += String(volumeTotal2,3);
  payload += ",";

  payload += "\"basculadasChuva\":";
  payload += String(basculadasChuvaSnapshot);
  payload += ",";
  payload += "\"basculadasChuvaIntervalo\":";
  payload += String(basculadasIntervalo);
  payload += ",";
  payload += "\"chuvaIntervalo\":";
  payload += String(chuvaIntervalo,1);
  payload += ",";
  payload += "\"chuvaAcumulada\":";
  payload += String(chuvaAcumulada,1);
  payload += ",";

  payload += "\"valvula1\":";
  payload += String(estadoValvula1);
  payload += ",";
  payload += "\"valvula2\":";
  payload += String(estadoValvula2);
  payload += ",";

  payload += "\"modo1\":";
  payload += String(estadoModo1);
  payload += ",";
  payload += "\"modo2\":";
  payload += String(estadoModo2);
  payload += ",";

  payload += "\"autoHabilitado1\":";
  payload += String(estadoAutoHabilitado1);
  payload += ",";
  payload += "\"autoHabilitado2\":";
  payload += String(estadoAutoHabilitado2);

  /*
    Os campos dos sensores adicionais sÃ³ sÃ£o enviados quando
    a respectiva leitura Ã© vÃ¡lida.
  */

  if (velocidadeVentoValida) {
    payload += ",";
    payload += "\"velocidadeVento\":";
    payload += String(velocidadeVento, 3);
  }

  if (irradianciaValida) {
    payload += ",";
    payload += "\"irradiancia\":";
    payload += String(irradiancia, 2);
  }

  if (direcaoVentoValida) {
    payload += ",";
    payload += "\"direcaoVento\":";
    payload += String(direcaoVento, 2);
  }

  if (tempSolo1Valida) {
    payload += ",";
    payload += "\"tempSolo1\":";
    payload += String(tempSolo1,2);
  }

  if (tempSolo2Valida) {
    payload += ",";
    payload += "\"tempSolo2\":";
    payload += String(tempSolo2,2);
  }
  payload += "}";

  // ---------------- MQTT ----------------
  if (iot.isConnected()) {
    Serial.println();
    Serial.print("Publicando em [");
    Serial.print(iot.getMqttTopic());
    Serial.print("]: ");
    Serial.println(payload);
    bool publicado = iot.publish(payload.c_str());
    Serial.println(publicado ? "MQTT publish: OK" : "MQTT publish: FALHOU");
    Serial.print("Tamanho do payload: ");
    Serial.print(payload.length());
    Serial.println(" bytes");
  }
  else {
    Serial.println();
    Serial.println("MQTT desconectado - dados nao publicados.");
    Serial.print("Payload local: ");
    Serial.println(payload);
  }
}
