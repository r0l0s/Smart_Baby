// Canal de audio con la cuna (HU-CUN-10) usando WebSocket + Web Audio.
//  - Escuchar: el backend envía el micrófono de la cuna (PCM 8 bits, 8000 Hz) y se reproduce aquí.
//  - Hablar (pulsar para hablar): el micrófono del navegador se reduce a 8000 Hz / 8 bits y se envía.
// El navegador solo permite el micrófono en "contextos seguros": http://localhost o HTTPS.

export const FRECUENCIA = 8000;

export class CanalAudio {
  private ws: WebSocket | null = null;
  private siguiente = 0; // momento (en el reloj de audio) en que debe sonar el próximo bloque
  private micro: MediaStream | null = null;
  private procesador: ScriptProcessorNode | null = null;
  private hablando = false;
  private cerrado = false;

  /** Nivel (0 a 1) del último audio recibido de la cuna, para mostrar un medidor. */
  nivel = 0;

  constructor(
    private ctx: AudioContext,
    private url: string,
    private alCerrar: (motivo: string) => void,
  ) {}

  conectar() {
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

  // Cada bloque recibido se agenda justo después del anterior (con un pequeño colchón de 150 ms).
  private reproducir(bytes: Uint8Array) {
    if (!bytes.length) return;
    const buffer = this.ctx.createBuffer(1, bytes.length, FRECUENCIA);
    const datos = buffer.getChannelData(0);
    let suma = 0;
    for (let i = 0; i < bytes.length; i++) {
      datos[i] = (bytes[i] - 128) / 128;
      suma += datos[i] * datos[i];
    }
    this.nivel = Math.min(1, Math.sqrt(suma / bytes.length) * 4);
    if (this.hablando) return; // mientras hablas no se reproduce (evita eco)

    const ahora = this.ctx.currentTime;
    if (this.siguiente < ahora + 0.05 || this.siguiente > ahora + 1) this.siguiente = ahora + 0.15;
    const fuente = this.ctx.createBufferSource();
    fuente.buffer = buffer;
    fuente.connect(this.ctx.destination);
    fuente.start(this.siguiente);
    this.siguiente += buffer.duration;
  }

  /** Empieza o deja de enviar la voz del usuario. Lanza un Error con un mensaje en español si no se puede. */
  async hablar(activo: boolean) {
    if (!activo) {
      this.hablando = false;
      return;
    }
    if (!navigator.mediaDevices?.getUserMedia) {
      throw new Error(
        'El navegador bloquea el micrófono en esta dirección. Para hablar abre la página en http://localhost:4200 ' +
          '(o por HTTPS). Escuchar a la cuna sí funciona aquí.',
      );
    }
    if (!this.micro) {
      try {
        this.micro = await navigator.mediaDevices.getUserMedia({
          audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true },
        });
      } catch {
        throw new Error('No se pudo usar el micrófono. Revisa que el navegador tenga permiso.');
      }
      const entrada = this.ctx.createMediaStreamSource(this.micro);
      this.procesador = this.ctx.createScriptProcessor(2048, 1, 1);
      this.procesador.onaudioprocess = (e) => {
        if (this.hablando && this.conectado) this.ws!.send(this.reducir(e.inputBuffer.getChannelData(0)));
      };
      entrada.connect(this.procesador);
      this.procesador.connect(this.ctx.destination); // necesario para que el procesador funcione (no suena nada)
    }
    this.hablando = true;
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
    this.procesador?.disconnect();
    this.micro?.getTracks().forEach((t) => t.stop());
    this.ws = null;
    this.micro = null;
    this.procesador = null;
  }
}
