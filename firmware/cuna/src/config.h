// Configuración fija de la cuna: pines y constantes.
// Los datos de las redes WiFi van en secrets.h, no aquí.
#pragma once

// Código del dispositivo: se usa en todos los tópicos MQTT (dispositivos/cuna-real-01/...).
#define CODIGO "cuna-real-01"

// ---- Pines (ver tabla en CLAUDE.md; no cambiar sin revisar el cableado) ----
const int PIN_LUZ = 27;       // luz de noche: PWM -> transistor KTN2222A
const int PIN_PARLANTE = 25;  // DAC canal 0 -> amplificador TDA2050
const int PIN_DHT = 33;       // DHT11 (temperatura y humedad)
const int PIN_PIR = 32;       // sensor de movimiento PIR
const int PIN_MICROFONO = 35; // módulo de sonido (salida analógica), solo entrada
const int PIN_BOTON = 0;      // botón BOOT de la placa: botón manual de la luz

// ---- Luz de noche ----
const int LUZ_FRECUENCIA_HZ = 1000; // PWM a 1 kHz
const int LUZ_RESOLUCION_BITS = 8;  // brillo de 0 a 255
// Brillo de cada nivel de la plataforma (1, 2, 3). Ajustar a ojo.
const int LUZ_BRILLO[3] = {26, 90, 255};

// ---- DHT11 ----
const unsigned long DHT_INTERVALO_MS = 2000; // el DHT11 no se puede leer más de una vez cada 2 s

// ---- PIR ----
const unsigned long PIR_CALENTAMIENTO_MS = 60000; // el PIR necesita ~60 s al encenderse

// ---- Sonidos ----
const int SONIDO_FRECUENCIA_HZ = 16000; // muestras por segundo enviadas al DAC
// Volumen digital de 0.0 a 1.0. El TDA2050 es muy potente: empieza bajo y sube con su perilla.
const float SONIDO_VOLUMEN = 0.35f;

// ---- Comunicación de audio (HU-CUN-10) ----
const int AUDIO_FRECUENCIA_HZ = 8000; // muestras por segundo en ambos sentidos (PCM 8 bits)
const int AUDIO_BLOQUE = 256;         // muestras por mensaje MQTT del micrófono (32 ms)
const float VOZ_VOLUMEN = 0.8f;       // volumen de la voz del usuario en el parlante (0.0 a 1.0)
const float MIC_GANANCIA = 4.0f;      // amplificación del micrófono (subir si se oye muy bajo, bajar si distorsiona)
// Filtro del micrófono: quita los sonidos más graves que esto (el zumbido eléctrico de 60 Hz).
// La voz se entiende bien sin ellos (las llamadas telefónicas también los quitan).
const float MIC_FILTRO_HZ = 200.0f;
// Mientras llega voz de la plataforma, el micrófono se pausa (evita que el parlante se oiga de vuelta).
const unsigned long MIC_PAUSA_AL_HABLAR_MS = 400;

// ---- Red ----
const unsigned long WIFI_ESPERA_MS = 15000; // tiempo para conectarse a una red antes de probar otra
const unsigned long MQTT_REINTENTO_MS = 5000; // reintento de conexión al broker
const int MQTT_TAMANO_BUFFER = 4096; // alcanza para 50 movimientos + temperatura + humedad
