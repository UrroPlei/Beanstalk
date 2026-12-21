#include <Wire.h>
#include <Adafruit_MLX90614.h>

#define TCA_ADDR 0x70

Adafruit_MLX90614 mlx1 = Adafruit_MLX90614();
Adafruit_MLX90614 mlx2 = Adafruit_MLX90614();

bool sensor1OK = false;
bool sensor2OK = false;


// ======================================================
// SELECIONAR CANAL DO TCA9548A
// ======================================================

bool selecionarCanal(uint8_t canal) {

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
// TESTAR SE 0x5A RESPONDE
// ======================================================

bool testarMLX() {

  Wire.beginTransmission(0x5A);

  byte erro = Wire.endTransmission();

  return (erro == 0);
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


  Wire.begin();

  // IMPORTANTE:
  // GY-906 funcionou corretamente a 50 kHz
  Wire.setClock(50000);

  delay(1500);


  Serial.println();
  Serial.println("======================================");
  Serial.println(" TESTE 2x GY-906 + TCA9548A");
  Serial.println(" I2C = 50 kHz");
  Serial.println("======================================");
  Serial.println();


  // ====================================================
  // TESTA TCA
  // ====================================================

  Wire.beginTransmission(TCA_ADDR);

  byte erroTCA = Wire.endTransmission();

  if (erroTCA != 0) {

    Serial.println("ERRO: TCA9548A nao encontrado em 0x70!");
    Serial.println("Teste interrompido.");

    while (1) {
      delay(100);
    }
  }


  Serial.println("TCA9548A encontrado em 0x70!");
  Serial.println();


  // ====================================================
  // SENSOR 1 - CANAL 0
  // ====================================================

  Serial.println("--------------------------------------");
  Serial.println("Testando GY-906 #1 - CANAL 0");
  Serial.println("--------------------------------------");


  if (selecionarCanal(0)) {

    Serial.println("Canal 0 selecionado: OK");

    if (testarMLX()) {

      Serial.println("Endereco 0x5A encontrado!");

      if (mlx1.begin()) {

        sensor1OK = true;

        Serial.println("GY-906 #1 inicializado: OK");

      } else {

        Serial.println("ERRO ao inicializar GY-906 #1");
      }

    } else {

      Serial.println("ERRO: nenhum MLX90614 em 0x5A");
    }

  } else {

    Serial.println("ERRO ao selecionar canal 0");
  }


  Serial.println();


  // ====================================================
  // SENSOR 2 - CANAL 1
  // ====================================================

  Serial.println("--------------------------------------");
  Serial.println("Testando GY-906 #2 - CANAL 1");
  Serial.println("--------------------------------------");


  if (selecionarCanal(1)) {

    Serial.println("Canal 1 selecionado: OK");

    if (testarMLX()) {

      Serial.println("Endereco 0x5A encontrado!");

      if (mlx2.begin()) {

        sensor2OK = true;

        Serial.println("GY-906 #2 inicializado: OK");

      } else {

        Serial.println("ERRO ao inicializar GY-906 #2");
      }

    } else {

      Serial.println("ERRO: nenhum MLX90614 em 0x5A");
    }

  } else {

    Serial.println("ERRO ao selecionar canal 1");
  }


  Serial.println();
  Serial.println("======================================");
  Serial.println(" INICIO DAS LEITURAS");
  Serial.println("======================================");
}


// ======================================================
// LOOP
// ======================================================

void loop() {

  Serial.println();


  // ====================================================
  // GY-906 #1
  // ====================================================

  Serial.println("--------------------------------------");
  Serial.println("GY-906 #1 | CANAL 0");


  if (sensor1OK && selecionarCanal(0)) {

    float ambiente1 = mlx1.readAmbientTempC();
    float objeto1   = mlx1.readObjectTempC();

    Serial.print("Temperatura ambiente: ");
    Serial.print(ambiente1, 2);
    Serial.println(" °C");

    Serial.print("Temperatura objeto:   ");
    Serial.print(objeto1, 2);
    Serial.println(" °C");

  } else {

    Serial.println("Sensor indisponivel.");
  }


  // ====================================================
  // GY-906 #2
  // ====================================================

  Serial.println();

  Serial.println("--------------------------------------");
  Serial.println("GY-906 #2 | CANAL 1");


  if (sensor2OK && selecionarCanal(1)) {

    float ambiente2 = mlx2.readAmbientTempC();
    float objeto2   = mlx2.readObjectTempC();

    Serial.print("Temperatura ambiente: ");
    Serial.print(ambiente2, 2);
    Serial.println(" °C");

    Serial.print("Temperatura objeto:   ");
    Serial.print(objeto2, 2);
    Serial.println(" °C");

  } else {

    Serial.println("Sensor indisponivel.");
  }


  Serial.println("--------------------------------------");

  delay(2000);
}