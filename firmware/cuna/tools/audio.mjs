// Herramienta para revisar el audio de la cuna (HU-CUN-10). Requiere la plataforma corriendo (npm run dev).
//
//   node firmware/cuna/tools/audio.mjs nivel   -> medidor en vivo del micrófono de la cuna
//   node firmware/cuna/tools/audio.mjs tono    -> envía un pitido "como si fuera" el micrófono de la cuna
//
// "nivel" enciende la comunicación de la cuna por su cuenta. "tono" necesita la comunicación ya iniciada
// desde la página (así el navegador está escuchando). Ctrl + C para salir.
import { createRequire } from 'node:module';

const require = createRequire(new URL('../../../simulator/package.json', import.meta.url));
const mqtt = require('mqtt');

const CODIGO = process.env.CODIGO || 'cuna-real-01';
const modo = process.argv[2];
if (!['nivel', 'tono'].includes(modo)) {
  console.log('Uso: node firmware/cuna/tools/audio.mjs nivel | tono');
  process.exit(1);
}

const topico = (t) => `dispositivos/${CODIGO}/${t}`;
const cliente = mqtt.connect('mqtt://localhost:1883', { clientId: `herramienta-audio-${Date.now()}` });
cliente.on('error', () => {
  console.log('No se pudo conectar al broker (localhost:1883). ¿Está corriendo "npm run dev"?');
  process.exit(1);
});

cliente.on('connect', () => (modo === 'nivel' ? medirNivel() : enviarTono()));

function medirNivel() {
  cliente.subscribe(topico('audio/subida'));
  cliente.publish(topico('comandos'), JSON.stringify({ accion: 'audio', activo: true }), { qos: 1 });
  console.log(`Escuchando el micrófono de ${CODIGO}. Aplaude, habla cerca o gira la perilla del módulo.`);
  console.log('128 = silencio. "pico" = la muestra más alejada de 128 (máximo 127).\n');
  let muestras = 0, suma = 0, pico = 0;
  cliente.on('message', (_t, datos) => {
    for (const b of datos) {
      const v = b - 128;
      suma += v * v;
      pico = Math.max(pico, Math.abs(v));
      muestras++;
    }
  });
  setInterval(() => {
    const rms = muestras ? Math.sqrt(suma / muestras) : 0;
    const barra = '█'.repeat(Math.round(Math.min(40, rms))).padEnd(40, '·');
    const estado = muestras === 0 ? 'SIN DATOS (¿cuna conectada?)' : pico >= 127 ? 'SATURADO' : '';
    console.log(`${barra}  promedio ${rms.toFixed(1).padStart(5)}  pico ${String(pico).padStart(3)}  ${estado}`);
    muestras = suma = pico = 0;
  }, 300);
  const salir = () => {
    cliente.publish(topico('comandos'), JSON.stringify({ accion: 'audio', activo: false }), { qos: 1 }, () => process.exit(0));
  };
  process.on('SIGINT', salir);
}

function enviarTono() {
  console.log(`Enviando un pitido de 10 s como si fuera el micrófono de ${CODIGO}...`);
  console.log('Debe sonar en el navegador/teléfono que tiene la comunicación iniciada.');
  let n = 0;
  const bloque = 256;
  const inicio = Date.now();
  const temporizador = setInterval(() => {
    // Envía los bloques que "tocan" según el tiempo real (8000 muestras por segundo).
    while (n < ((Date.now() - inicio) / 1000) * 8000) {
      const b = Buffer.alloc(bloque);
      for (let i = 0; i < bloque; i++) b[i] = Math.round(128 + 60 * Math.sin((2 * Math.PI * 440 * (n + i)) / 8000));
      cliente.publish(topico('audio/subida'), b);
      n += bloque;
    }
    if (Date.now() - inicio > 10000) {
      clearInterval(temporizador);
      console.log('Listo.');
      cliente.end();
    }
  }, 20);
}
