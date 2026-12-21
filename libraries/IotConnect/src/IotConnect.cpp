#include "IotConnect.h"

IotConnect* IotConnect::_instance = nullptr;

IotConnect::IotConnect() : _mqttClient(_wifiClient) {
  _webServer = nullptr;
  _configMode = false;
  _hasValidConfig = false;
  _lastMqttAttempt = 0;
  _lastWiFiAttempt = 0;
  _wifiFailCount = 0;
  _mqttFailCount = 0;
  _commandCount = 0;
  _mqttUser[0] = '\0';
  _mqttPass[0] = '\0';
  memset(&_config, 0, sizeof(_config));
  _instance = this; // biblioteca assume uma unica instancia de IotConnect por sketch
}

void IotConnect::setMqttCredentials(const char* user, const char* pass) {
  if (user != nullptr) {
    strncpy(_mqttUser, user, sizeof(_mqttUser) - 1);
    _mqttUser[sizeof(_mqttUser) - 1] = '\0';
  } else {
    _mqttUser[0] = '\0';
  }
  if (pass != nullptr) {
    strncpy(_mqttPass, pass, sizeof(_mqttPass) - 1);
    _mqttPass[sizeof(_mqttPass) - 1] = '\0';
  } else {
    _mqttPass[0] = '\0';
  }
}

// ---------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------

void IotConnect::begin(const char* apName, const char* apPassword) {
  Serial.begin(115200);
  // Timeout de 2 s para nao travar o Arduino quando alimentado sem USB conectado
  unsigned long inicioSerial = millis();
  while (!Serial && (millis() - inicioSerial < 2000UL)) {
    delay(10);
  }

  // -------------------------------------------------------------------
  // BUFFER MQTT
  // -------------------------------------------------------------------
  // O PubSubClient possui um buffer limitado por padrão.
  // O payload atual do projeto Pé de Feijão possui aproximadamente
  // 268 bytes e, sem aumentar o buffer, o publish() retorna false.
  //
  // 1024 bytes deixa margem para inclusão futura de novos sensores.
  // -------------------------------------------------------------------
  _mqttClient.setBufferSize(1024);

  _loadConfig();

  if (_hasValidConfig && _connectWiFi(15000)) {
    _configMode = false;
    _wifiFailCount = 0; // resetar contador, conexao bem-sucedida
    _mqttFailCount = 0;
    _mqttClient.setServer(_config.mqttServer, _config.mqttPort);
  } else {
    _startCaptivePortal(apName, apPassword);
  }
}

void IotConnect::loop() {
  if (_configMode) {
    _dns.processNextRequest();
    _handleWebClient();
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    unsigned long now = millis();

    // Tentar reconectar a cada 5 segundos (nao bloqueia)
    if (now - _lastWiFiAttempt > 5000) {
      _lastWiFiAttempt = now;

      WiFi.begin(
        _config.ssid,
        _config.password
      );

      _wifiFailCount++;

      Serial.print("Tentativa WiFi #");
      Serial.print(_wifiFailCount);
      Serial.print(" de 5... ");

      if (_wifiFailCount > 5) {
        Serial.println(
          "limite atingido, reabrindo portal de configuracao."
        );

        _wifiFailCount = 0;
        _mqttFailCount = 0;

        _startCaptivePortal(
          "ArduinoR4-Setup",
          nullptr
        );
      }
    }

    return;
  }

  // WiFi reconectado, resetar contador
  _wifiFailCount = 0;

  if (!_mqttClient.connected()) {
    _reconnectMQTT();
  }

  _mqttClient.loop();
}

bool IotConnect::isConnected() {
  return
    !_configMode &&
    WiFi.status() == WL_CONNECTED &&
    _mqttClient.connected();
}

bool IotConnect::isInConfigMode() {
  return _configMode;
}


// ---------------------------------------------------------------------
// MQTT
// ---------------------------------------------------------------------

bool IotConnect::publish(
  const char* topic,
  const char* payload
) {

  if (!isConnected()) {
    return false;
  }

  return _mqttClient.publish(
    topic,
    payload
  );
}


bool IotConnect::publish(
  const char* payload
) {

  return publish(
    _config.mqttTopic,
    payload
  );
}


void IotConnect::setCallback(
  MQTT_CALLBACK_SIGNATURE
) {

  _mqttClient.setCallback(
    callback
  );
}


bool IotConnect::subscribe(
  const char* topic
) {

  return _mqttClient.subscribe(
    topic
  );
}


bool IotConnect::onCommand(
  const char* topic,
  IotCommandHandler handler
) {

  if (
    topic == nullptr ||
    handler == nullptr
  ) {
    return false;
  }

  if (
    _commandCount >=
    IOTCONNECT_MAX_COMMANDS
  ) {

    Serial.println(
      "IotConnect: limite de topicos de comando atingido (IOTCONNECT_MAX_COMMANDS)."
    );

    return false;
  }

  strncpy(
    _commands[_commandCount].topic,
    topic,
    IOTCONNECT_MQTTTOPIC_MAXLEN - 1
  );

  _commands[_commandCount]
    .topic[
      IOTCONNECT_MQTTTOPIC_MAXLEN - 1
    ] = '\0';

  _commands[_commandCount]
    .handler = handler;

  _commandCount++;

  _mqttClient.setCallback(
    _mqttCallbackTrampoline
  );

  if (_mqttClient.connected()) {
    _mqttClient.subscribe(topic);
  }

  return true;
}


void IotConnect::_mqttCallbackTrampoline(
  char* topic,
  byte* payload,
  unsigned int length
) {

  if (_instance != nullptr) {

    _instance->_dispatchCommand(
      topic,
      payload,
      length
    );
  }
}


void IotConnect::_dispatchCommand(
  char* topic,
  byte* payload,
  unsigned int length
) {

  String value;

  value.reserve(length);

  for (
    unsigned int i = 0;
    i < length;
    i++
  ) {

    value += (char)payload[i];
  }

  for (
    uint8_t i = 0;
    i < _commandCount;
    i++
  ) {

    if (
      strcmp(
        _commands[i].topic,
        topic
      ) == 0
    ) {

      _commands[i]
        .handler(value);

      return;
    }
  }
}


void IotConnect::_resubscribeCommands() {

  for (
    uint8_t i = 0;
    i < _commandCount;
    i++
  ) {

    _mqttClient.subscribe(
      _commands[i].topic
    );
  }
}


const char* IotConnect::getMqttTopic() {
  return _config.mqttTopic;
}


void IotConnect::_reconnectMQTT() {

  if (
    millis() - _lastMqttAttempt
    < 5000
  ) {
    return;
  }

  _lastMqttAttempt = millis();

  Serial.print(
    "Conectando ao broker MQTT (tentativa "
  );

  Serial.print(
    _mqttFailCount + 1
  );

  Serial.print(
    " de 5)..."
  );

  String clientId =
    "IotConnect-" +
    String(
      random(0xffff),
      HEX
    );

  bool conectado = (_mqttUser[0] != '\0')
    ? _mqttClient.connect(clientId.c_str(), _mqttUser, _mqttPass)
    : _mqttClient.connect(clientId.c_str());

  if (conectado) {

    Serial.println(
      " conectado!"
    );

    // resetar contador de falhas
    _mqttFailCount = 0;

    // Reassina todos os tópicos
    // de comando registrados
    _resubscribeCommands();
  }
  else {

    _mqttFailCount++;

    Serial.print(
      " falhou, rc="
    );

    Serial.println(
      _mqttClient.state()
    );

    if (
      _mqttFailCount > 5
    ) {

      Serial.println(
        "Limite de tentativas MQTT atingido, reabrindo portal de configuracao."
      );

      _mqttFailCount = 0;
      _wifiFailCount = 0;

      _startCaptivePortal(
        "ArduinoR4-Setup",
        nullptr
      );
    }
  }
}


// ---------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------

bool IotConnect::_connectWiFi(
  unsigned long timeoutMs
) {

  Serial.print(
    "Conectando-se a "
  );

  Serial.println(
    _config.ssid
  );

  WiFi.begin(
    _config.ssid,
    _config.password
  );

  unsigned long start =
    millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - start < timeoutMs
  ) {

    delay(500);

    Serial.print(".");
  }

  Serial.println();

  if (
    WiFi.status() ==
    WL_CONNECTED
  ) {

    Serial.print(
      "WiFi conectado! IP: "
    );

    Serial.println(
      WiFi.localIP()
    );

    return true;
  }

  Serial.println(
    "Falha ao conectar ao WiFi."
  );

  return false;
}


// ---------------------------------------------------------------------
// EEPROM
// ---------------------------------------------------------------------

void IotConnect::_loadConfig() {

  EEPROM.get(
    0,
    _config
  );

  _hasValidConfig =
    (
      _config.magic ==
      IOTCONNECT_EEPROM_MAGIC
    );

  if (!_hasValidConfig) {

    memset(
      &_config,
      0,
      sizeof(_config)
    );
  }
}


void IotConnect::_saveConfig() {

  _config.magic =
    IOTCONNECT_EEPROM_MAGIC;

  EEPROM.put(
    0,
    _config
  );
}


void IotConnect::resetConfig() {

  IotConnectConfig empty;

  memset(
    &empty,
    0,
    sizeof(empty)
  );

  EEPROM.put(
    0,
    empty
  );

  _reboot();
}


void IotConnect::_reboot() {

  Serial.println(
    "Reiniciando..."
  );

  delay(200);

  // Reset do núcleo ARM Cortex-M4
  // Renesas RA4M1 / UNO R4
  NVIC_SystemReset();
}


// ---------------------------------------------------------------------
// Portal cativo (Access Point + DNS + HTTP)
// ---------------------------------------------------------------------

void IotConnect::_startCaptivePortal(
  const char* apName,
  const char* apPassword
) {

  _configMode = true;

  Serial.println(
    "Nenhuma configuracao valida encontrada. Iniciando portal de configuracao..."
  );

  int status;

  if (
    apPassword != nullptr &&
    strlen(apPassword) >= 8
  ) {

    status = WiFi.beginAP(
      apName,
      apPassword
    );
  }
  else {

    status =
      WiFi.beginAP(
        apName
      );
  }

  if (
    status !=
    WL_AP_LISTENING
  ) {

    Serial.println(
      "Falha ao iniciar o Access Point."
    );

    return;
  }

  // Aguarda o AP estabilizar
  delay(1000);

  IPAddress apIP =
    WiFi.localIP();

  Serial.println(
    "======================================================"
  );

  Serial.print(
    "Access Point ativo: "
  );

  Serial.println(
    apName
  );

  Serial.print(
    "Conecte-se a essa rede e acesse: http://"
  );

  Serial.println(
    apIP
  );

  Serial.println(
    "======================================================"
  );

  _dns.start(apIP);

  _webServer =
    new WiFiServer(80);

  _webServer->begin();
}


void IotConnect::_handleWebClient() {

  if (
    _webServer == nullptr
  ) {
    return;
  }

  WiFiClient client =
    _webServer->available();

  if (!client) {
    return;
  }

  String requestLine = "";
  String method = "";
  String path = "";

  int contentLength = 0;

  bool headersDone = false;

  unsigned long start =
    millis();

  while (
    client.connected() &&
    millis() - start < 3000
  ) {

    if (
      client.available()
    ) {

      String line =
        client.readStringUntil('\n');

      line.trim();

      if (
        requestLine.length() == 0
      ) {

        requestLine = line;

        int sp1 =
          requestLine.indexOf(' ');

        int sp2 =
          requestLine.indexOf(
            ' ',
            sp1 + 1
          );

        if (
          sp1 > 0 &&
          sp2 > sp1
        ) {

          method =
            requestLine.substring(
              0,
              sp1
            );

          path =
            requestLine.substring(
              sp1 + 1,
              sp2
            );
        }
      }

      else if (
        line.startsWith(
          "Content-Length:"
        )
      ) {

        contentLength =
          line.substring(16)
              .toInt();
      }

      else if (
        line.length() == 0
      ) {

        headersDone = true;

        break;
      }
    }
  }


  String body = "";

  if (
    headersDone &&
    contentLength > 0
  ) {

    start = millis();

    while (
      (int)body.length()
          < contentLength &&
      millis() - start < 3000
    ) {

      if (
        client.available()
      ) {

        body +=
          (char)client.read();
      }
    }
  }


  if (
    method == "POST" &&
    path == "/save"
  ) {

    _applyFormData(body);

    _saveConfig();

    client.println(
      "HTTP/1.1 200 OK"
    );

    client.println(
      "Content-Type: text/html; charset=utf-8"
    );

    client.println(
      "Connection: close"
    );

    client.println();

    client.println(
      "<!DOCTYPE html><html><head><meta charset='utf-8'></head>"
      "<body><h2>Configuracao salva!</h2>"
      "<p>O dispositivo vai reiniciar e se conectar a rede configurada.</p>"
      "</body></html>"
    );

    client.flush();

    delay(500);

    client.stop();

    delay(500);

    _reboot();

    return;
  }


  // Qualquer outra rota
  // recebe o formulário
  // de configuração

  _sendConfigPage(client);

  delay(10);

  client.stop();
}


void IotConnect::_sendConfigPage(
  WiFiClient &client
) {

  String html =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>";

  html +=
    "<meta name='viewport' content='width=device-width, initial-scale=1'>";

  html +=
    "<title>Configuracao do Dispositivo</title></head><body>";

  html +=
    "<h2>Configuracao do Dispositivo</h2>";

  html +=
    "<form method='POST' action='/save'>";


  // ----------------------------------------------------
  // Redes WiFi encontradas
  // ----------------------------------------------------

  html +=
    "<label>Rede WiFi encontrada:</label><br>";

  html +=
    "<select onchange=\"document.getElementById('ssid').value=this.value\">";

  html +=
    "<option value=''>-- selecione (opcional) --</option>";


  int n =
    WiFi.scanNetworks();


  for (
    int i = 0;
    i < n;
    i++
  ) {

    String ssidFound =
      WiFi.SSID(i);

    html +=
      "<option value='" +
      ssidFound +
      "'>" +
      ssidFound +
      "</option>";
  }


  html +=
    "</select><br><br>";


  // ----------------------------------------------------
  // SSID
  // ----------------------------------------------------

  html +=
    "<label>SSID:</label><br>"
    "<input type='text' "
    "id='ssid' "
    "name='ssid' "
    "placeholder='Nome da rede WiFi' "
    "required>"
    "<br><br>";


  // ----------------------------------------------------
  // Senha WiFi
  // ----------------------------------------------------

  html +=
    "<label>Senha WiFi:</label><br>"
    "<input type='password' "
    "name='password'>"
    "<br><br>";


  // ----------------------------------------------------
  // Servidor MQTT
  // ----------------------------------------------------

  html +=
    "<label>Servidor MQTT (IP):</label><br>"
    "<input type='text' "
    "name='mqtt_server' "
    "placeholder='192.168.1.12' "
    "required>"
    "<br><br>";


  // ----------------------------------------------------
  // Porta MQTT
  // ----------------------------------------------------

  html +=
    "<label>Porta MQTT:</label><br>"
    "<input type='number' "
    "name='mqtt_port' "
    "value='1883' "
    "required>"
    "<br><br>";


  // ----------------------------------------------------
  // Tópico MQTT
  // ----------------------------------------------------

  html +=
    "<label>Topico MQTT:</label><br>"
    "<input type='text' "
    "name='mqtt_topic' "
    "placeholder='esp32/sensores' "
    "required>"
    "<br><br>";


  html +=
    "<input type='submit' value='Salvar e conectar'>";

  html +=
    "</form></body></html>";


  // ----------------------------------------------------
  // Resposta HTTP
  // ----------------------------------------------------

  client.println(
    "HTTP/1.1 200 OK"
  );

  client.println(
    "Content-Type: text/html; charset=utf-8"
  );

  client.print(
    "Content-Length: "
  );

  client.println(
    html.length()
  );

  client.println(
    "Connection: close"
  );

  client.println();

  client.print(html);
}


void IotConnect::_applyFormData(
  const String &body
) {

  String ssid =
    _getFormValue(
      body,
      "ssid"
    );

  String pass =
    _getFormValue(
      body,
      "password"
    );

  String mqttServer =
    _getFormValue(
      body,
      "mqtt_server"
    );

  String mqttPort =
    _getFormValue(
      body,
      "mqtt_port"
    );

  String mqttTopic =
    _getFormValue(
      body,
      "mqtt_topic"
    );


  memset(
    &_config,
    0,
    sizeof(_config)
  );


  ssid.toCharArray(
    _config.ssid,
    IOTCONNECT_SSID_MAXLEN
  );


  pass.toCharArray(
    _config.password,
    IOTCONNECT_PASS_MAXLEN
  );


  mqttServer.toCharArray(
    _config.mqttServer,
    IOTCONNECT_MQTTSRV_MAXLEN
  );


  _config.mqttPort =
    mqttPort.length() > 0
      ? (uint16_t)mqttPort.toInt()
      : 1883;


  mqttTopic.toCharArray(
    _config.mqttTopic,
    IOTCONNECT_MQTTTOPIC_MAXLEN
  );
}


String IotConnect::_getFormValue(
  const String &body,
  const String &key
) {

  String search =
    key + "=";

  int start =
    body.indexOf(search);

  if (
    start == -1
  ) {
    return "";
  }

  start +=
    search.length();

  int end =
    body.indexOf(
      '&',
      start
    );

  if (
    end == -1
  ) {

    end =
      body.length();
  }

  return _urlDecode(
    body.substring(
      start,
      end
    )
  );
}


String IotConnect::_urlDecode(
  const String &src
) {

  String decoded = "";

  char temp[3] = {0};

  for (
    unsigned int i = 0;
    i < src.length();
    i++
  ) {

    char c =
      src[i];

    if (
      c == '+'
    ) {

      decoded += ' ';
    }

    else if (
      c == '%' &&
      i + 2 < src.length()
    ) {

      temp[0] =
        src[i + 1];

      temp[1] =
        src[i + 2];

      decoded +=
        (char)strtol(
          temp,
          NULL,
          16
        );

      i += 2;
    }

    else {

      decoded += c;
    }
  }

  return decoded;
}