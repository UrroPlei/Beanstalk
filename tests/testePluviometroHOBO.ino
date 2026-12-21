const int PIN_PLUVIOMETRO = 5;

unsigned long pulsosChuva = 0;
unsigned long ultimoPulso = 0;

const unsigned long DEBOUNCE_PLUVIO = 500;  // ms
const float MM_POR_BASCULADA = 0.2;

int estadoAnterior = HIGH;

void setup() {
  Serial.begin(115200);

  pinMode(PIN_PLUVIOMETRO, INPUT_PULLUP);

  estadoAnterior = digitalRead(PIN_PLUVIOMETRO);

  Serial.println("====================================");
  Serial.println("   TESTE PLUVIOMETRO - 0,2 mm/pulso");
  Serial.println("====================================");
}

void loop() {

  int estadoAtual = digitalRead(PIN_PLUVIOMETRO);

  // Detecta fechamento: HIGH -> LOW
  if (estadoAnterior == HIGH && estadoAtual == LOW) {

    unsigned long agora = millis();

    if (agora - ultimoPulso >= DEBOUNCE_PLUVIO) {

      pulsosChuva++;
      ultimoPulso = agora;

      float chuvaAcumulada =
        pulsosChuva * MM_POR_BASCULADA;

      Serial.println();
      Serial.println(">>>>>>>> BASCULADA DETECTADA <<<<<<<<");

      Serial.print("Basculadas: ");
      Serial.println(pulsosChuva);

      Serial.print("Chuva acumulada: ");
      Serial.print(chuvaAcumulada, 1);
      Serial.println(" mm");

      Serial.println();
    }
  }

  estadoAnterior = estadoAtual;

  delay(5);
}