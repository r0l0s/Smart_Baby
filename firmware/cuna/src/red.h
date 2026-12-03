// Conexión de la cuna con la plataforma: WiFi -> hora de internet (NTP) -> broker MQTT.
// Todo avanza un poquito en cada llamada a redActualizar(), sin trabar el programa,
// y se reconecta solo si se pierde la red o el broker.
#pragma once
#include <stdint.h>

// alComando: se llama con cada mensaje recibido en dispositivos/CODIGO/comandos.
// alConectar: se llama cada vez que se conecta (o reconecta) al broker.
void redIniciar(void (*alComando)(const uint8_t *datos, unsigned int largo), void (*alConectar)());
void redActualizar();
bool redConectada();
// Publica en dispositivos/CODIGO/<subtopico>. Devuelve false si no hay conexión.
bool redPublicar(const char *subtopico, const char *json, bool retenido);
bool redPublicarBinario(const char *subtopico, const uint8_t *datos, unsigned int largo);
// Audio que llega en dispositivos/CODIGO/audio/bajada (comunicación con el bebé).
void redAlRecibirAudio(void (*alAudio)(const uint8_t *datos, unsigned int largo));
