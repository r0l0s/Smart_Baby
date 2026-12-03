// Comunicación de audio con la plataforma (HU-CUN-10), tipo walkie-talkie:
//  - Micrófono -> plataforma: muestras de 8 bits a 8000 Hz, en bloques por MQTT (audio/subida).
//  - Plataforma -> parlante: llega por MQTT (audio/bajada) y suena por el DAC.
// Mientras llega la voz del usuario, el micrófono se pausa para no devolverle su propia voz.
#pragma once
#include <stdint.h>

void comunicacionIniciar();
void comunicacionActivar(bool activa);
bool comunicacionActiva();
// Voz recibida desde la plataforma.
void comunicacionRecibir(const uint8_t *datos, unsigned int largo);
// Llamar en cada vuelta de loop(): envía los bloques del micrófono que estén listos.
void comunicacionActualizar();
