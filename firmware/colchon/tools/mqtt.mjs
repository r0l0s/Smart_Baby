// Herramienta para revisar el colchón real por MQTT sin usar la página. Requiere el backend corriendo (npm run dev).
//
//   node firmware/colchon/tools/mqtt.mjs ver          -> muestra todo lo que publica el colchón
//   node firmware/colchon/tools/mqtt.mjs activar      -> envía activar_monitoreo y sigue mostrando
//   node firmware/colchon/tools/mqtt.mjs desactivar   -> envía desactivar_monitoreo y sigue mostrando
//
// Ojo: "activar" desde aquí NO abre un monitoreo en la plataforma, así que el backend no guarda las
// lecturas (solo con el monitoreo abierto desde la página). Sirve para probar el colchón. Ctrl + C para salir.
import { createRequire } from 'node:module';

const require = createRequire(new URL('../../../simulator/package.json', import.meta.url));
const mqtt = require('mqtt');

const CODIGO = process.env.CODIGO || 'colchon-real-01';
const modo = process.argv[2] || 'ver';
const ACCIONES = { activar: 'activar_monitoreo', desactivar: 'desactivar_monitoreo' };
if (modo !== 'ver' && !ACCIONES[modo]) {
  console.log('Uso: node firmware/colchon/tools/mqtt.mjs ver | activar | desactivar');
  process.exit(1);
}

const cliente = mqtt.connect('mqtt://localhost:1883', { clientId: `herramienta-colchon-${Date.now()}` });
cliente.on('error', () => {
  console.log('No se pudo conectar al broker (localhost:1883). ¿Está corriendo "npm run dev"?');
  process.exit(1);
});

cliente.on('connect', () => {
  cliente.subscribe(`dispositivos/${CODIGO}/#`);
  if (ACCIONES[modo]) {
    cliente.publish(`dispositivos/${CODIGO}/comandos`, JSON.stringify({ accion: ACCIONES[modo] }), { qos: 1 });
    console.log(`→ comando enviado: ${ACCIONES[modo]}`);
  }
  console.log(`Escuchando dispositivos/${CODIGO}/# (Ctrl + C para salir)`);
});

cliente.on('message', (topico, mensaje) => {
  const hora = new Date().toLocaleTimeString('es-CR');
  console.log(`${hora}  ${topico.split('/').slice(2).join('/').padEnd(9)} ${mensaje.toString()}`);
});
