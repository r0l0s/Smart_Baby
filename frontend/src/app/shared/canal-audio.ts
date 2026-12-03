// Canal de audio con la cuna (HU-CUN-10) usando WebSocket + Web Audio.
//  - Escuchar: el backend envía el micrófono de la cuna (PCM 8 bits, 8000 Hz) y suena en ESTE dispositivo
//    (computadora o teléfono).
//  - Hablar (pulsar para hablar): el micrófono del navegador se reduce a 8000 Hz / 8 bits y se envía a la cuna.
// El navegador solo permite el micrófono en "contextos seguros": http://localhost o HTTPS
// (desde el teléfono: npm run dev:https y abrir https://<IP-de-la-PC>:4200).

export const FRECUENCIA = 8000;
const VOLUMEN_ESCUCHA = 1; // volumen del audio de la cuna en este dispositivo (1 = sin amplificar)

// Safari (iPhone): sin esto, el audio web se silencia con el interruptor de silencio del teléfono.
type SesionAudio = { type: string };
function sesionAudio(tipo: 'playback' | 'play-and-record') {
  const sesion = (navigator as unknown as { audioSession?: SesionAudio }).audioSession;
  if (sesion) sesion.type = tipo;
}

export class CanalAudio {
  private ws: WebSocket | null = null;
  private siguiente = 0; // momento (en el reloj de audio) en que debe sonar el próximo bloque
  private salida: GainNode;
  private micro: MediaStream | null = null;
  private entrada: MediaStreamAudioSourceNode | null = null;
  private procesador: ScriptProcessorNode | null = null;
  private hablando = false;
  private cerrado = false;

  /** Nivel (0 a 1) del último audio recibido de la cuna, para mostrar un medidor. */
  nivel = 0;

  constructor(
    private ctx: AudioContext,
    private url: string,
    private alCerrar: (motivo: string) => void,
  ) {
    this.salida = ctx.createGain();
    this.salida.gain.value = VOLUMEN_ESCUCHA;
    this.salida.connect(ctx.destination);
  }

  conectar() {
    sesionAudio('playback');
    this.ws = new WebSocket(this.url);
    this.ws.binaryType = 'arraybuffer';
    this.ws.onmessage = (e) => {
      if (e.data instanceof ArrayBuffer) this.reproducir(new Uint8Array(e.data));
    };
    this.ws.onclose = (e) => {
      if (!this.cerrado) this.alCerrar(e.reason || 'Se cerró el canal de audio');
    };
  }

  get conectado() {
    return this.ws?.readyState === WebSocket.OPEN;
  }

  // Cada bloque recibido se convierte a la frecuencia del dispositivo (44100/48000 Hz) y se agenda
  // justo después del anterior, con un pequeño colchón de 150 ms.
  private reproducir(bytes: Uint8Array) {
    if (!bytes.length) return;
    let suma = 0;
    for (const b of bytes) suma += ((b - 128) / 128) ** 2;
    this.nivel = Math.min(1, Math.sqrt(suma / bytes.length) * 4 * VOLUMEN_ESCUCHA);
    if (this.hablando) return; // mientras hablas no se reproduce (evita eco)
    // Safari puede dejar el audio "interrumpido" (por ejemplo, después de usar el micrófono): se reactiva.
    if (this.ctx.state !== 'running') this.ctx.resume().catch(() => {});

    const paso = this.ctx.sampleRate / FRECUENCIA;
    const largo = Math.floor(bytes.length * paso);
    const buffer = this.ctx.createBuffer(1, largo, this.ctx.sampleRate);
    const datos = buffer.getChannelData(0);
    for (let i = 0; i < largo; i++) {
      const pos = i / paso;
      const a = Math.floor(pos);
      const b = Math.min(a + 1, bytes.length - 1);
      const f = pos - a;
      datos[i] = ((bytes[a] - 128) * (1 - f) + (bytes[b] - 128) * f) / 128; // interpolación lineal
    }

    const ahora = this.ctx.currentTime;
    if (this.siguiente < ahora + 0.05 || this.siguiente > ahora + 1) this.siguiente = ahora + 0.15;
    const fuente = this.ctx.createBufferSource();
    fuente.buffer = buffer;
    fuente.connect(this.salida);
    fuente.start(this.siguiente);
    this.siguiente += buffer.duration;
  }

  /**
   * Empieza o deja de enviar la voz del usuario. El micrófono se abre al presionar y se cierra al
   * soltar (en el iPhone, mientras el micrófono está abierto el sonido sale muy bajo).
   * Lanza un Error con un mensaje en español si no se puede.
   */
  async hablar(activo: boolean) {
    if (!activo) {
      this.hablando = false;
      this.soltarMicrofono();
      return;
    }
    if (!navigator.mediaDevices?.getUserMedia) {
      throw new Error(
        'El navegador bloquea el micrófono en páginas sin HTTPS. Para hablar desde el teléfono inicia la ' +
          'plataforma con "npm run dev:https" y abre https://<IP-de-la-PC>:4200. Escuchar a la cuna sí funciona aquí.',
      );
    }
    sesionAudio('play-and-record');
    try {
      this.micro = await navigator.mediaDevices.getUserMedia({
        audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true },
      });
    } catch {
      sesionAudio('playback');
      throw new Error('No se pudo usar el micrófono. Revisa que el navegador tenga permiso para usarlo.');
    }
    this.entrada = this.ctx.createMediaStreamSource(this.micro);
    this.procesador = this.ctx.createScriptProcessor(2048, 1, 1);
    this.procesador.onaudioprocess = (e) => {
      if (this.hablando && this.conectado) this.ws!.send(this.reducir(e.inputBuffer.getChannelData(0)));
    };
    this.entrada.connect(this.procesador);
    this.procesador.connect(this.ctx.destination); // necesario para que el procesador funcione (no suena nada)
    this.hablando = true;
  }

  private soltarMicrofono() {
    this.entrada?.disconnect();
    this.procesador?.disconnect();
    this.micro?.getTracks().forEach((t) => t.stop());
    this.entrada = null;
    this.procesador = null;
    this.micro = null;
    sesionAudio('playback');
  }

  // De la frecuencia del navegador (44100 o 48000 Hz) a 8000 Hz y de decimales a 8 bits.
  private reducir(muestras: Float32Array): Uint8Array<ArrayBuffer> {
    const paso = this.ctx.sampleRate / FRECUENCIA;
    const salida = new Uint8Array(Math.floor(muestras.length / paso));
    for (let j = 0; j < salida.length; j++) {
      const desde = Math.floor(j * paso);
      const hasta = Math.floor((j + 1) * paso);
      let suma = 0;
      for (let i = desde; i < hasta; i++) suma += muestras[i];
      const v = Math.max(-1, Math.min(1, suma / (hasta - desde)));
      salida[j] = Math.round(128 + v * 127);
    }
    return salida;
  }

  cerrar() {
    this.cerrado = true;
    this.hablando = false;
    this.ws?.close();
    this.soltarMicrofono();
    this.salida.disconnect();
    this.ws = null;
  }
}
