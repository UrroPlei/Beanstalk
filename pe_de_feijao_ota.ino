/*
  PROJETO PÉ DE FEIJÃO - Arduino UNO R4 WiFi
  Otimizado para OTA (< 120 KB) + IP Fixo 192.168.1.15 + Auto-Reset MQTT
*/

#include <Wire.h>
#include <SPI.h>
#include <RTClib.h>
#include <DHT.h>
#include <PubSubClient.h>
#include <ADS1220_WE.h>
#include <Adafruit_MLX90614.h>
#include <WiFiS3.h>
#include <ArduinoOTA.h>
#include "secrets.h"

// ---------------- CONFIGURAÇÃO REDE & MQTT ----------------
const char* WIFI_SSID   = SECRET_WIFI_SSID;
const char* WIFI_PASS   = SECRET_WIFI_PASS;
const char* MQTT_SERVER = SECRET_MQTT_SERVER;
const uint16_t MQTT_PORT = SECRET_MQTT_PORT;
const char* MQTT_USER   = SECRET_MQTT_USER;
const char* MQTT_PASS   = SECRET_MQTT_PASS;

const char* TOPICO_TELEMETRIA = "esp32/sensores";
const char* TOPICO_COMANDO    = "pedefeijao/comando";
const char* TOPICO_EVENTOS    = "pedefeijao/eventos";

const IPAddress IP_FIXO_PLACA(192, 168, 1, 15);

WiFiClient wifiClient;
PubSubClient mqtt(wifiClient);
unsigned long ultimaTentativaReconexao = 0;
uint8_t falhasMqttSeguidas = 0;
const uint8_t MAX_FALHAS_MQTT_RESET = 5;
bool otaIniciado = false;

// ---------------- CONSOLE WEB (PORTA 8080) ----------------
WiFiServer webDebug(8080);
bool webDebugIniciado = false;
String bufferLogsWeb = "";

void logConsole(const String& msg) {
  Serial.println(msg);
  bufferLogsWeb += msg + "\n";
  if (bufferLogsWeb.length() > 1200) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - 1200);
  }
}

void logConsole(const char* msg) {
  Serial.println(msg);
  bufferLogsWeb += msg;
  bufferLogsWeb += "\n";
  if (bufferLogsWeb.length() > 1200) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - 1200);
  }
}

// Protótipos
void atualizarPluviometro();
void esperarComPluviometro(unsigned long tempoMs);
void processarComando(String comando);
void fecharValvula1();
void fecharValvula2();

void atenderWebDebug() {
  // SEGURANCA: autenticar acesso ao console web (porta 8080) usando SECRET_WEB_USER / SECRET_WEB_PASS.
  if (!webDebugIniciado) return;

  WiFiClient client = webDebug.available();
  if (client) {
    String req = client.readStringUntil('\r');
    client.flush();

    if (req.indexOf("GET /status") >= 0) {
      processarComando("STATUS");
    } else if (req.indexOf("GET /limpar") >= 0) {
      bufferLogsWeb = "--- Limpo ---\n";
    }

    client.println(F("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nRefresh: 3; url=/\r\nConnection: close\r\n"));
    client.println(F("<!DOCTYPE html><html><body style='background:#121212;color:#0f6;font-family:monospace'>"));
    client.println(F("<h3>Console - Pe de Feijao</h3><p><a style='color:#fff' href='/status'>[STATUS]</a> <a style='color:#fff' href='/limpar'>[LIMPAR]</a></p><pre>"));
    client.print(bufferLogsWeb);
    client.println(F("</pre></body></html>"));

    delay(1);
    client.stop();
  }
}

// ---------------- RTC ----------------
RTC_DS3231 rtc;
const uint32_t AJUSTE_TIMESTAMP_UTC = 3UL * 60UL * 60UL;

uint32_t obterTimestamp() {
  return rtc.now().unixtime() + AJUSTE_TIMESTAMP_UTC;
}

// ---------------- SONDAS UMIDADE SOLO ----------------
const int PIN_SONDA[4] = {A0, A1, A2, A3};
const int ADC_SECO[4]  = {15471, 15487, 15469, 15483};
const int ADC_UMIDO[4] = {4095, 4081, 4148, 2200};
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

// ---------------- DHT22 ----------------
#define PIN_DHT 4
DHT dht(PIN_DHT, DHT22);

// ---------------- ADS1220 ----------------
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

// ---------------- MLX90614 / GY-906 ----------------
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

float lerTemperaturaSuperficial(uint8_t canal, bool disponivel, Adafruit_MLX90614& sensor) {
  if (!tcaDisponivel || !disponivel || !tcaSelecionar(canal)) return NAN;
  return sensor.readObjectTempC();
}

// ---------------- FLUXÔMETROS ----------------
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

// ---------------- PLUVIÔMETRO ----------------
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
      char msg[56];
      snprintf(msg, sizeof(msg), "PLUVIO: %lu basc (%.1f mm)", basculadasChuvaTotal, basculadasChuvaTotal * MM_POR_BASCULADA);
      logConsole(msg);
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

// ---------------- RELÉS / VÁLVULAS ----------------
const int PIN_RELE_1 = 9;
const int PIN_RELE_2 = 10;
const bool RELE_ATIVO_BAIXO = true;
bool valvula1Aberta = false;
bool valvula2Aberta = false;

void escreverRele(int pino, bool ligar) {
  digitalWrite(pino, (RELE_ATIVO_BAIXO ? !ligar : ligar) ? HIGH : LOW);
}

void abrirValvula1() {
  if (valvula1Aberta) { logConsole("V1 JA ABERTA"); return; }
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
  if (valvula2Aberta) { logConsole("V2 JA ABERTA"); return; }
  escreverRele(PIN_RELE_2, true);
  valvula2Aberta = true;
  logConsole("V2 ABERTA");
}

void fecharValvula2() {
  escreverRele(PIN_RELE_2, false);
  if (valvula2Aberta) logConsole("V2 FECHADA");
  valvula2Aberta = false;
}

// ---------------- MODOS / AUTOMÁTICO ----------------
bool modoAutomatico1 = false;
bool modoAutomatico2 = false;
const bool AUTO_HABILITADO_1 = false;
const bool AUTO_HABILITADO_2 = false;

const float UMIDADE_LIGA_1 = 20.0f;
const float UMIDADE_DESLIGA_1 = 38.0f;
const float UMIDADE_LIGA_2 = 20.0f;
const float UMIDADE_DESLIGA_2 = 38.0f;

// ---------------- EVENTOS E ALERTAS ----------------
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
  char valStr[16];
  dtostrf(valor, 1, 3, valStr);

  char payload[120];
  snprintf(payload, sizeof(payload),
    "{\"timestamp\":%lu,\"evento\":%d,\"severidade\":%d,\"parcela\":%d,\"valor\":%s}",
    (unsigned long)obterTimestamp(), evento, severidade, parcela, valStr);

  logConsole(payload);
  if (mqtt.connected()) {
    mqtt.publish(TOPICO_EVENTOS, payload);
  }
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

// ---------------- COMANDOS ----------------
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
    if (modoAutomatico1) { logConsole("ERRO,V1,AUTO_ATIVO"); return; }
    bool estava = valvula1Aberta;
    abrirValvula1();
    if (!estava && valvula1Aberta) publicarEvento(101, 0, 1, 1.0f);
    logConsole("ACK,VALVULA,1,ON");
  } else if (comando == "VALVULA,1,OFF") {
    if (modoAutomatico1) { logConsole("ERRO,V1,AUTO_ATIVO"); return; }
    bool estava = valvula1Aberta;
    fecharValvula1();
    if (estava && !valvula1Aberta) publicarEvento(102, 0, 1, 0.0f);
    logConsole("ACK,VALVULA,1,OFF");
  } else if (comando == "VALVULA,2,ON") {
    if (modoAutomatico2) { logConsole("ERRO,V2,AUTO_ATIVO"); return; }
    bool estava = valvula2Aberta;
    abrirValvula2();
    if (!estava && valvula2Aberta) publicarEvento(201, 0, 2, 1.0f);
    logConsole("ACK,VALVULA,2,ON");
  } else if (comando == "VALVULA,2,OFF") {
    if (modoAutomatico2) { logConsole("ERRO,V2,AUTO_ATIVO"); return; }
    bool estava = valvula2Aberta;
    fecharValvula2();
    if (estava && !valvula2Aberta) publicarEvento(202, 0, 2, 0.0f);
    logConsole("ACK,VALVULA,2,OFF");
  } else if (comando == "VALVULA,TODAS,OFF") {
    bool v1 = valvula1Aberta, v2 = valvula2Aberta;
    modoAutomatico1 = false;
    modoAutomatico2 = false;
    fecharValvula1();
    fecharValvula2();
    if (v1) publicarEvento(102, 0, 1, 0.0f);
    if (v2) publicarEvento(202, 0, 2, 0.0f);
    logConsole("ACK,VALVULA,TODAS,OFF");
  } else if (comando == "STATUS") {
    char st[96];
    snprintf(st, sizeof(st), "STATUS | V1:%d(M:%d) V2:%d(M:%d) | MQTT:%d | IP:%s",
             valvula1Aberta, modoAutomatico1, valvula2Aberta, modoAutomatico2,
             mqtt.connected(), WiFi.localIP().toString().c_str());
    logConsole(st);
  } else {
    logConsole("ERRO,CMD_INVALIDO");
  }
}

void lerComandosSerial() {
  if (Serial.available() > 0) {
    processarComando(Serial.readStringUntil('\n'));
  }
}

void callbackMQTT(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }
  processarComando(msg);
}

void reiniciarArduinoPorFalhaMQTT() {
  logConsole("5 falhas MQTT seguidas! Reiniciando Arduino...");
  fecharValvula1();
  fecharValvula2();
  Serial.flush();
  delay(500);
  NVIC_SystemReset();
}

void gerenciarConexoes() {
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - ultimaTentativaReconexao > 5000UL) {
      ultimaTentativaReconexao = millis();
      falhasMqttSeguidas++;
      char msg[40];
      snprintf(msg, sizeof(msg), "WiFi OFF (%u/%u)", falhasMqttSeguidas, MAX_FALHAS_MQTT_RESET);
      logConsole(msg);

      if (falhasMqttSeguidas >= MAX_FALHAS_MQTT_RESET) {
        reiniciarArduinoPorFalhaMQTT();
      }

      WiFi.config(IP_FIXO_PLACA);
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
    return;
  }

  if (!otaIniciado && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    ArduinoOTA.begin(WiFi.localIP(), SECRET_OTA_HOSTNAME, SECRET_OTA_PASSWORD, InternalStorage);
    otaIniciado = true;
    webDebug.begin();
    webDebugIniciado = true;
    logConsole("OTA/Web OK: " + WiFi.localIP().toString());
  }

  if (!mqtt.connected() && millis() - ultimaTentativaReconexao > 5000UL) {
    ultimaTentativaReconexao = millis();
    if (mqtt.connect("ArduinoR4-PeDeFeijao", MQTT_USER, MQTT_PASS)) {
      falhasMqttSeguidas = 0;
      mqtt.subscribe(TOPICO_COMANDO);
      logConsole("MQTT Conectado!");
    } else {
      falhasMqttSeguidas++;
      char msg[40];
      snprintf(msg, sizeof(msg), "MQTT OFF (%u/%u)", falhasMqttSeguidas, MAX_FALHAS_MQTT_RESET);
      logConsole(msg);

      if (falhasMqttSeguidas >= MAX_FALHAS_MQTT_RESET) {
        reiniciarArduinoPorFalhaMQTT();
      }
    }
  }
}

// ---------------- SETUP ----------------
void setup() {
  Serial.begin(115200);
  analogReadResolution(14);
  Wire.begin();
  Wire.setClock(50000);
  SPI.begin();
  dht.begin();

  if (!rtc.begin()) {
    logConsole("ERRO: RTC nao encontrado");
  } else if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  if (SENSORES_ADS1220_HABILITADOS && ads.init()) {
    adsDisponivel = true;
    ads.setAvddAvssAsVrefAndCalibrate();
    ads.bypassPGA(true);
    ads.setGain(ADS1220_GAIN_1);
    ads.setDataRate(ADS1220_DR_LVL_0);
    ads.setConversionMode(ADS1220_SINGLE_SHOT);
    logConsole("ADS1220 OK");
  }

  if (SENSORES_MLX90614_HABILITADOS) {
    tcaDisponivel = detectarTCA9548A();
    if (tcaDisponivel) {
      if (tcaSelecionar(CANAL_MLX_PARCELA_1)) mlxSolo1Disponivel = mlxSolo1.begin();
      if (tcaSelecionar(CANAL_MLX_PARCELA_2)) mlxSolo2Disponivel = mlxSolo2.begin();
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

  // Wi-Fi com IP Fixo 192.168.1.15
  WiFi.config(IP_FIXO_PLACA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  mqtt.setServer(MQTT_SERVER, MQTT_PORT);
  mqtt.setCallback(callbackMQTT);
  mqtt.setBufferSize(768);

  logConsole("Sistema Iniciado.");
}

// ---------------- MONITORAMENTO ----------------
const unsigned long INTERVALO = 2500UL;
unsigned long tempoAnterior = 0;

void monitoramento() {
  unsigned long tempoAtual = millis();
  if (tempoAtual - tempoAnterior < INTERVALO) return;

  float deltaT = (tempoAtual - tempoAnterior) / 1000.0f;
  tempoAnterior = tempoAtual;

  float u[4];
  for (int i = 0; i < 4; i++) {
    u[i] = calcularUmidade(lerSonda(PIN_SONDA[i]), ADC_SECO[i], ADC_UMIDO[i]);
    atualizarAlertaSonda(i, u[i]);
  }

  controleAutomatico1(u[0], u[1]);
  controleAutomatico2(u[2], u[3]);

  atualizarPluviometro();
  float temperaturaAr = dht.readTemperature();
  atualizarPluviometro();
  float umidadeAr = dht.readHumidity();
  atualizarPluviometro();

  int temperaturaArValida = !isnan(temperaturaAr);
  int umidadeArValida = !isnan(umidadeAr);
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

  float velocidadeVento = NAN, irradiancia = NAN, direcaoVento = NAN;
  float tempSolo1 = NAN, tempSolo2 = NAN;

  if (SENSORES_ADS1220_HABILITADOS && adsDisponivel) {
    irradiancia = lerIrradiancia();
    velocidadeVento = lerVelocidadeVento();
    direcaoVento = lerDirecaoVento();
  }
  if (SENSORES_MLX90614_HABILITADOS && tcaDisponivel) {
    tempSolo1 = lerTemperaturaSuperficial(CANAL_MLX_PARCELA_1, mlxSolo1Disponivel, mlxSolo1);
    tempSolo2 = lerTemperaturaSuperficial(CANAL_MLX_PARCELA_2, mlxSolo2Disponivel, mlxSolo2);
  }

  char sU1[12], sU2[12], sU3[12], sU4[12], sTAr[12], sUAr[12];
  char sVz1[12], sVz2[12], sVl1[12], sVl2[12], sChI[12], sChA[12];

  dtostrf(u[0], 1, 2, sU1); dtostrf(u[1], 1, 2, sU2);
  dtostrf(u[2], 1, 2, sU3); dtostrf(u[3], 1, 2, sU4);
  dtostrf(temperaturaAr, 1, 2, sTAr); dtostrf(umidadeAr, 1, 2, sUAr);
  dtostrf(vazao1, 1, 3, sVz1); dtostrf(vazao2, 1, 3, sVz2);
  dtostrf(volumeTotal1, 1, 3, sVl1); dtostrf(volumeTotal2, 1, 3, sVl2);
  dtostrf(chuvaIntervalo, 1, 1, sChI); dtostrf(chuvaAcumulada, 1, 1, sChA);

  char payload[680];
  int len = snprintf(payload, sizeof(payload),
    "{\"timestamp\":%lu,\"umidadeSolo1\":%s,\"umidadeSolo2\":%s,\"umidadeSolo3\":%s,\"umidadeSolo4\":%s,"
    "\"temperaturaAr\":%s,\"temperaturaArValida\":%d,\"umidadeAr\":%s,\"umidadeArValida\":%d,"
    "\"vazao1\":%s,\"vazao2\":%s,\"volumeTotal1\":%s,\"volumeTotal2\":%s,"
    "\"basculadasChuva\":%lu,\"basculadasChuvaIntervalo\":%lu,\"chuvaIntervalo\":%s,\"chuvaAcumulada\":%s,"
    "\"valvula1\":%d,\"valvula2\":%d,\"modo1\":%d,\"modo2\":%d,\"autoHabilitado1\":%d,\"autoHabilitado2\":%d",
    (unsigned long)obterTimestamp(), sU1, sU2, sU3, sU4,
    sTAr, temperaturaArValida, sUAr, umidadeArValida,
    sVz1, sVz2, sVl1, sVl2,
    basculadasChuvaSnapshot, basculadasIntervalo, sChI, sChA,
    valvula1Aberta ? 1 : 0, valvula2Aberta ? 1 : 0,
    modoAutomatico1 ? 1 : 0, modoAutomatico2 ? 1 : 0,
    AUTO_HABILITADO_1 ? 1 : 0, AUTO_HABILITADO_2 ? 1 : 0);

  char opt[16];
  if (!isnan(velocidadeVento) && len < (int)sizeof(payload)) {
    dtostrf(velocidadeVento, 1, 3, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"velocidadeVento\":%s", opt);
  }
  if (!isnan(irradiancia) && len < (int)sizeof(payload)) {
    dtostrf(irradiancia, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"irradiancia\":%s", opt);
  }
  if (!isnan(direcaoVento) && len < (int)sizeof(payload)) {
    dtostrf(direcaoVento, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"direcaoVento\":%s", opt);
  }
  if (!isnan(tempSolo1) && len < (int)sizeof(payload)) {
    dtostrf(tempSolo1, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"tempSolo1\":%s", opt);
  }
  if (!isnan(tempSolo2) && len < (int)sizeof(payload)) {
    dtostrf(tempSolo2, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"tempSolo2\":%s", opt);
  }

  if (len < (int)sizeof(payload) - 1) {
    payload[len++] = '}';
    payload[len] = '\0';
  }

  if (mqtt.connected()) {
    bool ok = mqtt.publish(TOPICO_TELEMETRIA, payload);
    logConsole(ok ? "MQTT OK" : "MQTT FALHA");
  } else {
    logConsole("MQTT OFF");
  }
}

// ---------------- LOOP ----------------
void loop() {
  gerenciarConexoes();
  if (mqtt.connected()) mqtt.loop();
  if (otaIniciado) ArduinoOTA.poll();

  atenderWebDebug();
  atualizarPluviometro();
  lerComandosSerial();
  atualizarPluviometro();
  monitoramento();
  atualizarPluviometro();
}
