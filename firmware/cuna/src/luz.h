// Luz de noche de la cuna (HU-CUN-08): apagada o encendida en nivel 1, 2 o 3.
#pragma once

void luzIniciar();
// encendida = false apaga la luz. nivel = 1, 2 o 3 (otros valores se ignoran).
void luzAplicar(bool encendida, int nivel);
bool luzEncendida();
int luzNivel();
