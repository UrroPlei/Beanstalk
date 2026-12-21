/*
  TESTE DAS VALVULAS SOLENOIDES
  Arduino UNO R4

  Rele canal 1 -> D9
  Rele canal 2 -> D10

  Comandos pela Serial:
  1 -> abre valvula 1
  2 -> fecha valvula 1
  3 -> abre valvula 2
  4 -> fecha valvula 2
  5 -> abre as duas
  6 -> fecha as duas
  S -> mostra status
*/

// ======================================================
// PINOS
// ======================================================

const int PIN_RELE_1 = 9;
const int PIN_RELE_2 = 10;


// ======================================================
// ESTADOS
// ======================================================

bool valvula1Aberta = false;
bool valvula2Aberta = false;

// ======================================================
// SUBROTINAS DAS VALVULAS
// ======================================================

void abrirValvula1() {

  digitalWrite(PIN_RELE_1, LOW);

  valvula1Aberta = true;

  Serial.println();
  Serial.println("VALVULA 1 -> ABERTA");
}


void fecharValvula1() {

  digitalWrite(PIN_RELE_1, HIGH);

  valvula1Aberta = false;
  Serial.println();
  Serial.println("VALVULA 1 -> FECHADA");
}


void abrirValvula2() {

  digitalWrite(PIN_RELE_2, LOW);

  valvula2Aberta = true;

  Serial.println();
  Serial.println("VALVULA 2 -> ABERTA");
}


void fecharValvula2() {

  digitalWrite(PIN_RELE_2, HIGH);

  valvula2Aberta = false;

  Serial.println();
  Serial.println("VALVULA 2 -> FECHADA");
}


// ======================================================
// ABRIR AS DUAS
// ======================================================

void abrirTodasValvulas() {

  abrirValvula1();
  abrirValvula2();

  Serial.println();
  Serial.println("AS DUAS VALVULAS ESTAO ABERTAS.");
}


// ======================================================
// FECHAR AS DUAS
// ======================================================

void fecharTodasValvulas() {

  fecharValvula1();
  fecharValvula2();

  Serial.println();
  Serial.println("AS DUAS VALVULAS ESTAO FECHADAS.");
}


// ======================================================
// MOSTRAR STATUS
// ======================================================

void mostrarStatusValvulas() {

  Serial.println();
  Serial.println("======================================");
  Serial.println("       STATUS DAS VALVULAS");
  Serial.println("======================================");

  Serial.print("Valvula 1: ");

  if (valvula1Aberta) {
    Serial.println("ABERTA");
  }
  else {
    Serial.println("FECHADA");
  }


  Serial.print("Valvula 2: ");

  if (valvula2Aberta) {
    Serial.println("ABERTA");
  }
  else {
    Serial.println("FECHADA");
  }

  Serial.println("======================================");
}


// ======================================================
// MENU
// ======================================================

void mostrarMenu() {

  Serial.println();
  Serial.println("======================================");
  Serial.println("      TESTE DAS VALVULAS");
  Serial.println("======================================");
  Serial.println();

  Serial.println("Digite:");

  Serial.println("1 -> ABRIR valvula 1");
  Serial.println("2 -> FECHAR valvula 1");

  Serial.println("3 -> ABRIR valvula 2");
  Serial.println("4 -> FECHAR valvula 2");

  Serial.println("5 -> ABRIR as duas");
  Serial.println("6 -> FECHAR as duas");

  Serial.println("S -> mostrar status");

  Serial.println();
}


// ======================================================
// SETUP
// ======================================================

void setup() {

  Serial.begin(115200);

  unsigned long inicio = millis();

  while (!Serial && millis() - inicio < 5000) {
    delay(10);
  }


  // Configura pinos
  pinMode(PIN_RELE_1, OUTPUT);
  pinMode(PIN_RELE_2, OUTPUT);


  // IMPORTANTE:
  // inicia com os reles DESLIGADOS
  // para evitar abertura acidental das valvulas

  digitalWrite(PIN_RELE_1, LOW);
  digitalWrite(PIN_RELE_2, LOW);

  valvula1Aberta = false;
  valvula2Aberta = false;

  Serial.println();
  Serial.println("ARDUINO INICIADO!");

  Serial.println();
  Serial.println("Valvulas inicializadas FECHADAS.");

  mostrarMenu();
}


// ======================================================
// LOOP
// ======================================================

void loop() {

  if (Serial.available() > 0) {

    char comando = Serial.read();


    // Ignora Enter
    if (comando == '\n' || comando == '\r') {
      return;
    }


    switch (comando) {

      // ABRE VALVULA 1
      case '1':

        abrirValvula1();

        break;


      // FECHA VALVULA 1
      case '2':

        fecharValvula1();

        break;


      // ABRE VALVULA 2
      case '3':

        abrirValvula2();

        break;


      // FECHA VALVULA 2
      case '4':

        fecharValvula2();

        break;


      // ABRE AS DUAS
      case '5':

        abrirTodasValvulas();

        break;


      // FECHA AS DUAS
      case '6':

        fecharTodasValvulas();

        break;


      // STATUS
      case 'S':
      case 's':

        mostrarStatusValvulas();

        break;


      // COMANDO INVALIDO
      default:

        Serial.println();
        Serial.print("Comando invalido: ");
        Serial.println(comando);

        mostrarMenu();

        break;
    }
  }
}