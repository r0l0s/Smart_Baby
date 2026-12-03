#include <Arduino.h>
#include <HX711.h>
#include <Preferences.h>
#include "config.h"
#include "bascula.h"

static HX711 hx;
static Preferences memoria; // guarda la tara y el factor de calibración

static double cero = 0;                       // valor crudo con el colchón vacío (tara)
static float factor = FACTOR_CALIBRACION;     // unidades crudas por kg

// Muestras del segundo actual
static long long suma = 0;
static int muestras = 0;
static unsigned long marcaVentana = 0;

static double ultimoCrudo = 0;
static bool hayLectura = false, nueva = false, funciona = false;
static unsigned long marcaAviso = 0;
static bool verCrudo = false, verPeso = false;

enum Pendiente { NADA, TARA, CALIBRAR };
static Pendiente pendiente = NADA;
static float kgCalibracion = 0;
static int segundosCalibracion = 0;
static double sumaCalibracion = 0;

static float aKg(double crudo) { return (float)((crudo - cero) / factor); }

void basculaIniciar() {
  hx.begin(PIN_HX711_DT, PIN_HX711_SCK, 128); // canal A, ganancia 128
  memoria.begin("bascula", false);
  cero = memoria.getDouble("cero", 0);
  factor = memoria.getFloat("factor", FACTOR_CALIBRACION);
  marcaVentana = millis();
  Serial.printf("[bascula] HX711 en DT=GPIO%d, SCK=GPIO%d. Factor de calibración: %.1f %s\n", PIN_HX711_DT,
                PIN_HX711_SCK, factor,
                memoria.isKey("factor") ? "(calibrado)" : "(SIN CALIBRAR: usa el comando \"calibrar <kg>\")");
}

void basculaActualizar() {
  // El HX711 avisa cuando tiene una muestra lista; leerla en ese momento tarda microsegundos.
  if (hx.is_ready()) {
    suma += hx.read();
    muestras++;
  }
  if (millis() - marcaVentana < 1000) return;
  marcaVentana = millis();

  if (muestras == 0) {
    funciona = false;
    hayLectura = false;
    if (millis() - marcaAviso > 5000) {
      marcaAviso = millis();
      Serial.println("[bascula] ¡el HX711 no envía datos! Revisa: DT->GPIO32, SCK->GPIO33, VCC->3V3, GND->GND");
    }
    return;
  }
  if (!funciona) Serial.printf("[bascula] HX711 funcionando (%d muestras por segundo)\n", muestras);
  funciona = true;
  double crudo = (double)suma / muestras;
  suma = 0;
  muestras = 0;
  ultimoCrudo = crudo;
  hayLectura = true;

  if (pendiente == TARA) {
    cero = crudo;
    memoria.putDouble("cero", cero);
    pendiente = NADA;
    Serial.printf("[bascula] tara lista: cero = %.0f (este peso ahora cuenta como 0 kg)\n", cero);
  } else if (pendiente == CALIBRAR) {
    sumaCalibracion += crudo;
    if (--segundosCalibracion == 0) {
      double promedio = sumaCalibracion / 3;
      double nuevo = (promedio - cero) / kgCalibracion;
      pendiente = NADA;
      if (fabs(nuevo) < 100) {
        Serial.println("[bascula] la lectura casi no cambió con el peso encima. ¿Pusiste el peso? ¿Hiciste "
                       "\"tara\" con el colchón vacío antes? Revisa también el cableado de las celdas.");
      } else {
        factor = nuevo;
        memoria.putFloat("factor", factor);
        Serial.printf("[bascula] CALIBRADA: factor = %.1f (guardado en el ESP32).\n", factor);
        Serial.printf("[bascula] Opcional: copia este valor en config.h -> FACTOR_CALIBRACION = %.1ff;\n", factor);
      }
    }
  }

  nueva = true;
  if (verCrudo) Serial.printf("[bascula] crudo: %.0f  (diferencia con la tara: %+.0f)\n", crudo, crudo - cero);
  if (verPeso) Serial.printf("[bascula] peso: %.2f kg\n", aKg(crudo));
}

bool basculaLectura(float &kg) {
  if (!nueva || !hayLectura) return false;
  nueva = false;
  kg = aKg(ultimoCrudo);
  return true;
}

float basculaUltimoPeso() { return hayLectura ? aKg(ultimoCrudo) : 0; }
bool basculaFunciona() { return funciona; }

void basculaTarar() {
  pendiente = TARA;
  Serial.println("[bascula] tarando (no toques el colchón un segundo)...");
}

bool basculaTarando() { return pendiente == TARA; }

void basculaCalibrar(float kgConocido) {
  if (kgConocido <= 0) {
    Serial.println("[bascula] uso: calibrar 2.5   (el peso conocido en kg, mayor que 0)");
    return;
  }
  kgCalibracion = kgConocido;
  segundosCalibracion = 3;
  sumaCalibracion = 0;
  pendiente = CALIBRAR;
  Serial.printf("[bascula] calibrando con %.3f kg: no toques el colchón 3 segundos...\n", kgConocido);
}

void basculaVerCrudo(bool ver) { verCrudo = ver; }
void basculaVerPeso(bool ver) { verPeso = ver; }
bool basculaViendoCrudo() { return verCrudo; }
bool basculaViendoPeso() { return verPeso; }
