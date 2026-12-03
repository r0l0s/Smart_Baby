#include <Arduino.h>
#include <DHT.h>
#include "config.h"
#include "ambiente.h"

static DHT dht(PIN_DHT, DHT11);
static unsigned long ultimaLectura = 0;
static bool listo = false;
static float temperatura = 0;
static float humedad = 0;
static int fallosSeguidos = 0;

void ambienteIniciar() {
  // Diagnóstico: en reposo el módulo DHT11 mantiene la línea DATA en ALTO (3.3 V).
  pinMode(PIN_DHT, INPUT);
  if (digitalRead(PIN_DHT) == HIGH) {
    Serial.println("[dht11] línea DATA en ALTO: el módulo parece alimentado y conectado");
  } else {
    Serial.println("[dht11] línea DATA en BAJO: el módulo NO está alimentado o el cable DATA está suelto");
  }
  dht.begin();
  Serial.println("[dht11] listo, primera lectura en 2 s");
  ultimaLectura = millis();
}

void ambienteActualizar() {
  if (millis() - ultimaLectura < DHT_INTERVALO_MS) return;
  ultimaLectura = millis();

  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (isnan(t) || isnan(h)) {
    // Una lectura mala de vez en cuando es normal: se conserva el último valor bueno.
    fallosSeguidos++;
    Serial.printf("[dht11] lectura fallida (%d seguidas). Revisa el cable DATA (GPIO%d) y 3V3/GND\n",
                  fallosSeguidos, PIN_DHT);
    return;
  }
  fallosSeguidos = 0;
  bool cambio = !listo || t != temperatura || h != humedad;
  temperatura = t;
  humedad = h;
  listo = true;
  if (cambio) Serial.printf("[dht11] %.1f °C, %.0f %%\n", temperatura, humedad); // solo cuando cambia
}

bool ambienteListo() { return listo; }
float ambienteTemperatura() { return temperatura; }
float ambienteHumedad() { return humedad; }
