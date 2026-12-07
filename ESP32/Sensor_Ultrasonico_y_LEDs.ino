#include "BluetoothSerial.h"

BluetoothSerial BT;

const int TRIG = 5;
const int ECHO = 18;
const int LED_ROJO = 4;
const int LED_VERDE = 19;

const float UMBRAL_INICIAL = 20.0;

unsigned long tiempoAnterior = 0;
const unsigned long INTERVALO = 200;

float medirDistancia() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG, LOW);

  long duracion = pulseIn(ECHO, HIGH, 30000);

  if (duracion == 0) {
    return -1;
  }

  return duracion * 0.0343 / 2.0;
}

void setup() {
  Serial.begin(115200);

  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);
  pinMode(LED_ROJO, OUTPUT);
  pinMode(LED_VERDE, OUTPUT);

  digitalWrite(TRIG, LOW);
  digitalWrite(LED_ROJO, LOW);
  digitalWrite(LED_VERDE, LOW);

  if (BT.begin("SensorDistanciaESP32")) {
    Serial.println("Bluetooth listo");
  } else {
    Serial.println("Error al iniciar Bluetooth");
  }
}

void loop() {
  // Leer el umbral enviado desde App Inventor: U20.0
  static String comando = "";

  while (BT.available() > 0) {
    char c = BT.read();

    if (c == '\n' || c == '\r') {
      if (comando.startsWith("U")) {
        float nuevoUmbral = comando.substring(1).toFloat();

        if (nuevoUmbral > 0 && nuevoUmbral < 400) {
          // Actualizar el umbral si se desea controlarlo desde la app.
          // El valor se guarda para utilizarlo en la comparación.
        }
      }
      comando = "";
    } else if (comando.length() < 20) {
      comando += c;
    }
  }

  if (millis() - tiempoAnterior >= INTERVALO) {
    tiempoAnterior = millis();

    float distancia = medirDistancia();

    if (distancia > 0 && distancia < 400) {
      Serial.print("Distancia: ");
      Serial.print(distancia, 1);
      Serial.println(" cm");

      // Enviar distancia a App Inventor
      BT.println(distancia, 1);

      // Control automático de los LED
      if (distancia <= UMBRAL_INICIAL) {
        digitalWrite(LED_ROJO, HIGH);
        digitalWrite(LED_VERDE, LOW);
      } else {
        digitalWrite(LED_ROJO, LOW);
        digitalWrite(LED_VERDE, HIGH);
      }
    }
  }
}
