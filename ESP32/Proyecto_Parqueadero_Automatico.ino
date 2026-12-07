#include "BluetoothSerial.h"
#include <ESP32Servo.h>

BluetoothSerial BT;
Servo puerta;

// Pines
const int PIN_TRIG = 5;
const int PIN_ECHO = 18;
const int LED_ROJO = 4;
const int LED_VERDE = 19;
const int PIN_SERVO = 23;

// Configuración
float umbral = 20.0;
unsigned long tiempoAnterior = 0;
const unsigned long intervalo = 200;

int posicionPuerta = 0; // Inicia cerrada

float medirDistancia() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  long duracion = pulseIn(PIN_ECHO, HIGH, 30000);

  if (duracion == 0) return -1;

  return duracion * 0.0343 / 2.0;
}

void moverServoSuave(int desde, int hasta) {
  if (desde < hasta) {
    for (int i = desde; i <= hasta; i++) {
      puerta.write(i);
      delay(15);
    }
  } else {
    for (int i = desde; i >= hasta; i--) {
      puerta.write(i);
      delay(15);
    }
  }
}

void procesarComando(char c) {
  if (c == 'C') {
    digitalWrite(LED_ROJO, HIGH);
    digitalWrite(LED_VERDE, LOW);
  }
  else if (c == 'L') {
    digitalWrite(LED_ROJO, LOW);
    digitalWrite(LED_VERDE, HIGH);
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(LED_VERDE, OUTPUT);

  puerta.attach(PIN_SERVO);
  puerta.write(posicionPuerta);

  digitalWrite(LED_ROJO, HIGH);
  digitalWrite(LED_VERDE, LOW);

  BT.begin("SensorDistanciaESP32");
}

void loop() {

  while (BT.available()) {
    procesarComando(BT.read());
  }

  if (millis() - tiempoAnterior >= intervalo) {
    tiempoAnterior = millis();

    float distancia = medirDistancia();

    if (distancia > 0 && distancia < 400) {

      BT.println(distancia, 1);

      Serial.print("Distancia: ");
      Serial.print(distancia);
      Serial.println(" cm");

      // Mano cerca -> Abrir puerta
      if (distancia <= umbral) {

        digitalWrite(LED_VERDE, HIGH);
        digitalWrite(LED_ROJO, LOW);

        if (posicionPuerta != 150) {
          moverServoSuave(posicionPuerta, 150);
          posicionPuerta = 150;
        }

      }
      // Mano lejos -> Cerrar puerta
      else {

        digitalWrite(LED_VERDE, LOW);
        digitalWrite(LED_ROJO, HIGH);

        if (posicionPuerta != 0) {
          moverServoSuave(posicionPuerta, 0);
          posicionPuerta = 0;
        }
      }
    }
  }
}
