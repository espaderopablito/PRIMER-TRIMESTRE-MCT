/*
 * CASA INTELIGENTE - ESP32 (Arduino IDE) - versión adaptada a la app App Inventor
 *
 * Funciones:
 *  1. Foco de 110 V: se enciende/apaga con DOS APLAUSOS (KY-037/KY-038, DO -> GPIO 34)
 *     y también con el botón "Encender / apagar foco" de la app (comando "F").
 *  2. Relé activo en LOW (IN1 -> GPIO 25). Inicia apagado (HIGH). GPIO 26 no se usa.
 *  3. HC-SR04 mide la distancia cada 200 ms (TRIG -> GPIO 5, ECHO -> GPIO 18).
 *  4. Bluetooth clásico "Casa_Inteligente". Envía cada 200 ms UNA línea con el formato
 *     que espera la app:   distancia,puerta,segundos,foco
 *         ejemplo:  15.3,1,7,0
 *         distancia = cm con un decimal
 *         puerta    = 1 ABIERTA / 0 CERRADA
 *         segundos  = cuenta regresiva "Se cierra en X s" (0 si está cerrada)
 *         foco      = 1 encendido / 0 apagado
 *     Recibe de la app:
 *         "U20"  -> umbral en cm (slider). Puerta CERRADA si distancia <= umbral
 *         "F"    -> alternar el foco
 *
 * Placa en Arduino IDE: "ESP32 Dev Module" (ESP32 clásico con Bluetooth).
 */

#include "BluetoothSerial.h"

#if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
#error "Bluetooth no esta habilitado. Selecciona una placa ESP32 clasica (ej. ESP32 Dev Module)."
#endif

// ======================= PINES =======================
const uint8_t PIN_SONIDO = 34;   // KY-037/038 salida digital DO (GPIO solo entrada)
const uint8_t PIN_RELE   = 25;   // Relé IN1 (activo en LOW)
// GPIO 26 (IN2 del relé) NO se utiliza
const uint8_t PIN_TRIG   = 5;    // HC-SR04 TRIG
const uint8_t PIN_ECHO   = 18;   // HC-SR04 ECHO

// ======================= CONFIGURACIÓN =======================
// Nivel que entrega DO cuando detecta sonido. En la mayoría de módulos es HIGH;
// si en tu módulo es al revés, cámbialo a LOW.
const uint8_t NIVEL_SONIDO = HIGH;

// Relé activo en LOW. Si el foco queda al revés (la app dice ENCENDIDO y el foco
// está apagado), pon FOCO_INVERTIDO = true. Si lo arreglas cableando el foco al
// contacto NO (normalmente abierto) del relé, déjalo en false.
const bool FOCO_INVERTIDO = true;
const uint8_t RELE_ON  = FOCO_INVERTIDO ? HIGH : LOW;
const uint8_t RELE_OFF = FOCO_INVERTIDO ? LOW : HIGH;

// --- Detección de aplausos ---
const uint32_t VENTANA_APLAUSOS_MS = 700;    // máx. tiempo entre 1er y 2do aplauso
const uint32_t SEPARACION_MIN_MS   = 100;    // mín. tiempo entre aplausos (anti-rebote/eco)
const uint32_t ANCHO_MAX_US        = 150000; // pulso más largo = voz/ruido sostenido, se ignora
const uint32_t BLOQUEO_TRAS_TOGGLE = 800;    // pausa tras cambiar el foco

// --- Sensor ultrasónico / barrera ---
const uint32_t INTERVALO_MEDICION_MS = 200;  // medir y enviar cada 200 ms
const uint32_t TIMEOUT_ECHO_US       = 20000;// ~3.4 m máximo (limita el bloqueo a 20 ms)
const float    DISTANCIA_SIN_ECO_CM  = 400.0;// valor que se envía si no hay eco
const uint8_t  TIEMPO_CIERRE_S       = 10;   // cuenta regresiva "Se cierra en X s"

// ======================= VARIABLES GLOBALES =======================
BluetoothSerial SerialBT;

bool focoEncendido = false;
float umbralCm = 10.0;            // la app lo actualiza con el slider (comando U)

// Cola circular de pulsos del sensor de sonido (productor: ISR, consumidor: loop)
const uint8_t TAM_COLA = 16;
volatile uint32_t colaInicioMs[TAM_COLA];
volatile uint32_t colaAnchoUs[TAM_COLA];
volatile uint8_t  colaHead = 0;
volatile uint8_t  colaTail = 0;
volatile uint32_t isrInicioUs = 0;
volatile bool     isrEnPulso  = false;

// Estado de la secuencia de aplausos
uint8_t  cuentaAplausos   = 0;
uint32_t tPrimerAplausoMs = 0;
uint32_t tUltimoAplausoMs = 0;
uint32_t bloqueoHastaMs   = 0;
bool     bloqueoActivo    = false;

// Temporización y estado de la barrera
uint32_t ultimaMedicionMs = 0;
bool     puertaAbierta    = false;
uint32_t tAperturaMs      = 0;

// Buffer para comandos recibidos de la app
String comandoBT = "";

// ======================= PROTOTIPOS =======================
void IRAM_ATTR isrSonido();
void detectarAplausos();
void alternarFoco();
float medirDistancia();
void procesarBluetooth();
void ejecutarComando(String cmd);
void enviarEstadoBluetooth(float distanciaCm);

// ======================= INTERRUPCIÓN =======================
// Mide el ancho de cada pulso de sonido y lo guarda en la cola, así no se
// pierden aplausos mientras se mide la distancia.
void IRAM_ATTR isrSonido() {
  uint32_t ahoraUs = micros();
  if (digitalRead(PIN_SONIDO) == NIVEL_SONIDO) {
    isrInicioUs = ahoraUs;
    isrEnPulso = true;
  } else if (isrEnPulso) {
    isrEnPulso = false;
    uint8_t siguiente = (colaHead + 1) % TAM_COLA;
    if (siguiente != colaTail) {
      colaInicioMs[colaHead] = isrInicioUs / 1000UL;
      colaAnchoUs[colaHead]  = ahoraUs - isrInicioUs;
      colaHead = siguiente;
    }
  }
}

// ======================= SETUP =======================
void setup() {
  // Relé: iniciar APAGADO (HIGH) lo antes posible
  pinMode(PIN_RELE, OUTPUT);
  digitalWrite(PIN_RELE, RELE_OFF);
  focoEncendido = false;

  // Sensor de sonido (por interrupción)
  pinMode(PIN_SONIDO, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_SONIDO), isrSonido, CHANGE);

  // Sensor ultrasónico
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  digitalWrite(PIN_TRIG, LOW);

  Serial.begin(115200);   // solo depuración

  // Bluetooth clásico
  if (!SerialBT.begin("Casa_Inteligente")) {
    Serial.println("Error al iniciar Bluetooth");
  } else {
    Serial.println("Bluetooth listo: Casa_Inteligente");
  }
}

// ======================= LOOP =======================
void loop() {
  // 1) Aplausos (sin delay)
  detectarAplausos();

  // 2) Comandos que llegan de la app (U y F)
  procesarBluetooth();

  // 3) Medir y enviar cada 200 ms (sin delay)
  uint32_t ahora = millis();
  if (ahora - ultimaMedicionMs >= INTERVALO_MEDICION_MS) {
    ultimaMedicionMs = ahora;
    float distancia = medirDistancia();
    enviarEstadoBluetooth(distancia);
  }
}

// ======================= DETECCIÓN DE APLAUSOS =======================
// Dos pulsos cortos separados entre 100 y 700 ms = doble aplauso -> alterna el foco.
// Pulsos largos (voz, ruido continuo) se ignoran.
void detectarAplausos() {
  while (colaTail != colaHead) {
    uint32_t tMs   = colaInicioMs[colaTail];
    uint32_t ancho = colaAnchoUs[colaTail];
    colaTail = (colaTail + 1) % TAM_COLA;

    // Pausa tras un cambio de estado
    if (bloqueoActivo) {
      if ((int32_t)(tMs - bloqueoHastaMs) < 0) {
        continue;
      }
      bloqueoActivo = false;
    }

    // Ruido sostenido: no es un aplauso
    if (ancho > ANCHO_MAX_US) {
      cuentaAplausos = 0;
      continue;
    }

    if (cuentaAplausos == 0) {
      cuentaAplausos   = 1;
      tPrimerAplausoMs = tMs;
      tUltimoAplausoMs = tMs;
    } else {
      uint32_t desdeUltimo  = tMs - tUltimoAplausoMs;
      uint32_t desdePrimero = tMs - tPrimerAplausoMs;

      if (desdeUltimo < SEPARACION_MIN_MS) {
        continue;   // eco o rebote
      }

      if (desdePrimero <= VENTANA_APLAUSOS_MS) {
        alternarFoco();                       // doble aplauso válido
        cuentaAplausos = 0;
        bloqueoActivo  = true;
        bloqueoHastaMs = tMs + BLOQUEO_TRAS_TOGGLE;
      } else {
        cuentaAplausos   = 1;                 // muy tarde: cuenta como primer aplauso
        tPrimerAplausoMs = tMs;
        tUltimoAplausoMs = tMs;
      }
    }
  }

  // Si el primer aplauso expiró, reiniciar la secuencia
  if (cuentaAplausos == 1 && (millis() - tPrimerAplausoMs) > VENTANA_APLAUSOS_MS) {
    cuentaAplausos = 0;
  }
}

// ======================= CONTROL DEL FOCO =======================
// Invierte el estado del foco (relé activo en LOW). Lo usan los aplausos y el botón de la app.
void alternarFoco() {
  focoEncendido = !focoEncendido;
  digitalWrite(PIN_RELE, focoEncendido ? RELE_ON : RELE_OFF);
  Serial.println(focoEncendido ? "Foco ENCENDIDO" : "Foco APAGADO");
}

// ======================= SENSOR ULTRASÓNICO =======================
// Devuelve la distancia en cm, o -1.0 si no hay eco.
float medirDistancia() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  unsigned long duracion = pulseIn(PIN_ECHO, HIGH, TIMEOUT_ECHO_US);
  if (duracion == 0) {
    return -1.0;
  }
  return (duracion * 0.0343f) / 2.0f;
}

// ======================= BLUETOOTH: RECEPCIÓN =======================
// Lee caracteres sin bloquear y arma comandos terminados en '\n'.
void procesarBluetooth() {
  while (SerialBT.available()) {
    char c = (char)SerialBT.read();
    if (c == '\n') {
      comandoBT.trim();
      if (comandoBT.length() > 0) {
        ejecutarComando(comandoBT);
      }
      comandoBT = "";
    } else if (c != '\r') {
      if (comandoBT.length() < 20) {
        comandoBT += c;
      } else {
        comandoBT = "";   // línea demasiado larga: descartar
      }
    }
  }
}

// "F" -> alternar foco; "U<número>" -> umbral en cm.
void ejecutarComando(String cmd) {
  if (cmd == "F") {
    alternarFoco();
  } else if (cmd.charAt(0) == 'U') {
    float valor = cmd.substring(1).toFloat();
    if (valor > 0) {
      umbralCm = valor;
      Serial.print("Umbral: ");
      Serial.println(umbralCm, 0);
    }
  }
}

// ======================= BLUETOOTH: ENVÍO =======================
// Envía "distancia,puerta,segundos,foco\n" (un solo mensaje por medición).
void enviarEstadoBluetooth(float distanciaCm) {
  // Sin eco: se considera lejos (barrera abierta)
  float d = (distanciaCm < 0) ? DISTANCIA_SIN_ECO_CM : distanciaCm;

  // Barrera: CERRADA (0) si la distancia es menor o igual al umbral
  bool abierta = (d > umbralCm);
  if (abierta && !puertaAbierta) {
    tAperturaMs = millis();          // se acaba de abrir: inicia la cuenta regresiva
  }
  puertaAbierta = abierta;

  // Segundos restantes para "Se cierra en X s"
  int segundos = 0;
  if (puertaAbierta) {
    uint32_t transcurridoS = (millis() - tAperturaMs) / 1000UL;
    segundos = (transcurridoS >= TIEMPO_CIERRE_S) ? 0 : (TIEMPO_CIERRE_S - transcurridoS);
  }

  char linea[40];
  snprintf(linea, sizeof(linea), "%.1f,%d,%d,%d\n",
           d, puertaAbierta ? 1 : 0, segundos, focoEncendido ? 1 : 0);

  Serial.print(linea);   // depuración por USB

  if (SerialBT.hasClient()) {
    SerialBT.print(linea);
  }
}
