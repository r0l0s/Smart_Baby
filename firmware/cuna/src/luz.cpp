#include <Arduino.h>
#include "config.h"
#include "luz.h"

static bool encendida = false;
static int nivel = 1;

void luzIniciar() {
  // Conecta el pin al generador PWM del ESP32 (1 kHz, 8 bits).
  ledcAttach(PIN_LUZ, LUZ_FRECUENCIA_HZ, LUZ_RESOLUCION_BITS);
  ledcWrite(PIN_LUZ, 0);
  Serial.println("[luz] lista (apagada)");
}

void luzAplicar(bool nuevaEncendida, int nuevoNivel) {
  if (nuevoNivel >= 1 && nuevoNivel <= 3) nivel = nuevoNivel;
  encendida = nuevaEncendida;
  int brillo = encendida ? LUZ_BRILLO[nivel - 1] : 0;
  ledcWrite(PIN_LUZ, brillo);
  if (encendida) {
    Serial.printf("[luz] encendida, nivel %d (brillo %d/255)\n", nivel, brillo);
  } else {
    Serial.println("[luz] apagada");
  }
}

bool luzEncendida() { return encendida; }
int luzNivel() { return nivel; }
