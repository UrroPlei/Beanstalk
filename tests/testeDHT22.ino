/*
  TESTE DHT22
  Arduino UNO R4
  Pino de dados: D4
*/

#include <DHT.h>

// ======================================================
// CONFIGURACAO DHT22
// ======================================================

#define PIN_DHT 4
#define TIPO_DHT DHT22

DHT dht(PIN_DHT, TIPO_DHT);


// ======================================================
// SUBROTINA DE LEITURA DO DHT22
// ======================================================

void testarDHT22() {

  float umidade = dht.readHumidity();
  float temperatura = dht.readTemperature();

  Serial.println();
  Serial.println("======================================");
  Serial.println("        TESTE DO DHT22");
  Serial.println("======================================");

  // Verifica erro de leitura
  if (isnan(umidade) || isnan(temperatura)) {

    Serial.println();
    Serial.println("ERRO: falha na leitura do DHT22!");
    Serial.println("Verifique:");
    Serial.println("- alimentacao");
    Serial.println("- GND");
    Serial.println("- fio de dados no pino D4");
    Serial.println("- resistor pull-up, se necessario");

    return;
  }

  Serial.println();

  Serial.print("Temperatura: ");
  Serial.print(temperatura, 2);
  Serial.println(" °C");

  Serial.print("Umidade relativa: ");
  Serial.print(umidade, 2);
  Serial.println(" %");

  Serial.println("======================================");
}


// ======================================================
// SETUP
// ======================================================

void setup() {

  Serial.begin(115200);

  unsigned long inicio = millis();

  while (!Serial && millis() - inicio < 5000) {
    delay(10);
  }

  Serial.println();
  Serial.println("ARDUINO INICIADO!");

  dht.begin();

  // Dá um pequeno tempo para o sensor estabilizar
  delay(2000);
}


// ======================================================
// LOOP
// ======================================================

void loop() {

  testarDHT22();

  // DHT22 nao deve ser lido rapido demais
  delay(2000);
}
