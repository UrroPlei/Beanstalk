# Relatorio de QA Automatizado - Projeto Beanstalk

- **Data da execucao:** `2026-12-21 21:17:29 UTC`
- **Branch Git:** `dev`
- **Layout detectado:** `modular`
- **Python:** `3.12.2` (Windows 11)
- **Compilador C++ (`g++` / `arduino-cli`):** nao instalado no ambiente (suite Python zero-dependencias executada)
- **Resultado Geral:** **PASS** (`37/37` aprovados, `0` pulados, `0` falhas, `0` erros em `0.170s`)

## Resumo por Modulo

| Modulo | Arquivo | Executados | Aprovados | Pulados | Falhas | Erros | Status |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| Sensores, Calibracao & RTC/NTP | `QA/test_sensores.py` | 12 | 12 | 0 | 0 | 0 | **PASS** |
| Irrigacao, Travas & Comandos | `QA/test_irrigacao.py` | 8 | 8 | 0 | 0 | 0 | **PASS** |
| Comunicacao MQTT/TLS, WDT & Web | `QA/test_comunicacao_web.py` | 8 | 8 | 0 | 0 | 0 | **PASS** |
| Seguranca & Infraestrutura Docker | `QA/test_seguranca_infra.py` | 9 | 9 | 0 | 0 | 0 | **PASS** |

## Comando Executado

```bash
python QA/run_qa.py
```

## Compatibilidade entre Branches (`dev` vs `main`)

- Na branch **`dev`** (arquitetura modular `src/` + `config/Configuracao.h`), todos os modulos executam 100% dos testes sem skips.
- Na branch **`main`** (layout legado `pe_de_feijao_ota.ino`), a suite detecta automaticamente o layout legado: testes exclusivos de modulos novos (ex.: `WDT` hardware, `Fallback NTP`, `Console Web Basic Auth`, `toggle TLS`) sao marcados como `SKIP` com justificativa clara, enquanto os testes compartilhados de calibracao, seguranca, `.zip` e infraestrutura Docker/Mosquitto/Telegraf/Grafana sao executados integralmente.
