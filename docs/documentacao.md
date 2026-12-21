# Documentação — Projeto Pé de Feijão (Beanstalk IoT)

Sistema de monitoramento agrometeorológico e irrigação controlada baseado em **Arduino UNO R4 WiFi** (Renesas RA4M1), com telemetria via **MQTT (autenticado / TLS)**, atualização remota **OTA**, console web autenticado (porta `8080`) e stack supervisória Docker (**Mosquitto**, **Telegraf**, **InfluxDB v2.7**, **Grafana** e **Cloudflare Tunnel**).

---

## 1. Estrutura do Repositório

```text
Beanstalk/
├── src/
│   ├── main.ino            # Ponto de entrada (setup/loop)
│   ├── Sensores.h/.cpp     # RTC, sondas de solo, DHT22, ADS1220, TCA9548A/MLX90614, fluxômetros e pluviômetro
│   ├── Irrigacao.h/.cpp    # Relés/válvulas V1 e V2, controle automático, falha de fluxo e parser de comandos
│   ├── Comunicacao.h/.cpp  # Wi-Fi (IP fixo), MQTT (autenticado + TLS opcional), watchdog e OTA seguro
│   └── Monitoramento.h/.cpp# Console Web (porta 8080 com HTTP Basic Auth), logs, Serial e ciclo de 2,5 s
├── config/
│   └── Configuracao.h      # Pinagem, constantes de calibração, limiares, flags e tópicos MQTT
├── docs/
│   └── documentacao.md     # Esta documentação
├── tests/                  # Sketches individuais de bancada para validação de sensores e atuadores
├── peDeFeijao/             # Stack Docker Compose (Mosquitto, Telegraf, InfluxDB, Grafana, Cloudflared)
├── secrets.h.example       # Template de credenciais do firmware (copiar para secrets.h)
└── .gitignore              # Ignora secrets.h, .env, mosquitto_passwd, certificados e artefatos de build
```

> **Nota para Arduino IDE / Arduino CLI:** A Arduino IDE e o Arduino CLI exigem que o arquivo `.ino` principal tenha o mesmo nome da pasta pai. Para compilar com Arduino IDE/CLI, utilize PlatformIO (que aceita `src/main.ino` nativamente) ou copie `src/` para uma pasta `main/` (mantendo `config/` e `secrets.h` no nível superior).

---

## 2. Mapeamento de Hardware e Pinagem (Arduino UNO R4 WiFi)

| Pino / Barramento | Constante | Dispositivo | Detalhes |
| :--- | :--- | :--- | :--- |
| `A0`–`A3` | `PIN_SONDA[0..3]` | 4x Sondas de Umidade do Solo | ADC 14 bits (`0–16383`), 20 amostras/leitura; Parcela 1 (`A0,A1`) e Parcela 2 (`A2,A3`) |
| `D2`, `D3` | `PIN_FLUXO_1`, `PIN_FLUXO_2` | 2x Fluxômetros SEN-HZ21WA | Interrupção externa `RISING`; fatores `10.633` e `13.7` Hz/(L/min) |
| `D4` | `PIN_DHT` | DHT22 | Temperatura e umidade do ar (sentinela `-9999.0` + flag `*Valida=0` em erro) |
| `D5` | `PIN_PLUVIOMETRO` | Pluviômetro Basculante | `INPUT_PULLUP`, polling com debounce `500 ms`, `0.2 mm/basculada` |
| `D6`, `D7`, SPI | `PIN_DRDY_ADS`, `PIN_CS_ADS` | ADC 24-bit ADS1220 | `MUX_0_1`: Piranômetro (`0–1800 W/m²`), `MUX_2_AVSS`: Anemômetro (`0–30 m/s`), `MUX_3_AVSS`: Biruta (`0–360°`) |
| `D9`, `D10` | `PIN_RELE_1`, `PIN_RELE_2` | 2x Válvulas Solenoides 12 V | Ativo em nível BAIXO (`RELE_ATIVO_BAIXO = true`) |
| I2C (`50 kHz`) | `ENDERECO_TCA9548A` (`0x70`) | RTC DS3231 (`0x68`) + TCA9548A + 2x MLX90614 (`0x5A`) | Canais 0 e 1 do TCA9548A para temperatura superficial das Parcelas 1 e 2; RTC em UTC-3 (`+10800s`) |

---

## 3. Protocolo MQTT, Telemetria e Comandos

- **Telemetria (`esp32/sensores`, a cada `2,5 s`):**
  Campos obrigatórios: `timestamp`, `umidadeSolo1..4`, `temperaturaAr`, `temperaturaArValida`, `umidadeAr`, `umidadeArValida`, `vazao1`, `vazao2`, `volumeTotal1`, `volumeTotal2`, `basculadasChuva`, `basculadasChuvaIntervalo`, `chuvaIntervalo`, `chuvaAcumulada`, `valvula1`, `valvula2`, `modo1`, `modo2`, `autoHabilitado1`, `autoHabilitado2`.
  Campos opcionais (enviados quando válidos): `velocidadeVento`, `irradiancia`, `direcaoVento`, `tempSolo1`, `tempSolo2`.
- **Eventos (`pedefeijao/eventos`):**
  `{"timestamp":..., "evento":..., "severidade":..., "parcela":..., "valor":...}`
  - `101`/`102`, `201`/`202`: V1/V2 abertura/fechamento manual.
  - `103`/`104`, `203`/`204`: V1/V2 abertura/fechamento automático.
  - `301`–`304` / `311`–`314`: alerta de solo seco (`< 18%`, sev `1`) / recuperação (`>= 20%`, sev `0`).
  - `401`/`402`: falha de fluxo com válvula aberta (`<= 0.05 L/min` após `10 s`, sev `2`).
- **Comandos (`pedefeijao/comando` e Serial `115200` baud):**
  `MODO,1,AUTO`, `MODO,1,MANUAL`, `MODO,2,AUTO`, `MODO,2,MANUAL`, `VALVULA,1,ON`, `VALVULA,1,OFF`, `VALVULA,2,ON`, `VALVULA,2,OFF`, `VALVULA,TODAS,OFF`, `STATUS`.

---

## 4. Checklist de Segurança e Endurecimento

| Controle | Estado | Implementação |
| :--- | :---: | :--- |
| Sem credenciais no código público | ✅ | Todas as senhas/tokens foram removidos de `.ino`, `.env`, `TokenPDF.txt`, `platform.local.txt` e `.zip`. |
| Arquivo de configuração separado e ignorado | ✅ | `secrets.h`, `peDeFeijao/.env`, `mosquitto_passwd` e certificados listados no `.gitignore`. |
| Autenticação no Console Web (`:8080`) | ✅ | HTTP Basic Auth com comparação em tempo constante em `src/Monitoramento.cpp` (`401 Unauthorized` sem login). Ações de válvulas e limpeza exigem método `POST` (`405 Method Not Allowed` em `GET` + redirecionamento `303 See Other`). |
| Proteção contra travamentos (WDT Hardware) | ✅ | Watchdog Timer de hardware do Renesas RA4M1 (`<WDT.h>`, `5000 ms`) ativado em `src/main.ino` com refresh no `loop()`, leituras e consultas NTP. |
| Fallback NTP para RTC DS3231 | ✅ | Se a bateria do DS3231 acabar ou o RTC falhar, `src/Comunicacao.cpp` sincroniza via UDP NTP (`a.st1.ntp.br` / `pool.ntp.org`) sem voltar à data de compilação (`F(__DATE__)`). |
| Variantes antigas arquivadas | ✅ | Variantes legadas movidas para `legacy/` (com URL `UNOR4WIFI_Animation.ota` neutralizada) e `libraries/IotConnect/` corrigida (timeout de 2 s na `Serial` + suporte a autenticação MQTT). |
| Autenticação MQTT + suporte a TLS | ✅ | `allow_anonymous false` no Mosquitto, `username`/`password` no Telegraf e firmware, suporte a `WiFiSSLClient` (porta `8883`) via `SECRET_MQTT_USE_TLS`. |
| Acesso OTA protegido com senha forte | ✅ | `src/Comunicacao.cpp` valida tamanho mínimo (`>= 8`) e bloqueia senhas fracas (`admin`, `password`, `12345678`). |
| Grafana endurecido | ✅ | `GF_AUTH_ANONYMOUS_ENABLED=false`, `GF_USERS_ALLOW_SIGN_UP=false`, `GF_PANELS_DISABLE_SANITIZE_HTML=false`, admin via `.env`, porta `3000` vinculada a `127.0.0.1`. |

### Como configurar o ambiente local (com credenciais rotacionadas)

1. **Firmware:** copie `secrets.h.example` para `secrets.h` na raiz e preencha com **novas** credenciais fortes (Wi-Fi, OTA `>= 12` caracteres, MQTT e Console Web).
2. **Docker Compose:** copie `peDeFeijao/.env.example` para `peDeFeijao/.env` e preencha com **novos** tokens do Cloudflare Tunnel, InfluxDB, Grafana e MQTT.
3. **Mosquitto (`mosquitto_passwd`):**
   ```bash
   docker run --rm -it -v ./peDeFeijao/mosquitto/config:/mosquitto/config eclipse-mosquitto \
     mosquitto_passwd -c /mosquitto/config/mosquitto_passwd SEU_USUARIO_MQTT
   ```
4. **Ativando MQTT sobre TLS (porta `8883`):**
   - Coloque `ca.crt`, `server.crt` e `server.key` em `peDeFeijao/mosquitto/certs/` (ignorado pelo Git).
   - Descomente o bloco `listener 8883` em `peDeFeijao/mosquitto/config/mosquitto.conf`.
   - Em `secrets.h`, defina `#define SECRET_MQTT_USE_TLS 1` e `#define SECRET_MQTT_PORT 8883`.
5. **Rotação obrigatória:** qualquer credencial que já esteve no histórico Git público (Wi-Fi, OTA, InfluxDB, Cloudflare Tunnel) deve ser revogada e substituída imediatamente.
