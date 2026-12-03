#include <Arduino.h>
#include "config.h"
#include "movimiento.h"
#include "tiempo.h"

static int64_t cola[MOVIMIENTO_COLA_MAX];
static int cantidad = 0;
static bool registrando = false;
static bool estabaActivo = false; // nivel anterior del PIR, para detectar el cambio BAJO -> ALTO
static bool calentado = false;

void movimientoIniciar() {
  pinMode(PIN_PIR, INPUT);
  Serial.printf("[pir] calentando: las detecciones cuentan después de %lu s\n", PIR_CALENTAMIENTO_MS / 1000);
}

void movimientoActualizar() {
  if (!calentado) {
    if (millis() < PIR_CALENTAMIENTO_MS) return;
    calentado = true;
    estabaActivo = digitalRead(PIN_PIR) == HIGH;
    Serial.println("[pir] listo");
  }

  bool activo = digitalRead(PIN_PIR) == HIGH;
  bool nuevaDeteccion = activo && !estabaActivo; // solo cuenta el inicio de cada movimiento
  estabaActivo = activo;
  if (!nuevaDeteccion) return;

  if (!registrando) {
    Serial.println("[pir] movimiento (monitoreo apagado: no se registra)");
    return;
  }
  if (!horaLista()) {
    Serial.println("[pir] movimiento, pero aún no hay hora de internet: no se registra");
    return;
  }
  if (cantidad == MOVIMIENTO_COLA_MAX) {
    // Cola llena: se descarta la detección más antigua.
    memmove(cola, cola + 1, sizeof(cola[0]) * (MOVIMIENTO_COLA_MAX - 1));
    cantidad--;
  }
  cola[cantidad++] = ahoraMs();
  Serial.printf("[pir] MOVIMIENTO registrado (%d en cola)\n", cantidad);
}

void movimientoRegistrar(bool activo) {
  registrando = activo;
  cantidad = 0;
}

int movimientoCantidad() { return cantidad; }
int64_t movimientoHora(int i) { return cola[i]; }
void movimientoVaciar() { cantidad = 0; }
