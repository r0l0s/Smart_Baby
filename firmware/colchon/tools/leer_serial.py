"""Lee el puerto serie del ESP32 durante N segundos y termina.

Uso: python tools/leer_serial.py COM4 10 [comando ...]
Abrir el puerto reinicia la placa, así que se ven los mensajes de arranque.
Los comandos opcionales (ej. "crudo" o "estado") se escriben en la placa 3 s después de arrancar,
uno por segundo. Si un comando tiene espacios, ponlo entre comillas: "calibrar 2.5".
"""
import sys
import time

import serial

puerto = sys.argv[1] if len(sys.argv) > 1 else "COM4"
segundos = float(sys.argv[2]) if len(sys.argv) > 2 else 10
comandos = sys.argv[3:]

with serial.Serial(puerto, 115200, timeout=0.2) as s:
    # Pulso en EN para reiniciar la placa (DTR/RTS del CP210x)
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.rts = False
    inicio = time.time()
    fin = inicio + segundos
    while time.time() < fin:
        if comandos and time.time() - inicio > 3:
            s.write((comandos.pop(0) + "\n").encode())
            inicio = time.time() - 2  # el siguiente comando, 1 s después
        linea = s.readline()
        if linea:
            print(linea.decode("utf-8", errors="replace").rstrip(), flush=True)
