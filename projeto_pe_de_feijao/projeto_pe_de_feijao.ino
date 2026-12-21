/*
  PROJETO PÉ DE FEIJÃO - Arduino UNO R4 WiFi
*/

#include <Wire.h>
#include <SPI.h>
#include <RTClib.h>
#include <DHT.h>
#include <IotConnect.h>
#include <EEPROM.h>
#include <ADS1220_WE.h>
#include <Adafruit_MLX90614.h>
#include <WiFiS3.h>
#include <ArduinoOTA.h>
#include "secrets.h"

// ---------------- CONFIGURAÇÃO PADRÃO EEPROM ----------------
const char* DEFAULT_WIFI_SSID    = SECRET_WIFI_SSID;
const char* DEFAULT_WIFI_PASS    = SECRET_WIFI_PASS;
const char* DEFAULT_MQTT_SRV     = SECRET_MQTT_SERVER;
const uint16_t DEFAULT_MQTT_PORT = SECRET_MQTT_PORT;
const char* DEFAULT_MQTT_TOPIC   = "esp32/sensores";

bool otaIniciado = false;
bool valvula1Aberta = false;
bool valvula2Aberta = false;

// ---------------- CONSOLE WEB ENXUTO (PORTA 8080) ----------------
WiFiServer webDebug(8080);
bool webDebugIniciado = false;
String bufferLogsWeb = "";

void logConsole(const String& mensagem) {
  Serial.println(mensagem);
  bufferLogsWeb += mensagem + "\n";
  if (bufferLogsWeb.length() > 1500) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - 1500);
  }
}

void logConsole(const __FlashStringHelper* mensagem) {
  Serial.println(mensagem);
  bufferLogsWeb += String(mensagem) + "\n";
  if (bufferLogsWeb.length() > 1500) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - 1500);
  }
}

void atualizarPluviometro();
void esperarComPluviometro(unsigned long tempoMs);
void processarComando(String comando);

void atenderWebDebug() {
  if (!webDebugIniciado) return;

  WiFiClient client = webDebug.available();
  if (client) {
    String req = client.readStringUntil('\r');
    client.flush();

    if (req.indexOf(F("GET /v1/on")) >= 0) processarComando(F("VALVULA,1,ON"));
    else if (req.indexOf(F("GET /v1/off")) >= 0) processarComando(F("VALVULA,1,OFF"));
    else if (req.indexOf(F("GET /v2/on")) >= 0) processarComando(F("VALVULA,2,ON"));
    else if (req.indexOf(F("GET /v2/off")) >= 0) processarComando(F("VALVULA,2,OFF"));
    else if (req.indexOf(F("GET /off")) >= 0) processarComando(F("VALVULA,TODAS,OFF"));
    else if (req.indexOf(F("GET /st")) >= 0) processarComando(F("STATUS"));
    else if (req.indexOf(F("GET /clr")) >= 0) bufferLogsWeb = F("--- Limpo ---\n");

    client.print(F("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nRefresh: 3; url=/\r\nConnection: close\r\n\r\n"
                   "<html><body bgcolor=#111 text=#0f6 style='font-family:monospace'>"
                   "<b>PE DE FEIJAO</b><br><br>V1:"));
    client.print(valvula1Aberta ? F("ON ") : F("OFF "));
    client.print(F("<a href=/v1/on><button>Ligar</button></a> <a href=/v1/off><button>Desligar</button></a> | V2:"));
    client.print(valvula2Aberta ? F("ON ") : F("OFF "));
    client.print(F("<a href=/v2/on><button>Ligar</button></a> <a href=/v2/off><button>Desligar</button></a><br><br>"
                   "<a href=/off><button>Fechar Todas</button></a> "
                   "<a href=/st><button>STATUS</button></a> "
                   "<a href=/clr><button>Limpar</button></a><hr><pre>"));
    client.print(bufferLogsWeb);
    client.print(F("</pre></body></html>"));

    delay(1);
    client.stop();
  }
}

void garantirConfigPadraoEEPROM() {
  IotConnectConfig cfg;
  EEPROM.get(0, cfg);

  if (cfg.magic != IOTCONNECT_EEPROM_MAGIC) {
    memset(&cfg, 0, sizeof(IotConnectConfig));
    cfg.magic = IOTCONNECT_EEPROM_MAGIC;
    strncpy(cfg.ssid, DEFAULT_WIFI_SSID, IOTCONNECT_SSID_MAXLEN - 1);
    strncpy(cfg.password, DEFAULT_WIFI_PASS, IOTCONNECT_PASS_MAXLEN - 1);
    strncpy(cfg.mqttServer, DEFAULT_MQTT_SRV, IOTCONNECT_MQTTSRV_MAXLEN - 1);
    cfg.mqttPort = DEFAULT_MQTT_PORT;
    strncpy(cfg.mqttTopic, DEFAULT_MQTT_TOPIC, IOTCONNECT_MQTTTOPIC_MAXLEN - 1);

    EEPROM.put(0, cfg);
    logConsole(F("EEPROM: config padrao gravada."));
  }
}

// IOT / MQTT
IotConnect iot;

const char* TOPICO_COMANDO = "pedefeijao/comando";
const char* TOPICO_EVENTOS = "pedefeijao/eventos";

// RTC
RTC_DS3231 rtc;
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

int ADC_SECO[4]  = {15471, 15487, 15469, 15483};
int ADC_UMIDO[4] = {4095, 4081, 4148, 2200};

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

// ADS1220
#define CS_ADS   7
#define DRDY_ADS 6
ADS1220_WE ads = ADS1220_WE(&SPI, CS_ADS, DRDY_ADS);

const bool SENSORES_ADS1220_HABILITADOS = true;
bool adsDisponivel = false;

const float TENSAO_MIN_SENSOR_MV = 0.0f;
const float TENSAO_MAX_SENSOR_MV = 5000.0f;
const float VENTO_MIN_MS = 0.0f;
const float VENTO_MAX_MS = 30.0f;
const float LIMIAR_VENTO_MV = 20.0f;
const float IRRADIANCIA_MIN_WM2 = 0.0f;
const float IRRADIANCIA_MAX_WM2 = 1800.0f;
const float DIRECAO_MIN_GRAUS = 0.0f;
const float DIRECAO_MAX_GRAUS = 360.0f;

float converterLinear(float entrada, float inMin, float inMax, float outMin, float outMax) {
  if (inMax == inMin) return outMin;
  float x = constrain(entrada, inMin, inMax);
  return outMin + (x - inMin) * (outMax - outMin) / (inMax - inMin);
}

float lerADS1220(ADS1220_MUX mux, int numeroAmostras = 5) {
  if (!adsDisponivel) return NAN;

  ads.setCompareChannels(mux);
  esperarComPluviometro(10);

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

  return (validas == 0) ? NAN : (soma / validas);
}

float lerIrradiancia() {
  float bruto_mV = lerADS1220(ADS1220_MUX_0_1);
  if (isnan(bruto_mV)) return NAN;
  return converterLinear(-bruto_mV, TENSAO_MIN_SENSOR_MV, TENSAO_MAX_SENSOR_MV, IRRADIANCIA_MIN_WM2, IRRADIANCIA_MAX_WM2);
}

float lerVelocidadeVento() {
  float tensao_mV = lerADS1220(ADS1220_MUX_2_AVSS);
  if (isnan(tensao_mV)) return NAN;
  if (tensao_mV < LIMIAR_VENTO_MV) return 0.0f;
  return converterLinear(tensao_mV, TENSAO_MIN_SENSOR_MV, TENSAO_MAX_SENSOR_MV, VENTO_MIN_MS, VENTO_MAX_MS);
}

float lerDirecaoVento() {
  float tensao_mV = lerADS1220(ADS1220_MUX_3_AVSS);
  if (isnan(tensao_mV)) return NAN;
  float graus = converterLinear(tensao_mV, TENSAO_MIN_SENSOR_MV, TENSAO_MAX_SENSOR_MV, DIRECAO_MIN_GRAUS, DIRECAO_MAX_GRAUS);
  return (graus >= 360.0f) ? 0.0f : graus;
}

// MLX90614 / GY-906
const uint8_t ENDERECO_TCA9548A = 0x70;
const uint8_t CANAL_MLX_PARCELA_1 = 0;
const uint8_t CANAL_MLX_PARCELA_2 = 1;
const bool SENSORES_MLX90614_HABILITADOS = true;

Adafruit_MLX90614 mlxSolo1;
Adafruit_MLX90614 mlxSolo2;

bool tcaDisponivel = false;
bool mlxSolo1Disponivel = false;
bool mlxSolo2Disponivel = false;

bool tcaSelecionar(uint8_t canal) {
  if (canal > 7) return false;
  Wire.beginTransmission(ENDERECO_TCA9548A);
  Wire.write(1 << canal);
  return Wire.endTransmission() == 0;
}

bool detectarTCA9548A() {
  Wire.beginTransmission(ENDERECO_TCA9548A);
  return Wire.endTransmission() == 0;
}

float lerTemperaturaSuperficial1() {
  if (!tcaDisponivel || !mlxSolo1Disponivel || !tcaSelecionar(CANAL_MLX_PARCELA_1)) return NAN;
  float t = mlxSolo1.readObjectTempC();
  return isnan(t) ? NAN : t;
}

float lerTemperaturaSuperficial2() {
  if (!tcaDisponivel || !mlxSolo2Disponivel || !tcaSelecionar(CANAL_MLX_PARCELA_2)) return NAN;
  float t = mlxSolo2.readObjectTempC();
  return isnan(t) ? NAN : t;
}

// FLUXÔMETROS
const int PIN_FLUXO_1 = 2;
const int PIN_FLUXO_2 = 3;
volatile unsigned long pulsosFluxo1 = 0;
volatile unsigned long pulsosFluxo2 = 0;
const float FATOR_FLUXO_1 = 10.633f;
const float FATOR_FLUXO_2 = 13.7f;
float volumeTotal1 = 0.0f;
float volumeTotal2 = 0.0f;

void contarPulsoFluxo1() { pulsosFluxo1++; }
void contarPulsoFluxo2() { pulsosFluxo2++; }

// PLUVIÔMETRO
const int PIN_PLUVIOMETRO = 5;
const float MM_POR_BASCULADA = 0.2f;
const unsigned long DEBOUNCE_PLUVIO_MS = 500UL;

unsigned long basculadasChuvaTotal = 0;
unsigned long basculadasChuvaPublicadas = 0;
unsigned long ultimoPulsoChuvaMs = 0;
int estadoAnteriorPluvio = HIGH;

void atualizarPluviometro() {
  int estadoAtual = digitalRead(PIN_PLUVIOMETRO);

  if (estadoAnteriorPluvio == HIGH && estadoAtual == LOW) {
    unsigned long agora = millis();
    if (agora - ultimoPulsoChuvaMs >= DEBOUNCE_PLUVIO_MS) {
      basculadasChuvaTotal++;
      ultimoPulsoChuvaMs = agora;
      logConsole("PLUVIO: " + String(basculadasChuvaTotal) + " (" + String(basculadasChuvaTotal * MM_POR_BASCULADA, 1) + "mm)");
    }
  }
  estadoAnteriorPluvio = estadoAtual;
}

void esperarComPluviometro(unsigned long tempoMs) {
  unsigned long inicio = millis();
  while (millis() - inicio < tempoMs) {
    atualizarPluviometro();
    if (otaIniciado) ArduinoOTA.poll();
    delay(1);
  }
}

// RELÉS / VÁLVULAS
const int PIN_RELE_1 = 9;
const int PIN_RELE_2 = 10;
const bool RELE_ATIVO_BAIXO = true;

void escreverRele(int pino, bool ligar) {
  digitalWrite(pino, (RELE_ATIVO_BAIXO ? !ligar : ligar) ? HIGH : LOW);
}

void abrirValvula1() {
  if (valvula1Aberta) { logConsole(F("V1 JA ABERTA")); return; }
  escreverRele(PIN_RELE_1, true);
  valvula1Aberta = true;
  logConsole(F("V1 ABERTA"));
}

void fecharValvula1() {
  escreverRele(PIN_RELE_1, false);
  if (valvula1Aberta) logConsole(F("V1 FECHADA"));
  valvula1Aberta = false;
}

void abrirValvula2() {
  if (valvula2Aberta) { logConsole(F("V2 JA ABERTA")); return; }
  escreverRele(PIN_RELE_2, true);
  valvula2Aberta = true;
  logConsole(F("V2 ABERTA"));
}

void fecharValvula2() {
  escreverRele(PIN_RELE_2, false);
  if (valvula2Aberta) logConsole(F("V2 FECHADA"));
  valvula2Aberta = false;
}

// MODOS / AUTOMÁTICO
bool modoAutomatico1 = false;
bool modoAutomatico2 = false;
const bool AUTO_HABILITADO_1 = false;
const bool AUTO_HABILITADO_2 = false;

const float UMIDADE_LIGA_1 = 20.0f;
const float UMIDADE_DESLIGA_1 = 38.0f;
const float UMIDADE_LIGA_2 = 20.0f;
const float UMIDADE_DESLIGA_2 = 38.0f;

// EVENTOS E ALERTAS
const float LIMITE_ALERTA_UMIDADE = 18.0f;
const float LIMITE_RECUPERACAO_UMIDADE = 20.0f;
const bool ALERTAS_UMIDADE_HABILITADOS = false;
bool alertaUmidadeAtivo[4] = {false, false, false, false};

const bool DETECCAO_FALHA_FLUXO_HABILITADA = false;
const float VAZAO_MINIMA_COM_VALVULA_ABERTA = 0.05f;
const unsigned long TEMPO_GRACA_FLUXO_MS = 10000UL;

unsigned long instanteAberturaValvula1 = 0;
unsigned long instanteAberturaValvula2 = 0;
bool falhaFluxo1Ativa = false;
bool falhaFluxo2Ativa = false;

void publicarEvento(int evento, int severidade, int parcela, float valor) {
  char buf[96];
  snprintf(buf, sizeof(buf), "{\"timestamp\":%lu,\"evento\":%d,\"severidade\":%d,\"parcela\":%d,\"valor\":%.3f}",
           (unsigned long)obterTimestamp(), evento, severidade, parcela, valor);

  logConsole("EVT: " + String(buf));
  if (!iot.isConnected()) return;
  bool ok = iot.publish(TOPICO_EVENTOS, buf);
  logConsole(ok ? F("EVT MQTT: OK") : F("EVT MQTT: FALHOU"));
}

void atualizarAlertaSonda(int indice, float umidade) {
  if (!ALERTAS_UMIDADE_HABILITADOS || indice < 0 || indice > 3) return;
  int parcela = (indice < 2) ? 1 : 2;
  if (!alertaUmidadeAtivo[indice] && umidade < LIMITE_ALERTA_UMIDADE) {
    alertaUmidadeAtivo[indice] = true;
    publicarEvento(301 + indice, 1, parcela, umidade);
  } else if (alertaUmidadeAtivo[indice] && umidade >= LIMITE_RECUPERACAO_UMIDADE) {
    alertaUmidadeAtivo[indice] = false;
    publicarEvento(311 + indice, 0, parcela, umidade);
  }
}

void verificarFalhaFluxo(float vazao1, float vazao2) {
  if (!DETECCAO_FALHA_FLUXO_HABILITADA) return;
  unsigned long agora = millis();

  if (valvula1Aberta) {
    if (instanteAberturaValvula1 == 0) instanteAberturaValvula1 = agora;
    if (agora - instanteAberturaValvula1 >= TEMPO_GRACA_FLUXO_MS && vazao1 <= VAZAO_MINIMA_COM_VALVULA_ABERTA && !falhaFluxo1Ativa) {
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
    if (agora - instanteAberturaValvula2 >= TEMPO_GRACA_FLUXO_MS && vazao2 <= VAZAO_MINIMA_COM_VALVULA_ABERTA && !falhaFluxo2Ativa) {
      falhaFluxo2Ativa = true;
      publicarEvento(402, 2, 2, vazao2);
    }
    if (vazao2 > VAZAO_MINIMA_COM_VALVULA_ABERTA) falhaFluxo2Ativa = false;
  } else {
    instanteAberturaValvula2 = 0;
    falhaFluxo2Ativa = false;
  }
}

// CONTROLE AUTOMÁTICO
void controleAutomatico1(float umidade1, float umidade2) {
  if (!modoAutomatico1) return;
  if (!AUTO_HABILITADO_1) {
    if (valvula1Aberta) fecharValvula1();
    modoAutomatico1 = false;
    return;
  }
  if (umidade1 <= UMIDADE_LIGA_1 && umidade2 <= UMIDADE_LIGA_1 && !valvula1Aberta) {
    abrirValvula1();
    publicarEvento(103, 0, 1, (umidade1 + umidade2) / 2.0f);
  } else if (umidade1 >= UMIDADE_DESLIGA_1 && umidade2 >= UMIDADE_DESLIGA_1 && valvula1Aberta) {
    fecharValvula1();
    publicarEvento(104, 0, 1, (umidade1 + umidade2) / 2.0f);
  }
}

void controleAutomatico2(float umidade3, float umidade4) {
  if (!modoAutomatico2) return;
  if (!AUTO_HABILITADO_2) {
    if (valvula2Aberta) fecharValvula2();
    modoAutomatico2 = false;
    return;
  }
  if (umidade3 <= UMIDADE_LIGA_2 && umidade4 <= UMIDADE_LIGA_2 && !valvula2Aberta) {
    abrirValvula2();
    publicarEvento(203, 0, 2, (umidade3 + umidade4) / 2.0f);
  } else if (umidade3 >= UMIDADE_DESLIGA_2 && umidade4 >= UMIDADE_DESLIGA_2 && valvula2Aberta) {
    fecharValvula2();
    publicarEvento(204, 0, 2, (umidade3 + umidade4) / 2.0f);
  }
}

// COMANDOS
void processarComando(String comando) {
  comando.trim();
  comando.toUpperCase();
  logConsole("CMD: " + comando);

  if (comando == F("MODO,1,AUTO")) {
    if (!AUTO_HABILITADO_1) {
      modoAutomatico1 = false;
      fecharValvula1();
      logConsole(F("ERR: AUTO1 BLOQUEADO"));
      return;
    }
    fecharValvula1();
    modoAutomatico1 = true;
    logConsole(F("ACK: MODO1 AUTO"));
  }
  else if (comando == F("MODO,1,MANUAL")) {
    fecharValvula1();
    modoAutomatico1 = false;
    logConsole(F("ACK: MODO1 MANUAL"));
  }
  else if (comando == F("MODO,2,AUTO")) {
    if (!AUTO_HABILITADO_2) {
      modoAutomatico2 = false;
      fecharValvula2();
      logConsole(F("ERR: AUTO2 BLOQUEADO"));
      return;
    }
    fecharValvula2();
    modoAutomatico2 = true;
    logConsole(F("ACK: MODO2 AUTO"));
  }
  else if (comando == F("MODO,2,MANUAL")) {
    fecharValvula2();
    modoAutomatico2 = false;
    logConsole(F("ACK: MODO2 MANUAL"));
  }
  else if (comando == F("VALVULA,1,ON")) {
    if (modoAutomatico1) { logConsole(F("ERR: MANUAL BLOQUEADO")); return; }
    bool era = valvula1Aberta;
    abrirValvula1();
    if (!era && valvula1Aberta) publicarEvento(101, 0, 1, 1.0f);
  }
  else if (comando == F("VALVULA,1,OFF")) {
    if (modoAutomatico1) { logConsole(F("ERR: MANUAL BLOQUEADO")); return; }
    bool era = valvula1Aberta;
    fecharValvula1();
    if (era && !valvula1Aberta) publicarEvento(102, 0, 1, 0.0f);
  }
  else if (comando == F("VALVULA,2,ON")) {
    if (modoAutomatico2) { logConsole(F("ERR: MANUAL BLOQUEADO")); return; }
    bool era = valvula2Aberta;
    abrirValvula2();
    if (!era && valvula2Aberta) publicarEvento(201, 0, 2, 1.0f);
  }
  else if (comando == F("VALVULA,2,OFF")) {
    if (modoAutomatico2) { logConsole(F("ERR: MANUAL BLOQUEADO")); return; }
    bool era = valvula2Aberta;
    fecharValvula2();
    if (era && !valvula2Aberta) publicarEvento(202, 0, 2, 0.0f);
  }
  else if (comando == F("VALVULA,TODAS,OFF")) {
    bool e1 = valvula1Aberta, e2 = valvula2Aberta;
    modoAutomatico1 = false;
    modoAutomatico2 = false;
    fecharValvula1();
    fecharValvula2();
    if (e1) publicarEvento(102, 0, 1, 0.0f);
    if (e2) publicarEvento(202, 0, 2, 0.0f);
    logConsole(F("ACK: TODAS OFF"));
  }
  else if (comando == F("STATUS")) {
    logConsole("--- STATUS ---");
    logConsole("V1:" + String(valvula1Aberta) + " M1:" + String(modoAutomatico1) + " | V2:" + String(valvula2Aberta) + " M2:" + String(modoAutomatico2));
    logConsole("MQTT:" + String(iot.isConnected() ? "OK" : "OFF") + " IP:" + WiFi.localIP().toString());
  }
  else {
    logConsole("ERR CMD: " + comando);
  }
}

void lerComandosSerial() {
  if (Serial.available() > 0) {
    processarComando(Serial.readStringUntil('\n'));
  }
}

void aoReceberComandoMQTT(String payload) {
  logConsole("MQTT CMD: " + payload);
  processarComando(payload);
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(14);

  Wire.begin();
  Wire.setClock(50000);
  SPI.begin();
  dht.begin();

  if (!rtc.begin()) logConsole(F("ERR: RTC"));
  if (rtc.lostPower()) rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));

  if (SENSORES_ADS1220_HABILITADOS) {
    if (ads.init()) {
      adsDisponivel = true;
      ads.setAvddAvssAsVrefAndCalibrate();
      ads.bypassPGA(true);
      ads.setGain(ADS1220_GAIN_1);
      ads.setDataRate(ADS1220_DR_LVL_0);
      ads.setConversionMode(ADS1220_SINGLE_SHOT);
      logConsole(F("ADS1220: OK"));
    } else {
      logConsole(F("ADS1220: FALHOU"));
    }
  }

  if (SENSORES_MLX90614_HABILITADOS) {
    tcaDisponivel = detectarTCA9548A();
    if (tcaDisponivel) {
      if (tcaSelecionar(CANAL_MLX_PARCELA_1)) mlxSolo1Disponivel = mlxSolo1.begin();
      if (tcaSelecionar(CANAL_MLX_PARCELA_2)) mlxSolo2Disponivel = mlxSolo2.begin();
      logConsole("MLX1:" + String(mlxSolo1Disponivel) + " MLX2:" + String(mlxSolo2Disponivel));
    } else {
      logConsole(F("TCA9548A: FALHOU"));
    }
  }

  pinMode(PIN_FLUXO_1, INPUT);
  pinMode(PIN_FLUXO_2, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_FLUXO_1), contarPulsoFluxo1, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_FLUXO_2), contarPulsoFluxo2, RISING);

  pinMode(PIN_PLUVIOMETRO, INPUT_PULLUP);
  estadoAnteriorPluvio = digitalRead(PIN_PLUVIOMETRO);

  pinMode(PIN_RELE_1, OUTPUT);
  pinMode(PIN_RELE_2, OUTPUT);
  fecharValvula1();
  fecharValvula2();

  garantirConfigPadraoEEPROM();
  iot.begin("ArduinoR4-Setup");
  iot.onCommand(TOPICO_COMANDO, aoReceberComandoMQTT);

  if (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    ArduinoOTA.begin(WiFi.localIP(), SECRET_OTA_HOSTNAME, SECRET_OTA_PASSWORD, InternalStorage);
    otaIniciado = true;
    webDebug.begin();
    webDebugIniciado = true;
    logConsole("IP: " + WiFi.localIP().toString() + " (OTA + Web:8080)");
  }

  logConsole(F("Sistema iniciado."));
}

// AQUISIÇÃO / MONITORAMENTO
const unsigned long INTERVALO = 2500UL;
unsigned long tempoAnterior = 0;

void monitoramento() {
  unsigned long tempoAtual = millis();
  if (tempoAtual - tempoAnterior < INTERVALO) return;

  float deltaT = (tempoAtual - tempoAnterior) / 1000.0f;
  tempoAnterior = tempoAtual;

  float umidade1 = calcularUmidade(lerSonda(PIN_SONDA_1), ADC_SECO[0], ADC_UMIDO[0]);
  float umidade2 = calcularUmidade(lerSonda(PIN_SONDA_2), ADC_SECO[1], ADC_UMIDO[1]);
  float umidade3 = calcularUmidade(lerSonda(PIN_SONDA_3), ADC_SECO[2], ADC_UMIDO[2]);
  float umidade4 = calcularUmidade(lerSonda(PIN_SONDA_4), ADC_SECO[3], ADC_UMIDO[3]);

  atualizarAlertaSonda(0, umidade1);
  atualizarAlertaSonda(1, umidade2);
  atualizarAlertaSonda(2, umidade3);
  atualizarAlertaSonda(3, umidade4);

  controleAutomatico1(umidade1, umidade2);
  controleAutomatico2(umidade3, umidade4);

  atualizarPluviometro();
  float temperaturaAr = dht.readTemperature();
  atualizarPluviometro();
  float umidadeAr = dht.readHumidity();
  atualizarPluviometro();

  int temperaturaArValida = isnan(temperaturaAr) ? 0 : 1;
  int umidadeArValida = isnan(umidadeAr) ? 0 : 1;
  if (!temperaturaArValida) temperaturaAr = -9999.0f;
  if (!umidadeArValida) umidadeAr = -9999.0f;

  noInterrupts();
  unsigned long contagem1 = pulsosFluxo1;
  unsigned long contagem2 = pulsosFluxo2;
  pulsosFluxo1 = 0;
  pulsosFluxo2 = 0;
  interrupts();

  atualizarPluviometro();
  unsigned long basculadasChuvaSnapshot = basculadasChuvaTotal;

  float vazao1 = (contagem1 / deltaT) / FATOR_FLUXO_1;
  float vazao2 = (contagem2 / deltaT) / FATOR_FLUXO_2;

  volumeTotal1 += vazao1 * (deltaT / 60.0f);
  volumeTotal2 += vazao2 * (deltaT / 60.0f);

  verificarFalhaFluxo(vazao1, vazao2);

  unsigned long basculadasIntervalo = basculadasChuvaSnapshot - basculadasChuvaPublicadas;
  basculadasChuvaPublicadas = basculadasChuvaSnapshot;

  float chuvaIntervalo = basculadasIntervalo * MM_POR_BASCULADA;
  float chuvaAcumulada = basculadasChuvaSnapshot * MM_POR_BASCULADA;

  // Monta JSON usando buffer fixo (economiza Flash e evita fragmentação de RAM)
  char payload[640];
  int pos = snprintf(payload, sizeof(payload),
    "{\"timestamp\":%lu,\"umidadeSolo1\":%.2f,\"umidadeSolo2\":%.2f,\"umidadeSolo3\":%.2f,\"umidadeSolo4\":%.2f,"
    "\"temperaturaAr\":%.2f,\"temperaturaArValida\":%d,\"umidadeAr\":%.2f,\"umidadeArValida\":%d,"
    "\"vazao1\":%.3f,\"vazao2\":%.3f,\"volumeTotal1\":%.3f,\"volumeTotal2\":%.3f,"
    "\"basculadasChuva\":%lu,\"basculadasChuvaIntervalo\":%lu,\"chuvaIntervalo\":%.1f,\"chuvaAcumulada\":%.1f,"
    "\"valvula1\":%d,\"valvula2\":%d,\"modo1\":%d,\"modo2\":%d,\"autoHabilitado1\":%d,\"autoHabilitado2\":%d",
    (unsigned long)obterTimestamp(), umidade1, umidade2, umidade3, umidade4,
    temperaturaAr, temperaturaArValida, umidadeAr, umidadeArValida,
    vazao1, vazao2, volumeTotal1, volumeTotal2,
    basculadasChuvaSnapshot, basculadasIntervalo, chuvaIntervalo, chuvaAcumulada,
    valvula1Aberta ? 1 : 0, valvula2Aberta ? 1 : 0,
    modoAutomatico1 ? 1 : 0, modoAutomatico2 ? 1 : 0,
    AUTO_HABILITADO_1 ? 1 : 0, AUTO_HABILITADO_2 ? 1 : 0);

  if (SENSORES_ADS1220_HABILITADOS && adsDisponivel) {
    float irr = lerIrradiancia();
    float vel = lerVelocidadeVento();
    float dir = lerDirecaoVento();
    if (!isnan(vel) && pos < (int)sizeof(payload)) pos += snprintf(payload + pos, sizeof(payload) - pos, ",\"velocidadeVento\":%.3f", vel);
    if (!isnan(irr) && pos < (int)sizeof(payload)) pos += snprintf(payload + pos, sizeof(payload) - pos, ",\"irradiancia\":%.2f", irr);
    if (!isnan(dir) && pos < (int)sizeof(payload)) pos += snprintf(payload + pos, sizeof(payload) - pos, ",\"direcaoVento\":%.2f", dir);
  }

  if (SENSORES_MLX90614_HABILITADOS && tcaDisponivel) {
    float ts1 = lerTemperaturaSuperficial1();
    float ts2 = lerTemperaturaSuperficial2();
    if (!isnan(ts1) && pos < (int)sizeof(payload)) pos += snprintf(payload + pos, sizeof(payload) - pos, ",\"tempSolo1\":%.2f", ts1);
    if (!isnan(ts2) && pos < (int)sizeof(payload)) pos += snprintf(payload + pos, sizeof(payload) - pos, ",\"tempSolo2\":%.2f", ts2);
  }

  if (pos < (int)sizeof(payload) - 1) {
    payload[pos++] = '}';
    payload[pos] = '\0';
  }

  if (iot.isConnected()) {
    bool ok = iot.publish(payload);
    logConsole(String(iot.getMqttTopic()) + " (" + String(pos) + "B): " + (ok ? "OK" : "FALHOU"));
    logConsole(payload);
  } else {
    logConsole(F("MQTT OFF:"));
    logConsole(payload);
  }
}

void loop() {
  iot.loop();

  if (!otaIniciado && WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    ArduinoOTA.begin(WiFi.localIP(), SECRET_OTA_HOSTNAME, SECRET_OTA_PASSWORD, InternalStorage);
    otaIniciado = true;
    webDebug.begin();
    webDebugIniciado = true;
    logConsole("IP: " + WiFi.localIP().toString() + " (OTA + Web:8080)");
  }

  if (otaIniciado) ArduinoOTA.poll();
  atenderWebDebug();
  atualizarPluviometro();
  lerComandosSerial();
  atualizarPluviometro();
  monitoramento();
  atualizarPluviometro();
}
