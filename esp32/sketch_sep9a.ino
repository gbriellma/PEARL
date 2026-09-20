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

// Configuração da rede — MODO A+C: unicast para o Rasp (mesma rede, ESP transmissor)
const char* ssidAP = "PEARL_REDE";
const char* passwordAP = "SENHA_GENERICA";
const char* ipRaspUnicast = "192.168.4.2"; // <-- Ajuste para o IP fixo do Raspberry Pi 4 na rede PEARL_REDE
const int portaUDP = 5000;

// Protocolo v2: [uint32 seq][1024x uint16 LE] = 4 + 2048 = 2052 bytes/pacote
// seq incrementa a cada quadro e permite ao Rasp detectar perda/reordenacao.
uint32_t numeroSequencia = 0;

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
  analogSetAttenuation(ADC_11db); // A+C: excursao max ~3.3V no ADC (NAO protege contra picos piezo — usar clamp/diodo no hardware)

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

    // A+C: unicast confiavel (menos colisao que broadcast) + header de sequencia
    // Copia rapida do buffer ISR para variavel local para reduzir janela de corrida
    uint16_t copia[AMOSTRAS_POR_QUADRO];
    memcpy(copia, (const void*)bufferProcessamento, sizeof(copia));

    udp.beginPacket(ipRaspUnicast, portaUDP);
    udp.write((const uint8_t*)&numeroSequencia, sizeof(numeroSequencia)); // 4 bytes LE
    udp.write((const uint8_t*)copia, AMOSTRAS_POR_QUADRO * sizeof(uint16_t));
    udp.endPacket();
    numeroSequencia++;

    contadorPacotes++;
    if (contadorPacotes >= 8) {
        Serial.println("Pacotes UDP (unicast+seq) enviados na rede PEARL_REDE...");
        contadorPacotes = 0;
    }
  }
}
