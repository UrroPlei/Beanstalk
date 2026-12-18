# IotConnect

Biblioteca Arduino para o **UNO R4 WiFi** que resolve dois problemas comuns em projetos de IoT com MQTT:

1. Elimina a necessidade de escrever SSID, senha de WiFi, IP do broker MQTT e tópico diretamente no código-fonte do sketch.
2. Simplifica a conexão WiFi + MQTT e o envio de mensagens para poucas chamadas de método.

Ela faz isso implementando um **portal cativo** (captive portal): na primeira vez que o dispositivo liga (ou depois de um reset de configuração), ele mesmo cria uma rede WiFi e serve uma página de configuração no navegador, exatamente como o processo de configuração de um roteador doméstico ou de uma smart TV.

---

## Sumário

- [Por que ela existe](#por-que-ela-existe)
- [Como funciona por dentro](#como-funciona-por-dentro)
- [Instalação](#instalação)
- [Uso básico](#uso-básico)
- [Recebendo comandos MQTT (assinatura/subscribe)](#recebendo-comandos-mqtt-assinaturasubscribe)
- [Referência da API](#referência-da-api)
- [Passo a passo do portal de configuração](#passo-a-passo-do-portal-de-configuração)
- [Onde os dados ficam salvos](#onde-os-dados-ficam-salvos)
- [Reconfigurar ou trocar de rede](#reconfigurar-ou-trocar-de-rede)
- [Limitações conhecidas](#limitações-conhecidas)
- [Estrutura de arquivos da biblioteca](#estrutura-de-arquivos-da-biblioteca)
- [Solução de problemas](#solução-de-problemas)

---

## Por que ela existe

Um sketch típico de sensor MQTT costuma ter isso no topo do arquivo:

```cpp
const char* ssid     = "MinhaRede";
const char* password = "minhasenha123";
const char* mqtt_server = "192.168.1.12";
```

Isso é um problema em dois cenários:

- **Compartilhar/versionar o código** (ex: subir num repositório Git) expõe a senha da rede.
- **Levar o dispositivo para outro lugar** (outra casa, outra rede WiFi) exige reabrir a IDE, editar o código e regravar a placa.

Com o `IotConnect`, nenhuma dessas informações existe no `.ino`. Elas são fornecidas pelo usuário final através de um formulário web na primeira configuração, e ficam gravadas na memória não volátil (EEPROM) do próprio Arduino.

## Como funciona por dentro

O UNO R4 WiFi usa o módulo ESP32-S3 como coprocessor de rede, exposto pela biblioteca `WiFiS3`. O `IotConnect` combina três peças construídas sobre essa base:

1. **`WiFi.beginAP()`** — em vez de conectar a uma rede existente, o Arduino cria a própria rede (Access Point), sem senha por padrão.
2. **Um mini servidor DNS "trap-all"** (`IotConnectDNSServer.h/.cpp`) — escuta na porta UDP 53 e responde **qualquer** consulta de nome de domínio com o próprio IP do Arduino. É esse truque que faz o celular ou notebook, ao se conectar ao Access Point, abrir sozinho a tela de "Fazer login na rede" (o sistema operacional tenta acessar uma URL de teste, cai no nosso DNS, e é redirecionado para nós).
3. **Um mini servidor HTTP** feito com `WiFiServer` puro (sem biblioteca de rotas) — responde a qualquer caminho (`/`, `/generate_204`, `/hotspot-detect.html`, etc.) com o formulário HTML de configuração, e trata especificamente `POST /save` para gravar os dados enviados.

Fluxo completo de `begin()`:

```
begin(apName)
   │
   ├─ Le a EEPROM (_loadConfig)
   │
   ├─ Configuração válida encontrada?
   │     │
   │     ├─ SIM ─► tenta WiFi.begin(ssid, senha) por até 15s
   │     │            │
   │     │            ├─ conectou ─► modo normal: MQTT configurado, pronto para publish()
   │     │            └─ falhou   ─► cai para o portal cativo (abaixo)
   │     │
   │     └─ NÃO ─► inicia portal cativo:
   │                  WiFi.beginAP(apName)
   │                  IotConnectDNS.start(IP do AP)
   │                  WiFiServer(80).begin()
   │
   └─ (dispositivo fica em "modo configuração" até o usuário salvar o formulário)
```

Depois que o formulário é salvo, os dados vão para a EEPROM e o Arduino chama `NVIC_SystemReset()` (reset por software do núcleo ARM Cortex-M4 do UNO R4) para reiniciar já em modo normal, com a nova configuração.

Durante o funcionamento normal, `loop()` mantém a conexão MQTT viva, reconectando automaticamente (a cada 5s) se ela cair, e chama `mqttClient.loop()` para processar mensagens.

## Instalação

1. Copie a pasta `IotConnect` para `Documentos\Arduino\libraries\` (Windows) — ou, na IDE, use **Sketch → Incluir Biblioteca → Adicionar biblioteca .ZIP...** apontando para essa pasta compactada.
2. Instale a dependência **PubSubClient** pelo Gerenciador de Bibliotecas da IDE (Ferramentas → Gerenciar Bibliotecas → busque "PubSubClient" de Nick O'Leary).
3. Selecione a placa **Arduino UNO R4 WiFi** em Ferramentas → Placa.

## Uso básico

```cpp
#include <IotConnect.h>

IotConnect iot;
unsigned long lastMsg = 0;

void setup() {
  // "ArduinoR4-Setup" é o nome da rede WiFi que o Arduino cria
  // caso ainda não tenha sido configurado.
  iot.begin("ArduinoR4-Setup");
}

void loop() {
  iot.loop();

  if (!iot.isConnected()) {
    return; // ainda conectando, ou aguardando configuração pelo portal
  }

  unsigned long now = millis();
  if (now - lastMsg > 5000) {
    lastMsg = now;

    float temperatura = 26.3 + (random(-10, 10) / 10.0);
    String payload = "{\"temperatura\":" + String(temperatura, 2) + "}";

    iot.publish(payload.c_str()); // publica no tópico definido no portal
  }
}
```

Não há nenhuma referência a SSID, senha ou IP de broker neste código — tudo isso é preenchido pelo usuário na primeira configuração.

Um exemplo equivalente e mais comentado está em [`examples/PublicarSensores/PublicarSensores.ino`](examples/PublicarSensores/PublicarSensores.ino).

## Recebendo comandos MQTT (assinatura/subscribe)

Além de publicar dados, a biblioteca também permite que o Arduino **fique escutando o broker** e reaja quando uma mensagem chegar — por exemplo, um supervisório (SCADA) que publica um comando em um tópico MQTT ao clicar em um botão na tela.

Use `onCommand(topico, funcao)` para registrar um tópico e a função que deve tratá-lo:

```cpp
#include <IotConnect.h>

IotConnect iot;
const char* TOPICO_COMANDO = "esp32/comandos";

void aoReceberComando(String payload) {
  if (payload == "LIGAR") {
    digitalWrite(LED_BUILTIN, HIGH);
  } else if (payload == "DESLIGAR") {
    digitalWrite(LED_BUILTIN, LOW);
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  iot.begin("ArduinoR4-Setup");
  iot.onCommand(TOPICO_COMANDO, aoReceberComando);
}

void loop() {
  iot.loop(); // processa as mensagens recebidas automaticamente
}
```

Não é necessário nenhum polling manual: `iot.loop()` já mantém a conexão MQTT viva e chama `aoReceberComando()` sozinho assim que uma mensagem chega no tópico assinado. A biblioteca também **reassina o tópico automaticamente** sempre que a conexão cair e for restabelecida (uma pegadinha comum do `PubSubClient`, que esquece assinaturas a cada reconexão).

É possível registrar até `IOTCONNECT_MAX_COMMANDS` (8 por padrão) tópicos diferentes, cada um com seu próprio handler, chamando `onCommand()` várias vezes com tópicos distintos.

Diferente do tópico de publicação (definido no portal cativo), os tópicos de comando são definidos em código no próprio sketch — veja [`examples/ReceberComandos/ReceberComandos.ino`](examples/ReceberComandos/ReceberComandos.ino) para um exemplo isolado.

Para um cenário mais realista onde o dispositivo **publica sensores E recebe comandos ao mesmo tempo**, veja [`examples/SensorComComandos/SensorComComandos.ino`](examples/SensorComComandos/SensorComComandos.ino) — um sensor que publica dados continuamente, mas também fica escutando tópicos para ligar/desligar um LED ou alterar o intervalo de leitura via comando remoto.

## Referência da API

| Método | Descrição |
|---|---|
| `void begin(const char* apName, const char* apPassword = nullptr)` | Inicializa a biblioteca. Chame uma vez em `setup()`. `apName` é o nome do Access Point de configuração. `apPassword` é opcional (mínimo 8 caracteres); se omitido, o AP fica aberto, sem senha. |
| `void loop()` | Deve ser chamada em todo `loop()` do sketch. Processa DNS/HTTP do portal (quando em modo configuração) ou mantém WiFi/MQTT conectados (modo normal). |
| `bool isConnected()` | Retorna `true` quando WiFi e MQTT estão conectados e o dispositivo **não** está em modo de configuração. Use para decidir se pode publicar. |
| `bool isInConfigMode()` | Retorna `true` enquanto o portal cativo está ativo, aguardando o usuário preencher o formulário. |
| `bool publish(const char* topic, const char* payload)` | Publica `payload` em um tópico MQTT específico. Retorna `false` se não estiver conectado. |
| `bool publish(const char* payload)` | Publica no tópico que foi definido pelo usuário no formulário do portal (`getMqttTopic()`). |
| `bool subscribe(const char* topic)` | Assina um tópico MQTT manualmente (equivalente a `PubSubClient::subscribe`). Uso avançado — não participa do auto-resubscribe; prefira `onCommand()`. |
| `void setCallback(MQTT_CALLBACK_SIGNATURE)` | Define a função crua chamada quando uma mensagem chega em qualquer tópico assinado (mesma assinatura do `PubSubClient`: `void callback(char* topic, byte* payload, unsigned int length)`). Uso avançado — se você usa `onCommand()`, não chame este método, pois ele substituiria o despachante interno. |
| `bool onCommand(const char* topic, void (*handler)(String payload))` | Registra um handler para um tópico de comando. A biblioteca assina o tópico automaticamente e reassina sozinha após qualquer reconexão MQTT. Até `IOTCONNECT_MAX_COMMANDS` (8) tópicos podem ser registrados. Veja [Recebendo comandos MQTT](#recebendo-comandos-mqtt-assinaturasubscribe). |
| `const char* getMqttTopic()` | Retorna o tópico MQTT configurado no portal. |
| `void resetConfig()` | Apaga a configuração salva na EEPROM e reinicia o dispositivo, que volta a abrir o portal cativo no próximo boot. |

## Resiliência e recuperação automática

A biblioteca monitora falhas de conexão e abre o portal cativo automaticamente em dois cenários:

1. **WiFi**: Se a rede configurada não estiver disponível, a biblioteca tenta reconectar a cada 5 segundos (sem bloquear o `loop()`). Após **5 tentativas falhadas**, o portal cativo reabre automaticamente para reconfigração.
2. **MQTT**: Se o broker não responder ou a conexão cair, tenta reconectar a cada 5 segundos. Após **5 tentativas falhadas**, o portal cativo reabre para reconfigração.

Esse comportamento é útil em cenários reais onde a rede pode ficar indisponível ou o broker está fora do ar — não é preciso intervir manualmente, o dispositivo abre o portal para que você reconfigure quando necessário.

Os contadores são resetados sempre que a conexão é estabelecida com sucesso, então uma falha ocasional (rede cai por 1 segundo) não dispara o portal.

## Passo a passo do portal de configuração

1. Ligue o Arduino pela primeira vez (ou após `resetConfig()`, ou após 5 falhas consecutivas de WiFi/MQTT).
2. No celular ou notebook, procure pela rede WiFi com o nome passado em `begin("...")` (ex: `ArduinoR4-Setup`) e conecte-se a ela.
3. O sistema operacional normalmente detecta o portal cativo sozinho e abre uma página de login automaticamente. Se isso não acontecer, abra o navegador e acesse o IP mostrado no Serial Monitor (tipicamente `192.168.4.1`).
4. Preencha o formulário:
   - **Rede WiFi encontrada**: uma lista de redes próximas é escaneada e pode ser selecionada para preencher o campo SSID automaticamente (opcional).
   - **SSID**: nome da rede WiFi de destino (a rede real, com internet).
   - **Senha WiFi**: senha dessa rede.
   - **Servidor MQTT (IP)**: IP do broker Mosquitto/MQTT (ex: o IP do seu computador na rede local).
   - **Porta MQTT**: normalmente `1883`.
   - **Tópico MQTT**: tópico onde as mensagens serão publicadas (ex: `esp32/sensores`).
5. Clique em **Salvar e conectar**. O Arduino grava os dados na EEPROM e reinicia sozinho.
6. Depois do reinício, ele conecta direto na rede configurada e começa a publicar — sem precisar do portal novamente, mesmo após desligar e ligar.

## Onde os dados ficam salvos

Os dados do formulário são gravados na **EEPROM emulada** do UNO R4 (memória flash reservada para esse fim, que sobrevive a quedas de energia e resets). A estrutura salva é:

```cpp
struct IotConnectConfig {
  uint8_t  magic;        // marcador que indica se já existe config válida
  char     ssid[33];
  char     password[65];
  char     mqttServer[41];
  uint16_t mqttPort;
  char     mqttTopic[41];
};
```

No próximo `begin()`, a biblioteca lê esses dados e só considera a configuração válida se o byte `magic` bater com o valor esperado — isso evita tentar conectar com "lixo" de memória em uma placa nova.

## Reconfigurar ou trocar de rede

Para forçar o portal de configuração a aparecer de novo (por exemplo, ao levar o dispositivo para outra rede WiFi), chame:

```cpp
iot.resetConfig();
```

Isso apaga os dados salvos e reinicia o Arduino, que volta a criar o Access Point de configuração. Uma forma prática de expor isso ao usuário final é ligar essa chamada a um botão físico (lendo um pino digital em `loop()`), mas isso não faz parte do escopo padrão da biblioteca.

## Limitações conhecidas

- O Access Point de configuração, por padrão, fica **sem senha** (aberto). Passe `apPassword` (mínimo 8 caracteres) em `begin()` se quiser protegê-lo.
- `WiFi.scanNetworks()` durante o modo AP depende do módulo de rede do UNO R4 conseguir escanear e hospedar o AP ao mesmo tempo; em alguns casos a lista pode vir vazia — por isso o formulário sempre tem também um campo de texto manual para o SSID.
- O servidor HTTP do portal é minimalista (não é um framework de rotas completo): ele lê a linha de requisição e o cabeçalho `Content-Length`, e trata apenas duas rotas de fato (`GET` genérico → formulário, `POST /save` → grava configuração). Isso é suficiente para o propósito do portal, mas não deve ser usado como um servidor web genérico.
- Não há criptografia/hash na senha WiFi gravada na EEPROM — ela fica em texto plano na memória do dispositivo, como a maioria das implementações de portal cativo (WiFiManager, ESPTouch, etc.).
- A biblioteca assume **uma única instância de `IotConnect` por sketch** (internamente usa um ponteiro estático para repassar o callback do `PubSubClient`, que exige uma função livre, para o handler certo registrado via `onCommand()`). Isso já é o padrão usado em todos os exemplos.
- `onCommand()` faz correspondência exata de tópico (sem wildcards `+`/`#` do MQTT). Se precisar de wildcards, use `subscribe()` + `setCallback()` manualmente.
- O payload recebido é limitado pelo tamanho de pacote padrão do `PubSubClient` (`MQTT_MAX_PACKET_SIZE`, 256 bytes). Para mensagens maiores, defina `#define MQTT_MAX_PACKET_SIZE 512` (ou outro valor) **antes** do `#include <IotConnect.h>` no seu sketch.

## Estrutura de arquivos da biblioteca

```
IotConnect/
├── library.properties          metadados da biblioteca (nome, versão, dependências)
├── keywords.txt                destaque de sintaxe na IDE do Arduino
├── README.md                   este arquivo
├── src/
│   ├── IotConnect.h/.cpp       classe principal (WiFi, MQTT, EEPROM, portal, comandos)
│   └── IotConnectDNSServer.h/.cpp   servidor DNS "trap-all" do captive portal
└── examples/
    ├── PublicarSensores/
    │   └── PublicarSensores.ino           apenas envia dados de sensor
    ├── ReceberComandos/
    │   └── ReceberComandos.ino            apenas recebe e reage a comandos
    └── SensorComComandos/
        └── SensorComComandos.ino          combina publicacao + recepcao de comandos
```

## Solução de problemas

**O celular não abre a tela de configuração sozinho.**
Abra o navegador manualmente e acesse o IP mostrado no Serial Monitor (geralmente algo como `192.168.4.1`). Alguns sistemas operacionais (principalmente iOS/Android mais recentes) têm detecção de portal cativo mais rígida.

**Salvei a configuração, mas o dispositivo não conecta depois de reiniciar.**
Confirme que o SSID e a senha foram digitados corretamente no formulário (não há como revisar/corrigir depois de enviado, apenas via `resetConfig()` e refazendo o processo). Depois de 15s tentando, se falhar, o portal volta a abrir automaticamente.

**Preciso trocar só o IP do broker MQTT, sem trocar o WiFi.**
Não há um endpoint separado para isso; use `iot.resetConfig()` e refaça o formulário completo — é uma limitação intencional para manter a biblioteca simples.
