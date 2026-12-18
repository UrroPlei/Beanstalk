#include <IotConnect.h>

IotConnect iot;
unsigned long lastMsg = 0;

// Topicos MQTT
const char* TOPICO_SENSOR = "esp32/sensores";      // publica dados de sensor
const char* TOPICO_COMANDO_LED = "esp32/comando/led";    // recebe comandos para LED
const char* TOPICO_COMANDO_INTERVALO = "esp32/comando/intervalo"; // recebe novo intervalo

// Configuracoes
unsigned long intervaloLeitura = 5000; // 5s por padrao
bool ledAtivo = false;

// Handlers dos comandos
void aoReceberComandoLED(String payload) {
  Serial.print("[Comando LED] Recebido: ");
  Serial.println(payload);

  if (payload == "LIGAR") {
    digitalWrite(LED_BUILTIN, HIGH);
    ledAtivo = true;
    Serial.println("LED ligado!");
  } else if (payload == "DESLIGAR") {
    digitalWrite(LED_BUILTIN, LOW);
    ledAtivo = false;
    Serial.println("LED desligado!");
  } else if (payload == "TOGGLE") {
    ledAtivo = !ledAtivo;
    digitalWrite(LED_BUILTIN, ledAtivo ? HIGH : LOW);
    Serial.print("LED alternado para: ");
    Serial.println(ledAtivo ? "LIGADO" : "DESLIGADO");
  }
}

void aoReceberComandoIntervalo(String payload) {
  Serial.print("[Comando Intervalo] Recebido: ");
  Serial.println(payload);

  unsigned long novoIntervalo = payload.toInt();
  if (novoIntervalo > 0 && novoIntervalo <= 60000) { // validar: entre 1ms e 60s
    intervaloLeitura = novoIntervalo;
    Serial.print("Intervalo de leitura alterado para ");
    Serial.print(novoIntervalo);
    Serial.println(" ms");

    // Publicar confirmacao
    String confirmacao = "{\"intervalo\":" + String(intervaloLeitura) + "}";
    iot.publish(TOPICO_SENSOR, confirmacao.c_str());
  } else {
    Serial.println("Intervalo invalido (minimo 1ms, maximo 60000ms)");
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

  // Inicializar biblioteca (portal de configuracao)
  iot.begin("ArduinoR4-Setup");

  // Registrar handlers de comando
  iot.onCommand(TOPICO_COMANDO_LED, aoReceberComandoLED);
  iot.onCommand(TOPICO_COMANDO_INTERVALO, aoReceberComandoIntervalo);

  Serial.println("Dispositivo pronto!");
  Serial.print("Topico de sensor: ");
  Serial.println(TOPICO_SENSOR);
  Serial.print("Topico de comando (LED): ");
  Serial.println(TOPICO_COMANDO_LED);
  Serial.print("Topico de comando (Intervalo): ");
  Serial.println(TOPICO_COMANDO_INTERVALO);
}

void loop() {
  // Processar conexoes WiFi/MQTT e despachar comandos recebidos
  iot.loop();

  if (!iot.isConnected()) {
    return; // aguardando conexao ou configuracao
  }

  // Publicar dados a cada 'intervaloLeitura' ms
  unsigned long now = millis();
  if (now - lastMsg > intervaloLeitura) {
    lastMsg = now;

    // Simular leitura de sensores
    float temperatura = 25.0 + (random(-50, 50) / 100.0); // 24.5 a 25.5 graus
    float umidade = 60.0 + (random(-100, 100) / 100.0);   // 59.0 a 61.0 %
    int ledStatus = ledAtivo ? 1 : 0;

    // Montar JSON com os dados
    String payload = "{\"temperatura\":" + String(temperatura, 2) +
                     ",\"umidade\":" + String(umidade, 2) +
                     ",\"led\":" + String(ledStatus) +
                     ",\"intervalo\":" + String(intervaloLeitura) + "}";

    Serial.print("Publicando em [");
    Serial.print(TOPICO_SENSOR);
    Serial.print("]: ");
    Serial.println(payload);

    iot.publish(TOPICO_SENSOR, payload.c_str());
  }
}
