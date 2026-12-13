# -*- coding: utf-8 -*-
"""Gera Keytrace.esp (v0.31.3): os 4 efeitos de magia 0x801..0x804 que os pacotes DAR/OAR (DtryKeyUtil) testam com
   HasMagicEffect, SEM condicoes e SEM feiticos. Quem responde a essas perguntas e a SoftTargetLE.dll (so para o jogador),
   por isso os efeitos nunca precisam de estar activos. O ESP original trazia 4 habilidades e 7 condicoes por efeito.
   Uso: python tools/make_keytrace_esp.py  ->  dist/Data/Keytrace.esp   (mestre Skyrim.esm; FormIDs locais 000801..000804)"""
import os, struct

DATA = bytes.fromhex('009e02000000000000000000ffffffffffffffff000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001000000ffffffff00000000000000000000000000000000ffffffff00000000000000000000000000000000000000000000803f000000000000000000000000000000000000000000000000000000000000000000000000')

def sub(tag, payload): return tag + struct.pack('<H', len(payload)) + payload
def rec(tag, fid, payload): return tag + struct.pack('<IIIIHH', len(payload), 0, fid, 0, 0x2B, 0) + payload

hedr = struct.pack('<fII', 0.94, 5, 0x805)      # 4 MGEF + 1 grupo; proximo id livre
tes4 = rec(b'TES4', 0, sub(b'HEDR', hedr) + sub(b'CNAM', b'SoftTarget LE\x00') + sub(b'MAST', b'Skyrim.esm\x00') + sub(b'DATA', b'\x00' * 8) + sub(b'INTV', struct.pack('<I', 1)))
mg = b''
for i, nm in enumerate((b'ForwardMGEF', b'LeftMGEF', b'BackwardMGEF', b'RightMGEF')):
    mg += rec(b'MGEF', 0x01000801 + i, sub(b'EDID', nm + b'\x00') + sub(b'FULL', nm + b'\x00') + sub(b'DATA', DATA) + sub(b'DNAM', b'\x00'))
grup = b'GRUP' + struct.pack('<I', 24 + len(mg)) + b'MGEF' + struct.pack('<IHHI', 0, 0x2B, 0, 0) + mg
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dist', 'Data')
os.makedirs(root, exist_ok=True)
with open(os.path.join(root, 'Keytrace.esp'), 'wb') as f: f.write(tes4 + grup)
print('Keytrace.esp: 4 efeitos (801..804) sem condicoes nem feiticos')
