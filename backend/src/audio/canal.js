// Comunicación de audio con el bebé (HU-CUN-10): el backend hace de "puente".
//
//   Navegador  ⇄  WebSocket /api/dispositivos/:id/audio  ⇄  backend  ⇄  MQTT  ⇄  cuna
//
//  - Cuna → navegador: la cuna publica su micrófono en dispositivos/{codigo}/audio/subida.
//  - Navegador → cuna: lo que envía el navegador se publica en dispositivos/{codigo}/audio/bajada.
//  - Formato del audio en ambos sentidos: PCM de 8 bits sin signo (128 = silencio), mono, 8000 Hz.
//
// El canal solo se abre si la comunicación está activa (estado audio_activo de la cuna) y se cierra
// cuando se finaliza (CA2), cuando la cuna se desconecta o cuando el usuario sale de la pantalla.
import { WebSocketServer } from 'ws';
import jwt from 'jsonwebtoken';
import { config } from '../config.js';
import { supabase } from '../db.js';
import { estados, enviarAudio, registrarReceptorAudio } from '../mqtt/broker.js';

const RUTA = /^\/api\/dispositivos\/([0-9a-f-]{36})\/audio(?:\?|$)/i;
const servidor = new WebSocketServer({ noServer: true });

// codigo de la cuna → Set de WebSockets de navegadores escuchando
const canales = new Map();

/** Conecta el canal de audio al servidor HTTP de Express. */
export function iniciarCanalAudio(servidorHttp) {
  servidorHttp.on('upgrade', (req, socket, head) => {
    const ruta = RUTA.exec(req.url);
    if (!ruta) return socket.destroy();
    abrirCanal(req, socket, head, ruta[1]).catch((err) => {
      console.error('[audio] Error al abrir el canal:', err.message);
      socket.destroy();
    });
  });

  // El audio que llega de la cuna se reparte a todos los navegadores conectados a ella.
  registrarReceptorAudio((codigo, audio) => {
    for (const ws of canales.get(codigo) ?? []) {
      if (ws.readyState === ws.OPEN) ws.send(audio, { binary: true });
    }
  });

  // Cierra los canales de cunas que ya no tienen la comunicación activa (o se desconectaron).
  setInterval(() => {
    for (const codigo of canales.keys()) {
      if (!comunicacionActiva(codigo)) cerrarCanal(codigo, 'La comunicación terminó');
    }
  }, 2000);
  console.log('[audio] Canal de audio listo (WebSocket /api/dispositivos/:id/audio)');
}

function comunicacionActiva(codigo) {
  const e = estados.get(codigo);
  return !!(e?.online && e?.audio_activo);
}

// Rechaza la conexión con un código HTTP antes de convertirla en WebSocket.
function rechazar(socket, status, mensaje) {
  socket.write(`HTTP/1.1 ${status} ${mensaje}\r\nConnection: close\r\n\r\n`);
  socket.destroy();
}

async function abrirCanal(req, socket, head, dispositivoId) {
  // El navegador no puede enviar encabezados en un WebSocket: el JWT viene en ?token=
  const token = new URL(req.url, 'http://x').searchParams.get('token');
  let datos;
  try {
    datos = jwt.verify(token ?? '', config.jwtSecret);
  } catch {
    return rechazar(socket, 401, 'Unauthorized');
  }
  // Solo una cuna del ambiente del usuario (RNF-08).
  const { data: d, error } = await supabase
    .from('dispositivos')
    .select('id, codigo, tipo, nombre')
    .eq('id', dispositivoId)
    .eq('ambiente_id', datos.ambiente_id)
    .is('eliminado_en', null)
    .maybeSingle();
  if (error) throw error;
  if (!d || d.tipo !== 'cuna') return rechazar(socket, 404, 'Not Found');
  if (!comunicacionActiva(d.codigo)) return rechazar(socket, 409, 'Conflict');

  servidor.handleUpgrade(req, socket, head, (ws) => {
    const lista = canales.get(d.codigo) ?? new Set();
    canales.set(d.codigo, lista);
    lista.add(ws);
    console.log(`[audio] ${d.codigo}: navegador conectado (${lista.size} escuchando)`);

    ws.on('message', (datosAudio, esBinario) => {
      // Voz del usuario hacia la cuna (pulsar para hablar).
      if (esBinario && comunicacionActiva(d.codigo)) enviarAudio(d.codigo, datosAudio);
    });
    ws.on('close', () => {
      lista.delete(ws);
      if (!lista.size) canales.delete(d.codigo);
      console.log(`[audio] ${d.codigo}: navegador desconectado`);
    });
    ws.on('error', () => {});
  });
}

/** Cierra todos los canales de una cuna (CA2: al finalizar la comunicación). */
export function cerrarCanal(codigo, motivo = 'Comunicación finalizada') {
  for (const ws of canales.get(codigo) ?? []) ws.close(1000, motivo);
  canales.delete(codigo);
}
