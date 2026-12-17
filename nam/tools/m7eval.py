#!/usr/bin/env python3
"""Build a NAM kernel variant for Cortex-M7, count instructions/sample in Unicorn, estimate cycles,
and check accuracy against the NeuralAmpModelerCore reference output.
usage: m7eval.py kernel.c [extra gcc flags...]"""
import sys, struct, subprocess, collections, random, os
import numpy as np, capstone
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
from unicorn import *
from unicorn.arm_const import *
from elftools.elf.elffile import ELFFile
src = sys.argv[1]; extra = sys.argv[2:]
inc = os.path.dirname(os.path.abspath(src))
elf = '/tmp/m7eval.elf'
cmd = ['arm-none-eabi-gcc', '-mcpu=cortex-m7', '-mthumb', '-mfpu=fpv5-d16', '-mfloat-abi=hard', '-O2',
       '-fno-math-errno', f'-I{inc}', f'-I{ROOT}/src', os.path.join(HERE, 'bench.c'), os.path.join(HERE, 'weights.c'), src,
       '-nostartfiles', '-nostdlib', '-lc', '-lgcc', '-Wl,-Ttext=0x0', '-Wl,-Tdata=0x20000000',
       '-Wl,--section-start=.bss=0x20002000', '-Wl,-e,bench_block', '-o', elf] + extra
r = subprocess.run(cmd, capture_output=True, text=True)
if r.returncode: print(r.stderr); sys.exit(1)
e = ELFFile(open(elf, 'rb'))
syms = {s.name: s['st_value'] for s in e.get_section_by_name('.symtab').iter_symbols()}
text = e.get_section_by_name('.text'); tb = text['sh_addr']
md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB | capstone.CS_MODE_MCLASS); md.skipdata = True
cls = {}; mnem = {}
for i in md.disasm(text.data(), tb):
    m = i.mnemonic
    if m.startswith(('vldr', 'vstr', 'vldm', 'vstm', 'vpush', 'vpop', 'ldr', 'str', 'ldm', 'stm', 'push', 'pop')):
        c = 'mem'
        if m.startswith(('vldm', 'vstm', 'vpush', 'vpop', 'ldm', 'stm', 'push', 'pop')):
            n = i.op_str.count(',') + 1 if '-' not in i.op_str else 4
            c = ('memm', n)
    elif m.startswith('v') and m not in ('vmov', 'vmrs', 'vmsr'): c = 'fp'
    elif m.startswith('b') or m in ('cbz', 'cbnz', 'bx'): c = 'br'
    else: c = 'int'
    cls[i.address] = c
    mnem[i.address] = m
mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS); mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M7)
mu.mem_map(0, 0x100000); mu.mem_map(0x20000000, 0x80000); mu.mem_map(0xE0000000, 0x100000)
mu.mem_write(0xE000ED88, struct.pack('<I', 0xF << 20))
for s in e.iter_segments():
    if s['p_type'] == 'PT_LOAD' and s['p_filesz']: mu.mem_write(s['p_paddr'], s.data())
STOP = 0xFF000; mu.mem_write(STOP, b'\x00\xbf' * 4)
cnt = collections.Counter()
COUNT = [False]
def hk(uc, a, sz, u):
    if not COUNT[0]: return
    c = cls.get(a, 'int')
    if isinstance(c, tuple): cnt['mem'] += 1; cnt['memwords'] += c[1]
    else:
        cnt[c] += 1
        if c == 'mem': cnt['memwords'] += 1
    cnt['all'] += 1
    if os.environ.get('TOP'): cnt['m_'+mnem.get(a,'?')] += 1
mu.hook_add(UC_HOOK_CODE, hk)
def call(fn, count=False):
    COUNT[0] = count
    mu.reg_write(UC_ARM_REG_SP, 0x2007fff0); mu.reg_write(UC_ARM_REG_LR, STOP | 1)
    mu.emu_start(syms[fn] | 1, STOP)
call('bench_init')
rc = struct.unpack('<i', mu.mem_read(syms['g_rc'], 4))[0]
if rc: print('init rc', rc); sys.exit(1)
B = 32
x = np.fromfile(os.path.join(ROOT, 'ref/data/test_in.f32'), np.float32)
ref = np.fromfile(os.path.join(ROOT, 'ref/data/ref_out_lite.f32'), np.float32)
NS = int(os.environ.get('NS', 24000)); NB_COUNT = 8
out = np.zeros(NS, np.float32)
for b in range(NS // B):
    mu.mem_write(syms['g_in'], x[b*B:(b+1)*B].tobytes())
    call('bench_block', count=(b >= NS // B - NB_COUNT))
    out[b*B:(b+1)*B] = np.frombuffer(bytes(mu.mem_read(syms['g_out'], 4*B)), np.float32)
N = NB_COUNT * B
r0 = ref[:NS]; err = out - r0
snr = 10*np.log10(np.sum(r0**2) / max(np.sum(err**2), 1e-30))
ins = cnt['all']/N; fp = cnt['fp']/N; mem = cnt['mem']/N; mw = cnt['memwords']/N
# crude M7 model: 1 FP op/cycle, LSU 1 instr/cycle (+1 per extra 64-bit beat of multi-loads), 2-wide issue
lsu = mem + max(0, (mw - mem)) / 2
cyc = max(fp, lsu, ins / 2) * 1.15
print(f'{os.path.basename(src)} {" ".join(extra)}')
print(f'  instr/sample {ins:7.0f}   fp {fp:6.0f}   mem-instr {mem:6.0f} (words {mw:6.0f})   int {cnt["int"]/N:5.0f}   br {cnt["br"]/N:4.0f}')
print(f'  est. cycles/sample ~{cyc:5.0f}  -> {cyc*48000/6e6:4.1f} % CPU @600 MHz/48 kHz   (pessimistic CPI=1: {ins*48000/6e6:4.1f} %)')
rs=r0[7000:]; es=err[7000:]; snr2=10*np.log10(np.sum(rs**2)/max(np.sum(es**2),1e-30)) if len(rs) else float("nan")
if len(rs): print(f"  after settling (>7000 samples): SNR {snr2:.1f} dB, max|err| {np.abs(es).max():.2e}")
print(f'  accuracy vs reference over {NS} samples: SNR {snr:.1f} dB, max|err| {np.abs(err).max():.2e}, bit-exact {np.array_equal(out, r0)}')
print(f'  code size: {text["sh_size"]} bytes')
if os.environ.get('TOP'):
    print('  ', sorted([(k[2:], round(v/N)) for k,v in cnt.items() if k.startswith('m_')], key=lambda x:-x[1])[:18])
