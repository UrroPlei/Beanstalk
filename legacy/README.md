# Firmware Legado (`legacy/`)

⚠️ **NÃO UTILIZAR EM PRODUÇÃO.**

Esta pasta preserva versões históricas/experimentais do firmware do projeto Pé de Feijão apenas para referência.
O **único firmware oficial de produção** está na pasta [`src/`](../src/) (com configuração centralizada em [`config/Configuracao.h`](../config/Configuracao.h)).

### Itens arquivados aqui
- `peDeFeijao_Oficial/`: versão monolítica anterior baseada em `IotConnect` (sem IP fixo, sem WDT de hardware e sem OTA).
- `peDeFeijao_OficialOTA/`: protótipo antigo de Pull-OTA (**o download automático do exemplo `UNOR4WIFI_Animation.ota` no `setup()` foi desabilitado/removido** para evitar sobrescrita acidental do firmware).
- `Arduino_OTA/` e `TESTES_OTA/`: sketches isolados de teste de OTA.
