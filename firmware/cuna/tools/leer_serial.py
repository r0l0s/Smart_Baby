"""Lee el puerto serie del ESP32 durante N segundos y termina.

Uso: python tools/leer_serial.py COM4 10
Abrir el puerto reinicia la placa, así que se ven los mensajes de arranque.
"""
import sys
import time

import serial

puerto = sys.argv[1] if len(sys.argv) > 1 else "COM4"
segundos = float(sys.argv[2]) if len(sys.argv) > 2 else 10

with serial.Serial(puerto, 115200, timeout=0.2) as s:
    # Pulso en EN para reiniciar la placa (DTR/RTS del CP210x)
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.rts = False
    fin = time.time() + segundos
    while time.time() < fin:
        linea = s.readline()
        if linea:
            print(linea.decode("utf-8", errors="replace").rstrip(), flush=True)
