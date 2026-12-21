#ifndef IOTCONNECT_H
#define IOTCONNECT_H

#include <Arduino.h>
#include <WiFiS3.h>
#include <PubSubClient.h>
#include <EEPROM.h>
#include "IotConnectDNSServer.h"

// Tamanhos maximos dos campos gravados na EEPROM
#define IOTCONNECT_SSID_MAXLEN       33
#define IOTCONNECT_PASS_MAXLEN       65
#define IOTCONNECT_MQTTSRV_MAXLEN    41
#define IOTCONNECT_MQTTTOPIC_MAXLEN  41
#define IOTCONNECT_EEPROM_MAGIC      0x49 // marca que indica config valida gravada

#define IOTCONNECT_MAX_COMMANDS      8 // numero maximo de topicos de comando registrados via onCommand()

typedef void (*IotCommandHandler)(String payload);

struct IotCommandBinding {
  char topic[IOTCONNECT_MQTTTOPIC_MAXLEN];
  IotCommandHandler handler;
};

struct IotConnectConfig {
  uint8_t  magic;
  char     ssid[IOTCONNECT_SSID_MAXLEN];
  char     password[IOTCONNECT_PASS_MAXLEN];
  char     mqttServer[IOTCONNECT_MQTTSRV_MAXLEN];
  uint16_t mqttPort;
  char     mqttTopic[IOTCONNECT_MQTTTOPIC_MAXLEN];
};

class IotConnect {
  public:
    IotConnect();

    // Inicializa a biblioteca. Se ja existir configuracao valida gravada
    // na EEPROM, tenta conectar direto. Caso contrario (ou se a conexao
    // falhar), sobe um Access Point chamado 'apName' com portal cativo
    // para o usuario configurar WiFi e MQTT pelo navegador.
    void begin(const char* apName, const char* apPassword = nullptr);
    void setMqttCredentials(const char* user, const char* pass);

    // Deve ser chamada a cada iteracao do loop() do sketch.
    void loop();

    // true quando ha WiFi + MQTT conectados (fora do modo de configuracao).
    bool isConnected();

    bool publish(const char* topic, const char* payload);
    bool publish(const char* payload); // usa o topico definido no portal

    void setCallback(MQTT_CALLBACK_SIGNATURE);
    bool subscribe(const char* topic);

    // Registra um handler para um topico de comando: a biblioteca assina o
    // topico automaticamente e reassina sozinha sempre que a conexao MQTT
    // cair e voltar. 'handler' recebe o payload recebido ja como String.
    bool onCommand(const char* topic, IotCommandHandler handler);

    // Apaga a configuracao gravada e reinicia o dispositivo em modo portal.
    void resetConfig();

    const char* getMqttTopic();
    bool isInConfigMode();

  private:
    WiFiClient      _wifiClient;
    PubSubClient    _mqttClient;
    IotConnectDNS   _dns;
    WiFiServer*     _webServer;
    IotConnectConfig _config;

    bool _configMode;
    bool _hasValidConfig;
    unsigned long _lastMqttAttempt;
    unsigned long _lastWiFiAttempt;

    uint8_t _wifiFailCount;
    uint8_t _mqttFailCount;
    char _mqttUser[65];
    char _mqttPass[65];

    IotCommandBinding _commands[IOTCONNECT_MAX_COMMANDS];
    uint8_t _commandCount;
    static IotConnect* _instance;

    void _loadConfig();
    void _saveConfig();
    bool _connectWiFi(unsigned long timeoutMs);
    void _startCaptivePortal(const char* apName, const char* apPassword);
    void _reconnectMQTT();
    void _reboot();

    static void _mqttCallbackTrampoline(char* topic, byte* payload, unsigned int length);
    void _dispatchCommand(char* topic, byte* payload, unsigned int length);
    void _resubscribeCommands();

    void _handleWebClient();
    void _sendConfigPage(WiFiClient &client);
    void _applyFormData(const String &body);
    String _getFormValue(const String &body, const String &key);
    String _urlDecode(const String &src);
};

#endif
