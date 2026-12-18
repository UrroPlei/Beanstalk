#include <IotConnect.h>

IotConnect iot;

// Topico que o supervisorio (SCADA) publica ao clicar em um botao.
// Ex: mosquitto_pub -t esp32/comandos -m "LIGAR"
const char* TOPICO_COMANDO = "esp32/comandos";

void aoReceberComando(String payload) {
  Serial.print("Comando recebido: ");
  Serial.println(payload);

  if (payload == "LIGAR") {
    digitalWrite(LED_BUILTIN, HIGH);
  } else if (payload == "DESLIGAR") {
    digitalWrite(LED_BUILTIN, LOW);
  } else {
    Serial.println("Comando desconhecido, ignorando.");
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);

  iot.begin("ArduinoR4-Setup");

  // A partir daqui a biblioteca assina o topico e chama aoReceberComando()
  // automaticamente sempre que uma nova mensagem chegar, inclusive apos
  // quedas de WiFi/MQTT (a reinscricao e feita sozinha).
  iot.onCommand(TOPICO_COMANDO, aoReceberComando);
}

void loop() {
  // iot.loop() processa o portal de configuracao (se ativo) ou mantem
  // WiFi/MQTT conectados e despacha as mensagens recebidas. Nao e
  // necessario nenhum polling manual do broker.
  iot.loop();
}
