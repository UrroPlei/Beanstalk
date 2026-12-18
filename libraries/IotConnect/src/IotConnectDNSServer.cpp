#include "IotConnectDNSServer.h"

void IotConnectDNS::start(IPAddress ip) {
  _ip = ip;
  _udp.begin(DNS_PORT);
  _running = true;
}

void IotConnectDNS::stop() {
  if (_running) {
    _udp.stop();
    _running = false;
  }
}

void IotConnectDNS::processNextRequest() {
  if (!_running) return;

  int packetSize = _udp.parsePacket();
  if (packetSize <= 0) return;

  uint8_t buffer[512];
  int len = _udp.read(buffer, sizeof(buffer));
  if (len < 12) return; // cabecalho DNS incompleto

  // Monta a resposta reaproveitando a pergunta recebida e anexando
  // um registro do tipo A que aponta sempre para o IP do Access Point.
  uint8_t response[512];
  int copyLen = min(len, (int)sizeof(response) - 16);
  memcpy(response, buffer, copyLen);

  response[2] = 0x81; // QR=1 (resposta), Opcode=0, AA=1
  response[3] = 0x80; // RA=1, RCODE=0 (sem erro)

  response[6] = 0x00; response[7] = 0x01;  // ANCOUNT = 1
  response[8] = 0x00; response[9] = 0x00;  // NSCOUNT = 0
  response[10] = 0x00; response[11] = 0x00; // ARCOUNT = 0

  int pos = copyLen;
  response[pos++] = 0xC0; response[pos++] = 0x0C; // nome: ponteiro p/ pergunta original (offset 12)
  response[pos++] = 0x00; response[pos++] = 0x01; // TYPE = A
  response[pos++] = 0x00; response[pos++] = 0x01; // CLASS = IN
  response[pos++] = 0x00; response[pos++] = 0x00; response[pos++] = 0x00; response[pos++] = 0x00; // TTL = 0
  response[pos++] = 0x00; response[pos++] = 0x04; // RDLENGTH = 4 bytes (IPv4)
  response[pos++] = _ip[0];
  response[pos++] = _ip[1];
  response[pos++] = _ip[2];
  response[pos++] = _ip[3];

  _udp.beginPacket(_udp.remoteIP(), _udp.remotePort());
  _udp.write(response, pos);
  _udp.endPacket();
}
