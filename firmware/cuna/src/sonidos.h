// Sonidos pregrabados de la cuna (HU-CUN-09), por el DAC (GPIO25) hacia el amplificador.
// Los sonidos se generan en el momento (no hay archivos de audio) y suenan en bucle
// en una tarea aparte, así el resto del programa sigue funcionando.
#pragma once

void sonidosIniciar();
// id: cancion_cuna, ruido_blanco, lluvia, olas, latido. nullptr = detener.
// Devuelve false si el id no existe (no cambia nada).
bool sonidosReproducir(const char *id);
// id del sonido que suena, o nullptr si no suena ninguno.
const char *sonidosActual();
