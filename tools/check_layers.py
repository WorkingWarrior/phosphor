#!/usr/bin/env python3
"""Include-direction check for the layered firmware (architecture/gui-lvgl/02-target-architecture.md section 2).

Each file under firmware/src/{hal,core,app,model,ui} and firmware/main belongs to a layer by its path. Its
#include lines (resolved against the including file, then firmware/src) must point only where the rules table of
02 section 2 allows. Files outside these layers (the legacy board code in firmware/src/boards, firmware/src/drivers,
ExternLib) are not checked: they are counted as unlayered until stages 2 to 5 move them.

Also the theme rule of 02 section 4.9 (the stage 5 gate): ui/screens and ui/components read the theme they are given
and its looks; they never ask which theme is on (theme::current(), theme::currentId(), theme ids or keys).

Prints every violation. --strict exits 1 on a violation: build.sh and CI run it so (GUI refactor stage 5); without
it, it exits 0 (report only).

  python3 tools/check_layers.py [--strict] [--root DIR]
"""
import argparse, pathlib, re, sys

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)
THEME_ID_RE = re.compile(r'\btheme::(current|currentId|fromKey|Id)\b|\bId::(Vfd|C64|Amiga|Atari)\b')
THEME_RULE_DIRS = ('firmware/src/ui/screens/', 'firmware/src/ui/components/')
IDF_DRIVER = re.compile(r'^(driver/|esp_|freertos/|hal/[a-z0-9_]+_(ll|hal|types)\.h|soc/)')
SOURCES = ('.c', '.cpp', '.h', '.hpp')


def layer_of(rel):
    """The layer of a path relative to the repository root, or None for unlayered code."""
    p = rel.as_posix()
    if p.startswith('firmware/main/'):
        return 'main'
    if not p.startswith('firmware/src/'):
        return None
    sub = p[len('firmware/src/'):]
    if sub == 'ui/ui_cmd.h':
        return 'ui_cmd'
    if sub.startswith('ui/runtime/'):
        return 'ui_runtime'
    top = sub.split('/', 1)[0]
    return {'hal': 'hal', 'core': 'core', 'app': 'app', 'model': 'model', 'ui': 'ui'}.get(top)


def check_include(layer, target, target_rel, angle, name):
    """A reason the include is not allowed, or None."""
    is_lvgl = name in ('lvgl.h', 'lvgl/lvgl.h') or name.startswith('lvgl/')
    sub = target_rel.as_posix()[len('firmware/src/'):] if target_rel and target_rel.as_posix().startswith('firmware/src/') else None
    if target == 'main' and layer != 'main':
        return 'nothing includes firmware/main/'
    if layer == 'main':
        return None
    if layer == 'hal':
        if is_lvgl or target in ('core', 'app', 'model', 'ui', 'ui_runtime', 'ui_cmd'):
            return 'hal/ includes only ESP-IDF and hal/'
    elif layer == 'core':
        if is_lvgl or target in ('app', 'model', 'ui', 'ui_runtime', 'ui_cmd'):
            return 'core/ must not include app/, model/, ui/ or LVGL'
    elif layer == 'app':
        if is_lvgl or target in ('model', 'ui', 'ui_runtime', 'ui_cmd'):
            return 'app/ must not include model/, ui/ or LVGL'
        if target == 'hal' and sub and sub.count('/') != 1:
            return 'app/ includes only the hal/*.h interfaces'
    elif layer == 'model':
        if is_lvgl or target in ('ui', 'ui_runtime', 'ui_cmd', 'hal'):
            return 'model/ must not include ui/, hal/ or LVGL'
        if angle and IDF_DRIVER.match(name):
            return 'model/ must not include ESP-IDF driver headers'
        if target == 'core' and sub != 'core/Str.h':
            return 'model/ includes only core/Str.h from core/'
    elif layer == 'ui_runtime':
        if target in ('app', 'core'):
            return 'ui/runtime/ must not include app/ or core/'
        if target == 'hal' and sub not in ('hal/display.h', 'hal/touch.h'):
            return 'ui/runtime/ includes only hal/display.h and hal/touch.h'
    elif layer == 'ui_cmd':
        if is_lvgl or target is not None or (not angle and target_rel is not None):
            return 'ui/ui_cmd.h includes std headers only'
    elif layer == 'ui':
        if target in ('hal', 'app'):
            return 'ui/ must not include hal/ or app/'
        if target == 'core' and sub not in ('core/Assets.h', 'core/Str.h'):
            return 'ui/ includes only core/Assets.h and core/Str.h from core/'
    return None


def resolve(root, path, name):
    for base in (path.parent, root / 'firmware/src'):
        cand = (base / name).resolve()
        if cand.is_file():
            try:
                return cand.relative_to(root.resolve())
            except ValueError:
                return None
    return None


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--strict', action='store_true')
    ap.add_argument('--root', default=str(pathlib.Path(__file__).resolve().parent.parent))
    args = ap.parse_args(argv)
    root = pathlib.Path(args.root)
    violations, layered, unlayered = [], {}, 0
    for d in ('firmware/src', 'firmware/main'):
        for path in sorted((root / d).rglob('*')):
            if path.suffix not in SOURCES:
                continue
            rel = path.relative_to(root)
            layer = layer_of(rel)
            if layer is None:
                unlayered += 1
                continue
            layered[layer] = layered.get(layer, 0) + 1
            text = path.read_text(errors='replace')
            for m in INCLUDE_RE.finditer(text):
                angle, name = m.group(1) == '<', m.group(2)
                target_rel = None if angle else resolve(root, path, name)
                target = layer_of(target_rel) if target_rel else None
                why = check_include(layer, target, target_rel, angle, name)
                if why:
                    line = text.count('\n', 0, m.start()) + 1
                    violations.append(f'{rel}:{line}: #include {m.group(1)}{name}: {why}')
            if str(rel).startswith(THEME_RULE_DIRS):
                for n, code in enumerate(text.splitlines(), 1):
                    m = THEME_ID_RE.search(code.split('//', 1)[0])
                    if m:
                        violations.append(f'{rel}:{n}: {m.group(0)}: screens and components read the looks, '
                                          'not which theme is on (02 4.9)')
    for v in violations:
        print('layers:', v)
    counts = ', '.join(f'{k} {v}' for k, v in sorted(layered.items()))
    print(f'layers: {len(violations)} violation(s); layered files: {counts or "none"}; unlayered (legacy) files: {unlayered}'
          + ('' if args.strict else ' (report only)'))
    return 1 if violations and args.strict else 0


if __name__ == '__main__':
    sys.exit(main())
