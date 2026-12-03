// Hora real (UTC) sincronizada por NTP, en el formato que espera el backend.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <sys/time.h>
#include <time.h>

// true cuando el reloj ya se sincronizó con internet (fecha posterior a 2023).
inline bool horaLista() { return time(nullptr) > 1700000000; }

// Hora actual en milisegundos desde 1970 (UTC).
inline int64_t ahoraMs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

// Escribe la hora en formato ISO-8601 UTC, ej. "2026-12-02T17:58:00.000Z". salida: al menos 25 caracteres.
inline void horaIso(int64_t ms, char *salida) {
  time_t seg = ms / 1000;
  struct tm t;
  gmtime_r(&seg, &t);
  snprintf(salida, 25, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
           t.tm_min, t.tm_sec, (int)(ms % 1000));
}
