// Sensor de movimiento PIR de la cuna (HU-CUN-06).
// Con el monitoreo activo, cada detección se guarda en una cola con su hora (UTC, en ms).
// La cola se envía completa cuando el backend pide los datos, y luego se vacía.
#pragma once
#include <stdint.h>

const int MOVIMIENTO_COLA_MAX = 50;

void movimientoIniciar();
// Llamar en cada vuelta de loop().
void movimientoActualizar();
// Encender/apagar el registro (monitoreo). Ambos vacían la cola.
void movimientoRegistrar(bool activo);
int movimientoCantidad();
// Hora de la detección i (0 = la más antigua), en milisegundos desde 1970 (UTC).
int64_t movimientoHora(int i);
void movimientoVaciar();
