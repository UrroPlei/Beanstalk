#ifndef IOTCONNECT_DNSSERVER_H
#define IOTCONNECT_DNSSERVER_H

#include <Arduino.h>
#include <WiFiUdp.h>
#include <IPAddress.h>

// Servidor DNS minimalista: responde QUALQUER consulta com o IP do
// Access Point, fazendo com que os dispositivos que se conectam ao
// portal cativo sejam redirecionados para a pagina de configuracao.
class IotConnectDNS {
  public:
    void start(IPAddress ip);
    void stop();
    void processNextRequest();

  private:
    static const uint16_t DNS_PORT = 53;
    WiFiUDP _udp;
    IPAddress _ip;
    bool _running = false;
};

#endif
