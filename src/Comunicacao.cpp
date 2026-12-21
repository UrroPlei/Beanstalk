#include "Comunicacao.h"
#include "../config/Configuracao.h"
#include "Irrigacao.h"
#include "Monitoramento.h"

#include <PubSubClient.h>
#include <ArduinoOTA.h>
#include <string.h>

// Suporte a MQTT com TLS (WiFiSSLClient, porta 8883) ou LAN autenticada (WiFiClient, porta 1883)
#if defined(SECRET_MQTT_USE_TLS) && (SECRET_MQTT_USE_TLS == 1)
  #include <WiFiSSLClient.h>
  static WiFiSSLClient netClient;
#else
  static WiFiClient netClient;
#endif

static PubSubClient mqtt(netClient);
static unsigned long ultimaTentativaReconexao = 0;
static uint8_t falhasMqttSeguidas = 0;
static bool otaIniciado = false;
static bool servicosRedeIniciados = false;

// ---------------- SEGURANCA OTA ----------------
static bool validarSenhaOtaForte(const char* senha) {
  if (senha == nullptr) return false;
  if (strlen(senha) < TAMANHO_MIN_SENHA_OTA) return false;
  if (strcmp(senha, "admin") == 0 || strcmp(senha, "password") == 0 ||
      strcmp(senha, "12345678") == 0 ||
      strcmp(senha, "TROQUE_POR_SENHA_OTA_FORTE_12+") == 0) {
    return false;
  }
  return true;
}

// ---------------- CALLBACK MQTT ----------------
static void callbackMQTT(char* topic, byte* payload, unsigned int length) {
  (void)topic;
  String msg;
  msg.reserve(length + 1);
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }
  processarComando(msg);
}

// ---------------- WATCHDOG DE SEGURANCA ----------------
static void reiniciarArduinoPorFalhaMQTT() {
  logConsole("5 falhas MQTT/WiFi seguidas! Fechando valvulas e reiniciando...");
  fecharValvula1();
  fecharValvula2();
  Serial.flush();
  delay(500);
  NVIC_SystemReset();
}

// ---------------- INICIALIZACAO ----------------
void inicializarComunicacao() {
  WiFi.config(IP_FIXO_PLACA);
  WiFi.begin(SECRET_WIFI_SSID, SECRET_WIFI_PASS);

  mqtt.setServer(SECRET_MQTT_SERVER, SECRET_MQTT_PORT);
  mqtt.setCallback(callbackMQTT);
  mqtt.setBufferSize(MQTT_BUFFER_SIZE);
}

// ---------------- GERENCIAMENTO DE CONEXOES ----------------
void gerenciarConexoes() {
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - ultimaTentativaReconexao > INTERVALO_RECONEXAO_MS) {
      ultimaTentativaReconexao = millis();
      falhasMqttSeguidas++;
      char msg[44];
      snprintf(msg, sizeof(msg), "WiFi OFF (%u/%u)", falhasMqttSeguidas, MAX_FALHAS_MQTT_RESET);
      logConsole(msg);

      if (falhasMqttSeguidas >= MAX_FALHAS_MQTT_RESET) {
        reiniciarArduinoPorFalhaMQTT();
      }

      WiFi.config(IP_FIXO_PLACA);
      WiFi.begin(SECRET_WIFI_SSID, SECRET_WIFI_PASS);
    }
    return;
  }

  if (!servicosRedeIniciados && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    servicosRedeIniciados = true;
    if (validarSenhaOtaForte(SECRET_OTA_PASSWORD)) {
      ArduinoOTA.begin(WiFi.localIP(), SECRET_OTA_HOSTNAME, SECRET_OTA_PASSWORD, InternalStorage);
      otaIniciado = true;
      logConsole("OTA OK: " + WiFi.localIP().toString());
    } else {
      logConsole("ERRO SEGURANCA: Senha OTA fraca/padrao em secrets.h! OTA bloqueado.");
    }
    inicializarConsoleWeb();
  }

  if (!mqtt.connected() && millis() - ultimaTentativaReconexao > INTERVALO_RECONEXAO_MS) {
    ultimaTentativaReconexao = millis();
    if (mqtt.connect(MQTT_CLIENT_ID, SECRET_MQTT_USER, SECRET_MQTT_PASS)) {
      falhasMqttSeguidas = 0;
      mqtt.subscribe(TOPICO_COMANDO);
#if defined(SECRET_MQTT_USE_TLS) && (SECRET_MQTT_USE_TLS == 1)
      logConsole("MQTT (TLS) Conectado!");
#else
      logConsole("MQTT Autenticado Conectado!");
#endif
    } else {
      falhasMqttSeguidas++;
      char msg[44];
      snprintf(msg, sizeof(msg), "MQTT OFF (%u/%u)", falhasMqttSeguidas, MAX_FALHAS_MQTT_RESET);
      logConsole(msg);

      if (falhasMqttSeguidas >= MAX_FALHAS_MQTT_RESET) {
        reiniciarArduinoPorFalhaMQTT();
      }
    }
  }
}

void loopComunicacao() {
  if (mqtt.connected()) {
    mqtt.loop();
  }
  pollarOTA();
}

void pollarOTA() {
  if (otaIniciado) {
    ArduinoOTA.poll();
  }
}

bool isMqttConectado() {
  return mqtt.connected();
}

bool isOtaIniciado() {
  return otaIniciado;
}

String obterIpLocal() {
  return WiFi.localIP().toString();
}

// ---------------- PUBLICACAO DE EVENTOS E TELEMETRIA ----------------
void publicarEvento(int evento, int severidade, int parcela, float valor) {
  char valStr[16];
  dtostrf(valor, 1, 3, valStr);

  char payload[128];
  snprintf(payload, sizeof(payload),
           "{\"timestamp\":%lu,\"evento\":%d,\"severidade\":%d,\"parcela\":%d,\"valor\":%s}",
           (unsigned long)obterTimestamp(), evento, severidade, parcela, valStr);

  logConsole(payload);
  if (mqtt.connected()) {
    mqtt.publish(TOPICO_EVENTOS, payload);
  }
}

bool publicarTelemetria(const DadosSensores& d) {
  char sU1[12], sU2[12], sU3[12], sU4[12], sTAr[12], sUAr[12];
  char sVz1[12], sVz2[12], sVl1[12], sVl2[12], sChI[12], sChA[12];

  dtostrf(d.umidadeSolo[0], 1, 2, sU1);
  dtostrf(d.umidadeSolo[1], 1, 2, sU2);
  dtostrf(d.umidadeSolo[2], 1, 2, sU3);
  dtostrf(d.umidadeSolo[3], 1, 2, sU4);
  dtostrf(d.temperaturaAr, 1, 2, sTAr);
  dtostrf(d.umidadeAr, 1, 2, sUAr);
  dtostrf(d.vazao1, 1, 3, sVz1);
  dtostrf(d.vazao2, 1, 3, sVz2);
  dtostrf(d.volumeTotal1, 1, 3, sVl1);
  dtostrf(d.volumeTotal2, 1, 3, sVl2);
  dtostrf(d.chuvaIntervalo, 1, 1, sChI);
  dtostrf(d.chuvaAcumulada, 1, 1, sChA);

  char payload[680];
  int len = snprintf(payload, sizeof(payload),
    "{\"timestamp\":%lu,\"umidadeSolo1\":%s,\"umidadeSolo2\":%s,\"umidadeSolo3\":%s,\"umidadeSolo4\":%s,"
    "\"temperaturaAr\":%s,\"temperaturaArValida\":%d,\"umidadeAr\":%s,\"umidadeArValida\":%d,"
    "\"vazao1\":%s,\"vazao2\":%s,\"volumeTotal1\":%s,\"volumeTotal2\":%s,"
    "\"basculadasChuva\":%lu,\"basculadasChuvaIntervalo\":%lu,\"chuvaIntervalo\":%s,\"chuvaAcumulada\":%s,"
    "\"valvula1\":%d,\"valvula2\":%d,\"modo1\":%d,\"modo2\":%d,\"autoHabilitado1\":%d,\"autoHabilitado2\":%d",
    (unsigned long)d.timestamp, sU1, sU2, sU3, sU4,
    sTAr, d.temperaturaArValida, sUAr, d.umidadeArValida,
    sVz1, sVz2, sVl1, sVl2,
    d.basculadasChuvaTotal, d.basculadasChuvaIntervalo, sChI, sChA,
    isValvula1Aberta() ? 1 : 0, isValvula2Aberta() ? 1 : 0,
    isModoAutomatico1() ? 1 : 0, isModoAutomatico2() ? 1 : 0,
    AUTO_HABILITADO_1 ? 1 : 0, AUTO_HABILITADO_2 ? 1 : 0);

  char opt[16];
  if (!isnan(d.velocidadeVento) && len < (int)sizeof(payload)) {
    dtostrf(d.velocidadeVento, 1, 3, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"velocidadeVento\":%s", opt);
  }
  if (!isnan(d.irradiancia) && len < (int)sizeof(payload)) {
    dtostrf(d.irradiancia, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"irradiancia\":%s", opt);
  }
  if (!isnan(d.direcaoVento) && len < (int)sizeof(payload)) {
    dtostrf(d.direcaoVento, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"direcaoVento\":%s", opt);
  }
  if (!isnan(d.tempSolo1) && len < (int)sizeof(payload)) {
    dtostrf(d.tempSolo1, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"tempSolo1\":%s", opt);
  }
  if (!isnan(d.tempSolo2) && len < (int)sizeof(payload)) {
    dtostrf(d.tempSolo2, 1, 2, opt);
    len += snprintf(payload + len, sizeof(payload) - len, ",\"tempSolo2\":%s", opt);
  }

  if (len < (int)sizeof(payload) - 1) {
    payload[len++] = '}';
    payload[len] = '\0';
  }

  if (mqtt.connected()) {
    bool ok = mqtt.publish(TOPICO_TELEMETRIA, payload);
    logConsole(ok ? "MQTT OK" : "MQTT FALHA");
    return ok;
  }

  logConsole("MQTT OFF");
  return false;
}
