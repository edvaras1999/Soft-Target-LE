# -*- coding: utf-8 -*-
"""Gera SoftTarget.esp (o ESP principal do mod: so a quest do menu MCM; mestre Skyrim.esm), sem Creation Kit.
   Uso: python tools/make_softtarget_esp.py  ->  dist/Data/SoftTarget.esp
   Forma 0x800: quest SoftTargetMCMQuest (VMAD com o script SoftTargetMCM). Desde a v0.31.0 ja nao ha shaders nem feiticos (o Instinto saiu)."""
import os, struct

TES4_HEX = '544553346f0000000000000000000000000000002b000000484544520c00d7a3703f0200000001080000434e414d0b00536f667454617267657400534e414d1d00536f6674546172676574204c45202d20696e2d67616d65206d656e75004d4153540b00536b7972696d2e65736d004441544108000000000000000000494e5456040001000000'
QUST_GRUP_HEX = '47525550a10000005155535400000000000000002b00000051555354710000000000000000080001000000002b000000454449441300536f66745461726765744d434d517565737400564d41441f000500020001000d00536f66745461726765744d434d0000000200000000000046554c4c0b00536f667454617267657400444e414d0c001101001200000000000000004e4558540000414e414d040000000000'

tes4 = bytearray(bytes.fromhex(TES4_HEX))
h = bytes(tes4).index(b'HEDR') + 6
struct.pack_into('<fII', tes4, h, 0.94, 2, 0x801)     # registos + grupos (sem o TES4): grupo QUST + quest; proximo id livre
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dist', 'Data')
os.makedirs(root, exist_ok=True)
with open(os.path.join(root, 'SoftTarget.esp'), 'wb') as f: f.write(bytes(tes4) + bytes.fromhex(QUST_GRUP_HEX))
print('SoftTarget.esp: quest do MCM apenas')
