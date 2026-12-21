#include "Monitoramento.h"
#include "../config/Configuracao.h"
#include "Sensores.h"
#include "Irrigacao.h"
#include "Comunicacao.h"

#include <WiFiS3.h>
#include <WDT.h>
#include <string.h>

// ---------------- CONSOLE WEB (PORTA 8080, HTTP BASIC AUTH) ----------------
static WiFiServer webDebug(PORTA_CONSOLE_WEB);
static bool webDebugIniciado = false;
static String bufferLogsWeb = "";
static String tokenBasicEsperado = "";
static unsigned long tempoAnteriorMonitoramento = 0;

// Codificador Base64 leve (sem dependencias externas)
static String codificarBase64(const String& entrada) {
  static const char tabela[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  String saida;
  int val = 0;
  int valb = -6;
  for (size_t i = 0; i < entrada.length(); i++) {
    uint8_t c = (uint8_t)entrada[i];
    val = (val << 8) + c;
    valb += 8;
    while (valb >= 0) {
      saida += tabela[(val >> valb) & 0x3F];
      valb -= 6;
    }
  }
  if (valb > -6) {
    saida += tabela[((val << 8) >> (valb + 8)) & 0x3F];
  }
  while (saida.length() % 4) {
    saida += '=';
  }
  return saida;
}

// Comparacao em tempo constante para evitar timing attacks
static bool comparacaoConstante(const String& a, const String& b) {
  if (a.length() != b.length()) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < a.length(); i++) {
    diff |= ((uint8_t)a[i] ^ (uint8_t)b[i]);
  }
  return diff == 0;
}

// ---------------- LOGS ----------------
void logConsole(const String& msg) {
  Serial.println(msg);
  bufferLogsWeb += msg + "\n";
  if (bufferLogsWeb.length() > TAMANHO_BUFFER_LOGS_WEB) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - TAMANHO_BUFFER_LOGS_WEB);
  }
}

void logConsole(const char* msg) {
  Serial.println(msg);
  bufferLogsWeb += msg;
  bufferLogsWeb += "\n";
  if (bufferLogsWeb.length() > TAMANHO_BUFFER_LOGS_WEB) {
    bufferLogsWeb = bufferLogsWeb.substring(bufferLogsWeb.length() - TAMANHO_BUFFER_LOGS_WEB);
  }
}

void limparLogsWeb() {
  bufferLogsWeb = "--- Limpo ---\n";
}

// ---------------- INICIALIZACAO CONSOLE WEB ----------------
void inicializarConsoleWeb() {
  if (webDebugIniciado) return;

  String credenciais = String(SECRET_WEB_USER) + ":" + String(SECRET_WEB_PASS);
  tokenBasicEsperado = codificarBase64(credenciais);

  webDebug.begin();
  webDebugIniciado = true;
  logConsole("Console Web (Basic Auth) OK: " + obterIpLocal() + ":" + String(PORTA_CONSOLE_WEB));
}

// ---------------- SERVIDOR HTTP AUTENTICADO ----------------
void atenderWebDebug() {
  if (!webDebugIniciado) return;

  WiFiClient client = webDebug.available();
  if (!client) return;

  String requestLine = "";
  bool autenticado = false;
  unsigned long inicio = millis();
  bool primeiraLinha = true;

  while (client.connected() && (millis() - inicio < 1000UL)) {
    WDT.refresh();
    if (!client.available()) continue;
    String linha = client.readStringUntil('\n');
    linha.trim();

    if (primeiraLinha) {
      requestLine = linha;
      primeiraLinha = false;
    } else if (linha.length() == 0) {
      break; // Fim dos cabecalhos HTTP
    } else if (linha.startsWith("Authorization: Basic ") ||
               linha.startsWith("authorization: Basic ")) {
      String tokenRecebido = linha.substring(21);
      tokenRecebido.trim();
      if (tokenBasicEsperado.length() > 0 &&
          comparacaoConstante(tokenRecebido, tokenBasicEsperado)) {
        autenticado = true;
      }
    }
  }

  if (!autenticado) {
    client.println(F("HTTP/1.1 401 Unauthorized"));
    client.println(F("WWW-Authenticate: Basic realm=\"Beanstalk Console\""));
    client.println(F("Content-Type: text/plain; charset=utf-8"));
    client.println(F("Connection: close"));
    client.println();
    client.println(F("401 Unauthorized - Autenticacao obrigatoria."));
    delay(1);
    client.stop();
    return;
  }

  // Verifica se e uma rota de acao (exige POST para evitar acionamento por pre-carregamento GET)
  bool ehPost = requestLine.startsWith("POST ");
  bool ehGet  = requestLine.startsWith("GET ");
  bool rotaAcao = (requestLine.indexOf(" /limpar ") >= 0 || requestLine.indexOf(" /clr ") >= 0 ||
                   requestLine.indexOf(" /v1/on ") >= 0  || requestLine.indexOf(" /v1/off ") >= 0 ||
                   requestLine.indexOf(" /v2/on ") >= 0  || requestLine.indexOf(" /v2/off ") >= 0 ||
                   requestLine.indexOf(" /off ") >= 0);

  if (rotaAcao && !ehPost) {
    client.println(F("HTTP/1.1 405 Method Not Allowed"));
    client.println(F("Allow: POST"));
    client.println(F("Content-Type: text/plain; charset=utf-8"));
    client.println(F("Connection: close"));
    client.println();
    client.println(F("405 Method Not Allowed - Acoes de controle exigem requisicao POST."));
    delay(1);
    client.stop();
    return;
  }

  // Rotas de acao protegidas por HTTP Basic Auth + metodo POST (Post/Redirect/Get)
  if (ehPost && rotaAcao) {
    if (requestLine.indexOf(" /limpar ") >= 0 || requestLine.indexOf(" /clr ") >= 0) {
      limparLogsWeb();
    } else if (requestLine.indexOf(" /v1/on ") >= 0) {
      processarComando("VALVULA,1,ON");
    } else if (requestLine.indexOf(" /v1/off ") >= 0) {
      processarComando("VALVULA,1,OFF");
    } else if (requestLine.indexOf(" /v2/on ") >= 0) {
      processarComando("VALVULA,2,ON");
    } else if (requestLine.indexOf(" /v2/off ") >= 0) {
      processarComando("VALVULA,2,OFF");
    } else if (requestLine.indexOf(" /off ") >= 0) {
      processarComando("VALVULA,TODAS,OFF");
    }

    client.println(F("HTTP/1.1 303 See Other"));
    client.println(F("Location: /"));
    client.println(F("Connection: close"));
    client.println();
    delay(1);
    client.stop();
    return;
  }

  // Rota somente leitura (/status ou /st via GET)
  if (ehGet && (requestLine.indexOf(" /status ") >= 0 || requestLine.indexOf(" /st ") >= 0)) {
    processarComando("STATUS");
  }

  client.println(F("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nRefresh: 3; url=/\r\nConnection: close\r\n"));
  client.println(F("<!DOCTYPE html><html><head><style>"
                   "body{background:#121212;color:#0f6;font-family:monospace}"
                   "form{display:inline;margin-right:4px}"
                   "button{background:#222;color:#fff;border:1px solid #555;padding:4px 8px;cursor:pointer;font-family:monospace}"
                   ".on{color:#0f6;border-color:#0f6}.off{color:#f66;border-color:#f66}.all{color:#ff0;border-color:#ff0}"
                   "</style></head><body>"));
  client.println(F("<h3>Console Seguro - Pe de Feijao</h3><p>"
                   "<a style='color:#fff;margin-right:6px' href='/status'>[STATUS]</a>"
                   "<form method='POST' action='/limpar'><button type='submit'>[LIMPAR]</button></form> | "
                   "<form method='POST' action='/v1/on'><button class='on' type='submit'>[V1 ON]</button></form>"
                   "<form method='POST' action='/v1/off'><button class='off' type='submit'>[V1 OFF]</button></form> | "
                   "<form method='POST' action='/v2/on'><button class='on' type='submit'>[V2 ON]</button></form>"
                   "<form method='POST' action='/v2/off'><button class='off' type='submit'>[V2 OFF]</button></form> | "
                   "<form method='POST' action='/off'><button class='all' type='submit'>[TODAS OFF]</button></form>"
                   "</p><pre>"));
  client.print(bufferLogsWeb);
  client.println(F("</pre></body></html>"));

  delay(1);
  client.stop();
}

// ---------------- SERIAL ----------------
void lerComandosSerial() {
  if (Serial.available() > 0) {
    processarComando(Serial.readStringUntil('\n'));
  }
}

// ---------------- CICLO DE MONITORAMENTO ----------------
void executarCicloMonitoramento() {
  unsigned long tempoAtual = millis();
  if (tempoAtual - tempoAnteriorMonitoramento < INTERVALO_MONITORAMENTO_MS) return;

  float deltaT = (tempoAtual - tempoAnteriorMonitoramento) / 1000.0f;
  tempoAnteriorMonitoramento = tempoAtual;

  DadosSensores dados;
  coletarLeiturasSensores(deltaT, dados);

  atualizarAlertasUmidade(dados.umidadeSolo);
  controleAutomatico1(dados.umidadeSolo[0], dados.umidadeSolo[1]);
  controleAutomatico2(dados.umidadeSolo[2], dados.umidadeSolo[3]);
  verificarFalhaFluxo(dados.vazao1, dados.vazao2);

  publicarTelemetria(dados);
}
