#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>

#define PIEZO_PIN 4
#define AMOSTRAS_POR_QUADRO 1024
#define FREQUENCIA_AMOSTRAGEM 8000 

volatile uint16_t bufferA[AMOSTRAS_POR_QUADRO];
volatile uint16_t bufferB[AMOSTRAS_POR_QUADRO];
volatile bool preenchendoBufferA = true;
volatile int indiceAmostra = 0;
volatile bool quadroPronto = false;

hw_timer_t * timer = NULL;

// Configuração da rede que o ESP32 vai CRIAR
const char* ssidAP = "PEARL_REDE";
const char* passwordAP = "SENHA_GENERICA";
const char* ipBroadcast = "192.168.4.255"; // Envia os dados para toda a rede
const int portaUDP = 5000;

WiFiUDP udp;
int contadorPacotes = 0;

void ARDUINO_ISR_ATTR onTimer() {
  uint16_t leitura = analogRead(PIEZO_PIN);

  if (preenchendoBufferA) bufferA[indiceAmostra] = leitura;
  else bufferB[indiceAmostra] = leitura;

  indiceAmostra++;

  if (indiceAmostra >= AMOSTRAS_POR_QUADRO) {
    preenchendoBufferA = !preenchendoBufferA;
    indiceAmostra = 0;
    quadroPronto = true;
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);

  Serial.println("\n--- Iniciando P.E.A.R.L. em Modo Roteador (AP) ---");
  
  // O ESP32 cria a rede Wi-Fi aqui
  WiFi.softAP(ssidAP, passwordAP);
  
  Serial.print("Rede criada! Conecte o Rasp no Wi-Fi: ");
  Serial.println(ssidAP);
  Serial.print("IP do ESP32: ");
  Serial.println(WiFi.softAPIP());

  timer = timerBegin(1000000); 
  timerAttachInterrupt(timer, &onTimer);
  timerAlarm(timer, 1000000 / FREQUENCIA_AMOSTRAGEM, true, 0); 
}

void loop() {
  if (quadroPronto) {
    quadroPronto = false;
    volatile uint16_t* bufferProcessamento = preenchendoBufferA ? bufferB : bufferA;

    // Dispara UDP para qualquer dispositivo conectado na rede dele
    udp.beginPacket(ipBroadcast, portaUDP);
    udp.write((const uint8_t*)bufferProcessamento, AMOSTRAS_POR_QUADRO * sizeof(uint16_t));
    udp.endPacket();

    contadorPacotes++;
    if (contadorPacotes >= 8) {
        Serial.println("Pacotes UDP sendo arremessados na rede PEARL_REDE...");
        contadorPacotes = 0;
    }
  }
}
