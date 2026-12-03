// Firmware de la cuna inteligente (reemplaza a simulator/src/devices/cuna.js).
//
// Qué hace:
//  - Se conecta al WiFi y al broker MQTT del backend, y publica su "estado" (retenido).
//  - Con el monitoreo activo, guarda cada movimiento del PIR con su hora en una cola.
//  - Cuando el backend pide {accion:"solicitar_datos"}, envía temperatura, humedad y TODOS
//    los movimientos de la cola, y la vacía (HU-CUN-02/03/06).
//  - Obedece los comandos de luz (HU-CUN-08), sonido (HU-CUN-09) y audio (HU-CUN-10:
//    micrófono -> plataforma y voz de la plataforma -> parlante, ver comunicacion.cpp).
//  - El botón BOOT de la placa cambia la luz a mano: apagada -> 1 -> 2 -> 3 -> apagada.
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"
#include "luz.h"
#include "ambiente.h"
#include "movimiento.h"
#include "sonidos.h"
#include "red.h"
#include "tiempo.h"
#include "comunicacion.h"

static bool monitoreo = false;
static bool audioActivo = false;

// ---------- Mensajes hacia el backend ----------

// estado: retenido, se publica al conectarse y después de CADA cambio.
static void publicarEstado() {
  JsonDocument doc;
  doc["tipo"] = "cuna";
  doc["online"] = true;
  doc["monitoreo"] = monitoreo;
  doc["luz_encendida"] = luzEncendida();
  doc["luz_nivel"] = luzNivel();
  if (sonidosActual()) doc["sonido"] = sonidosActual();
  else doc["sonido"] = nullptr;
  doc["audio_activo"] = audioActivo;
  char json[256];
  serializeJson(doc, json, sizeof(json));
  if (redPublicar("estado", json, true)) Serial.printf("[mqtt] estado -> %s\n", json);
}

static double redondear(float valor, int decimales) {
  double f = decimales == 0 ? 1 : 10;
  return round(valor * f) / f;
}

// Respuesta a solicitar_datos: temperatura, humedad y todos los movimientos en cola.
static void enviarDatos() {
  if (!monitoreo) {
    Serial.println("[datos] solicitud ignorada: el monitoreo está apagado");
    return;
  }
  JsonDocument doc;
  JsonArray lecturas = doc["lecturas"].to<JsonArray>();
  char ahora[25];
  horaIso(ahoraMs(), ahora);
  if (ambienteListo()) {
    JsonObject t = lecturas.add<JsonObject>();
    t["tipo"] = "temperatura";
    t["valor"] = redondear(ambienteTemperatura(), 1);
    t["unidad"] = "°C";
    t["ts"] = ahora;
    JsonObject h = lecturas.add<JsonObject>();
    h["tipo"] = "humedad";
    h["valor"] = redondear(ambienteHumedad(), 0);
    h["unidad"] = "%";
    h["ts"] = ahora;
  } else {
    Serial.println("[datos] el DHT11 aún no tiene una lectura válida: se envía sin temperatura/humedad");
  }
  int movimientos = movimientoCantidad();
  for (int i = 0; i < movimientos; i++) {
    char ts[25];
    horaIso(movimientoHora(i), ts);
    JsonObject m = lecturas.add<JsonObject>();
    m["tipo"] = "movimiento";
    m["valor"] = 1;
    m["ts"] = ts;
  }
  static char json[MQTT_TAMANO_BUFFER - 100];
  serializeJson(doc, json, sizeof(json));
  if (redPublicar("lecturas", json, false)) {
    Serial.printf("[datos] enviados: %.1f °C, %.0f %%, %d movimiento(s)\n", ambienteTemperatura(), ambienteHumedad(),
                  movimientos);
    movimientoVaciar(); // solo se vacía si el envío salió bien
  } else {
    Serial.println("[datos] no se pudieron enviar (sin conexión): los movimientos se conservan");
  }
}

// ---------- Comandos desde el backend ----------

static void alComando(const uint8_t *datos, unsigned int largo) {
  JsonDocument cmd;
  if (deserializeJson(cmd, datos, largo)) {
    Serial.println("[mqtt] comando con JSON inválido: se ignora");
    return;
  }
  const char *accion = cmd["accion"] | "";
  Serial.printf("[mqtt] comando recibido: %s\n", accion);

  if (strcmp(accion, "activar_monitoreo") == 0) {
    monitoreo = true;
    movimientoRegistrar(true);
    Serial.println("[cuna] monitoreo ACTIVADO (sensores encendidos)");
    publicarEstado();
  } else if (strcmp(accion, "desactivar_monitoreo") == 0) {
    monitoreo = false;
    movimientoRegistrar(false);
    Serial.println("[cuna] monitoreo DESACTIVADO (sensores apagados)");
    publicarEstado();
  } else if (strcmp(accion, "solicitar_datos") == 0) {
    enviarDatos();
  } else if (strcmp(accion, "luz") == 0) {
    bool encendida = cmd["encendida"].is<bool>() ? cmd["encendida"].as<bool>() : luzEncendida();
    int nivel = cmd["nivel"].is<int>() ? cmd["nivel"].as<int>() : luzNivel();
    luzAplicar(encendida, nivel);
    publicarEstado();
  } else if (strcmp(accion, "sonido") == 0) {
    const char *sonido = cmd["sonido"].is<const char *>() ? cmd["sonido"].as<const char *>() : nullptr;
    if (sonido && audioActivo) {
      Serial.println("[sonido] ignorado: la comunicación de audio está activa");
    } else {
      sonidosReproducir(sonido);
    }
    publicarEstado();
  } else if (strcmp(accion, "audio") == 0) {
    audioActivo = cmd["activo"] == true;
    if (audioActivo && sonidosActual()) sonidosReproducir(nullptr); // audio y sonidos son excluyentes
    comunicacionActivar(audioActivo);
    publicarEstado();
  } else {
    Serial.printf("[mqtt] acción desconocida \"%s\": se ignora\n", accion);
  }
}

static void alConectar() {
  publicarEstado(); // el backend reenvía "activar_monitoreo" si había un monitoreo abierto
}

// ---------- Botón manual de la luz (BOOT) ----------

static void actualizarBoton() {
  static bool antes = HIGH;
  static unsigned long marca = 0;
  bool ahora = digitalRead(PIN_BOTON);
  if (ahora == antes || millis() - marca < 50) return; // antirrebote de 50 ms
  marca = millis();
  antes = ahora;
  if (ahora != LOW) return; // solo al presionar

  // apagada -> 1 -> 2 -> 3 -> apagada
  if (!luzEncendida()) luzAplicar(true, 1);
  else if (luzNivel() < 3) luzAplicar(true, luzNivel() + 1);
  else luzAplicar(false, luzNivel());
  Serial.println("[boton] luz cambiada a mano");
  publicarEstado();

  JsonDocument doc;
  doc["tipo"] = "luz";
  doc["detalle"]["encendida"] = luzEncendida();
  doc["detalle"]["nivel"] = luzNivel();
  doc["detalle"]["origen"] = "manual";
  char ts[25];
  horaIso(ahoraMs(), ts);
  doc["ts"] = ts;
  char json[160];
  serializeJson(doc, json, sizeof(json));
  redPublicar("eventos", json, false);
}

// ---------- Programa principal ----------

void setup() {
  Serial.begin(115200);
  delay(200); // solo al arrancar, para que el monitor serial alcance a conectarse
  Serial.println();
  Serial.println("=== Cuna inteligente " CODIGO " ===");
  pinMode(PIN_BOTON, INPUT_PULLUP);
  luzIniciar();
  ambienteIniciar();
  movimientoIniciar();
  sonidosIniciar();
  comunicacionIniciar();
  redIniciar(alComando, alConectar);
  redAlRecibirAudio(comunicacionRecibir);
}

void loop() {
  redActualizar();
  comunicacionActualizar();
  // El DHT11 frena el programa ~25 ms al leerse: durante la llamada no se lee para no cortar el audio
  // (se conserva la última lectura).
  if (!comunicacionActiva()) ambienteActualizar();
  movimientoActualizar();
  actualizarBoton();
}
