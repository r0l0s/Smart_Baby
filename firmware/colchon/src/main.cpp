// Firmware del colchón inteligente (reemplaza a simulator/src/devices/colchon.js).
//
// Qué hace (la lógica de la alarma corre AQUÍ, en el colchón: RNF-12, DA-6):
//  1. activar_monitoreo: tara (el colchón vacío pasa a ser 0 kg) y cuenta regresiva de 30 s sin alarma
//     para colocar al bebé (HU-COL-01).
//  2. Al terminar: el peso medido es el peso base y se publica el peso cada 1 s.
//  3. Si |peso - base| / base >= 70 % en 3 lecturas seguidas: suena el buzzer y se publica
//     alarma_decremento / alarma_incremento (HU-COL-02). Sigue sonando hasta desactivar (HU-COL-03).
//  4. Todo esto funciona aunque se caiga el WiFi; los eventos pendientes se envían al reconectar.
//
// Monitor serie (115200): escribe "ayuda" para ver los comandos de prueba (celdas, calibración, buzzer...).
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"
#include "bascula.h"
#include "buzzer.h"
#include "red.h"
#include "tiempo.h"

enum Fase { INACTIVO, CUENTA_REGRESIVA, MIDIENDO };
static const char *const NOMBRE_FASE[] = {"inactivo", "cuenta_regresiva", "midiendo"};

static bool monitoreo = false;
static Fase fase = INACTIVO;
static unsigned long inicioCuenta = 0; // millis() al activar (la cuenta funciona sin internet)
static float pesoBase = 0;
static bool alarma = false;
static int seguidas = 0;               // lecturas seguidas fuera del 70 %

// ---------- Eventos pendientes (si no hay conexión, se envían al reconectar) ----------

struct Evento {
  char tipo[20];
  float peso, pesoBase;
  int variacion;
  int64_t ms; // hora del evento (0 = todavía no había hora de internet)
};
static const int MAX_PENDIENTES = 4;
static Evento pendientes[MAX_PENDIENTES];
static int cantidadPendientes = 0;

static double redondear2(float v) { return round(v * 100.0) / 100.0; }

static bool publicarEvento(const Evento &e) {
  JsonDocument doc;
  doc["tipo"] = e.tipo;
  JsonObject d = doc["detalle"].to<JsonObject>();
  if (strcmp(e.tipo, "peso_base") != 0) {
    d["peso"] = redondear2(e.peso);
    d["peso_base"] = redondear2(e.pesoBase);
    d["variacion"] = e.variacion;
  } else {
    d["peso_base"] = redondear2(e.pesoBase);
  }
  char ts[25];
  horaIso(e.ms ? e.ms : ahoraMs(), ts);
  doc["ts"] = ts;
  char json[192];
  serializeJson(doc, json, sizeof(json));
  if (!redPublicar("eventos", json, false)) return false;
  Serial.printf("[mqtt] evento -> %s\n", json);
  return true;
}

static void enviarEvento(const char *tipo, float peso, float base, int variacion) {
  Evento e = {};
  strncpy(e.tipo, tipo, sizeof(e.tipo) - 1);
  e.peso = peso;
  e.pesoBase = base;
  e.variacion = variacion;
  e.ms = horaLista() ? ahoraMs() : 0;
  if (publicarEvento(e)) return;
  if (cantidadPendientes == MAX_PENDIENTES) { // lleno: se descarta el más viejo
    memmove(pendientes, pendientes + 1, sizeof(Evento) * (MAX_PENDIENTES - 1));
    cantidadPendientes--;
  }
  pendientes[cantidadPendientes++] = e;
  Serial.printf("[evento] %s guardado: se enviará al volver la conexión\n", tipo);
}

static void enviarPendientes() {
  while (cantidadPendientes > 0 && publicarEvento(pendientes[0])) {
    memmove(pendientes, pendientes + 1, sizeof(Evento) * (cantidadPendientes - 1));
    cantidadPendientes--;
  }
}

// ---------- estado (retenido, al conectarse y después de CADA cambio) ----------

static void publicarEstado() {
  JsonDocument doc;
  doc["tipo"] = "colchon";
  doc["online"] = true;
  doc["monitoreo"] = monitoreo;
  doc["fase"] = NOMBRE_FASE[fase];
  if (fase == CUENTA_REGRESIVA && horaLista()) {
    char hasta[25];
    long restante = (long)CUENTA_REGRESIVA_MS - (long)(millis() - inicioCuenta);
    horaIso(ahoraMs() + (restante > 0 ? restante : 0), hasta);
    doc["cuenta_hasta"] = hasta;
  } else {
    doc["cuenta_hasta"] = nullptr;
  }
  if (fase == MIDIENDO) doc["peso_base"] = redondear2(pesoBase);
  else doc["peso_base"] = nullptr;
  doc["alarma"] = alarma;
  char json[256];
  serializeJson(doc, json, sizeof(json));
  if (redPublicar("estado", json, true)) Serial.printf("[mqtt] estado -> %s\n", json);
}

// ---------- Monitoreo ----------

static void activar() {
  if (monitoreo) {
    Serial.println("[monitoreo] ya estaba activo: se ignora la orden");
    return;
  }
  basculaTarar(); // el colchón vacío pasa a ser 0 kg
  monitoreo = true;
  fase = CUENTA_REGRESIVA;
  inicioCuenta = millis();
  pesoBase = 0;
  alarma = false;
  seguidas = 0;
  buzzerAlarma(false);
  Serial.printf("[monitoreo] ACTIVADO: cuenta regresiva de %lu s. Coloca al bebé ahora.\n", CUENTA_REGRESIVA_MS / 1000);
  publicarEstado();
}

static void desactivar() {
  bool sonaba = alarma;
  monitoreo = false;
  fase = INACTIVO;
  alarma = false;
  seguidas = 0;
  buzzerAlarma(false);
  Serial.printf("[monitoreo] DESACTIVADO%s\n", sonaba ? " (alarma apagada)" : "");
  publicarEstado();
}

static void terminarCuenta() {
  float base = basculaUltimoPeso();
  if (base < 0) base = 0;
  pesoBase = redondear2(base);
  fase = MIDIENDO;
  seguidas = 0;
  Serial.printf("[monitoreo] cuenta regresiva terminada. PESO BASE: %.2f kg. Midiendo cada segundo.\n", pesoBase);
  publicarEstado();
  enviarEvento("peso_base", 0, pesoBase, 0);
}

// Una vez por segundo mientras se mide: publica el peso y aplica la regla del 70 %.
static void medir(float kg) {
  float peso = kg < 0 ? 0 : redondear2(kg);
  char ts[25];
  horaIso(ahoraMs(), ts);
  char json[96];
  snprintf(json, sizeof(json), "{\"tipo\":\"peso\",\"valor\":%.2f,\"unidad\":\"kg\",\"ts\":\"%s\"}", peso, ts);
  redPublicar("lecturas", json, false); // sin conexión, la lectura se pierde (la alarma sigue funcionando)

  if (alarma) {
    Serial.printf("[peso] %.2f kg (ALARMA SONANDO: desactiva el monitoreo para apagarla)\n", peso);
    return;
  }
  float divisor = pesoBase < PESO_MINIMO_BASE ? PESO_MINIMO_BASE : pesoBase;
  float variacion = (peso - pesoBase) / divisor;
  seguidas = fabs(variacion) >= UMBRAL_VARIACION ? seguidas + 1 : 0;
  Serial.printf("[peso] %.2f kg (base %.2f, cambio %+.0f %%, fuera de rango %d de %d)\n", peso, pesoBase,
                variacion * 100, seguidas, LECTURAS_SEGUIDAS);

  if (seguidas >= LECTURAS_SEGUIDAS) {
    alarma = true;
    buzzerAlarma(true);
    const char *tipo = variacion < 0 ? "alarma_decremento" : "alarma_incremento";
    Serial.printf("[monitoreo] 🚨 ALARMA (%s): %.2f kg frente a una base de %.2f kg\n", tipo, peso, pesoBase);
    publicarEstado();
    enviarEvento(tipo, peso, pesoBase, (int)lround(variacion * 100));
  }
}

// ---------- Comandos del backend ----------

static void alComando(const uint8_t *datos, unsigned int largo) {
  JsonDocument doc;
  if (deserializeJson(doc, datos, largo)) {
    Serial.println("[mqtt] comando ignorado: no es JSON válido");
    return;
  }
  const char *accion = doc["accion"] | "";
  Serial.printf("[mqtt] comando recibido: %s\n", accion);
  if (strcmp(accion, "activar_monitoreo") == 0) activar();
  else if (strcmp(accion, "desactivar_monitoreo") == 0) desactivar();
  else Serial.println("[mqtt] acción desconocida: se ignora");
}

static void alConectar() {
  publicarEstado();
  enviarPendientes();
}

// ---------- Comandos del monitor serie (pruebas a mano) ----------

static void mostrarAyuda() {
  Serial.println();
  Serial.println("===== Comandos del colchón (escríbelos en el monitor serie y Enter) =====");
  Serial.println("  crudo          prende/apaga el valor crudo del HX711 cada segundo (prueba de las 4 celdas)");
  Serial.println("  peso           prende/apaga el peso en kg cada segundo");
  Serial.println("  tara           el peso actual pasa a ser 0 kg (con el colchón vacío)");
  Serial.println("  calibrar 2.5   con un peso conocido encima (en kg), calcula y guarda el factor");
  Serial.println("  pitido         prueba del buzzer: dice si es activo o pasivo");
  Serial.println("  buzzer activo | buzzer pasivo    guarda el tipo de buzzer");
  Serial.println("  activar | desactivar             monitoreo local (igual que desde la plataforma)");
  Serial.println("  estado         muestra el estado actual");
  Serial.println("==========================================================================");
}

static void mostrarEstado() {
  Serial.printf("[estado] monitoreo=%s fase=%s peso_base=%.2f alarma=%s | peso ahora=%.2f kg | báscula %s | "
                "buzzer %s | %s | eventos pendientes: %d\n",
                monitoreo ? "sí" : "no", NOMBRE_FASE[fase], pesoBase, alarma ? "SÍ" : "no", basculaUltimoPeso(),
                basculaFunciona() ? "ok" : "SIN DATOS", buzzerEsPasivo() ? "pasivo" : "activo",
                redConectada() ? "conectado al backend" : "sin conexión al backend", cantidadPendientes);
}

static void ejecutarSerie(String linea) {
  linea.trim();
  linea.toLowerCase();
  if (!linea.length()) return;
  Serial.printf("> %s\n", linea.c_str());
  if (linea == "ayuda" || linea == "?") mostrarAyuda();
  else if (linea == "crudo") {
    basculaVerCrudo(!basculaViendoCrudo());
    Serial.println(basculaViendoCrudo() ? "[bascula] mostrando valor crudo. Presiona cada esquina: el número "
                                          "debe SUBIR en las 4." : "[bascula] valor crudo oculto");
  } else if (linea == "peso") {
    basculaVerPeso(!basculaViendoPeso());
    Serial.println(basculaViendoPeso() ? "[bascula] mostrando peso" : "[bascula] peso oculto");
  } else if (linea == "tara") {
    if (monitoreo) Serial.println("[bascula] desactiva el monitoreo antes de tarar a mano");
    else basculaTarar();
  } else if (linea.startsWith("calibrar")) {
    if (monitoreo) Serial.println("[bascula] desactiva el monitoreo antes de calibrar");
    else basculaCalibrar(linea.substring(8).toFloat());
  } else if (linea == "pitido") buzzerProbar();
  else if (linea == "buzzer activo") buzzerTipo(false);
  else if (linea == "buzzer pasivo") buzzerTipo(true);
  else if (linea == "activar") activar();
  else if (linea == "desactivar") desactivar();
  else if (linea == "estado") mostrarEstado();
  else Serial.println("Comando desconocido. Escribe \"ayuda\".");
}

// Un comando termina con Enter, o cuando dejan de llegar letras por medio segundo
// (algunos monitores serie envían el texto sin Enter: "Line ending: None").
static void leerSerie() {
  static String linea;
  static unsigned long ultimaLetra = 0;
  while (Serial.available()) {
    char c = Serial.read();
    ultimaLetra = millis();
    if (c == '\n' || c == '\r') {
      ejecutarSerie(linea);
      linea = "";
    } else if (linea.length() < 40) {
      linea += c;
    }
  }
  if (linea.length() && millis() - ultimaLetra > 500) {
    ejecutarSerie(linea);
    linea = "";
  }
}

// ---------- Programa principal ----------

void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println("===== Colchón inteligente (" CODIGO ") =====");
  basculaIniciar();
  buzzerIniciar();
  redIniciar(alComando, alConectar);
  mostrarAyuda();
}

void loop() {
  redActualizar();
  basculaActualizar();
  buzzerActualizar();
  leerSerie();

  if (fase == CUENTA_REGRESIVA && !basculaTarando() && millis() - inicioCuenta >= CUENTA_REGRESIVA_MS) {
    terminarCuenta();
  }
  float kg;
  if (basculaLectura(kg) && fase == MIDIENDO) medir(kg);
}
