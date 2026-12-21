# Suite de QA Automatizado — Projeto Beanstalk

Suite automatizada em Python (zero dependencias externas, usando apenas biblioteca padrao `unittest`) para validar firmware modular (Arduino UNO R4 WiFi), contratos MQTT/JSON, maquina de estados de irrigacao, seguranca do Console Web e stack Docker (Mosquitto, Telegraf, InfluxDB, Grafana).

## Como Executar

Na raiz do repositorio (`Beanstalk/`):

```bash
python QA/run_qa.py
```

Opcoes adicionais:

- Saida compacta:
  ```bash
  python QA/run_qa.py --quiet
  ```
- Executar e atualizar automaticamente o relatorio `QA/relatorio_qa.md`:
  ```bash
  python QA/run_qa.py --write-report
  ```
- Executar um modulo especifico:
  ```bash
  python -m unittest discover -s QA -p "test_irrigacao.py" -v
  ```

## Estrutura da Suite

| Arquivo | Cobertura |
| :--- | :--- |
| `QA/run_qa.py` | Runner unico que executa todos os modulos, imprime resumo consolidado e gera `QA/relatorio_qa.md`. |
| `QA/qa_utils.py` | Deteccao de branch/layout (`dev` modular vs `main` legado) e parsers de constantes C++. |
| `QA/test_sensores.py` | 4x sondas de umidade 14-bit (`A0..A3`, calibracao e clamping), DHT22 (`-9999.0`), ADS1220 (piranometro negado, anemometro deadband `20 mV`, direcao `360° -> 0°`), TCA9548A + MLX90614 (canais `0` e `1`), fluxometros (`10.633` e `13.7` L/min + integracao de volume), pluviometro (`0.2 mm` + debounce `500 ms`), RTC UTC-3 (`+10800 s`) + fallback NTP, e alertas de umidade (`301..304`, `311..314`). |
| `QA/test_irrigacao.py` | Reles ativo-BAIXO, trava `AUTO_HABILITADO_1/2 = false`, histerese `20%–38%`, bloqueio manual em `AUTO`, parada de emergencia `VALVULA,TODAS,OFF`, deteccao de falha de fluxo (graca `10 s` + `<= 0.05 L/min`), todos os 10 comandos CSV e catalogo completo dos 18 codigos de evento (`101..104`, `201..204`, `301..304`, `311..314`, `401..402`). |
| `QA/test_comunicacao_web.py` | MQTT autenticado + toggle `SECRET_MQTT_USE_TLS`, schema JSON exato de telemetria (23 obrigatorios + 5 opcionais) e eventos (5 campos), watchdog de 5 falhas fechando valvulas antes de `NVIC_SystemReset()`, WDT hardware RA4M1 (`5000 ms`), validacao de senha OTA forte, Console Web (Base64 RFC 4648, comparacao constante, `401 Unauthorized`, `405 Method Not Allowed` em GET de rotas de acao, `303 See Other` em POST). |
| `QA/test_seguranca_infra.py` | Ausencia de segredos/tokens hardcoded no codigo e dentro de todos os arquivos `.zip`, regras do `.gitignore`, templates `secrets.h.example` e `.env.example`, `docker-compose.yaml` (`GF_AUTH_ANONYMOUS_ENABLED=false` e bindings `127.0.0.1`), `mosquitto.conf` (`allow_anonymous false` + TLS 8883), `telegraf.conf` (autenticacao MQTT), `libraries/IotConnect` (timeout Serial + credenciais MQTT) e ausencia de download ativo `UNOR4WIFI_Animation.ota`. |
| `QA/relatorio_qa.md` | Relatorio consolidado da ultima execucao da suite. |

## Compatibilidade entre Branches (`dev` e `main`)

- **`dev` (layout modular `src/` + `config/Configuracao.h`):** todos os testes executam 100% sem skips.
- **`main` (layout legado `pe_de_feijao_ota.ino`):** testes exclusivos da refatoracao modular sao pulados graciosamente (`SKIP`), enquanto testes compartilhados de sensores, seguranca, `.zip` e infraestrutura Docker rodam normalmente.
