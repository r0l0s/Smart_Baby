#include <Arduino.h>
#include <Preferences.h>
#include "config.h"
#include "buzzer.h"

static Preferences memoria;
static bool pasivo = BUZZER_PASIVO;
static bool conTono = false; // el pin está en modo "tono" (LEDC) o en modo "nivel fijo"
static bool alarma = false;
static unsigned long marcaAlarma = 0;

// Prueba: 0 = sin prueba, 1 = nivel fijo, 2 = silencio, 3 = tono
static int pasoPrueba = 0;
static unsigned long marcaPrueba = 0;

static void modoTono(bool tono) {
  if (tono == conTono) return;
  if (conTono) ledcDetach(PIN_BUZZER);
  if (tono) ledcAttach(PIN_BUZZER, BUZZER_TONO_HZ, 8);
  else {
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);
  }
  conTono = tono;
}

static void sonar(bool encendido) {
  if (conTono) ledcWriteTone(PIN_BUZZER, encendido ? BUZZER_TONO_HZ : 0);
  else digitalWrite(PIN_BUZZER, encendido ? HIGH : LOW);
}

void buzzerIniciar() {
  memoria.begin("buzzer", false);
  pasivo = memoria.getBool("pasivo", BUZZER_PASIVO);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  conTono = false;
  modoTono(pasivo);
  sonar(false);
  Serial.printf("[buzzer] GPIO%d, tipo %s\n", PIN_BUZZER, pasivo ? "PASIVO (tono de 2700 Hz)" : "ACTIVO (nivel fijo)");
}

void buzzerAlarma(bool sonando) {
  if (sonando == alarma) return;
  alarma = sonando;
  marcaAlarma = millis();
  if (pasoPrueba) pasoPrueba = 0; // la alarma tiene prioridad sobre la prueba
  modoTono(pasivo);
  sonar(sonando);
  Serial.println(sonando ? "[buzzer] ALARMA SONANDO" : "[buzzer] alarma apagada");
}

void buzzerProbar() {
  if (alarma) {
    Serial.println("[buzzer] la alarma está sonando: desactiva el monitoreo antes de probar");
    return;
  }
  Serial.println("[buzzer] PRUEBA paso 1 de 2: nivel alto fijo por 1.5 s. Si suena AQUÍ, el buzzer es ACTIVO.");
  modoTono(false);
  sonar(true);
  pasoPrueba = 1;
  marcaPrueba = millis();
}

void buzzerTipo(bool nuevo) {
  pasivo = nuevo;
  memoria.putBool("pasivo", pasivo);
  if (!alarma && !pasoPrueba) {
    modoTono(pasivo);
    sonar(false);
  }
  Serial.printf("[buzzer] tipo guardado: %s\n", pasivo ? "PASIVO (tono)" : "ACTIVO (nivel fijo)");
}

bool buzzerEsPasivo() { return pasivo; }

void buzzerActualizar() {
  if (pasoPrueba) {
    unsigned long t = millis() - marcaPrueba;
    if (pasoPrueba == 1 && t >= 1500) {
      sonar(false);
      pasoPrueba = 2;
      marcaPrueba = millis();
    } else if (pasoPrueba == 2 && t >= 1000) {
      Serial.println("[buzzer] PRUEBA paso 2 de 2: tono de 2700 Hz por 1.5 s. Si SOLO sonó aquí, es PASIVO.");
      modoTono(true);
      sonar(true);
      pasoPrueba = 3;
      marcaPrueba = millis();
    } else if (pasoPrueba == 3 && t >= 1500) {
      sonar(false);
      modoTono(pasivo);
      sonar(false);
      pasoPrueba = 0;
      Serial.println("[buzzer] prueba terminada. Escribe \"buzzer activo\" o \"buzzer pasivo\" según lo que oíste.");
    }
    return;
  }
  if (!alarma) return;
  // Pitido intermitente: 0.5 s encendido, 0.5 s apagado.
  bool encendido = ((millis() - marcaAlarma) / ALARMA_PITIDO_MS) % 2 == 0;
  static bool anterior = true;
  if (encendido != anterior) {
    sonar(encendido);
    anterior = encendido;
  }
}
