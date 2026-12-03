// Sensor DHT11 de la cuna: temperatura (HU-CUN-02) y humedad (HU-CUN-03).
#pragma once

void ambienteIniciar();
// Llamar en cada vuelta de loop(): lee el sensor cada 2 s (el DHT11 no permite más rápido).
void ambienteActualizar();
// true cuando ya hubo al menos una lectura válida.
bool ambienteListo();
float ambienteTemperatura(); // °C, última lectura válida
float ambienteHumedad();     // %, última lectura válida
