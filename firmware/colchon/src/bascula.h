// Báscula: HX711 con las 4 celdas de carga. Toma todas las muestras que da el HX711 (10 por segundo)
// sin trabar el programa y entrega UN promedio por segundo.
#pragma once

void basculaIniciar();
void basculaActualizar(); // llamar en cada vuelta de loop()

// true una vez por segundo, cuando hay un promedio nuevo. kg = peso neto (puede ser negativo).
bool basculaLectura(float &kg);
float basculaUltimoPeso(); // último promedio en kg (neto, desde la última tara)
bool basculaFunciona();    // false si el HX711 no envía datos (cableado)

void basculaTarar();                    // el próximo segundo de muestras pasa a ser el "cero"
bool basculaTarando();
void basculaCalibrar(float kgConocido); // usa los próximos 3 s con un peso conocido encima
void basculaVerCrudo(bool ver);         // imprime cada segundo el valor crudo (prueba de las celdas)
void basculaVerPeso(bool ver);          // imprime cada segundo el peso en kg
bool basculaViendoCrudo();
bool basculaViendoPeso();
