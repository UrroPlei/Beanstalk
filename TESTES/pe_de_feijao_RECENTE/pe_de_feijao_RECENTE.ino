/*
  =============================================================================
  PROJETO PÉ DE FEIJÃO - Arduino UNO R4 WiFi (WiFiS3)
  Transporte remoto: WSS (wss://mqtt.pedefeijao.org:443 -> mosquitto:9001)
  Recursos:
    - OTA não bloqueante via ArduinoOTA (InternalStorage)
    - Pluviômetro D5 com debounce e polling durante esperas/rede
    - RTC DS3231, DHT22, 4 sondas de umidade, ADS1220, TCA9548A + 2x MLX90614
    - 2 fluxômetros (D2, D3), 2 relés/válvulas (D9, D10)
    - Console web local em http://<IP>:8080
  =============================================================================
*/

#include <Wire.h>
#include <SPI.h>
#include <RTClib.h>
#include <DHT.h>
#include <ADS1220_WE.h>
#include <Adafruit_MLX90614.h>
#include <WiFiS3.h>
#include <WiFiSSLClient.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>

// ============================================================================
// 1. CONFIGURAÇÕES DE REDE, WSS/MQTT E OTA
// ============================================================================
const char* WIFI_SSID = "UEE_RECIFE";
const char* WIFI_PASS = "eco12345";

// Em outra rede, mantenha DHCP (false). Na LAN da UEE, se quiser fixar IP, ative true.
const bool USAR_IP_FIXO = false;
const IPAddress IP_FIXO_PLACA(192, 168, 1, 15);
const IPAddress DNS_FIXO(1, 1, 1, 1);
const IPAddress GATEWAY_FIXO(192, 168, 1, 1);
const IPAddress SUBNET_FIXA(255, 255, 255, 0);

// Endpoint publicado no Cloudflare Tunnel (rota: mqtt.pedefeijao.org -> mosquitto:9001)
const char* WSS_HOST = "mqtt.pedefeijao.org";
const uint16_t WSS_PORT = 443;
const char* WSS_PATH = "/";

// Identidade MQTT
const char* MQTT_CLIENT_ID      = "ArduinoR4-PeDeFeijao";
const char* TOPICO_TELEMETRIA   = "esp32/sensores";
const char* TOPICO_COMANDO      = "pedefeijao/comando";
const char* TOPICO_EVENTOS      = "pedefeijao/eventos";
const uint16_t MQTT_KEEPALIVE_S = 30;

// Credenciais OTA
const char* OTA_HOSTNAME = "pe-de-feijao";
const char* OTA_PASSWORD = "admin";

// Segurança contra bootloop: mantenha false durante testes em campo/OTA
const bool PERMITIR_AUTO_RESET_MQTT = false;
const uint8_t MAX_FALHAS_MQTT_RESET = 20;

// ============================================================================
// 2. ESTADO GLOBAL DE CONEXÃO E LOGS
// ============================================================================
WiFiSSLClient wssClient;
WiFiServer webDebug(8080);

bool otaIniciado = false;
bool webDebugIniciado = false;
bool wsConectado = false;
bool mqttConectado = false;

unsigned long ultimaTentativaWifi = 0;
unsigned long ultimaTentativaMqtt = 0;
unsigned long ultimoPingMqtt = 0;
unsigned long ultimoRxMqtt = 0;
uint8_t falhasMqttSeguidas = 0;

String bufferLogsWeb = "";

void logConsole(const String& msg) {
  Serial.println(msg);
  bufferLogsWeb += msg + "\n";
  if (bufferLogsWeb.length() > 1400) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - 1400);
  }
}

void logConsole(const char* msg) {
  logConsole(String(msg));
}

// Protótipos necessários antes das funções auxiliares
void atualizarPluviometro();
void esperarComPluviometro(unsigned long tempoMs);
void processarComando(String comando);
void fecharValvula1();
void fecharValvula2();
void mqttLoop();

// ============================================================================
// 3. CAMADA WEBSOCKET (RFC 6455) + MQTT 3.1.1 SOBRE WiFiSSLClient
// ============================================================================
static const char B64_CHARS[] =
  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

String base64Encode(const uint8_t* data, size_t len) {
  String out;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = ((uint32_t)data[i]) << 16;
    if (i + 1 < len) v |= ((uint32_t)data[i + 1]) << 8;
    if (i + 2 < len) v |= data[i + 2];

    out += B64_CHARS[(v >> 18) & 0x3F];
    out += B64_CHARS[(v >> 12) & 0x3F];
    out += (i + 1 < len) ? B64_CHARS[(v >> 6) & 0x3F] : '=';
    out += (i + 2 < len) ? B64_CHARS[v & 0x3F] : '=';
  }
  return out;
}

void fecharConexaoRemota() {
  mqttConectado = false;
  wsConectado = false;
  wssClient.stop();
}

bool wsHandshake() {
  wssClient.stop();
  if (!wssClient.connect(WSS_HOST, WSS_PORT)) {
    logConsole("WSS: falha TLS/TCP");
    return false;
  }

  // Gera chave aleatória de 16 bytes para o upgrade WebSocket
  uint8_t nonce[16];
  for (int i = 0; i < 16; i++) {
    nonce[i] = (uint8_t)random(0, 256);
  }
  String secKey = base64Encode(nonce, 16);

  wssClient.print(F("GET "));
  wssClient.print(WSS_PATH);
  wssClient.println(F(" HTTP/1.1"));
  wssClient.print(F("Host: "));
  wssClient.println(WSS_HOST);
  wssClient.println(F("Upgrade: websocket"));
  wssClient.println(F("Connection: Upgrade"));
  wssClient.print(F("Sec-WebSocket-Key: "));
  wssClient.println(secKey);
  wssClient.println(F("Sec-WebSocket-Protocol: mqtt"));
  wssClient.println(F("Sec-WebSocket-Version: 13"));
  wssClient.println();

  unsigned long t0 = millis();
  String resposta = "";
  while (millis() - t0 < 5000UL) {
    atualizarPluviometro();
    while (wssClient.available()) {
      char c = (char)wssClient.read();
      resposta += c;
      if (resposta.endsWith("\r\n\r\n")) {
        bool ok = (resposta.indexOf("101") >= 0);
        if (!ok) logConsole("WSS: handshake recusado");
        return ok;
      }
    }
    delay(2);
  }

  logConsole("WSS: timeout handshake");
  return false;
}

// Envia um frame WebSocket binário mascarado (obrigatório cliente -> servidor)
bool wsEnviarFrame(uint8_t opcode, const uint8_t* payload, size_t len) {
  if (!wsConectado || !wssClient.connected()) return false;

  uint8_t header[14];
  size_t hIdx = 0;
  header[hIdx++] = 0x80 | (opcode & 0x0F); // FIN = 1

  if (len < 126) {
    header[hIdx++] = 0x80 | (uint8_t)len; // MASK = 1
  } else if (len <= 65535) {
    header[hIdx++] = 0x80 | 126;
    header[hIdx++] = (uint8_t)((len >> 8) & 0xFF);
    header[hIdx++] = (uint8_t)(len & 0xFF);
  } else {
    return false;
  }

  uint8_t mask[4];
  for (int i = 0; i < 4; i++) {
    mask[i] = (uint8_t)random(0, 256);
    header[hIdx++] = mask[i];
  }

  if (wssClient.write(header, hIdx) != hIdx) return false;

  // Envia em blocos mascarados para economizar RAM
  uint8_t chunk[128];
  size_t offset = 0;
  while (offset < len) {
    size_t n = min(sizeof(chunk), len - offset);
    for (size_t i = 0; i < n; i++) {
      chunk[i] = payload[offset + i] ^ mask[(offset + i) % 4];
    }
    if (wssClient.write(chunk, n) != n) return false;
    offset += n;
    atualizarPluviometro();
  }
  return true;
}

size_t codificarRemainingLength(uint32_t len, uint8_t* out) {
  size_t idx = 0;
  do {
    uint8_t encoded = len % 128;
    len /= 128;
    if (len > 0) encoded |= 0x80;
    out[idx++] = encoded;
  } while (len > 0);
  return idx;
}

bool mqttEnviarConnect() {
  size_t idLen = strlen(MQTT_CLIENT_ID);
  uint8_t pkt[128];
  size_t idx = 0;

  // Cabeçalho fixo (preenchido depois)
  pkt[idx++] = 0x10; // CONNECT
  size_t remPos = idx++;

  // Variable header: MQTT 3.1.1
  pkt[idx++] = 0x00; pkt[idx++] = 0x04;
  pkt[idx++] = 'M'; pkt[idx++] = 'Q'; pkt[idx++] = 'T'; pkt[idx++] = 'T';
  pkt[idx++] = 0x04; // Protocol Level 4
  pkt[idx++] = 0x02; // Clean Session
  pkt[idx++] = (uint8_t)(MQTT_KEEPALIVE_S >> 8);
  pkt[idx++] = (uint8_t)(MQTT_KEEPALIVE_S & 0xFF);

  // Payload: Client ID
  pkt[idx++] = (uint8_t)(idLen >> 8);
  pkt[idx++] = (uint8_t)(idLen & 0xFF);
  memcpy(pkt + idx, MQTT_CLIENT_ID, idLen);
  idx += idLen;

  uint8_t remBuf[4];
  codificarRemainingLength(idx - 2, remBuf);
  pkt[remPos] = remBuf[0];

  if (!wsEnviarFrame(0x02, pkt, idx)) return false;

  // Aguarda CONNACK (4 bytes dentro de um frame WS)
  unsigned long t0 = millis();
  uint8_t rx[16];
  size_t rxCount = 0;
  while (millis() - t0 < 4000UL) {
    atualizarPluviometro();
    while (wssClient.available() && rxCount < sizeof(rx)) {
      rx[rxCount++] = (uint8_t)wssClient.read();
    }
    for (size_t i = 0; i + 3 < rxCount; i++) {
      if (rx[i] == 0x20 && rx[i + 1] == 0x02) {
        return (rx[i + 3] == 0x00);
      }
    }
    delay(5);
  }
  return false;
}

bool mqttSubscribe(const char* topic) {
  size_t tLen = strlen(topic);
  uint8_t pkt[128];
  size_t idx = 0;

  pkt[idx++] = 0x82; // SUBSCRIBE (QoS 1)
  pkt[idx++] = (uint8_t)(2 + 2 + tLen + 1);
  pkt[idx++] = 0x00; pkt[idx++] = 0x01; // Packet ID
  pkt[idx++] = (uint8_t)(tLen >> 8);
  pkt[idx++] = (uint8_t)(tLen & 0xFF);
  memcpy(pkt + idx, topic, tLen);
  idx += tLen;
  pkt[idx++] = 0x00; // Requested QoS 0

  return wsEnviarFrame(0x02, pkt, idx);
}

bool mqttPublish(const char* topic, const char* payload) {
  if (!mqttConectado) return false;

  size_t tLen = strlen(topic);
  size_t pLen = strlen(payload);
  size_t varLen = 2 + tLen + pLen;

  uint8_t remEnc[4];
  size_t remBytes = codificarRemainingLength(varLen, remEnc);

  size_t totalLen = 1 + remBytes + varLen;
  uint8_t* pkt = (uint8_t*)malloc(totalLen);
  if (!pkt) return false;

  size_t idx = 0;
  pkt[idx++] = 0x30; // PUBLISH QoS 0
  memcpy(pkt + idx, remEnc, remBytes);
  idx += remBytes;

  pkt[idx++] = (uint8_t)(tLen >> 8);
  pkt[idx++] = (uint8_t)(tLen & 0xFF);
  memcpy(pkt + idx, topic, tLen);
  idx += tLen;

  memcpy(pkt + idx, payload, pLen);
  idx += pLen;

  bool ok = wsEnviarFrame(0x02, pkt, idx);
  free(pkt);

  if (!ok) {
    fecharConexaoRemota();
  }
  return ok;
}

bool mqttEnviarPing() {
  uint8_t ping[2] = {0xC0, 0x00};
  return wsEnviarFrame(0x02, ping, sizeof(ping));
}

void processarPacoteMqtt(const uint8_t* data, size_t len) {
  if (len < 2) return;
  uint8_t tipo = data[0] & 0xF0;

  if (tipo == 0xD0) {
    // PINGRESP
    ultimoRxMqtt = millis();
  } else if (tipo == 0x30) {
    // PUBLISH recebido (ex.: comandos em pedefeijao/comando)
    size_t idx = 1;
    uint32_t mult = 1, remLen = 0;
    uint8_t b;
    do {
      if (idx >= len) return;
      b = data[idx++];
      remLen += (b & 127) * mult;
      mult *= 128;
    } while ((b & 128) != 0);

    if (idx + 2 > len) return;
    uint16_t topicLen = ((uint16_t)data[idx] << 8) | data[idx + 1];
    idx += 2;
    if (idx + topicLen > len) return;

    String topico;
    for (uint16_t i = 0; i < topicLen; i++) topico += (char)data[idx + i];
    idx += topicLen;

    String msg;
    while (idx < len) msg += (char)data[idx++];

    if (topico == TOPICO_COMANDO) {
      processarComando(msg);
    }
  }
}

void mqttLoop() {
  if (!mqttConectado || !wssClient.connected()) {
    mqttConectado = false;
    wsConectado = false;
    return;
  }

  // Lê frames WebSocket disponíveis (sem bloquear)
  while (wssClient.available() >= 2) {
    uint8_t b0 = (uint8_t)wssClient.read();
    uint8_t b1 = (uint8_t)wssClient.read();
    uint8_t opcode = b0 & 0x0F;
    bool masked = (b1 & 0x80) != 0;
    uint64_t payloadLen = b1 & 0x7F;

    if (payloadLen == 126) {
      if (wssClient.available() < 2) break;
      payloadLen = ((uint16_t)wssClient.read() << 8) | (uint8_t)wssClient.read();
    }
    uint8_t mask[4] = {0};
    if (masked) {
      if (wssClient.available() < 4) break;
      for (int i = 0; i < 4; i++) mask[i] = (uint8_t)wssClient.read();
    }

    if (opcode == 0x08) {
      // Close frame do servidor
      fecharConexaoRemota();
      return;
    }

    if (payloadLen > 2048) {
      fecharConexaoRemota();
      return;
    }

    uint8_t* buf = (uint8_t*)malloc((size_t)payloadLen + 1);
    if (!buf) return;

    size_t lidos = 0;
    unsigned long t0 = millis();
    while (lidos < payloadLen && (millis() - t0 < 500UL)) {
      if (wssClient.available()) {
        uint8_t c = (uint8_t)wssClient.read();
        buf[lidos] = masked ? (c ^ mask[lidos % 4]) : c;
        lidos++;
      }
      atualizarPluviometro();
    }

    if (opcode == 0x09) {
      // PING -> responde PONG
      wsEnviarFrame(0x0A, buf, lidos);
    } else if (opcode == 0x02 || opcode == 0x01) {
      processarPacoteMqtt(buf, lidos);
    }
    free(buf);
  }

  // Keepalive MQTT
  if (millis() - ultimoPingMqtt >= (MQTT_KEEPALIVE_S * 1000UL) / 2) {
    ultimoPingMqtt = millis();
    if (!mqttEnviarPing()) {
      fecharConexaoRemota();
    }
  }
}

// ============================================================================
// 4. CONSOLE WEB LOCAL (PORTA 8080)
// ============================================================================
void atenderWebDebug() {
  if (!webDebugIniciado) return;

  WiFiClient client = webDebug.available();
  if (!client) return;

  String req = client.readStringUntil('\r');
  client.flush();

  if (req.indexOf("GET /status") >= 0) {
    processarComando("STATUS");
  } else if (req.indexOf("GET /limpar") >= 0) {
    bufferLogsWeb = "--- Limpo ---\n";
  }

  client.println(F("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nRefresh: 3; url=/\r\nConnection: close\r\n"));
  client.println(F("<!DOCTYPE html><html><body style='background:#121212;color:#0f6;font-family:monospace'>"));
  client.println(F("<h3>Console - Pe de Feijao (WSS)</h3>"));
  client.println(F("<p><a style='color:#fff' href='/status'>[STATUS]</a> <a style='color:#fff' href='/limpar'>[LIMPAR]</a></p><pre>"));
  client.print(bufferLogsWeb);
  client.println(F("</pre></body></html>"));
  delay(1);
  client.stop();
}

// ============================================================================
// 5. SENSORES, RTC, ADS1220, MLX90614, FLUXO, PLUVIÔMETRO E RELÉS
// ============================================================================
RTC_DS3231 rtc;
const uint32_t AJUSTE_TIMESTAMP_UTC = 0UL;
bool rtcDisponivel = false;
uint32_t ultimoTimestampNtp = 0;
unsigned long ultimoNtpMillis = 0;
WiFiUDP udpNtp;

uint32_t consultarTimestampNtp() {
  if (WiFi.status() != WL_CONNECTED) return 0;

  const char* servidorNtp = "pool.ntp.org";
  const uint16_t portaNtp = 123;
  uint8_t pacote[48] = {0};
  pacote[0] = 0b11100011;
  pacote[1] = 0;
  pacote[2] = 6;
  pacote[3] = 0xEC;
  pacote[12] = 49;
  pacote[13] = 0x4E;
  pacote[14] = 49;
  pacote[15] = 0x34;

  udpNtp.begin(2390);
  udpNtp.beginPacket(servidorNtp, portaNtp);
  udpNtp.write(pacote, sizeof(pacote));
  udpNtp.endPacket();

  unsigned long inicio = millis();
  while (millis() - inicio < 1500UL) {
    int tamanho = udpNtp.parsePacket();
    if (tamanho >= 48) {
      udpNtp.read(pacote, sizeof(pacote));
      udpNtp.stop();

      uint32_t segundos = ((uint32_t)pacote[40] << 24)
                        | ((uint32_t)pacote[41] << 16)
                        | ((uint32_t)pacote[42] << 8)
                        | (uint32_t)pacote[43];
      if (segundos >= 2208988800UL) {
        return segundos - 2208988800UL;
      }
      return 0;
    }
    delay(5);
  }

  udpNtp.stop();
  return 0;
}

uint32_t obterTimestamp() {
  if (rtcDisponivel) {
    DateTime agoraRtc = rtc.now();
    uint32_t timestampRtc = agoraRtc.unixtime();
    if (agoraRtc.year() >= 2024 && timestampRtc > 1704067200UL) {
      return timestampRtc + AJUSTE_TIMESTAMP_UTC;
    }
  }

  unsigned long agoraMillis = millis();
  if (ultimoTimestampNtp == 0 || agoraMillis - ultimoNtpMillis >= 300000UL) {
    uint32_t timestampNtp = consultarTimestampNtp();
    if (timestampNtp > 1704067200UL) {
      ultimoTimestampNtp = timestampNtp;
      ultimoNtpMillis = agoraMillis;
    }
  }

  if (ultimoTimestampNtp > 0) {
    return ultimoTimestampNtp + ((agoraMillis - ultimoNtpMillis) / 1000UL);
  }

  return 0;
}

const int PIN_SONDA[4] = {A0, A1, A2, A3};
const int ADC_SECO[4]  = {15471, 15487, 15469, 15483};
const int ADC_UMIDO[4] = {4095, 4081, 4148, 2200};
const int N_AMOSTRAS = 20;

#define PIN_DHT 4
DHT dht(PIN_DHT, DHT22);

#define CS_ADS   7
#define DRDY_ADS 6
ADS1220_WE ads = ADS1220_WE(&SPI, CS_ADS, DRDY_ADS);
const bool SENSORES_ADS1220_HABILITADOS = true;
bool adsDisponivel = false;

const uint8_t ENDERECO_TCA9548A = 0x70;
const uint8_t CANAL_MLX_PARCELA_1 = 0;
const uint8_t CANAL_MLX_PARCELA_2 = 1;
const bool SENSORES_MLX90614_HABILITADOS = true;
Adafruit_MLX90614 mlxSolo1, mlxSolo2;
bool tcaDisponivel = false, mlxSolo1Disponivel = false, mlxSolo2Disponivel = false;

const int PIN_FLUXO_1 = 2, PIN_FLUXO_2 = 3;
volatile unsigned long pulsosFluxo1 = 0, pulsosFluxo2 = 0;
const float FATOR_FLUXO_1 = 10.633f, FATOR_FLUXO_2 = 13.7f;
float volumeTotal1 = 0.0f, volumeTotal2 = 0.0f;
void contarPulsoFluxo1() { pulsosFluxo1++; }
void contarPulsoFluxo2() { pulsosFluxo2++; }

const int PIN_PLUVIOMETRO = 5;
const float MM_POR_BASCULADA = 0.2f;
const unsigned long DEBOUNCE_PLUVIO_MS = 500UL;
unsigned long basculadasChuvaTotal = 0, basculadasChuvaPublicadas = 0, ultimoPulsoChuvaMs = 0;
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
    if (mqttConectado) mqttLoop();
    delay(1);
  }
}

int lerSonda(int pino) {
  unsigned long soma = 0;
  for (int i = 0; i < N_AMOSTRAS; i++) {
    soma += analogRead(pino);
    esperarComPluviometro(5);
  }
  return soma / N_AMOSTRAS;
}

float calcularUmidade(int leitura, int seco, int umido) {
  return constrain(100.0f * (leitura - seco) / (float)(umido - seco), 0.0f, 100.0f);
}

float converterLinear(float x, float inMin, float inMax, float outMin, float outMax) {
  if (inMax == inMin) return outMin;
  x = constrain(x, inMin, inMax);
  return outMin + (x - inMin) * (outMax - outMin) / (inMax - inMin);
}

float lerADS1220(ADS1220_MUX mux, int amostras = 5) {
  if (!adsDisponivel) return NAN;
  ads.setCompareChannels(mux);
  esperarComPluviometro(10);
  (void)ads.getVoltage_mV();
  float soma = 0.0f; int validas = 0;
  for (int i = 0; i < amostras; i++) {
    float v = ads.getVoltage_mV();
    if (!isnan(v)) { soma += v; validas++; }
    esperarComPluviometro(5);
  }
  return validas ? (soma / validas) : NAN;
}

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

float lerTemperaturaSuperficial(uint8_t canal, bool disp, Adafruit_MLX90614& s) {
  if (!tcaDisponivel || !disp || !tcaSelecionar(canal)) return NAN;
  return s.readObjectTempC();
}

const int PIN_RELE_1 = 9, PIN_RELE_2 = 10;
const bool RELE_ATIVO_BAIXO = true;
bool valvula1Aberta = false, valvula2Aberta = false;
bool modoAutomatico1 = false, modoAutomatico2 = false;
const bool AUTO_HABILITADO_1 = false, AUTO_HABILITADO_2 = false;

void escreverRele(int pino, bool ligar) {
  digitalWrite(pino, (RELE_ATIVO_BAIXO ? !ligar : ligar) ? HIGH : LOW);
}
void abrirValvula1() { escreverRele(PIN_RELE_1, true); valvula1Aberta = true; }
void fecharValvula1() { escreverRele(PIN_RELE_1, false); valvula1Aberta = false; }
void abrirValvula2() { escreverRele(PIN_RELE_2, true); valvula2Aberta = true; }
void fecharValvula2() { escreverRele(PIN_RELE_2, false); valvula2Aberta = false; }

void publicarEvento(int evento, int severidade, int parcela, float valor) {
  char valStr[16]; dtostrf(valor, 1, 3, valStr);
  char payload[140];
  snprintf(payload, sizeof(payload),
    "{\"timestamp\":%lu,\"evento\":%d,\"severidade\":%d,\"parcela\":%d,\"valor\":%s}",
    (unsigned long)obterTimestamp(), evento, severidade, parcela, valStr);
  logConsole(payload);
  mqttPublish(TOPICO_EVENTOS, payload);
}

void processarComando(String comando) {
  comando.trim(); comando.toUpperCase();
  logConsole("CMD: " + comando);
  if (comando == "VALVULA,1,ON" && !modoAutomatico1) { abrirValvula1(); publicarEvento(101, 0, 1, 1.0f); }
  else if (comando == "VALVULA,1,OFF" && !modoAutomatico1) { fecharValvula1(); publicarEvento(102, 0, 1, 0.0f); }
  else if (comando == "VALVULA,2,ON" && !modoAutomatico2) { abrirValvula2(); publicarEvento(201, 0, 2, 1.0f); }
  else if (comando == "VALVULA,2,OFF" && !modoAutomatico2) { fecharValvula2(); publicarEvento(202, 0, 2, 0.0f); }
  else if (comando == "VALVULA,TODAS,OFF") { modoAutomatico1 = modoAutomatico2 = false; fecharValvula1(); fecharValvula2(); }
  else if (comando == "STATUS") {
    char st[96];
    snprintf(st, sizeof(st), "STATUS | V1:%d V2:%d | WSS:%d | IP:%s",
             valvula1Aberta, valvula2Aberta, mqttConectado, WiFi.localIP().toString().c_str());
    logConsole(st);
  }
}

// ============================================================================
// 6. GERENCIAMENTO DE CONEXÕES (WI-FI + OTA + WSS/MQTT)
// ============================================================================
void gerenciarConexoes() {
  if (WiFi.status() != WL_CONNECTED) {
    mqttConectado = false;
    wsConectado = false;
    if (millis() - ultimaTentativaWifi > 6000UL) {
      ultimaTentativaWifi = millis();
      logConsole("WiFi OFF -> reconectando...");
      if (USAR_IP_FIXO) WiFi.config(IP_FIXO_PLACA, DNS_FIXO, GATEWAY_FIXO, SUBNET_FIXA);
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
    return;
  }

  if (!otaIniciado && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    ArduinoOTA.begin(WiFi.localIP(), OTA_HOSTNAME, OTA_PASSWORD, InternalStorage);
    otaIniciado = true;
    webDebug.begin();
    webDebugIniciado = true;
    logConsole("OTA/Web OK: " + WiFi.localIP().toString());
  }

  if (!mqttConectado && (millis() - ultimaTentativaMqtt > 6000UL)) {
    ultimaTentativaMqtt = millis();
    if (wsHandshake()) {
      wsConectado = true;
      if (mqttEnviarConnect()) {
        mqttConectado = true;
        falhasMqttSeguidas = 0;
        ultimoPingMqtt = millis();
        mqttSubscribe(TOPICO_COMANDO);
        logConsole("WSS + MQTT OK!");
        return;
      }
    }

    fecharConexaoRemota();
    falhasMqttSeguidas++;
    char msg[48];
    snprintf(msg, sizeof(msg), "WSS/MQTT FALHA (%u/%u)", falhasMqttSeguidas, MAX_FALHAS_MQTT_RESET);
    logConsole(msg);

    if (PERMITIR_AUTO_RESET_MQTT && falhasMqttSeguidas >= MAX_FALHAS_MQTT_RESET) {
      fecharValvula1(); fecharValvula2();
      delay(300);
      NVIC_SystemReset();
    }
  }
}

// ============================================================================
// 7. SETUP E LOOP PRINCIPAL
// ============================================================================
void setup() {
  Serial.begin(115200);
  randomSeed(micros());
  analogReadResolution(14);
  Wire.begin(); Wire.setClock(50000);
  SPI.begin();
  dht.begin();

  rtcDisponivel = rtc.begin();
  if (rtcDisponivel) {
    if (rtc.lostPower()) rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  } else {
    logConsole("RTC ausente: usando horario NTP.");
  }

  if (SENSORES_ADS1220_HABILITADOS && ads.init()) {
    adsDisponivel = true;
    ads.setAvddAvssAsVrefAndCalibrate();
    ads.bypassPGA(true);
    ads.setGain(ADS1220_GAIN_1);
    ads.setDataRate(ADS1220_DR_LVL_0);
    ads.setConversionMode(ADS1220_SINGLE_SHOT);
  }

  if (SENSORES_MLX90614_HABILITADOS) {
    tcaDisponivel = detectarTCA9548A();
    if (tcaDisponivel) {
      if (tcaSelecionar(CANAL_MLX_PARCELA_1)) mlxSolo1Disponivel = mlxSolo1.begin();
      if (tcaSelecionar(CANAL_MLX_PARCELA_2)) mlxSolo2Disponivel = mlxSolo2.begin();
    }
  }

  pinMode(PIN_FLUXO_1, INPUT); pinMode(PIN_FLUXO_2, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_FLUXO_1), contarPulsoFluxo1, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_FLUXO_2), contarPulsoFluxo2, RISING);

  pinMode(PIN_PLUVIOMETRO, INPUT_PULLUP);
  estadoAnteriorPluvio = digitalRead(PIN_PLUVIOMETRO);

  pinMode(PIN_RELE_1, OUTPUT); pinMode(PIN_RELE_2, OUTPUT);
  fecharValvula1(); fecharValvula2();

  if (USAR_IP_FIXO) WiFi.config(IP_FIXO_PLACA, DNS_FIXO, GATEWAY_FIXO, SUBNET_FIXA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  logConsole("Pe de Feijao WSS iniciado.");
}

const unsigned long INTERVALO_ENVIO = 5000UL;
unsigned long ultimoEnvio = 0;

void monitoramento() {
  unsigned long agora = millis();
  if (agora - ultimoEnvio < INTERVALO_ENVIO) return;

  float deltaT = (agora - ultimoEnvio) / 1000.0f;
  ultimoEnvio = agora;

  float u[4];
  for (int i = 0; i < 4; i++) {
    u[i] = calcularUmidade(lerSonda(PIN_SONDA[i]), ADC_SECO[i], ADC_UMIDO[i]);
  }

  float tAr = dht.readTemperature();
  float uAr = dht.readHumidity();
  int tOk = !isnan(tAr), uOk = !isnan(uAr);
  if (!tOk) tAr = -9999.0f;
  if (!uOk) uAr = -9999.0f;

  noInterrupts();
  unsigned long c1 = pulsosFluxo1, c2 = pulsosFluxo2;
  pulsosFluxo1 = pulsosFluxo2 = 0;
  interrupts();

  unsigned long bSnap = basculadasChuvaTotal;
  unsigned long bInt = bSnap - basculadasChuvaPublicadas;
  basculadasChuvaPublicadas = bSnap;

  float vazao1 = (c1 / deltaT) / FATOR_FLUXO_1;
  float vazao2 = (c2 / deltaT) / FATOR_FLUXO_2;
  volumeTotal1 += vazao1 * (deltaT / 60.0f);
  volumeTotal2 += vazao2 * (deltaT / 60.0f);

  float irr = (adsDisponivel) ? converterLinear(-lerADS1220(ADS1220_MUX_0_1), 0, 5000, 0, 1800) : NAN;
  float vel = (adsDisponivel) ? converterLinear(lerADS1220(ADS1220_MUX_2_AVSS), 0, 5000, 0, 30) : NAN;
  float dir = (adsDisponivel) ? converterLinear(lerADS1220(ADS1220_MUX_3_AVSS), 0, 5000, 0, 360) : NAN;
  float ts1 = lerTemperaturaSuperficial(CANAL_MLX_PARCELA_1, mlxSolo1Disponivel, mlxSolo1);
  float ts2 = lerTemperaturaSuperficial(CANAL_MLX_PARCELA_2, mlxSolo2Disponivel, mlxSolo2);

  char sU1[12], sU2[12], sU3[12], sU4[12], sTAr[12], sUAr[12], sVz1[12], sVz2[12], sVl1[12], sVl2[12];
  dtostrf(u[0], 1, 2, sU1); dtostrf(u[1], 1, 2, sU2); dtostrf(u[2], 1, 2, sU3); dtostrf(u[3], 1, 2, sU4);
  dtostrf(tAr, 1, 2, sTAr); dtostrf(uAr, 1, 2, sUAr);
  dtostrf(vazao1, 1, 3, sVz1); dtostrf(vazao2, 1, 3, sVz2); dtostrf(volumeTotal1, 1, 3, sVl1); dtostrf(volumeTotal2, 1, 3, sVl2);

  char payload[920];
  int len = snprintf(payload, sizeof(payload),
    "{\"timestamp\":%lu,\"umidadeSolo1\":%s,\"umidadeSolo2\":%s,\"umidadeSolo3\":%s,\"umidadeSolo4\":%s,"
    "\"temperaturaAr\":%s,\"temperaturaArValida\":%d,\"umidadeAr\":%s,\"umidadeArValida\":%d,"
    "\"vazao1\":%s,\"vazao2\":%s,\"volumeTotal1\":%s,\"volumeTotal2\":%s,"
    "\"basculadasChuva\":%lu,\"basculadasChuvaIntervalo\":%lu,\"chuvaIntervalo\":%.1f,\"chuvaAcumulada\":%.1f,"
    "\"valvula1\":%d,\"valvula2\":%d",
    (unsigned long)obterTimestamp(), sU1, sU2, sU3, sU4,
    sTAr, tOk, sUAr, uOk, sVz1, sVz2, sVl1, sVl2,
    bSnap, bInt, bInt * MM_POR_BASCULADA, bSnap * MM_POR_BASCULADA,
    valvula1Aberta ? 1 : 0, valvula2Aberta ? 1 : 0);

  char opt[16];
  if (!isnan(vel)) { dtostrf(vel, 1, 3, opt); len += snprintf(payload + len, sizeof(payload) - len, ",\"velocidadeVento\":%s", opt); }
  if (!isnan(irr)) { dtostrf(irr, 1, 2, opt); len += snprintf(payload + len, sizeof(payload) - len, ",\"irradiancia\":%s", opt); }
  if (!isnan(dir)) { dtostrf(dir, 1, 2, opt); len += snprintf(payload + len, sizeof(payload) - len, ",\"direcaoVento\":%s", opt); }
  if (!isnan(ts1)) { dtostrf(ts1, 1, 2, opt); len += snprintf(payload + len, sizeof(payload) - len, ",\"tempSolo1\":%s", opt); }
  if (!isnan(ts2)) { dtostrf(ts2, 1, 2, opt); len += snprintf(payload + len, sizeof(payload) - len, ",\"tempSolo2\":%s", opt); }
  if (len < (int)sizeof(payload) - 1) { payload[len++] = '}'; payload[len] = '\0'; }

  bool ok = mqttPublish(TOPICO_TELEMETRIA, payload);
  logConsole(ok ? "WSS PUBLISH OK" : "WSS PUBLISH FALHA");
}

void loop() {
  gerenciarConexoes();
  mqttLoop();
  if (otaIniciado) ArduinoOTA.poll();

  atenderWebDebug();
  atualizarPluviometro();
  if (Serial.available() > 0) processarComando(Serial.readStringUntil('\n'));
  monitoramento();
  atualizarPluviometro();
}