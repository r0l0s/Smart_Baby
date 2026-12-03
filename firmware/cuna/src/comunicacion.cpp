#include <Arduino.h>
#include <esp_timer.h>
#include "config.h"
#include "comunicacion.h"
#include "sonidos.h"
#include "red.h"

static volatile bool activa = false;
static volatile unsigned long ultimaVoz = 0; // millis() de la última voz recibida
static esp_timer_handle_t temporizador = nullptr;

// Cola de bloques del micrófono: el temporizador llena bloques y el loop() los envía.
// Varios bloques dan un margen (~250 ms) por si el WiFi se atrasa un momento.
static const int BLOQUES = 8;
static uint8_t bloques[BLOQUES][AUDIO_BLOQUE];
static volatile int bloqueLlenando = 0; // lo usa el temporizador
static volatile int bloqueEnviar = 0;   // lo usa el loop()
static volatile int posicion = 0;
static float promedio = -1; // nivel de reposo del micrófono (se resta para quedarse solo con el sonido)

static unsigned long enviados = 0, recibidos = 0, marcaInforme = 0;
static volatile unsigned long tomadas = 0, perdidos = 0; // diagnóstico
// Diagnóstico del micrófono: valores crudos (0 a 4095) desde el último informe.
static volatile int crudoMin = 4095, crudoMax = 0;
static unsigned long marcaDiagnostico = 0;

// ---------- Filtro pasa-altos (quita el zumbido de 60 Hz) ----------
// Dos filtros "biquad" iguales en cadena: dejan pasar la voz y bajan mucho los graves
// (60 Hz queda unas 100 veces más bajo). Los coeficientes se calculan en comunicacionIniciar().
struct Biquad {
  float x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  float procesar(float x);
};
static float b0, b1, b2, a1, a2;
float Biquad::procesar(float x) {
  float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
  x2 = x1; x1 = x;
  y2 = y1; y1 = y;
  return y;
}
static Biquad filtro1, filtro2;

static void calcularFiltro() {
  // Fórmulas estándar de un pasa-altos Butterworth de 2.º orden (Audio EQ Cookbook).
  float w0 = 2 * PI * MIC_FILTRO_HZ / AUDIO_FRECUENCIA_HZ;
  float alfa = sinf(w0) / (2 * 0.7071f);
  float a0 = 1 + alfa;
  b0 = (1 + cosf(w0)) / 2 / a0;
  b1 = -(1 + cosf(w0)) / a0;
  b2 = b0;
  a1 = -2 * cosf(w0) / a0;
  a2 = (1 - alfa) / a0;
}

// Se ejecuta 8000 veces por segundo: lee una muestra del micrófono.
static void leerMicrofono(void *) {
  if (!activa) return;
  if (millis() - ultimaVoz < MIC_PAUSA_AL_HABLAR_MS) return; // el usuario está hablando
  int crudo = analogRead(PIN_MICROFONO); // 0 a 4095
  tomadas++;
  if (crudo < crudoMin) crudoMin = crudo;
  if (crudo > crudoMax) crudoMax = crudo;
  if (promedio < 0) promedio = crudo;
  promedio += (crudo - promedio) * (1.0f / 512);
  float limpio = filtro2.procesar(filtro1.procesar(crudo - promedio)); // sin zumbido de 60 Hz
  float s = limpio / 2048.0f * MIC_GANANCIA;
  if (s > 1) s = 1;
  if (s < -1) s = -1;
  bloques[bloqueLlenando][posicion] = (uint8_t)(128 + s * 127);
  if (++posicion == AUDIO_BLOQUE) {
    posicion = 0;
    int siguiente = (bloqueLlenando + 1) % BLOQUES;
    if (siguiente == bloqueEnviar) perdidos++; // cola llena: se reescribe este mismo bloque
    else bloqueLlenando = siguiente;
  }
}

void comunicacionIniciar() {
  calcularFiltro();
  analogRead(PIN_MICROFONO); // prepara el ADC antes de usarlo desde el temporizador
  esp_timer_create_args_t args = {};
  args.callback = leerMicrofono;
  args.name = "microfono";
  esp_timer_create(&args, &temporizador);
  esp_timer_start_periodic(temporizador, 1000000 / AUDIO_FRECUENCIA_HZ); // cada 125 µs
  Serial.printf("[audio] listo (micrófono en GPIO%d, %d Hz, filtro de graves bajo %.0f Hz)\n", PIN_MICROFONO,
                AUDIO_FRECUENCIA_HZ, MIC_FILTRO_HZ);
}

void comunicacionActivar(bool nueva) {
  if (nueva == activa) return;
  posicion = 0;
  bloqueLlenando = bloqueEnviar = 0;
  promedio = -1;
  filtro1 = Biquad();
  filtro2 = Biquad();
  enviados = recibidos = tomadas = perdidos = 0;
  marcaInforme = millis();
  activa = nueva;
  Serial.printf("[audio] comunicación %s\n", activa ? "INICIADA: micrófono encendido" : "FINALIZADA: micrófono apagado");
}

bool comunicacionActiva() { return activa; }

void comunicacionRecibir(const uint8_t *datos, unsigned int largo) {
  if (!activa) return;
  ultimaVoz = millis();
  recibidos += largo;
  sonidosVozAgregar(datos, largo);
}

void comunicacionActualizar() {
  if (!activa) return;
  // Envía todos los bloques completos que haya en la cola.
  while (bloqueEnviar != bloqueLlenando) {
    if (!redPublicarBinario("audio/subida", bloques[bloqueEnviar], AUDIO_BLOQUE)) break; // sin conexión
    enviados += AUDIO_BLOQUE;
    bloqueEnviar = (bloqueEnviar + 1) % BLOQUES;
  }
  // Cada 300 ms: voltaje crudo del micrófono (para calibrar el módulo con tools/audio.mjs nivel).
  // AO debe quedar a media escala (~1.65 V) en silencio y moverse al hablar.
  if (millis() - marcaDiagnostico >= 300) {
    marcaDiagnostico = millis();
    char json[96];
    snprintf(json, sizeof(json), "{\"reposo\":%d,\"min\":%d,\"max\":%d}", (int)promedio, crudoMin, crudoMax);
    redPublicar("audio/diagnostico", json, false);
    crudoMin = 4095;
    crudoMax = 0;
  }
  // Informe cada 5 s: cuánto audio va y viene (lo ideal: ~8000 muestras/s enviadas).
  if (millis() - marcaInforme >= 5000) {
    float seg = (millis() - marcaInforme) / 1000.0f;
    Serial.printf("[audio] micrófono -> plataforma: %.0f muestras/s (leídas %.0f/s, bloques perdidos %lu)"
                  " | plataforma -> parlante: %.0f muestras/s\n",
                  enviados / seg, tomadas / seg, perdidos, recibidos / seg);
    enviados = recibidos = tomadas = perdidos = 0;
    marcaInforme = millis();
  }
}
