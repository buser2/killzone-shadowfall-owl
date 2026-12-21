> [!IMPORTANT]
> **No se incluyen archivos del juego.** Necesitas tu propio volcado de Killzone Shadow Fall, versión **01.81**.

## OWL 1.3

La generación de fotogramas ahora sí genera fotogramas, la lista de shaders incluida es más del doble de grande
(menos tirones), el launcher revisa más cosas de tu equipo, y hay arreglos para pantallas negras, cierres por
falta de memoria y una ventana del launcher que se queda en negro. (OWL 1.2.1 nunca se publicó por separado:
sus cambios están en esta versión.)

### Generación de fotogramas
- **La generación de fotogramas vuelve a añadir sus fotogramas** (DLSS y FSR 3.1; informes en RTX 4080 SUPER y
  RTX 5080). Se omitía siempre que la salida HDR estaba activa, sin avisar. Ahora gana la generación de
  fotogramas: **la salida HDR se apaga mientras está activa** (el launcher y el menú del juego lo dicen) y vuelve
  cuando la desactivas. Medido en una RTX 4090: exactamente 2 fotogramas mostrados por fotograma del juego, con
  DLSS y con FSR 3.1. HDR junto con generación de fotogramas todavía no es posible.
- **El límite de fotogramas cuenta los que ves.** Un límite de 120 con generación 2x hace que el juego corra a 60
  y muestre 120.
- **Fotogramas generados: 2x, 3x o 4x** (launcher y menú del juego), para DLSS. Solo las GeForce RTX 50 ofrecen más
  de 2x; en otras tarjetas se queda en 2x. **3x y 4x no se han probado**: no había ninguna RTX 50 disponible.

### Shaders
- **Una lista de shaders incluida mucho más completa**: 8.464 variantes de shader y 10.501 pipelines (antes 3.662 y
  3.467), hecha con las listas que muchos enviasteis en GitHub y mis propias pruebas. ¡Gracias! Significa menos
  tirones la primera vez que un nivel muestra algo nuevo. Se usa con una caché de shaders nueva o borrada (el primer
  inicio los construye una vez, cerca de 1 minuto en mi RTX 4090). **Si ya tienes una caché de shaders, OWL añade lo
  que falta una sola vez, en el primer inicio tras actualizar** (unos 30 segundos, con barra de progreso); nada de lo
  que hay en tu caché se cambia ni se borra, y el siguiente inicio no hace nada extra.
- Un shader que viene de la lista de un jugador ahora se reconstruye en vez de descartarse como "distinto".

### Launcher: Revisar mi equipo
- **Revisión de complementos (DLC)**: muestra los que encuentra y avisa de una carpeta vacía o ausente,
  complementos de otro juego o región, paquetes incompletos o el mismo paquete dos veces.
- **Idiomas de tu copia**, cada uno completo o incompleto, y un aviso cuando el idioma guardado en el launcher no se
  puede usar (OWL elige otro).
- **Memoria virtual de Windows**: compara la memoria libre (RAM más archivo de paginación) con la que necesita el
  juego. Es solo un aviso: Jugar siempre funciona.
- Para una copia de otra región distinta de CUSA00190, comprueba qué funciones de OWL encuentra y nombra las que no.
  Probado solo con la copia de EE. UU.

### Launcher
- **Una alternativa para cuando la ventana del launcher se queda en negro.** OWL puede mostrar la misma página del
  launcher en tu navegador. Se abre sola cuando la ventana no se puede usar, o haz doble clic en **OWL launcher in
  browser.bat** en tu carpeta de OWL, o activa **Avanzado > Launcher > Abrir este launcher en mi navegador**. Cierra
  la pestaña para cerrar el launcher. **No se ha probado en un PC donde la ventana se queda en negro de verdad.**
- **Desactivar overlays** (Gráficos > Compatibilidad, desactivado por defecto): inicia el juego, y solo el juego, sin
  las capas que dejan ReShade, RivaTuner o las herramientas de grabación, que pueden causar pantalla negra. **También
  desactiva un ReShade que hayas instalado a propósito.** Todavía no está confirmado que arregle una pantalla negra en
  un PC real.

### Arreglos
- **Cierre por "falta de memoria" justo después de preparar los shaders** (issue #5, el "error 3"): cuando Windows
  rechaza la memoria del juego, ahora espera 2 segundos y lo intenta otra vez, y si sigue fallando se cierra de forma
  limpia y el launcher explica con palabras sencillas qué hacer (activar el archivo de paginación administrado
  automáticamente, cerrar otros programas). El registro del juego ahora empieza con una línea `Memory:` con las
  cifras. Esto no puede crear memoria que el PC no tiene.
- **Menos cierres por "falta de memoria gráfica" en tarjetas de 8 GB al cargar un nivel** (issue #18). Probado en una
  RTX 4090 simulando 8 GB (el capítulo 2 ahora carga donde antes se cerraba). **No se ha probado en una tarjeta real
  de 8 GB ni en una AMD.** Las tarjetas de 4 GB o menos todavía pueden quedarse sin memoria.
- **Una línea de registro más clara cuando el juego recibe una ruta de módulo que no puede leer** (el "error 3" al
  iniciar visto con RecompLauncher). Ayuda a encontrar la causa; todavía no es el arreglo. Si la ves, envía tu
  registro del juego.

### Problemas conocidos
- Los agujeros de bala no se quedan en las paredes: se ven los restos del impacto, pero no las marcas duraderas.
- Las copias EU (CUSA00002) todavía pueden cerrarse al empezar la campaña. Si te pasa, envía el registro del juego
  (botón **Registros** del launcher).
- La salida HDR y la generación de fotogramas todavía no pueden estar activas a la vez.

### Actualizar
Usa el botón de actualización del launcher, o descarga el zip de abajo y extráelo sobre tu carpeta de OWL.
Tus ajustes, partidas guardadas y paquetes de texturas (la carpeta `user`) se conservan.

### Análisis de virus
Análisis de VirusTotal del zip: https://www.virustotal.com/gui/file/b237eefbde8ebcc0e492516670360d1c1fcbc727b3e0771b77f1e9283d4aea89
