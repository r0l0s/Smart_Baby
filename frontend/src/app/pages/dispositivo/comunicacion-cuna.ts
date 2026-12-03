// Comunicación con el bebé (HU-CUN-10): la plataforma inicia y finaliza la llamada; la cuna la confirma.
//  - CA1: al iniciar, se abre un canal de audio en ambos sentidos (escuchar siempre; hablar manteniendo
//    presionado el botón, como un walkie-talkie, para que el parlante de la cuna no se oiga en su micrófono).
//  - CA2: al finalizar, el canal se cierra.
//  - CA3: no se puede iniciar si suena un sonido pregrabado (el backend lo impide y aquí se muestra el mensaje).
import { Component, DestroyRef, computed, effect, inject, input, output, signal, untracked } from '@angular/core';
import { HttpClient, HttpErrorResponse } from '@angular/common/http';
import { Dispositivo } from '../../core/dispositivos';
import { AuthService } from '../../core/auth.service';
import { CanalAudio } from '../../shared/canal-audio';

@Component({
  selector: 'app-comunicacion-cuna',
  template: `
    @let d = dispositivo();
    <div class="fila">
      <div>
        <p class="estado" [class.activa]="activa()">{{ activa() ? '📞 Comunicación activa' : '📴 Sin comunicación' }}</p>
        <p class="detalle">
          {{ activa()
            ? 'Escuchas lo que pasa en la cuna. Mantén presionado el botón para hablarle al bebé.'
            : 'Inicia una llamada con la cuna, como en un monitor de bebé.' }}
        </p>
      </div>
      <button type="button" class="boton" [class.secundario]="activa()" (click)="cambiar(!activa())" [disabled]="enviando() || !d.online">
        {{ enviando() ? 'Un momento…' : activa() ? 'Finalizar comunicación' : 'Iniciar comunicación' }}
      </button>
    </div>

    @if (activa()) {
      <div class="audio">
        @if (sonidoBloqueado()) {
          <button type="button" class="boton" (click)="activarSonido()">🔊 Toca aquí para escuchar la cuna</button>
        } @else {
          <p class="canal">
            {{ conectado() ? (hablando() ? '🎙️ Hablando… suelta el botón para escuchar' : '🎧 Escuchando la cuna') : '⏳ Conectando el audio…' }}
          </p>
          <div class="medidor" title="Nivel del sonido que llega de la cuna">
            <div class="barra" [style.width.%]="nivel() * 100"></div>
          </div>
          <button
            type="button"
            class="boton hablar"
            [class.presionado]="hablando()"
            [disabled]="!conectado()"
            (pointerdown)="hablar(true, $event)"
            (pointerup)="hablar(false)"
            (pointerleave)="hablar(false)"
            (pointercancel)="hablar(false)"
            (contextmenu)="$event.preventDefault()"
          >
            {{ hablando() ? '🎙️ Hablando…' : '🎙️ Mantén presionado para hablar' }}
          </button>
        }
      </div>
    }

    @if (avisoConexion()) {
      <p class="aviso">{{ avisoConexion() }}</p>
    }
    @if (error()) {
      <div class="alerta-error">{{ error() }}</div>
    }
  `,
  styles: `
    .fila { display: flex; flex-wrap: wrap; gap: 12px; align-items: center; justify-content: space-between; }
    .estado { font-weight: 700; margin: 0 0 4px; }
    .estado.activa { color: #146c2e; }
    .detalle { margin: 0; color: #5b6475; font-size: 0.9rem; }
    .boton { width: auto; min-width: 220px; }
    .audio { margin-top: 16px; display: flex; flex-direction: column; gap: 10px; align-items: stretch; }
    .canal { margin: 0; font-weight: 600; }
    .medidor { height: 10px; background: #e6e9f0; border-radius: 5px; overflow: hidden; }
    .barra { height: 100%; background: #2e9d57; transition: width 0.1s; }
    .hablar {
      width: 100%; padding: 18px; font-size: 1.05rem;
      user-select: none; -webkit-user-select: none; -webkit-touch-callout: none; touch-action: none;
    }
    .aviso { margin: 12px 0 0; color: #8a5a00; font-size: 0.9rem; }
    .hablar.presionado { background: #c0392b; }
    .alerta-error { margin: 12px 0 0; }
  `,
})
export class ComunicacionCuna {
  dispositivo = input.required<Dispositivo>();
  cambio = output<void>();

  private http = inject(HttpClient);
  private auth = inject(AuthService);
  protected enviando = signal(false);
  protected error = signal('');
  protected activa = computed(() => this.dispositivo().estado['audio_activo'] === true);

  protected conectado = signal(false);
  protected hablando = signal(false);
  protected nivel = signal(0);
  protected sonidoBloqueado = signal(false);
  protected avisoConexion = signal(''); // "se perdió el audio, reintentando" (se borra solo al reconectar)
  private ctx: AudioContext | null = null;
  private canal: CanalAudio | null = null;
  private temporizador: ReturnType<typeof setInterval> | null = null;

  constructor() {
    // Abre el canal cuando la comunicación está activa y lo cierra cuando termina (CA1 / CA2).
    effect(() => {
      const activa = this.activa();
      const id = this.dispositivo().id;
      untracked(() => (activa ? this.abrirCanal(id) : this.cerrarCanal()));
    });
    inject(DestroyRef).onDestroy(() => this.cerrarCanal());
  }

  cambiar(activo: boolean) {
    if (activo) this.prepararAudio(); // el navegador solo deja sonar audio después de un clic
    this.enviando.set(true);
    this.error.set('');
    this.http.post(`/api/dispositivos/${this.dispositivo().id}/comunicacion`, { activo }).subscribe({
      next: () => {
        this.enviando.set(false);
        if (!activo) this.cerrarCanal();
        this.cambio.emit();
      },
      error: (err: HttpErrorResponse) => {
        this.enviando.set(false);
        this.error.set(err.error?.error || 'No se pudo cambiar la comunicación.');
      },
    });
  }

  private prepararAudio() {
    this.ctx ??= new AudioContext();
    this.ctx.resume();
  }

  activarSonido() {
    this.prepararAudio();
    this.sonidoBloqueado.set(false);
  }

  private abrirCanal(id: string) {
    if (this.canal) return;
    this.prepararAudio();
    // Si se entró a la pantalla con la llamada ya activa, el navegador exige un toque para sonar.
    this.sonidoBloqueado.set(this.ctx!.state !== 'running');
    const protocolo = location.protocol === 'https:' ? 'wss' : 'ws';
    const url = `${protocolo}://${location.host}/api/dispositivos/${id}/audio?token=${encodeURIComponent(this.auth.token ?? '')}`;
    this.canal = new CanalAudio(this.ctx!, url, (motivo) => {
      this.limpiarCanal();
      if (this.activa()) {
        this.avisoConexion.set(`Se perdió el audio: ${motivo}. Reintentando…`);
        setTimeout(() => this.activa() && this.abrirCanal(id), 2000);
      }
    });
    this.canal.conectar();
    this.temporizador = setInterval(() => {
      this.conectado.set(!!this.canal?.conectado);
      this.nivel.set(this.canal?.nivel ?? 0);
      if (this.canal?.conectado) this.avisoConexion.set('');
    }, 150);
  }

  private limpiarCanal() {
    if (this.temporizador) clearInterval(this.temporizador);
    this.avisoConexion.set('');
    this.temporizador = null;
    this.canal = null;
    this.conectado.set(false);
    this.hablando.set(false);
    this.nivel.set(0);
  }

  private cerrarCanal() {
    this.canal?.cerrar();
    this.limpiarCanal();
  }

  async hablar(activo: boolean, evento?: PointerEvent) {
    if (!this.canal) return;
    if (activo === this.hablando()) return;
    evento?.preventDefault();
    try {
      this.hablando.set(activo);
      if (activo) this.error.set('');
      await this.canal.hablar(activo);
      if (activo && !this.hablando()) await this.canal.hablar(false); // se soltó mientras pedía permiso
    } catch (e) {
      this.hablando.set(false);
      this.error.set((e as Error).message);
    }
  }
}
