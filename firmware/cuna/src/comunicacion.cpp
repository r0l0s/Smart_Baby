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

// Se ejecuta 8000 veces por segundo: lee una muestra del micrófono.
static void leerMicrofono(void *) {
  if (!activa) return;
  if (millis() - ultimaVoz < MIC_PAUSA_AL_HABLAR_MS) return; // el usuario está hablando
  int crudo = analogRead(PIN_MICROFONO); // 0 a 4095
  tomadas++;
  if (promedio < 0) promedio = crudo;
  promedio += (crudo - promedio) * (1.0f / 512);
  float s = (crudo - promedio) / 2048.0f * MIC_GANANCIA;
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
  analogRead(PIN_MICROFONO); // prepara el ADC antes de usarlo desde el temporizador
  esp_timer_create_args_t args = {};
  args.callback = leerMicrofono;
  args.name = "microfono";
  esp_timer_create(&args, &temporizador);
  esp_timer_start_periodic(temporizador, 1000000 / AUDIO_FRECUENCIA_HZ); // cada 125 µs
  Serial.printf("[audio] listo (micrófono en GPIO%d, %d Hz)\n", PIN_MICROFONO, AUDIO_FRECUENCIA_HZ);
}

void comunicacionActivar(bool nueva) {
  if (nueva == activa) return;
  posicion = 0;
  bloqueLlenando = bloqueEnviar = 0;
  promedio = -1;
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
