// Buzzer de la alarma en GPIO25 (directo con resistencia de 220 Ω).
#pragma once

void buzzerIniciar();
void buzzerActualizar();          // llamar en cada vuelta de loop()
void buzzerAlarma(bool sonando);  // alarma intermitente (0.5 s sí, 0.5 s no) hasta apagarla
void buzzerProbar();              // prueba: nivel fijo 1.5 s y luego tono 1.5 s (¿activo o pasivo?)
void buzzerTipo(bool pasivo);     // elige el tipo de buzzer y lo guarda en el ESP32
bool buzzerEsPasivo();
