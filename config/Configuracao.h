#ifndef CONFIGURACAO_H
#define CONFIGURACAO_H

#include <Arduino.h>
#include <WiFiS3.h>

// Carrega credenciais de arquivo separado ignorado pelo Git
#if __has_include("../secrets.h")
  #include "../secrets.h"
#elif __has_include("secrets.h")
  #include "secrets.h"
#else
  #error "Arquivo secrets.h nao encontrado! Copie secrets.h.example para secrets.h e preencha suas credenciais."
#endif

// ======================================================
// REDE, MQTT, OTA E CONSOLE WEB
// ======================================================
static const char* TOPICO_TELEMETRIA = "esp32/sensores";
static const char* TOPICO_COMANDO    = "pedefeijao/comando";
static const char* TOPICO_EVENTOS    = "pedefeijao/eventos";

static const char* MQTT_CLIENT_ID    = "ArduinoR4-PeDeFeijao";
static const uint16_t MQTT_BUFFER_SIZE = 768;

static const IPAddress IP_FIXO_PLACA(192, 168, 1, 15);

static const unsigned long INTERVALO_RECONEXAO_MS = 5000UL;
static const uint8_t MAX_FALHAS_MQTT_RESET        = 5;
static const uint8_t TAMANHO_MIN_SENHA_OTA        = 8;

static const uint16_t PORTA_CONSOLE_WEB       = 8080;
static const size_t TAMANHO_BUFFER_LOGS_WEB   = 1500;

// ======================================================
// TEMPORIZACAO, WATCHDOG (WDT) E RTC/NTP (UTC-3 Recife)
// ======================================================
static const unsigned long INTERVALO_MONITORAMENTO_MS = 2500UL;
static const uint32_t AJUSTE_TIMESTAMP_UTC            = 3UL * 60UL * 60UL;
static const uint32_t WDT_TIMEOUT_MS                  = 5000UL; // Max Renesas RA4M1 ~5592 ms

static const char* NTP_SERVER_PRIMARIO                = "a.st1.ntp.br";
static const char* NTP_SERVER_SECUNDARIO              = "pool.ntp.org";
static const uint16_t NTP_PORTA                       = 123;
static const uint32_t TIMESTAMP_MINIMO_VALIDO         = 1735689600UL; // 2025-01-01 00:00:00 UTC
static const unsigned long INTERVALO_RETRY_NTP_MS     = 30000UL;

// ======================================================
// PINAGEM DE HARDWARE (Arduino UNO R4 WiFi)
// ======================================================
// Sondas de umidade do solo (A0-A3, ADC 14 bits)
static const int PIN_SONDA[4] = {A0, A1, A2, A3};
static const int ADC_SECO[4]  = {15471, 15487, 15469, 15483};
static const int ADC_UMIDO[4] = {4095, 4081, 4148, 2200};
static const int N_AMOSTRAS_SONDA = 20;

// Sensor DHT22 (Temperatura e Umidade do Ar)
static const uint8_t PIN_DHT = 4;

// Conversor ADC 24-bit ADS1220 (SPI)
static const uint8_t PIN_CS_ADS   = 7;
static const uint8_t PIN_DRDY_ADS = 6;

// Multiplexador I2C TCA9548A + Sensores IR MLX90614
static const uint8_t ENDERECO_TCA9548A   = 0x70;
static const uint8_t CANAL_MLX_PARCELA_1 = 0;
static const uint8_t CANAL_MLX_PARCELA_2 = 1;

// Fluxometros SEN-HZ21WA (Interrupcao externa)
static const int PIN_FLUXO_1 = 2;
static const int PIN_FLUXO_2 = 3;
static const float FATOR_FLUXO_1 = 10.633f;
static const float FATOR_FLUXO_2 = 13.7f;

// Pluviometro basculante (Polling com debounce)
static const int PIN_PLUVIOMETRO              = 5;
static const float MM_POR_BASCULADA           = 0.2f;
static const unsigned long DEBOUNCE_PLUVIO_MS = 500UL;

// Reles / Valvulas solenoides 12V (Ativo em nivel BAIXO)
static const int PIN_RELE_1        = 9;
static const int PIN_RELE_2        = 10;
static const bool RELE_ATIVO_BAIXO = true;

// ======================================================
// ESCALAS DE CALIBRACAO ADS1220
// ======================================================
static const float TENSAO_MIN_SENSOR_MV = 0.0f;
static const float TENSAO_MAX_SENSOR_MV = 5000.0f;
static const float VENTO_MIN_MS         = 0.0f;
static const float VENTO_MAX_MS         = 30.0f;
static const float LIMIAR_VENTO_MV      = 20.0f;
static const float IRRADIANCIA_MIN_WM2  = 0.0f;
static const float IRRADIANCIA_MAX_WM2  = 1800.0f;
static const float DIRECAO_MIN_GRAUS    = 0.0f;
static const float DIRECAO_MAX_GRAUS    = 360.0f;

// ======================================================
// FLAGS DE HABILITACAO DE SENSORES E SEGURANCA
// ======================================================
static const bool SENSORES_ADS1220_HABILITADOS     = true;
static const bool SENSORES_MLX90614_HABILITADOS    = true;
static const bool AUTO_HABILITADO_1                = false;
static const bool AUTO_HABILITADO_2                = false;
static const bool ALERTAS_UMIDADE_HABILITADOS      = false;
static const bool DETECCAO_FALHA_FLUXO_HABILITADA  = false;

// ======================================================
// LIMIARES DE IRRIGACAO E ALERTAS
// ======================================================
static const float UMIDADE_LIGA_1              = 20.0f;
static const float UMIDADE_DESLIGA_1           = 38.0f;
static const float UMIDADE_LIGA_2              = 20.0f;
static const float UMIDADE_DESLIGA_2           = 38.0f;

static const float LIMITE_ALERTA_UMIDADE       = 18.0f;
static const float LIMITE_RECUPERACAO_UMIDADE  = 20.0f;

static const float VAZAO_MINIMA_COM_VALVULA_ABERTA = 0.05f;
static const unsigned long TEMPO_GRACA_FLUXO_MS    = 10000UL;

#endif // CONFIGURACAO_H
