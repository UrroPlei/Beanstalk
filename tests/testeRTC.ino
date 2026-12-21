#include <Wire.h>
#include <RTClib.h>
#include <Adafruit_MLX90614.h>

// ======================================================
// ENDEREÇOS / CONFIGURAÇÃO
// ======================================================

#define TCA_ADDR 0x70

#define CANAL_MLX1 0
#define CANAL_MLX2 1

RTC_DS3231 rtc;

Adafruit_MLX90614 mlx1;
Adafruit_MLX90614 mlx2;


// ======================================================
// SELECIONA CANAL DO TCA9548A
// ======================================================

bool selecionarCanalTCA(uint8_t canal) {

  if (canal > 7) {
    return false;
  }

  Wire.beginTransmission(TCA_ADDR);

  Wire.write(1 << canal);

  byte erro = Wire.endTransmission();

  delay(50);

  return (erro == 0);
}


// ======================================================
// DESLIGA TODOS OS CANAIS DO TCA
// ======================================================

void desligarCanaisTCA() {

  Wire.beginTransmission(TCA_ADDR);

  Wire.write(0);

  Wire.endTransmission();

  delay(20);
}


// ======================================================
// SETUP
// ======================================================

void setup() {

  Serial.begin(115200);

  while (!Serial) {
    delay(10);
  }

  Serial.println();
  Serial.println("==========================================");
  Serial.println(" TESTE COMPLETO RTC + TCA + 2x GY-906");
  Serial.println("==========================================");

  // Inicializa I2C
  Wire.begin();

  // IMPORTANTE:
  // Os GY-906 funcionaram corretamente a 50 kHz
  Wire.setClock(50000);

  delay(1000);


  // ====================================================
  // RTC
  // ====================================================

  Serial.print("RTC DS3231: ");

  if (!rtc.begin()) {

    Serial.println("FALHA");

  } else {

    Serial.println("OK");
  }


  // ====================================================
  // TCA
  // ====================================================

  Wire.beginTransmission(TCA_ADDR);

  byte erroTCA = Wire.endTransmission();

  Serial.print("TCA9548A: ");

  if (erroTCA == 0) {

    Serial.println("OK");

  } else {

    Serial.println("FALHA");
  }


  // ====================================================
  // GY-906 #1
  // ====================================================

  Serial.print("GY-906 #1 - Canal 0: ");

  if (selecionarCanalTCA(CANAL_MLX1)) {

    if (mlx1.begin()) {

      Serial.println("OK");

    } else {

      Serial.println("FALHA");
    }

  } else {

    Serial.println("FALHA AO SELECIONAR CANAL");
  }


  // ====================================================
  // GY-906 #2
  // ====================================================

  Serial.print("GY-906 #2 - Canal 1: ");

  if (selecionarCanalTCA(CANAL_MLX2)) {

    if (mlx2.begin()) {

      Serial.println("OK");

    } else {

      Serial.println("FALHA");
    }

  } else {

    Serial.println("FALHA AO SELECIONAR CANAL");
  }


  desligarCanaisTCA();

  Serial.println();
  Serial.println("Inicializacao concluida.");
  Serial.println("==========================================");
  Serial.println();
}


// ======================================================
// LOOP
// ======================================================

void loop() {

  // ====================================================
  // LEITURA DO RTC
  // ====================================================

  DateTime agora = rtc.now();


  // ====================================================
  // LEITURA GY-906 #1
  // ====================================================

  float tempAmbiente1 = NAN;
  float tempObjeto1 = NAN;

  if (selecionarCanalTCA(CANAL_MLX1)) {

    tempAmbiente1 = mlx1.readAmbientTempC();
    tempObjeto1   = mlx1.readObjectTempC();
  }


  // ====================================================
  // LEITURA GY-906 #2
  // ====================================================

  float tempAmbiente2 = NAN;
  float tempObjeto2 = NAN;

  if (selecionarCanalTCA(CANAL_MLX2)) {

    tempAmbiente2 = mlx2.readAmbientTempC();
    tempObjeto2   = mlx2.readObjectTempC();
  }


  // Desliga os canais depois das leituras
  desligarCanaisTCA();


  // ====================================================
  // EXIBIÇÃO
  // ====================================================

  Serial.println("------------------------------------------");

  Serial.print("Data/Hora: ");

  if (agora.day() < 10) Serial.print("0");
  Serial.print(agora.day());

  Serial.print("/");

  if (agora.month() < 10) Serial.print("0");
  Serial.print(agora.month());

  Serial.print("/");
  Serial.print(agora.year());

  Serial.print("  ");

  if (agora.hour() < 10) Serial.print("0");
  Serial.print(agora.hour());

  Serial.print(":");

  if (agora.minute() < 10) Serial.print("0");
  Serial.print(agora.minute());

  Serial.print(":");

  if (agora.second() < 10) Serial.print("0");
  Serial.println(agora.second());


  // ----------------------------------------------------
  // SENSOR 1
  // ----------------------------------------------------

  Serial.println();

  Serial.println("GY-906 #1 - Parcela 1");

  Serial.print("  Temperatura ambiente: ");

  if (isnan(tempAmbiente1)) {
    Serial.println("ERRO");
  } else {
    Serial.print(tempAmbiente1, 2);
    Serial.println(" °C");
  }

  Serial.print("  Temperatura objeto:   ");

  if (isnan(tempObjeto1)) {
    Serial.println("ERRO");
  } else {
    Serial.print(tempObjeto1, 2);
    Serial.println(" °C");
  }


  // ----------------------------------------------------
  // SENSOR 2
  // ----------------------------------------------------

  Serial.println();

  Serial.println("GY-906 #2 - Parcela 2");

  Serial.print("  Temperatura ambiente: ");

  if (isnan(tempAmbiente2)) {
    Serial.println("ERRO");
  } else {
    Serial.print(tempAmbiente2, 2);
    Serial.println(" °C");
  }

  Serial.print("  Temperatura objeto:   ");

  if (isnan(tempObjeto2)) {
    Serial.println("ERRO");
  } else {
    Serial.print(tempObjeto2, 2);
    Serial.println(" °C");
  }


  Serial.println("------------------------------------------");
  Serial.println();

  delay(1000);
}