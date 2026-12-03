// Configuración fija del colchón: pines y constantes.
// Los datos de las redes WiFi van en secrets.h, no aquí.
#pragma once

// Código del dispositivo: se usa en todos los tópicos MQTT (dispositivos/colchon-real-01/...).
#define CODIGO "colchon-real-01"

// ---- Pines (ver tabla en CLAUDE.md; no cambiar sin revisar el cableado) ----
const int PIN_HX711_DT = 32;  // HX711 DT (datos)
const int PIN_HX711_SCK = 33; // HX711 SCK (reloj)
const int PIN_BUZZER = 25;    // buzzer, directo con resistencia de 220 Ω

// ---- Báscula (HX711 + 4 celdas de una báscula de baño) ----
// Cuántas "unidades del HX711" equivalen a 1 kg. Se mide con el comando "calibrar <kg>" del monitor
// serie: el valor medido se guarda solo en la memoria del ESP32 (no hace falta volver a subir el código).
// Este número es solo el valor inicial si nunca se calibró: es el que midió el equipo el 03/12/2026.
// Es negativo porque las celdas dan valores más bajos con más peso; el signo lo corrige.
const float FACTOR_CALIBRACION = -305221.7f;

// ---- Buzzer ----
// true = buzzer PASIVO (necesita un tono), false = buzzer ACTIVO (suena con un nivel alto fijo).
// El buzzer del colchón es PASIVO (confirmado con el comando "pitido"). Se cambia con "buzzer activo|pasivo".
const bool BUZZER_PASIVO = true;
const int BUZZER_TONO_HZ = 2700; // tono para el buzzer pasivo (2 a 4 kHz)
const unsigned long ALARMA_PITIDO_MS = 500; // la alarma suena 0.5 s y calla 0.5 s

// ---- Reglas del monitoreo (iguales a simulator/src/devices/colchon.js) ----
const unsigned long CUENTA_REGRESIVA_MS = 30000; // 30 s para colocar al bebé
const float UMBRAL_VARIACION = 0.70f;            // 70 % de cambio respecto al peso base
const int LECTURAS_SEGUIDAS = 3;                 // en 3 lecturas seguidas (un golpe aislado no cuenta)
const float PESO_MINIMO_BASE = 0.1f;             // kg: evita dividir entre 0 si el peso base es 0

// ---- Red ----
const unsigned long WIFI_ESPERA_MS = 15000;   // tiempo para conectarse a una red antes de probar otra
const unsigned long MQTT_REINTENTO_MS = 5000; // reintento de conexión al broker
const int MQTT_TAMANO_BUFFER = 512;           // el mensaje más grande (estado) mide ~150 bytes
