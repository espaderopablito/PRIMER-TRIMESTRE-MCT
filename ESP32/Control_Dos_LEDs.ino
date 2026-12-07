#include <BluetoothSerial.h>

#if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
#error "Bluetooth no esta habilitado"
#endif

#if !defined(CONFIG_BT_SPP_ENABLED)
#error "Bluetooth Serial no disponible en este chip"
#endif

BluetoothSerial SerialBT;

const int PIN_LED1 = 2;
const int PIN_LED2 = 4;

const char *NOMBRE_BT = "ESP32_LED";

void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED1, OUTPUT);
  pinMode(PIN_LED2, OUTPUT);

  digitalWrite(PIN_LED1, LOW);
  digitalWrite(PIN_LED2, LOW);

  SerialBT.begin(NOMBRE_BT);

  Serial.println("Bluetooth listo. Empareja con ESP32_LED");
}

void loop() {
  if (SerialBT.available()) {
    char dato = SerialBT.read();

    if (dato == '1') {
      digitalWrite(PIN_LED1, HIGH);
      SerialBT.println("LED 1 ENCENDIDO");
      Serial.println("LED 1 encendido");
    }
    else if (dato == '0') {
      digitalWrite(PIN_LED1, LOW);
      SerialBT.println("LED 1 APAGADO");
      Serial.println("LED 1 apagado");
    }
    else if (dato == '3') {
      digitalWrite(PIN_LED2, HIGH);
      SerialBT.println("LED 2 ENCENDIDO");
      Serial.println("LED 2 encendido");
    }
    else if (dato == '4') {
      digitalWrite(PIN_LED2, LOW);
      SerialBT.println("LED 2 APAGADO");
      Serial.println("LED 2 apagado");
    }
  }

  delay(10);
}
