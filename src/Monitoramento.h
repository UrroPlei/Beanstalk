#ifndef MONITORAMENTO_H
#define MONITORAMENTO_H

#include <Arduino.h>

void logConsole(const String& msg);
void logConsole(const char* msg);
void limparLogsWeb();

void inicializarConsoleWeb();
void atenderWebDebug();
void lerComandosSerial();
void executarCicloMonitoramento();

#endif // MONITORAMENTO_H
