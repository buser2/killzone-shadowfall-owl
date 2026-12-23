> [!IMPORTANT]
> **No se incluyen archivos del juego.** Necesitas tu propio volcado de Killzone Shadow Fall, versión **01.81**.

## OWL 1.3

OWL es el fork de Jan del port de Killzone Shadow Fall para PC de Lesca, que es la base de todo esto (GPL-2.0,
créditos conservados). La generación de fotogramas ahora sí añade fotogramas, la lista de shaders que incluye OWL es más del doble de
grande, el launcher sabe más de tu PC (memoria de video, complementos, idiomas, memoria de Windows) y hay arreglos
para cierres por falta de memoria, pantallas negras y una ventana del launcher que se queda en negro.

**Una nota sincera primero:** todo esto se probó en un solo PC (GeForce RTX 4090, 32 GB de RAM, Windows 11). Los PC
más pequeños solo se *simularon* (una tarjeta grande hecha para comportarse como una pequeña). Cuéntanos cómo te va
en el tuyo.

### Generación de fotogramas
- **La generación de fotogramas vuelve a añadir sus fotogramas** (DLSS y FSR 3.1; informes en RTX 4080 SUPER y
  RTX 5080). Se omitía siempre que la salida HDR estaba activa, sin avisar. Ahora gana la generación de
  fotogramas: **la salida HDR se apaga mientras está activa** (el launcher y el menú del juego lo dicen) y vuelve
  cuando la desactivas. En mi RTX 4090 se muestran unos 2 fotogramas por cada fotograma del juego. HDR junto con
  generación de fotogramas todavía no es posible.
- **El límite de fotogramas cuenta los que ves.** Un límite de 120 con 2x hace que el juego corra a 60 y muestre 120.
- **Fotogramas generados: 2x, 3x o 4x** (launcher y menú del juego), para DLSS. Solo las GeForce RTX 50 ofrecen más
  de 2x. **3x y 4x no se han probado**: no había ninguna RTX 50 disponible.

### Shaders
- **OWL incluye una lista de shaders mucho más completa**: 9.433 variantes de shader y 12.156 pipelines (antes 3.662
  y 3.467), hecha con las listas que enviaron 12 de vosotros en GitHub, más mis propias pruebas. ¡Gracias! La meta es
  menos esperas de compilación la primera vez que un nivel muestra algo nuevo.
- **Primer inicio tras actualizar:** OWL añade a tu caché de shaders lo que falta, una sola vez (de medio minuto a un
  minuto, con barra de progreso). Nada de lo que hay en tu caché se cambia ni se borra, y los siguientes inicios no
  lo repiten.
- **En cada inicio** pasan unos 20 segundos más con **Precompilar shaders al iniciar** activado (Avanzado),
  porque OWL prepara tus shaders antes de abrir el juego. Puedes desactivarlo ahí si prefieres no esperar; el precio son unas pequeñas esperas breves (decenas de milisegundos) cuando un nivel muestra algo nuevo.
- **En un PC con poca memoria libre** la preparación de shaders es más ligera o se omite (el launcher te lo dice),
  para que el juego pueda arrancar. Los shaders se compilan entonces cuando hacen falta.

### Memoria
- **Cierres por "memoria insuficiente" (issue #5, "error 3")**: el juego ya no pide toda su memoria a Windows de
  golpe cuando hay poca libre, la toma según la necesita. Si Windows sigue diciendo que no, el juego espera 2
  segundos y lo intenta otra vez, y luego se cierra de forma limpia con un mensaje en palabras sencillas y los pasos
  para arreglarlo (activar el archivo de paginación administrado automáticamente, cerrar otros programas). La
  preparación de shaders también guarda menos en memoria. En mi PC de pruebas el pico durante la carga de un nivel
  bajó de 17,7 a 15,0 GB con un límite de 17 GB. **Los PC con 8 GB de RAM no están soportados**; sugerimos 16 GB con
  el archivo de paginación en automático. No probado en un PC real de 16 GB.
- **Revisar mi equipo** muestra tu procesador, la RAM y la memoria virtual libre de Windows, y avisa antes de pulsar
  Jugar si parece poca. El registro del juego ahora empieza con una línea `Memory:` con las cifras.

### Memoria de video y resolución
- **Presupuesto de memoria de video y opciones en gris.** El launcher lee la memoria de video de tu tarjeta y
  pone en gris las opciones que probablemente no aguante, con el motivo al lado. Puedes elegir un presupuesto menor
  (página Gráficos) si otros programas usan parte de tu tarjeta. El juego también se mantiene dentro del presupuesto.
  Probado solo en simulación: una tarjeta grande limitada a unos 3,5 GB jugó la primera parte del capítulo 2 a 60
  FPS (con menos de 3 GB falla). **No se ha probado ninguna tarjeta real de 4 GB**, ni The Divide (issue #9).
- **Menos cierres por "falta de memoria gráfica" en tarjetas de 8 GB al cargar un nivel** (issue #18). Probado en
  una RTX 4090 simulando 8 GB. **No probado en una tarjeta real de 8 GB ni en una AMD.**
- **720p** en la lista de Resolución de render: una opción de velocidad para tarjetas más débiles (las escenas
  llenan la imagen). **No** ahorra memoria de video, y la generación de fotogramas se apaga con ella.

### Launcher
- **Revisar mi equipo** también muestra una **revisión de complementos (DLC)** (lo que encontró, y avisos de carpetas
  vacías, complementos de otro juego o región, paquetes incompletos o duplicados), los **idiomas de tu copia** con un
  aviso cuando el idioma guardado no se puede usar, y para una copia de otra región comprueba qué funciones de OWL
  encuentra (probado solo con la copia de EE. UU.).
- **Una alternativa para cuando la ventana del launcher se queda en negro.** OWL puede mostrar el mismo launcher en tu
  navegador. Se abre solo cuando la ventana no se puede usar, o haz doble clic en **OWL launcher in browser.bat** en
  tu carpeta de OWL, o activa **Avanzado > Launcher > Abrir este launcher en mi navegador**. Cierra la pestaña para
  cerrar el launcher. **No probado en un PC donde la ventana se queda en negro de verdad.**
- **Desactivar overlays** (Gráficos > Compatibilidad, desactivado por defecto): inicia el juego, y solo el juego, sin
  las capas que dejan ReShade, RivaTuner o las herramientas de grabación, que pueden causar pantalla negra.
  **También desactiva un ReShade que hayas instalado a propósito.** Todavía no confirmado en un PC real.

### Más cosas en 1.3
- **El inicio de un nivel se atasca mucho menos.** El primer fotograma creaba sus búferes de subida sobre la marcha. Mismos
  vuelos en mi PC, 3 pruebas cada uno: el peor fotograma al inicio del capítulo 2 pasó de **766-825 ms a 295-328 ms** y
  el del capítulo 5 de **527-586 a 264-376 ms**. El resto del vuelo no cambió. No medido en tarjetas de 8 GB, PC de
  16 GB, AMD ni Intel.
- **Los iconos de botones siguen a tu mando:** DualSense, DualShock 4, Xbox, Nintendo, mandos Steam (juego Xbox) y
  teclado. **Auto** elige según el mando. La página Mando muestra una imagen de tu mando (arte propio). Probado con
  mandos simulados; no con todos los modelos reales.
- **Elige dónde viven la caché de shaders y las partidas** (Avanzado > Almacenamiento): OWL copia tus datos, comprueba
  la copia y solo entonces cambia.
- **Generación de fotogramas, dos arreglos más:** ya no alterna reposo/activo cada 60 fotogramas en los menús con límite
  Ilimitado, y si no genera fotogramas ya no reduce a la mitad el límite.
- **Modo poca memoria de video** también se activa solo en tarjetas reales de 2-3 GB (solo simulado).
- **Código de video al día:** se tomaron 38 arreglos de shadPS4. Las 9.274 variantes anteriores se reconstruyen igual,
  todos los shaders pasan el validador para perfiles NVIDIA, AMD e Intel (9.120 cada uno, ninguno falló) y 8 pruebas
  guionizadas del juego mantuvieron 60 FPS. (En el juego solo se probó NVIDIA.)
- **Seguridad del launcher:** archivos de ajustes y partidas más robustos, privacidad de archivos compartidos,
  carpetas DLC con rutas largas.
- **Crear archivo de ayuda** (Comprobar mi equipo): un zip para un problema en GitHub, hecho solo en tu PC, con vista
  previa, tu nombre de usuario de Windows sustituido, sin partidas ni archivos del juego.

- **Un nuevo aspecto del launcher** (el anterior sigue a un clic: *Vista clásica*).
- **Menos parpadeo con la generación de fotogramas (#95):** el escalador recibe de nuevo el jitter de la cámara. Medido
  con DLSS en una RTX 4090: con generación de fotogramas la irregularidad de un giro pasó de 0,027 a 0,002. Solo NVIDIA.
- **Intel XeSS** (solo escalado). La `libxess.dll` de Intel viene en el zip, sin modificar, con su licencia en `licenses\`. Auto nunca lo elige; no probado en Intel Arc.
- **Ajustes de OWL dentro de las Opciones del juego:** pestaña *OWL* en Ajustes del menú principal y en las Opciones del menú de pausa. Activada por defecto.
- **Volver a OWL 1.2.0** (Avanzado > Versión anterior): instala 1.2.0 en una carpeta nueva y copia tus partidas; no descarga nada hasta pulsar *Descargar e instalar* (114,1 MB).
- **DualSense (todo desactivado por defecto):** gatillos adaptativos según el arma y luces de jugador con munición o
  salud. Probado por USB; no por Bluetooth.
- **Experimental, desactivado:** cámara en tercera persona.

### Arreglos
- **El presupuesto de memoria de video ya no se pierde al salir desde el menú del juego** (Salir del juego, Aplicar y
  reiniciar, o cerrar el menú Insert tras un cambio): antes volvía a Auto en el siguiente inicio.
- **Una línea de registro para el "error 3" al iniciar** (issue #19 y un informe de RecompLauncher): el registro del
  juego ahora nombra el archivo que el juego pide cuando se detiene. Esto **no arregla** ese cierre (no pudimos
  reproducirlo); ayuda a encontrar la causa. Si te pasa, envía tu `game.log`.

### Problemas conocidos
- No arreglados en esta versión: algunos problemas visuales (issues #95, #116, #117 y #126) y el issue #19.
- Los agujeros de bala no se quedan en las paredes. Las copias EU (CUSA00002) todavía pueden cerrarse al empezar la
  campaña.
- No probado: tarjetas AMD e Intel, Windows 10, tarjetas reales de 4, 6 u 8 GB, generación de fotogramas en RTX 50.

### Cómo se probó esta versión y qué arreglamos
Todas las cifras son de un solo PC (GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB de RAM, Windows 11). Donde se *simuló* un
PC más pequeño, lo decimos.
- **Generación de fotogramas:** causa encontrada (el HDR la omitía sin avisar). Comprobada con DLSS 2x: unos 1,98
  fotogramas mostrados por fotograma de juego, y el registro indica cuándo se apaga el HDR.
- **Shaders:** la lista sale de **12 listas de jugadores más un barrido completo de los 10 capítulos**: **9.433
  variantes y 12.156 pipelines** (1.2.0: 3.662 y 3.467). En un vuelo de 115 segundos con la caché vacía, las esperas
  de compilación pasaron de **220 a 1** en el capítulo 2 y de **242 a 1** en el capítulo 5. Prueba de construcción
  contra los archivos del juego: 9.276 idénticos (3 más con otra suposición de descriptor), 0 distintos, 0 fallidos. Es decir, **menos pausas de
  compilación**, no un juego más fluido: los tirones por carga de niveles son otra cosa que seguimos investigando.
  Coste: una caché nueva se llena una vez (cerca de 1 minuto) y cada inicio tarda unos 20 segundos más con
  **Precompilar shaders al iniciar** activado (se puede desactivar; cuesta unas 10 esperas muy pequeñas, de 36 ms,
  en un vuelo del capítulo 5).
- **Problema #5, "error 1450" / falta de memoria:** reproducido con una herramienta que emula un límite de memoria
  de Windows. La causa era la preparación de shaders, que retenía hasta 28 GB. Arreglado con una comprobación de
  memoria antes de esa preparación, memoria que se pide según hace falta y búferes de subida más pequeños: pico de
  **17,7 a 15,0 GB con un límite de 17 GB** (simulado). Si Windows aún dice que no, verás un mensaje claro con pasos.
- **720p ha vuelto**, se encontró y arregló un fallo en las cinemáticas, revisado en ventana y en pantalla completa.
- **Memoria de video:** detección de la tarjeta, opciones en gris con el motivo en una línea y un presupuesto que el
  juego respeta. Tarjeta de ~3,5 GB libres **simulada**: los fotogramas más lentos pasaron de 73 a 18 ms. Capítulos 8
  a 10 medidos a 59,7 FPS.
- **Launcher:** la revisión de complementos (DLC), y Comprobar mi equipo muestra CPU, RAM y memoria libre.
- **Problema #19:** revisado en 4 estructuras de carpetas, no se reprodujo; se añadió una línea de registro para
  encontrarlo.
- **Problema #95:** causa raíz encontrada, aparcado (la mejora sería del 0 al 10 %).
- **Revisión final del zip**, desde una extracción nueva con el launcher real: capítulo 2 a 1080p mantuvo 60 FPS con
  errors.log limpio, el segundo inicio reconoció la caché ya preparada y 720p corrió a 60 FPS.

**No probado:** tarjetas reales de 4, 6 y 8 GB, tarjetas AMD e Intel, RTX 50 (3x y 4x), Windows 10, 8 GB de RAM,
The Divide (problema #9), un PC donde la ventana del launcher de verdad se queda en negro, HDR real con generación de
fotogramas, copias del juego de otras regiones. **Sin arreglar:** #95, #116, #117, #126 y #19.

### Ayuda a que sea más fluido: comparte tu lista de shaders
Juega unos capítulos antes, con algo de combate y cinemáticas, y en la página Inicio del launcher busca **Ayuda a que
OWL vaya más fluido** y pulsa **Enviar en GitHub**: abre un formulario listo donde arrastras el archivo. **Ver qué se
envía** abre antes el archivo exacto en el Bloc de notas: solo identificadores de shaders, sin datos personales ni
archivos del juego. **Las listas de AMD e Intel son especialmente bienvenidas.**
¿Ves un tirón? Adjunta tu `game.log` y dinos el capítulo. Los contadores de espera de shaders del registro distinguen
una pausa de compilación de una carga de nivel.

Gracias a quienes enviaron una lista de shaders: @mocha452, @riverrage, @MonoPhantom, @YacobMantle, @Mobeeuz, @IsamuDysonFCP, @J0hnMatrix, @TheMancini, @challengeriver y @akrasnobaev. Y a quienes con sus registros llevaron a arreglos: @gitsjd (#5), @Kindrede-Lab (#14), @challengeriver (#18), @markusdev (#19; la nueva línea del registro debería ayudar a encontrar la causa) y @akrasnobaev (#20). Gracias también a Lesca por el port sobre el que se apoya esto.

### Actualizar
Usa el botón de actualización del launcher, o descarga el zip de abajo y extráelo sobre tu carpeta de OWL.
Tus ajustes, partidas guardadas y paquetes de texturas (la carpeta `user`) se conservan.

### Análisis de virus
Análisis de VirusTotal del zip: https://www.virustotal.com/gui/file/00bc755573564062738e87c22cd9a2a30216e41c99a6c1cba0fa140e293e2f8e
