// Copia este archivo como "secrets.h" (misma carpeta) y llena tus datos.
// secrets.h NUNCA se sube a git (está en .gitignore).
#pragma once

struct RedWifi {
  const char *ssid;     // nombre de la red (2.4 GHz: el ESP32 no ve redes de 5 GHz)
  const char *password; // contraseña de la red
  const char *mqttHost; // IP de la PC con el backend en esa red, o "" para buscarla sola
};

// El colchón se conecta a la red conocida con mejor señal.
// Si la IP del backend no responde (o está vacía), el colchón busca el backend en la red
// (prueba el puerto 1883 en cada dirección), así que funciona en otra PC sin volver a subir el código.
const RedWifi REDES_WIFI[] = {
    {"nombre-de-tu-red", "contraseña-de-tu-red", "192.168.1.100"},
    {"hotspot-del-telefono", "contraseña-del-hotspot", ""},
};

const int MQTT_PUERTO = 1883;
