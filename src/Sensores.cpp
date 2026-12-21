#include "Sensores.h"
#include "../config/Configuracao.h"
#include "Comunicacao.h"
#include "Monitoramento.h"

#include <Wire.h>
#include <SPI.h>
#include <WDT.h>
#include <RTClib.h>
#include <DHT.h>
#include <ADS1220_WE.h>
#include <Adafruit_MLX90614.h>

// ---------------- INSTANCIAS DE HARDWARE ----------------
static RTC_DS3231 rtc;
static DHT dht(PIN_DHT, DHT22);
static ADS1220_WE ads = ADS1220_WE(&SPI, PIN_CS_ADS, PIN_DRDY_ADS);
static Adafruit_MLX90614 mlxSolo1;
static Adafruit_MLX90614 mlxSolo2;

// ---------------- ESTADO INTERNO ----------------
static bool rtcDisponivel = false;
static bool rtcPerdeuEnergia = false;
static bool ntpSincronizado = false;
static uint32_t ntpBaseUnixUtc = 0;
static unsigned long ntpBaseMillis = 0;

static bool adsDisponivel = false;
static bool tcaDisponivel = false;
static bool mlxSolo1Disponivel = false;
static bool mlxSolo2Disponivel = false;

static volatile unsigned long pulsosFluxo1 = 0;
static volatile unsigned long pulsosFluxo2 = 0;
static float volumeTotal1 = 0.0f;
static float volumeTotal2 = 0.0f;

static unsigned long basculadasChuvaTotal = 0;
static unsigned long basculadasChuvaPublicadas = 0;
static unsigned long ultimoPulsoChuvaMs = 0;
static int estadoAnteriorPluvio = HIGH;

static bool alertaUmidadeAtivo[4] = {false, false, false, false};

// ---------------- ISRs FLUXOMETROS ----------------
static void contarPulsoFluxo1() { pulsosFluxo1++; }
static void contarPulsoFluxo2() { pulsosFluxo2++; }

// ---------------- AUXILIARES I2C (TCA9548A) ----------------
static bool tcaSelecionar(uint8_t canal) {
  if (canal > 7) return false;
  Wire.beginTransmission(ENDERECO_TCA9548A);
  Wire.write(1 << canal);
  return Wire.endTransmission() == 0;
}

static bool detectarTCA9548A() {
  Wire.beginTransmission(ENDERECO_TCA9548A);
  return Wire.endTransmission() == 0;
}

// ---------------- AUXILIAR ADS1220 ----------------
static float lerADS1220(ADS1220_MUX mux, int numeroAmostras = 5) {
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

// ---------------- INICIALIZACAO ----------------
void inicializarSensores() {
  analogReadResolution(14);
  Wire.begin();
  Wire.setClock(50000);
  SPI.begin();
  dht.begin();

  if (!rtc.begin()) {
    rtcDisponivel = false;
    rtcPerdeuEnergia = true;
    logConsole("ERRO: RTC nao encontrado (usara fallback NTP)");
  } else {
    rtcDisponivel = true;
    uint32_t tsAtual = rtc.now().unixtime() + AJUSTE_TIMESTAMP_UTC;
    if (rtc.lostPower() || tsAtual < TIMESTAMP_MINIMO_VALIDO) {
      rtcPerdeuEnergia = true;
      logConsole("AVISO: RTC sem bateria/hora invalida (aguardando NTP)");
    } else {
      rtcPerdeuEnergia = false;
    }
  }

  if (SENSORES_ADS1220_HABILITADOS && ads.init()) {
    adsDisponivel = true;
    ads.setAvddAvssAsVrefAndCalibrate();
    ads.bypassPGA(true);
    ads.setGain(ADS1220_GAIN_1);
    ads.setDataRate(ADS1220_DR_LVL_0);
    ads.setConversionMode(ADS1220_SINGLE_SHOT);
    char msg[48];
    char vrefStr[12];
    dtostrf(ads.getVRef_V(), 1, 3, vrefStr);
    snprintf(msg, sizeof(msg), "ADS1220 OK (Vref=%sV)", vrefStr);
    logConsole(msg);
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
}

// ---------------- TIMESTAMP, NTP FALLBACK & PLUVIOMETRO ----------------
bool precisaSincronizarNtp() {
  return (!rtcDisponivel && !ntpSincronizado) || rtcPerdeuEnergia;
}

void aplicarTimestampNtp(uint32_t unixUtc) {
  if (unixUtc < TIMESTAMP_MINIMO_VALIDO) return;
  ntpBaseUnixUtc = unixUtc;
  ntpBaseMillis = millis();
  ntpSincronizado = true;
  rtcPerdeuEnergia = false;
  if (rtcDisponivel) {
    // DS3231 armazena hora local UTC-3 (obterTimestamp soma AJUSTE_TIMESTAMP_UTC)
    rtc.adjust(DateTime(unixUtc - AJUSTE_TIMESTAMP_UTC));
    logConsole("RTC ajustado via NTP!");
  } else {
    logConsole("Relogio fallback sincronizado via NTP!");
  }
}

uint32_t obterTimestamp() {
  if (rtcDisponivel && !rtcPerdeuEnergia) {
    return rtc.now().unixtime() + AJUSTE_TIMESTAMP_UTC;
  }
  if (ntpSincronizado) {
    return ntpBaseUnixUtc + ((millis() - ntpBaseMillis) / 1000UL);
  }
  if (rtcDisponivel) {
    return rtc.now().unixtime() + AJUSTE_TIMESTAMP_UTC;
  }
  return millis() / 1000UL;
}

void atualizarPluviometro() {
  int estadoAtual = digitalRead(PIN_PLUVIOMETRO);
  if (estadoAnteriorPluvio == HIGH && estadoAtual == LOW) {
    unsigned long agora = millis();
    if (agora - ultimoPulsoChuvaMs >= DEBOUNCE_PLUVIO_MS) {
      basculadasChuvaTotal++;
      ultimoPulsoChuvaMs = agora;
      char msg[56];
      char mmStr[12];
      dtostrf(basculadasChuvaTotal * MM_POR_BASCULADA, 1, 1, mmStr);
      snprintf(msg, sizeof(msg), "PLUVIO: %lu basc (%s mm)", basculadasChuvaTotal, mmStr);
      logConsole(msg);
    }
  }
  estadoAnteriorPluvio = estadoAtual;
}

void esperarComPluviometro(unsigned long tempoMs) {
  unsigned long inicio = millis();
  while (millis() - inicio < tempoMs) {
    WDT.refresh();
    atualizarPluviometro();
    pollarOTA();
    delay(1);
  }
}

// ---------------- LEITURAS INDIVIDUAIS ----------------
int lerSonda(int pino) {
  unsigned long soma = 0;
  for (int i = 0; i < N_AMOSTRAS_SONDA; i++) {
    soma += analogRead(pino);
    esperarComPluviometro(5);
  }
  return soma / N_AMOSTRAS_SONDA;
}

float calcularUmidade(int leitura, int valorSeco, int valorUmido) {
  float umidade = 100.0f * (leitura - valorSeco) / (float)(valorUmido - valorSeco);
  return constrain(umidade, 0.0f, 100.0f);
}

float converterLinear(float entrada, float inMin, float inMax, float outMin, float outMax) {
  if (inMax == inMin) return outMin;
  float x = constrain(entrada, inMin, inMax);
  return outMin + (x - inMin) * (outMax - outMin) / (inMax - inMin);
}

float lerIrradiancia() {
  float bruto_mV = lerADS1220(ADS1220_MUX_0_1);
  if (isnan(bruto_mV)) return NAN;
  return converterLinear(-bruto_mV, TENSAO_MIN_SENSOR_MV, TENSAO_MAX_SENSOR_MV,
                         IRRADIANCIA_MIN_WM2, IRRADIANCIA_MAX_WM2);
}

float lerVelocidadeVento() {
  float tensao_mV = lerADS1220(ADS1220_MUX_2_AVSS);
  if (isnan(tensao_mV)) return NAN;
  if (tensao_mV < LIMIAR_VENTO_MV) return 0.0f;
  return converterLinear(tensao_mV, TENSAO_MIN_SENSOR_MV, TENSAO_MAX_SENSOR_MV,
                         VENTO_MIN_MS, VENTO_MAX_MS);
}

float lerDirecaoVento() {
  float tensao_mV = lerADS1220(ADS1220_MUX_3_AVSS);
  if (isnan(tensao_mV)) return NAN;
  float graus = converterLinear(tensao_mV, TENSAO_MIN_SENSOR_MV, TENSAO_MAX_SENSOR_MV,
                                DIRECAO_MIN_GRAUS, DIRECAO_MAX_GRAUS);
  return (graus >= 360.0f) ? 0.0f : graus;
}

float lerTemperaturaSuperficial(uint8_t canal) {
  if (!tcaDisponivel) return NAN;
  if (canal == CANAL_MLX_PARCELA_1) {
    if (!mlxSolo1Disponivel || !tcaSelecionar(canal)) return NAN;
    return mlxSolo1.readObjectTempC();
  }
  if (canal == CANAL_MLX_PARCELA_2) {
    if (!mlxSolo2Disponivel || !tcaSelecionar(canal)) return NAN;
    return mlxSolo2.readObjectTempC();
  }
  return NAN;
}

// ---------------- COLETA COMPLETA & ALERTAS ----------------
void atualizarAlertasUmidade(const float umidades[4]) {
  if (!ALERTAS_UMIDADE_HABILITADOS) return;
  for (int i = 0; i < 4; i++) {
    int parcela = (i < 2) ? 1 : 2;
    if (!alertaUmidadeAtivo[i] && umidades[i] < LIMITE_ALERTA_UMIDADE) {
      alertaUmidadeAtivo[i] = true;
      publicarEvento(301 + i, 1, parcela, umidades[i]);
    } else if (alertaUmidadeAtivo[i] && umidades[i] >= LIMITE_RECUPERACAO_UMIDADE) {
      alertaUmidadeAtivo[i] = false;
      publicarEvento(311 + i, 0, parcela, umidades[i]);
    }
  }
}

void coletarLeiturasSensores(float deltaT, DadosSensores& out) {
  for (int i = 0; i < 4; i++) {
    out.umidadeSolo[i] = calcularUmidade(lerSonda(PIN_SONDA[i]), ADC_SECO[i], ADC_UMIDO[i]);
  }

  atualizarPluviometro();
  out.temperaturaAr = dht.readTemperature();
  atualizarPluviometro();
  out.umidadeAr = dht.readHumidity();
  atualizarPluviometro();

  out.temperaturaArValida = !isnan(out.temperaturaAr);
  out.umidadeArValida = !isnan(out.umidadeAr);
  if (!out.temperaturaArValida) out.temperaturaAr = -9999.0f;
  if (!out.umidadeArValida) out.umidadeAr = -9999.0f;

  noInterrupts();
  unsigned long contagem1 = pulsosFluxo1;
  unsigned long contagem2 = pulsosFluxo2;
  pulsosFluxo1 = 0;
  pulsosFluxo2 = 0;
  interrupts();

  atualizarPluviometro();
  out.basculadasChuvaTotal = basculadasChuvaTotal;

  out.vazao1 = (contagem1 / deltaT) / FATOR_FLUXO_1;
  out.vazao2 = (contagem2 / deltaT) / FATOR_FLUXO_2;
  volumeTotal1 += out.vazao1 * (deltaT / 60.0f);
  volumeTotal2 += out.vazao2 * (deltaT / 60.0f);
  out.volumeTotal1 = volumeTotal1;
  out.volumeTotal2 = volumeTotal2;

  out.basculadasChuvaIntervalo = out.basculadasChuvaTotal - basculadasChuvaPublicadas;
  basculadasChuvaPublicadas = out.basculadasChuvaTotal;
  out.chuvaIntervalo = out.basculadasChuvaIntervalo * MM_POR_BASCULADA;
  out.chuvaAcumulada = out.basculadasChuvaTotal * MM_POR_BASCULADA;

  out.velocidadeVento = NAN;
  out.irradiancia = NAN;
  out.direcaoVento = NAN;
  out.tempSolo1 = NAN;
  out.tempSolo2 = NAN;

  if (SENSORES_ADS1220_HABILITADOS && adsDisponivel) {
    out.irradiancia = lerIrradiancia();
    out.velocidadeVento = lerVelocidadeVento();
    out.direcaoVento = lerDirecaoVento();
  }

  if (SENSORES_MLX90614_HABILITADOS && tcaDisponivel) {
    out.tempSolo1 = lerTemperaturaSuperficial(CANAL_MLX_PARCELA_1);
    out.tempSolo2 = lerTemperaturaSuperficial(CANAL_MLX_PARCELA_2);
  }

  out.timestamp = obterTimestamp();
}
