// Los sonidos se calculan muestra por muestra (16 000 por segundo) en una tarea de FreeRTOS
// y se envían al DAC por DMA (el hardware los reproduce solo, sin trabarse).
#include <Arduino.h>
#include <math.h>
#include <driver/dac_continuous.h>
#include "config.h"
#include "sonidos.h"

static const char *const IDS[] = {"cancion_cuna", "ruido_blanco", "lluvia", "olas", "latido"};
static const int CANTIDAD_SONIDOS = 5;
static const float FS = SONIDO_FRECUENCIA_HZ;
static const float DOS_PI = 6.2831853f;

static dac_continuous_handle_t dac = nullptr;
static volatile int pedido = -1; // sonido pedido por la plataforma (-1 = ninguno)

// ---------- Estado de la generación (solo lo usa la tarea de audio) ----------
static int actual = -1;     // sonido que se está generando
static float ganancia = 0;  // sube/baja suave (50 ms) para evitar "clics" al empezar o detener
static uint32_t t = 0;      // muestras desde que empezó el sonido actual
static uint32_t semilla = 12345;
static float filtro1 = 0, filtro2 = 0;            // filtros de ruido (lluvia, olas, ruido blanco)
static float gotaFase = 0, gotaFrec = 0, gotaAmp = 0; // gota de lluvia que está sonando
static int nota = 0;        // canción: nota actual
static uint32_t notaInicio = 0;
static float notaFase = 0;

static float ruido() { // número al azar entre -1 y 1 (xorshift)
  semilla ^= semilla << 13;
  semilla ^= semilla >> 17;
  semilla ^= semilla << 5;
  return (semilla / 2147483648.0f) - 1.0f;
}

// ---------- Canción de cuna (Brahms, dominio público) ----------
// Frecuencias de las notas (Hz)
static const float DO4 = 261.63f, RE4 = 293.66f, MI4 = 329.63f, FA4 = 349.23f, SOL4 = 392.00f,
                   LA4 = 440.00f, SI4 = 493.88f, DO5 = 523.25f, SILENCIO = 0;
struct Nota { float frec; uint8_t tiempos; }; // tiempos = duración en corcheas
static const Nota MELODIA[] = {
    {MI4, 1}, {MI4, 1}, {SOL4, 4}, {MI4, 1}, {MI4, 1}, {SOL4, 4},
    {MI4, 1}, {SOL4, 1}, {DO5, 2}, {SI4, 2}, {LA4, 2}, {LA4, 2}, {SOL4, 2},
    {RE4, 1}, {MI4, 1}, {FA4, 2}, {RE4, 2}, {RE4, 1}, {MI4, 1}, {FA4, 4},
    {RE4, 1}, {FA4, 1}, {SI4, 1}, {LA4, 1}, {SOL4, 2}, {SI4, 2}, {DO5, 4},
    {DO4, 1}, {DO4, 1}, {DO5, 4}, {LA4, 1}, {FA4, 1}, {SOL4, 4},
    {MI4, 1}, {DO4, 1}, {FA4, 1}, {SOL4, 1}, {LA4, 2}, {SOL4, 2},
    {DO4, 1}, {DO4, 1}, {DO5, 4}, {LA4, 1}, {FA4, 1}, {SOL4, 4},
    {MI4, 1}, {DO4, 1}, {FA4, 1}, {MI4, 1}, {RE4, 1}, {DO4, 5}, {SILENCIO, 4},
};
static const int NOTAS = sizeof(MELODIA) / sizeof(MELODIA[0]);
static const float SEG_POR_CORCHEA = 0.3f;

static float cancionCuna() {
  uint32_t duracion = MELODIA[nota].tiempos * SEG_POR_CORCHEA * FS;
  uint32_t enNota = t - notaInicio;
  if (enNota >= duracion) { // siguiente nota (al final vuelve a empezar)
    nota = (nota + 1) % NOTAS;
    notaInicio = t;
    enNota = 0;
  }
  float f = MELODIA[nota].frec;
  if (f == SILENCIO) return 0;
  notaFase += DOS_PI * f / FS;
  if (notaFase > DOS_PI) notaFase -= DOS_PI;
  float seg = enNota / FS;
  float env = fminf(seg / 0.015f, 1.0f) * expf(-seg / 0.7f);      // ataque corto, se apaga lento
  float finNota = (duracion - enNota) / FS;
  if (finNota < 0.03f) env *= finNota / 0.03f;                     // termina en 0 (sin clic)
  float tono = sinf(notaFase) + 0.3f * sinf(2 * notaFase) + 0.1f * sinf(3 * notaFase); // sonido tipo caja de música
  return 0.7f * env * tono / 1.4f;
}

static float ruidoBlanco() {
  filtro1 += 0.5f * (ruido() - filtro1); // un poco suavizado para que no sea tan áspero
  return 0.8f * filtro1;
}

static float lluvia() {
  filtro1 += 0.35f * (ruido() - filtro1);
  if (gotaAmp < 0.01f && (semilla % 2500) == 0) { // de vez en cuando cae una gota
    gotaFrec = 1200 + (ruido() + 1) * 1100;
    gotaAmp = 0.3f + (ruido() + 1) * 0.15f;
  }
  gotaFase += DOS_PI * gotaFrec / FS;
  if (gotaFase > DOS_PI) gotaFase -= DOS_PI;
  float gota = gotaAmp * sinf(gotaFase);
  gotaAmp *= 0.9948f; // la gota se apaga en ~12 ms
  return 0.55f * filtro1 + gota;
}

static float olas() {
  float r = ruido();
  filtro1 += 0.02f * (r - filtro1); // ruido grave (rumor del mar)
  float seg = t / FS;
  float subida = 0.5f - 0.5f * cosf(DOS_PI * seg / 8.0f); // una ola cada 8 s
  float env = 0.1f + 0.9f * subida * subida;
  return env * (4.0f * filtro1 + 0.08f * r);
}

static float latido() {
  float seg = fmodf(t / FS, 0.8f); // ~75 latidos por minuto
  float s = 0;
  if (seg < 0.25f) s += expf(-seg / 0.06f) * (sinf(DOS_PI * 70 * seg) + 0.5f * sinf(DOS_PI * 140 * seg));       // "lub"
  float s2 = seg - 0.25f;
  if (s2 >= 0) s += 0.7f * expf(-s2 / 0.05f) * (sinf(DOS_PI * 55 * s2) + 0.5f * sinf(DOS_PI * 110 * s2));      // "dub"
  return 0.7f * s;
}

static float muestra(int sonido) {
  switch (sonido) {
    case 0: return cancionCuna();
    case 1: return ruidoBlanco();
    case 2: return lluvia();
    case 3: return olas();
    case 4: return latido();
    default: return 0;
  }
}

// ---------- Voz que llega de la plataforma (comunicación, HU-CUN-10) ----------
// Cola circular de muestras a 8000 Hz. La llena el loop() (MQTT) y la vacía la tarea de audio.
static const int VOZ_TAMANO = 8192;        // ~1 s de audio
static const int VOZ_COLCHON = 1200;       // espera ~150 ms de audio antes de empezar (absorbe retrasos de red)
static uint8_t voz[VOZ_TAMANO];
static volatile int vozEntrada = 0, vozSalida = 0;
static bool vozEsperando = true;
static float vozAnterior = 0, vozActual = 0;

static int vozDisponible() { return (vozEntrada - vozSalida + VOZ_TAMANO) % VOZ_TAMANO; }

void sonidosVozAgregar(const uint8_t *datos, unsigned int largo) {
  for (unsigned int i = 0; i < largo; i++) {
    int siguiente = (vozEntrada + 1) % VOZ_TAMANO;
    if (siguiente == vozSalida) return; // cola llena: se descarta el resto
    voz[vozEntrada] = datos[i];
    vozEntrada = siguiente;
  }
}

// Una muestra de voz para el DAC (16 000 Hz): cada muestra de 8000 Hz se usa dos veces, interpolando.
static float muestraVoz() {
  if (vozEsperando) {
    if (vozDisponible() < VOZ_COLCHON) return 0;
    vozEsperando = false;
  }
  if ((t & 1) == 0) {
    if (vozDisponible() == 0) { // se acabó la voz: silencio hasta juntar otro colchón
      vozEsperando = true;
      vozAnterior = vozActual = 0;
      return 0;
    }
    vozAnterior = vozActual;
    vozActual = (voz[vozSalida] - 128) / 128.0f;
    vozSalida = (vozSalida + 1) % VOZ_TAMANO;
    return (vozAnterior + vozActual) / 2;
  }
  return vozActual;
}

static void tareaAudio(void *) {
  static uint8_t bloque[512];
  while (true) {
    for (int i = 0; i < (int)sizeof(bloque); i++) {
      int deseado = pedido;
      if (deseado != actual) {
        // Cambio de sonido: primero baja el volumen del anterior, luego empieza el nuevo desde cero.
        ganancia -= 1.0f / (0.05f * FS);
        if (ganancia <= 0) {
          ganancia = 0;
          actual = deseado;
          t = 0; nota = 0; notaInicio = 0; notaFase = 0;
          filtro1 = filtro2 = 0; gotaAmp = 0;
        }
      } else if (actual >= 0 && ganancia < 1) {
        ganancia += 1.0f / (0.05f * FS);
      }
      float s = actual >= 0 ? muestra(actual) * ganancia * SONIDO_VOLUMEN : 0;
      s += muestraVoz() * VOZ_VOLUMEN; // voz de la plataforma (solo hay mientras la comunicación está activa)
      if (s > 1) s = 1;
      if (s < -1) s = -1;
      bloque[i] = (uint8_t)(128 + s * 127); // el DAC va de 0 a 255; 128 = silencio
      t++;
    }
    // Espera hasta que el DMA tenga espacio (bloquea solo esta tarea, no el loop()).
    dac_continuous_write(dac, bloque, sizeof(bloque), nullptr, -1);
  }
}

void sonidosIniciar() {
  dac_continuous_config_t cfg = {};
  cfg.chan_mask = DAC_CHANNEL_MASK_CH0; // canal 0 = GPIO25
  cfg.desc_num = 4;
  cfg.buf_size = 1024;
  cfg.freq_hz = SONIDO_FRECUENCIA_HZ;
  cfg.offset = 0;
  cfg.clk_src = DAC_DIGI_CLK_SRC_APLL; // el reloj por defecto no baja hasta 16 kHz
  cfg.chan_mode = DAC_CHANNEL_MODE_SIMUL;
  esp_err_t err = dac_continuous_new_channels(&cfg, &dac);
  if (err == ESP_OK) err = dac_continuous_enable(dac);
  if (err != ESP_OK) {
    Serial.printf("[sonido] ERROR al iniciar el DAC: %s\n", esp_err_to_name(err));
    dac = nullptr;
    return;
  }
  xTaskCreatePinnedToCore(tareaAudio, "audio", 4096, nullptr, 5, nullptr, 1);
  Serial.printf("[sonido] listo (DAC en GPIO%d, %d Hz, volumen %.0f %%)\n", PIN_PARLANTE, SONIDO_FRECUENCIA_HZ,
                SONIDO_VOLUMEN * 100);
}

bool sonidosReproducir(const char *id) {
  if (id == nullptr) {
    pedido = -1;
    Serial.println("[sonido] detenido");
    return true;
  }
  for (int i = 0; i < CANTIDAD_SONIDOS; i++) {
    if (strcmp(id, IDS[i]) == 0) {
      pedido = i;
      Serial.printf("[sonido] reproduciendo \"%s\"%s\n", id, dac ? "" : " (DAC sin iniciar: no se oirá)");
      return true;
    }
  }
  Serial.printf("[sonido] sonido desconocido \"%s\": se ignora\n", id);
  return false;
}

const char *sonidosActual() { return pedido >= 0 ? IDS[pedido] : nullptr; }
