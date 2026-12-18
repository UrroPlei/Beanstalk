#include <IotConnect.h>

IotConnect iot;
unsigned long lastMsg = 0;

void setup() {
  // Nome do Access Point exibido durante a configuracao inicial.
  // Na primeira vez (ou apos iot.resetConfig()), conecte-se a essa rede
  // e um navegador deve abrir automaticamente o portal de configuracao
  // (caso nao abra, acesse o IP mostrado no Serial Monitor).
  iot.begin("ArduinoR4-Setup");
}

void loop() {
  iot.loop();

  if (!iot.isConnected()) {
    return; // ainda conectando, ou aguardando configuracao pelo portal
  }

  unsigned long now = millis();
  if (now - lastMsg > 5000) {
    lastMsg = now;

    float temperatura = 26.3 + (random(-10, 10) / 10.0);
    float umidade     = 50.0 + (random(-20, 20) / 10.0);

    String payload = "{\"temperatura\":" + String(temperatura, 2) +
                     ",\"umidade\":" + String(umidade, 2) + "}";

    Serial.print("Publicando em [");
    Serial.print(iot.getMqttTopic());
    Serial.print("]: ");
    Serial.println(payload);

    iot.publish(payload.c_str());
  }
}
