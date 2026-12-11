# -*- coding: utf-8 -*-
"""Gera SoftTarget.esp (o ESP principal: a quest do MCM + os shaders do Instinto) e as texturas, sem Creation Kit.
   Uso: python tools/make_softtarget_esp.py  ->  dist/Data/SoftTarget.esp + dist/Data/Textures/...
   Formas: 0x800 quest do MCM (SoftTargetMCMQuest, igual a versoes anteriores);
           0x801 + nivel*4 + cor = shaders do Instinto: nivel 0 = 10%, 1 = 20%; cor 0 verde, 1 laranja, 2 vermelho, 3 branco.
   Tecnica e dados de base dos shaders adaptados do Better Looting (licenca MIT) / Highlight Objects."""
import os, struct

BASE_DATA = bytes.fromhex(
    '4e0000000500000001000000030000001f1f1f000000000000000000000000000000003f0000403f'
    'cdcccc3d00000000000000000000c03fd4af37000000000000000000000000000000000000000000'
    '0000803f0000803f0000000002000000050000000100000004000000020000000000803ecdcccc3d'
    '00000000000048420000a0410000c04000000000000000000000000000000000000000c000000000'
    '000080c00000c0c0000040c00000004000001041000000000000803f24242400ffffff0086868600'
    '000000000000803e00000000000000003333b33e0000803f0000000000000000000034430000a041'
    '0000204100000000000000000000204100007f430000000000000000ffffff000000000002000000'
    '02000000cdcccc3dcdcccc3d0000803f0000803f0000803f0000803f00000000ffffff00a3a3a300'
    '0000803f0000803f0000803f000000000000003f0000c03f0000803f000000000000000000000000'
    '0000000000000000000000000000000000000000000000004e000000000040400000004000000000'
)
TES4_HEX = '544553346f0000000000000000000000000000002b000000484544520c00d7a3703f0200000001080000434e414d0b00536f667454617267657400534e414d1d00536f6674546172676574204c45202d20696e2d67616d65206d656e75004d4153540b00536b7972696d2e65736d004441544108000000000000000000494e5456040001000000'
QUST_GRUP_HEX = '47525550a10000005155535400000000000000002b00000051555354710000000000000000080001000000002b000000454449441300536f66745461726765744d434d517565737400564d41441f000500020001000d00536f66745461726765744d434d0000000200000000000046554c4c0b00536f667454617267657400444e414d0c001101001200000000000000004e4558540000414e414d040000000000'
COLORS = [('Green', (0, 255, 102)), ('Orange', (255, 140, 0)), ('Red', (255, 40, 40)), ('White', (255, 255, 255))]
LEVELS = [(0.10, 26), (0.20, 51)]      # (fator da paleta, alfa)

def c565(r, g, b): return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
def dds(w, h, col):
    data = struct.pack('<HHI', col, col, 0) * ((w // 4) * (h // 4))
    return (b'DDS ' + struct.pack('<7I', 124, 0x81007, h, w, len(data), 0, 0) + b'\x00' * 44 +
            struct.pack('<2I4s5I', 32, 4, b'DXT1', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x1000, 0, 0, 0, 0)) + data
def sub(tag, data=b''): return tag.encode() + struct.pack('<H', len(data)) + data
def z(s): return s.encode('latin1') + b'\x00'
def rec(tag, fid, subs):
    body = b''.join(subs)
    return tag.encode() + struct.pack('<IIIIHH', len(body), 0, fid, 0, 43, 0) + body

def shader_data(rgb, alpha):
    d = bytearray(BASE_DATA); r, g, b = rgb
    d[0x10:0x14] = bytes((r, g, b, alpha))
    struct.pack_into('<f', d, 0x20, 0.01)
    struct.pack_into('<f', d, 0x34, 1.0)
    d[0x38:0x3C] = bytes((r, g, b, alpha))
    struct.pack_into('<f', d, 0x3C, 0.1)
    struct.pack_into('<f', d, 0x40, 60.0)      # alfa total ate acabar a duracao dada ao tocar
    struct.pack_into('<f', d, 0x44, 0.3)
    struct.pack_into('<f', d, 0x48, 0.0)
    struct.pack_into('<f', d, 0x54, 1.0)
    struct.pack_into('<f', d, 0x58, 1.0)
    for off in (0x10C, 0x138, 0x13C): d[off:off + 3] = bytes((r, g, b))
    return bytes(d)

OWN = 0x01000000
efsh = []
for li, (fac, alpha) in enumerate(LEVELS):
    for ci, (name, rgb) in enumerate(COLORS):
        efsh.append(rec('EFSH', OWN | (0x801 + li * 4 + ci), [
            sub('EDID', z('SoftTarget_Instinct_L%d_%s' % (li, name))),
            sub('ICON', u'Effects\\Gradients\\SoftTarget_Fill.dds'.encode('latin1') + b'\x00'),
            sub('ICO2', b'\x00'), sub('NAM7', b'\x00'),
            sub('NAM8', (u'Effects\\Gradients\\SoftTarget_%s_L%d.dds' % (name, li)).encode('latin1') + b'\x00'),
            sub('NAM9', b'\x00'), sub('DATA', shader_data(rgb, alpha))]))
body = b''.join(efsh)
def grp(label, body):
    return b'GRUP' + struct.pack('<I', len(body) + 24) + label + struct.pack('<IHHHH', 0, 0, 0, 0, 0) + body
grup = grp(b'EFSH', body)

# v0.30.0: Detect Life (ver atraves das paredes). 3 efeitos por nivel de brilho: vermelho (hostil vivo), verde (vivo nao hostil), branco (morto).
# Os efeitos sao do tipo Detect Life (19). O brilho do shader e o do "hit shader" do efeito. O alcance vem da magnitude dada ao lancar.
TPL_DATA = bytearray(bytes.fromhex('009e02000000000000000000ffffffffffffffff000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001000000ffffffff00000000000000000000000000000000ffffffff00000000000000000000000000000000000000000000803f000000000000000000000000000000000000000000000000000000000000000000000000'))
def mgef_data(shader_fid):
    d = bytearray(TPL_DATA)
    struct.pack_into('<I', d, 0x00, 0x00008800)      # esconde na lista de efeitos + sem area
    struct.pack_into('<I', d, 0x20, shader_fid)      # hit shader
    struct.pack_into('<I', d, 0x40, 19)              # arquetipo Detect Life
    struct.pack_into('<I', d, 0x50, 1)               # lancar e esquecer
    struct.pack_into('<I', d, 0x54, 0)               # em si proprio
    return bytes(d)
def ctda(func, comp, p1=0):
    return sub('CTDA', struct.pack('<B3xfH2xIIII', 0, comp, func, p1, 0, 0, 0) + struct.pack('<I', 0xFFFFFFFF))
# CTDA: tipo(1)+3 pad, float, funcao(2)+2 pad, p1, p2, runOn(0=sujeito), ref, p3 -> 32 bytes
CONDS = {
    2: [ctda(46, 0.0), ctda(719, 1.0, 0x14)],    # vermelho: vivo e hostil ao jogador
    0: [ctda(46, 0.0), ctda(719, 0.0, 0x14)],    # verde: vivo e nao hostil
    3: [ctda(46, 1.0)],                          # branco: morto
}
MGEF_IDS = {}
mgef = []
nid = 0x810
for li in range(2):
    for col in (2, 0, 3):
        fid = OWN | nid; MGEF_IDS[(li, col)] = fid
        mgef.append(rec('MGEF', fid, [sub('EDID', z('SoftTarget_Detect_L%d_%s' % (li, COLORS[col][0]))),
            sub('FULL', z('SoftTarget Instinct')), sub('DATA', mgef_data(OWN | (0x801 + li * 4 + col))), sub('DNAM', b'\x00')] + CONDS[col]))
        nid += 1
spel = []
for li in range(2):
    subs = [sub('EDID', z('SoftTarget_InstinctSpell_L%d' % li)), sub('OBND', b'\x00' * 12), sub('FULL', z('SoftTarget Instinct')),
            sub('ETYP', struct.pack('<I', 0x00013F44)), sub('DESC', b'\x00'),
            sub('SPIT', struct.pack('<IIIfIIfff', 0, 1, 0, 0.0, 1, 0, 0.0, 0.0, 0.0))]
    for col in (2, 0, 3):
        subs += [sub('EFID', struct.pack('<I', MGEF_IDS[(li, col)])), sub('EFIT', struct.pack('<fII', 100.0, 0, 1))]
    spel.append(rec('SPEL', OWN | (0x820 + li), subs))
grup_m = grp(b'MGEF', b''.join(mgef))
grup_s = grp(b'SPEL', b''.join(spel))
tes4 = bytearray(bytes.fromhex(TES4_HEX))
h = bytes(tes4).index(b'HEDR') + 6
struct.pack_into('<fII', tes4, h, 0.94, 1 + len(efsh) + len(mgef) + len(spel) + 4, 0x822)     # registos + grupos (sem o TES4), proximo id livre
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dist', 'Data')
tex = os.path.join(root, 'Textures', 'Effects', 'Gradients')
os.makedirs(tex, exist_ok=True)
with open(os.path.join(root, 'SoftTarget.esp'), 'wb') as f: f.write(bytes(tes4) + grup + grup_m + grup_s + bytes.fromhex(QUST_GRUP_HEX))
for li, (fac, alpha) in enumerate(LEVELS):
    for name, rgb in COLORS:
        with open(os.path.join(tex, 'SoftTarget_%s_L%d.dds' % (name, li)), 'wb') as f: f.write(dds(256, 4, c565(*[int(round(c * fac)) for c in rgb])))
with open(os.path.join(tex, 'SoftTarget_Fill.dds'), 'wb') as f: f.write(dds(4, 4, c565(255, 255, 255)))
print('SoftTarget.esp: %d shaders, %d effects, %d spells + quest' % (len(efsh), len(mgef), len(spel)))
