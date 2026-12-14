"""The "DLC folders" setting of both launcher windows: the chosen folders and the add-ons in them
(scripts/dlc_scan.py, which reads them and nothing else). The game gets the folders in
KZSF_DLC_DIRS; the setting is a plain list of folder paths ('dlc_dirs' in launcher.json)."""
from collections import Counter
import os
from pathlib import Path

TEXTS = {
    'es': {
        'dlc_folders': 'Carpetas de DLC',
        'dlc_folders_help': 'Las carpetas con tus DLC extraídos (cada uno con su sce_sys/param.sfo). Se leen desde '
                            'donde están: no se copia ni se cambia nada, tampoco en la carpeta del juego.',
        'dlc_add': 'Agregar carpeta',
        'dlc_remove': 'Quitar',
        'dlc_found': '{n} DLC: {maps} packs de mapas, {coop} co-op, {unlock} desbloqueos',
        'dlc_none': 'No se encontró ningún DLC de este juego en esas carpetas.',
        'dlc_kind_map': 'Mapas',
        'dlc_kind_coop': 'Co-op',
        'dlc_kind_unlock': 'Desbloqueo',
        'dlc_bad_path': 'La ruta de esa carpeta tiene un ";": renombrala.',
    },
    'en': {
        'dlc_folders': 'DLC folders',
        'dlc_folders_help': 'The folders with your extracted add-ons (each with its sce_sys/param.sfo). They are '
                            'read where they are: nothing is copied or changed, in the game folder either.',
        'dlc_add': 'Add folder',
        'dlc_remove': 'Remove',
        'dlc_found': '{n} add-ons: {maps} map packs, {coop} co-op, {unlock} unlocks',
        'dlc_none': 'No add-on of this game found in those folders.',
        'dlc_kind_map': 'Maps',
        'dlc_kind_coop': 'Co-op',
        'dlc_kind_unlock': 'Unlock',
        'dlc_bad_path': 'That folder path has a ";" in it: rename it.',
    },
}


def folders(settings):
    value = settings.get('dlc_dirs')
    return [str(folder) for folder in value if str(folder).strip()] if isinstance(value, list) else []


def add_folder(settings, folder):
    """False when the path cannot be passed to the game (it holds the list separator)."""
    folder = str(Path(folder))
    if os.pathsep in folder:
        return False
    if folder not in folders(settings):
        settings['dlc_dirs'] = folders(settings) + [folder]
    return True


def remove_folder(settings, folder):
    settings['dlc_dirs'] = [other for other in folders(settings) if other != folder]


def environment(settings, env):
    """The game's environment: the folders, when any is chosen."""
    if chosen := folders(settings):
        env['KZSF_DLC_DIRS'] = os.pathsep.join(chosen)


def view(core, settings):
    """What both windows show: the folders, a summary, [kind, name] of each add-on and what was left out."""
    result = {'folders': folders(settings), 'summary': '', 'addons': [], 'problems': []}
    if not result['folders']:
        return result
    import dlc_scan
    game = settings.get('game_dir')
    sfo = core.read_sfo(Path(game) / 'sce_sys' / 'param.sfo') if game else None
    addons, result['problems'] = dlc_scan.scan(result['folders'], sfo)
    kinds = Counter(addon.kind for addon in addons)
    result['summary'] = (core.tr('dlc_found', n=len(addons), maps=kinds['map'], coop=kinds['coop'],
                                 unlock=kinds['unlock']) if addons else core.tr('dlc_none'))
    result['addons'] = [[core.tr(f'dlc_kind_{addon.kind}'), addon.title] for addon in addons]
    return result


def tk_section(window, core, parent):
    """Draws the setting into parent (the classic window's game tab); redraws on every change."""
    for child in parent.winfo_children():
        child.destroy()
    tk, px, settings = window.tk, window.px, window.settings

    def changed():
        core.save_launcher(settings)
        tk_section(window, core, parent)

    def add():
        folder = window.filedialog.askdirectory(title=core.tr('dlc_folders'), parent=window.root)
        if not folder:
            return
        if add_folder(settings, folder):
            changed()
        else:
            window.messagebox.showwarning('Killzone Shadow Fall', core.tr('dlc_bad_path'), parent=window.root)

    def remove(folder):
        remove_folder(settings, folder)
        changed()

    found = view(core, settings)
    window.heading(parent, core.tr('dlc_folders'), pady=(16, 6))
    for folder in found['folders']:
        row = tk.Frame(parent, bg=core.PANEL)
        row.pack(fill='x', pady=(0, px(4)))
        tk.Label(row, text=folder, bg=core.FIELD, fg=core.TEXT, anchor='w', font=window.font(10), padx=px(10),
                 pady=px(7)).pack(side='left', fill='x', expand=True)
        window.button(row, core.tr('dlc_remove'), lambda f=folder: remove(f)).pack(side='left', padx=(px(8), 0))
    window.button(parent, core.tr('dlc_add'), add).pack(anchor='w')
    window.note(parent, core.tr('dlc_folders_help'))
    if found['summary']:
        window.note(parent, found['summary'], color=core.OK if found['addons'] else core.WARN)
    for kind in dict.fromkeys(kind for kind, _ in found['addons']):
        window.note(parent, f"{kind}: {', '.join(name for k, name in found['addons'] if k == kind)}")
    for line in found['problems']:
        window.note(parent, line, color=core.WARN)
