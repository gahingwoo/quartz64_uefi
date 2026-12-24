#!/usr/bin/env python3
#
# What the TaishanPi 1M image supports and which settings it has, read from the
# build, for the release file FEATURES.json (Maskrom Studio, release notes).
#
#   scripts/features.py --tag <tag> [--out FEATURES.json]
#       After "make sdcard" with TARGET=RELEASE: reads the FFS files in
#       FVMAIN.Fv, the FixedAtBuild PCDs in the modules' AutoGen, the compiled
#       setup forms and the SPL's configuration. It fails when the image has no
#       ACPI tables, no "Armbian (U-Boot)", no Recovery key, or USB disk mode,
#       which has no USB ID of its own yet.
#   scripts/features.py --notes <FEATURES.json>
#       Prints the table for the release notes.
#
# The format is edk2-rk3576's (docs/dev/features-json.md there) and the readers
# of the build are the ones of its scripts/features.py. The board's key is
# "tspi1m", the name Maskrom Studio has for it.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent

import argparse
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import uuid

SCHEMA = 1            # FEATURES.json
SETTINGS_SCHEMA = 1   # its "settings"

PLATFORM_SETUP_CLASS = '93039971-8545-4b04-b45e-32eb8326040e'   # listed under Device Manager
FRONT_PAGE_CLASS = 'e58809f8-fbc1-48e2-883a-a30fdc4b441e'       # gEfiIfrFrontPageGuid: on the front page

FEATURES = [
    ('windows', 'Windows (ACPI tables)'),
    ('windowsGpuSwitch', 'Windows graphics driver switch'),
    ('armbianOnce', 'Armbian (U-Boot)'),
    ('hdmi', 'HDMI output'),
    ('dsi', 'MIPI DSI screen'),
    ('usbcDp', 'USB-C DisplayPort'),
    ('cpuIdle', 'CPU idle states'),
    ('fanControl', 'Fan control'),
    ('networkBoot', 'Network boot (PXE)'),
    ('httpBoot', 'HTTP boot'),
    ('secureBoot', 'Secure Boot'),
    ('recoveryKey', 'MaskROM with the RECOVERY key'),
    ('usbDiskMode', 'USB disk mode'),
]

# Used by edk2-rk3576 for pages this firmware does not have.
DEFAULT_FROM_PCD = {}
FORM_LIBRARIES = {'PlatformBootManagerLib': 'BdsDxe', 'SystemPickerLib': 'BdsDxe'}

# The Boot Settings page (edk2-extras SystemPickerLib) keeps its questions in a
# buffer, BootSettings, and writes them to variables that ConfigDxeHii.vfr
# declares.  A tool writes those, so each is listed as an option of its
# variable.  (buffer, field offset) -> the variable, and where it accepts more
# than the page offers.
BUFFER_VARIABLES = {
    ('BootSettings', 2): {'variable': 'BootStyle'},
    ('BootSettings', 3): {'variable': 'OsPickerTimeout', 'min': 0},     # 0: no list
}

# "Default System" on that page is made at run time, so it is not in the build.
# A tool sets DefaultBootOs, whose values are WBP_DEFAULT_* of SystemPickerLib's
# WindowsBootPlan.h; this board has no NVMe (2).
RUNTIME_VARIABLES = [{
    'variable': 'DefaultBootOs',
    'page': ('BootSettings', 2),
    'prompt': {'en-US': 'Default System', 'zh-Hans': '默认系统'},
    'default': 0,
    'values': [
        (0, 'Remembered', '记住的'),
        (1, 'Windows on eMMC', 'eMMC 上的 Windows'),
        (3, 'Windows on SD card', 'SD 卡上的 Windows'),
        (4, 'Windows on USB', 'USB 上的 Windows'),
        (5, 'Armbian (U-Boot)', 'Armbian (U-Boot)'),
        (255, 'Off', '关'),
    ],
}]

SIZES = {0: 1, 1: 2, 2: 4, 3: 8}    # IFR number types

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, 'Build', 'TaishanPi-1M', 'RELEASE_GCC')
IMAGE = 'TAISHANPI-1M_EFI.img'
FD_AT = 20480 * 512 + 0x100000      # the "uboot" partition, then the FIT's UEFI image
FD_CODE = 0x1E0000                  # Rk356x.fdf: the firmware, before the variables


def die(msg):
    print(f'features.py: {msg}', file=sys.stderr)
    sys.exit(1)


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def guid_str(b):
    return str(uuid.UUID(bytes_le=bytes(b)))


def fv_files(path):
    """The FFS file GUIDs of a firmware volume, in order."""
    d = open(path, 'rb').read()
    if d[40:44] != b'_FVH':
        die(f'{path} is not a firmware volume')
    fv_len = struct.unpack_from('<Q', d, 32)[0]
    hdr_len = struct.unpack_from('<H', d, 48)[0]
    ext = struct.unpack_from('<H', d, 52)[0]
    off = hdr_len
    if ext:
        off = ext + struct.unpack_from('<I', d, ext + 16)[0]
    out = []
    while True:
        off = (off + 7) & ~7
        if off + 24 > fv_len:
            break
        name = d[off:off + 16]
        if name == b'\xff' * 16:
            break
        attr = d[off + 19]
        size = int.from_bytes(d[off + 20:off + 23], 'little')
        if attr & 0x01:   # FFS_ATTRIB_LARGE_FILE
            size = struct.unpack_from('<Q', d, off + 24)[0]
        if size < 24:
            break
        if d[off + 18] != 0xF0:   # not a pad file
            out.append(guid_str(name))
        off += size
    return out


def guid_names(xref):
    names = {}
    for line in open(xref):
        p = line.split()
        if len(p) == 2 and re.match(r'^[0-9a-fA-F-]{36}$', p[0]):
            names.setdefault(p[0].lower(), p[1])
    return names


def parse_int(s):
    s = s.strip()
    s = re.sub(r'\(\s*(BOOLEAN|UINT8|UINT16|UINT32|UINT64)\s*\)', '', s)
    s = s.strip('() ')
    m = re.match(r'^(0x[0-9a-fA-F]+|\d+)(U|ULL|UL)?$', s)
    return int(m.group(1), 0) if m else None


def fixed_pcds(arch_dir, modules):
    """FixedAtBuild PCD values: name -> int or bytes, from the AutoGen files
    of the modules in the FV; None when two modules have different ones."""
    vals = {}
    for root, dirs, files in os.walk(arch_dir):
        if os.path.basename(root) != 'DEBUG' or 'AutoGen.h' not in files:
            continue
        mod = os.path.basename(os.path.dirname(root))
        if mod not in modules:
            continue
        h = open(os.path.join(root, 'AutoGen.h'), errors='replace').read()
        c = open(os.path.join(root, 'AutoGen.c'), errors='replace').read() if 'AutoGen.c' in files else ''
        arrays = {m.group(1): bytes(int(x, 0) for x in m.group(2).replace(' ', '').split(',') if x)
                  for m in re.finditer(r'const UINT8 _gPcd_FixedAtBuild_(\w+)\[\d+\] = \{([^}]*)\}', c)}
        for m in re.finditer(r'^#define _PCD_VALUE_(\w+)\s+(.+)$', h, re.M):
            name, v = m.group(1), m.group(2).strip()
            if '_gPcd_FixedAtBuild_' in v:
                val = arrays.get(name)
            else:
                val = parse_int(v)
            if val is None:
                continue
            # Modules may have their own value (the debug masks): no answer then.
            vals[name] = val if vals.get(name, val) == val else None
    return vals


def c_array_bytes(path, name_suffix):
    t = open(path, errors='replace').read()
    m = re.search(r'unsigned char (\w+' + name_suffix + r')\[\] = \{(.*?)\};', t, re.S)
    if not m:
        return None
    body = re.sub(r'//[^\n]*', '', m.group(2))
    return bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})', body))


def string_packages(path):
    """{language: {string id: text}} from a StrDefs.hpk."""
    d = open(path, 'rb').read()
    out, o = {}, 0
    while o + 4 <= len(d):
        h = struct.unpack_from('<I', d, o)[0]
        ln, typ = h & 0xFFFFFF, h >> 24
        if ln == 0:
            break
        if typ == 0x04:
            out.update(_strings(d[o:o + ln]))
        o += ln
    return out


def _strings(p):
    hdr = struct.unpack_from('<I', p, 4)[0]
    info = struct.unpack_from('<I', p, 8)[0]
    lang = p[46:p.index(b'\0', 46)].decode()
    s, sid, o = {}, 1, info

    def ucs2(o):
        e = o
        while p[e:e + 2] != b'\0\0':
            e += 2
        return p[o:e].decode('utf-16-le'), e + 2

    while o < len(p):
        t = p[o]
        if t == 0x00:      # END
            break
        elif t == 0x14:    # STRING_UCS2
            s[sid], o = ucs2(o + 1)
            sid += 1
        elif t == 0x15:    # STRING_UCS2_FONT
            s[sid], o = ucs2(o + 2)
            sid += 1
        elif t == 0x16:    # STRINGS_UCS2
            n = struct.unpack_from('<H', p, o + 1)[0]
            o += 3
            for _ in range(n):
                s[sid], o = ucs2(o)
                sid += 1
        elif t == 0x17:    # STRINGS_UCS2_FONT
            n = struct.unpack_from('<H', p, o + 2)[0]
            o += 4
            for _ in range(n):
                s[sid], o = ucs2(o)
                sid += 1
        elif t == 0x20:    # DUPLICATE
            s[sid] = s.get(struct.unpack_from('<H', p, o + 1)[0], '')
            sid += 1
            o += 3
        elif t == 0x21:    # SKIP2
            sid += struct.unpack_from('<H', p, o + 1)[0]
            o += 3
        elif t == 0x22:    # SKIP1
            sid += p[o + 1]
            o += 2
        elif t == 0x30:    # EXT1
            o += p[o + 2]
        elif t == 0x31:    # EXT2
            o += struct.unpack_from('<H', p, o + 2)[0]
        elif t == 0x32:    # EXT4
            o += struct.unpack_from('<I', p, o + 2)[0]
        elif t == 0x40:    # FONT
            o += struct.unpack_from('<H', p, o + 2)[0]
        else:
            die(f'unknown string block 0x{t:02x}')
    # \wide and \narrow in the .uni files are U+FFF1 and U+FFF2.
    clean = {k: re.sub('[￰-￲]', '', v) for k, v in s.items()}
    return {lang: clean}


def attr_names(a):
    return [n for bit, n in ((1, 'NV'), (2, 'BS'), (4, 'RT'), (8, 'RO')) if a & bit]


def decode_ifr(ifr, strings, module):
    """Questions on EFI variable stores in one compiled formset."""
    def text(sid):
        r = {lang: tbl.get(sid) for lang, tbl in strings.items() if tbl.get(sid)}
        return r or None

    def en(sid):
        t = text(sid) or {}
        return t.get('en-US') or next(iter(t.values()), None)

    varstores, forms, refs, questions, omitted, buffers = {}, {}, [], [], [], {}
    formset = None
    stack = []          # (opcode, payload) for each open scope
    form = None
    q = None            # the question whose scope is open
    cond = []           # the expression opcodes after the last suppressif
    o = 0
    while o < len(ifr):
        op = ifr[o]
        ln = ifr[o + 1] & 0x7F
        scope = ifr[o + 1] & 0x80
        b = ifr[o:o + ln]
        if ln < 2:
            die(f'{module}: bad IFR at {o}')
        item = None
        in_expr = bool(stack) and stack[-1][0] == 'expr'
        if not is_expr(op) and not (op == 0x29 and in_expr):
            for k, p in stack:
                if k in ('suppress', 'grayout'):
                    p['open'] = False
        if op == 0x0E:      # FORM_SET
            classes = [guid_str(b[23 + 16 * i:39 + 16 * i]) for i in range(b[22] & 3)]
            formset = {'guid': guid_str(b[2:18]), 'title': en(struct.unpack_from('<H', b, 18)[0]),
                       'setup': PLATFORM_SETUP_CLASS in classes, 'frontPage': FRONT_PAGE_CLASS in classes}
        elif op == 0x26:    # VARSTORE_EFI
            vid = struct.unpack_from('<H', b, 2)[0]
            name = b[26:b.index(b'\0', 26)].decode()
            varstores[vid] = {'name': name, 'guid': guid_str(b[4:20]),
                              'attributes': struct.unpack_from('<I', b, 20)[0],
                              'size': struct.unpack_from('<H', b, 24)[0]}
        elif op == 0x24:    # VARSTORE (buffer, through a driver's config access)
            vid = struct.unpack_from('<H', b, 18)[0]
            varstores[vid] = None
            buffers[vid] = b[22:b.index(b'\0', 22)].decode()
        elif op == 0x01:    # FORM
            fid, title = struct.unpack_from('<HH', b, 2)
            form = fid
            forms[fid] = en(title)
            item = ('form', fid)
        elif op == 0x0F and form is not None:   # REF (goto)
            if ln >= 15:
                to_formset = guid_str(b[17:33]) if ln >= 33 else None
                if to_formset is None or (formset and to_formset == formset['guid']):
                    refs.append((form, struct.unpack_from('<H', b, 13)[0]))
        elif op in (0x05, 0x06, 0x07, 0x1C, 0x23):   # ONE_OF CHECKBOX NUMERIC STRING ORDERED_LIST
            prompt, _help, qid, vid, voff, qflags = struct.unpack_from('<HHHHHB', b, 2)
            kind = {0x05: 'oneof', 0x06: 'checkbox', 0x07: 'numeric', 0x1C: 'string', 0x23: 'orderedlist'}[op]
            q = {'kind': kind, 'prompt_id': prompt, 'vid': vid, 'offset': voff, 'form': form, 'buffer': buffers.get(vid),
                 'reset': bool(qflags & 0x10), 'readonly': bool(qflags & 0x01), 'options': [],
                 'suppress': [p['ops'] for k, p in stack if k == 'suppress'],
                 'grayout': [p['ops'] for k, p in stack if k == 'grayout']}
            q['prompt'] = text(prompt) or {}
            q['prompt_text'] = q['prompt'].get('en-US') or f'question {prompt}'
            if op in (0x05, 0x07):
                f = b[13]
                w = SIZES[f & 0x0F]
                q['width'] = w
                q['min'], q['max'], q['step'] = struct.unpack_from('<' + 'BHIQ'[[1, 2, 4, 8].index(w)] * 3, b, 14)
                q['hex'] = (f & 0x30) == 0x20
            elif op == 0x06:
                q['width'] = 1
                if b[13] & 0x01:
                    q['default'] = 1
                else:
                    q.setdefault('default', 0)
            elif op == 0x1C:
                q['minSize'], q['maxSize'] = b[13], b[14]
                q['width'] = b[14] * 2
            elif op == 0x23:
                q['containers'] = b[13]
            questions.append(q)
            item = ('q', q)
        elif op == 0x09 and q is not None:   # ONE_OF_OPTION
            sid, flags, typ = struct.unpack_from('<HBB', b, 2)
            if typ <= 3:
                v = int.from_bytes(b[6:6 + SIZES[typ]], 'little')
            elif typ == 4:
                v = b[6]
            else:
                v = None
            q['options'].append({'value': v, 'label': text(sid)})
            if q['kind'] == 'orderedlist' and typ <= 3:
                q['elem'] = SIZES[typ]
            if flags & 0x10 and v is not None:
                q['default'] = v
        elif op == 0x5B and q is not None:   # DEFAULT
            did, typ = struct.unpack_from('<HB', b, 2)
            if did == 0:
                if typ <= 3:
                    q['default'] = int.from_bytes(b[5:5 + SIZES[typ]], 'little')
                elif typ == 4:
                    q['default'] = b[5]
                elif typ == 0x08 and scope:   # OTHER: an expression follows
                    q['default_expr'] = []
            item = ('default', None)
        elif op == 0x2B and q is not None and 'default_expr' in q and not q.get('default_done'):   # GET
            vid, voff, vtyp = struct.unpack_from('<HHB', b, 2)
            q['default_expr'].append((vid, voff, vtyp))
        elif op == 0x0A:    # SUPPRESS_IF
            item = ('suppress', {'ops': [], 'open': True})
        elif op == 0x19:    # GRAY_OUT_IF
            item = ('grayout', {'ops': [], 'open': True})
        elif is_expr(op):
            cond = next((p for k, p in reversed(stack) if k != 'expr'), None) if stack else None
            if cond is not None and isinstance(cond, dict) and cond.get('open'):
                cond['ops'].append(b)
            item = ('expr', None)
        elif op == 0x29:    # END
            if stack:
                kind, payload = stack.pop()
                if kind == 'q':
                    q = None
                elif kind == 'form':
                    form = None
                elif kind == 'default' and q is not None and 'default_expr' in q:
                    q['default_done'] = True
            o += ln
            continue
        if scope:
            stack.append(item if item else ('other', None))
        o += ln

    return formset, varstores, forms, refs, questions


def is_expr(op):
    return 0x12 <= op <= 0x18 or 0x20 <= op <= 0x22 or op in (0x2A, 0x2B, 0x64) or (0x2D <= op <= 0x5A and op != 0x3F)


def expr_text(ops, varstores, qids):
    """An IFR expression (postfix) as text, or None when it uses an opcode
    this does not know."""
    st = []
    bin_ops = {0x15: 'and', 0x16: 'or', 0x2F: '==', 0x30: '!=', 0x31: '>', 0x32: '>=', 0x33: '<', 0x34: '<=',
               0x35: '&', 0x36: '|', 0x3A: '+', 0x3B: '-'}
    try:
        for b in ops:
            op = b[0]
            if op == 0x12:      # EQ_ID_VAL
                qid, val = struct.unpack_from('<HH', b, 2)
                v = qids.get(qid)
                if not v:
                    return None
                st.append(f'{v[0]}@{v[1]} == {val}')
            elif op == 0x2B:    # GET
                vid, voff = struct.unpack_from('<HH', b, 2)
                vs = varstores.get(vid)
                if not vs:
                    return None
                st.append(f'{vs["name"]}@{voff}')
            elif op in (0x42, 0x43, 0x44, 0x45):
                st.append(str(int.from_bytes(b[2:2 + (1, 2, 4, 8)[op - 0x42]], 'little')))
            elif op == 0x46:
                st.append('true')
            elif op == 0x47:
                st.append('false')
            elif op == 0x52:
                st.append('0')
            elif op == 0x53:
                st.append('1')
            elif op == 0x17:
                st.append(f'not ({st.pop()})')
            elif op in bin_ops:
                r, l = st.pop(), st.pop()
                st.append(f'({l} {bin_ops[op]} {r})')
            else:
                return None
    except IndexError:
        return None
    if len(st) != 1:
        return None
    t = st[0]
    return t[1:-1] if t.startswith('(') and t.endswith(')') and t.count('(') == 1 else t


def settings_from_formset(formset, varstores, forms, refs, questions, pcds, module, strings_qid, efivars):
    parent = {}
    for frm, to in refs:
        if to != frm and to not in parent:
            parent[to] = frm

    def path(fid):
        chain = []
        seen = set()
        while fid is not None and fid not in seen:
            seen.add(fid)
            chain.append(forms.get(fid))
            fid = parent.get(fid)
        chain.reverse()
        # A front page formset is a top-level entry (UiApp lists it there,
        # and also under Device Manager when it has both classes).
        top = ['Device Manager'] if formset['setup'] and not formset['frontPage'] else []
        if not chain or chain[0] != formset['title']:
            top.append(formset['title'])
        return top + [c for c in chain if c]

    out, omitted = [], []
    for q in questions:
        if q['prompt_id'] == 0:
            continue   # made by the VFR compiler for "ideqval Var == n"; not on any page
        vs = varstores.get(q['vid'])
        label = q['prompt_text']
        field = (q['buffer'], q['offset'])
        mapped = BUFFER_VARIABLES.get(field) if not vs else None
        if mapped:
            vs = efivar(efivars, mapped['variable'], q['width'], module, field)
            q = dict(q, offset=0, **{k: v for k, v in mapped.items() if k in ('min', 'max')})
        if not vs:
            omitted.append({'prompt': label, 'module': module,
                            'reason': 'not stored in an EFI variable of its own (a driver handles it through HII config access)'
                            if q['vid'] in varstores else 'not stored in a variable'})
            continue
        if q['kind'] == 'orderedlist':
            q['width'] = q['containers'] * q.get('elem', 1)
        default = q.get('default')
        source = 'form'
        if q.get('default_expr'):
            (dvid, doff, _t), = q['default_expr'][:1]
            dvs = varstores.get(dvid)
            pcd = DEFAULT_FROM_PCD.get(dvs['name']) if dvs else None
            val = pcds.get(pcd) if pcd else None
            if isinstance(val, bytes) and doff + q['width'] <= len(val):
                default = int.from_bytes(val[doff:doff + q['width']], 'little')
                source = f'{pcd} (through the variable {dvs["name"]})'
            else:
                default = None
        if default is None and q['kind'] not in ('string',):
            omitted.append({'prompt': label, 'variable': vs['name'], 'module': module,
                            'reason': 'its default could not be read from the build'})
            continue
        s = {
            'id': vs['name'] if q['offset'] == 0 and q['width'] == vs['size'] else f'{vs["name"]}@{q["offset"]}',
            'prompt': q['prompt'],
            'menu': path(q['form']),
            'variable': {'name': vs['name'], 'guid': vs['guid'], 'attributes': vs['attributes'],
                         'attributeNames': attr_names(vs['attributes']), 'size': vs['size']},
            'standalone': q['offset'] == 0 and q['width'] == vs['size'],
            'offset': q['offset'],
            'width': q['width'],
            'type': q['kind'],
            'resetRequired': q['reset'],
        }
        if q['kind'] == 'string':
            s['minChars'], s['maxChars'] = q['minSize'], q['maxSize']
            s['encoding'] = 'UCS-2, NUL-terminated'
            s['default'] = ''
            source = 'empty string (forms have no default for strings)'
        else:
            s['default'] = default
        s['defaultSource'] = source
        if q['kind'] in ('oneof', 'orderedlist'):
            s['values'] = q['options']
        elif q['kind'] == 'checkbox':
            s['values'] = [{'value': 0, 'label': {'en-US': 'Disabled'}}, {'value': 1, 'label': {'en-US': 'Enabled'}}]
        elif q['kind'] == 'numeric':
            s['min'], s['max'], s['step'] = q['min'], q['max'], q['step']
        if q['kind'] == 'orderedlist':
            s['elementWidth'] = q.get('elem', 1)
            s['containers'] = q['containers']
        for key, groups in (('hiddenWhen', q['suppress']), ('grayedOutWhen', q['grayout'])):
            conds = [expr_text(g, varstores, strings_qid) or 'expression not decoded' for g in groups if g]
            if conds:
                s[key] = conds
        # "<X>Supported" variables are written at boot by RK3576Dxe from
        # Pcd<X>Supported where there is one; some are probed at boot.
        for c in s.get('hiddenWhen', []):
            m = re.fullmatch(r'(\w+Supported)@0 == 0', c)
            if m:
                v = pcds.get('Pcd' + m.group(1))
                s['boardSupport'] = {'variable': m.group(1), 'pcd': 'Pcd' + m.group(1), 'value': bool(v)} if v is not None \
                    else {'variable': m.group(1), 'pcd': None, 'value': None}
        if mapped:
            s['module'], s['formset'] = vs['module'], vs['formset']
        out.append(s)
        for r in RUNTIME_VARIABLES:
            if mapped and r['page'] == field:
                out.append(runtime_option(r, efivars, pcds, s['menu'], module, field))
    return out, omitted


def efivar(efivars, name, width, module, field):
    """The efivarstore named name, which a buffer field stands for."""
    vs = efivars.get(name)
    if not vs or vs['size'] != width:
        die(f'{module}: {field[0]}@{field[1]} stands for {name}, which no compiled form '
            f'declares as an efivarstore of {width} bytes (BUFFER_VARIABLES, RUNTIME_VARIABLES)')
    return vs


def runtime_option(r, efivars, pcds, menu, module, field):
    vs = efivar(efivars, r['variable'], 1, module, field)
    return {
        'id': vs['name'],
        'prompt': r['prompt'],
        'menu': menu,
        'variable': {'name': vs['name'], 'guid': vs['guid'], 'attributes': vs['attributes'],
                     'attributeNames': attr_names(vs['attributes']), 'size': vs['size']},
        'standalone': True,
        'offset': 0,
        'width': 1,
        'type': 'oneof',
        'resetRequired': False,
        'default': r['default'],
        'defaultSource': 'SystemPickerLib',
        'values': [{'value': v, 'label': {'en-US': en, 'zh-Hans': zh}} for v, en, zh in r['values']],
        'module': vs['module'],
        'formset': vs['formset'],
    }


def hii_settings(arch_dir, modules, pcds, stores=None):
    """The settings of the compiled setup forms.  With stores, also appends
    (module, module source directory, efivarstore) for every efivarstore."""
    compiled = []
    for root, dirs, files in sorted(os.walk(arch_dir)):
        if os.path.basename(root) != 'DEBUG':
            continue
        moddir = os.path.dirname(root)
        mod = os.path.basename(moddir)
        if mod not in modules and FORM_LIBRARIES.get(mod) not in modules:
            continue
        for f in sorted(files):
            if not f.endswith('.c') or f == 'AutoGen.c':
                continue
            p = os.path.join(root, f)
            with open(p, errors='replace') as fh:
                if 'vfrcompiler utility' not in fh.read(300):
                    continue
            data = c_array_bytes(p, 'Bin')
            if not data:
                continue
            ifr = data[8:]   # array length, package header
            outdir = os.path.join(moddir, 'OUTPUT')
            hpk = [x for x in os.listdir(outdir) if x.endswith('StrDefs.hpk')] if os.path.isdir(outdir) else []
            strings = string_packages(os.path.join(outdir, hpk[0])) if hpk else {}
            decoded = decode_ifr(ifr, strings, mod)
            if not decoded[0]:
                continue
            if stores is not None:
                src = os.path.relpath(os.path.dirname(moddir), arch_dir)
                stores += [(mod, src, v) for v in decoded[1].values() if v]
            compiled.append((mod, ifr, decoded))
    return forms_settings(compiled, pcds)


def forms_settings(compiled, pcds):
    """The settings of [(module, IFR, decode_ifr's result)], all formsets
    together: a buffer field (BUFFER_VARIABLES) takes its variable from
    another formset's efivarstore."""
    settings, omitted = [], []
    efivars = {v['name']: dict(v, module=mod, formset=d[0]['guid'])
               for mod, _ifr, d in compiled for v in d[1].values() if v}
    for mod, ifr, (formset, varstores, forms, refs, questions) in compiled:
        qid = qid_map(ifr, varstores)
        s, om = settings_from_formset(formset, varstores, forms, refs, questions, pcds, mod, qid, efivars)
        for x in s:
            x.setdefault('module', mod)
            x.setdefault('formset', formset['guid'])
        settings += s
        omitted += om
    # A declared store with no option means the page was not found (0.6.1
    # shipped without these three, and Maskrom Studio could not set them).
    ids = {x['id'] for x in settings}
    lost = [n for n in [m['variable'] for m in BUFFER_VARIABLES.values()] + [r['variable'] for r in RUNTIME_VARIABLES]
            if n in efivars and n not in ids]
    if lost:
        die('efivarstores with no option (is the Boot Settings form in the build?): ' + ', '.join(lost))
    return settings, omitted


def qid_map(ifr, varstores):
    """Question id -> (variable name, offset), including the questions the
    VFR compiler makes for "ideqval Var == n" on a variable with no question,
    and the buffer fields BUFFER_VARIABLES maps to a variable."""
    m, buffers, o = {}, {}, 0
    while o < len(ifr):
        op, ln = ifr[o], ifr[o + 1] & 0x7F
        if op == 0x24:
            buffers[struct.unpack_from('<H', ifr, o + 18)[0]] = ifr[o + 22:ifr.index(b'\0', o + 22)].decode()
        if op in (0x05, 0x06, 0x07, 0x1C, 0x23, 0x0F) and ln >= 13:
            _p, _h, qid, vid, voff = struct.unpack_from('<HHHHH', ifr, o + 2)
            vs = varstores.get(vid)
            mapped = BUFFER_VARIABLES.get((buffers.get(vid), voff))
            if vs:
                m[qid] = (vs['name'], voff)
            elif mapped:
                m[qid] = (mapped['variable'], 0)
        o += ln
    return m


def cell(v):
    if not v['built']:
        return 'no'
    if v.get('default') == 'off':
        return 'yes, off by default'
    return 'yes'


def notes_table(doc):
    boards = list(doc['boards'])
    rows = ['| Feature | ' + ' | '.join(boards) + ' |', '|---|' + '---|' * len(boards)]
    for key, label in FEATURES:
        rows.append(f'| {label} | ' + ' | '.join(cell(doc['boards'][b]['features'][key]) for b in boards) + ' |')
    return '\n'.join(rows) + '\n'


def spl_config():
    path = os.path.join(ROOT, 'Build', 'spl-tspi1m', 'spl.config')
    conf = {}
    for line in open(path):
        m = re.match(r'^(CONFIG_\w+)=(.*)$', line.strip())
        if m:
            conf[m.group(1)] = m.group(2)
    return conf


def board(tag):
    fvdir = os.path.join(BUILD, 'FV')
    names = guid_names(os.path.join(fvdir, 'Guid.xref'))
    modules = {names.get(g, g) for g in fv_files(os.path.join(fvdir, 'FVMAIN.Fv'))}
    has = lambda m: m in modules
    pcds = fixed_pcds(os.path.join(BUILD, 'AARCH64'), modules)

    def pcd(name):
        if pcds.get(name) is None:
            die(f'{name} is not in the build, or not the same everywhere')
        return pcds[name]
    on_off = lambda v: 'on' if v else 'off'

    with open(os.path.join(ROOT, IMAGE), 'rb') as f:
        image = f.read()
    with open(os.path.join(fvdir, 'RK356X_EFI.fd'), 'rb') as f:
        fd = f.read()
    if image[FD_AT:FD_AT + FD_CODE] != fd[:FD_CODE]:
        die(f'{IMAGE} does not hold Build/TaishanPi-1M/RELEASE_GCC/FV/RK356X_EFI.fd')
    with open(os.path.join(fvdir, 'FVMAIN.Fv'), 'rb') as f:
        fvmain = f.read()
    if tag.encode('utf-16-le') + b'\0\0' not in fvmain:
        die(f'the firmware does not call itself {tag}: build it with FW_VERSION={tag}')

    spl = spl_config()
    idb = image[64 * 512:8192 * 512]
    once = spl.get('CONFIG_SPL_ROCKCHIP_ARMBIAN_ONCE') == 'y' and b'ArmbianOnce/1' in idb
    key = spl.get('CONFIG_SPL_ROCKCHIP_DNL_KEY') == 'y' and b'RecoveryKey/1' in idb
    net = pcd('PcdNetworkStackEnabledDefault')
    acpi = has('PlatformAcpiDxe') and has('AcpiTableDxe')
    f = {
        # On once "System Table Selection" is ACPI or ACPI + Devicetree.
        'windows': {'built': acpi, 'default': on_off(pcd('PcdSystemTableModeDefault') != 2),
                    'configTableDefault': {0: 'acpi', 1: 'acpi+fdt', 2: 'fdt'}.get(pcd('PcdSystemTableModeDefault'))},
        'windowsGpuSwitch': {'built': acpi and bool(pcd('PcdGpuAcpiPowerOn'))},
        'armbianOnce': {'built': has('ArmbianOnce') and once, 'uefiApp': has('ArmbianOnce'),
                        'splBuilt': once, 'splTagInImage': once, 'requestOn': 'emmc', 'splSdRequest': False},
        'hdmi': {'built': has('DisplayDxe')},
        'dsi': {'built': has('DisplayDxe') and has('TouchKeysDxe')},
        'usbcDp': {'built': False},
        'cpuIdle': {'built': False},
        'fanControl': {'built': False},
        'networkBoot': {'built': has('UefiPxeBcDxe'), 'default': on_off(net and pcd('PcdNetworkStackPxeBootEnabledDefault'))},
        'httpBoot': {'built': has('HttpBootDxe'), 'default': on_off(net and pcd('PcdNetworkStackHttpBootEnabledDefault'))},
        'secureBoot': {'built': has('SecureBootConfigDxe')},
        'recoveryKey': {'built': key},
        'usbDiskMode': {'built': has('UsbDiskModeDxe')},
    }
    for v in f.values():
        if not v['built']:
            v.pop('default', None)
    lost = [k for k in ('windows', 'armbianOnce', 'hdmi', 'dsi', 'recoveryKey') if not f[k]['built']]
    if lost:
        die('the image should have, and does not: ' + ', '.join(lost))
    if f['usbDiskMode']['built'] or any(image[60 * 512:64 * 512]):
        die('USB disk mode or its card at sector 60 is in the image: it has no USB ID of its own yet, not for a release')

    options, omitted = hii_settings(os.path.join(BUILD, 'AARCH64'), modules, pcds)
    # What Maskrom Studio writes for a Windows installation (its system-table.ts).
    for name in ('SystemTableMode', 'CpuClock', 'CustomCpuClock', 'CpuClockLimit'):
        o = next((o for o in options if o['id'] == name), None)
        if not o or o['width'] != 4 or o['variable']['attributes'] != 7 \
                or o['variable']['guid'] != 'cd7cc258-31db-22e6-9f22-63b0b8eed6b5':
            die(f'{name} is not the variable Maskrom Studio writes: {o and o["variable"]}')
    values = lambda name: {v['value'] for o in options if o['id'] == name for v in o['values']}
    if 1 not in values('SystemTableMode') or 3 not in values('CpuClock') \
            or 1416 not in values('CustomCpuClock') & values('CpuClockLimit'):
        die('System Table Selection or the CPU clock lost a value that Maskrom Studio writes')

    commit = subprocess.run(['git', '-C', ROOT, 'rev-parse', 'HEAD'], capture_output=True, text=True, check=True).stdout.strip()
    return {'schema': SCHEMA, 'tag': tag, 'assetVersion': tag, 'commit': commit, 'boards': {'tspi1m': {
        'firmwareVersion': tag, 'bootMedium': 'emmc',
        'spl': {'built': True, 'armbianOnce': once, 'armbianOnceSdRequest': False, 'recoveryKey': key},
        'features': f,
        'settings': {'schema': SETTINGS_SCHEMA, 'options': options, 'omitted': omitted},
        'images': [{'file': IMAGE + '.gz', 'medium': 'emmc', 'uncompressedSize': len(image),
                    'uncompressedSha256': hashlib.sha256(image).hexdigest()}],
    }}}


def main():
    ap = argparse.ArgumentParser(description='What the TaishanPi 1M image supports, from the build.')
    ap.add_argument('--tag')
    ap.add_argument('--out', default='FEATURES.json')
    ap.add_argument('--notes', metavar='FEATURES.json')
    a = ap.parse_args()
    if a.notes:
        sys.stdout.write(notes_table(json.load(open(a.notes))))
        return
    if not a.tag:
        ap.error('--tag is missing')
    doc = board(a.tag)
    with open(a.out, 'w') as fh:
        json.dump(doc, fh, indent=2, ensure_ascii=False)
        fh.write('\n')
    b = doc['boards']['tspi1m']
    print(f'{a.out}: ' + ', '.join(k for k, v in b['features'].items() if v['built'])
          + f'; {len(b["settings"]["options"])} settings, {len(b["settings"]["omitted"])} not listed')


if __name__ == '__main__':
    main()
