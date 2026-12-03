#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include "config.h"
#include "secrets.h"
#include "red.h"
#include "tiempo.h"

static const int CANTIDAD_REDES = sizeof(REDES_WIFI) / sizeof(REDES_WIFI[0]);
static const char *const TOPICO_ESTADO = "dispositivos/" CODIGO "/estado";
static const char *const TOPICO_COMANDOS = "dispositivos/" CODIGO "/comandos";
// Last Will: si la cuna se desconecta de golpe, el broker publica esto por ella.
static const char *const MENSAJE_FUERA_DE_LINEA = "{\"tipo\":\"cuna\",\"online\":false}";

enum EstadoWifi { SIN_WIFI, BUSCANDO_REDES, CONECTANDO_WIFI, CON_WIFI };
static EstadoWifi estadoWifi = SIN_WIFI;
static int redElegida = -1;
static unsigned long marcaWifi = 0;
static unsigned long esperaWifi = 0; // pausa antes de volver a buscar redes

static bool horaPedida = false;
static unsigned long marcaHora = 0;
static bool horaAvisada = false;

static WiFiClient tcp;
static PubSubClient mqtt(tcp);
static Preferences memoria;           // guarda la IP del broker encontrada, para la próxima vez
static IPAddress broker;              // IP del broker en uso (0.0.0.0 = desconocida)
static int fallosBroker = 0;
static unsigned long marcaMqtt = 0;
static bool buscandoEnRed = false;    // probando las direcciones de la red una por una
static uint32_t buscarDesde = 0, buscarHasta = 0, buscarActual = 0;
static bool estabaConectado = false;

static void (*funcionComando)(const uint8_t *, unsigned int) = nullptr;
static void (*funcionConectar)() = nullptr;
static void (*funcionAudio)(const uint8_t *, unsigned int) = nullptr;
static const char *const TOPICO_AUDIO = "dispositivos/" CODIGO "/audio/bajada";

void redAlRecibirAudio(void (*alAudio)(const uint8_t *, unsigned int)) { funcionAudio = alAudio; }

// Compara nombres de red sin fijarse en espacios, mayúsculas ni el apóstrofo "curvo" (’) del iPhone.
static String normalizar(String s) {
  s.replace("\xE2\x80\x99", "'");
  s.replace(" ", "");
  s.toLowerCase();
  return s;
}

static void alRecibir(char *topico, uint8_t *datos, unsigned int largo) {
  if (strcmp(topico, TOPICO_AUDIO) == 0) {
    if (funcionAudio) funcionAudio(datos, largo);
    return;
  }
  if (funcionComando) funcionComando(datos, largo);
}

void redIniciar(void (*alComando)(const uint8_t *, unsigned int), void (*alConectar)()) {
  funcionComando = alComando;
  funcionConectar = alConectar;
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false); // respuesta más rápida a los comandos
  WiFi.setAutoReconnect(false); // la reconexión la maneja este archivo
  mqtt.setCallback(alRecibir);
  mqtt.setBufferSize(MQTT_TAMANO_BUFFER);
  mqtt.setSocketTimeout(5);
  mqtt.setKeepAlive(15);
  memoria.begin("cuna", false);
  Serial.printf("[wifi] %d red(es) conocida(s)\n", CANTIDAD_REDES);
}

// ---------- WiFi ----------

static void actualizarWifi() {
  switch (estadoWifi) {
    case SIN_WIFI:
      if (millis() - marcaWifi < esperaWifi) return; // pequeña pausa entre intentos
      Serial.println("[wifi] buscando redes...");
      WiFi.scanNetworks(true); // búsqueda en segundo plano
      estadoWifi = BUSCANDO_REDES;
      return;

    case BUSCANDO_REDES: {
      int n = WiFi.scanComplete();
      if (n == WIFI_SCAN_RUNNING) return;
      if (n < 0) { estadoWifi = SIN_WIFI; marcaWifi = millis(); esperaWifi = 2000; return; }
      // Elige la red conocida con mejor señal.
      int mejor = -1, mejorSenal = -1000;
      String ssidReal;
      for (int i = 0; i < n; i++) {
        for (int r = 0; r < CANTIDAD_REDES; r++) {
          if (normalizar(WiFi.SSID(i)) == normalizar(REDES_WIFI[r].ssid) && WiFi.RSSI(i) > mejorSenal) {
            mejor = r;
            mejorSenal = WiFi.RSSI(i);
            ssidReal = WiFi.SSID(i);
          }
        }
      }
      if (mejor < 0) {
        Serial.printf("[wifi] ninguna red conocida a la vista. Redes 2.4 GHz visibles (%d):\n", n);
        for (int i = 0; i < n && i < 15; i++) Serial.printf("         \"%s\" (%d dBm)\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i));
        WiFi.scanDelete();
        estadoWifi = SIN_WIFI;
        marcaWifi = millis();
        esperaWifi = 5000; // espera 5 s antes de volver a buscar
        return;
      }
      WiFi.scanDelete();
      redElegida = mejor;
      Serial.printf("[wifi] conectando a \"%s\" (señal %d dBm)...\n", ssidReal.c_str(), mejorSenal);
      WiFi.begin(ssidReal.c_str(), REDES_WIFI[mejor].password);
      estadoWifi = CONECTANDO_WIFI;
      marcaWifi = millis();
      return;
    }

    case CONECTANDO_WIFI:
      if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[wifi] CONECTADA. IP de la cuna: %s, máscara %s\n", WiFi.localIP().toString().c_str(),
                      WiFi.subnetMask().toString().c_str());
        estadoWifi = CON_WIFI;
        broker = IPAddress();   // en cada red nueva se vuelve a ubicar el broker
        buscandoEnRed = false;
        fallosBroker = 0;
        marcaMqtt = 0;
        if (!horaPedida) {
          configTime(0, 0, "pool.ntp.org", "time.google.com"); // hora UTC
          horaPedida = true;
          Serial.println("[hora] pidiendo la hora a internet (NTP)...");
        }
        return;
      }
      if (millis() - marcaWifi > WIFI_ESPERA_MS) {
        Serial.println("[wifi] no se pudo conectar (¿contraseña incorrecta o señal débil?). Reintentando...");
        WiFi.disconnect();
        estadoWifi = SIN_WIFI;
        marcaWifi = millis();
        esperaWifi = 2000;
      }
      return;

    case CON_WIFI:
      if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[wifi] se perdió la conexión WiFi. Reconectando...");
        WiFi.disconnect();
        estadoWifi = SIN_WIFI;
        marcaWifi = millis();
        esperaWifi = 2000;
      }
      return;
  }
}

// ---------- Broker MQTT ----------

static String claveMemoria() { return "broker" + String(redElegida); }

// Intenta conectarse por MQTT a una IP. Primero una prueba rápida de TCP para no esperar de más.
static bool conectarBroker(IPAddress ip, int esperaMs) {
  WiFiClient prueba;
  if (!prueba.connect(ip, MQTT_PUERTO, esperaMs)) return false;
  prueba.stop();
  mqtt.setServer(ip, MQTT_PUERTO);
  if (!mqtt.connect(CODIGO, TOPICO_ESTADO, 1, true, MENSAJE_FUERA_DE_LINEA)) {
    Serial.printf("[mqtt] %s respondió pero rechazó la conexión (código %d)\n", ip.toString().c_str(), mqtt.state());
    return false;
  }
  return true;
}

static void alConectarBroker(IPAddress ip) {
  broker = ip;
  fallosBroker = 0;
  buscandoEnRed = false;
  memoria.putString(claveMemoria().c_str(), ip.toString());
  // Envía cada mensaje de inmediato (sin esto, TCP agrupa los mensajes pequeños y el audio
  // sale a tirones: solo unos 2 mensajes por segundo).
  tcp.setNoDelay(true);
  mqtt.subscribe(TOPICO_COMANDOS, 1);
  mqtt.subscribe(TOPICO_AUDIO, 0);
  Serial.printf("[mqtt] CONECTADA al broker %s:%d como \"%s\"\n", ip.toString().c_str(), MQTT_PUERTO, CODIGO);
  estabaConectado = true;
  if (funcionConectar) funcionConectar();
}

static void empezarBusquedaEnRed() {
  uint32_t ip = (uint32_t)WiFi.localIP();     // bytes en orden de red (a.b.c.d -> d es el byte alto)
  uint32_t mascara = (uint32_t)WiFi.subnetMask();
  // Como máximo se recorre la red /24 propia (254 direcciones).
  uint32_t m = ntohl(mascara) | 0xFFFFFF00u;
  uint32_t red = ntohl(ip) & m;
  buscarDesde = red + 1;
  buscarHasta = (red | ~m) - 1;
  buscarActual = buscarDesde;
  buscandoEnRed = true;
  Serial.printf("[mqtt] buscando el backend en la red (%s a %s, puerto %d)...\n",
                IPAddress(htonl(buscarDesde)).toString().c_str(), IPAddress(htonl(buscarHasta)).toString().c_str(),
                MQTT_PUERTO);
}

static void actualizarMqtt() {
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  if (estabaConectado) {
    estabaConectado = false;
    marcaMqtt = millis();
    Serial.println("[mqtt] se perdió la conexión con el broker. Reintentando cada 5 s...");
  }

  // Búsqueda en la red: una dirección por vuelta de loop() (unos 150 ms cada una).
  if (buscandoEnRed) {
    IPAddress ip(htonl(buscarActual));
    if (ip != WiFi.localIP() && conectarBroker(ip, 150)) {
      Serial.printf("[mqtt] backend encontrado en %s\n", ip.toString().c_str());
      alConectarBroker(ip);
      return;
    }
    if (++buscarActual > buscarHasta) {
      buscandoEnRed = false;
      marcaMqtt = millis();
      Serial.println("[mqtt] no se encontró el backend. ¿Está corriendo \"npm run dev\" en la PC? "
                     "¿El firewall de Windows permite Node.js? Se vuelve a buscar en 5 s.");
    }
    return;
  }

  if (marcaMqtt != 0 && millis() - marcaMqtt < MQTT_REINTENTO_MS) return;
  marcaMqtt = millis();

  // 1) Broker conocido (el que funcionó antes en esta red, o el de secrets.h).
  if (broker == IPAddress()) {
    String guardado = memoria.getString(claveMemoria().c_str(), "");
    const char *configurado = REDES_WIFI[redElegida].mqttHost;
    if (guardado.length()) broker.fromString(guardado);
    else if (configurado[0]) broker.fromString(configurado);
  }
  if (broker != IPAddress()) {
    Serial.printf("[mqtt] conectando al broker %s:%d...\n", broker.toString().c_str(), MQTT_PUERTO);
    if (conectarBroker(broker, 1000)) {
      alConectarBroker(broker);
      return;
    }
    fallosBroker++;
    Serial.printf("[mqtt] el broker %s no responde (intento %d de 3)\n", broker.toString().c_str(), fallosBroker);
    if (fallosBroker < 3) return;
    // Tres fallos: quizá el backend está en otra PC. Se olvida la IP y se busca en la red.
    memoria.remove(claveMemoria().c_str());
    broker = IPAddress();
    fallosBroker = 0;
  }
  // 2) Buscar el backend en la red.
  empezarBusquedaEnRed();
}

// ---------- Ciclo principal ----------

void redActualizar() {
  actualizarWifi();
  if (estadoWifi != CON_WIFI) {
    if (estabaConectado) {
      estabaConectado = false;
      mqtt.disconnect();
    }
    return;
  }
  // No se conecta a MQTT hasta tener la hora real (los "ts" deben ser correctos).
  if (!horaLista()) {
    if (millis() - marcaHora > 3000) {
      marcaHora = millis();
      Serial.println("[hora] esperando la hora de internet...");
    }
    return;
  }
  if (!horaAvisada) {
    char iso[25];
    horaIso(ahoraMs(), iso);
    Serial.printf("[hora] sincronizada: %s (UTC)\n", iso);
    horaAvisada = true;
  }
  actualizarMqtt();
}

bool redConectada() { return mqtt.connected(); }

bool redPublicar(const char *subtopico, const char *json, bool retenido) {
  if (!mqtt.connected()) return false;
  char topico[64];
  snprintf(topico, sizeof(topico), "dispositivos/%s/%s", CODIGO, subtopico);
  return mqtt.publish(topico, (const uint8_t *)json, strlen(json), retenido);
}

bool redPublicarBinario(const char *subtopico, const uint8_t *datos, unsigned int largo) {
  if (!mqtt.connected()) return false;
  char topico[64];
  snprintf(topico, sizeof(topico), "dispositivos/%s/%s", CODIGO, subtopico);
  return mqtt.publish(topico, datos, largo, false);
}
