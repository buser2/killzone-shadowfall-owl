> [!IMPORTANT]
> **No se incluyen archivos del juego.** Necesitas tu propio volcado de Killzone Shadow Fall, versión **01.81**.

## OWL 1.2.1

Una actualización pequeña con arreglos para pantallas negras y cierres por falta de memoria gráfica, y una
forma alternativa de abrir el launcher. Si OWL 1.2.0 te funciona bien, nada de esto es urgente.

### Launcher
- **Una alternativa para cuando la ventana del launcher se queda en negro.** En algunos PC la ventana del
  launcher se abre pero no muestra nada. Ahora OWL puede mostrar la misma página del launcher en tu
  navegador. Se ve y funciona igual, también para elegir carpetas y archivos. Se abre sola cuando la ventana
  no se puede usar, y también puedes abrirla tú de dos maneras:
  - Haz doble clic en **OWL launcher in browser.bat** dentro de tu carpeta de OWL, o
  - activa **Avanzado > Launcher > Abrir este launcher en mi navegador**.

  Cierra la pestaña del navegador para cerrar el launcher. La página solo se puede abrir desde tu propio PC.
  Todavía no se ha probado en un PC donde la ventana se queda en negro de verdad: si es tu caso, cuéntanos
  si te ayuda.
- **Desactivar overlays** (Gráficos > Compatibilidad, desactivado por defecto). Programas como
  ReShade, RivaTuner y las herramientas de grabación pueden dejar una capa que hace que el juego arranque con
  pantalla negra. Este interruptor inicia el juego, y solo el juego, sin esas capas. **Ojo:** también
  desactiva un ReShade que hayas instalado a propósito. **Revisar mi equipo** ahora lo menciona cuando
  encuentra esas capas.

### Arreglos
- **Menos cierres por "falta de memoria gráfica" en tarjetas de 8 GB al cargar un nivel.** Antes el juego
  acumulaba búfers de copia en la memoria gráfica durante la carga; ahora reutiliza el más antiguo cuando
  la memoria escasea. Probado en una RTX 4090 simulando 8 GB (el capítulo 2 ahora carga donde antes se
  cerraba). **Todavía no se ha probado en una tarjeta real de 8 GB ni en una AMD**, así que cuéntanos cómo
  te va. Las tarjetas de 4 GB o menos todavía pueden quedarse sin memoria.
- **Un error más claro cuando el juego recibe una ruta de módulo que no puede leer.** En lugar de cerrarse
  con un simple "error 3", el registro ahora dice qué llamada fue y de dónde venía. Ayuda a encontrar la
  causa; todavía no es el arreglo. Si lo ves, envía tu registro del juego (botón **Registros** del launcher).

### Problemas conocidos
- **La generación de fotogramas (DLSS y FSR 3.1) todavía no añade fotogramas**: limita el juego a un poco
  menos de la mitad de tu tasa de refresco (58 FPS a 120 Hz), así que va más lento que con ella apagada.
  Apágala hasta el arreglo de OWL 1.3.
- Los agujeros de bala no se quedan en las paredes: se ven los restos del impacto, pero no las marcas
  duraderas. Se está estudiando para OWL 1.3.
- Las copias EU (CUSA00002) todavía pueden cerrarse al empezar la campaña. Si te pasa, envía el registro del
  juego (botón **Registros** del launcher).

### Actualizar
Usa el botón de actualización del launcher, o descarga el zip de abajo y extráelo sobre tu carpeta de OWL.
Tus ajustes, partidas guardadas y paquetes de texturas (la carpeta `user`) se conservan.

### Análisis de virus
Análisis de VirusTotal del zip: https://www.virustotal.com/gui/file/1dd8f599b6e40497da64d7c9abe361f53b56f6e5b936303f40fe35e6355cde01
