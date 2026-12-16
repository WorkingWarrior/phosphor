#!/usr/bin/env python3
"""NVS key freeze (GUI refactor stage 0): the namespaces, keys and value types the firmware reads and writes
must stay exactly as frozen below, so a firmware update keeps the owner's settings.

The check scans firmware/src and firmware/main. In each source file it finds the namespace the file opens
(Prefs::begin("ns") or nvs_open("ns")) and every string literal in the key argument of a Prefs accessor
(getX/putX/isKey/remove), with the accessor's value type. A file that uses keys must open exactly one namespace.
The power log is checked through its key format and slot count instead, since its keys are generated.

Moving a key to another file is fine. Adding, removing or renaming a key, or reading it with another type, fails
until FROZEN is changed in the same commit: that change is then a deliberate, reviewed storage format decision.

  python3 tools/check_nvs_keys.py [--root DIR]
"""
import argparse, pathlib, re, sys

# namespace -> key -> value types used for it ('any' = isKey/remove only, no value access)
FROZEN = {
    'gadget': {
        'al_on': {'UChar'}, 'al_h': {'UChar'}, 'al_m': {'UChar'}, 'egg': {'UShort'}, 'volume': {'UChar'},
        'st2': {'UChar'}, 'hints2': {'UInt'},
        'theme': {'UChar'}, 'hints': {'UShort'},  # pre-1.1 / pre-Tools migrations: read once, then removed
    },
    'ui': {'cycle': {'UChar'}, 'xmas': {'UChar'}},
    'theme': {'key': {'String'}, 'natural': {'UChar'}, 'id': {'UChar'}},  # 'id': migration, read once, then removed
    'rlcd': {'bright': {'UChar'}, 'lowcut': {'UChar'}, 'tz': {'String'}, 'rtc_off': {'Int'}, 'name': {'String'}},
    'radio': {'eq': {'UChar'}, 'slot': {'UChar'}},
    'play': {'fener_hiA': {'UShort'}, 'fener_hiB': {'UShort'}, 'fener_tick': {'UChar'}},
    'games': {'run_hi2': {'UInt'}},
    'tools': {'lvx': {'Float'}, 'lvy': {'Float'}},
    'fsmove': {'done': {'UChar'}},
}
PLOG = {'namespace': 'plog', 'format': 'r%02d', 'slots': 40}  # blobs r00..r39 (PowerLog.cpp / PowerLog.h)

STORED_AS = {'Bool': 'UChar'}  # Prefs::getBool/putBool store a u8 (Prefs.h): same NVS entry type
NS_RE = re.compile(r'(?:\.begin|nvs_open)\(\s*"([a-z0-9_]+)"')
CALL_RE = re.compile(r'\b\w*(?:prefs|p)\.(get|put|isKey|remove)([A-Za-z]*)\(')
LIT_RE = re.compile(r'"([^"\\]*)"')


def key_arg(text, start):
    """The text of the first argument of the call whose '(' is just before start."""
    depth, i = 0, start
    while i < len(text):
        c = text[i]
        if c == '(':
            depth += 1
        elif c == ')':
            if depth == 0:
                break
            depth -= 1
        elif c == ',' and depth == 0:
            break
        elif c == '"':
            i = text.index('"', i + 1)
        i += 1
    return text[start:i]


def scan(root):
    found, errors = {}, []
    files = [p for d in ('firmware/src', 'firmware/main') for p in sorted((root / d).rglob('*'))
             if p.suffix in ('.cpp', '.c', '.h')]
    for path in files:
        text = path.read_text(errors='replace')
        rel = path.relative_to(root)
        if rel.as_posix().endswith('core/Prefs.cpp'):
            continue  # the wrapper itself: nvs_open(ns, ...) with a variable
        uses = []
        for m in CALL_RE.finditer(text):
            verb, typ = m.group(1), m.group(2)
            arg = key_arg(text, m.end())
            keys = LIT_RE.findall(arg)
            if not keys:
                errors.append(f'{rel}:{text.count(chr(10), 0, m.start()) + 1}: key is not a string literal: {arg.strip()}')
                continue
            kind = 'any' if verb in ('isKey', 'remove') else STORED_AS.get(typ, typ)
            uses += [(k, kind) for k in keys]
        if not uses:
            continue
        spaces = sorted(set(NS_RE.findall(text)))
        if len(spaces) != 1:
            errors.append(f'{rel}: uses NVS keys but opens {len(spaces)} namespaces {spaces}; expected exactly one')
            continue
        for k, kind in uses:
            found.setdefault(spaces[0], {}).setdefault(k, set()).add(kind)
    return found, errors


def check_plog(root, errors):
    cpp = (root / 'firmware/src/core/PowerLog.cpp').read_text()
    h = (root / 'firmware/src/core/PowerLog.h').read_text()
    if f'nvs_open("{PLOG["namespace"]}"' not in cpp:
        errors.append(f'PowerLog.cpp: namespace "{PLOG["namespace"]}" not opened')
    if f'"{PLOG["format"]}"' not in cpp:
        errors.append(f'PowerLog.cpp: key format "{PLOG["format"]}" changed')
    m = re.search(r'#define\s+POWERLOG_SLOTS\s+(\d+)', h)
    if not m or int(m.group(1)) != PLOG['slots']:
        errors.append(f'PowerLog.h: POWERLOG_SLOTS is {m.group(1) if m else "missing"}, frozen at {PLOG["slots"]}')


def compare(found, errors):
    for ns in sorted(set(FROZEN) | set(found)):
        want, got = FROZEN.get(ns, {}), found.get(ns, {})
        for k in sorted(set(want) | set(got)):
            if k not in got:
                errors.append(f'{ns}/{k}: frozen key no longer used (removed or renamed?)')
            elif k not in want:
                errors.append(f'{ns}/{k}: new key not in FROZEN (add it there deliberately)')
            else:
                types = got[k] - {'any'}
                if not types and want[k]:
                    continue  # only probed / removed here (migration keys)
                if types != want[k]:
                    errors.append(f'{ns}/{k}: accessed as {sorted(types)}, frozen as {sorted(want[k])}')


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=str(pathlib.Path(__file__).resolve().parent.parent))
    root = pathlib.Path(ap.parse_args(argv).root)
    found, errors = scan(root)
    compare(found, errors)
    check_plog(root, errors)
    for e in errors:
        print('nvs:', e)
    if errors:
        return 1
    print(f'nvs: {sum(len(v) for v in FROZEN.values())} keys in {len(FROZEN)} namespaces + plog match the freeze')
    return 0


if __name__ == '__main__':
    sys.exit(main())
