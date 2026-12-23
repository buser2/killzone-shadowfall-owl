KILLZONE SHADOW FALL OWL 1.2.1 - by Buser
=======================================
  OWL is Buser's fork of Lesca's native Windows port (v0.8.1): bullet holes, lighting flicker
  fix, true 4K (DLAA), HDR output, SMAA, NVIDIA Reflex, AI texture packs built from your own
  game files, graphics presets with auto-detect, and speed fixes. See CHANGELOG-OWL.md.

[ENGLISH]

New in 1.1
  - Shader warm-up: the first start with an empty shader cache builds about 3,300 shader
    pipelines from your own game files (about 45 s once, on an RTX card), so they do not
    compile while you play.
  - DLC: add the folders with your own extracted add-ons under "DLC folders" in the launcher.
    Do not open the Co-op (Intercept) tab.
  - Controller: OWL stick aiming (on by default) and the DualSense / DualShock 4 light strip
    (game colours, your own colour, or off).
  - In-game menu (Insert): new Image, Sound, Mouse & keyboard and Controller tabs; keys and
    controller buttons can be changed there.
  - F8: photo mode (free camera, world frozen, HUD hidden). F8 again to go back.
  - Sound output > 7.1 surround: for Windows Sonic, Dolby Atmos for Headphones or DTS.
  - Smoother frame pacing, no frame cap on loading screens, present mode setting.
  - Launcher: "Check my setup", "Make bug report", "Benchmark results", and an offer to restore
    your last working settings after a failed start. Works with RecompLauncher.
  - Intel hybrid CPUs: better use of the performance cores.

What it is
  An unofficial port that runs Killzone Shadow Fall (PS4) on Windows. The game's code runs
  directly on your CPU; graphics are translated to Vulkan in real time.
  It does NOT include any game files: you need your own dumped copy of the game,
  version 01.81. If your base dump is 01.00, also the 01.81 update.

Game versions
  Developed and tested on CUSA00190 (USA, English and French). The launcher also accepts,
  untested (they may work, no guarantees): CUSA00191 (Latin America), CUSA00002 (Europe) and
  CUSA00085 (Japan; Japanese texts may look wrong or be missing). Version 01.81 is required in
  every region: without it the game will most likely not work. All of them share the same saves.

Linux and Steam Deck (Proton, not tested by us)
  No Linux build yet. Add "Killzone Shadow Fall OWL.exe" to Steam as a non-Steam game, force a
  Proton version in its Properties > Compatibility (Proton Experimental or GE-Proton) and start
  it from Steam. A native Linux version will come once the game is fully stable.

Requirements
  - Windows 10 (1903 or later) or 11, 64-bit.
  - A Vulkan 1.3 GPU. 6 GB of VRAM recommended for 1080p-1440p (the game uses about
    4 GB); 8 GB for 1800p and 4K (about 5.5 GB).
  - 16 GB of RAM.

Tested setup
  Ryzen 7 5700 + RTX 2060 Super (8 GB): the game should be playable from start to finish.
  Shader compilation barely stutters, even on a first play, and levels load fast.
  Not tested yet on AMD GPUs or Intel CPUs.

Graphics preset (Graphics, at the top)
  Auto picks Low / Medium / High / Ultra and FSR or DLSS for your graphics card. Change any
  option afterwards and the preset becomes Custom. The in-game menu (Insert) has the same presets.

Resolution above 1080p (Graphics > Render resolution and Upscaling)
  - AMD FSR 3.1 (any GPU), FSR 4 (Radeon RX 9000), NVIDIA DLSS (GeForce RTX) or Intel XeSS
    (most recent GPUs; made for Intel Arc): HUD, menus and videos are drawn sharp at the output
    resolution. XeSS is upscaling only (Intel's XeSS frame generation is for DirectX 12 only).
  - Quality "Full resolution (DLAA)" renders the 3D scene at the full output resolution (true
    4K at 4K); the other qualities render smaller and upscale.

AI texture pack (Graphics > Image > AI texture pack)
  The launcher builds a pack of AI-upscaled textures from your own game files: Quick, Balanced
  or Best (a few hours on a fast GPU; it can stop and resume). Nothing is downloaded.

Frame generation (Graphics > Frame generation, experimental)
  - AMD FSR 3.1 (any GPU) or NVIDIA DLSS (GeForce RTX 40/50; other cards get FSR 3.1): a frame
    is generated between each pair of the game's frames, almost twice the FPS on screen, with
    a little more latency. HUD and text stay sharp. At 1080p it uses FSR / DLSS as
    anti-aliasing. Best above 40 FPS; on a 60 Hz monitor turn VSync off.

How to play
  1. Unzip this folder anywhere (outside "Program Files").
  2. Open "Killzone Shadow Fall OWL.exe".
  3. On the Game tab, Browse... and choose your dump's folder (the one holding eboot.bin).
  4. PLAY.

Performance (new in 0.2.5)
  Advanced > Performance has two options, on by default: "Parallel drawing" and "Game copies
  without waiting for the GPU". Together about +40-50% FPS in heavy scenes in our tests.
  If the game closes or something looks wrong, turn them off (one at a time) and play as before;
  please tell us in an issue whether that fixed it.

Controls
  - OWL DRONE ON KEYBOARD AND MOUSE: hold Delete and move the mouse (your finger on the
    touchpad: swipe to pick the OWL's command).
  - Keyboard and mouse (shooter style, change any key on the launcher's Controls tab):
      WASD move, mouse camera, left click fire, right click aim, Space jump (X),
      C crouch (Circle), R reload/use (Square), Q weapon (Triangle), 1 L1, 3 R1,
      Left Shift sprint (L3), F melee (R3), arrow keys d-pad, Enter Options,
      Tab / Backspace touchpad click left / right. Left Alt frees the cursor.
  - Direct mouse aim (1:1): the mouse turns the camera itself, no emulated stick. Sensitivity
    about 1 is recommended; "Fast turns" (x6) raises the game's turn speed limit while the mouse
    moves. By the game's design walking turns slower than sprinting.
  - Controller: Xbox, DualShock 4, DualSense and other SDL-compatible pads (remappable buttons,
    stick dead zone, vibration, controller speaker volume).
  - Insert (R3 + L2 on a controller): the in-game menu. Most launcher options change there
    while you play (mouse, FOV, controller, display, VSync, sharpening, FSR / DLSS, frame
    generation, texture sharpness, frame rate limit, performance overlay); the few that need a
    restart have an "Apply and restart" button. "Exit game" closes the game.
  - Hold Share / View / Select about a second: quick menu (Resume / Settings / Exit game).
  - FOV: 80% to 150% in the launcher (Game tab) or live in the in-game menu.
  - F12: screenshot.

Where your things are (user\ folder)
  user\ps4\savedata    saved games
  user\ps4\screenshots screenshots
  user\logs            one log per game start (attach it when reporting a bug)
  user\settings.ini    options
  "Clear cache" in the launcher deletes shaders and the prepared image; saves are kept.

If the launcher window stays black
  Double-click "OWL launcher in browser.bat" (next to the launcher): the same launcher opens
  in your web browser. Closing its tab closes the launcher. OWL also does this by itself when the
  window cannot open. Advanced > Launcher has a switch to always open it in the browser.
  If the game screen stays black (Intel Arc, ReShade, RivaTuner): Graphics > "Turn off overlays".

Known issues
  - Frame generation adds a little latency; DLSS Frame Generation is not tested yet on
    RTX 40/50 (reports welcome).
  - Classic method above 1080p: lighting flicker and a shadow band following the camera may
    appear, and the few video cutscenes look zoomed in (not with FSR / DLSS).
  - First play: some effects can show up a few frames late while their shader compiles.
  - Above 60 FPS (Graphics, experimental): turn VSync off on a 60 Hz monitor, otherwise it
    stays at 60.
  - Mouse: walking without sprinting turns at the game's own (slower) speed.
  - The in-game menu is in English for now.
  - The shader cache can take several GB.
  - Multiplayer: offline only (Botzone).

Coming next
  Ultrawide (21:9) support; upscaling quality modes (Quality / Balanced / Performance).
  Later: FSR 4; in-game menu in Spanish; debug menu, cheats and patches; native Linux version.

Support
  The port is and will stay free. If you want to support it (optional): the "Support with
  PayPal" button in the launcher or https://paypal.me/buser2

Reporting bugs
  https://github.com/buser2/killzone-shadowfall-owl/issues
  Say what happened and in which chapter or place, and attach the zip that "Make bug report"
  in the launcher creates right after the problem (logs, options and your PC's parts, without
  your Windows user name or PC name).

Credits
  OWL fork and launcher: Buser. Original Killzone Shadow Fall port: Lesca.
  Based on gow3_pc / SpartanPort (Felipe Prado) and the bloodborne_pc lineage (deadinside28,
  Supermedo), with fixes from uncharted_pc (Supermedo) and iss_pc (HayatoG), and the shadPS4
  graphics core (GPL-2.0 license). AMD FSR 3.1, NVIDIA DLSS and Intel XeSS (licenses in
  licenses\; Intel's libxess.dll is shipped unmodified under Intel's license).
  Killzone is a trademark of Sony Interactive Entertainment; this project is not affiliated
  with or endorsed by Sony or Guerrilla Games.


[ESPAÑOL]

Novedades de la 1.1
  - Precalentado de shaders: el primer inicio con la caché de shaders vacía arma unos 3.300
    pipelines de shaders a partir de tus propios archivos del juego (unos 45 s por única vez, con
    una placa RTX), así no se compilan mientras jugás.
  - DLC: agregá en "Carpetas de DLC", en el launcher, las carpetas con tus propios DLC extraídos.
    No abras la pestaña Co-op (Intercept).
  - Mando: puntería OWL con el stick (activada por defecto) y la barra de luz del DualSense /
    DualShock 4 (colores del juego, color propio o apagada).
  - Menú del juego (Insert): pestañas nuevas de imagen, sonido, mouse y teclado, y mando; las
    teclas y los botones del mando se cambian ahí.
  - F8: modo foto (cámara libre, mundo congelado, HUD oculto). F8 otra vez para volver.
  - Salida de sonido > Surround 7.1: para Windows Sonic, Dolby Atmos para auriculares o DTS.
  - Cuadros a ritmo más parejo, sin límite de FPS en las pantallas de carga y opción de modo de
    presentación.
  - Launcher: "Revisar mi equipo", "Crear reporte de error", "Resultados de benchmark" y la opción
    de volver a los últimos ajustes que funcionaron si el juego falla al arrancar. Compatible con
    RecompLauncher.
  - Procesadores Intel híbridos: mejor uso de los núcleos de rendimiento.

Qué es
  Un port no oficial que ejecuta Killzone Shadow Fall (PS4) en Windows. El código del juego
  corre directamente en tu CPU; la parte gráfica se traduce a Vulkan en tiempo real.
  NO incluye ningún archivo del juego: necesitás tu propia copia dumpeada del juego,
  versión 01.81. Si tu dump base es 01.00, también la actualización 01.81.

Versiones del juego
  Desarrollado y probado en CUSA00190 (EE. UU., inglés y francés). El launcher también acepta,
  sin probar (pueden funcionar, sin garantías): CUSA00191 (Latinoamérica), CUSA00002 (Europa) y
  CUSA00085 (Japón; los textos en japonés pueden verse mal o faltar). Es obligatorio que sea la
  versión 01.81 en cualquier región: sin ella, lo más probable es que no funcione. Todas
  comparten las mismas partidas.

Linux y Steam Deck (Proton, no probado por nosotros)
  Todavía no hay versión para Linux. Agregá "Killzone Shadow Fall OWL.exe" a Steam como juego que no
  es de Steam, forzá una versión de Proton en Propiedades > Compatibilidad (Proton Experimental
  o GE-Proton) y abrilo desde Steam. Cuando el juego esté 100% estable va a salir una versión
  nativa para Linux.

Requisitos
  - Windows 10 (1903 o superior) u 11, 64 bits.
  - GPU con Vulkan 1.3. Se recomiendan 6 GB de VRAM para 1080p-1440p (el juego usa unos
    4 GB); 8 GB para 1800p y 4K (unos 5,5 GB).
  - 16 GB de RAM.

Equipo probado
  Ryzen 7 5700 + RTX 2060 Super (8 GB): el juego debería poder jugarse completo, de principio
  a fin. La compilación de shaders casi no da tirones, aun en la primera partida, y los niveles
  cargan rápido. Todavía no fue probado en gráficas AMD ni en procesadores Intel.

Ajuste de gráficos (Gráficos, arriba de todo)
  Auto elige Bajo / Medio / Alto / Ultra y FSR o DLSS según tu placa de video. Si cambiás una
  opción después, pasa a Personalizado. El menú del juego (Insert) tiene los mismos ajustes.

Resolución mayor a 1080p (Gráficos > Resolución de render y Escalado)
  - AMD FSR 3.1 (cualquier GPU), FSR 4 (Radeon RX 9000), NVIDIA DLSS (GeForce RTX) o Intel XeSS
    (la mayoría de las GPU recientes; hecho para Intel Arc): el HUD, los menús y los videos se
    dibujan nítidos a la resolución de salida. XeSS es solo escalado (la generación de frames de
    XeSS de Intel es solo para DirectX 12).
  - La calidad "Resolución completa (DLAA)" renderiza la escena 3D a la resolución de salida
    completa (4K real en 4K); las demás renderizan más chico y reescalan.

Pack de texturas IA (Gráficos > Imagen > Pack de texturas IA)
  El launcher arma un pack de texturas reescaladas con IA a partir de tus propios archivos del
  juego: Rápido, Equilibrado o Mejor (unas horas en una GPU rápida; se puede pausar y seguir).
  No se descarga nada.

Generación de frames (Gráficos > Generación de frames, experimental)
  - AMD FSR 3.1 (cualquier GPU) o NVIDIA DLSS (GeForce RTX 40/50; en otras placas usa FSR 3.1):
    se genera un cuadro entre cada par de cuadros del juego, casi el doble de FPS en pantalla,
    con un poco más de latencia. El HUD y los textos quedan nítidos. A 1080p usa FSR / DLSS
    como antialiasing. Va mejor arriba de 40 FPS; con un monitor de 60 Hz desactivá VSync.

Cómo jugar
  1. Descomprimí esta carpeta donde quieras (fuera de "Archivos de programa").
  2. Abrí "Killzone Shadow Fall OWL.exe".
  3. En la pestaña Juego, Examinar... y elegí la carpeta de tu dump (la que tiene eboot.bin).
  4. JUGAR.

Rendimiento (nuevo en 0.2.5)
  Avanzado > Rendimiento tiene dos opciones, activadas por defecto: "Dibujo en paralelo" y
  "Copias del juego sin esperar a la GPU". Juntas, cerca de +40-50% de FPS en escenas pesadas en
  nuestras pruebas. Si el juego se cierra o algo se ve mal, desactivalas (de a una) y jugás como
  antes; contanos en un issue si eso lo solucionó.

Controles
  - DRON OWL CON TECLADO Y MOUSE: mantené Suprimir y mové el mouse (tu dedo sobre el
    touchpad: deslizá para elegir la orden del OWL).
  - Teclado y mouse (estilo shooter, cualquier tecla se cambia en la pestaña Controles):
      WASD moverse, mouse cámara, click izquierdo disparar, click derecho apuntar,
      Espacio saltar (X), C agacharse (Círculo), R recargar/usar (Cuadrado), Q arma
      (Triángulo), 1 L1, 3 R1, Shift izquierdo correr (L3), F cuerpo a cuerpo (R3),
      flechas cruceta, Enter Options, Tab / Retroceso click del touchpad izquierdo / derecho.
      Alt izquierdo libera el cursor.
  - Mouse directo (1:1): el mouse gira la cámara directamente, sin stick emulado. Se recomienda
    sensibilidad cerca de 1; "Giros rápidos" (x6) sube el límite de giro del juego mientras
    movés el mouse. Por diseño del juego, caminando gira más lento que corriendo.
  - Mando: Xbox, DualShock 4, DualSense y otros compatibles con SDL (botones remapeables, zona
    muerta de sticks, vibración, volumen del altavoz del mando).
  - Insert (R3 + L2 en el mando): el menú dentro del juego. Casi todas las opciones del launcher
    se cambian ahí mientras jugás (mouse, FOV, mando, pantalla, VSync, nitidez, FSR / DLSS,
    generación de frames, nitidez de texturas, límite de FPS, overlay de rendimiento); las pocas
    que necesitan reinicio tienen un botón "Apply and restart". "Exit game" cierra el juego.
  - Mantener Share / View / Select un segundo: menú rápido (Continuar / Ajustes / Salir).
  - FOV: de 80% a 150% en el launcher (pestaña Juego) o en vivo en el menú del juego.
  - F12: captura de pantalla.

Dónde quedan tus cosas (carpeta user\)
  user\ps4\savedata    partidas guardadas
  user\ps4\screenshots capturas
  user\logs            un registro por cada vez que jugás (adjuntalos si reportás un error)
  user\settings.ini    opciones
  "Borrar caché" en el launcher elimina shaders e imagen preparada; tus partidas no se tocan.

Si la ventana del launcher se queda negra
  Haz doble clic en "OWL launcher in browser.bat" (junto al launcher): el mismo launcher se abre
  en tu navegador. Al cerrar su pestaña, el launcher se cierra. OWL también lo hace solo cuando la
  ventana no puede abrirse. En Avanzado > Launcher hay un interruptor para abrirlo siempre en el navegador.
  Si lo que se queda negra es la pantalla del juego (Intel Arc, ReShade, RivaTuner): Gráficos >
  "Desactivar overlays".

Problemas conocidos
  - La generación de frames suma un poco de latencia; la de DLSS todavía no fue probada en
    RTX 40/50 (se agradecen reportes).
  - Método clásico por encima de 1080p: pueden aparecer parpadeos de iluminación y una franja
    de sombra que sigue a la cámara, y las pocas cinemáticas que son video se ven con zoom
    (no pasa con FSR / DLSS).
  - Primera partida: algunos efectos pueden aparecer unos cuadros tarde mientras se compila su shader.
  - Más de 60 FPS (Gráficos, experimental): con un monitor de 60 Hz desactivá VSync, si no se
    queda en 60.
  - Mouse: caminando sin correr, la cámara gira a la velocidad (más lenta) del propio juego.
  - Por ahora el menú dentro del juego está en inglés.
  - La caché de shaders puede ocupar varios GB.
  - Multijugador: solo sin conexión (Botzone).

Próximamente
  Soporte ultrawide (21:9); calidades de reescalado (Calidad / Equilibrado / Rendimiento).
  Más adelante: FSR 4; menú del juego en español; menú debug, trucos y parches; versión nativa
  para Linux.

Apoyar el proyecto
  El port es y seguirá siendo gratuito. Si querés apoyarlo (opcional): el botón "Apoyar con
  PayPal" del launcher o https://paypal.me/buser2

Reportar errores
  https://github.com/buser2/killzone-shadowfall-owl/issues
  Contá qué pasó y en qué capítulo o lugar, y adjuntá el zip que crea "Crear reporte de
  error" en el launcher justo después del problema (registros, opciones y componentes de tu PC,
  sin tu nombre de usuario de Windows ni el de la PC).

Créditos
  Fork OWL y launcher: Buser. Port original de Killzone Shadow Fall: Lesca.
  Basado en gow3_pc / SpartanPort (Felipe Prado) y la línea bloodborne_pc (deadinside28,
  Supermedo), con arreglos de uncharted_pc (Supermedo) e iss_pc (HayatoG), y el núcleo gráfico
  de shadPS4 (licencia GPL-2.0). AMD FSR 3.1, NVIDIA DLSS e Intel XeSS (licencias en
  licenses\; el libxess.dll de Intel va sin modificar, bajo la licencia de Intel).
  Killzone es una marca de Sony Interactive Entertainment; este proyecto no está afiliado ni
  respaldado por Sony ni por Guerrilla Games.
