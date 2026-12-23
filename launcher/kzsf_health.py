# SPDX-License-Identifier: GPL-2.0-or-later
"""Check my setup (launcher, both windows): the problems players actually hit, found before the game
starts, each with a fix in plain words and, where the launcher can do it, a button.

Every check_* function takes a Context and returns a Check (status 'ok', 'warn' or 'problem', title,
detail, fix text, optional action) or None when it has nothing to say. 'problem' is for things that
stop the game or visibly break it: those are also run quietly before PLAY and shown once.

`core` is the kzsf_launcher module (folders, settings, check_game), passed in like kzsf_web.py does.
The graphics card is asked through the Vulkan loader in a separate process (--gpu-probe): a broken
driver or overlay then takes down that process, not the launcher.
"""
import ctypes
import gzip
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import webbrowser
from struct import error as struct_error
from typing import NamedTuple

import kzsf_vram

OK, WARN, PROBLEM = 'ok', 'warn', 'problem'
SEVERITY = {PROBLEM: 0, WARN: 1, OK: 2}
MANIFEST = Path(__file__).resolve().parent / 'data' / 'kz_files_0181.tsv.gz'
HOOK_TABLE = Path(__file__).resolve().parent / 'data' / 'hook_signatures.json'  # tools/make_hook_table.py
MAX_PATH = 260
GB = 1 << 30
CACHE_SIZE = 10 * GB        # the shader cache and prepared image at their largest
DISK_MINIMUM = 2 * GB
# The limits are in launcher/data/vram_tiers.json (kzsf_vram), one table for the greyed-out options too.
MIN_VRAM_MB = kzsf_vram.load_table()['warn_below_mb']  # "4 GB" cards report a little less
BIG_OUTPUT_VRAM_MB = kzsf_vram.limit('render_resolution', '4K').get('min_mb', 7500)  # 1800p and 4K want 8 GB
PACK_VRAM_MB = {k: kzsf_vram.pack_min_mb(k) for k in ('balanced', 'best') if kzsf_vram.pack_min_mb(k)}
DRIVER_URLS = {0x10de: 'https://www.nvidia.com/drivers/', 0x1002: 'https://www.amd.com/support',
               0x8086: 'https://www.intel.com/content/www/us/en/download-center/home.html'}
WEBVIEW2_URL = 'https://developer.microsoft.com/microsoft-edge/webview2/'
# Vulkan layers other programs add to every game; these are the ones worth closing when it misbehaves.
# ReShade is not among them: the port supports it (RESHADE_LAYER below only adds a hint).
SUSPECT_LAYERS = (('rtss', 'RivaTuner / MSI Afterburner'), ('overwolf', 'Overwolf'), ('mirillis', 'Mirillis Action!'),
                  ('bandicam', 'Bandicam'), ('bdcam', 'Bandicam'), ('fraps', 'Fraps'))
RESHADE_LAYER = 'reshade'
# Vulkan extensions vk_instance.cpp cannot run without.
REQUIRED_EXTENSIONS = ('VK_KHR_swapchain', 'VK_KHR_push_descriptor', 'VK_EXT_vertex_attribute_divisor',
                       'VK_EXT_robustness2')


class Check(NamedTuple):
    id: str
    status: str
    title: str
    detail: str
    fix: str = ''
    action: str = ''
    action_label: str = ''


TEXTS = {
    'es': {
        'nav': 'Revisar mi equipo', 'tab': 'Diagnóstico', 'again': 'Revisar de nuevo', 'running': 'Revisando…',
        'status_ok': 'Bien', 'status_warn': 'Aviso', 'status_problem': 'Problema', 'fix_label': 'Qué hacer:',
        'all_ok': 'Todo se ve bien.', 'summary': 'Problemas: {problems} · avisos: {warnings}',
        'play_warning': 'Antes de jugar, hay algo que conviene arreglar:\n\n{items}\n\n'
                        'Este aviso se muestra una sola vez.',
        'play_anyway': 'Jugar igual', 'open_check': 'Revisar mi equipo', 'play_question': '¿Jugar igual?',
        'failed': 'No se pudo revisar: {error}',
        'choose_game': 'Elegir carpeta', 'choose_update': 'Elegir actualización', 'open_folder': 'Abrir carpeta',
        'apply_auto_preset': 'Usar el ajuste automático', 'texture_pack_off': 'Desactivar el pack',
        'native_render': 'Usar render nativo',
        'gpu_driver': 'Descargar driver', 'webview2': 'Abrir la página de WebView2',

        'version_title': 'Versión del juego',
        'version_none': 'Todavía no elegiste la carpeta del juego.',
        'version_none_fix': 'Elige la carpeta de tu dump de PS4: la que contiene eboot.bin.',
        'version_fix': 'Elige la carpeta de tu dump de Killzone Shadow Fall en versión {want}.',
        'version_update_fix': 'Elige la carpeta de la actualización {want}, o copia todos sus archivos encima del '
                              'juego.',
        'version_ok': '{id}, versión {ver}. Es la versión con la que se probó OWL.',
        'version_region': '{id}, versión {ver}. OWL se probó con {tested}; esta región no está probada.',
        'version_region_fix': 'No hace falta cambiar nada. Si algo falla, cuéntalo en GitHub indicando la región.',

        'files_title': 'Archivos del juego',
        'files_ok': '{n} archivos revisados: no falta ninguno.',
        'files_ok_region': '{n} archivos revisados: no faltan los que el juego pide.',
        'files_missing': 'Faltan {n} archivos (por ejemplo {names}). La copia del juego está incompleta: habrá '
                         'tirones, texturas sin cargar o cierres.',
        'files_missing_region': 'No aparecen {n} archivos de la versión {tested} (por ejemplo {names}). En otra '
                                'región puede ser normal.',
        'files_fix': 'Copia o extrae el juego de nuevo a una carpeta con ruta corta (por ejemplo C:\\Games\\KZ) y '
                     'comprueba que la copia termine sin errores.',
        'files_empty': '{n} archivos están vacíos (por ejemplo {names}): la copia se cortó.',
        'files_short': '{n} archivos son más cortos que en la versión original (por ejemplo {names}). Puede ser una '
                       'copia cortada, o una actualización copiada solo en parte.',
        'files_eboot': 'eboot.bin o los módulos de sce_module faltan o están vacíos.',
        'files_no_language': 'No hay ninguna carpeta de idioma en localcachepink/lumps: el juego se detiene al cargar '
                             'un nivel.',
        'files_lang_incomplete': 'Ninguna carpeta de idioma de localcachepink/lumps está completa (falta '
                                 'assets_description.defaultsp_defaultsp_speech.core en: {names}): el juego se '
                                 'detiene al empezar la campaña.',
        'lang_title': 'Idiomas del juego',
        'lang_incomplete': 'Idiomas incompletos, que se ignoran: {names} (falta '
                           'assets_description.defaultsp_defaultsp_speech.core o su .patch en su carpeta de '
                           'localcachepink/lumps). Se usa un idioma completo.',
        'lang_fix': 'Si falta el idioma que quieres, vuelve a copiar el juego completo. Si no, no hay nada que hacer.',

        'langs_title': 'Idiomas de esta copia',
        'langs_line': 'Completos: {complete}. Incompletos: {incomplete}.',
        'langs_all': 'Completos: {complete}.',
        'langs_incomplete_only': 'Incompletos: {incomplete}.',
        'langs_note': 'Un idioma cuenta solo si tiene assets_description.defaultsp_defaultsp_speech.core.',
        'savedlang_title': 'Idioma guardado',
        'savedlang_incomplete': 'El idioma guardado ({name}) está incompleto en esta copia (falta '
                                'assets_description.defaultsp_defaultsp_speech.core). OWL usa otro mientras tanto.',
        'savedlang_missing': 'El idioma guardado ({name}) no está en esta copia del juego. OWL usa otro mientras '
                             'tanto.',
        'savedlang_fix': 'Elige un idioma completo en la opción "Idioma del juego", o vuelve a copiar el '
                         'juego completo. Ojo: el juego guarda su propio idioma en tu perfil (partida guardada) y '
                         'una partida que ya existe lo conserva: si el juego se cierra al empezar, prueba con un '
                         'perfil nuevo.',
        'hooks_title': 'Funciones de OWL en esta copia',
        'hooks_ok': 'Esta copia ({id}) tiene el código que OWL necesita: ratón, FOV, apuntado, distancia de '
                    'detalle (LOD), cámara libre y trucos.',
        'hooks_missing': 'En esta copia ({id}) OWL no encuentra el código de: {names}. Esas funciones no estarán '
                         'disponibles (el resto del juego funciona).',
        'hooks_fix': 'Suele pasar con una copia de otra región o versión. Para tener esas funciones, usa la copia '
                     'de EE. UU. (CUSA00190) con la actualización 01.81.',
        'hook_mouse_look': 'mirar con el ratón', 'hook_fov': 'campo de visión (FOV)', 'hook_aim_set': 'ajustes de '
                           'apuntado', 'hook_lod': 'distancia de detalle (LOD)', 'hook_free_camera': 'cámara libre',
        'hook_cheats': 'trucos',

        'dlc_title': 'Contenido adicional (DLC)',
        'dlc_none_chosen': 'No hay carpetas de DLC elegidas: el juego corre sin contenido adicional. Es solo '
                           'informativo; los DLC no son necesarios.',
        'dlc_found': 'DLC encontrados: {n}.',
        'dlc_item': '{kind}: {name}',
        'dlc_unlocks': 'Desbloqueos: {n} ({names})',
        'dlc_coop_online': 'El co-op (Intercept) se juega en línea: necesita conexión a internet.',
        'dlc_warn_no_folder': 'Esta carpeta de DLC no existe: {path}',
        'dlc_warn_empty_folder': 'Esta carpeta de DLC está vacía o no tiene ningún DLC de este juego: {path}',
        'dlc_warn_other': 'DLC de otra región u otro juego, que se ignoran ({id}): {path}',
        'dlc_warn_incomplete': 'DLC incompleto: {name} (tiene su archivo de información, pero {why}).',
        'dlc_why_missing': 'faltan sus datos (localcachepink)',
        'dlc_why_empty': 'su carpeta de datos está vacía',
        'dlc_why_zero_byte': 'hay archivos de 0 bytes en sus datos',
        'dlc_warn_duplicate': 'DLC repetido: {path} (se usa {used}).',
        'dlc_warn_unreadable': 'No se puede leer este DLC: {path}',
        'dlc_fix': 'Vuelve a extraer o copiar los DLC que avisan, o quita de la lista las carpetas que no sirven '
                   '(opción "Carpetas de DLC"). El juego sin DLC funciona igual.',

        'update_title': 'Actualización del juego',
        'update_ok': 'La actualización {ver} está completa.',
        'update_partial': 'La carpeta dice versión {ver}, pero no tiene los archivos de la actualización (ni lumps '
                          '.core.patch ni el eboot.bin 01.81): se copió solo en parte.',
        'update_partial_fix': 'Copia TODOS los archivos de la actualización sobre la carpeta del juego (no solo '
                              'sce_sys) y reemplaza los que ya estén.',

        'dlcldr_title': 'Archivo dlcldr.prx',
        'dlcldr': 'Hay un dlcldr.prx suelto en la carpeta del juego (lo deja algún extractor). OWL lo oculta al '
                  'juego: no tienes que hacer nada.',

        'pathlen_title': 'Longitud de las rutas',
        'pathlen_ok': 'La ruta más larga del juego tiene {n} caracteres.',
        'pathlen_long': 'La ruta más larga del juego tiene {n} caracteres, más del límite de Windows ({max}). OWL '
                        'lo soporta, pero muchas herramientas de copia y extracción no, y pierden archivos.',
        'pathlen_port': 'La carpeta de OWL tiene una ruta muy larga ({n} caracteres): la caché de shaders puede '
                        'fallar.',
        'pathlen_fix': 'Mueve la carpeta a una ruta corta, por ejemplo C:\\Games\\KZ.',

        'names_title': 'Caracteres especiales',
        'names_ok': 'Las carpetas y el usuario de Windows no tienen caracteres especiales.',
        'names_bad': 'Tienen acentos u otros caracteres no ingleses: {what}. OWL está preparado para eso, pero '
                     'algunos programas y overlays no.',
        'names_fix': 'Si el juego no arranca, prueba con una carpeta sin acentos, por ejemplo C:\\Games\\KZ.',
        'onedrive_title': 'OneDrive',
        'onedrive_warn': 'La carpeta de datos de OWL está dentro de OneDrive: OneDrive sube la caché de shaders (varios GB) '
                         'y puede tener abiertos los archivos de opciones y partidas mientras sincroniza; entonces no se '
                         'guardan.',
        'onedrive_fix': 'Mueve la carpeta de OWL fuera de OneDrive, por ejemplo a C:\\Games\\OWL, o pausa la '
                        'sincronización mientras juegas.',
        'names_user': 'el usuario de Windows', 'names_owl': 'la carpeta de OWL', 'names_game': 'la carpeta del juego',

        'write_title': 'Carpeta de OWL',
        'write_ok': 'OWL puede guardar partidas, opciones y caché en su carpeta.',
        'write_no': 'OWL no puede escribir en {folder}: no se guardarán partidas ni opciones.',
        'write_partial': 'OWL no puede escribir en su propia carpeta ({folder}): las actualizaciones y descargas '
                         'fallarán.',
        'write_fix': 'Mueve OWL fuera de Archivos de programa o de carpetas protegidas, por ejemplo a '
                     'C:\\Games\\OWL.',

        'gpu_title': 'Tarjeta gráfica',
        'gpu_ok': '{name} · Vulkan {api} · driver {driver}',
        'gpu_no_loader': 'Windows no tiene Vulkan instalado.',
        'gpu_no_driver': 'Ningún driver de video ofrece Vulkan.',
        'gpu_old_api': '{name} solo ofrece Vulkan {api} (driver {driver}); el juego necesita 1.3.',
        'gpu_extensions': '{name} (driver {driver}) no tiene funciones que el juego necesita: {missing}.',
        'gpu_software': 'Solo hay un renderizador por software ({name}): falta el driver de la tarjeta gráfica.',
        'gpu_integrated': '{name} (gráfica integrada) · Vulkan {api} · driver {driver}. El juego irá muy lento; si '
                          'tienes una tarjeta dedicada, Windows no la está mostrando.',
        'gpu_crash': 'La consulta a Vulkan se cerró sola. Suele ser un driver dañado o un overlay.',
        'gpu_unknown': 'No se pudo consultar la tarjeta gráfica ({error}).',
        'gpu_fix': 'Instala el driver más reciente de la web del fabricante de tu tarjeta y reinicia el PC.',
        'gpu_fix_old': 'Actualiza el driver. Si sigue igual, la tarjeta es demasiado antigua para este port.',
        'gpu_fix_integrated': 'En Windows: Configuración → Pantalla → Gráficos → añade OWL y el juego (bin) con '
                              '«Alto rendimiento».',
        'gpu_fix_crash': 'Actualiza el driver y cierra programas con overlay (grabadores, medidores de FPS).',

        'vram_title': 'Memoria de video',
        'vram_ok': '{gb} GB: suficiente para los ajustes elegidos.',
        'vram_tier': '{gb} GB{chosen} (nivel {tier}). {limits}',
        'vram_tier_chosen': ', presupuesto elegido por ti',
        'vram_tier_greyed': 'Las opciones que piden más memoria están en gris en Gráficos.',
        'vram_tier_override': 'Tienes «Sé lo que hago» activado: nada está en gris.',
        'vram_tier_free': 'Nada está en gris.',
        'vram_shared': '{name}: memoria compartida con el sistema (hasta {gb} GB para video); no se sabe cuánta es de video, así que nada se pone en gris.',
        'vram_shared_fix': 'Si sabes cuánta memoria de video quieres usar, elige un presupuesto en Gráficos.',
        'vram_options': '{gb} GB, y estas opciones piden más: {names}.',
        'vram_options_fix': 'Elige otras en Gráficos (ahí están en gris), o sube el presupuesto de memoria de video.',
        'vram_low': '{gb} GB: menos de los 4 GB que el juego necesita como mínimo.',
        'vram_preset': '{gb} GB, y el ajuste «{preset}» está pensado para más (para tu tarjeta: «{auto}»).',
        'vram_resolution': '{gb} GB, y la resolución de salida {res} pide unos 8 GB.',
        'vram_pack': '{gb} GB, y el pack de texturas «{pack}» pide {need} GB o más: puede haber tirones o cierres.',
        'vram_low_fix': 'Usa 1080p y el ajuste «Bajo». Puede que no sea suficiente.',
        'vram_preset_fix': 'Usa el ajuste gráfico automático.',
        'vram_resolution_fix': 'Baja la resolución de salida en Pantalla.',
        'vram_pack_fix': 'Desactiva el pack, o crea uno más pequeño (Rápido o Equilibrado).',

        'fsr_title': 'FSR en Radeon RX 5000/6000',
        'fsr_ok': '{gpu}: sin FSR 3.1 ni generación de frames, lo más seguro en esta serie de Radeon.',
        'fsr_upscale': '{gpu}: el escalado FSR 3.1 está activo. En las Radeon RX 5000/6000 puede hacer que el juego '
                       'pierda la tarjeta gráfica («device lost», error 23) y se cierre.',
        'fsr_framegen': '{gpu}: la generación de frames está activa y usa FSR 3.1. En las Radeon RX 5000/6000 puede '
                        'hacer que el juego pierda la tarjeta gráfica («device lost», error 23) y se cierre.',
        'fsr_both': '{gpu}: el escalado FSR 3.1 y la generación de frames están activos. En las Radeon RX 5000/6000 '
                    'pueden hacer que el juego pierda la tarjeta gráfica («device lost», error 23) y se cierre.',
        'fsr_fix': 'Juega con render nativo: sin escalado y con la generación de frames desactivada. El botón lo '
                   'cambia por ti (calidad de escalado y resolución en Nativa, generación de frames en Desactivada).',

        'disk_title': 'Espacio libre',
        'paths_title': 'Carpetas de caché y partidas',
        'paths_fix': 'Conecta la unidad o elige otra carpeta en Avanzado > Almacenamiento.',
        'disk_ok': '{free} libres en la unidad de OWL.',
        'disk_low': 'Quedan {free} libres en la unidad de OWL; la caché de shaders puede llegar a ocupar unos '
                    '10 GB.',
        'disk_full': 'Quedan solo {free} libres en la unidad de OWL: la caché y las partidas pueden fallar.',
        'disk_fix': 'Libera espacio en esa unidad o mueve OWL a otra.',
        'cpuinfo_title': 'Procesador y memoria',
        'cpu_counts': '{cores} núcleos / {threads} hilos',
        'cpu_threads': '{threads} hilos',
        'cpu_memory': '{ram} GB de RAM, {free} GB de memoria virtual libre',
        'warmup_title': 'Precompilación de shaders',
        'warmup_skip': 'Ahora hay poca memoria libre ({free} GB). La precompilación de shaders se omitirá, así que el juego puede '
                       'dar más tirones la primera vez que pases por cada zona. No impide que el juego funcione. Cerrar otros '
                       'programas ayuda. (Es una instantánea: el juego vuelve a comprobarlo al iniciar, después de usar unos 3 GB '
                       'para arrancar.)',
        'warmup_light': 'Ahora hay algo poca memoria libre ({free} GB). La precompilación de shaders será más ligera, así que el '
                        'juego puede dar más tirones la primera vez que pases por algunas zonas. No impide que el juego '
                        'funcione. Cerrar otros programas ayuda. (Es una instantánea: el juego vuelve a comprobarlo al iniciar, '
                        'después de usar unos 3 GB para arrancar.)',
        'warmup_fix': 'Cierra otros programas (navegador, otros juegos) antes de jugar.',
        'memory_title': 'Memoria virtual de Windows',
        'memory_ok': 'Hay {free} GB libres de memoria virtual (RAM + archivo de paginación): suficiente.',
        'memory_low': 'Solo hay {free} GB libres de memoria virtual de Windows (RAM + archivo de paginación) y el '
                      'juego necesita unos {need} GB. Puede cerrarse al arrancar (error 1450).',
        'memory_drive': 'Solo hay {free} GB libres de memoria virtual de Windows (RAM + archivo de paginación), el '
                        'juego necesita unos {need} GB y la unidad de Windows tiene solo {drive} GB libres, así que '
                        'Windows no puede agrandar el archivo de paginación. Puede cerrarse al arrancar (error 1450).',
        'memory_fix': 'Cierra otros programas. Si sigue igual: Configuración > Sistema > Acerca de > Configuración '
                      'avanzada del sistema > Opciones avanzadas > Rendimiento: Configuración > Opciones avanzadas > '
                      'Memoria virtual: Cambiar, marca «Administrar automáticamente el tamaño del archivo de '
                      'paginación para todas las unidades» y reinicia el PC.',
        'memory_drive_fix': 'Libera espacio en la unidad de Windows (normalmente C:) y cierra otros programas. '
                            'Luego deja que Windows administre el archivo de paginación (Configuración > Sistema > '
                            'Acerca de > Configuración avanzada del sistema > Opciones avanzadas > Rendimiento: '
                            'Configuración > Opciones avanzadas > Memoria virtual: Cambiar).',

        'webview_title': 'Ventana del launcher',
        'webview_ok': 'Edge WebView2 {ver}.',
        'webview_missing': 'Falta Edge WebView2, así que el launcher se abre en tu navegador (la misma página). El '
                           'juego funciona igual.',
        'webview_missing_fix': 'Instala «Edge WebView2 Runtime» de Microsoft y vuelve a abrir OWL.',

        'layers_title': 'Overlays y grabadores',
        'layers_none': 'Ningún programa conocido por dar problemas añade capas a Vulkan.',
        'layers_found': 'Estos programas se meten dentro del juego: {names}. A veces causan cierres o pantalla negra.',
        'layers_fix': 'Si el juego se cierra o se ve negro, ciérralos (o desactiva su overlay) y prueba de nuevo. '
                      'También puedes activar «Desactivar overlays» en Gráficos, Compatibilidad: apaga esas capas '
                      'solo para el juego.',
        'layers_reshade': 'La capa de Vulkan de ReShade está registrada. El port la admite; si no usas ReShade y la '
                          'pantalla se queda negra (por ejemplo en Intel Arc), activa «Desactivar overlays» en '
                          'Gráficos, Compatibilidad.',

        'cpu_title': 'Procesador',
        'cpu_hybrid': 'Procesador híbrido (núcleos de rendimiento y de eficiencia). Windows reparte el juego solo; '
                      'si hay tirones, usa el plan de energía «Máximo rendimiento».',
    },
    'en': {
        'nav': 'Check my setup', 'tab': 'Setup check', 'again': 'Check again', 'running': 'Checking…',
        'status_ok': 'OK', 'status_warn': 'Warning', 'status_problem': 'Problem', 'fix_label': 'What to do:',
        'all_ok': 'Everything looks fine.', 'summary': 'Problems: {problems} · warnings: {warnings}',
        'play_warning': 'Before you play, something is worth fixing:\n\n{items}\n\nThis is only shown once.',
        'play_anyway': 'Play anyway', 'open_check': 'Check my setup', 'play_question': 'Play anyway?',
        'failed': 'Could not check: {error}',
        'choose_game': 'Choose folder', 'choose_update': 'Choose the update', 'open_folder': 'Open folder',
        'apply_auto_preset': 'Use the automatic preset', 'texture_pack_off': 'Turn the pack off',
        'native_render': 'Use native rendering',
        'gpu_driver': 'Get the driver', 'webview2': 'Open the WebView2 page',

        'version_title': 'Game version',
        'version_none': 'No game folder chosen yet.',
        'version_none_fix': 'Choose the folder of your PS4 dump: the one with eboot.bin in it.',
        'version_fix': 'Choose the folder of your Killzone Shadow Fall dump at version {want}.',
        'version_update_fix': 'Choose the folder of the {want} update, or copy all of its files over the game.',
        'version_ok': '{id}, version {ver}. This is the release OWL was tested with.',
        'version_region': '{id}, version {ver}. OWL was tested with {tested}; this region is untested.',
        'version_region_fix': 'Nothing to change. If something fails, report it on GitHub with your region.',

        'files_title': 'Game files',
        'files_ok': '{n} files checked: none missing.',
        'files_ok_region': '{n} files checked: the ones the game asks for are there.',
        'files_missing': '{n} files are missing (for example {names}). The copy of the game is incomplete: expect '
                         'stutter, textures that never load or crashes.',
        'files_missing_region': '{n} files of the {tested} release are not here (for example {names}). In another '
                                'region that can be normal.',
        'files_fix': 'Copy or extract the game again, to a folder with a short path (for example C:\\Games\\KZ), and '
                     'make sure the copy ends without errors.',
        'files_empty': '{n} files are empty (for example {names}): the copy was cut off.',
        'files_short': '{n} files are shorter than in the original release (for example {names}). This can be a cut '
                       'off copy, or an update copied only in part.',
        'files_eboot': 'eboot.bin or the modules in sce_module are missing or empty.',
        'files_no_language': 'localcachepink/lumps has no language folder: the game stops when a level loads.',
        'files_lang_incomplete': 'No language folder in localcachepink/lumps is complete (assets_description.'
                                 'defaultsp_defaultsp_speech.core is missing in: {names}): the game stops when the '
                                 'campaign starts.',
        'lang_title': 'Game languages',
        'lang_incomplete': 'Incomplete languages, which are ignored: {names} (assets_description.defaultsp_'
                           'defaultsp_speech.core or its .patch is missing from their localcachepink/lumps folder). '
                           'A complete language is used.',
        'lang_fix': 'If the language you want is missing, copy the whole game again. Otherwise nothing needs fixing.',

        'langs_title': 'Languages in this copy',
        'langs_line': 'Complete: {complete}. Incomplete: {incomplete}.',
        'langs_all': 'Complete: {complete}.',
        'langs_incomplete_only': 'Incomplete: {incomplete}.',
        'langs_note': 'A language counts only if it has assets_description.defaultsp_defaultsp_speech.core.',
        'savedlang_title': 'Saved language',
        'savedlang_incomplete': 'The saved game language ({name}) is incomplete in this copy '
                                '(assets_description.defaultsp_defaultsp_speech.core is missing). OWL uses another '
                                'one for now.',
        'savedlang_missing': 'The saved game language ({name}) is not in this copy of the game. OWL uses another '
                             'one for now.',
        'savedlang_fix': 'Pick a complete language in the "Game language" setting, or copy the whole game '
                         'again. Note: the game also keeps its own language in your profile (save data), and an '
                         'existing save keeps it: if the game closes at the start, try a new profile.',
        'hooks_title': "OWL's game features in this copy",
        'hooks_ok': 'This copy ({id}) has the code OWL needs: mouse look, FOV, aim set, level of detail (LOD), '
                    'free camera and cheats.',
        'hooks_missing': 'In this copy ({id}) OWL cannot find the code for: {names}. Those features will not be '
                         'available (the rest of the game works).',
        'hooks_fix': 'This usually means a copy from another region or version. To have those features, use the '
                     'US copy (CUSA00190) with the 01.81 update.',
        'hook_mouse_look': 'mouse look', 'hook_fov': 'field of view (FOV)', 'hook_aim_set': 'aim settings',
        'hook_lod': 'level of detail (LOD)', 'hook_free_camera': 'free camera', 'hook_cheats': 'cheats',

        'dlc_title': 'Add-ons (DLC)',
        'dlc_none_chosen': 'No DLC folders are chosen: the game runs without add-ons. This is only for your '
                           'information; the DLC are not required.',
        'dlc_found': 'Add-ons found: {n}.',
        'dlc_item': '{kind}: {name}',
        'dlc_unlocks': 'Unlocks: {n} ({names})',
        'dlc_coop_online': 'Co-op (Intercept) is played online: it needs an internet connection.',
        'dlc_warn_no_folder': 'This DLC folder does not exist: {path}',
        'dlc_warn_empty_folder': 'This DLC folder is empty or holds no add-on of this game: {path}',
        'dlc_warn_other': 'Add-on from another region or game, ignored ({id}): {path}',
        'dlc_warn_incomplete': 'Incomplete add-on: {name} (its info file is there, but {why}).',
        'dlc_why_missing': 'its data (localcachepink) is missing',
        'dlc_why_empty': 'its data folder is empty',
        'dlc_why_zero_byte': 'its data has 0-byte files',
        'dlc_warn_duplicate': 'Duplicate add-on: {path} (using {used}).',
        'dlc_warn_unreadable': 'This add-on cannot be read: {path}',
        'dlc_fix': 'Extract or copy the add-ons it warns about again, or remove the folders that do not work from '
                   'the list ("DLC folders" setting). The game works without DLC too.',

        'update_title': 'Game update',
        'update_ok': 'The {ver} update is complete.',
        'update_partial': 'The folder says version {ver} but holds none of the update\'s files (no .core.patch '
                          'lumps, and eboot.bin is not the 01.81 one): it was copied only in part.',
        'update_partial_fix': 'Copy ALL of the update\'s files over the game folder (not only sce_sys) and replace '
                              'the existing ones.',

        'dlcldr_title': 'dlcldr.prx file',
        'dlcldr': 'There is a stray dlcldr.prx in the game folder (some extractors leave it). OWL hides it from the '
                  'game: nothing to do.',

        'pathlen_title': 'Path length',
        'pathlen_ok': 'The longest path in the game folder has {n} characters.',
        'pathlen_long': 'The longest path in the game folder has {n} characters, past the Windows limit ({max}). OWL '
                        'handles it, but many copy and extraction tools do not, and lose files.',
        'pathlen_port': 'The OWL folder has a very long path ({n} characters): the shader cache can fail.',
        'pathlen_fix': 'Move the folder to a short path, for example C:\\Games\\KZ.',

        'names_title': 'Special characters',
        'names_ok': 'The folders and your Windows user name have no special characters.',
        'names_bad': 'These have accents or other non-English characters: {what}. OWL is built for that, but some '
                     'tools and overlays are not.',
        'names_fix': 'If the game will not start, try a folder without accents, for example C:\\Games\\KZ.',
        'onedrive_title': 'OneDrive',
        'onedrive_warn': "OWL's data folder is inside OneDrive: OneDrive uploads the shader cache (several GB) and can "
                         'hold the options and save files open while it syncs, and then they are not saved.',
        'onedrive_fix': 'Move the OWL folder out of OneDrive, for example to C:\\Games\\OWL, or pause syncing while you '
                        'play.',
        'names_user': 'the Windows user name', 'names_owl': 'the OWL folder', 'names_game': 'the game folder',

        'write_title': 'OWL folder',
        'write_ok': 'OWL can save games, options and cache in its folder.',
        'write_no': 'OWL cannot write to {folder}: saves and options will not be kept.',
        'write_partial': 'OWL cannot write to its own folder ({folder}): updates and downloads will fail.',
        'write_fix': 'Move OWL out of Program Files or other protected folders, for example to C:\\Games\\OWL.',

        'gpu_title': 'Graphics card',
        'gpu_ok': '{name} · Vulkan {api} · driver {driver}',
        'gpu_no_loader': 'Windows has no Vulkan installed.',
        'gpu_no_driver': 'No graphics driver offers Vulkan.',
        'gpu_old_api': '{name} only offers Vulkan {api} (driver {driver}); the game needs 1.3.',
        'gpu_extensions': '{name} (driver {driver}) lacks features the game needs: {missing}.',
        'gpu_software': 'Only a software renderer is there ({name}): the graphics card\'s driver is missing.',
        'gpu_integrated': '{name} (integrated graphics) · Vulkan {api} · driver {driver}. The game will be very slow; '
                          'if you have a dedicated card, Windows is not showing it.',
        'gpu_crash': 'The Vulkan query closed by itself. Usually a damaged driver or an overlay.',
        'gpu_unknown': 'Could not ask the graphics card ({error}).',
        'gpu_fix': 'Install the latest driver from your graphics card maker\'s website and restart the PC.',
        'gpu_fix_old': 'Update the driver. If nothing changes, the card is too old for this port.',
        'gpu_fix_integrated': 'In Windows: Settings → System → Display → Graphics, add OWL and the game (bin) as '
                              '"High performance".',
        'gpu_fix_crash': 'Update the driver and close programs with an overlay (recorders, FPS meters).',

        'vram_title': 'Video memory',
        'vram_ok': '{gb} GB: enough for the chosen settings.',
        'vram_tier': '{gb} GB{chosen} (tier {tier}). {limits}',
        'vram_tier_chosen': ', budget chosen by you',
        'vram_tier_greyed': 'Options that need more memory are greyed out under Graphics.',
        'vram_tier_override': '"I know what I\'m doing" is on: nothing is greyed out.',
        'vram_tier_free': 'Nothing is greyed out.',
        'vram_shared': '{name}: memory shared with the system (up to {gb} GB for video); the video part cannot be known, so nothing is greyed out.',
        'vram_shared_fix': 'If you know how much video memory you want to use, pick a budget under Graphics.',
        'vram_options': '{gb} GB, and these options want more: {names}.',
        'vram_options_fix': 'Pick others under Graphics (they are greyed out there), or raise the video memory budget.',
        'vram_low': '{gb} GB: less than the 4 GB the game needs at least.',
        'vram_preset': '{gb} GB, and the "{preset}" preset is meant for more (for your card: "{auto}").',
        'vram_resolution': '{gb} GB, and the {res} output resolution wants about 8 GB.',
        'vram_pack': '{gb} GB, and the texture pack "{pack}" wants {need} GB or more: expect stutter or crashes.',
        'vram_low_fix': 'Use 1080p and the Low preset. It may still not be enough.',
        'vram_preset_fix': 'Use the automatic graphics preset.',
        'vram_resolution_fix': 'Lower the output resolution under Display.',
        'vram_pack_fix': 'Turn the pack off, or build a smaller one (Quick or Balanced).',

        'fsr_title': 'FSR on Radeon RX 5000/6000',
        'fsr_ok': '{gpu}: no FSR 3.1 or frame generation, the safest on this Radeon series.',
        'fsr_upscale': '{gpu}: FSR 3.1 upscaling is on. On Radeon RX 5000/6000 it can make the game lose the '
                       'graphics card ("device lost", error 23) and close.',
        'fsr_framegen': '{gpu}: frame generation is on, and it uses FSR 3.1. On Radeon RX 5000/6000 it can make the '
                        'game lose the graphics card ("device lost", error 23) and close.',
        'fsr_both': '{gpu}: FSR 3.1 upscaling and frame generation are on. On Radeon RX 5000/6000 they can make the '
                    'game lose the graphics card ("device lost", error 23) and close.',
        'fsr_fix': 'Play with native rendering: no upscaling, frame generation off. The button changes it for you '
                   '(upscaling quality and resolution on Native, frame generation on Off).',

        'disk_title': 'Free disk space',
        'paths_title': 'Cache and saves folders',
        'paths_fix': 'Plug the drive in, or pick another folder in Advanced > Storage.',
        'disk_ok': '{free} free on the OWL drive.',
        'disk_low': '{free} free on the OWL drive; the shader cache can grow to about 10 GB.',
        'disk_full': 'Only {free} free on the OWL drive: the cache and your saves can fail.',
        'disk_fix': 'Free up space on that drive or move OWL to another one.',
        'cpuinfo_title': 'Processor and memory',
        'cpu_counts': '{cores} cores / {threads} threads',
        'cpu_threads': '{threads} threads',
        'cpu_memory': '{ram} GB RAM, {free} GB free virtual memory',
        'warmup_title': 'Shader warm-up',
        'warmup_skip': 'Free memory is low right now ({free} GB). The shader warm-up will be skipped, so the game may stutter '
                       'more the first time through each area. It will not stop the game from running. Closing other '
                       'programs helps. (A snapshot: the game checks again when it starts, after it has used about 3 GB to '
                       'start up.)',
        'warmup_light': 'Free memory is a little low right now ({free} GB). The shader warm-up will run lighter, so the game '
                        'may stutter more the first time through some areas. It will not stop the game from running. '
                        'Closing other programs helps. (A snapshot: the game checks again when it starts, after it has used '
                        'about 3 GB to start up.)',
        'warmup_fix': 'Close other programs (browser, other games) before playing.',
        'memory_title': 'Windows virtual memory',
        'memory_ok': '{free} GB of virtual memory (RAM + page file) free: enough.',
        'memory_low': 'Only {free} GB of Windows virtual memory (RAM + page file) is free and the game needs about '
                      '{need} GB. It may close at start (error 1450).',
        'memory_drive': 'Only {free} GB of Windows virtual memory (RAM + page file) is free, the game needs about '
                        '{need} GB, and the Windows drive has only {drive} GB free, so Windows cannot grow the page '
                        'file. It may close at start (error 1450).',
        'memory_fix': 'Close other programs. If it stays the same: Settings > System > About > Advanced system '
                      'settings > Advanced > Performance Settings > Advanced > Virtual memory > Change, tick '
                      '"Automatically manage paging file size for all drives" and restart the PC.',
        'memory_drive_fix': 'Free up space on the Windows drive (usually C:) and close other programs. Then let '
                            'Windows manage the page file (Settings > System > About > Advanced system settings > '
                            'Advanced > Performance Settings > Advanced > Virtual memory > Change).',

        'webview_title': 'Launcher window',
        'webview_ok': 'Edge WebView2 {ver}.',
        'webview_missing': 'Edge WebView2 is missing, so the launcher opens in your web browser (the same page). The '
                           'game works the same.',
        'webview_missing_fix': 'Install Microsoft\'s "Edge WebView2 Runtime" and open OWL again.',

        'layers_title': 'Overlays and recorders',
        'layers_none': 'No program known to cause trouble adds Vulkan layers.',
        'layers_found': 'These programs load inside the game: {names}. They sometimes cause crashes or a black '
                        'screen.',
        'layers_fix': 'If the game closes or stays black, close them (or turn their overlay off) and try again. You '
                      'can also turn on "Turn off overlays" in Graphics, Compatibility: it switches those layers off '
                      'for the game only.',
        'layers_reshade': 'ReShade\'s Vulkan layer is registered. The port supports it; if you do not use ReShade and '
                          'the screen stays black (for example on Intel Arc), turn on "Turn off overlays" in '
                          'Graphics, Compatibility.',

        'cpu_title': 'Processor',
        'cpu_hybrid': 'Hybrid processor (performance and efficiency cores). Windows schedules the game by itself; if '
                      'it stutters, use the "Best performance" power mode.',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


class Context:
    """What the checks read: the options of one launcher window, and what they found on the way."""

    def __init__(self, core, settings, graphics, ui='web', probe=None):
        self.core, self.settings, self.graphics, self.ui = core, settings, graphics, ui
        self.game_dir = settings.get('game_dir') or ''
        self.update_dir = settings.get('update_dir') or ''
        self._probe = probe
        self._game = self._files = None
        self._hooks = None  # hook_scan(): the scan of the eboot.bin, False when it cannot be read

    def check(self, cid, status, detail, fix='', action='', action_label=''):
        if action and not action_label:
            action_label = tr(self.core, action)
        return Check(cid, status, tr(self.core, cid + '_title'), detail, fix, action, action_label)

    def t(self, key, **values):
        return tr(self.core, key, **values)

    def gpu(self):
        if self._probe is None:
            self._probe = gpu_info(self.core)
        return self._probe

    def game(self):
        """core.check_game's verdict plus the title id and the update folder in use."""
        if self._game is None:
            c = self.core
            ok, message, needs_update = c.check_game(self.game_dir, self.update_dir)
            title_id = version = ''
            update = c.update_folder_root(self.update_dir) if needs_update and self.update_dir else None
            if ok:
                sfo = c.read_sfo(Path(self.game_dir) / 'sce_sys' / 'param.sfo') or {}
                title_id, version = str(sfo.get('TITLE_ID', '?')), c.GAME_VERSION
            self._game = {'ok': ok, 'message': message, 'needs_update': needs_update, 'title_id': title_id,
                          'version': version, 'update': str(update) if update else ''}
        return self._game

    def files(self):
        """{relative path: size} of the game's lumps, streams and prx modules (the update's over the
        base's)."""
        if self._files is None:
            self._files = {}
            for root in (self.game_dir, self.game()['update']):
                if root:
                    for folder in ('localcachepink/lumps', 'localcachepink/streams', 'prx'):
                        self._files.update(scan(root, folder))
        return self._files


def long_path(path):
    """For listing folders whose files pass Windows' 260 character limit."""
    text = os.path.abspath(str(path))
    if os.name == 'nt' and not text.startswith('\\\\'):
        text = '\\\\?\\' + text
    return text


def scan(root, folder):
    found = {}
    try:
        with os.scandir(long_path(Path(root) / folder)) as entries:
            for entry in entries:
                if entry.is_file():
                    found[f'{folder}/{entry.name}'.casefold()] = entry.stat().st_size
    except OSError:
        pass
    return found


def load_manifest(path=None):
    """[(relative path, size or 0 when the size is not checked)] of the 01.81 release (names only)."""
    try:
        with gzip.open(path or MANIFEST, 'rt', encoding='utf-8') as f:
            return [(name, int(size)) for size, name in (line.rstrip('\n').split('\t') for line in f if '\t' in line)]
    except (OSError, ValueError):
        return []


def _names(paths):
    """Two examples; Decima's names run past 100 characters, so the middle of long ones goes."""
    names = (p.rsplit('/', 1)[-1] for p in paths[:2])
    return ', '.join(n if len(n) <= 48 else f'{n[:22]}…{n[-24:]}' for n in names)


# ---------------------------------------------------------------------------------------------
# The game folder.

def check_version(ctx):
    core = ctx.core
    if not ctx.game_dir:
        return ctx.check('version', PROBLEM, ctx.t('version_none'), ctx.t('version_none_fix'), 'choose_game')
    game = ctx.game()
    if not game['ok']:
        if game['needs_update']:
            return ctx.check('version', PROBLEM, game['message'],
                             ctx.t('version_update_fix', want=core.GAME_VERSION), 'choose_update')
        return ctx.check('version', PROBLEM, game['message'], ctx.t('version_fix', want=core.GAME_VERSION),
                         'choose_game')
    if game['title_id'] != core.TITLE_ID:
        return ctx.check('version', WARN, ctx.t('version_region', id=game['title_id'], ver=game['version'],
                                                tested=core.TITLE_ID), ctx.t('version_region_fix'))
    return ctx.check('version', OK, ctx.t('version_ok', id=game['title_id'], ver=game['version']))


def check_files(ctx):
    core = ctx.core
    game = ctx.game()
    if not ctx.game_dir or not game['ok']:
        return None
    base = Path(ctx.game_dir)
    fix = ctx.t('files_fix')

    def size(path):
        try:
            return path.stat().st_size
        except OSError:
            return 0
    eboot = Path(game['update']) / 'eboot.bin' if game['update'] else base / 'eboot.bin'
    modules = list((base / 'sce_module').glob('*.prx'))
    if game['update']:
        modules += list((Path(game['update']) / 'sce_module').glob('*.prx'))
    if size(eboot) == 0 or not modules or any(size(m) == 0 for m in modules):
        return ctx.check('files', PROBLEM, ctx.t('files_eboot'), fix, 'choose_game')

    found = ctx.files()
    manifest = load_manifest()
    tested = game['title_id'] == core.TITLE_ID
    # Streams: the launcher's own list (issue #1). Lumps and prx modules: the manifest.
    streams = [f'localcachepink/streams/{n}' for n in core.missing_streams(ctx.game_dir, game['update'])]
    others = [name for name, _ in manifest
              if not name.startswith('localcachepink/streams/') and name.casefold() not in found]
    missing = streams + (others if tested else [])
    if missing:
        return ctx.check('files', PROBLEM, ctx.t('files_missing', n=len(missing), names=_names(missing)), fix,
                         'choose_game')
    if not core.game_languages(ctx.game_dir, game['update']):
        incomplete = core.incomplete_languages(ctx.game_dir, game['update'])
        text = ctx.t('files_lang_incomplete', names=', '.join(incomplete)) if incomplete else ctx.t('files_no_language')
        return ctx.check('files', PROBLEM, text, fix, 'choose_game')
    empty = [name for name, _ in manifest if found.get(name.casefold()) == 0]
    if empty:
        return ctx.check('files', PROBLEM, ctx.t('files_empty', n=len(empty), names=_names(empty)), fix,
                         'choose_game')
    if others:
        return ctx.check('files', WARN, ctx.t('files_missing_region', n=len(others), names=_names(others),
                                              tested=core.TITLE_ID), fix)
    if tested:
        short = [name for name, expected in manifest if expected and found.get(name.casefold(), expected) < expected]
        if short:
            return ctx.check('files', WARN, ctx.t('files_short', n=len(short), names=_names(short)), fix)
    return ctx.check('files', OK, ctx.t('files_ok' if tested else 'files_ok_region', n=len(found)))


def check_lang(ctx):
    """Language folders without the speech lump: the game would stop at the campaign start (EU release,
    Lesca's issues #47, #53, #108). Nothing to say when all are complete, or none is (check_files speaks)."""
    game = ctx.game()
    if not ctx.game_dir or not game['ok']:
        return None
    incomplete = ctx.core.incomplete_languages(ctx.game_dir, game['update'])
    if incomplete and ctx.core.game_languages(ctx.game_dir, game['update']):
        return ctx.check('lang', WARN, ctx.t('lang_incomplete', names=', '.join(incomplete)), ctx.t('lang_fix'))
    return None


def check_langs(ctx):
    """The copy's languages, complete or not (info; check_lang warns about the incomplete ones)."""
    game = ctx.game()
    if not ctx.game_dir or not game['ok']:
        return None
    core = ctx.core
    complete = [entry[0].title() for entry in core.game_languages(ctx.game_dir, game['update'])]
    incomplete = [folder.title() for folder in core.incomplete_languages(ctx.game_dir, game['update'])]
    if not complete and not incomplete:
        return None  # no language folder: check_files has it
    key = 'langs_line' if complete and incomplete else 'langs_all' if complete else 'langs_incomplete_only'
    return ctx.check('langs', OK, ctx.t(key, complete=', '.join(complete), incomplete=', '.join(incomplete)) + ' ' +
                     ctx.t('langs_note'))


def check_savedlang(ctx):
    """The language saved in the launcher is not complete in this copy (Auto replaces it)."""
    game = ctx.game()
    chosen = str(ctx.settings.get('game_language', 'auto')).casefold()
    if not ctx.game_dir or not game['ok'] or chosen in ('', 'auto'):
        return None
    core = ctx.core
    found = core.language_folders(ctx.game_dir, game['update'])
    if found.get(chosen):
        return None
    key = 'savedlang_incomplete' if chosen in found else 'savedlang_missing'
    return ctx.check('savedlang', WARN, ctx.t(key, name=chosen.title()), ctx.t('savedlang_fix'))


def hook_scan(ctx):
    """{hook: [sites not found]} for this copy's eboot.bin (hook_scan.py), or None when it cannot be read."""
    game = ctx.game()
    if ctx._hooks is None:
        import hook_scan as scanner
        root = game['update'] if game['update'] and (Path(game['update']) / 'eboot.bin').is_file() else ctx.game_dir
        try:
            ctx._hooks = scanner.scan_game(root, scanner.load_table(HOOK_TABLE))
        except (OSError, ValueError, KeyError, IndexError, struct_error):
            ctx._hooks = False  # check_files says the eboot.bin is broken
    return ctx._hooks or None


def check_hooks(ctx):
    """For a copy from another region: do OWL's hooks find their code in its eboot.bin?"""
    game = ctx.game()
    if not ctx.game_dir or not game['ok'] or game['title_id'] in ('', ctx.core.TITLE_ID):
        return None
    found = hook_scan(ctx)
    if found is None:
        return None
    missing = [ctx.t('hook_' + hook) for hook, sites in found.items() if sites]
    if missing:
        return ctx.check('hooks', WARN, ctx.t('hooks_missing', id=game['title_id'], names=', '.join(missing)),
                         ctx.t('hooks_fix'))
    return ctx.check('hooks', OK, ctx.t('hooks_ok', id=game['title_id']))


def check_dlc(ctx):
    """The add-ons in the DLC folders: what is found (info), and what is wrong with the folders."""
    folders = ctx.core.kzsf_dlc.folders(ctx.settings)
    if not folders:
        return ctx.check('dlc', OK, ctx.t('dlc_none_chosen'))
    import dlc_scan
    game = ctx.game()
    sfo = ctx.core.read_sfo(Path(ctx.game_dir) / 'sce_sys' / 'param.sfo') if ctx.game_dir and game['ok'] else None
    issues = []
    addons, _ = dlc_scan.scan(folders, sfo, issues)
    lines, warnings = [], []
    if addons:
        lines.append(ctx.t('dlc_found', n=len(addons)))
        lines += [ctx.t('dlc_item', kind=ctx.core.tr('dlc_kind_' + addon.kind), name=addon.title)
                  for addon in addons if addon.kind != 'unlock']
        unlocks = [addon.title for addon in addons if addon.kind == 'unlock']
        if unlocks:
            more = f', +{len(unlocks) - 3}' if len(unlocks) > 3 else ''
            lines.append(ctx.t('dlc_unlocks', n=len(unlocks), names=', '.join(unlocks[:3]) + more))
        if any(addon.kind == 'coop' for addon in addons):
            lines.append(ctx.t('dlc_coop_online'))
    for addon in addons:
        if addon.damage:
            warnings.append(ctx.t('dlc_warn_incomplete', name=addon.title, why=ctx.t('dlc_why_' + addon.damage)))
    for code, path, detail in issues:
        if code == 'no_folder':
            warnings.append(ctx.t('dlc_warn_no_folder', path=path))
        elif code == 'empty_folder':
            warnings.append(ctx.t('dlc_warn_empty_folder', path=path))
        elif code in ('other_release', 'other_game'):
            warnings.append(ctx.t('dlc_warn_other', id=detail, path=path))
        elif code == 'duplicate':
            warnings.append(ctx.t('dlc_warn_duplicate', path=path, used=detail))
        else:
            warnings.append(ctx.t('dlc_warn_unreadable', path=path))
    detail = '\n'.join(lines + warnings)
    return ctx.check('dlc', WARN if warnings else OK, detail, ctx.t('dlc_fix') if warnings else '')


def check_update_copy(ctx):
    game = ctx.game()
    if not ctx.game_dir or not game['ok'] or game['needs_update']:
        return None
    if ctx.core.partial_update(ctx.game_dir):
        return ctx.check('update', PROBLEM, ctx.t('update_partial', ver=game['version']),
                         ctx.t('update_partial_fix'), 'choose_game')
    return ctx.check('update', OK, ctx.t('update_ok', ver=game['version']))


def check_dlcldr(ctx):
    if ctx.game_dir and (Path(ctx.game_dir) / 'dlcldr.prx').is_file():
        return ctx.check('dlcldr', OK, ctx.t('dlcldr'))
    return None


# ---------------------------------------------------------------------------------------------
# Folders and disk.

def check_path_length(ctx):
    port = len(os.path.abspath(str(ctx.core.PORT_DIR)))
    if port > 150:
        return ctx.check('pathlen', WARN, ctx.t('pathlen_port', n=port), ctx.t('pathlen_fix'), 'open_folder')
    if not ctx.game_dir or not ctx.game()['ok']:
        return None
    longest = max((len(name) for name in ctx.files()), default=0)
    # The names the release should have: a path too long for a copy tool is missing from the folder.
    longest = max([longest] + [len(name) for name, _ in load_manifest()])
    length = len(os.path.abspath(ctx.game_dir)) + 1 + longest
    if length >= MAX_PATH:
        return ctx.check('pathlen', WARN, ctx.t('pathlen_long', n=length, max=MAX_PATH), ctx.t('pathlen_fix'))
    return ctx.check('pathlen', OK, ctx.t('pathlen_ok', n=length))


def check_names(ctx):
    bad = [ctx.t(key) for key, text in (('names_user', Path.home().name), ('names_owl', str(ctx.core.PORT_DIR)),
                                        ('names_game', ctx.game_dir)) if not text.isascii()]
    if bad:
        return ctx.check('names', WARN, ctx.t('names_bad', what=', '.join(bad)), ctx.t('names_fix'))
    return ctx.check('names', OK, ctx.t('names_ok'))


def writable(folder):
    try:
        Path(folder).mkdir(parents=True, exist_ok=True)
        handle, name = tempfile.mkstemp(prefix='owl-check-', dir=folder)
        os.close(handle)
        os.remove(name)
        return True
    except OSError:
        return False


def check_writable(ctx):
    user, port = ctx.core.USER_DIR, ctx.core.PORT_DIR
    if not writable(user):
        return ctx.check('write', PROBLEM, ctx.t('write_no', folder=user), ctx.t('write_fix'), 'open_folder')
    if not writable(port):
        return ctx.check('write', WARN, ctx.t('write_partial', folder=port), ctx.t('write_fix'), 'open_folder')
    return ctx.check('write', OK, ctx.t('write_ok'))


def in_onedrive(folder):
    """True when the folder is inside a OneDrive folder (personal, or work or school: "OneDrive - Contoso")."""
    path = os.path.normcase(os.path.abspath(str(folder)))
    for name in ('OneDrive', 'OneDriveConsumer', 'OneDriveCommercial'):
        root = os.environ.get(name)
        if root and (path + os.sep).startswith(os.path.normcase(os.path.abspath(root)).rstrip(os.sep) + os.sep):
            return True
    return any(part.lower() == 'onedrive' or part.lower().startswith('onedrive - ')
               for part in Path(os.path.abspath(str(folder))).parts)


def check_onedrive(ctx):
    """OWL's user folder (saves, options, shader caches) inside OneDrive: nothing when it is not."""
    if not in_onedrive(ctx.core.USER_DIR):
        return None
    return ctx.check('onedrive', WARN, ctx.t('onedrive_warn'), ctx.t('onedrive_fix'), 'open_folder')


def free_space(folder):
    path = Path(folder)
    while not path.exists() and path != path.parent:
        path = path.parent
    return shutil.disk_usage(path).free


def check_paths(ctx):
    """The shader cache and saves folders the player chose (kzsf_paths): a missing drive is a problem for the saves
    (the game would show the default folder's older saves), a warning for the cache."""
    core, kp = ctx.core, ctx.core.kzsf_paths
    info = kp.report_lines(core, ctx.settings)
    if 'save' in core.PATHS_FALLBACK:
        return ctx.check('paths', PROBLEM, ' '.join(info['fallback']), ctx.t('paths_fix'))
    if info['fallback'] or info['unfinished']:
        return ctx.check('paths', WARN, ' '.join(info['fallback'] + [info['unfinished']]).strip(), ctx.t('paths_fix'))
    if any(info['custom'].values()):
        return ctx.check('paths', OK, kp.tr(core, 'health_ok_custom', cache=info['cache'], save=info['save']))
    return ctx.check('paths', OK, kp.tr(core, 'health_ok_default'))


def check_disk(ctx):
    core = ctx.core
    free = free_space(core.USER_DIR)
    text = core.human_size(free)
    if free < DISK_MINIMUM:
        return ctx.check('disk', PROBLEM, ctx.t('disk_full', free=text), ctx.t('disk_fix'), 'open_folder')
    # The cache already there does not need room again.
    if free < CACHE_SIZE and free + sum(core.folder_size(p) for p in core.cache_paths()) < CACHE_SIZE:
        return ctx.check('disk', WARN, ctx.t('disk_low', free=text), ctx.t('disk_fix'), 'open_folder')
    return ctx.check('disk', OK, ctx.t('disk_ok', free=text))


# The shader warm-up's rule in the game (gpu/shadps4 .../vk_warmup_files.h LowCommitMiB / KeepCommitMiB /
# KeepRamMiB), read once at game start from the whole system's free commit (RAM + page file - what is committed):
# under 12000 MiB no warm-up, 12000..14000 the warm-up fills the driver cache but keeps nothing alive, above
# 14000 (and more than 2500 MiB of free RAM) the old behaviour. Keep these numbers in step with the game.
WARMUP_SKIP_MB, WARMUP_KEEP_MB, WARMUP_KEEP_RAM_MB = 12000, 14000, 2500
# The game decides after its own start-up, when it has already taken about 3.2 GB of private memory (game.log
# "Warm-up memory at the start: private 3192 MiB" on the RTX 4090 PC): the launcher's snapshot, taken before
# the game runs, is that much too optimistic (owl-tools/research/AUDIT-1.3.md, E2).
GAME_START_PRIVATE_MB = 3300


def warmup_mode(commit_free, ram_free=None):
    """'skip' | 'light' | 'keep': what the game's shader warm-up will do with this much free commit (MiB).
    ram_free None (not known): only the commit counts."""
    if commit_free < WARMUP_SKIP_MB:
        return 'skip'
    if commit_free > WARMUP_KEEP_MB and (ram_free is None or ram_free > WARMUP_KEEP_RAM_MB):
        return 'keep'
    return 'light'


def warmup_state(core):
    """(mode, free GB) now, or None when the memory cannot be read (not Windows). A snapshot: the game checks
    again when it starts. The mode counts what will be left once the game itself has started
    (GAME_START_PRIVATE_MB); the GB shown is the free memory now, as Task Manager shows it."""
    import guest_memory
    status = guest_memory.memory_status()
    if not status:
        return None
    ram_free = status.get('ram_free')
    at_warmup = max(status['commit_free'] - GAME_START_PRIVATE_MB, 0)
    if ram_free is not None:
        ram_free = max(ram_free - GAME_START_PRIVATE_MB, 0)
    return warmup_mode(at_warmup, ram_free), round(status['commit_free'] / 1024, 1)


def warmup_note(core):
    """The text for the launcher page near Play: '' when the memory is fine or unknown."""
    state = warmup_state(core)
    if not state or state[0] == 'keep':
        return ''
    return tr(core, 'warmup_' + state[0], free=state[1])


def check_warmup(ctx):
    """Free memory low enough that the game's shader warm-up runs lighter or not at all. Nothing when fine.
    No promise about smoothness, and it never stops the game."""
    state = warmup_state(ctx.core)
    if not state or state[0] == 'keep':
        return None
    return ctx.check('warmup', WARN, ctx.t('warmup_' + state[0], free=state[1]), ctx.t('warmup_fix'))


def check_memory(ctx):
    """Free commit (RAM + page file) against the guest memory pool: a warning, never a problem (the
    page file may still grow in time). Issue #5: error 1450 on a PC with the default pool."""
    import guest_memory
    status = guest_memory.memory_status()
    if not status:
        return None
    env = os.environ
    dmem, stream = env.get('GOW3_DMEM_MB'), env.get('GOW3_STREAM_MEMORY', 'cached')
    drive = guest_memory.system_drive_free_mb()
    problem = guest_memory.commit_problem(dmem, status['commit_free'], drive, stream)
    free_gb = round(status['commit_free'] / 1024, 1)
    if not problem:
        return ctx.check('memory', OK, ctx.t('memory_ok', free=free_gb))
    kind, n = problem
    need_gb = round(n['needed'] / 1024, 1)
    if kind == 'drive':
        return ctx.check('memory', WARN, ctx.t('memory_drive', free=free_gb, need=need_gb,
                                               drive=round(n['drive'] / 1024, 1)), ctx.t('memory_drive_fix'))
    return ctx.check('memory', WARN, ctx.t('memory_low', free=free_gb, need=need_gb), ctx.t('memory_fix'))


# ---------------------------------------------------------------------------------------------
# Graphics card (Vulkan, through ctypes: no extra dependency).

def api_text(version):
    return f'{(version >> 22) & 0x7f}.{(version >> 12) & 0x3ff}.{version & 0xfff}'


def driver_text(vendor, version):
    if vendor == 0x10de:  # NVIDIA
        return f'{version >> 22}.{(version >> 14) & 0xff:02d}'
    if vendor == 0x8086 and os.name == 'nt':  # Intel: the Windows driver's last two numbers
        return f'{version >> 14}.{version & 0x3fff}'
    return api_text(version)


def device_budget(vk, handle, memory, available):
    """Bytes of device-local memory this program may use now (VK_EXT_memory_budget: the heaps' budget
    after the desktop's and other programs' share), the sum over the device-local heaps; 0 when the
    driver does not report it. `memory` is the VkPhysicalDeviceMemoryProperties already read."""
    if not available:
        return 0
    try:
        u32, pointer = ctypes.c_uint32, ctypes.c_void_p
        # VkPhysicalDeviceMemoryBudgetPropertiesEXT: sType, pNext, heapBudget[16], heapUsage[16] (u64)
        budget = ctypes.create_string_buffer(16 + 16 * 8 * 2)
        u32.from_buffer(budget, 0).value = 1000237000
        # VkPhysicalDeviceMemoryProperties2: sType, pNext, VkPhysicalDeviceMemoryProperties (520 bytes)
        props = ctypes.create_string_buffer(16 + 520 + 8)
        u32.from_buffer(props, 0).value = 1000059006
        pointer.from_buffer(props, 8).value = ctypes.addressof(budget)
        vk.vkGetPhysicalDeviceMemoryProperties2.argtypes = [pointer, pointer]
        vk.vkGetPhysicalDeviceMemoryProperties2.restype = None
        vk.vkGetPhysicalDeviceMemoryProperties2(handle, props)
        total = 0
        for i in range(min(u32.from_buffer(memory, 260).value, 16)):
            if u32.from_buffer(memory, 264 + 16 * i + 8).value & 1:  # DEVICE_LOCAL
                total += ctypes.c_uint64.from_buffer(budget, 16 + 8 * i).value
        return total
    except (AttributeError, OSError, ValueError):
        return 0


def query_vulkan():
    """{'error': '' | 'no_loader' | 'no_driver', 'devices': [{name, type, api, vendor, driver, vram_mb,
    budget_mb, missing}]}. vram_mb is the biggest device-local heap, budget_mb the device-local budget now
    (VK_EXT_memory_budget, 0 without it). Runs in the probe process: loading drivers and layers can crash."""
    try:
        vk = ctypes.WinDLL('vulkan-1.dll') if os.name == 'nt' else ctypes.CDLL('libvulkan.so.1')
    except OSError:
        return {'error': 'no_loader', 'devices': []}
    u32, pointer = ctypes.c_uint32, ctypes.c_void_p

    class AppInfo(ctypes.Structure):
        _fields_ = [('sType', u32), ('pNext', pointer), ('pApplicationName', ctypes.c_char_p),
                    ('applicationVersion', u32), ('pEngineName', ctypes.c_char_p), ('engineVersion', u32),
                    ('apiVersion', u32)]

    class InstanceInfo(ctypes.Structure):
        _fields_ = [('sType', u32), ('pNext', pointer), ('flags', u32), ('pApplicationInfo', ctypes.POINTER(AppInfo)),
                    ('enabledLayerCount', u32), ('ppEnabledLayerNames', pointer), ('enabledExtensionCount', u32),
                    ('ppEnabledExtensionNames', pointer)]

    vk.vkCreateInstance.argtypes = [ctypes.POINTER(InstanceInfo), pointer, ctypes.POINTER(pointer)]
    vk.vkDestroyInstance.argtypes = [pointer, pointer]
    vk.vkEnumeratePhysicalDevices.argtypes = [pointer, ctypes.POINTER(u32), ctypes.POINTER(pointer)]
    vk.vkGetPhysicalDeviceProperties.argtypes = [pointer, pointer]
    vk.vkGetPhysicalDeviceProperties.restype = None
    vk.vkGetPhysicalDeviceMemoryProperties.argtypes = [pointer, pointer]
    vk.vkGetPhysicalDeviceMemoryProperties.restype = None
    vk.vkEnumerateDeviceExtensionProperties.argtypes = [pointer, ctypes.c_char_p, ctypes.POINTER(u32), pointer]

    app = AppInfo(0, None, b'OWL setup check', 1, None, 0, (1 << 22) | (3 << 12))
    info = InstanceInfo(1, None, 0, ctypes.pointer(app), 0, None, 0, None)
    instance = pointer()
    if vk.vkCreateInstance(ctypes.byref(info), None, ctypes.byref(instance)) != 0:
        return {'error': 'no_driver', 'devices': []}
    devices = []
    try:
        count = u32()
        vk.vkEnumeratePhysicalDevices(instance, ctypes.byref(count), None)
        handles = (pointer * count.value)()
        vk.vkEnumeratePhysicalDevices(instance, ctypes.byref(count), handles)
        for handle in handles[:count.value]:
            props = ctypes.create_string_buffer(4096)  # VkPhysicalDeviceProperties (824 bytes)
            vk.vkGetPhysicalDeviceProperties(handle, props)
            api, driver, vendor, _, kind = (u32 * 5).from_buffer(props)
            name = props.raw[20:276].split(b'\0')[0].decode('utf-8', 'replace')
            memory = ctypes.create_string_buffer(1024)  # VkPhysicalDeviceMemoryProperties (520 bytes)
            vk.vkGetPhysicalDeviceMemoryProperties(handle, memory)
            vram = 0
            for i in range(min(u32.from_buffer(memory, 260).value, 16)):
                heap = 264 + 16 * i
                if u32.from_buffer(memory, heap + 8).value & 1:  # DEVICE_LOCAL
                    vram = max(vram, ctypes.c_uint64.from_buffer(memory, heap).value)
            amount = u32()
            vk.vkEnumerateDeviceExtensionProperties(handle, None, ctypes.byref(amount), None)
            table = ctypes.create_string_buffer(260 * amount.value + 1)  # VkExtensionProperties
            vk.vkEnumerateDeviceExtensionProperties(handle, None, ctypes.byref(amount), table)
            extensions = {table.raw[260 * i:260 * i + 256].split(b'\0')[0].decode('ascii', 'replace')
                          for i in range(amount.value)}
            budget = device_budget(vk, handle, memory, 'VK_EXT_memory_budget' in extensions)
            devices.append({'name': name, 'type': kind, 'api': api, 'vendor': vendor, 'driver': driver,
                            'vram_mb': vram >> 20, 'budget_mb': budget >> 20,
                            'missing': [e for e in REQUIRED_EXTENSIONS if e not in extensions]})
    finally:
        vk.vkDestroyInstance(instance, None)
    return {'error': '', 'devices': fake_devices(devices)}


def fake_devices(devices):
    """KZSF_FAKE_GPU='name|type|MB|budget MB' (type 2 discrete, 1 integrated; budget optional; several cards
    separated by ';'): pretend this PC has these cards, to see the launcher's video memory options on a card that
    is not here (tests, screenshots). Unset: the real cards."""
    text = os.environ.get('KZSF_FAKE_GPU', '').strip()
    if not text:
        return devices
    fake = []
    for entry in text.split(';'):
        try:
            name, kind, mb, *rest = [part.strip() for part in entry.split('|')]
            fake.append({'name': name, 'type': int(kind), 'api': (1 << 22) | (3 << 12) | 280, 'vendor': 0x10de,
                         'driver': 0, 'vram_mb': int(mb), 'budget_mb': int(rest[0]) if rest and rest[0] else 0,
                         'missing': []})
        except ValueError:
            return devices
    return fake


def probe_main(args):
    """--gpu-probe <file>: query_vulkan() as JSON in that file."""
    if len(args) != 1:
        return 2
    Path(args[0]).write_text(json.dumps(query_vulkan()), encoding='utf-8')
    return 0


def run_probe(core):
    handle, name = tempfile.mkstemp(prefix='owl-gpu-', suffix='.json')
    os.close(handle)
    command = ([sys.executable] if core.FROZEN else [sys.executable, str(Path(__file__).resolve())])
    try:
        result = subprocess.run(command + ['--gpu-probe', name], timeout=30, stdin=subprocess.DEVNULL,
                                capture_output=True, creationflags=core.NO_WINDOW)
        if result.returncode != 0:
            return {'error': 'crash', 'devices': []}
        return json.loads(Path(name).read_text(encoding='utf-8'))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return {'error': 'unknown', 'message': type(error).__name__, 'devices': []}
    finally:
        try:
            os.remove(name)
        except OSError:
            pass


_probe_lock = threading.Lock()
_probe_result = None


def gpu_info(core, fresh=False):
    """The probe's answer, asked once per launcher run (fresh: again, after a driver update)."""
    global _probe_result
    with _probe_lock:
        if _probe_result is None or fresh:
            _probe_result = run_probe(core)
        return _probe_result


def prefetch(core):
    """Asks in the background, so PLAY does not wait for it. The thread (join it to wait for the answer)."""
    thread = threading.Thread(target=gpu_info, args=(core,), daemon=True)
    thread.start()
    return thread


def probe_result():
    """The probe's answer if it already came, else None (never waits)."""
    return _probe_result


def game_gpu(devices):
    """The device the game picks by itself (vk_instance.cpp): Vulkan 1.3, discrete, not software, most
    memory."""
    target = (1 << 22) | (3 << 12)
    return max(devices, key=lambda d: (d['api'] >= target, d['type'] == 2, d['type'] != 4, d['vram_mb']),
               default=None)


def check_gpu(ctx):
    probe = ctx.gpu()
    error = probe.get('error')
    if error in ('no_loader', 'no_driver'):
        return ctx.check('gpu', PROBLEM, ctx.t('gpu_' + error), ctx.t('gpu_fix'))
    if error == 'crash':
        return ctx.check('gpu', PROBLEM, ctx.t('gpu_crash'), ctx.t('gpu_fix_crash'))
    if error:
        return ctx.check('gpu', WARN, ctx.t('gpu_unknown', error=probe.get('message', error)))
    device = game_gpu(probe['devices'])
    if device is None:
        return ctx.check('gpu', PROBLEM, ctx.t('gpu_no_driver'), ctx.t('gpu_fix'))
    values = {'name': device['name'], 'api': api_text(device['api']),
              'driver': driver_text(device['vendor'], device['driver'])}
    action = 'gpu_driver' if device['vendor'] in DRIVER_URLS else ''
    if device['type'] == 4:
        return ctx.check('gpu', PROBLEM, ctx.t('gpu_software', **values), ctx.t('gpu_fix'))
    if device['api'] < (1 << 22) | (3 << 12):
        return ctx.check('gpu', PROBLEM, ctx.t('gpu_old_api', **values), ctx.t('gpu_fix_old'), action)
    if device['missing']:
        return ctx.check('gpu', PROBLEM, ctx.t('gpu_extensions', missing=', '.join(device['missing']), **values),
                         ctx.t('gpu_fix_old'), action)
    if device['type'] == 1:
        return ctx.check('gpu', WARN, ctx.t('gpu_integrated', **values), ctx.t('gpu_fix_integrated'), action)
    return ctx.check('gpu', OK, ctx.t('gpu_ok', **values))


def active_texture_pack(core):
    """(folder name, preset or '') of the texture pack the game loads; ('', '') when none."""
    from graphics_options import read_ini
    try:
        index = int(float(read_ini(core.SETTINGS_FILE).get('texture_pack', '0')))
    except (OSError, ValueError):
        return '', ''
    root = Path(core.USER_DIR) / 'texpack'
    names = sorted(p.name for p in root.iterdir() if (p / 'index.txt').exists()) if root.is_dir() else []
    if not 0 < index <= len(names):
        return '', ''
    name = names[index - 1]
    return name, next((k for k, v in core.kzsf_texpack.PACK_NAMES.items() if v == name), '')


def chosen_vram_options(ctx):
    """[(group, value)] of the video memory limited options the player has chosen."""
    chosen = [('render_resolution', ctx.graphics.get('render_resolution', 'native')),
              ('res_method', ctx.settings.get('res_method', 'upscale')),
              ('frame_gen', ctx.settings.get('frame_gen', 'off'))]
    if ctx.settings.get('frame_gen') == 'dlss':
        chosen.append(('frame_gen_multiplier', str(ctx.settings.get('frame_gen_multiplier', '2'))))
    return chosen


def check_vram(ctx):
    core = ctx.core
    devices = ctx.gpu().get('devices', [])
    info = kzsf_vram.detect(devices, core.graphics_card())
    mb, source = kzsf_vram.budget_mb(ctx.graphics.get('vram_budget', 'auto'), info)
    if mb is None:
        if info['kind'] == 'integrated':  # shared memory (Steam Deck, laptop APU): only a warning, nothing greyed out
            return ctx.check('vram', WARN, ctx.t('vram_shared', name=info['name'] or '?',
                                                 gb=kzsf_vram.gb_text(info['shared_mb'] or 8192)),
                             ctx.t('vram_shared_fix'))
        return None
    name = info['name']
    gb = round(mb / 1024)
    if mb < MIN_VRAM_MB:
        return ctx.check('vram', WARN, ctx.t('vram_low', gb=gb), ctx.t('vram_low_fix'))
    pack, preset = active_texture_pack(core)
    if mb < PACK_VRAM_MB.get(preset, 0):
        return ctx.check('vram', WARN, ctx.t('vram_pack', gb=gb, pack=pack, need=round(PACK_VRAM_MB[preset] / 1024)),
                         ctx.t('vram_pack_fix'), 'texture_pack_off')
    order = ('low', 'medium', 'high', 'ultra')
    chosen = ctx.settings.get('graphics_preset')
    suggested = core.auto_preset((name, mb))[0]
    if chosen in order and order.index(chosen) > order.index(suggested):
        labels = dict(zip(core.GRAPHICS_PRESETS, core.TEXTS[core.LANG]['gp_labels']))
        return ctx.check('vram', WARN, ctx.t('vram_preset', gb=gb, preset=labels[chosen], auto=labels[suggested]),
                         ctx.t('vram_preset_fix'), 'apply_auto_preset')
    resolution = ctx.graphics.get('render_resolution')
    if resolution in ('1800p', '4K') and mb < BIG_OUTPUT_VRAM_MB and ctx.settings.get('ultrawide', 'off') == 'off':
        return ctx.check('vram', WARN, ctx.t('vram_resolution', gb=gb, res=resolution), ctx.t('vram_resolution_fix'))
    # The other greyed-out options (resolution below 1800p, upscaler, frame generation) the player kept.
    table = kzsf_vram.load_table()
    names = []
    for group, value in chosen_vram_options(ctx):
        state = kzsf_vram.option_state(group, value, mb, source, core.LANG, False, table)
        if state['off']:
            names.append(f"{value} ({state['short']})")
    if names:
        return ctx.check('vram', WARN, ctx.t('vram_options', gb=gb, names=', '.join(names)), ctx.t('vram_options_fix'))
    tier = kzsf_vram.summary(info, ctx.graphics.get('vram_budget', 'auto'), core.LANG)['tier']
    if tier:
        override = bool(ctx.settings.get('vram_override'))
        limits = ctx.t('vram_tier_override' if override else 'vram_tier_greyed' if any(
            kzsf_vram.option_state(g, v, mb, source, core.LANG, False, table)['off']
            for g, entries in table['options'].items() for v in entries) else 'vram_tier_free')
        return ctx.check('vram', OK, ctx.t('vram_tier', gb=kzsf_vram.gb_text(mb),
                                           chosen=ctx.t('vram_tier_chosen') if source == 'chosen' else '', tier=tier,
                                           limits=limits))
    return ctx.check('vram', OK, ctx.t('vram_ok', gb=gb))


def check_fsr(ctx):
    """Radeon RX 5000/6000 with FSR 3.1 upscaling or frame generation: the game loses the card there
    (Lesca's v0.8.1, "device lost", code 23)."""
    device = game_gpu(ctx.gpu().get('devices', []))
    if device is None or not ctx.core.is_radeon_rdna12(device['name']):
        return None
    upscaling, frame_gen = ctx.core.fsr3_in_use(ctx.settings, ctx.graphics)
    if upscaling or frame_gen:
        key = 'fsr_both' if upscaling and frame_gen else 'fsr_upscale' if upscaling else 'fsr_framegen'
        return ctx.check('fsr', WARN, ctx.t(key, gpu=device['name']), ctx.t('fsr_fix'), 'native_render')
    return ctx.check('fsr', OK, ctx.t('fsr_ok', gpu=device['name']))


# ---------------------------------------------------------------------------------------------
# The launcher, overlays, processor.

def check_webview(ctx):
    if os.name != 'nt':
        return None
    import kzsf_web
    version = kzsf_web.webview2_version()
    if not version:
        return ctx.check('webview', WARN, ctx.t('webview_missing'), ctx.t('webview_missing_fix'), 'webview2')
    return ctx.check('webview', OK, ctx.t('webview_ok', ver=version))


def implicit_layers():
    """The manifest paths of the Vulkan layers programs registered for every game, the enabled ones."""
    try:
        import winreg
    except ImportError:
        return []
    found = []
    for hive in (winreg.HKEY_LOCAL_MACHINE, winreg.HKEY_CURRENT_USER):
        try:
            with winreg.OpenKey(hive, r'SOFTWARE\Khronos\Vulkan\ImplicitLayers') as key:
                for i in range(winreg.QueryInfoKey(key)[1]):
                    name, value, _ = winreg.EnumValue(key, i)
                    if value == 0:  # 0: enabled
                        found.append(name)
        except OSError:
            pass
    return found


def suspect_layers(paths):
    names = []
    for path in paths:
        low = path.lower()
        for mark, name in SUSPECT_LAYERS:
            if mark in low and name not in names:
                names.append(name)
    return names


def check_layers(ctx):
    if os.name != 'nt':
        return None
    paths = implicit_layers()
    names = suspect_layers(paths)
    if names:
        return ctx.check('layers', WARN, ctx.t('layers_found', names=', '.join(names)), ctx.t('layers_fix'))
    if any(RESHADE_LAYER in path.lower() for path in paths):
        return ctx.check('layers', OK, ctx.t('layers_none'), ctx.t('layers_reshade'))
    return ctx.check('layers', OK, ctx.t('layers_none'))



def is_hybrid_cpu():
    """Whether Windows reports cores of different efficiency classes."""
    if os.name != 'nt':
        return False
    kernel32 = ctypes.WinDLL('kernel32')
    query = kernel32.GetSystemCpuSetInformation
    query.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.c_void_p,
                      ctypes.c_ulong]
    needed = ctypes.c_ulong()
    query(None, 0, ctypes.byref(needed), None, 0)
    buffer = ctypes.create_string_buffer(needed.value or 1)
    if not query(buffer, needed.value, ctypes.byref(needed), None, 0):
        return False
    classes, offset = set(), 0
    while offset + 20 <= needed.value:
        size = ctypes.c_uint32.from_buffer(buffer, offset).value
        if not size:
            break
        classes.add(buffer.raw[offset + 18])  # SYSTEM_CPU_SET_INFORMATION.CpuSet.EfficiencyClass
        offset += size
    return len(classes) > 1


def cpu_info():
    """{'name', 'cores', 'threads'} of this PC's processor (Windows: the registry's ProcessorNameString and
    GetLogicalProcessorInformationEx); fields it cannot read are '' / 0. Never raises."""
    info = {'name': '', 'cores': 0, 'threads': os.cpu_count() or 0}
    if os.name != 'nt':
        return info
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'HARDWARE\DESCRIPTION\System\CentralProcessor\0') as key:
            info['name'] = ' '.join(str(winreg.QueryValueEx(key, 'ProcessorNameString')[0]).split())
    except (OSError, ImportError, ValueError):
        pass
    try:
        kernel32 = ctypes.WinDLL('kernel32')
        query = kernel32.GetLogicalProcessorInformationEx
        query.argtypes = [ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_ulong)]
        needed = ctypes.c_ulong()
        query(0, None, ctypes.byref(needed))  # RelationProcessorCore
        buffer = ctypes.create_string_buffer(needed.value or 1)
        if query(0, buffer, ctypes.byref(needed)):
            cores, threads, offset = 0, 0, 0
            while offset + 8 <= needed.value:
                size = ctypes.c_uint32.from_buffer(buffer, offset + 4).value
                if not size:
                    break
                groups = ctypes.c_uint16.from_buffer(buffer, offset + 8 + 22).value  # PROCESSOR_RELATIONSHIP.GroupCount
                for g in range(groups):
                    mask = ctypes.c_uint64.from_buffer(buffer, offset + 8 + 24 + 16 * g).value  # GROUP_AFFINITY.Mask
                    threads += bin(mask).count('1')
                cores += 1
                offset += size
            if cores:
                info['cores'], info['threads'] = cores, threads
    except (OSError, AttributeError, ValueError, TypeError):
        pass
    return info


def cpu_line(core, info=None, memory=None):
    """The one 'CPU' line of the report: model, cores / threads, RAM and free commit (what is unknown is left out)."""
    info = cpu_info() if info is None else info
    if memory is None:
        try:
            import guest_memory
            memory = guest_memory.memory_status()
        except Exception:  # noqa: BLE001
            memory = None
    parts = [info.get('name') or '?']
    if info.get('cores') and info.get('threads'):
        parts.append(tr(core, 'cpu_counts', cores=info['cores'], threads=info['threads']))
    elif info.get('threads'):
        parts.append(tr(core, 'cpu_threads', threads=info['threads']))
    if memory:
        parts.append(tr(core, 'cpu_memory', ram=round(memory['ram'] / 1024, 1), free=round(memory['commit_free'] / 1024, 1)))
    return ', '.join(parts)


def check_cpu_info(ctx):
    """The processor and memory, as information (what players paste into issues)."""
    return ctx.check('cpuinfo', OK, cpu_line(ctx.core))


def check_cpu(ctx):
    if is_hybrid_cpu():
        return ctx.check('cpu', OK, ctx.t('cpu_hybrid'))
    return None


# ---------------------------------------------------------------------------------------------
# Running them.

CHECKS = (check_version, check_files, check_lang, check_langs, check_savedlang, check_hooks, check_update_copy,
          check_dlc, check_dlcldr, check_path_length, check_names,
          check_writable, check_onedrive, check_gpu, check_vram, check_fsr, check_disk, check_paths, check_memory, check_warmup, check_webview, check_layers, check_cpu, check_cpu_info)
# The ones that can answer 'problem': the quiet pass before PLAY.
PROBLEM_CHECKS = (check_version, check_files, check_update_copy, check_writable, check_gpu, check_disk)
# play_warning also runs this one: its warning (never a problem) is shown before PLAY, once, and PLAY still works.
PLAY_CHECKS = PROBLEM_CHECKS + (check_paths, check_memory)


def run_checks(context, checks=CHECKS):
    """The results, problems first. A check that fails says so and the others still run."""
    results = []
    for check in checks:
        try:
            result = check(context)
        except Exception as error:  # noqa: BLE001
            cid = {check_update_copy: 'update', check_path_length: 'pathlen', check_writable: 'write'}.get(
                check, check.__name__[len('check_'):])
            result = context.check(cid, WARN, context.t('failed', error=f'{type(error).__name__}: {error}'))
        if result is not None:
            results.append(result)
    return sorted(results, key=lambda r: SEVERITY[r.status])


def view(core, results):
    """The results as the windows show them."""
    problems = sum(r.status == PROBLEM for r in results)
    warnings = sum(r.status == WARN for r in results)
    return {'level': PROBLEM if problems else WARN if warnings else OK,
            'summary': tr(core, 'summary', problems=problems, warnings=warnings) if problems or warnings
            else tr(core, 'all_ok'),
            'items': [{**r._asdict(), 'status_label': tr(core, 'status_' + r.status)} for r in results]}


def texts(core):
    """The page's own words."""
    keys = ('nav', 'tab', 'again', 'running', 'fix_label', 'play_anyway', 'open_check')
    return {'health_' + key: tr(core, key) for key in keys}


def check_all(core, settings, graphics, ui):
    """The whole page: the graphics card is asked again (the player may have just fixed it)."""
    return view(core, run_checks(Context(core, settings, graphics, ui, gpu_info(core, fresh=True))))


def report_text(core, settings=None, graphics=None):
    """The whole check as plain text, for a bug report: no window, nothing started but the graphics
    card probe, and it never raises. In core.LANG; the user's home folder reads %USERPROFILE%."""
    try:
        settings = core.load_launcher() if settings is None else settings
        graphics = core.load_graphics() if graphics is None else graphics
        shown = view(core, run_checks(Context(core, settings, graphics, 'web')))
        lines = [f"OWL {core.OWL_VERSION} · {tr(core, 'nav')}: {shown['summary']}"]
        for item in shown['items']:
            lines.append(f"[{item['status'].upper()}] {item['title']}: {item['detail']}")
            if item['fix']:
                lines.append(f"    {tr(core, 'fix_label')} {item['fix']}")
        text = '\n'.join(lines) + '\n'
        home = str(Path.home())
        for form in (home, home.replace('\\', '/')):
            text = text.replace(form, '%USERPROFILE%')
        return text
    except Exception as error:  # noqa: BLE001  (the report goes out without it)
        return f'Setup check failed: {type(error).__name__}\n'


def play_warning(core, settings, graphics, ui):
    """The text to show before the game starts, or '': only for problems not shown before (each is
    remembered in launcher.json until it goes away). Never stops PLAY from working."""
    try:
        results = run_checks(Context(core, settings, graphics, ui), PLAY_CHECKS)
        problems = [r for r in results if r.status == PROBLEM or (r.id in ('memory', 'paths') and r.status == WARN)]
        keys = sorted(f"{r.id}|{settings.get('game_dir', '')}" for r in problems)
        seen = settings.get('health_seen') or []
        if keys != seen:
            settings['health_seen'] = keys
            core.save_launcher(settings)
        if set(keys) <= set(seen):
            return ''
        return tr(core, 'play_warning', items='\n'.join(f'• {r.title}: {r.detail}' for r in problems))
    except Exception:  # noqa: BLE001
        import traceback
        traceback.print_exc()
        return ''


def perform(core, action, settings, graphics):
    """The buttons that need no folder picker. Changes settings and graphics in place."""
    if action == 'apply_auto_preset':
        values, _ = core.apply_preset('auto', settings)
        settings['graphics_preset'] = 'auto'
        core.save_launcher(settings)
        graphics.update(values)
        core.save_graphics(values)
    elif action == 'native_render':
        settings['upscale_quality'] = 'native'
        settings['frame_gen'] = 'off'
        core.save_launcher(settings)
        graphics['render_resolution'] = 'native'
        core.save_graphics({'render_resolution': 'native'})
    elif action == 'texture_pack_off':
        core.save_graphics({'texture_pack': '0'})
    elif action == 'open_folder':
        core.open_folder(core.PORT_DIR)
    elif action == 'webview2':
        webbrowser.open(WEBVIEW2_URL)
    elif action == 'gpu_driver':
        device = game_gpu(gpu_info(core).get('devices', []))
        url = DRIVER_URLS.get(device['vendor']) if device else None
        if url:
            webbrowser.open(url)


if __name__ == '__main__':
    if sys.argv[1:2] == ['--gpu-probe']:
        sys.exit(probe_main(sys.argv[2:]))
    print(__doc__)
