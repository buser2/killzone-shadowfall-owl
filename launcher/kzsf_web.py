# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher window in HTML (launcher/web/), shown by pywebview in Edge WebView2.

kzsf_launcher.py keeps everything else (texts, options, game folder checks, starting the game,
updates); this module only describes the pages and answers the page's calls (window.pywebview.api).
WebView2 ships with Windows 10 (2021 updates) and 11; without it run() returns False and the same
page opens in the web browser instead (kzsf_browser.py; Lesca's Tk window is no longer shipped).

  python launcher/kzsf_web.py --preview out.html   the page with the current options and a dummy
                                                    api, to look at in a browser
"""
import base64
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time
import webbrowser
import zipfile

import kzsf_browser
import kzsf_health
import kzsf_paths
import kzsf_pads

import kzsf_shaders
import kzsf_support
import kzsf_rollback
import kzsf_trophy_page
import kzsf_undo
import kzsf_vram

WEB_DIR = Path(getattr(sys, '_MEIPASS', Path(__file__).resolve().parent)) / 'web'
if not WEB_DIR.is_dir():
    WEB_DIR = Path(__file__).resolve().parent / 'web'

# OWL aiming options (src/aim_hook.h): per device, reset with the controls.
AIM_KEYS = ('mouse_look_ramp', 'mouse_aim_assist', 'mouse_ads', 'mouse_sprint_turn',
            'pad_look_ramp', 'pad_aim_assist', 'pad_ads', 'pad_sprint_turn')

# Texts of this window only (section names, buttons); the options' own texts are kzsf_launcher's.
WEB_TEXTS = {
    'es': {
        # The Controller page's picture (web/pads.js).
        'pad_picture': 'Tu mando', 'pad_pic_auto': 'El conectado',
        'pad_detected': 'Conectado: {name}.', 'pad_none': 'No hay un mando conectado.',
        'pad_hover_help': 'Pasa el puntero por una acción para ver su botón, o por un botón para ver sus acciones.',
        'nav_home': 'Inicio', 'sec_display': 'Pantalla', 'sec_upscaling': 'Escalado',
        'sec_upscaling_sub': 'FSR, DLSS y modos de calidad', 'sec_image': 'Calidad de imagen',
        'sec_effects': 'Efectos', 'sec_shaders': 'Shaders', 'sec_perf': 'Rendimiento',
        'sec_launcher': 'Launcher', 'sec_maint': 'Mantenimiento', 'sec_player': 'Jugador', 'sec_game': 'Juego',
        'sec_mouse': 'Mouse', 'sec_prompts': 'Interfaz', 'sec_pad': 'Mando', 'sec_pad_extra': 'Ajustes del mando',
        'sec_aiming': 'Puntería',
        'sec_compat': 'Compatibilidad',
        'sec_vram': 'Memoria de video',
        'vram_budget': 'Presupuesto de memoria de video',
        'vram_budget_auto': 'Auto ({gb} GB detectados)',
        'vram_budget_auto_shared': 'Auto (memoria compartida: sin límites)',
        'vram_budget_auto_unknown': 'Auto (no se pudo medir: sin límites)',
        'vram_budget_gb': '{gb} GB',
        'vram_budget_gb_plus': '{gb} GB o más',
        'vram_budget_help': 'Cuánta memoria de video puede contar el lanzador. Auto usa la de tu placa. Elige un valor menor si otros '
                            'programas usan parte, o mayor si sabes que tu placa tiene más. Decide qué opciones se ofrecen y el juego lo usa para gastar menos '
                            'memoria (límite del búfer de copia de la GPU y de la caché de texturas). Con 3 GB o menos activa además el modo de poca memoria de video: '
                            'las texturas más grandes se guardan con menos detalle. Probado en una placa simulada de 2 a 4 GB; no promete 60 FPS en una placa real.',
        'vram_override': 'Sé lo que hago',
        'vram_override_help': 'Desbloquea las opciones en gris por falta de memoria de video. Pueden cerrar el juego o dar tirones; '
                              'Jugar nunca se bloquea.',
        'vram_line': '{name}: {gb} GB de memoria de video (nivel {tier}).',
        'vram_line_chosen': '{name}: presupuesto elegido de {gb} GB (nivel {tier}).',
        'vram_line_shared': '{name}: memoria compartida con el sistema; no se puede saber cuánta es de video, así que nada se pone en gris.',
        'vram_line_unknown': 'No se pudo medir la memoria de video, así que nada se pone en gris.',
        'overlays_off': 'Desactivar overlays',
        'overlays_off_help': 'Solo para el juego: apaga las capas de Vulkan de otros programas (ReShade, RivaTuner, '
                             'grabadores). Actívalo si la pantalla se queda negra o el juego se cierra.',
        'launcher_browser': 'Abrir este launcher en mi navegador',
        'launcher_browser_help': 'Úsalo si la ventana del launcher se queda negra. Es la misma página, abierta en tu '
                                 'navegador. Se aplica al abrir OWL de nuevo; al cerrar la pestaña, el launcher se cierra.',
        'sub_kbm': 'Teclado y mouse', 'sub_pad': 'Mando',
        'grp_face': 'Botones', 'grp_shoulders': 'Gatillos y sticks', 'grp_menu': 'Menú y touchpad',
        'grp_dpad': 'Cruceta · adrenalina, eco táctico, modo de disparo',
        'grp_move': 'Movimiento (stick izquierdo)', 'grp_swipe': 'Deslizar en el touchpad · órdenes del OWL',
        # Multiplayer (beta) page.
        'tab_online': 'Multijugador', 'online_beta': 'BETA',
        'online_warning': 'Beta de prueba: multijugador privado entre amigos, sin servidores oficiales. Una PC crea la sala y las demás se unen por una red virtual (Radmin VPN). Los errores, por issues de GitHub con la carpeta del log.',
        'online_network': 'Red virtual', 'online_refresh': 'Actualizar',
        'online_net_radmin': 'Radmin VPN conectado · {ip}', 'online_net_tailscale': 'Tailscale conectado · {ip}',
        'online_net_lan': 'Sin Radmin VPN: solo red local · {ip}', 'online_net_none': 'Sin red virtual',
        'online_net_help': 'Instalá Radmin VPN (gratis). El host crea una red (Red → Crear red) y los demás se unen con su nombre y contraseña. Todos tienen que verse en la lista de Radmin. Tailscale y una red de casa también sirven.',
        'online_get_radmin': 'Descargar Radmin VPN',
        'save_failed': 'No se pudo guardar el cambio: OWL no puede escribir su archivo de opciones (carpeta de solo '
                       'lectura, o el antivirus u OneDrive lo tiene abierto). Probá de nuevo; si sigue, abrí «Revisar mi equipo».',
        'online_nickname': 'Tu apodo', 'online_nickname_help': 'De 3 a 16 letras, números, _ o -. Distinto para cada jugador de la sala.',
        'online_host': 'Crear sala', 'online_host_help': 'Esta PC es el servidor de la sala: tiene que quedar abierta mientras juegan. Si Windows pregunta por el firewall, permitilo en redes privadas.',
        'online_host_button': 'Crear sala',
        'online_join': 'Unirse a una sala', 'online_join_help': 'El host te pasa su archivo de conexión (Host-connection.zip, no tiene nada secreto) y el código de la sala.',
        'online_connection': 'Archivo de conexión', 'online_choose': 'Elegir…', 'online_code': 'Código de sala',
        'online_join_button': 'Unirse',
        'online_room': 'Sala', 'online_you_host': 'Sos el host · {nickname}', 'online_you_join': 'Estás en la sala · {nickname}',
        'online_copy': 'Copiar', 'online_copied': 'Código copiado',
        'online_save_connection': 'Guardar archivo de conexión…', 'online_saved': 'Archivo guardado',
        'online_send': 'Mandales a los demás el código y el archivo de conexión.',
        'online_play': 'Jugar en la sala (multijugador)', 'online_close': 'Cerrar la sala', 'online_leave': 'Salir de la sala',
        'online_working': 'Abriendo la sala…', 'online_closed': 'La sala se cerró.',
        'online_steps': 'En el juego',
        'online_steps_help': 'HOST: Multiplayer → Create your Warzone → elegí uno o más mapas → abajo, Create Warzone (teclado Q, Triángulo o Y) → poné un nombre → Create new Warzone.\nLOS DEMÁS: Multiplayer → Browse Warzones → la Warzone aparece en Browse active cuando el host termina de crearla → Join.\nNo cambien de equipo en mitad de la partida.',
        'online_notes': 'Antes de jugar',
        'online_notes_help': '• NO entren a la pestaña Co-op (Intercept): todavía no funciona y el juego se cierra.\n• Los trucos del launcher también funcionan en multijugador: es para partidas privadas entre amigos.\n• El ping depende de la distancia entre las PCs y de la conexión del host.\n• Las Warzones que creás quedan guardadas en tu perfil y vuelven a aparecer en salas nuevas.\n• Es una beta: si algo falla, reportalo en GitHub con la carpeta de logs de cada PC.',
        'online_missing': 'Falta la carpeta multiplayer del port: volvé a descargar el port.',
        'online_saves': 'Dos botones de jugar, dos partidas guardadas',
        'online_saves_help': 'JUGAR (abajo) abre la campaña con tu partida de siempre. JUGAR EN LA SALA abre el multijugador con una partida guardada aparte: el juego arranca en el menú principal sin tu progreso de campaña. Es normal: tu partida de la campaña no se borró ni se tocó, la vas a ver de nuevo con JUGAR. En multijugador el rango, las armas y los desafíos vienen todos desbloqueados. El perfil nuevo toma el idioma de Avanzado → Juego → Idioma del juego. En multijugador el juego se ve a resolución completa: DLSS / FSR siguen activos como anti-aliasing, pero los modos que bajan la resolución (Calidad, Equilibrado, Rendimiento) son solo para la campaña por ahora.',
        'more': 'Ver más', 'less': 'Ver menos', 'cancel': 'Cancelar', 'ok': 'Aceptar', 'yes': 'Sí',
        'open_logs_q': 'Abrir logs', 'close': 'Cerrar', 'game_status': 'Estado',
        'home_sub': 'Port nativo para Windows', 'quick_links': 'Accesos rápidos',
        'reserved_key': 'Esa tecla la usa el juego o el port.',
        'home_hint': 'Durante el juego, Insert abre el menú del port (con el mando: R3 + L2).',
        'free_camera_keys': 'Teclas',
        'support': 'Apoyá OWL', 'theme': 'Tema',
        'cache_label': 'Caché de shaders', 'all_options': 'Todas las opciones',
        'all_options_help': 'Gráficos, avanzado y controles vuelven a los valores por defecto.',
        # What each button does in the game (issue #74), from the game's own controller legend.
        'buttons': {'cross': 'Cruz · saltar / trepar', 'circle': 'Círculo · agacharse / deslizarse',
                    'square': 'Cuadrado · recargar / recoger arma', 'triangle': 'Triángulo · cambiar de arma',
                    'l1': 'L1 · orden al OWL', 'r1': 'R1 · granada', 'l2': 'L2 · apuntar', 'r2': 'R2 · disparar',
                    'l3': 'L3 · correr', 'r3': 'R3 · cuerpo a cuerpo', 'options': 'Options · pausa', 'touchpad_left': 'Touchpad · clic izquierdo',
                    'touchpad_right': 'Touchpad · clic derecho', 'up': 'Arriba', 'down': 'Abajo',
                    'left': 'Izquierda', 'right': 'Derecha',
                    'move_forward': 'Avanzar', 'move_back': 'Retroceder', 'move_left': 'Izquierda',
                    'move_right': 'Derecha', 'swipe_up': 'Deslizar arriba', 'swipe_down': 'Deslizar abajo',
                    'swipe_left': 'Deslizar a la izquierda', 'swipe_right': 'Deslizar a la derecha'},
        # Ordenado del launcher en OWL 1.0 (ganan sobre las entradas de arriba y los textos de la ventana Tk).
        'tab_display': 'Pantalla', 'tab_graphics': 'Gráficos',
        'sec_screen': 'Pantalla', 'sec_frames': 'Frames por segundo', 'sec_hdr': 'HDR',
        'render_res': 'Resolución de salida',
        'render_res_help': 'El tamaño de la imagen que llega a tu pantalla; normalmente la resolución del monitor. '
                           'La nitidez de la escena 3D depende de Gráficos → Calidad del escalado.',
        'ultrawide_help': 'Para monitores 21:9 y 32:9: se ve más a los costados, el HUD y los menús quedan en '
                          '16:9 al centro. Reemplaza la resolución de salida.',
        'fps_limit_help': 'Más de 60 supera lo que hacía la PS4; la velocidad del juego no cambia. Con VSync, '
                          'la frecuencia del monitor también limita.',
        'vsync_help': 'Evita el tearing. Desactivado: un poco menos de retraso al mover.',
        'frame_pacer': 'Cuadros a ritmo parejo',
        'frame_pacer_help': 'Muestra los cuadros a intervalos iguales: menos tirones, con un poco más de retraso.',
        'fast_loading': 'Cargas rápidas',
        'fast_loading_help': 'Quita el límite de FPS en las pantallas de carga para que terminen antes.',
        'hdr_output': 'Salida HDR',
        'hdr_output_help': 'Necesita HDR activado en Windows (Configuración → Pantalla → Usar HDR) y un monitor '
                           'HDR. Más opciones en el juego (Insert → Image).',
        'hdr_paper_white': 'Brillo HDR (blanco de papel)',
        'hdr_paper_white_help': 'Qué tan brillante se ve el blanco normal. 200 nits va bien en casi todo cuarto; '
                                'bajalo en un cuarto oscuro.',
        'res_method': 'Escalador',
        'res_method_upscale': 'AMD FSR 3.1 (cualquier placa)',
        'res_method_fsr4': 'AMD FSR 4 (Radeon RX 9000)',
        'res_method_dlss': 'NVIDIA DLSS (GeForce RTX)',
        'res_method_xess': 'Intel XeSS (cualquier placa reciente)',
        'res_method_native': 'ninguno, resolución nativa (FSR 3.1 puede perder la placa en las Radeon RX 5000/6000)',
        'res_method_help': 'Sugerido para tu placa: {pick}. DLSS en una placa que no lo tiene, o FSR 4 en una '
                           'Radeon anterior, pasa a FSR 3.1.',
        'upscale_quality': 'Calidad del escalado',
        'upscale_quality_help': 'Resolución completa dibuja la escena 3D a la resolución de salida (4K real en 4K): '
                                'la más nítida y la más pesada. Nativa la dibuja en 1080p. Calidad, Equilibrado y '
                                'Rendimiento la dibujan más chica para más FPS, pero nunca por encima de 1080p: en 4K '
                                'los tres usan la misma escena de 1080p que Nativa, así que no van más rápido (una '
                                'escena más grande daba fallos de luz). Ultra rendimiento baja más (720p en 4K). El '
                                'HUD y los menús quedan nítidos en todos los modos.',
        'frame_gen_help': 'Agrega un frame inventado entre cada par de frames reales: casi el doble de FPS en '
                          'pantalla, un poco más de retraso. Ideal desde 60 FPS reales. DLSS necesita una '
                          'GeForce RTX 40 o 50. El límite de FPS cuenta los frames que se ven, los inventados '
                          'incluidos: con 2x, un límite de 60 hace que el juego corra a 30. Con la generación '
                          'de frames activada, la salida HDR queda desactivada.',
        'frame_gen_multiplier': 'Frames generados',
        'frame_gen_multiplier_help': 'Cuántos frames se ven por cada frame del juego: 2x inventa uno, 3x dos y '
                                     '4x tres (generación múltiple de frames de DLSS, GeForce RTX 50). Más es más '
                                     'fluido y agrega un poco de retraso.',
        'frame_gen_multiplier_one': 'Solo 2x en esta placa: 3x y 4x (generación múltiple de frames de DLSS) '
                                    'necesitan una GeForce RTX 50.',
        'reflex': 'NVIDIA Reflex', 'reflex_labels': ['Desactivado', 'Activado', 'Activado + Boost'],
        'reflex_help': 'Menos retraso al mover cuando la placa de video es el límite. Solo GeForce; en otras '
                       'no hace nada.',
        'anisotropy_help': 'Mantiene nítidos pisos y paredes en ángulo. 16x casi no cuesta nada.',
        'smaa': 'Suavizado de bordes SMAA',
        'smaa_help': 'Suaviza los bordes dentados cuando no hay escalador (resolución de salida 1080p). DLSS y '
                     'FSR ya los suavizan.',
        'fsr1': 'Escalado FSR 1 a la pantalla',
        'fsr1_help': 'Solo si la resolución de salida es menor que la de tu pantalla (por ejemplo 1080p en un '
                     'monitor 4K): más nítido que el estirado común.',
        'sharpen_help': 'Agrega nitidez a ese escalado.',
        'perf_help': 'Todas activadas por defecto. Si la imagen se ve mal o el juego se cierra, desactivalas de a '
                     'una para encontrar la causa y contanos en la página de OWL en GitHub.',
        'draw_pipe': 'Dibujo en paralelo', 'draw_pipe_help': 'Prepara el trabajo de la GPU en dos hilos. Más FPS.',
        'nowait_writes': 'No esperar copias de la GPU',
        'nowait_help': 'El juego sigue mientras la GPU copia datos. Más FPS.',
        'fast_locks': 'Sincronización rápida', 'fast_locks_help': 'Bloqueos más livianos entre los hilos del juego. Más FPS.',
        'stale_readback': 'No esperar resultados de la GPU',
        'stale_help': 'Usa el último resultado que mandó la GPU. Más FPS; desactivalo si la iluminación u objetos '
                      'se ven mal.',
        'deferred_readback': 'Recoger resultados de la GPU después',
        'deferred_help': 'Menos pausas; desactivalo si texturas o sombras se ven mal.',
        'home_setup': 'Configuración actual', 'on': 'Activado', 'off': 'Desactivado',
        'online_warning': 'Beta: partidas privadas entre amigos, sin los servidores oficiales. Una PC crea la sala; '
                          'los demás se unen por una LAN virtual. Reportá errores en la página de OWL en GitHub '
                          '(Issues) con la carpeta de logs de cada PC.',
        'online_steps_help': '1. Host: Multiplayer → Create your Warzone → elegí mapas → Create Warzone (Q, '
                             'Triángulo o Y) → poné un nombre → Create new Warzone.\n2. Los demás: Multiplayer → '
                             'Browse Warzones → Browse active → Join.\n3. No cambien de equipo en mitad de la partida.',
        'online_notes_help': '• No entren a la pestaña Co-op (Intercept): todavía no funciona y cierra el juego.\n'
                             '• Los trucos también funcionan en multijugador: es para partidas privadas.\n'
                             '• El ping depende de la distancia entre las PCs y de la conexión del host.\n'
                             '• Las Warzones que creás quedan en tu perfil para otras salas.',
        'online_saves_help': 'JUGAR (abajo) abre la campaña con tu partida guardada. JUGAR EN LA SALA usa una '
                             'partida aparte de multijugador que empieza en el menú principal con rango, armas y '
                             'desafíos desbloqueados; tu campaña no se toca. En multijugador la escena se dibuja '
                             'a resolución completa (Calidad, Equilibrado y Rendimiento son solo para la campaña '
                             'por ahora).',
        # The new look (web/app2.js, web/style2.css); "ui_" keys are its own.
        'ui_look': 'Aspecto del launcher', 'ui_look_labels': ['Clásico', 'Nuevo'],
        'ui_look_help': 'Nuevo: el diseño más simple (Jugar, Gráficos, Pantalla y sonido, Controles, Rendimiento, '
                        'Ayuda). Clásico: el diseño anterior, con todo en su lugar de siempre. Los dos cambian las mismas opciones.',
        'ui_classic_view': 'Vista clásica',
        'ui_nav_play': 'Jugar', 'ui_nav_display': 'Pantalla y sonido', 'ui_nav_perf': 'Rendimiento',
        'ui_nav_help': 'Ayuda y revisión', 'ui_nav_more': 'Más', 'ui_sec_sound_lang': 'Sonido e idioma',
        'ui_desc_graphics': 'Preset de calidad, escalado, generación de cuadros y opciones de imagen.',
        'ui_desc_display': 'Modo de ventana, resolución, FPS, HDR, sonido e idioma del juego.',
        'ui_desc_controls': 'Teclado, mouse y mando.',
        'ui_desc_performance': 'Memoria de video, preparación de shaders y tu lista de shaders.',
        'ui_desc_health': 'Archivos del juego, add-ons y una revisión de esta PC.',
        'ui_desc_advanced': 'Interruptores que casi nunca hacen falta y opciones del launcher.',
        'ui_rec_title': 'Recomendado para tu PC',
        'ui_rec_line': 'Para {card}: preset {preset} con {method}.',
        'ui_rec_card_unknown': 'tu placa de video',
        'ui_rec_active': 'Auto está activado: el launcher elige esto según tu placa de video.',
        'ui_rec_custom': 'Ahora usás el preset {preset}. Usar lo recomendado cambia las opciones de calidad del '
                         'preset (no tus controles).',
        'ui_rec_match': 'Tu configuración ya es la recomendada.',
        'ui_rec_apply': 'Usar lo recomendado', 'ui_rec_in_use': 'En uso', 'ui_rec_tune': 'Ajustar gráficos',
        'ui_st_game_ok': 'Juego listo', 'ui_st_game_missing': 'Falta la carpeta del juego',
        'ui_st_vram': '{gb} GB de memoria de video', 'ui_st_vram_shared': 'Memoria de video compartida',
        'ui_st_mem_low': 'Poca memoria libre ahora',
        'ui_st_shaders_ok': 'Shaders preparados antes de jugar', 'ui_st_shaders_off': 'Preparación de shaders apagada',
        'ui_setup_first': 'Elegí la carpeta del juego para jugar',
        'ui_checks_passed': '{n} revisiones sin problemas',
        'ui_game_files': 'Archivos del juego', 'ui_tools': 'Herramientas',
        'ui_pad_hint': 'Mando: cruceta para moverte, A para elegir, B para volver, LB / RB para cambiar de página.',
    },
    'en': {
        # The Controller page's picture (web/pads.js).
        'pad_picture': 'Your controller', 'pad_pic_auto': 'The connected one',
        'pad_detected': 'Connected: {name}.', 'pad_none': 'No controller connected.',
        'pad_hover_help': 'Point at an action to see its button, or at a button to see its actions.',
        'nav_home': 'Home', 'sec_display': 'Display', 'sec_upscaling': 'Upscaling',
        'sec_upscaling_sub': 'FSR, DLSS and quality modes', 'sec_image': 'Image quality',
        'sec_effects': 'Effects', 'sec_shaders': 'Shaders', 'sec_perf': 'Performance',
        'sec_launcher': 'Launcher', 'sec_maint': 'Maintenance', 'sec_player': 'Player', 'sec_game': 'Game',
        'sec_compat': 'Compatibility',
        'sec_vram': 'Video memory',
        'vram_budget': 'Video memory budget',
        'vram_budget_auto': 'Auto ({gb} GB detected)',
        'vram_budget_auto_shared': 'Auto (shared memory: no limits)',
        'vram_budget_auto_unknown': 'Auto (could not measure: no limits)',
        'vram_budget_gb': '{gb} GB',
        'vram_budget_gb_plus': '{gb} GB or more',
        'vram_budget_help': 'How much video memory the launcher plans with. Auto uses your card\'s. Pick less if other programs use part '
                            'of it, or more if you know your card has more. It decides which options are offered and the game uses it to spend less '
                            'memory (it caps the GPU copy buffers and the texture cache). At 3 GB or less it also turns on Low VRAM mode: the biggest '
                            'textures are kept at lower detail. Tested on a simulated 2-4 GB card; it does not promise 60 FPS on a real card.',
        'vram_override': 'I know what I\'m doing',
        'vram_override_help': 'Unlocks the options greyed out for lack of video memory. They can crash the game or stutter; '
                              'Play is never blocked.',
        'vram_line': '{name}: {gb} GB of video memory (tier {tier}).',
        'vram_line_chosen': '{name}: budget chosen by you, {gb} GB (tier {tier}).',
        'vram_line_shared': '{name}: memory shared with the system; the video part cannot be known, so nothing is greyed out.',
        'vram_line_unknown': 'Could not measure the video memory, so nothing is greyed out.',
        'overlays_off': 'Turn off overlays',
        'overlays_off_help': 'For the game only: turns off other programs\' Vulkan layers (ReShade, RivaTuner, '
                             'recorders). Turn it on if the screen stays black or the game closes.',

        'launcher_browser': 'Open this launcher in my web browser',
        'launcher_browser_help': 'Use it if the launcher window stays black. It is the same page, opened in your web '
                                 'browser. It applies the next time you open OWL; closing the tab closes the launcher.',
        'sec_mouse': 'Mouse', 'sec_prompts': 'Interface', 'sec_pad': 'Controller',
        'sec_pad_extra': 'Controller settings', 'sec_aiming': 'Aiming',
        'sub_kbm': 'Keyboard and mouse', 'sub_pad': 'Controller',
        'grp_face': 'Buttons', 'grp_shoulders': 'Triggers and sticks', 'grp_menu': 'Menu and touchpad',
        'grp_dpad': 'D-pad · adrenaline, tactical echo, fire mode',
        'grp_move': 'Movement (left stick)', 'grp_swipe': 'Touchpad swipes · OWL commands',
        'tab_online': 'Multiplayer', 'online_beta': 'BETA',
        'online_warning': 'Testing beta: private multiplayer between friends, without the official servers. One PC creates the room and the others join it over a virtual LAN (Radmin VPN). Report bugs in GitHub issues with the log folder.',
        'online_network': 'Virtual LAN', 'online_refresh': 'Refresh',
        'online_net_radmin': 'Radmin VPN connected · {ip}', 'online_net_tailscale': 'Tailscale connected · {ip}',
        'online_net_lan': 'No Radmin VPN: home network only · {ip}', 'online_net_none': 'No virtual LAN',
        'online_net_help': "Install Radmin VPN (free). The host creates a network (Network → Create network) and the others join it with its name and password. Everyone must see each other in Radmin's list. Tailscale and a home network work too.",
        'online_get_radmin': 'Download Radmin VPN',
        'save_failed': 'The change could not be saved: OWL cannot write its options file (a read-only folder, or '
                       'the antivirus or OneDrive has it open). Try again; if it keeps failing, open Check my setup.',
        'online_nickname': 'Your nickname', 'online_nickname_help': '3 to 16 letters, digits, _ or -. A different one for each player in the room.',
        'online_host': 'Create a room', 'online_host_help': "This PC is the room's server: keep it open while you play. If Windows asks about the firewall, allow private networks.",
        'online_host_button': 'Create room',
        'online_join': 'Join a room', 'online_join_help': 'The host sends you their connection file (Host-connection.zip, it has no secrets) and the room code.',
        'online_connection': 'Connection file', 'online_choose': 'Choose…', 'online_code': 'Room code',
        'online_join_button': 'Join',
        'online_room': 'Room', 'online_you_host': 'You are the host · {nickname}', 'online_you_join': 'You are in the room · {nickname}',
        'online_copy': 'Copy', 'online_copied': 'Code copied',
        'online_save_connection': 'Save connection file…', 'online_saved': 'File saved',
        'online_send': 'Send the others the code and the connection file.',
        'online_play': 'Play in the room (multiplayer)', 'online_close': 'Close the room', 'online_leave': 'Leave the room',
        'online_working': 'Opening the room…', 'online_closed': 'The room closed.',
        'online_steps': 'In the game',
        'online_steps_help': 'HOST: Multiplayer → Create your Warzone → pick one or more maps → at the bottom, Create Warzone (keyboard Q, Triangle or Y) → type a name → Create new Warzone.\nTHE OTHERS: Multiplayer → Browse Warzones → the Warzone shows up under Browse active once the host has created it → Join.\nDo not switch teams mid-match.',
        'online_notes': 'Before you play',
        'online_notes_help': '• Do NOT open the Co-op tab (Intercept): it does not work yet and the game closes.\n• The launcher cheats also work in multiplayer: this is for private matches between friends.\n• Ping depends on the distance between the PCs and on the host\'s connection.\n• The Warzones you create stay saved in your profile and show up again in new rooms.\n• This is a beta: if something fails, report it on GitHub with the log folder from every PC.',
        'online_missing': "The port's multiplayer folder is missing: download the port again.",
        'online_saves': 'Two play buttons, two saves',
        'online_saves_help': 'PLAY (at the bottom) opens the campaign with your usual save. PLAY IN THE ROOM opens multiplayer with a save of its own: the game starts at the main menu without your campaign progress. That is expected: your campaign save was not deleted or touched, PLAY shows it again. In multiplayer the rank, weapons and challenges are all unlocked. The new profile takes the language from Advanced → Game → Game language. In multiplayer the game renders at full resolution: DLSS / FSR stay on as anti-aliasing, but the modes that lower the resolution (Quality, Balanced, Performance) are campaign-only for now.',
        'more': 'More', 'less': 'Less', 'cancel': 'Cancel', 'ok': 'OK', 'yes': 'Yes',
        'open_logs_q': 'Open logs', 'close': 'Close', 'game_status': 'Status',
        'home_sub': 'Native Windows port', 'quick_links': 'Shortcuts',
        'reserved_key': 'The game or the port uses that key.',
        'home_hint': 'In game, Insert opens the port menu (on a controller: R3 + L2).',
        'free_camera_keys': 'Keys',
        'support': 'Support OWL', 'theme': 'Theme',
        'cache_label': 'Shader cache', 'all_options': 'All options',
        'all_options_help': 'Graphics, advanced and controls go back to their defaults.',
        'buttons': {'cross': 'Cross · jump / vault', 'circle': 'Circle · crouch / slide',
                    'square': 'Square · reload / pick up weapon', 'triangle': 'Triangle · switch weapon',
                    'l1': 'L1 · OWL command', 'r1': 'R1 · grenade', 'l2': 'L2 · aim', 'r2': 'R2 · fire',
                    'l3': 'L3 · sprint', 'r3': 'R3 · melee', 'options': 'Options · pause', 'touchpad_left': 'Touchpad · left click',
                    'touchpad_right': 'Touchpad · right click', 'up': 'Up', 'down': 'Down',
                    'left': 'Left', 'right': 'Right',
                    'move_forward': 'Forward', 'move_back': 'Back', 'move_left': 'Left', 'move_right': 'Right',
                    'swipe_up': 'Swipe up', 'swipe_down': 'Swipe down', 'swipe_left': 'Swipe left',
                    'swipe_right': 'Swipe right'},
        # OWL 1.0 launcher tidy-up (these win over the entries above and the shared texts).
        'tab_display': 'Display', 'tab_graphics': 'Graphics',
        'sec_screen': 'Screen', 'sec_frames': 'Frame rate', 'sec_hdr': 'HDR',
        'render_res': 'Output resolution',
        'render_res_help': 'The size of the picture sent to your screen; usually your monitor\'s resolution. '
                           'How sharp the 3D scene is depends on Graphics → Upscaling quality.',
        'ultrawide_help': 'For 21:9 and 32:9 monitors: more view at the sides, HUD and menus stay 16:9 in the '
                          'middle. Replaces the output resolution.',
        'fps_limit_help': 'Above 60 goes past what the PS4 ran; game speed stays right. With VSync on, '
                          'your monitor\'s refresh rate is also a limit.',
        'vsync_help': 'Stops tearing. Off: a little less input delay.',
        'frame_pacer': 'Even frame pacing',
        'frame_pacer_help': 'Shows frames at equal intervals: less judder, with a little more input delay.',
        'fast_loading': 'Fast loading',
        'fast_loading_help': 'Lifts the frame limit on loading screens so they finish sooner.',
        'hdr_output': 'HDR output',
        'hdr_output_help': 'Needs Windows HDR on (Settings → Display → Use HDR) and an HDR monitor. '
                           'More options in game (Insert → Image).',
        'hdr_paper_white': 'HDR brightness (paper white)',
        'hdr_paper_white_help': 'How bright normal white looks. 200 nits suits most rooms; lower it in a dark room.',
        'res_method': 'Upscaler',
        'res_method_upscale': 'AMD FSR 3.1 (any graphics card)',
        'res_method_fsr4': 'AMD FSR 4 (Radeon RX 9000)',
        'res_method_dlss': 'NVIDIA DLSS (GeForce RTX)',
        'res_method_xess': 'Intel XeSS (any recent graphics card)',
        'res_method_native': 'none, native resolution (FSR 3.1 can lose the card on Radeon RX 5000/6000)',
        'res_method_help': 'Suggested for your graphics card: {pick}. DLSS on a card without it, or FSR 4 on '
                           'an older Radeon, falls back to FSR 3.1.',
        'upscale_quality': 'Upscaling quality',
        'upscale_quality_help': 'Full resolution draws the 3D scene at the output resolution (true 4K at 4K): '
                                'sharpest, heaviest. Native draws it at 1080p. Quality, Balanced and Performance '
                                'draw it smaller for more FPS, but never above 1080p: at 4K all three use the same '
                                '1080p scene as Native, so they are not faster (a bigger scene caused lighting '
                                'glitches). Ultra performance goes lower (720p at 4K). HUD and menus stay sharp in '
                                'every mode.',
        'frame_gen_help': 'Adds a made-up frame between each pair of real ones: about twice the FPS on screen, '
                          'a little more input delay. Best from 60 real FPS up. DLSS needs a GeForce RTX 40 or 50. '
                          'The FPS limit counts the frames you see, made-up ones included: with 2x, a limit of 60 '
                          'makes the game run at 30. HDR output is off while frame generation is on.',
        'frame_gen_multiplier': 'Frames generated',
        'frame_gen_multiplier_help': 'How many frames you see per game frame: 2x makes one, 3x two and 4x three '
                                     '(DLSS multi frame generation, GeForce RTX 50). More is smoother and adds a '
                                     'little delay.',
        'frame_gen_multiplier_one': 'Only 2x on this card: 3x and 4x (DLSS multi frame generation) need a GeForce '
                                    'RTX 50.',
        'reflex': 'NVIDIA Reflex', 'reflex_labels': ['Off', 'On', 'On + Boost'],
        'reflex_help': 'Less input delay when the graphics card is the limit. GeForce only; ignored elsewhere.',
        'anisotropy_help': 'Keeps floors and walls sharp at an angle. 16x costs almost nothing.',
        'smaa': 'SMAA edge smoothing',
        'smaa_help': 'Smooths jagged edges when no upscaler runs (output resolution 1080p). '
                     'DLSS and FSR already smooth edges.',
        'fsr1': 'FSR 1 scaling to the screen',
        'fsr1_help': 'Only when the output resolution is lower than your screen (for example 1080p on a 4K '
                     'monitor): sharper than plain stretching.',
        'sharpen_help': 'Sharpens that scaling.',
        'perf_help': 'All on by default. If the picture looks wrong or the game closes, turn them off one at a '
                     'time to find the cause, and tell us on the OWL GitHub page.',
        'draw_pipe': 'Parallel drawing', 'draw_pipe_help': 'Prepares GPU work on two threads. More FPS.',
        'nowait_writes': 'Don\'t wait for GPU copies',
        'nowait_help': 'The game goes on while the GPU copies data. More FPS.',
        'fast_locks': 'Fast thread sync', 'fast_locks_help': 'Lighter locking between the game\'s threads. More FPS.',
        'stale_readback': 'Don\'t wait for GPU results',
        'stale_help': 'Uses the last result the GPU sent back. More FPS; turn off if lighting or objects look wrong.',
        'deferred_readback': 'Collect GPU results later',
        'deferred_help': 'Fewer pauses; turn off if textures or shadows look wrong.',
        'home_setup': 'Current setup', 'on': 'On', 'off': 'Off',
        'online_warning': 'Beta: private matches between friends, without the official servers. One PC hosts '
                          'the room; the others join over a virtual LAN. Report bugs on the OWL GitHub page '
                          '(Issues) with the log folder of every PC.',
        'online_steps_help': '1. Host: Multiplayer → Create your Warzone → pick maps → Create Warzone (Q, Triangle '
                             'or Y) → type a name → Create new Warzone.\n2. Everyone else: Multiplayer → Browse '
                             'Warzones → Browse active → Join.\n3. Don\'t switch teams mid-match.',
        'online_notes_help': '• Don\'t open the Co-op tab (Intercept): it doesn\'t work yet and closes the game.\n'
                             '• Cheats work in multiplayer too: this is for private matches.\n'
                             '• Ping depends on the distance between PCs and the host\'s connection.\n'
                             '• Warzones you create stay in your profile for later rooms.',
        'online_saves_help': 'PLAY (at the bottom) opens the campaign with your save. PLAY IN THE ROOM uses a '
                             'separate multiplayer save that starts at the main menu with rank, weapons and '
                             'challenges unlocked; your campaign save is untouched. In multiplayer the scene '
                             'renders at full resolution (Quality, Balanced and Performance are campaign-only '
                             'for now).',
        # The new look (web/app2.js, web/style2.css); "ui_" keys are its own.
        'ui_look': 'Launcher look', 'ui_look_labels': ['Classic', 'New'],
        'ui_look_help': 'New: the simpler layout (Play, Graphics, Display & sound, Controls, Performance, Help). '
                        'Classic: the earlier layout, with everything where it always was. Both change the same settings.',
        'ui_classic_view': 'Classic view',
        'ui_nav_play': 'Play', 'ui_nav_display': 'Display & sound', 'ui_nav_perf': 'Performance',
        'ui_nav_help': 'Help & setup', 'ui_nav_more': 'More', 'ui_sec_sound_lang': 'Sound & language',
        'ui_desc_graphics': 'Quality preset, upscaling, frame generation and image options.',
        'ui_desc_display': 'Window mode, resolution, frame rate, HDR, sound and the game\'s language.',
        'ui_desc_controls': 'Keyboard, mouse and controller.',
        'ui_desc_performance': 'Video memory, shader preparation and your shader list.',
        'ui_desc_health': 'Game files, add-ons and a check of this PC.',
        'ui_desc_advanced': 'Rarely needed switches and launcher options.',
        'ui_rec_title': 'Recommended for your PC',
        'ui_rec_line': 'For {card}: the {preset} preset with {method}.',
        'ui_rec_card_unknown': 'your graphics card',
        'ui_rec_active': 'Auto is on: the launcher picks this from your graphics card.',
        'ui_rec_custom': 'Your preset now: {preset}. Using the recommendation changes the preset\'s quality options '
                         '(not your controls).',
        'ui_rec_match': 'Your settings already match the recommendation.',
        'ui_rec_apply': 'Use recommended', 'ui_rec_in_use': 'In use', 'ui_rec_tune': 'Fine-tune graphics',
        'ui_st_game_ok': 'Game ready', 'ui_st_game_missing': 'Game folder needed',
        'ui_st_vram': '{gb} GB video memory', 'ui_st_vram_shared': 'Shared video memory',
        'ui_st_mem_low': 'Low free memory right now',
        'ui_st_shaders_ok': 'Shaders prepared before play', 'ui_st_shaders_off': 'Shader preparation off',
        'ui_setup_first': 'Choose your game folder to play',
        'ui_checks_passed': '{n} checks passed',
        'ui_game_files': 'Game files', 'ui_tools': 'Tools',
        'ui_pad_hint': 'Controller: D-pad to move, A to choose, B to go back, LB / RB to change page.',
    },
}
# The window's colours (style.css [data-theme]) and its background while the page loads.
THEMES = {'vektan': '#0b0f13', 'helghast': '#070606'}
# The launcher's look: 'classic' (web/app.js + style.css, OWL 1.3) or 'new' (web/app2.js + style2.css on the
# same page, same calls, same settings). "launcher_ui" in user/launcher.json; KZSF_LAUNCHER_LOOK=new|classic
# overrides it for one run, and so does ?ui=new|classic in the browser launcher's address. The new look is the
# default from OWL 1.3.0 on; "Classic view" at the bottom of its menu (or Advanced > Launcher look) goes back.
LOOKS = ('classic', 'new')
LOOK_DEFAULT = 'new'
BUTTON_GROUPS = (('grp_face', ('cross', 'circle', 'square', 'triangle')),
                 ('grp_shoulders', ('l1', 'r1', 'l2', 'r2', 'l3', 'r3')),
                 ('grp_menu', ('options', 'touchpad_left', 'touchpad_right')),
                 ('grp_dpad', ('up', 'down', 'left', 'right')),
                 ('grp_move', ('move_forward', 'move_back', 'move_left', 'move_right')),
                 ('grp_swipe', ('swipe_up', 'swipe_down', 'swipe_left', 'swipe_right')))


# Why available() said no, for user/launcher.log (issue #2: "missing" hid the real cause).
UNAVAILABLE_REASON = ''


def _unblock_own_files():
    """Removes Windows' "downloaded from the internet" mark from the launcher's own DLLs. A zip
    unpacked with Explorer passes the mark to every file, and .NET Framework can refuse to load
    marked assemblies (pythonnet, WebView2 Core/WinForms): the new window then never opens."""
    base = getattr(sys, '_MEIPASS', None)
    if os.name != 'nt' or not base:
        return 0
    count = 0
    for folder, _dirs, names in os.walk(base):
        for name in names:
            if name.lower().endswith(('.dll', '.pyd', '.exe')):
                try:
                    os.remove(os.path.join(folder, name) + ':Zone.Identifier')
                    count += 1
                except OSError:
                    pass
    if count:
        print(f'Launcher: removed the download mark from {count} of its own files')
    return count


def webview2_version():
    """The Edge WebView2 Runtime's version from the registry; '' when it is not installed."""
    try:
        import winreg
    except ImportError:
        return ''
    client = r'Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}'
    for hive, key in ((winreg.HKEY_LOCAL_MACHINE, 'SOFTWARE\\WOW6432Node\\' + client),
                      (winreg.HKEY_LOCAL_MACHINE, 'SOFTWARE\\' + client), (winreg.HKEY_CURRENT_USER, 'Software\\' + client)):
        try:
            with winreg.OpenKey(hive, key) as k:
                version = str(winreg.QueryValueEx(k, 'pv')[0])
                if version not in ('', '0.0.0.0'):  # what an uninstall leaves behind
                    return version
        except OSError:
            pass
    return ''


def _windows_details():
    """WebView2 Runtime and .NET Framework versions from the registry, for the log."""
    try:
        import winreg
    except ImportError:
        return ''
    version = webview2_version()
    found = ['WebView2 Runtime ' + version if version else 'WebView2 Runtime not in the registry']
    try:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'SOFTWARE\Microsoft\NET Framework Setup\NDP\v4\Full') as k:
            found.append('.NET Framework release ' + str(winreg.QueryValueEx(k, 'Release')[0]))
    except OSError:
        found.append('.NET Framework 4 not found')
    return ', '.join(found)


def available():
    """Whether pywebview can show the page in Edge WebView2 (not the old Internet Explorer engine).
    On no, UNAVAILABLE_REASON names the cause and user/launcher.log gets the details."""
    global UNAVAILABLE_REASON
    _unblock_own_files()
    try:
        import webview  # noqa: F401
        from webview.platforms import winforms
    except Exception as e:  # noqa: BLE001  (no pywebview, no pythonnet / .NET)
        import traceback
        traceback.print_exc()
        UNAVAILABLE_REASON = (f'the part that hosts WebView2 did not load ({type(e).__name__}: {e}) '
                              f'[{_windows_details()}]')
        return False
    renderer = getattr(winforms, 'renderer', '')
    if renderer != 'edgechromium':
        UNAVAILABLE_REASON = f'pywebview chose the renderer "{renderer or "none"}", not Edge WebView2 [{_windows_details()}]'
        return False
    return True


class Api:
    """The calls of the page (window.pywebview.api.<name>); names starting with _ stay hidden."""

    def __init__(self, core):
        self._core = core
        self._window = None
        self._settings = core.load_launcher()
        self._shown = threading.Event()
        self._graphics = core.load_graphics()
        self._process = None
        self._run_dir = None
        self._update = None
        self._updating = False
        self._paths_move = None  # a move of the shader cache / saves folder in progress (kzsf_paths)
        self._paths_cancel = False
        self._fsr4_busy = False
        self._texpack_stop = None  # threading.Event while a pack builds
        self._texpack_view = None
        self._online = None  # multiplayer/kz_online.Online, once the Multiplayer page is used
        self._online_busy = False
        self._connection = ''
        self._health = None  # the last results of Check my setup (kzsf_health.view)
        self._health_busy = False
        self._trophy_page = kzsf_trophy_page.TrophyPage()  # the Trophies page's file, read once per run
        self._shader_export = None  # kzsf_shaders.Export of the last count (None until counted)
        self._shader_busy = False
        self._shader_sent = None  # the P lines of the last send, for "I sent it"
        self._shader_sent_rl = False
        self._support = kzsf_support.Session(core)  # Create support file (kzsf_support.py)
        self._support_busy = False
        self._rollback = None  # going back to OWL 1.2.0 (kzsf_rollback.py): cancel / done / finished
        self._ready_at = None  # when the page drew itself (time.monotonic)
        self._touched = False  # the player used the page (a call beyond opening it)
        self._vram_late = False  # the page drew before the graphics probe answered: redraw when it does
        self._probe_thread = threading.Thread(target=self._probe_job, daemon=True)
        self._probe_thread.start()

    # -- texts and pages ----------------------------------------------------------------------

    def _t(self, key, **values):
        core = self._core
        text = WEB_TEXTS.get(core.LANG, WEB_TEXTS['en']).get(key)
        if text is not None and values and isinstance(text, str):
            text = text.format(**values)
        if text is None:
            text = core.tr(key, **values)
        return text

    def _pages(self):
        c, t = self._core, self._t
        aspects = {'2560x1080': '21:9', '3440x1440': '21:9', '3840x1600': '21:9', '5120x1440': '32:9'}

        def select(key, label, values, labels, help_key=None, help_text='', **extra):
            return {'type': 'select', 'key': key, 'label': t(label), 'help': t(help_key) if help_key else help_text,
                    'options': [[v, l] for v, l in zip(values, labels)], **extra}

        vram = self._vram_context()

        def vselect(group, key, label, values, labels, help_key=None, help_text='', **extra):
            """select() whose options the video memory may grey out (launcher/data/vram_tiers.json)."""
            item = select(key, label, values, labels, help_key, help_text, **extra)
            if vram['mb'] is not None:
                item['options'] = kzsf_vram.annotate(group, item['options'], vram['mb'], vram['source'], c.LANG,
                                                     vram['override'])
                item['vram_note'] = kzsf_vram.note(item['options'], vram['mb'], c.LANG, vram['override'])
            return item

        def toggle(key, label, help_key=None, **extra):
            return {'type': 'toggle', 'key': key, 'label': t(label), 'help': t(help_key) if help_key else '', **extra}

        def slider(key, label, low, high, step, unit='', help_key=None, default=None, **extra):
            return {'type': 'slider', 'key': key, 'label': t(label), 'help': t(help_key) if help_key else '',
                    'min': low, 'max': high, 'step': step, 'unit': unit, 'default': default, **extra}

        display = {'id': 'display', 'icon': 'monitor', 'title': t('tab_display'), 'note': t('graphics_note'),
                   'sections': [
            {'title': t('sec_screen'), 'items': [
                select('display_mode', 'display_mode', c.DISPLAY_MODES,
                       [t('mode_windowed'), t('mode_borderless'), t('mode_fullscreen')]),
                select('window_size', 'window_size', c.WINDOW_SIZES, [s.replace('x', ' × ') for s in c.WINDOW_SIZES],
                       'window_size_help', show_if={'key': 'display_mode', 'in': ['windowed']}),
                vselect('render_resolution', 'render_resolution', 'render_res', c.RENDER_RESOLUTIONS,
                       [t('res_720p'), t('res_native'), '1440p (2560 × 1440)', '1800p (3200 × 1800)', '4K (3840 × 2160)'],
                       'render_res_help'),
                select('ultrawide', 'ultrawide', c.ULTRAWIDE,
                       [t('ultrawide_off')] + [f"{s.replace('x', ' × ')} · {aspects[s]}" for s in c.ULTRAWIDE[1:]],
                       'ultrawide_help'),
                slider('fov', 'fov', c.FOV_MIN, c.FOV_MAX, 5, '%', 'fov_help', default=100),
            ]},
            {'title': t('sec_frames'), 'items': [
                select('fps_limit', 'fps_limit', c.FPS_LIMITS,
                       ['30 FPS', '60 FPS', '120 FPS', '144 FPS', '240 FPS', t('fps_unlimited')], 'fps_limit_help'),
                select('present_mode', 'present_mode', c.PRESENT_MODES, t('present_modes'), 'present_mode_help'),
                toggle('vsync', 'vsync', 'vsync_help', show_if={'key': 'present_mode', 'in': ['auto']}),
                toggle('frame_pacer', 'frame_pacer', 'frame_pacer_help'),
                toggle('fast_loading', 'fast_loading', 'fast_loading_help'),
                toggle('show_fps', 'show_fps'),
            ]},
            {'title': t('sec_hdr'), 'items': [
                toggle('hdr_output', 'hdr_output', 'hdr_output_help'),
                slider('hdr_paper_white', 'hdr_paper_white', 80, 500, 10, ' nits', 'hdr_paper_white_help',
                       default=200, show_if={'key': 'hdr_output', 'in': ['1']}),
            ]},
        ]}
        graphics = {'id': 'graphics', 'icon': 'image', 'title': t('tab_graphics'), 'note': t('graphics_note'),
                    'sections': [
            {'title': t('graphics_preset'), 'items': [
                vselect('graphics_preset', 'graphics_preset', 'graphics_preset', c.GRAPHICS_PRESETS, t('gp_labels'), None,
                        help_text=t('graphics_preset_help', gpu=self._card_text())),
            ]},
            {'title': t('sec_vram'), 'help': vram['line'], 'items': [
                select('vram_budget', 'vram_budget', ['auto'] + [str(mb) for mb in vram['choices']], vram['labels'],
                       help_text=t('vram_budget_help')),
                toggle('vram_override', 'vram_override', 'vram_override_help'),
            ]},
            {'title': t('sec_upscaling'), 'subtitle': t('sec_upscaling_sub'), 'items': [
                self._xess_select(vselect('res_method', 'res_method', 'res_method', c.RES_METHODS,
                       [t('res_method_upscale'), t('res_method_fsr4'), t('res_method_dlss'), t('res_method_xess')],
                       help_text=t('res_method_help', pick=self._suggested_method()))),
                {'type': 'fsr4', 'label': t('fsr4_files'), 'help': t('fsr4_help'),
                 'show_if': {'key': 'res_method', 'in': ['fsr4']}},
                select('upscale_quality', 'upscale_quality', c.UPSCALE_QUALITIES,
                       [t('uq_full'), t('uq_native'), t('uq_quality'), t('uq_balanced'), t('uq_performance'), t('uq_ultra')],
                       'upscale_quality_help'),
                vselect('frame_gen', 'frame_gen', 'frame_gen', c.FRAME_GENS,
                       [t('frame_gen_off'), t('frame_gen_fsr3'), t('frame_gen_dlss')], 'frame_gen_help'),
                # Only DLSS makes more than one frame; the card decides how many choices there are, and
                # a card with only 2x gets the one choice, greyed.
                vselect('frame_gen_multiplier', 'frame_gen_multiplier', 'frame_gen_multiplier',
                       c.FRAME_GEN_MULTIPLIERS[:c.frame_gen_max(self._card()) - 1],
                       [f'{m}x' for m in c.FRAME_GEN_MULTIPLIERS[:c.frame_gen_max(self._card()) - 1]],
                       help_text=t('frame_gen_multiplier_help' if c.frame_gen_max(self._card()) > 2
                                   else 'frame_gen_multiplier_one'),
                       show_if={'key': 'frame_gen', 'in': ['dlss']},
                       disabled=c.frame_gen_max(self._card()) <= 2),
                select('reflex', 'reflex', ['0', '1', '2'], t('reflex_labels'), 'reflex_help'),
            ]},
            {'title': t('sec_image'), 'items': [
                select('anisotropy', 'anisotropy', c.ANISOTROPY, [t('aniso_game'), '2x', '4x', '8x', '16x'],
                       'anisotropy_help'),
                select('mip_lod_bias', 'mip_bias', c.MIP_BIASES,
                       [f"-2 ({t('mip_sharper')})", f"-1 ({t('mip_sharper')})", f"-0.5 ({t('mip_sharper')})",
                        t('mip_game'), f"+0.5 ({t('mip_softer')})", f"+1 ({t('mip_softer')})",
                        f"+2 ({t('mip_softer')})"], 'mip_bias_help'),
                select('lod_distance', 'lod_distance', c.LOD_DISTANCES, t('lod_labels'), 'lod_distance_help'),
                self._texpack_row(),
                toggle('smaa', 'smaa', 'smaa_help'),
                toggle('fsr1', 'fsr1', 'fsr1_help'),
                toggle('rcas', 'sharpen', 'sharpen_help', show_if={'key': 'fsr1', 'in': ['1']}),
            ]},
            {'title': t('sec_effects'), 'help': t('effects_help'), 'grid': True, 'items': [
                toggle(k, k) for k in ('motion_blur', 'depth_of_field', 'bloom', 'film_grain', 'camera_shake')]},
            {'title': t('sec_compat'), 'items': [
                toggle('overlays_off', 'overlays_off', 'overlays_off_help'),
            ]},
        ]}

        buttons = {name: label for name, label, _, _ in c.BUTTONS}
        defaults = {name: (key, pad) for name, _, key, pad in c.BUTTONS}
        groups = [{'title': t(title), 'buttons': [
            {'name': n, 'label': buttons[n], 'key': defaults[n][0], 'pad': defaults[n][1],
             'fixed_pad': {'l2': 'LT / L2', 'r2': 'RT / R2',
                           **{m: 'L stick' for m in ('move_forward', 'move_back', 'move_left', 'move_right')}}.get(n)}
             for n in names]}
            for title, names in BUTTON_GROUPS]
        controls = {'id': 'controls', 'icon': 'gamepad', 'title': t('tab_controls'), 'tabs': [
            {'id': 'kbm', 'title': t('sub_kbm'), 'sections': [
                {'type': 'keys', 'help': t('controls_help'), 'groups': groups},
                {'title': t('sec_mouse'), 'help': t('mouse_look_help'), 'items': [
                    toggle('mouse_look', 'mouse_look'),
                    slider('mouse_sens', 'mouse_sens', 0.2, 10.0, 0.1, '', default=1.0, decimals=1),
                    slider('mouse_turn_boost', 'mouse_turn', 1, 12, 1, '', default=6, prefix='x'),
                    toggle('mouse_invert', 'mouse_invert'),
                ]},
                {'title': t('sec_aiming'), 'items': [
                    toggle('mouse_look_ramp', 'look_ramp', 'mouse_look_ramp_help'),
                    toggle('mouse_aim_assist', 'aim_assist', 'mouse_aim_assist_help'),
                    slider('mouse_ads', 'ads_sens', 20, 300, 10, '%', default=100),
                    slider('mouse_sprint_turn', 'sprint_turn', 100, 500, 25, '%', 'sprint_turn_help', default=100),
                ]},
                {'title': t('sec_prompts'), 'items': [
                    select('prompt_style', 'prompt_style', [0, 1, 2, 3, 4, 5], t('prompt_styles'), 'prompt_style_help')]},
            ]},
            {'id': 'pad', 'title': t('sub_pad'), 'sections': [
                {'type': 'pads', 'help': t('controller_help'), 'groups': groups,
                 'options': [list(p) for p in c.PAD_BUTTONS]},
                {'title': t('sec_pad_extra'), 'items': [
                    slider('vibration', 'vibration', 0, 100, 5, '%', default=100),
                    slider('pad_dead_zone', 'dead_zone', 0, 30, 1, '%', default=0),
                    toggle('pad_look', 'pad_look', 'pad_look_help'),
                    slider('pad_look_sens', 'pad_look_sens', 20, 400, 10, '%', default=100,
                           show_if={'key': 'pad_look', 'in': ['1']}),
                    slider('pad_look_curve', 'pad_look_curve', 10, 30, 1, '', 'pad_look_curve_help', default=16,
                           show_if={'key': 'pad_look', 'in': ['1']}),
                    toggle('pad_look_ramp', 'look_ramp', 'pad_look_ramp_help'),
                    toggle('pad_aim_assist', 'aim_assist', 'pad_aim_assist_help'),
                    slider('pad_ads', 'ads_sens', 20, 300, 10, '%', default=100,
                           show_if={'key': 'pad_look', 'in': ['1']}),
                    slider('pad_sprint_turn', 'sprint_turn', 100, 500, 25, '%', 'sprint_turn_help', default=100),
                    slider('pad_speaker', 'pad_speaker', 0, 100, 5, '%', default=100),
                    select('light_strip', 'light_strip', c.LIGHT_STRIPS, t('light_strip_modes'), 'light_strip_help'),
                    {'type': 'color', 'key': 'light_strip_color', 'label': t('light_strip_color'), 'help': '',
                     'presets': [list(p) for p in zip(c.LIGHT_PRESETS, t('light_strip_presets'))],
                     'show_if': {'key': 'light_strip', 'in': ['custom']}},
                    {'type': 'help', 'help': t('pad_extra_help')},
                    toggle('quick_menu', 'quick_menu'),
                    toggle('quick_menu_hint', 'quick_menu_hint'),
                    toggle('owl_menu', 'owl_menu', 'owl_menu_help'),
                    toggle('third_person', 'third_person', 'third_person_help'),
                    toggle('trophy_popups', 'trophy_popups'),
                    select('menu_combo', 'menu_combo', [0, 1, 2, 3], t('menu_combos')),
                    {'type': 'help', 'help': t('quick_menu_help')},
                ]},
                {'title': t('sec_dualsense'), 'items': [
                    select('adaptive_triggers', 'adaptive_triggers', c.ADAPTIVE_TRIGGER_LEVELS,
                           t('adaptive_trigger_levels')),
                    select('adaptive_trigger_style', 'adaptive_trigger_style', c.TRIGGER_STYLES,
                           t('adaptive_trigger_styles'), show_if={'key': 'adaptive_triggers', 'in': ['1', '2', '3']}),
                    select('player_lights', 'player_lights', c.PLAYER_LIGHTS, t('player_lights_modes')),
                    {'type': 'help', 'help': t('dualsense_help')},
                ]},
            ]},
        ], 'actions': [{'id': 'reset_controls', 'label': t('reset_defaults')}]}

        cheats = {'id': 'cheats', 'icon': 'bolt', 'title': t('tab_cheats'), 'note': t('cheats_help'), 'sections': [
            {'title': t('sec_player'), 'items': [
                toggle(k, k, k + '_help') for k in ('cheat_god', 'cheat_ammo', 'cheat_no_reload', 'cheat_sprint',
                                                    'cheat_echo')]},
            {'title': t('debug'), 'items': [
                toggle('cheat_chapters', 'cheat_chapters', 'cheat_chapters_help'),
                {'type': 'keys_info', 'label': t('free_camera'), 'help': t('free_camera_help'), 'keys': ['F9', 'F10']},
            ]},
        ]}

        languages = c.game_languages(self._settings['game_dir'], self._settings['update_dir'])
        game_section = {'title': t('sec_game'), 'items': [
            select('game_language', 'game_language', ['auto'] + [l[0] for l in languages],
                   [t('game_language_auto')] + [l[2] for l in languages], 'game_language_help'),
            slider('music_volume', 'music_volume', 0, 100, 5, '%', 'music_volume_help', default=100),
            select('sound_output', 'sound_output', c.SOUND_OUTPUTS, t('sound_outputs'), 'sound_output_help')]}
        advanced = {'id': 'advanced', 'icon': 'sliders', 'title': t('tab_advanced'), 'warning': t('advanced_help'),
                    'sections': [
            game_section,
            {'title': t('sec_shaders'), 'items': [
                toggle('precompile', 'precompile', 'precompile_help'),
                toggle('async_shaders', 'async_shaders', 'async_help'),
                toggle('smart_pending', 'smart_pending', 'smart_pending_help'),
            ]},
            {'title': t('sec_perf'), 'help': t('perf_help'), 'items': [
                toggle('draw_pipe', 'draw_pipe', 'draw_pipe_help'),
                toggle('nowait_writes', 'nowait_writes', 'nowait_help'),
                toggle('fast_locks', 'fast_locks', 'fast_locks_help'),
                toggle('stale_readback', 'stale_readback', 'stale_help'),
                toggle('deferred_readback', 'deferred_readback', 'deferred_help'),
                select('frames_queued', 'frames_queued', c.FRAMES_QUEUED,
                       [t('queued_1'), t('queued_2'), t('queued_0')]),
            ]},
            {'title': t('sec_launcher'), 'items': [
                select('launcher_ui', 'ui_look', list(LOOKS), t('ui_look_labels'), 'ui_look_help'),
                toggle('discord_rpc', 'discord_rpc', 'discord_rpc_help'),
                toggle('launcher_browser', 'launcher_browser', 'launcher_browser_help'),
                {'type': 'button', 'label': t('reshade'), 'id': 'open_bin', 'button': t('open_bin'), 'icon': 'folder',
                 'help': t('reshade_help') + ' ' + t('reshade_found' if any(
                     (c.PORT_DIR / 'bin' / n).is_file() for n in ('ReShade.ini', 'ReShade64.dll', 'dxgi.dll'))
                     else 'reshade_missing')},
                # RecompLauncher has its own shortcuts; this one would start OWL without it.
                *([] if c.RECOMPLAUNCHER else [
                    {'type': 'button', 'label': t('shortcut'), 'help': t('shortcut_help'),
                     'button': t('shortcut_create'), 'id': 'create_shortcut', 'icon': 'home'}]),
            ]},
            {'title': kzsf_paths.tr(c, 'sec_storage'), 'items': [
                {'type': 'paths', 'kind': 'cache'}, {'type': 'paths', 'kind': 'save'}]},
            {'title': t('sec_maint'), 'items': [
                {'type': 'toggle', 'key': 'shader_share', 'label': kzsf_shaders.tr(c, 'toggle'),
                 'help': kzsf_shaders.tr(c, 'toggle_help')},
                {'type': 'cache', 'label': t('cache_label'), 'button': t('clear_cache')},
                {'type': 'button', 'label': t('all_options'), 'help': t('all_options_help'), 'button': t('reset_all'),
                 'id': 'reset_all', 'danger': True},
            ]},
            # Going back to OWL 1.2.0 (kzsf_rollback.py, web/rollback.js). Not inside RecompLauncher: it installs OWL.
            *([] if c.RECOMPLAUNCHER else [{'title': kzsf_rollback.tr(c, 'sec'), 'items': [
                {'type': 'button', 'label': kzsf_rollback.tr(c, 'label'), 'help': kzsf_rollback.tr(c, 'help'),
                 'button': kzsf_rollback.tr(c, 'button'), 'id': 'rollback', 'icon': 'reset'}]}]),
        ]}
        home = {'id': 'home', 'icon': 'home', 'title': t('nav_home'), 'type': 'home'}
        online = {'id': 'online', 'icon': 'users', 'title': t('tab_online'), 'type': 'online', 'badge': t('online_beta')}
        health = {'id': 'health', 'icon': 'check', 'title': kzsf_health.tr(c, 'nav'), 'type': 'health'}
        trophies = {'id': 'trophies', 'icon': 'trophy', 'title': kzsf_trophy_page.tr(c, 'nav_trophies'), 'type': 'trophies'}
        return [home, health, display, graphics, controls, cheats, trophies, online, advanced]

    def _texts(self):
        t = self._t
        keys = ('play', 'playing', 'preparing', 'game_folder', 'game_folder_help', 'update_folder',
                'update_folder_help', 'browse', 'open_saves', 'open_shots', 'open_logs', 'donate',
                'footer_hint', 'language', 'update_now', 'update_notes', 'update_later', 'fsr4_ready',
                'fsr4_missing', 'fsr4_download', 'press_key', 'clear_confirm', 'reset_all_confirm',
                'update_previous_failed', 'cleared', 'bug_report', 'benchmark', 'bench_copy', 'bench_copied')
        texts = {k: t(k) for k in keys}
        texts.update(kzsf_health.texts(self._core))
        texts.update({k: t(k) for k in self._core.kzsf_dlc.TEXTS['en']})
        texts.update({k: t(k) for k in self._core.kzsf_trophy.TEXTS['en']})
        texts.update(kzsf_trophy_page.texts(self._core))
        texts.update(kzsf_shaders.texts(self._core))
        texts.update(kzsf_support.texts(self._core))
        texts.update(kzsf_rollback.texts(self._core))
        texts.update(WEB_TEXTS.get(self._core.LANG, WEB_TEXTS['en']))
        return texts

    def _values(self):
        c = self._core
        s = self._settings
        values = dict(self._graphics)
        for key in ('window_size', 'mouse_look', 'mouse_sens', 'mouse_invert', 'mouse_turn_boost', 'smart_pending',
                    'precompile', 'draw_pipe', 'nowait_writes', 'fast_locks', 'res_method', 'discord_rpc', 'pad_dead_zone',
                    'pad_look', 'pad_look_sens', 'pad_look_curve', 'light_strip', 'light_strip_color',
                    'mouse_look_ramp', 'mouse_aim_assist', 'mouse_ads', 'mouse_sprint_turn',
                    'pad_look_ramp', 'pad_aim_assist', 'pad_ads', 'pad_sprint_turn',
                    'pad_speaker', 'music_volume', 'sound_output', 'quick_menu', 'quick_menu_hint', 'trophy_popups', 'prompt_style', 'upscale_quality',
                    'owl_menu', 'third_person', 'check_updates', 'game_language', 'menu_combo', 'graphics_preset', 'overlays_off',
                    'launcher_browser', 'vram_override'):
            values[key] = s.get(key, c.LAUNCHER_DEFAULTS.get(key))
        values['window_size'] = s.get('window_size') if s.get('window_size') in c.WINDOW_SIZES else '1920x1080'
        values['ultrawide'] = s.get('ultrawide') if s.get('ultrawide') in c.ULTRAWIDE else 'off'
        values['frame_gen'] = s.get('frame_gen') if s.get('frame_gen') in c.FRAME_GENS else 'off'
        values['frame_gen_multiplier'] = c.frame_gen_multiplier(s, self._card())
        values['res_method'] = s.get('res_method') if s.get('res_method') in c.RES_METHODS else 'upscale'
        if values['graphics_preset'] not in c.GRAPHICS_PRESETS:
            values['graphics_preset'] = 'custom'
        if values['sound_output'] not in c.SOUND_OUTPUTS:
            values['sound_output'] = 'auto'
        if values['light_strip'] not in c.LIGHT_STRIPS:
            values['light_strip'] = 'game'
        values['light_strip_color'] = c.light_color(values['light_strip_color'])
        if values['upscale_quality'] not in c.UPSCALE_QUALITIES:
            values['upscale_quality'] = 'native'
        values['launcher_theme'] = s.get('launcher_theme') if s.get('launcher_theme') in THEMES else 'vektan'
        values['launcher_ui'] = s.get('launcher_ui') if s.get('launcher_ui') in LOOKS else LOOK_DEFAULT
        if values['game_language'] not in [l[0] for l in c.game_languages(s['game_dir'], s['update_dir'])]:
            values['game_language'] = 'auto'
        values['fov'] = c.fov_percent(s.get('fov'))
        values['shader_share'] = s.get('shader_share') == 'yes'
        values['mouse_turn_boost'] = c.turn_boost(s.get('mouse_turn_boost'))
        return values

    def _game(self):
        c = self._core
        ok, message, needs_update = c.check_game(self._settings['game_dir'], self._settings['update_dir'])
        level = 'ok' if ok else ('warn' if needs_update or not self._settings['game_dir'] else 'error')
        if ok:
            sfo = c.read_sfo(Path(self._settings['game_dir']) / 'sce_sys' / 'param.sfo')
            if sfo and str(sfo.get('TITLE_ID')) != c.TITLE_ID:
                level = 'warn'
        return {'ok': ok, 'message': message, 'level': level, 'needs_update': needs_update,
                'game_dir': self._settings['game_dir'], 'update_dir': self._settings['update_dir']}

    def _art(self, name, width):
        """The game's own picture (sce_sys/pic0.png, icon0.png) as a data URL, at most this wide."""
        game = self._settings.get('game_dir')
        if not game:
            return ''
        path = Path(game) / 'sce_sys' / name
        try:
            from PIL import Image
            import io
            with Image.open(path) as source:
                image = source.convert('RGB')
            if image.width > width:
                image = image.resize((width, image.height * width // image.width), Image.LANCZOS)
            buffer = io.BytesIO()
            image.save(buffer, 'JPEG', quality=88)
            return 'data:image/jpeg;base64,' + base64.b64encode(buffer.getvalue()).decode()
        except ImportError:  # no Pillow: the file as it is
            try:
                return 'data:image/png;base64,' + base64.b64encode(path.read_bytes()).decode()
            except OSError:
                return ''
        except Exception:  # noqa: BLE001  (missing or unreadable picture: none)
            return ''

    def get_state(self):
        c = self._core
        return {'lang': c.LANG, 'version': c.VERSION, 'owl_version': c.OWL_VERSION, 'owl_author': c.OWL_AUTHOR, 'texts': self._texts(), 'pages': self._pages(),
                'values': self._values(), 'game': self._game(), 'art': self._art('pic0.png', 1600),
                'icon': self._art('icon0.png', 128), 'key_map': self._settings['key_map'],
                'pad_map': self._settings['pad_map'], 'playing': self._process is not None,
                'fsr4_ready': not self._core.kzsf_fsr4.missing(c.FSR4_DIR),
                'texpack': self._texpack_view,
                'update': self._update_view(), 'reserved': sorted(c.RESERVED_KEYS),
                'dlc': self._dlc(), 'trophy': self._trophy(), 'vram': self._vram_view(),
                'warmup': kzsf_health.warmup_note(c),
                'online': self.online_info(), 'health': self._health, 'shader': self._shader_view(),
                'paths': self.paths_view(), 'recommend': self._recommend(), 'look_env': look_env()}

    def _recommend(self):
        """What Auto would pick for this PC (kzsf_launcher.auto_preset: the card's name and video memory, or the
        player's budget), for the new look's "Recommended for your PC". Choosing it is set('graphics_preset',
        'auto'), the same as picking Auto on the Graphics page."""
        c, t = self._core, self._t
        preset, method = c.auto_preset(self._card())
        labels = dict(zip(c.GRAPHICS_PRESETS, t('gp_labels')))
        name, mb = self._card()
        return {'preset': preset, 'preset_label': labels.get(preset, preset), 'method': method,
                'method_label': self._suggested_method(), 'card': self._card_text() if name else '',
                'mb': mb or None}

    # -- check my setup (kzsf_health.py) -------------------------------------------------------

    def health_run(self):
        """Runs the checks in the background: the page hears 'health' with the results."""
        if self._health_busy:
            return
        self._health_busy = True
        c = self._core

        def work():
            try:
                self._health = kzsf_health.check_all(c, dict(self._settings), dict(self._graphics), 'web')
            finally:
                self._health_busy = False
            self._emit('health', self._health)
        threading.Thread(target=work, daemon=True).start()

    def health_action(self, action):
        kzsf_health.perform(self._core, action, self._settings, self._graphics)
        return {'values': self._values()}

    # -- create support file (kzsf_support.py) --------------------------------------------------

    def support_prepare(self):
        """Builds the support file's contents (a few seconds: the graphics card is asked) and writes the exact
        files to user/support/what-is-sent/. Nothing is zipped or sent yet. The page shows the list."""
        c = self._core
        if self._support_busy:
            return {'busy': True}
        self._support_busy = True
        try:
            return {'support': self._support.prepare(self._settings, self._graphics)}
        except Exception as error:  # noqa: BLE001  (the page shows it)
            return {'error': kzsf_support.tr(c, 'failed', error=f'{type(error).__name__}: {error}')}
        finally:
            self._support_busy = False

    def support_show(self):
        """\"See what's sent\": opens the folder with the exact files."""
        folder = self._support.preview_folder()
        if folder.is_dir() and not os.environ.get(kzsf_support.NO_OPEN_ENV):
            self._core.open_folder(folder)
        return {}

    def support_create(self):
        """Writes the zip (Desktop, else the OWL folder) and opens its folder. Nothing leaves the PC."""
        c = self._core
        if self._support_busy:
            return {'busy': True}
        self._support_busy = True
        try:
            path, label = self._support.create(self._settings, self._graphics)
            self._support.cancel()
            try:
                if not os.environ.get(kzsf_support.NO_OPEN_ENV):
                    c.kzsf_report.show_in_folder(path)
            except OSError:
                pass
            where = kzsf_support.tr(c, 'desktop' if label == 'desktop' else 'owl_folder')
            return {'text': kzsf_support.tr(c, 'done', name=path.name, where=where)}
        except (OSError, ValueError) as error:
            return {'error': kzsf_support.tr(c, 'failed', error=f'{type(error).__name__}: {error}')}
        finally:
            self._support_busy = False

    def support_cancel(self):
        self._support.cancel()
        return {}

    # -- options ------------------------------------------------------------------------------

    def set(self, key, value):
        c = self._core
        if key == 'launcher_theme' and value not in THEMES:
            value = 'vektan'
        if key == 'launcher_ui' and value not in LOOKS:
            value = LOOK_DEFAULT
        if key == 'shader_share':
            self._settings['shader_share'] = 'yes' if value else 'no'
            c.save_launcher(self._settings)
            if value:
                self._shader_refresh()
            return {'values': self._values(), 'shader': self._shader_view()}
        if key in ('vram_budget', 'vram_override'):
            # The greyed-out options depend on both: the page gets every page again.
            if key == 'vram_budget':
                self._graphics[key] = kzsf_vram.normalize_budget(value)
                c.save_graphics({key: self._graphics[key]})
            else:
                self._settings[key] = bool(value)
                c.save_launcher(self._settings)
            return {'values': self._values(), 'pages': self._pages(), 'vram': self._vram_view(),
                    'recommend': self._recommend()}
        if key == 'graphics_preset':
            value = value if value in c.GRAPHICS_PRESETS else 'custom'
            graphics, _ = c.apply_preset(value, self._settings, self._card())
            self._settings['graphics_preset'] = value
            c.save_launcher(self._settings)
            if graphics:
                self._graphics.update(graphics)
                c.save_graphics(graphics)
            return {'values': self._values()}
        # Changing an option of the preset by hand makes it Custom.
        custom = key in c.PRESET_KEYS and self._settings.get('graphics_preset', 'custom') != 'custom'
        if custom:
            self._settings['graphics_preset'] = 'custom'
        if key in c.GRAPHICS_DEFAULTS:
            value = ('1' if value else '0') if isinstance(value, bool) else str(value)
            self._graphics[key] = value
            c.save_graphics({key: value})
            if custom:
                c.save_launcher(self._settings)
                return {'values': self._values()}
            return value
        if key == 'fov':
            value = c.fov_percent(value)
        elif key == 'mouse_turn_boost':
            value = c.turn_boost(value)
        elif key == 'mouse_sens':
            value = max(0.2, min(10.0, round(float(value) * 10) / 10))
        elif key == 'light_strip_color':
            value = c.light_color(value)
        elif key in ('pad_dead_zone', 'pad_speaker', 'music_volume', 'prompt_style', 'menu_combo', 'pad_look_sens',
                     'pad_look_curve', 'mouse_ads', 'mouse_sprint_turn', 'pad_ads', 'pad_sprint_turn'):
            value = int(value)
        elif not isinstance(value, bool):
            value = str(value)
        self._settings[key] = value
        c.save_launcher(self._settings)
        return {'values': self._values()} if custom else value

    def _probe_job(self):
        """Background: the graphics probe (kzsf_health.query_vulkan in a child process). A page that drew before it
        answered used the launcher's own guess (nvidia-smi / registry): draw it again with the real numbers."""
        kzsf_health.gpu_info(self._core)
        if self._vram_late and self._window is not None:
            self._vram_late = False
            self._emit('state', self.get_state())

    def _vram_info(self, wait=0.0):
        """kzsf_vram.detect() of this PC: from the probe when it has answered (waiting up to `wait` seconds),
        else from the launcher's own guess, which is not cached (the probe's answer replaces it)."""
        probe = kzsf_health.probe_result()
        if probe is None and wait:
            self._probe_thread.join(wait)
            probe = kzsf_health.probe_result()
        if probe is None:
            self._vram_late = True
            probe = kzsf_health.probe_result()  # it may have answered just now: _probe_job then saw no late flag
            if probe is not None:
                self._vram_late = False
        if probe is None:
            return kzsf_vram.detect([], self._card_raw())
        if not hasattr(self, '_vram_cache'):
            self._vram_cache = kzsf_vram.detect(probe.get('devices', []), self._card_raw(), probe.get('error', ''))
        return self._vram_cache

    def _card_raw(self):
        if not hasattr(self, '_card_cache'):
            self._card_cache = self._core.graphics_card()
        return self._card_cache

    def _vram_context(self, wait=3.0):
        """What the pages need to grey options out: the MB the launcher plans with (None: nothing greyed out), where
        it comes from, the override, the budget choices and their labels, and the one-line description."""
        c, t = self._core, self._t
        info = self._vram_info(wait)
        setting = self._graphics.get('vram_budget', 'auto')
        mb, source = kzsf_vram.budget_mb(setting, info)
        info_line = kzsf_vram.summary(info, setting, c.LANG, self._settings.get('vram_override', False))
        choices = kzsf_vram.load_table()['budget_choices_mb']
        auto_mb, auto_source = kzsf_vram.budget_mb('auto', info)   # what Auto would plan with, whatever is chosen now
        if auto_source == 'detected':
            auto = t('vram_budget_auto', gb=kzsf_vram.gb_text(auto_mb))
        else:
            auto = t('vram_budget_auto_shared' if info['kind'] == 'integrated' else 'vram_budget_auto_unknown')
        labels = [auto] + [t('vram_budget_gb_plus' if mb_ == choices[-1] else 'vram_budget_gb', gb=kzsf_vram.gb_text(mb_))
                           for mb_ in choices]
        name = info['name'] or '?'
        if mb is None:
            line = t('vram_line_shared', name=name) if info['kind'] == 'integrated' else t('vram_line_unknown')
        else:
            line = t('vram_line_chosen' if source == 'chosen' else 'vram_line', name=name, gb=info_line['gb'],
                     tier=info_line['tier'] or '-')
        return {'mb': mb, 'source': source, 'override': bool(self._settings.get('vram_override', False)),
                'choices': choices, 'labels': labels, 'line': line, 'info': info, 'tier': info_line['tier']}

    def _vram_view(self):
        v = self._vram_context(0)
        return {'mb': v['mb'], 'source': v['source'], 'kind': v['info']['kind'], 'tier': v['tier'], 'line': v['line']}

    def _card(self):
        """(name, MB) the launcher plans with: the name of the card, the video memory of the detected card or of
        the player's budget (0 for shared / unknown memory: Auto then picks Medium, nothing is greyed out)."""
        name, _ = self._card_raw()
        info = self._vram_info()
        mb, _ = kzsf_vram.budget_mb(self._graphics.get('vram_budget', 'auto'), info)
        # The name of the card the game picks (Vulkan), the one the size belongs to.
        return (info['name'] if info['source'] == 'vulkan' and info['name'] else name, mb or 0)

    def _xess_select(self, item):
        """OWL: "Intel XeSS" greyed out with the reason while Intel's libxess.dll (shipped in bin\\) is
        missing, damaged or cannot start (kzsf_xess.py), the XeSS line under the upscaler help, and a
        note on Intel Arc cards (Auto's pick stays as it is: XeSS is not tested on Arc)."""
        c = self._core
        state = c.kzsf_xess.status(c.kzsf_xess.folder(c.PORT_DIR, self._settings))
        item['options'] = c.kzsf_xess.grey_options(item['options'], state, c.LANG)
        item['help'] = (item.get('help') or '') + ' ' + c.kzsf_xess.text('help', c.LANG) + ' ' + \
            c.kzsf_xess.describe(state, c.LANG) + '.'
        try:
            arc = state['ok'] and c.kzsf_xess.is_intel_arc(self._card()[0])
        except Exception:  # the card name is a hint only: never break the settings page over it
            arc = False
        if arc:
            item['help'] += ' ' + c.kzsf_xess.text('arc_note', c.LANG)
        return item

    def _suggested_method(self):
        """The upscaler Auto picks for this graphics card, as its menu label."""
        method = self._core.auto_preset(self._card())[1]
        return self._t({'dlss': 'res_method_dlss', 'fsr4': 'res_method_fsr4',
                        'native': 'res_method_native'}.get(method, 'res_method_upscale'))

    def _card_text(self):
        name, mb = self._card()
        return (f'{name}, {kzsf_vram.gb_text(mb)} GB' if mb else name) if name else '?'

    def assign_key(self, name, key):
        """The capture of the page: a key serves one button, whichever had it gets this one's old key."""
        c = self._core
        if not key or key in c.RESERVED_KEYS:
            return {'ok': False}
        keys = self._settings['key_map']
        defaults = {n: k for n, _, k, _ in c.BUTTONS}
        old = keys.get(name, defaults[name])
        for other in defaults:
            if other != name and keys.get(other, defaults[other]) == key:
                keys[other] = old
        keys[name] = key
        c.save_launcher(self._settings)
        return {'ok': True, 'key_map': keys}

    def pads(self):
        """The game controllers connected now, best first (the Controller page's picture)."""
        return {'pads': kzsf_pads.detect()}

    def set_pad(self, name, value):
        self._settings['pad_map'][name] = value
        self._core.save_launcher(self._settings)

    def reset_controls(self):
        self._settings.update(key_map={}, pad_map={}, mouse_look=True, mouse_sens=1.0, mouse_invert=False,
                              mouse_turn_boost=6, pad_dead_zone=0, pad_speaker=100, quick_menu=True,
                              quick_menu_hint=True, light_strip='game',
                              light_strip_color=self._core.LAUNCHER_DEFAULTS['light_strip_color'],
                              **{k: self._core.LAUNCHER_DEFAULTS[k] for k in AIM_KEYS})
        self._core.save_launcher(self._settings)
        self.set('vibration', '100')
        for key in ('adaptive_triggers', 'adaptive_trigger_style', 'player_lights'):  # DualSense
            self.set(key, self._core.GRAPHICS_DEFAULTS[key])
        return self.get_state()

    def reset_all(self):
        c = self._core
        self._graphics = dict(c.GRAPHICS_DEFAULTS)
        c.save_graphics(self._graphics)
        self._settings.update(window_size='1920x1080', key_map={}, pad_map={}, mouse_look=True, mouse_sens=1.0,
                              mouse_invert=False, mouse_turn_boost=6, smart_pending=True, precompile=True,
                              draw_pipe=True, nowait_writes=True, fast_locks=True, res_method='upscale', frame_gen='off',
                              ultrawide='off', discord_rpc=True, pad_dead_zone=0, pad_speaker=100, fov=100,
                              sound_output='auto', light_strip='game',
                              light_strip_color=c.LAUNCHER_DEFAULTS['light_strip_color'],
                              quick_menu=True, quick_menu_hint=True, trophy_popups=True,
                              owl_menu=c.LAUNCHER_DEFAULTS['owl_menu'],
                              third_person=c.LAUNCHER_DEFAULTS['third_person'],
                              **{k: c.LAUNCHER_DEFAULTS[k] for k in AIM_KEYS})
        c.save_launcher(self._settings)
        return self.get_state()

    def set_language(self, code):
        c = self._core
        if code in c.TEXTS:
            c.LANG = code
            self._settings['language'] = code
            c.save_launcher(self._settings)
            self._health = None  # its texts are in the other language
        return self.get_state()

    # -- game folder, folders, links ----------------------------------------------------------

    def _file_dialog(self, *args, **kwargs):
        # Windows' file and folder dialogs must run on a single-threaded (STA) COM thread. pywebview calls
        # this API from a plain Python thread, which .NET makes multi-threaded (MTA); there the shell dialog
        # can hang for good on some PCs (shell extensions such as cloud drives), freezing the launcher
        # (issue #2). So the dialog gets its own STA thread.
        if hasattr(self._window, 'push'):  # a web browser: Windows' own dialogs (kzsf_browser.py)
            return self._window.create_file_dialog(*args, **kwargs)
        import webview
        args = (getattr(webview.FileDialog, args[0].upper()),) + args[1:]
        if os.name != 'nt':
            return self._window.create_file_dialog(*args, **kwargs)
        import ctypes
        import threading
        box = {}

        def run():
            ctypes.windll.ole32.CoInitializeEx(None, 0x2)  # COINIT_APARTMENTTHREADED
            try:
                box['result'] = self._window.create_file_dialog(*args, **kwargs)
            except Exception as error:  # shown as "no folder chosen" rather than a stuck call
                print(f'File dialog failed: {error!r}')
            finally:
                ctypes.windll.ole32.CoUninitialize()

        thread = threading.Thread(target=run, name='file-dialog', daemon=True)
        thread.start()
        thread.join()
        return box.get('result')

    def _ask_folder(self, current):
        if current and not Path(current).is_dir():
            current = ''  # a folder on a removed drive or a deleted folder
        result = self._file_dialog('folder', directory=current or '')
        return Path(result[0] if isinstance(result, (list, tuple)) else result) if result else None

    def choose_game(self):
        c = self._core
        folder = self._ask_folder(self._settings['game_dir'])
        if folder:
            # The eboot.bin may be one level down (a folder holding CUSA00190/ or another release).
            if not (folder / 'eboot.bin').is_file():
                folder = next((folder / i for i in sorted(c.TITLE_IDS) if (folder / i / 'eboot.bin').is_file()),
                              folder)
            self._settings['game_dir'] = str(folder)
            c.save_launcher(self._settings)
        return {'game': self._game(), 'art': self._art('pic0.png', 1600), 'icon': self._art('icon0.png', 128),
                'dlc': self._dlc()}  # the release may differ

    def _dlc(self):
        return self._core.kzsf_dlc.view(self._core, self._settings)

    def _trophy(self):
        return self._core.kzsf_trophy.view(self._core)

    # The trophy key (kzsf_trophy.py): checked against the player's own trophy file, saved in
    # user/ps4/trophy/key.txt only when it is not wrong. Called from the page's thread: the check takes a
    # few seconds at most. The key text is never kept or logged here.
    def save_trophy_key(self, text):
        result = self._core.kzsf_trophy.apply_key(self._core, self._settings, text)
        self._trophy_page.forget()
        result['trophy'] = self._trophy()
        return result

    def choose_trophy_key_file(self):
        c = self._core
        picked = self._file_dialog('open', allow_multiple=False,
                                   file_types=('Text files (*.txt)', 'All files (*.*)'))
        path = picked[0] if isinstance(picked, (list, tuple)) and picked else picked
        if not path:
            return None
        text = c.kzsf_trophy.read_key_file(path)
        if text is None:
            return {'state': 'bad', 'message': c.tr('trophy_key_unreadable'), 'saved': False, 'trophy': self._trophy()}
        return self.save_trophy_key(text)

    def remove_trophy_key(self):
        self._core.kzsf_trophy.remove_key(self._core)
        self._trophy_page.forget()
        return {'trophy': self._trophy()}

    # The Trophies page (kzsf_trophy_page.py): the player's own trophy file and saved unlocks. The file is
    # decrypted in the background (the page hears 'trophies' with the view) and kept in memory for this run;
    # the icons come in small batches as data URLs. Nothing of it is written to disk or logged.
    def trophy_load(self):
        page = self._trophy_page
        serial = page.begin()
        core, settings = self._core, dict(self._settings)

        def work():
            try:
                view = page.load(core, settings)
            except Exception:  # noqa: BLE001  (never print: the error text may hold trophy text)
                view = {'state': 'unreadable', 'key': 'none', 'message': kzsf_trophy_page.tr(core, 'tr_unreadable')}
            if page.current(serial):
                self._emit('trophies', view)
        threading.Thread(target=work, daemon=True).start()

    def trophy_icons(self, ids):
        return self._trophy_page.icons(ids)

    def add_dlc_folder(self):
        c = self._core
        folder = self._ask_folder('')
        if folder:
            if not c.kzsf_dlc.add_folder(self._settings, folder):
                return {'error': c.tr('dlc_bad_path')}
            c.save_launcher(self._settings)
        return {'dlc': self._dlc()}

    def remove_dlc_folder(self, folder):
        self._core.kzsf_dlc.remove_folder(self._settings, folder)
        self._core.save_launcher(self._settings)
        return {'dlc': self._dlc()}

    def choose_update(self):
        folder = self._ask_folder(self._settings['update_dir'])
        if folder:
            self._settings['update_dir'] = str(folder)
            self._core.save_launcher(self._settings)
        return {'game': self._game()}

    def open(self, name):
        c = self._core
        path = {'saves': c.save_root() / 'savedata', 'shots': c.save_root() / 'screenshots', 'logs': c.LOGS_DIR,
                'run_logs': self._run_dir or c.LOGS_DIR, 'cache': c.cache_root()}.get(name)
        if path:
            c.open_folder(path)

    def bug_report(self):
        c = self._core
        try:
            path = c.kzsf_report.make_bug_report(c)
            c.kzsf_report.show_in_folder(path)
        except OSError as error:
            return {'error': c.tr('bug_report_failed', error=error)}
        return {'text': c.tr('bug_report_done', name=path.name)}

    def benchmark(self):
        return self._core.kzsf_report.benchmark(self._core)

    def open_bin(self):
        folder = self._core.PORT_DIR / 'bin'
        if folder.is_dir():
            os.startfile(folder)

    def create_shortcut(self):
        c = self._core
        try:
            c.create_play_shortcut()
        except (OSError, subprocess.SubprocessError) as error:
            return {'error': c.tr('shortcut_failed', error=error)}
        return {'text': c.tr('shortcut_done')}

    def open_url(self, name):
        c = self._core
        url = {'donate': c.DONATE_URL, 'radmin': 'https://www.radmin-vpn.com/', 'issues': c.kzsf_report.ISSUES_URL,
               'notes': (self._update or {}).get('page'), 'trophy_key': c.kzsf_trophy.KEY_HELP_URL}.get(name)
        if url:
            webbrowser.open(url)

    # -- going back to OWL 1.2.0 (kzsf_rollback.py) ---------------------------------------------

    def _rollback_check(self):
        c, rb = self._core, kzsf_rollback
        if self._process is not None:
            return rb.tr(c, 'busy_game')
        if self._updating:
            return rb.tr(c, 'busy_update')
        if self._rollback and not self._rollback.get('finished'):
            return rb.tr(c, 'busy')
        return ''

    def rollback_info(self):
        """Step 1 and 2 of "Go back to OWL 1.2.0": what happens, then the exact file. Nothing is done yet."""
        c, rb = self._core, kzsf_rollback
        busy = self._rollback_check()
        if busy:
            return {'error': busy}
        try:
            plan = rb.plan(c, self._settings)
        except rb.RollbackError as error:
            return {'error': rb.tr(c, error.key, **error.values)}
        except OSError as error:
            return {'error': rb.tr(c, 'failed', error=error)}
        return {'text': rb.explain(c, plan), 'confirm': rb.confirm_text(c), 'next': rb.tr(c, 'next')}

    def rollback_start(self, use_zip=False):
        """After the player's click on "Download and install" (or "I have the zip": a folder dialog for the
        downloaded file). Works in a thread; the page follows the 'rollback' events."""
        c, rb = self._core, kzsf_rollback
        busy = self._rollback_check()
        if busy:
            return {'error': busy}
        zip_path = None
        if use_zip:
            folder = self._ask_folder(str(Path.home() / 'Downloads'))
            if not folder:
                return {}
            zip_path = rb.find_zip(folder)
            if zip_path is None:
                return {'error': rb.tr(c, 'no_zip', name=rb.NAME)}
        try:
            plan = rb.plan(c, self._settings)
        except rb.RollbackError as error:
            return {'error': rb.tr(c, error.key, **error.values)}
        state = self._rollback = {'cancel': False}

        def progress(stage, done, total):
            if stage == 'download':
                text = rb.tr(c, 'downloading', done=c.human_size(done), total=c.human_size(total))
                pct = int(done * 100 / total) if total else 0
            else:
                text, pct = rb.tr(c, stage, target=plan['target']), None
            self._emit('rollback', {'text': text, 'pct': pct})

        def work():
            try:
                folder = rb.run(c, self._settings, plan, c.USER_DIR / 'temp' / 'rollback', zip_path=zip_path,
                                download=c.kzsf_update.download, progress=progress, cancelled=lambda: state['cancel'])
                state['done'] = str(folder)
                result = {'done': rb.tr(c, 'done', target=folder, exe=rb.LAUNCHER_EXE), 'folder': str(folder)}
            except rb.Cancelled:
                result = {'cancelled': rb.tr(c, 'cancelled')}
            except rb.RollbackError as error:
                result = {'error': rb.tr(c, error.key, **error.values)}
            except (OSError, ValueError, zipfile.BadZipFile) as error:
                offline = not zip_path
                result = {'error': rb.tr(c, 'failed', error=error) + ('\n\n' + rb.tr(c, 'manual', name=rb.NAME)
                                                                         if offline else ''), 'manual': offline}
            state['finished'] = True
            self._emit('rollback', result)

        threading.Thread(target=work, daemon=True).start()
        return {'started': True, 'text': rb.tr(c, 'checking') if zip_path else ''}

    def rollback_cancel(self):
        if self._rollback:
            self._rollback['cancel'] = True
        return {}

    def rollback_open(self, what):
        """'folder': the folder just installed; 'page': the 1.2.0 release page."""
        if what == 'page':
            webbrowser.open(kzsf_rollback.PAGE)
        elif what == 'folder' and self._rollback and self._rollback.get('done'):
            self._core.open_folder(Path(self._rollback['done']))
        return {}

    # -- storage folders (kzsf_paths.py) ------------------------------------------------------

    def paths_view(self):
        """What the Storage rows show: per folder its place, its state and the texts; plus a move in progress."""
        c, kp = self._core, kzsf_paths
        found = kp.effective(c, self._settings)
        journal = kp.unfinished(c)
        view = {}
        for kind in ('cache', 'save'):
            custom = bool((self._settings.get(kind + '_dir') or '').strip())
            gone = kind in found['fallback']
            half = bool(journal and journal.get('kind') == kind)
            name = kp.CACHE_NAME if kind == 'cache' else kp.SAVE_NAME
            warn = ''
            if gone:
                warn = kp.fallback_texts(c, {kind + '_dir': self._settings.get(kind + '_dir')})[0]
            elif half:
                warn = kp.tr(c, 'unfinished', target=journal.get('target', ''))
            view[kind] = {'title': kp.tr(c, kind + '_title'), 'help': kp.tr(c, kind + '_help', name=name),
                          'folder': str(found[kind]), 'custom': custom, 'warn': warn, 'half': half,
                          'chip': kp.tr(c, 'state_fallback' if gone else 'state_custom' if custom else 'state_default'),
                          'chip_state': 'error' if gone else 'ok' if custom else '',
                          'resume_target': journal.get('target', '') if half else ''}
        view['labels'] = {k: kp.tr(c, k) for k in ('change', 'use_default', 'open', 'cancel', 'resume')}
        view['move'] = self._paths_move
        return view

    def _paths_plan_text(self, kind, plan):
        c, kp = self._core, kzsf_paths
        extra = ''.join(kp.tr(c, key, **values) for key, values in plan['warnings'])
        values = {'target': plan['folder'], 'source': plan['source'], 'size': c.human_size(plan['bytes']),
                  'free': c.human_size(plan['free']), 'extra': ('\n\n' + extra.strip()) if extra else ''}
        return kp.tr(c, {'move': 'confirm_move', 'use': 'confirm_use', 'fresh': 'confirm_fresh'}[plan['mode']], **values)

    def paths_choose(self, kind):
        """The folder dialog, then the plan for that folder: {'confirm': text, 'chosen': path} or {'error': text}."""
        c, kp = self._core, kzsf_paths
        if kind not in ('cache', 'save'):
            return {}
        if self._process is not None or self._updating:
            return {'error': kp.tr(c, 'busy_game')}
        current = self._settings.get(kind + '_dir') or ''
        folder = self._ask_folder(current or str(kp.effective(c, self._settings)[kind]))
        if not folder:
            return {}
        return self.paths_plan(kind, str(folder))

    def paths_plan(self, kind, chosen):
        c, kp = self._core, kzsf_paths
        try:
            plan = kp.plan(c, self._settings, kind, chosen)
        except kp.Rejected as error:
            return {'error': kp.tr(c, error.key, **error.values)}
        return {'confirm': self._paths_plan_text(kind, plan), 'chosen': chosen}

    def paths_reset(self, kind):
        c, kp = self._core, kzsf_paths
        if kind not in ('cache', 'save'):
            return {}
        if self._process is not None or self._updating:
            return {'error': kp.tr(c, 'busy_game')}
        try:
            plan = kp.reset_plan(c, self._settings, kind)
        except kp.Rejected as error:
            return {'error': kp.tr(c, error.key, **error.values)}
        return {'confirm': self._paths_plan_text(kind, plan), 'chosen': '', 'reset': True}

    def paths_resume(self, kind):
        """Continue a move left half done (same target, same checks)."""
        journal = kzsf_paths.unfinished(self._core)
        if not journal or journal.get('kind') != kind:
            return {}
        target = Path(journal['target'])
        return self.paths_apply(kind, str(target.parent) if target.name in (kzsf_paths.CACHE_NAME, kzsf_paths.SAVE_NAME) else str(target), False)

    def paths_cancel(self):
        self._paths_cancel = True

    def paths_apply(self, kind, chosen, reset=False):
        """Starts the move (or just the switch) in the background; the page hears 'paths' events."""
        c, kp = self._core, kzsf_paths
        if kind not in ('cache', 'save'):
            return {}
        if self._process is not None or self._updating:
            return {'error': kp.tr(c, 'busy_game')}
        if self._paths_move:
            return {'error': kp.tr(c, 'busy_move')}
        try:  # checked again: the answer to the question may have come a minute later
            plan = kp.reset_plan(c, self._settings, kind) if reset else kp.plan(c, self._settings, kind, chosen)
        except kp.Rejected as error:
            return {'error': kp.tr(c, error.key, **error.values)}
        self._paths_cancel = False
        self._paths_move = {'kind': kind, 'text': kp.tr(c, 'progress', done=0, total=plan['files'], size='0 B',
                                                       size_total=c.human_size(plan['bytes'])), 'pct': 0}
        threading.Thread(target=self._paths_work, args=(kind, plan), daemon=True).start()
        return {'started': True, 'view': self.paths_view()}

    def _paths_work(self, kind, plan):
        c, kp = self._core, kzsf_paths
        last = [0.0]

        def progress(info):
            if info.get('verifying'):
                self._paths_move = {'kind': kind, 'text': kp.tr(c, 'verifying'), 'pct': 100}
            else:
                self._paths_move = {'kind': kind, 'pct': int(100 * info['bytes'] / max(1, info['bytes_total'])),
                                    'text': kp.tr(c, 'progress', done=info['done'], total=info['total'],
                                                  size=c.human_size(info['bytes']), size_total=c.human_size(info['bytes_total']))}
            if time.time() - last[0] > 0.25:
                last[0] = time.time()
                self._emit('paths', {'move': self._paths_move})
        text, ok = '', True
        try:
            if plan['mode'] == 'move':
                result = kp.move(c, self._settings, kind, plan['folder'], progress, lambda: self._paths_cancel, c.save_launcher)
            else:
                kp.switch(c, self._settings, kind, plan['folder'], c.save_launcher)
                result = {'source': plan['source'], 'target': str(plan['folder']), 'links': 0}
            text = kp.tr(c, 'done', target=result['target'], source=result['source']) + (
                kp.tr(c, 'done_links', n=result['links']) if result['links'] else '')
        except kp.Cancelled:
            text, ok = kp.tr(c, 'cancelled'), False
        except RuntimeError as error:
            n, first = error.args[1:3] if error.args and error.args[0] == 'verify' else (0, '')
            text, ok = kp.tr(c, 'verify_failed', n=n, first=first), False
        except OSError as error:
            text, ok = kp.tr(c, 'failed', error=error), False
        self._paths_move = None
        self._emit('paths', {'move': None, 'text': text, 'ok': ok, 'view': self.paths_view()})
        self.cache_size()  # the cache line of Maintenance follows the folder

    def cache_size(self):
        c = self._core

        def measure():
            size = sum(c.folder_size(p) for p in c.cache_paths())
            self._emit('cache', {'text': c.tr('cache_size', size=c.human_size(size)), 'size': c.human_size(size)})
        threading.Thread(target=measure, daemon=True).start()

    def clear_cache(self):
        c = self._core
        if self._process is not None:
            return {'error': c.tr('busy_running')}
        for path in c.cache_paths():
            import shutil
            shutil.rmtree(path, ignore_errors=True)
        self.cache_size()
        return {'ok': True}

    def cache_confirm_text(self):
        c = self._core
        return c.tr('clear_confirm', size=c.human_size(sum(c.folder_size(p) for p in c.cache_paths())))

    # -- FSR 4 files --------------------------------------------------------------------------

    def fsr4_download(self):
        c = self._core
        if self._fsr4_busy:
            return
        self._fsr4_busy = True

        def work():
            try:
                c.kzsf_fsr4.download(c.FSR4_DIR, lambda done, total: self._emit(
                    'fsr4', {'state': 'busy', 'text': c.tr('fsr4_downloading', done=done, total=total)}))
                self._emit('fsr4', {'state': 'ready', 'text': c.tr('fsr4_ready')})
            except OSError as e:
                self._emit('fsr4', {'state': 'error', 'text': c.tr('fsr4_failed', error=e)})
            self._fsr4_busy = False
        threading.Thread(target=work, daemon=True).start()

    # -- AI texture pack (kzsf_texpack.py) ----------------------------------------------------

    def _texpack_row(self):
        c, t = self._core, self._t
        suggested = c.kzsf_texpack.suggested_preset()
        labels = {p: t('texpack_' + p) for p in c.kzsf_texpack.PRESETS}
        options = [[p, t('texpack_suggested', preset=labels[p]) if p == suggested else labels[p]]
                   for p in c.kzsf_texpack.PRESETS]
        root = Path(c.USER_DIR) / 'texpack'
        have = sorted(p.name + ('' if (p / 'complete').exists() or not (p / '_work').exists()
                                else t('texpack_unfinished'))
                      for p in root.iterdir() if (p / 'index.txt').exists()) if root.is_dir() else []
        names = sorted(p.name for p in root.iterdir() if (p / 'index.txt').exists()) if root.is_dir() else []
        index = 0  # the game's texture_pack line in settings.ini (load_graphics doesn't carry it)
        try:
            for line in Path(c.SETTINGS_FILE).read_text(encoding='utf-8', errors='replace').splitlines():
                if line.strip().startswith('texture_pack='):
                    index = int(line.split('=', 1)[1].strip() or 0)
        except (OSError, ValueError):
            index = 0
        active = names[index - 1] if 0 < index <= len(names) else None
        return {'type': 'texpack', 'active': active, 'label': t('texpack_build'), 'help': t('texpack_help'), 'options': options,
                'suggested': suggested, 'start': t('texpack_start'), 'stop': t('texpack_stop'),
                'have': t('texpack_have', packs=', '.join(have)) if have else t('texpack_none')}

    def texpack_build(self, preset):
        c = self._core
        if self._texpack_stop is not None or preset not in c.kzsf_texpack.PRESETS:
            return
        if self._process is not None:
            return {'error': c.tr('texpack_close_game')}
        stop = self._texpack_stop = threading.Event()

        def show(state, text):
            self._texpack_view = {'state': state, 'text': text}
            self._emit('texpack', self._texpack_view)

        def progress(key, done, total, eta):
            if key.startswith('texpack_dl_'):
                show('busy', c.tr(key, percent=int(done * 100 / total) if total else 0))
            elif key == 'texpack_building':
                left = f'{eta // 3600} h {eta % 3600 // 60:02d} min' if eta and eta >= 3600 else \
                       f'{max(1, (eta or 0) // 60)} min'
                show('busy', c.tr(key, done=done, total=total, eta=left))
            else:
                show('busy', c.tr(key, done=done, total=total))

        def work():
            try:
                name = c.kzsf_texpack.build(c, self._settings['game_dir'], preset, progress, stop)
                index = c.kzsf_texpack.pack_index(c, name)
                if index:
                    c.save_graphics({'texture_pack': str(index)})
                show('ready', c.tr('texpack_done', name=name))
            except c.kzsf_texpack.Stopped:
                show('stopped', c.tr('texpack_stopped'))
            except OSError as e:
                show('error', c.tr('texpack_failed', error=e))
            self._texpack_stop = None
        show('busy', '…')
        threading.Thread(target=work, daemon=True).start()

    def texpack_stop(self):
        if self._texpack_stop is not None:
            self._texpack_stop.set()

    # -- updates ------------------------------------------------------------------------------

    def _update_view(self):
        if not self._update:
            return None
        c = self._core
        return {'text': c.tr('update_available', version=self._update['version']),
                'confirm': c.tr('update_confirm', version=self._update['version'],
                                size=c.human_size(self._update['size']))}

    def check_updates(self, quiet=False):
        c = self._core
        if not c.UPDATES_ENABLED:
            return

        def work():
            try:
                release, error = c.kzsf_update.check(os.environ.get('KZSF_UPDATE_AS_VERSION') or c.OWL_VERSION), None
            except (OSError, ValueError) as e:
                release, error = None, e
            if release:
                self._update = release
                self._emit('update', self._update_view())
            elif not quiet:
                text = c.tr('update_check_failed', error=error) if error else c.tr('update_none', version=c.OWL_VERSION)
                self._emit('message', {'text': text})
        threading.Thread(target=work, daemon=True).start()

    def install_update(self):
        c = self._core
        release = self._update
        if not release:
            return
        if self._process is not None:
            return {'error': c.tr('update_close_game')}
        if not c.FROZEN:  # running from source: git pulls the code, the page has the zip
            webbrowser.open(release['page'])
            return
        self._updating = True

        def progress(done, total):
            percent = int(done * 100 / total) if total else 0
            self._emit('status', {'text': c.tr('update_downloading', percent=percent), 'busy': True})

        def work():
            try:
                archive = c.kzsf_update.download(release, c.UPDATE_DIR, progress)
                self._emit('status', {'text': c.tr('update_unpacking'), 'busy': True})
                unpacked = c.UPDATE_DIR / 'new'
                source = c.kzsf_update.extract(archive, unpacked, Path(sys.executable).name)
                script = c.kzsf_update.install_script(source, c.PORT_DIR, os.getpid(), Path(sys.executable).name,
                                                      c.UPDATE_DIR, cleanup=(unpacked, archive))
                c.kzsf_update.run_script(script)
            except (OSError, ValueError, zipfile.BadZipFile) as e:
                self._updating = False
                self._emit('status', {'text': ''})
                self._emit('message', {'text': c.tr('update_failed', error=e), 'level': 'error'})
                return
            self._window.destroy()
            # The script copies the files once this process is gone: a thread left running kept it
            # alive with no window, so the update never applied (#87).
            c.kzsf_update.exit_for_update()
        threading.Thread(target=work, daemon=True).start()

    # -- share my shader list (kzsf_shaders.py) -----------------------------------------------

    def _shader_view(self):
        """What the Home card needs: the answer given, the count (None until counted), what is running."""
        export = self._shader_export
        counted = export is not None and not export.error
        return {'consent': self._settings.get('shader_share') if self._settings.get('shader_share') in ('yes', 'no') else None,
                'count': export.pipelines if counted else None, 'stages': export.stages if counted else 0,
                'unavailable': export is not None and bool(export.error), 'busy': self._shader_busy,
                'parts': self._shader_parts(export) if counted and export.pipelines else None,
                'recomplauncher': self._core.RECOMPLAUNCHER and kzsf_shaders.RL_ROUTE}

    def _shader_parts(self, export):
        """(this part, about how many) of a RecompLauncher send; None when one part holds it all or on GitHub."""
        if not (self._core.RECOMPLAUNCHER and kzsf_shaders.RL_ROUTE):
            return None
        if not hasattr(export, 'parts_cache'):
            export.parts_cache = kzsf_shaders.parts_estimate(self._core, export)
        part, parts = export.parts_cache
        return [part, parts] if parts > 1 else None

    def shader_consent(self, yes):
        """The answer to the question the first Play asks (and the launcher settings' toggle)."""
        self._settings['shader_share'] = 'yes' if yes else 'no'
        self._core.save_launcher(self._settings)
        if yes:
            self._shader_refresh()
        return {'shader': self._shader_view(), 'values': self._values()}

    def _shader_refresh(self):
        """Counts the new recipes in the background: the page hears 'shader'."""
        if self._shader_busy:
            return
        self._shader_busy = True
        c = self._core
        settings = dict(self._settings)

        def work():
            try:
                self._shader_export = kzsf_shaders.compute(c, settings)
            except Exception as error:  # noqa: BLE001  (a broken cache must not stop the launcher)
                print(f'Shader list: could not count: {type(error).__name__}: {error}', flush=True)
                self._shader_export = None
            finally:
                self._shader_busy = False
            self._emit('shader', self._shader_view())
        threading.Thread(target=work, daemon=True).start()

    def shader_send(self, mode):
        """'rl' (RecompLauncher's report) or 'github': prepares the list now, in the background; the page
        hears 'shader_sent' with what to do next."""
        c = self._core
        if self._shader_busy or mode not in ('rl', 'github') or (mode == 'rl' and not (c.RECOMPLAUNCHER and kzsf_shaders.RL_ROUTE)):
            return {}
        self._shader_busy = True
        settings = dict(self._settings)

        def work():
            result = {}
            try:
                export = kzsf_shaders.compute(c, settings)
                self._shader_export = export
                if export.error or not export.pipelines:
                    result = {'text': kzsf_shaders.tr(c, 'card_thanks') if not export.error
                              else kzsf_shaders.tr(c, 'failed', error=export.error)}
                elif mode == 'rl':
                    part = kzsf_shaders.parts_sent(c) + 1
                    _, count = kzsf_shaders.write_log(c, export)
                    self._shader_sent = kzsf_shaders.p_lines_of(export, count)
                    self._shader_sent_rl = True
                    result = {'text': kzsf_shaders.rl_message(c, count, export.pipelines - count, part)}
                else:
                    path = kzsf_shaders.write_gz(c, export)
                    self._shader_sent = kzsf_shaders.p_lines_of(export)
                    self._shader_sent_rl = False
                    c.kzsf_report.show_in_folder(path)
                    webbrowser.open(kzsf_shaders.issue_url(c, export, path.name))
                    result = {'text': kzsf_shaders.tr(c, 'github_done', n=export.pipelines)}
            except (OSError, ValueError) as error:
                result = {'error': kzsf_shaders.tr(c, 'failed', error=error)}
            finally:
                self._shader_busy = False
            self._emit('shader_sent', {**result, 'shader': self._shader_view()})
        threading.Thread(target=work, daemon=True).start()
        return {'busy': True, 'shader': self._shader_view()}

    def shader_preview(self):
        """"See what's sent": the list as plain text, opened in the player's text editor."""
        c = self._core
        try:
            export = kzsf_shaders.compute(c, dict(self._settings))
            if export.error:
                return {'error': kzsf_shaders.tr(c, 'failed', error=export.error)}
            self._shader_export = export
            path = kzsf_shaders.write_preview(c, export)
            if os.name == 'nt':
                os.startfile(path)  # noqa: S606  (the player's own text file, in their own folder)
            else:
                c.kzsf_report.show_in_folder(path)
        except (OSError, ValueError) as error:
            return {'error': kzsf_shaders.tr(c, 'failed', error=error)}
        return {'shader': self._shader_view()}

    def shader_mark_sent(self):
        """"I sent it": the P lines of the last send (else all counted now) are not counted again."""
        c = self._core
        export = self._shader_export
        lines = self._shader_sent if self._shader_sent is not None else (
            kzsf_shaders.p_lines_of(export) if export is not None else [])
        try:
            kzsf_shaders.mark_shared(c, lines)
            if self._shader_sent_rl and self._shader_sent is not None:
                kzsf_shaders.add_part(c)
        except OSError as error:
            return {'error': kzsf_shaders.tr(c, 'failed', error=error)}
        self._shader_sent = None
        self._shader_sent_rl = False
        self._shader_export = None
        self._shader_refresh()
        return {'text': kzsf_shaders.tr(c, 'sent_done'), 'shader': self._shader_view()}

    # -- playing ------------------------------------------------------------------------------

    def play(self, anyway=False):
        c = self._core
        if self._process is not None or self._updating:
            return {}
        ok, message, needs_update = c.check_game(self._settings['game_dir'], self._settings['update_dir'])
        if not ok:
            return {'error': f"{message}\n\n{self._t('fix_folder')}", 'page': 'home'}
        # Once, from the window's Play: the shader list question. Not for --play, --run, --script or Big Picture.
        if not anyway and not c.BIG_PICTURE and self._settings.get('shader_share') not in ('yes', 'no'):
            t = kzsf_shaders.tr
            return {'shader_ask': {'title': t(c, 'ask_title'), 'lines': [t(c, 'ask_what'), t(c, 'ask_why'), t(c, 'ask_how'), t(c, 'ask_check')],
                                   'yes': t(c, 'ask_yes'), 'no': t(c, 'ask_no')}}
        warning = '' if anyway else kzsf_health.play_warning(c, self._settings, self._graphics, 'web')
        if warning:
            return {'health': warning}
        try:
            self._process, out, err, self._run_dir = c.launch_game(self._settings, self._graphics, needs_update)
        except OSError as error:
            self._process = None
            return {'error': c.tr('cant_start', error=error)}
        threading.Thread(target=self._wait_game, args=(self._process, out, err), daemon=True).start()
        return {'playing': True}

    def _wait_game(self, process, out, err):
        code = kzsf_undo.wait(self._core, process)
        out.close()
        err.close()
        self._process = None
        c = self._core
        if code == c.RESTART_CODE:
            # "Apply and restart" in the game: the options it changed (gow3.ini) are read again.
            self._settings = c.load_launcher()
            self._graphics = c.load_graphics()
            self._emit('state', self.get_state())
            result = self.play(anyway=True)
            if result.get('error'):
                self._emit('message', {'text': result['error'], 'level': 'error'})
            else:
                self._emit('playing', {'playing': True})
            return
        self._emit('playing', {'playing': False})
        self.cache_size()
        undo = '' if code in (0, None) else kzsf_undo.offer(c, code, self._run_dir)
        # The in-game menu's changes (gow3.ini: controls, key bindings): read them again, or the
        # next save here would put the old ones back.
        self._settings = c.load_launcher()
        self._graphics = c.load_graphics()
        self._emit('state', self.get_state())
        if code in (0, None):  # closed normally (closing the window exits with 0)
            return
        if undo:
            self._emit('undo', {'text': undo, 'logs': self._t('open_logs_q'), 'later': kzsf_undo.tr(c, 'not_now'),
                                'restore': kzsf_undo.tr(c, 'restore')})
        else:
            self._emit('message', {'text': c.game_ended_text(code, self._run_dir), 'level': 'error', 'logs': True})

    def restore_settings(self):
        """The page's answer to 'undo': the options of the last start that worked (kzsf_undo)."""
        c = self._core
        if self._process is not None:
            return {'error': c.tr('busy_running')}
        done = kzsf_undo.restore(c)
        self._settings = c.load_launcher()
        self._graphics = c.load_graphics()
        return {'state': self.get_state(), 'text': kzsf_undo.tr(c, 'restored' if done else 'failed'), 'ok': done}

    # -- multiplayer (beta) -------------------------------------------------------------------

    def _kz_online(self):
        return self._core.online_module()

    def _room_view(self):
        online = self._online
        if not online or not online.alive():
            return None
        room = online.room
        return {'code': room['code'], 'host': room['host'], 'nickname': room['nickname'], 'slot': room['slot']}

    def online_info(self):
        t = self._t
        module = self._kz_online()
        if module is None:
            return {'missing': t('online_missing')}
        net = module.network()
        text = {'radmin': 'online_net_radmin', 'tailscale': 'online_net_tailscale',
                'lan': 'online_net_lan'}.get(net['kind'], 'online_net_none')
        return {'network': {'kind': net['kind'], 'text': t(text).replace('{ip}', net['ip'])},
                'nickname': self._settings.get('online_nickname', ''), 'connection': self._connection,
                'room': self._room_view(), 'busy': self._online_busy}

    def _online_session(self):
        if self._online is None:
            self._online = self._kz_online().Online(self._core.USER_DIR / 'online')
        return self._online

    def _online_start(self, work):
        """A room opens in the background (up to ~20 s): the page hears 'online' when it is done."""
        if self._online_busy:
            return
        self._online_busy = True

        def run():
            error = None
            try:
                work(self._online_session())
            except (OSError, ValueError, subprocess.SubprocessError) as e:
                error = str(e)
            self._online_busy = False
            info = self.online_info()
            if error:
                info['error'] = error
            self._emit('online', info)
        threading.Thread(target=run, daemon=True).start()

    def online_host(self, nickname):
        self.set('online_nickname', nickname)
        self._online_start(lambda online: online.host(nickname))
        return self.online_info()

    def online_join(self, code, nickname):
        self.set('online_nickname', nickname)
        if not self._connection:
            return {**self.online_info(), 'error': self._t('online_join_help')}
        self._online_start(lambda online: online.join(self._connection, code, nickname))
        return self.online_info()

    def online_choose_connection(self):
        result = self._file_dialog('open', allow_multiple=False,
                                   file_types=('Host connection (*.zip)', 'All files (*.*)'))
        if result:
            self._connection = str(result[0] if isinstance(result, (list, tuple)) else result)
        return self.online_info()

    def online_save_connection(self):
        import shutil
        online = self._online
        if not online or not online.room or not online.room.get('archive'):
            return {}
        result = self._file_dialog('save', save_filename='Host-connection.zip')

        if not result:
            return {}
        target = Path(result[0] if isinstance(result, (list, tuple)) else result)
        shutil.copyfile(online.room['archive'], target)
        return {'text': self._t('online_saved')}

    def online_close(self):
        if self._online:
            self._online.close()
        return self.online_info()

    def online_play(self):
        """The game in the room (kzsf_launcher.launch_online_game: saves apart from the campaign)."""
        c = self._core
        if self._process is not None or self._updating:
            return {}
        ok, message, _ = c.check_game(self._settings['game_dir'], self._settings['update_dir'])
        if not ok:
            return {'error': f"{message}\n\n{self._t('fix_folder')}", 'page': 'home'}
        if not self._online:
            return {'error': self._t('online_closed')}
        try:
            self._process, self._run_dir = c.launch_online_game(self._settings, self._graphics, self._online)
        except ValueError:
            self._process = None
            return {'error': self._t('online_closed')}
        except OSError as error:
            self._process = None
            return {'error': c.tr('cant_start', error=error)}

        def wait(process):
            process.wait()
            self._process = None
            self._emit('playing', {'playing': False})
            self._emit('online', self.online_info())
        threading.Thread(target=wait, args=(self._process,), daemon=True).start()
        return {'playing': True}

    # -- page events --------------------------------------------------------------------------

    def _emit(self, kind, data):
        if hasattr(self._window, 'push'):  # the page in a web browser (kzsf_browser.py)
            self._window.push(kind, data)
        elif self._window is not None:
            try:
                self._window.evaluate_js(f'window.kz && window.kz.event({json.dumps(kind)}, {json.dumps(data)})')
            except Exception:  # noqa: BLE001  (window closing)
                pass

    def ready(self):
        """The page has drawn itself: background work that answers with events."""
        c = self._core
        self._ready_at = time.monotonic()
        self._shown.set()
        kzsf_health.prefetch(c)
        if self._settings.pop('launcher_gpu_off_pending', None):
            # The software-drawn window worked: keep it that way (the GPU one stayed black, #82).
            c.save_launcher(self._settings)
        self.cache_size()
        if self._settings.get('shader_share') == 'yes':
            self._shader_refresh()
        if self._settings.get('check_updates', True):
            self.check_updates(quiet=True)
        if c.UPDATES_ENABLED and c.kzsf_update.failed_update(c.UPDATE_DIR):
            self._emit('message', {'text': c.tr('update_previous_failed'), 'level': 'warn'})


def look_env():
    """KZSF_LAUNCHER_LOOK=new|classic: the look for this run, whatever launcher.json says; '' when unset."""
    value = os.environ.get('KZSF_LAUNCHER_LOOK', '').strip().lower()
    return value if value in LOOKS else ''


def page_html(state=None, shim=''):
    """index.html with its style and script inline. With a state: the preview, which answers its
    own calls. With a shim: the page for a web browser (kzsf_browser.py), whose calls go to a local
    server. Both looks are in the page: style.css and style2.css each in a <style> of its own (the
    page switches one off with its media attribute), app2.js (the new look) after app.js."""
    html = (WEB_DIR / 'index.html').read_text(encoding='utf-8')
    style = (WEB_DIR / 'style.css').read_text(encoding='utf-8')
    style2 = (WEB_DIR / 'style2.css').read_text(encoding='utf-8')
    script = '\n'.join((WEB_DIR / name).read_text(encoding='utf-8') for name in ('layout.js', 'app.js', 'app2.js', 'rollback.js'))
    if state is not None:
        script = f'window.KZ_PREVIEW = {json.dumps(state)};\n' + script
    script = kzsf_pads.page_script(WEB_DIR) + script  # the controller pictures (web/pads.js)
    script = shim + script
    return html.replace('/*STYLE2*/', style2).replace('/*STYLE*/', style).replace('/*SCRIPT*/', script)


def dark_title_bar(window):
    """The window's title bar in dark mode (Windows 10 2004 and newer); nothing elsewhere."""
    try:
        import ctypes
        hwnd = window.native.Handle.ToInt32()
        value = ctypes.c_int(1)
        for attribute in (20, 19):  # DWMWA_USE_IMMERSIVE_DARK_MODE, and its number before 20H1
            if ctypes.windll.dwmapi.DwmSetWindowAttribute(hwnd, attribute, ctypes.byref(value), 4) == 0:
                break
    except Exception:  # noqa: BLE001
        pass


# How long the window's page gets to call ready() before the window counts as blank.
WATCHDOG_SECONDS = 25


def run(core):
    """Shows the launcher window. True: it ran; False: this window cannot be used; 'browser': the
    page never drew itself with the GPU already off, so the browser version is next."""
    if not available():
        return False
    import webview
    launcher = core.load_launcher()
    # Without GPU drawing: WebView2 showed only a black window on some PCs (#82).
    if launcher.get('launcher_gpu') is False or os.environ.get('KZSF_WEB_GPU') == '0':
        os.environ.setdefault('WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS', '--disable-gpu')
    api = Api(core)
    scale = 1.0
    try:
        import ctypes
        scale = max(1.0, ctypes.windll.user32.GetDpiForSystem() / 96.0)
    except (AttributeError, OSError):
        pass
    window = webview.create_window('Killzone Shadow Fall OWL', html=page_html(), js_api=api,
                                   width=int(1180 * scale), height=int(780 * scale),
                                   min_size=(int(960 * scale), int(640 * scale)),
                                   background_color=THEMES.get(api._settings.get('launcher_theme'), THEMES['vektan']))
    api._window = window
    window.events.shown += lambda: dark_title_bar(window)
    icon = core.PORT_DIR / 'launcher' / 'kzsf.ico'
    blank, closed, to_browser = threading.Event(), threading.Event(), threading.Event()
    window.events.closed += closed.set
    track_use(api)

    def watchdog():
        # A page that never drew itself: next time without the GPU. With the GPU already off, the
        # window cannot be used on this PC: the browser version opens now (kzsf_browser.py).
        if not api._shown.wait(WATCHDOG_SECONDS) and not closed.is_set():
            if launcher.get('launcher_gpu') is not False:
                blank.set()
                settings = core.load_launcher()
                settings['launcher_gpu'] = False
                settings['launcher_gpu_off_pending'] = True
                core.save_launcher(settings)
            else:
                print('Launcher: the window never drew its page, with GPU drawing already off')
                to_browser.set()
            window.destroy()
    threading.Thread(target=watchdog, daemon=True).start()
    webview.start(gui='edgechromium', debug=bool(os.environ.get('KZSF_WEB_DEBUG')),
                  private_mode=True, icon=str(icon) if icon.is_file() else None)
    if api._online:  # a room this window opened ends with it
        api._online.close()
    if to_browser.is_set():
        return 'browser'
    if not blank.is_set():
        note_quick_close(core, api)
    return not blank.is_set()


# What the player can still do when the window shows a black page that runs (the page cannot see
# that): a window that is closed within seconds of opening, twice in a row, with nothing clicked, is
# taken as one, and the next start offers the browser version.
QUICK_CLOSE_SECONDS = 12


def track_use(api):
    """Marks api._touched when the player does anything with the page beyond opening it: a call
    from the page other than its own start-up calls. Calls the Api makes on itself (get_state asks
    online_info, ready asks cache_size) are inside such a call and do not count."""
    inside = threading.local()

    def wrap(name, method):
        automatic = name in kzsf_browser.AUTOMATIC_CALLS

        def call(*args, **kwargs):
            outer = not getattr(inside, 'depth', 0)
            if outer and not automatic:
                api._touched = True
            inside.depth = getattr(inside, 'depth', 0) + 1
            try:
                return method(*args, **kwargs)
            finally:
                inside.depth -= 1
        call.__name__ = method.__name__
        call.__doc__ = method.__doc__
        return call
    for name in dir(api):
        if not name.startswith('_') and callable(getattr(api, name)):
            setattr(api, name, wrap(name, getattr(api, name)))


def note_quick_close(core, api):
    """After the window closed: counts a close within QUICK_CLOSE_SECONDS of the page opening with
    nothing used (a game started also counts as used); anything else resets the count."""
    quick = (api._ready_at is not None and not api._touched and
             time.monotonic() - api._ready_at < QUICK_CLOSE_SECONDS)
    settings = core.load_launcher()
    count = int(settings.get('launcher_quick_closes') or 0)
    if quick:
        print('Launcher: window closed within seconds, nothing used')
    if (count + 1 if quick else 0) != count:
        settings['launcher_quick_closes'] = count + 1 if quick else 0
        core.save_launcher(settings)


def ask_browser_version(core, settings):
    """After two quick closes in a row: offer the browser version. True: open it (and keep it)."""
    if int(settings.get('launcher_quick_closes') or 0) < 2:
        return False
    import ctypes
    settings['launcher_quick_closes'] = 0
    yes = ctypes.windll.user32.MessageBoxW(None, kzsf_browser.text(core, 'ask'), 'Killzone Shadow Fall OWL',
                                           0x24) == 6  # MB_YESNO | MB_ICONQUESTION, IDYES
    if yes:
        settings['launcher_browser'] = True
    core.save_launcher(settings)
    return yes


def run_browser(core):
    """Shows the launcher page in the player's web browser (kzsf_browser.py). False if that fails."""
    try:
        answer = kzsf_browser.run(core, Api, page_html)
    except Exception:  # noqa: BLE001
        import traceback
        traceback.print_exc()
        return False
    print(f"Launcher in browser: closed after {answer['seconds']:.0f} s"
          f"{'' if answer['interacted'] else ', page not used'}")
    return True


def show(core):
    """The launcher, in its window or, where the window cannot be used, in the web browser. False
    when neither could open (UNAVAILABLE_REASON or the caller's text says why)."""
    global UNAVAILABLE_REASON
    ui = os.environ.get('KZSF_LAUNCHER_UI', '').strip().lower()
    settings = core.load_launcher()
    # KZSF_LAUNCHER_UI=browser (the "OWL launcher in browser" .bat) or "launcher_browser" in
    # user/launcher.json; "tk" was Lesca's classic window, whose players' .bat now lands here.
    if ui in ('browser', 'tk', 'classic') or (ui != 'window' and (settings.get('launcher_browser') or
                                                                 ask_browser_version(core, settings))):
        print('Launcher: the page opens in the web browser')
        return run_browser(core)
    try:
        result = run(core)
    except Exception as error:  # noqa: BLE001
        import traceback
        traceback.print_exc()
        UNAVAILABLE_REASON = f'{type(error).__name__}: {error}'
        result = False
    if result == 'browser':
        return run_browser(core)
    if result is False and UNAVAILABLE_REASON:
        print(f'Launcher window not available: {UNAVAILABLE_REASON}')
        print('Launcher: trying the web browser instead')
        if run_browser(core):
            return True
    return bool(result)



def preview(path):
    """--preview: the page with the current options in a file, for a browser."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import kzsf_launcher as core
    core.LANG = os.environ.get('KZSF_LANG') or core.load_launcher().get('language') or core.windows_language()
    api = Api(core)
    api._health = kzsf_health.check_all(core, api._settings, api._graphics, 'web')
    if api._settings.get('shader_share') == 'yes':
        api._shader_export = kzsf_shaders.compute(core, api._settings)
    state = api.get_state()
    # The Trophies page's answers, read now (the preview has no window to hear events).
    state['trophy_view'] = api._trophy_page.load(core, api._settings)
    state['trophy_icons'] = api._trophy_page.icons(list(range(kzsf_trophy_page.SLOTS)))
    Path(path).write_text(page_html(state), encoding='utf-8')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--preview':
        preview(sys.argv[2])
    else:
        print(__doc__)
