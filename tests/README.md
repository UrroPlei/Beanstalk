# Testes de Hardware e Calibração (`tests/`)

Esta pasta reúne os sketches individuais de bancada para testar cada módulo de hardware do Arduino UNO R4 WiFi de forma isolada antes de subir o firmware completo (`src/main.ino`):

- `testeADCads1220_sensoresPIR_DIR_ANE/`: leitura do ADS1220 (piranômetro, biruta e anemômetro).
- `testeCameraInfravermelha/`: teste dos sensores IR MLX90614 via multiplexador I2C TCA9548A.
- `testeComandoManualValvulas/`: teste de acionamento dos relés/válvulas solenoides (D9 e D10).
- `testeDHT22/`: validação do sensor DHT22 (D4).
- `testePluviometroHOBO/`: validação de contagem e debounce do pluviômetro basculante (D5).
- `testeRTC/`: validação do relógio de tempo real DS3231 (`0x68`).
