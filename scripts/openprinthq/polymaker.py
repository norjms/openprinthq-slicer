#!/usr/bin/env python3
"""Writes the Polymaker filament presets for the H2C, H2D, H3C, P3C, MK4S (and MMU3) and U1.

  polymaker.py PROFILES PRESETS [--report FILE]

PROFILES is resources/profiles, PRESETS a checkout of github.com/Polymaker3D/Polymaker-Preset. Each preset takes the
printer's own preset of the same material as its parent and the numbers from Polymaker's preset for that printer, or
for the nearest one it has. Polymaker tunes with a 0.4 mm nozzle; the other sizes follow the parent's own steps.
"""
import glob, json, os, re, shutil, statistics, sys
sys.path.insert(0, os.path.join(sys.argv[1], '..', '..', 'scripts'))
import orca_profile_tool as tool
ROOT, PP = sys.argv[1], sys.argv[2]
REPORT = sys.argv[sys.argv.index('--report') + 1] if '--report' in sys.argv else None
notes = []
SUB = 'OpenPrintHQ/Polymaker'  # a folder of our own in each vendor's filaments: this script replaces what is in it

# ---------------------------------------------------------------- the tree as it is
F, P = {}, {}
for v in ('OrcaFilamentLibrary', 'BBL', 'Prusa', 'Snapmaker'):
    m = json.load(open(f'{ROOT}/{v}.json'))
    for sec, D in (('filament_list', F), ('machine_list', P)):
        for e in m[sec]:
            if f'/{SUB}/' in e['sub_path']: continue
            j = json.load(open(f'{ROOT}/{v}/{e["sub_path"]}')); D[(v, j['name'])] = j
_full = {}
def full(v, n, D=F):
    k = (id(D), v, n)
    if k not in _full: _full[k] = flat(v, n, D)
    return _full[k]
def flat(v, n, D):
    if (v, n) not in D: v = 'OrcaFilamentLibrary'  # and its parents are the library's too, whatever the vendor calls its own
    j = D[(v, n)]; r = {}
    if j.get('inherits'): r = dict(full(v, j['inherits'], D))
    for i in j.get('include') or []: r.update({k: x for k, x in full(v, i, D).items() if k not in ('name', 'instantiation')})
    r.update(j); return r
def lst(x): return x if isinstance(x, list) else [x]
def first(x): return lst(x)[0] if x not in (None, []) else None
def num(x):
    try: return float(x)
    except (TypeError, ValueError): return None
def fmt(x):
    x = round(float(x), 3); return str(int(x)) if x == int(x) else repr(x)

# ---------------------------------------------------------------- the filaments
# family, fibre or glow filled (abrasive), what stands in for a preset Polymaker doesn't publish
A = dict(
 PLA='PolyLite PLA|PolyLite PLA Pro|PolyLite PLA Pro Metallic|PolyLite PLA Starlight|PolyLite PLA Galaxy|PolyLite PLA Neon|'
     'PolyLite PLA Translucent|PolyLite CosPLA|PolyLite LW-PLA|PolyMax PLA|PolyTerra PLA|PolyTerra PLA+|PolyTerra PLA Marble|'
     'Polymaker PLA|Polymaker PLA Pro|Polymaker PLA Pro Metallic|Polymaker HT-PLA|Polymaker HT-PLA Pro|Panchroma CoPE|'
     'Panchroma PLA|Panchroma PLA Matte|Panchroma PLA Satin|Panchroma PLA Marble|Panchroma PLA Starlight|Panchroma PLA Celestial|'
     'Panchroma PLA Galaxy|Panchroma PLA Metallic|Panchroma PLA Neon|Panchroma PLA Translucent|Panchroma PLA UV Shift|'
     'Panchroma PLA Temp Shift|Panchroma Dual Matte PLA|Panchroma Dual Special PLA|PolyTerra Dual PLA|PolyLite Dual PLA|'
     'PolySonic PLA|PolySonic PLA Pro|Polymaker Draft PLA|Polymaker Matte PLA for Production',
 SILK='Panchroma PLA Silk|Panchroma Dual Silk PLA',
 GLOW='PolyLite PLA Glow|PolyLite PLA Luminous|Panchroma PLA Glow|Panchroma PLA Luminous|Polymaker HT-PLA-GF',
 PLACF='PolyLite PLA-CF', WOOD='Polymaker Wood PLA',
 PETG='PolyLite PETG|PolyLite PETG Translucent|PolyMax PETG|Polymaker PETG|Polymaker PETG Galaxy|Polymaker PETG Translucent|'
      'Polymaker G-Flex PETG|Fiberon PETG-ESD',
 PETGCF='Fiberon PETG-rCF08', ABS='PolyLite ABS|Polymaker ABS Pro|Polymaker ABS Pro Galaxy|Polymaker ABS Max',
 ASA='PolyLite ASA|Polymaker ASA|PolyLite ASA for TYC Americas', ASACF='Fiberon ASA-CF08',
 PC='PolyLite PC|PolyMax PC|PolyMax PC-FR|Polymaker PC-ABS',
 TPU='PolyFlex TPU95', TPU90='PolyFlex TPU90', TPUHF='PolyFlex TPU95-HF|Polymaker TPU95 Matte',
 PA='PolyMide CoPA', PACF='Fiberon PA12-CF10|Fiberon PA6-CF20|Fiberon PA6-GF25|Fiberon PA612-CF15|Fiberon PA612-ESD',
 PETCF='Fiberon PET-CF17|Fiberon PET-GF15', PPSCF='Fiberon PPS-CF10|Fiberon PPS-GF20',
 PVB='PolyCast|PolySmooth', PVA='PolyDissolve S1', SUPPLA='PolySupport for PLA', SUPPA='PolySupport for PA12')
FAM = {n: f for f, s in A.items() for n in s.split('|')}
ABRASIVE = {'GLOW', 'PLACF', 'PETGCF', 'ASACF', 'PACF', 'PETCF', 'PPSCF'}
FIBRE = {'PLACF', 'PETGCF', 'ASACF', 'PACF', 'PETCF', 'PPSCF'}
SRC = {'Panchroma PLA Temp Shift': 'Panchroma PLA UV Shift', 'Panchroma Dual Matte PLA': 'Panchroma PLA Matte',
       'Panchroma Dual Special PLA': 'Panchroma PLA Marble', 'PolyTerra Dual PLA': 'PolyTerra PLA', 'PolyLite Dual PLA': 'PolyLite PLA',
       'Panchroma Dual Silk PLA': 'Panchroma PLA Silk', 'Polymaker Draft PLA': 'PolyLite PLA', 'PolySonic PLA': 'Polymaker PLA',
       'PolySonic PLA Pro': 'PolyLite PLA Pro', 'Polymaker Matte PLA for Production': 'Panchroma PLA Matte', 'PolyLite ASA': 'Polymaker ASA',
       'PolyLite ASA for TYC Americas': 'Polylite ASA for TYC Americas', 'PolySupport for PLA': 'PolySupport'}
# Polymaker's product pages (wiki.polymaker.com, shop.polymaker.com; read Jan 2, 2027): what its presets don't say or say otherwise
SHEET = {'Polymaker Wood PLA': dict(lo=190, hi=210, t=200, bed=50, vol=8, rho=0.9, vit=60),
 'PolyFlex TPU90': dict(lo=210, hi=230, t=225, bed=45, vol=2.8, rho=1.21), 'PolyMide CoPA': dict(lo=250, hi=270, t=260, bed=45, vol=8, rho=1.12, vit=180, fan=0, chamber=0),
 'Polymaker PC-ABS': dict(lo=250, hi=270, t=265, bed=105, vol=12, rho=1.1, vit=135, fan=0), 'PolyMax PC-FR': dict(lo=250, hi=270, t=265, bed=105, vol=6, rho=1.2, vit=117, fan=0),
 'PolyDissolve S1': dict(lo=215, hi=225, t=220, bed=50, vol=8, rho=1.23), 'PolySonic PLA': dict(rho=1.23, vol=24, t=230), 'PolySonic PLA Pro': dict(rho=1.23, vol=24, t=230),
 'Panchroma Dual Silk PLA': dict(vol=12), 'Fiberon PPS-GF20': dict(lo=310, hi=350), 'PolyLite LW-PLA': dict(rho=0.9), 'Fiberon PET-GF15': dict(hi=310)}
TYPE = {'GLOW': 'PLA', 'SILK': 'PLA', 'WOOD': 'PLA', 'PLA': 'PLA', 'PLACF': 'PLA-CF', 'PETG': 'PETG', 'PETGCF': 'PETG-CF', 'ABS': 'ABS', 'ASA': 'ASA',
        'ASACF': 'ASA-CF', 'PC': 'PC', 'TPU': 'TPU', 'TPU90': 'TPU', 'TPUHF': 'TPU', 'PA': 'PA', 'PACF': 'PA-CF', 'PETCF': 'PET-CF', 'PPSCF': 'PPS-CF',
        'PVB': 'PVB', 'PVA': 'PVA', 'SUPPLA': 'PLA', 'SUPPA': 'PA'}
TYPES = {'Fiberon PET-GF15': 'PET-GF', 'Polymaker PC-ABS': 'PC-ABS'}
def kind(name):  # one product has one type, so what the tree says counts
    for (v, n), j in F.items():
        if n.split(' @')[0] == name: return first(full(v, n).get('filament_type'))
    return TYPES.get(name, TYPE[FAM[name]])

# ---------------------------------------------------------------- Polymaker's own presets
TUNED = {}
for f in glob.glob(f'{PP}/preset/*/*/*/*/*.json'):
    s = f.split('/')[-5:]; TUNED.setdefault(s[0], {})[s[2]] = json.load(open(f))
CORE = {}
for f in glob.glob(f'{PP}/preset/*/Prusa/*/*/*.ini'):
    CORE[f.split('/')[-5]] = dict(l.split(' = ', 1) for l in open(f).read().splitlines() if ' = ' in l)
NEAR = {'H2C': 'H2C H2D H2S X2D P2S A2L', 'H2D': 'H2D H2C H2S X2D P2S A2L', 'H3C': 'H3C H2C H2D H2S X2D P2S A2L', 'P3C': 'P2S X2D H2S H2D H2C A2L'}
NEAR = {k: v.split() for k, v in NEAR.items()}
def val(j, k): return num(first(j.get(k)))
def med(name, k, lo=None):
    x = [val(j, k) for p, j in TUNED.get(SRC.get(name, name), {}).items() if p in NEAR['H2C'] and val(j, k) is not None]
    x = [i for i in x if lo is None or i > lo]
    return statistics.median(x) if x else None
def limits(name):
    s = SHEET.get(name, {}); lo = s.get('lo') or min((val(j, 'nozzle_temperature_range_low') for j in TUNED[SRC.get(name, name)].values()), default=None)
    hi = s.get('hi') or max((val(j, 'nozzle_temperature_range_high') for j in TUNED[SRC.get(name, name)].values()), default=None)
    return lo, hi
HOT = {'H2C': 350, 'H2D': 350, 'H3C': 350, 'P3C': 300, 'MK4S': 290, 'U1': 300}
BED = {'H2C': 120, 'H2D': 120, 'H3C': 120, 'P3C': 110, 'MK4S': 120, 'U1': 100}
PLATES = ('hot_plate_temp', 'textured_plate_temp', 'eng_plate_temp', 'cool_plate_temp', 'supertack_plate_temp', 'textured_cool_plate_temp')

PER_HOTEND = {k for k, stride in tool._variant_scheme()['filament'][1].items() if stride == 1}
out = {}  # (vendor, name) -> json
OWN = {}
for (pv, n), j in F.items():
    if j.get('instantiation') == 'true' and n.split(' @')[0] in FAM:
        for x in full(pv, n).get('compatible_printers') or []: OWN[(n.split(' @')[0], pv, x)] = n
LIB = {n.split(' @')[0]: num(first(full(v, n).get('filament_max_volumetric_speed'))) for (v, n), j in F.items() if v == 'OrcaFilamentLibrary' and n.endswith('@System')}
def flow(name, vol):
    """Where Polymaker has no preset for the printer: a limit from another one that is under half of what the app had so far isn't the filament's"""
    had = LIB.get(name) or 0
    if vol < had / 2: notes.append(f'{name}: flow limit {fmt(vol)} from another printer, the app had {fmt(had)}, kept'); return had
    return vol
def own(name, v, printer): return OWN.get((name, v, printer))  # an existing preset of the product for that printer
def numbers(name, pr):
    """temperature, first layer, flow rate limit, flow ratio, plates and fans at 0.4 mm for a printer"""
    s, t = SHEET.get(name, {}), TUNED.get(SRC.get(name, name), {})
    src = next((t[p] for p in NEAR.get(pr, ['U1'] + NEAR['P3C']) if p in t), {}) if t else {}
    lo, hi = limits(name) if t else (s['lo'], s['hi'])
    T = s.get('t') or val(src, 'nozzle_temperature'); T1 = s.get('t') or val(src, 'nozzle_temperature_initial_layer') or T
    top = min(hi, HOT[pr])
    for what, x in (('temperature', T), ('first layer', T1)):
        if not lo <= x <= top: notes.append(f'{name} on {pr}: {what} {fmt(x)} is outside {fmt(lo)}-{fmt(hi)} (printer {HOT[pr]}), set to {fmt(min(max(x, lo), top))}')
    T, T1 = min(max(T, lo), top), min(max(T1, lo), top)
    return dict(T=T, T1=T1, lo=lo, hi=hi, src=src, vol=s.get('vol') or val(src, 'filament_max_volumetric_speed'),
                rho=s.get('rho') or val(src, 'filament_density') or med(name, 'filament_density'), vit=s.get('vit') or val(src, 'temperature_vitrification') or None,
                cost=val(src, 'filament_cost') or None, s=s)
def scaled(vol, parent, base):
    """Polymaker's 0.4 mm limit at the parent's nozzle: by the step of the printer's own preset. On a small nozzle at least a quarter,
    as its hole is a quarter of a 0.4 mm one's, and never above the printer's own preset"""
    g, g4 = [num(x) for x in lst(parent['filament_max_volumetric_speed'])], num(first(base['filament_max_volumetric_speed']))
    small = g[0] < 0.4 * g4
    r = []
    for x in g:
        y = min(x, max(x * vol / g4, vol / 4)) if small else vol * min(1.5, x / g4)
        r.append(fmt(round(y, 1)))
    return r
def steps(key, x, parent, lo=None, hi=None):  # the parent's differences between its hotend kinds, on our value
    g = [num(i) for i in lst(parent[key])]; r = [x + i - g[0] for i in g]
    if lo is not None: r = [min(max(i, lo), hi) for i in r]
    return [fmt(i) for i in r]
def add(v, name, parent, j, printers):
    top = {'type': 'filament', 'name': name, 'inherits': parent, 'from': 'system'}
    if v == 'BBL': top['setting_id'] = j.pop('setting_id')
    else: top['setting_id'] = tool.generate_preset_setting_id(v, 'filament', name)
    wide = len(lst(j.get('filament_extruder_variant') or full(v, parent).get('filament_extruder_variant') or ['']))
    j = {k: x * wide if k in PER_HOTEND and len(x) == 1 else x for k, x in j.items()}  # a value for each kind of hotend
    product = name.split(' @')[0]; ident = tool.generate_filament_id('Polymaker', kind(product), product)
    if full(v, parent).get('filament_id') != ident: top['filament_id'] = ident
    out[(v, name)] = dict(top, instantiation='true', **j, compatible_printers=printers)
def common(name, n):
    j = {'filament_vendor': ['Polymaker'], 'filament_type': [kind(name)]}
    for k, x in (('filament_density', n['rho']), ('temperature_vitrification', n['vit'] and round(n['vit']))):
        if x: j[k] = [fmt(x)]
    if n['cost'] and n['cost'] != 20: j['filament_cost'] = [fmt(n['cost'])]
    return j
def width(parent): return len(lst(parent.get('filament_extruder_variant') or ['']))

# ---------------------------------------------------------------- Bambu Lab
BBL = dict(PLA='Generic PLA', SILK='Generic PLA Silk', GLOW='Generic PLA', PLACF='Generic PLA-CF', WOOD='Bambu PLA Wood', PETG='Generic PETG', PETGCF='Generic PETG-CF',
           ABS='Generic ABS', ASA='Generic ASA', ASACF='Bambu ASA-CF', PC='Generic PC', TPU='Generic TPU', TPU90='Bambu TPU 90A', TPUHF='Bambu TPU 95A HF', PA='Generic PA',
           PACF='Generic PA-CF', PETCF='Bambu PET-CF', PPSCF='Generic PPS-CF', PVB='Generic PLA', PVA='Generic PVA', SUPPLA='Bambu Support For PLA', SUPPA='Bambu Support For PA/PET')
parents = {}
for (v, n), j in F.items():
    if v == 'BBL' and j.get('instantiation') == 'true' and n.split(' @')[0] in BBL.values():
        f = full(v, n); c = f.get('compatible_printers') or []
        for pr in NEAR:
            mine = [x for x in c if re.fullmatch(rf'Bambu Lab {pr} [\d.]+ nozzle', x)]
            if mine: parents.setdefault((n.split(' @')[0], pr), []).append((n, f, mine))
code = {n: f'{i:03d}' for i, n in enumerate(sorted(FAM), 1)}
for name, fam in FAM.items():
    for pr in NEAR:
        todo = list(parents.get((BBL[fam], pr), []))
        if fam == 'SILK': todo += [x for x in parents[('Generic PLA', pr)] if x[0].endswith('0.2 nozzle')]
        if not todo: notes.append(f'{name}: no {BBL[fam]} for the {pr}'); continue
        n = numbers(name, pr); src = n['src']
        if n['lo'] > HOT[pr]: notes.append(f'{name} left out on {pr}: needs {fmt(n["lo"])}, the printer goes to {HOT[pr]}'); continue
        base = next(f for _, f, m in todo if f'Bambu Lab {pr} 0.4 nozzle' in m)
        for pn, f, mine in todo:
            if all(own(name, 'BBL', x) for x in mine): continue
            tag = re.search(r'@BBL \S+( .*)?$', pn); w = width(f); small = mine == [f'Bambu Lab {pr} 0.2 nozzle']
            j = common(name, n)
            # Polymaker calibrates the flow on the printer; where it has none for it, the middle of what it found on the others
            own_tune = pr in TUNED.get(SRC.get(name, name), {})
            j['filament_max_volumetric_speed'] = scaled(n['vol'] if own_tune and name not in SRC else flow(name, n['vol']), f, base)
            fr = val(src, 'filament_flow_ratio') if own_tune else med(name, 'filament_flow_ratio')
            if fr: j['filament_flow_ratio'] = steps('filament_flow_ratio', fr + num(first(f['filament_flow_ratio'])) - num(first(base['filament_flow_ratio'])), f)
            j['nozzle_temperature'] = steps('nozzle_temperature', n['T'], f, n['lo'], min(n['hi'], HOT[pr]))
            j['nozzle_temperature_initial_layer'] = steps('nozzle_temperature_initial_layer', n['T1'], f, n['lo'], min(n['hi'], HOT[pr]))
            for k, x in (('nozzle_temperature_range_low', n['lo']), ('nozzle_temperature_range_high', n['hi'])): j[k] = [fmt(x)] * len(lst(f.get(k) or ['']))
            for k in PLATES:
                x, g = (n['s'].get('bed') if num(first(f.get(k))) else None) or val(src, k), num(first(f.get(k)))
                if x and g is not None: j[k] = j[k + '_initial_layer'] = [fmt(min(x, BED[pr]))]
            for k in ('fan_min_speed', 'fan_max_speed', 'overhang_fan_speed', 'additional_cooling_fan_speed', 'close_fan_the_first_x_layers', 'fan_cooling_layer_time', 'slow_down_layer_time'):
                x = n['s']['fan'] if 'fan' in n['s'] and k in ('fan_min_speed', 'fan_max_speed', 'additional_cooling_fan_speed') else val(src, k)
                if x is not None and f.get(k) is not None: j[k] = [fmt(x)] * len(lst(f[k]))
            if 'chamber' in n['s']:
                for k in ('chamber_temperature', 'chamber_temperatures'):
                    if f.get(k) is not None: j[k] = [fmt(n['s']['chamber'])] * len(lst(f[k]))
            if fam in ABRASIVE: j['required_nozzle_HRC'] = ['40']
            elif num(first(f.get('required_nozzle_HRC'))) not in (None, 3): j['required_nozzle_HRC'] = ['3']
            j = {k: x for k, x in j.items() if k == 'filament_vendor' or k == 'filament_type' or f.get(k) != x}
            j['setting_id'] = f'PMK{code[name]}_{pr}' + (tag.group(1) or '').replace(' nozzle', '').replace(' ', '_').replace('.', '')
            add('BBL', f'{name} {tag.group(0)}', pn, j, mine)

# ---------------------------------------------------------------- Prusa MK4S, with the MMU3
MK = dict(PLA='Generic PLA', SILK='Generic PLA Silk', GLOW='Generic PLA', PLACF='Generic PLA', WOOD='Generic PLA', PETG='Generic PETG', PETGCF='Generic PETG', ABS='Generic ABS',
          ASA='Generic ASA', ASACF='Generic ASA', PC='Prusament PC Blend', TPU='Generic TPU', TPU90='Generic TPU', TPUHF='Generic TPU', PA='Prusament PA11 Carbon Fiber',
          PACF='Prusament PA11 Carbon Fiber', PETCF='Prusament PA11 Carbon Fiber', PVB='Prusament PVB', PVA='Prusament PVB', SUPPLA='Generic PLA', SUPPA='Prusament PA11 Carbon Fiber')
mk = [n for (v, n), j in P.items() if v == 'Prusa' and re.fullmatch(r'Prusa MK4S( MMU3)? (HF)?[\d.]+ nozzle', n) and j.get('instantiation') == 'true']
GROUPS = [('', '0.25 0.3 0.4 0.5'), (' 0.6', '0.6'), (' 0.8', '0.8'), (' HF0.4', 'HF0.4'), (' HF0.5', 'HF0.5'), (' HF0.6', 'HF0.6'), (' HF0.8', 'HF0.8')]
for name, fam in FAM.items():
    if fam not in MK:
        notes.append(f'{name} left out on MK4S: needs more than {HOT["MK4S"]}'); continue
    s, t, core = SHEET.get(name, {}), TUNED.get(SRC.get(name, name), {}), CORE.get(SRC.get(name, name), {})
    lo, hi = limits(name) if t else (s['lo'], s['hi'])
    T = s.get('t') or num(core.get('temperature')) or med(name, 'nozzle_temperature'); T1 = s.get('t') or num(core.get('first_layer_temperature')) or T
    top = min(hi, HOT['MK4S'])
    if not lo <= T <= top: notes.append(f'{name} on MK4S: temperature {fmt(T)} set to {fmt(min(max(T, lo), top))} (printer {HOT["MK4S"]})')
    T, T1 = round(min(max(T, lo), top)), round(min(max(T1, lo), top))
    bed = s.get('bed') or num(core.get('bed_temperature')) or round(med(name, 'hot_plate_temp', 0))
    n = dict(rho=s.get('rho') or num(core.get('filament_density')) or med(name, 'filament_density'), vit=s.get('vit') or med(name, 'temperature_vitrification', 0), cost=None)
    b = full('Prusa', f'{MK[fam]} @' + ('Prusa MK4S' if MK[fam].startswith('Generic') else 'MK4S'))
    vol = num(core.get('filament_max_volumetric_speed')) or s.get('vol') or med(name, 'filament_max_volumetric_speed')
    if not core: vol = min(flow(name, vol), num(first(b['filament_max_volumetric_speed'])) * (1.5 if fam in ('TPUHF',) else 1))
    for suffix, sizes in GROUPS:
        pn = f'{MK[fam]} @' + ('Prusa MK4S' if MK[fam].startswith('Generic') else 'MK4S') + suffix
        stem = pn[:len(pn) - len(suffix)]  # the TPU and silk presets hold several nozzles
        pn = next(x for x in (pn, stem + suffix.replace('HF', ''), stem) if ('Prusa', x) in F)
        f = full('Prusa', pn)
        sizes = sizes.split()
        if fam in FIBRE or fam == 'WOOD': sizes = [x for x in sizes if x not in ('0.25', '0.3')]
        if fam.startswith('TPU'): sizes = [x for x in sizes if x != '0.25']
        mine = [x for x in mk if any(x.endswith(f' {z} nozzle') for z in sizes)]
        j = common(name, n)
        j['filament_max_volumetric_speed'] = scaled(vol, f, b)
        em = num(core.get('extrusion_multiplier'))
        if em: j['filament_flow_ratio'] = [fmt(em)]
        d = num(first(f['nozzle_temperature'])) - num(first(b['nozzle_temperature'])); d1 = num(first(f['nozzle_temperature_initial_layer'])) - num(first(b['nozzle_temperature_initial_layer']))
        j['nozzle_temperature'] = [fmt(min(max(T + d, lo), top))]; j['nozzle_temperature_initial_layer'] = [fmt(min(max(T1 + d1, lo), top))]
        j['nozzle_temperature_range_low'], j['nozzle_temperature_range_high'] = [fmt(lo)], [fmt(hi)]
        for k in ('hot_plate_temp', 'textured_plate_temp'): j[k] = j[k + '_initial_layer'] = [fmt(min(bed, 120))]
        if first(f.get('eng_plate_temp')) not in (None, '0'): j['eng_plate_temp'] = j['eng_plate_temp_initial_layer'] = [fmt(min(bed, 120))]
        if 'fan' in s: j['fan_min_speed'] = j['fan_max_speed'] = [fmt(s['fan'])]
        if fam in ABRASIVE: j['required_nozzle_HRC'] = ['40']
        elif num(first(f.get('required_nozzle_HRC'))): j['required_nozzle_HRC'] = ['0']
        sup = '1' if fam in ('PVA', 'SUPPLA', 'SUPPA') else '0'
        if (first(f.get('filament_is_support')) or '0') != sup: j['filament_is_support'] = [sup]
        sol = '1' if fam == 'PVA' else '0'
        if (first(f.get('filament_soluble')) or '0') != sol: j['filament_soluble'] = [sol]
        j = {k: x for k, x in j.items() if k in ('filament_vendor', 'filament_type') or lst(f.get(k)) != x}
        add('Prusa', f'{name} @Prusa MK4S{suffix}', pn, j, mine)

# ---------------------------------------------------------------- Snapmaker U1
def u(n): return full('Snapmaker', n)
U = {'PLA': ['Generic PLA @U1 {} nozzle'] * 4, 'PETG': ['Generic PETG @U1 {} nozzle'] * 4,
     'SILK': ['Snapmaker PLA Silk @U1 0.2 nozzle', 'Snapmaker PLA Silk @U1', 'Snapmaker PLA Silk @U1 0.6 nozzle', 'Snapmaker PLA Silk @U1 0.8 nozzle'],
     'PLACF': [None] + ['Generic PLA-CF @U1 {} nozzle'] * 3, 'PETGCF': [None] + ['Generic PETG-CF @U1 {} nozzle'] * 3, 'WOOD': [None] + ['Snapmaker PLA Wood @U1 {} nozzle'] * 3,
     'ABS': ['Generic ABS @U1 0.2 nozzle', 'Snapmaker ABS @U1', 'Generic ABS @U1 0.6 nozzle', 'Generic ABS @U1 0.8 nozzle'], 'ASA': ['Generic ASA @U1 {} nozzle'] * 4,
     'PC': ['Generic PC @U1 0.6 nozzle'] * 3 + ['Generic PC @U1 0.8 nozzle'], 'TPU': [None] + ['Generic TPU @U1 {} nozzle'] * 3,
     'TPU90': [None, 'Snapmaker TPU 90A @U1', 'Snapmaker TPU 90A @U1 0.6 nozzle', 'Snapmaker TPU 90A @U1 0.8 nozzle'],
     'TPUHF': [None, 'Snapmaker TPU 95A HF @U1', 'Snapmaker TPU 95A HF @U1 0.6 nozzle', 'Snapmaker TPU 95A HF @U1 0.8 nozzle'],
     'PVA': [None, 'Snapmaker PVA @U1', 'Snapmaker PVA @U1 0.6 nozzle', 'Snapmaker PVA @U1 0.8 nozzle'],
     'SUPPLA': ['Snapmaker Breakaway Support For PLA @U1 0.2 nozzle', 'Snapmaker Breakaway Support For PLA @U1', 'Snapmaker Breakaway Support For PLA @U1 0.6 nozzle', 'Snapmaker Breakaway Support For PLA @U1 0.8 nozzle']}
U['GLOW'] = U['PVB'] = U['PLA']; U['ASACF'] = [None] + U['ASA'][1:]
for k in ('PA', 'PACF', 'PETCF', 'SUPPA'): U[k] = [None] + ['Snapmaker PA-CF @U1'] * 3
SIZES = ('0.2', '0.4', '0.6', '0.8')
# the most a 0.2 mm nozzle gets where the printer's own preset doesn't say: what its PLA and PETG presets have
CAP02 = {'PLA': 1.6, 'GLOW': 1.6, 'SILK': 1.6, 'PVB': 1.6, 'PETG': 1, 'ABS': 2, 'ASA': 2, 'PC': 1, 'SUPPLA': 0.5}
VAR = ['Direct Drive Standard', 'Direct Drive High Flow']
def two(x): x = lst(x); return (x * 2)[:2] if len(x) < 2 else x[:2]
for name, fam in FAM.items():
    have = own(name, 'Snapmaker', 'Snapmaker U1 (0.4 nozzle)')
    if fam not in U and not have: notes.append(f'{name} left out on U1: needs {fmt(limits(name)[0])}, the printer goes to 300'); continue
    fams = U.get(fam, [None] + ['Snapmaker PA-CF @U1'] * 3)
    if have:
        h = u(have); tuned = TUNED.get(SRC.get(name, name), {}).get('U1', {}); lo = num(first(h['nozzle_temperature_range_low'])); hi = num(first(h['nozzle_temperature_range_high']))
        T = num(first(h['nozzle_temperature'])); T1 = num(first(h['nozzle_temperature_initial_layer']))
        if T < lo:
            x = max(lo, val(tuned, 'nozzle_temperature') or lo); notes.append(f'{name} on U1: OrcaSlicer\'s own 0.4 mm preset says {fmt(T)}, under {fmt(lo)}-{fmt(hi)}; Polymaker\'s preset {fmt(x)}'); T = x; T1 = max(T1, x)
        vol = num(first(h['filament_max_volumetric_speed'])); n = None
    else:
        n = numbers(name, 'U1'); src = n['src']; vol, T, T1, lo, hi = n['vol'], n['T'], n['T1'], n['lo'], n['hi']
    g4 = num(first(u(fams[1].format('0.4'))['filament_max_volumetric_speed']))
    for i, size in enumerate(SIZES):
        if fams[i] is None: continue
        pn = fams[i].format(size); g = u(pn); gv = [num(x) for x in two(g['filament_max_volumetric_speed'])]
        if size == '0.2': vs = [min(CAP02[fam], gv[0])] * 2 if gv[0] < 3 else [CAP02[fam]] * 2
        else: vs = [vol * (min(1.25, max(1, gv[0] / g4)) if size != '0.4' else 1)] * 2
        printers = [f'Snapmaker U1 ({size} nozzle)']; title = f'{name} @Snapmaker U1' + ('' if size == '0.4' else f' {size} nozzle')
        if size == '0.4': printers.append('Snapmaker U1 (0.4+0.6 nozzle)')
        if have:
            j = {'filament_extruder_variant': VAR, 'filament_max_volumetric_speed': [fmt(round(x, 1)) for x in vs]}
            if size == '0.4': title, printers, j = f'{name} @Snapmaker U1 0.4+0.6 nozzle', printers[1:], {}
            if T != num(first(h['nozzle_temperature'])): j['nozzle_temperature'] = [fmt(T)] * 2
            if T1 != num(first(h['nozzle_temperature_initial_layer'])): j['nozzle_temperature_initial_layer'] = [fmt(T1)] * 2
            if size != '0.4' and g.get('pressure_advance'): j['pressure_advance'] = two(g['pressure_advance'])
            if fam in ABRASIVE and (num(first(h.get('required_nozzle_HRC'))) or 0) < 40: j['required_nozzle_HRC'] = ['40']
            add('Snapmaker', title, have, j, printers); continue
        j = common(name, n)
        j['filament_extruder_variant'] = VAR
        j['filament_max_volumetric_speed'] = [fmt(round(x, 1)) for x in vs]
        fr = val(src, 'filament_flow_ratio') if 'U1' in TUNED.get(SRC.get(name, name), {}) else None
        if fr: j['filament_flow_ratio'] = [fmt(fr)] * 2
        j['nozzle_temperature'], j['nozzle_temperature_initial_layer'] = [fmt(T)] * 2, [fmt(T1)] * 2
        j['nozzle_temperature_range_low'], j['nozzle_temperature_range_high'] = [fmt(lo)], [fmt(hi)]
        for k in PLATES:
            x, gp = (n['s'].get('bed') if num(first(g.get(k))) else None) or val(src, k), num(first(g.get(k)))
            if k == 'textured_plate_temp' and not x and not gp: x = n['s'].get('bed') or val(src, 'hot_plate_temp')  # the plate the U1 comes with
            if x and gp is not None: j[k] = j[k + '_initial_layer'] = [fmt(min(x, 100))]
        for k in ('fan_min_speed', 'fan_max_speed', 'overhang_fan_speed', 'close_fan_the_first_x_layers', 'fan_cooling_layer_time', 'slow_down_layer_time'):
            x = n['s']['fan'] if 'fan' in n['s'] and k in ('fan_min_speed', 'fan_max_speed') else val(src, k)
            if x is not None: j[k] = [fmt(x)] * (2 if k.startswith('fan_m') else 1)
        j['required_nozzle_HRC'] = ['40' if fam in ABRASIVE else '3']
        for k, x in (('filament_is_support', fam in ('PVA', 'SUPPLA', 'SUPPA')), ('filament_soluble', fam == 'PVA')):
            if (first(g.get(k)) or '0') != '01'[x]: j[k] = ['01'[x]]
        add('Snapmaker', title, pn, j, printers)

# ---------------------------------------------------------------- write
for v in ('BBL', 'Prusa', 'Snapmaker'):
    d = f'{ROOT}/{v}/filament/{SUB}'; shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    for (pv, n), j in out.items():
        if pv == v:
            with open(f'{d}/{n}.json', 'w', encoding='utf-8', newline='\n') as f: f.write(json.dumps(j, indent='\t', ensure_ascii=False) + '\n')
# what a Bambu printer is told: the closest product in Bambu's catalog (docs/HLSD/filament_id.md, "Stand-ins")
CATALOG = json.load(open(f'{ROOT}/../printers/bambu_filament_ids.json'))['filaments']
NAMED = {r['name']: (k, r['bambu_id']) for k, r in CATALOG.items()}
CLOSEST = dict(PLA='Generic PLA', GLOW='Generic PLA', WOOD='Generic PLA', PVB='Generic PLA', SILK='Generic PLA Silk', PLACF='Generic PLA-CF', PETG='Generic PETG',
               PETGCF='Generic PETG-CF', ABS='Generic ABS', ASA='Generic ASA', ASACF='Bambu ASA-CF', PC='Generic PC', TPU='Generic TPU', TPU90='Generic TPU', TPUHF='Generic TPU',
               PA='Generic PA', PACF='Generic PA-CF', PETCF='Fiberon PET-CF', PPSCF='Generic PPS-CF', PVA='Generic PVA', SUPPLA='Bambu Support For PLA', SUPPA='Bambu Support For PA/PET')
SAME = {'Fiberon PA6-CF20': 'Fiberon PA6-CF', 'Fiberon PA6-GF25': 'Fiberon PA6-GF', 'Fiberon PA12-CF10': 'Fiberon PA12-CF', 'Fiberon PA612-CF15': 'Fiberon PA612-CF',
        'Fiberon PET-CF17': 'Fiberon PET-CF', 'Fiberon PETG-rCF08': 'Fiberon PETG-rCF'}  # the same spool under the name it had before
p = f'{ROOT}/../printers/bambu_filament_stand_ins.json'; stand = json.load(open(p))
stand['filaments'] = {k: r for k, r in stand['filaments'].items() if r['vendor'] != 'Polymaker'}
for n in sorted(FAM):
    ident = tool.generate_filament_id('Polymaker', kind(n), n)
    if ident not in CATALOG:
        other = SAME.get(n, CLOSEST[FAM[n]])
        stand['filaments'][ident] = dict(bambu_id=NAMED[other][1], vendor='Polymaker', type=kind(n), name=n, stands_in=other)
rows = ',\n'.join(f'    {json.dumps(k)}: {{ ' + ', '.join(f'{json.dumps(a)}: {json.dumps(x)}' for a, x in r.items()) + ' }' for k, r in stand['filaments'].items())
open(p, 'w').write(f'{{\n  "about": {json.dumps(stand["about"])},\n  "filaments": {{\n{rows}\n  }}\n}}\n')
import collections
print(len(out), collections.Counter(v for v, _ in out), len(FAM), 'filaments')
if REPORT: open(REPORT, 'w').write('\n'.join(notes) + '\n')
else: print('\n'.join(notes))
