#!/usr/bin/env python3
"""Laesst main.c der GD32-Firmware am PC laufen (Hauptschleife, Presetspeicher, Display) und prueft Pedal je Preset,
Kalibrierung im Flash und das Neuladen der Modellnamen. Hardwarezugriffe sind ersetzt; kein Ersatz fuer einen Test am Geraet.
Aufruf: ui_host_test.py [Ausgabeordner fuer Display-Bilder (PPM)]"""
import os, re, subprocess, sys, tempfile
H = os.path.dirname(os.path.abspath(__file__)); SRC = os.path.join(H, '..', 'src')
s = open(os.path.join(SRC, 'main.c'), encoding='utf-8').read()

def body(name, new):                                   # Funktionsrumpf (bis zur ersten "}" am Zeilenanfang) ersetzen
    global s
    s, n = re.subn(r'(?ms)^(static [^\n;]*\b' + name + r'\([^;{]*\) )\{.*?^\}', lambda m: m.group(1) + '{' + new + '}', s, count=1)
    assert n == 1, name
body('delay_ms', 'g_ms += ms;')
body('cmd', 'h_cmd(c);'); body('data', 'h_data(d);')
body('uart_tx', 'h_uart(b);')
body('adc_read', 'return ch == 11 ? h_ped : 4095u;')
body('fl_wait', 'return 0;')
body('fl_erase', 'h_erases++; memset((void *)(uintptr_t)a, 0xFF, PAGE_SZ); return 0;')
body('rt_transact', 'return h_rt(req, n, rep, max, timeout_ms);')
s = re.sub(r'(?ms)^__attribute__\(\(section\("\.ramfunc"\).*?^\}', 'static void fw_install_ram(uint32_t n) { (void)n; }', s)
s = re.sub(r'__asm__? volatile\([^;]*\);', ';', s)
a = s.index('    uint32_t last_hs = 0, last_adc'); m = s.rindex('\nint main', 0, a) if '\nint main' in s[:a] else s.rindex('\nvoid main', 0, a)
s = s[:m] + '\nstatic void fw_loop(void) {\n' + s[a:]
s = s.replace('        g_heartbeat++;', '        g_heartbeat++; if (h_tick()) return;')

pre = r'''
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
static uint32_t h_ped = 2000, h_erases; static void h_cmd(uint8_t c); static void h_data(uint8_t d); static void h_uart(uint8_t b); static int h_tick(void);
static uint32_t h_rt(const uint8_t *q, uint32_t n, uint8_t *r, uint32_t max, uint32_t t);
'''
post = r'''
static uint16_t fb[240][320]; static uint8_t c_, k_, a_[4]; static uint32_t X0, X1, Y0, Y1, X, Y, hi, odd;
static void h_cmd(uint8_t c) { c_ = c; k_ = 0; odd = 0; if (c == 0x2C) { X = X0; Y = Y0; } }
static void h_data(uint8_t d) {
    if (c_ == 0x2A || c_ == 0x2B) { a_[k_++ & 3] = d; if (k_ == 4) { uint32_t p = a_[0] << 8 | a_[1], q = a_[2] << 8 | a_[3]; if (c_ == 0x2A) { X0 = p; X1 = q; } else { Y0 = p; Y1 = q; } } }
    else if (c_ == 0x2C) { if (!odd) { hi = d; odd = 1; } else { odd = 0; if (X > 319 || Y > 239) { printf("FAIL Zeichnen ausserhalb %u,%u\n", X, Y); exit(1); } fb[Y][X] = (uint16_t)(hi << 8 | d); if (++X > X1) { X = X0; if (++Y > Y1) Y = Y0; } } }
}
static uint8_t u_[5]; static int un; static uint32_t f80 = 9999, f80max;
static void h_uart(uint8_t b) { memmove(u_, u_ + 1, 4); u_[4] = b; un++; if (u_[0] == 0xFB && u_[1] == 0x80) { f80 = (uint32_t)u_[2] << 7 | u_[3]; f80 = 0; } }
static uint32_t h_models = 1;
static uint32_t h_rt(const uint8_t *q, uint32_t n, uint8_t *r, uint32_t max, uint32_t t) {
    (void)n; (void)max; (void)t; memset(r, 0, 64); r[0] = 0xFD; r[1] = 0x80 | q[1];
    if (q[1] == 1) { r[18] = 0; r[19] = (uint8_t)h_models; r[20] = 1; return 27; }
    if (q[1] == 2) { snprintf((char *)r + 5, 24, q[5] ? "%s %d" : "%s", q[4] ? "Demo Cab" : "NAM A2 Demo", q[5] + 1); return 46; }
    return 6;
}
usb_stats_t g_usb; static uint8_t sx_in[400]; static int sx_n; static uint8_t sx_out[400]; static int sx_on; static uint32_t h_poll;
void usb_init(void) {} void usb_isr(void) {}
int usb_sysex_get(uint8_t *d, int max) { (void)max; if (!sx_n) return 0; int n = sx_n; memcpy(d, sx_in, (size_t)n); sx_n = 0; return n; }
int usb_sysex_send(const uint8_t *d, int n) { memcpy(sx_out, d, (size_t)n); sx_on = n; return 0; }
int usb_midi_get(uint8_t m[3]) { (void)m; return 0; } void usb_midi_send(uint8_t a, uint8_t b, uint8_t c) { (void)a; (void)b; (void)c; }
static uint32_t h_end;
static int h_tick(void) { g_ms += 5; m_ms = g_ms; m_fl = 12; m_in = 80; m_out = 90; m_load = 62; if (h_poll && g_ms % 100 == 0) { static const uint8_t q[] = {0xF0, 0x7D, 'O', 'G', 2, 0xF7}; memcpy(sx_in, q, 6); sx_n = 6; } return (int32_t)(g_ms - h_end) >= 0; }
static void run(uint32_t ms) { h_end = g_ms + ms; fw_loop(); }
static void sx(int n, ...) { __builtin_va_list l; __builtin_va_start(l, n); static const uint8_t h[] = {0xF0, 0x7D, 'O', 'G'}; memcpy(sx_in, h, 4); for (int i = 0; i < n; i++) sx_in[4 + i] = (uint8_t)__builtin_va_arg(l, int); sx_in[4 + n] = 0xF7; sx_n = 5 + n; __builtin_va_end(l); run(20); }
static int fails; static void ok(int c, const char *m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static const char *dir; static void shot(const char *n) { if (!dir) return; char p[500]; snprintf(p, sizeof p, "%s/%s.ppm", dir, n); FILE *f = fopen(p, "wb"); fprintf(f, "P6 320 240 255\n"); for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++) { uint16_t c = fb[y][x]; fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f); } fclose(f); }
static void map(uintptr_t a, size_t n, int v) { void *p = mmap((void *)a, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0); if (p != (void *)a) { perror("mmap"); exit(2); } memset(p, v, n); }
static void boot(void) { ped_min = 4095; ped_max = 0; ped_val = 4095; ped_mode = 0; ped_cal_ms = 0; preset_dirty = 0; rt_ok = 1; names_dirty = 1; presets_init(); preset_select(cur_preset); draw_all(); run(200); }
static void sweep(void) { for (int i = 0; i <= 60; i++) { h_ped = 700u + (uint32_t)i * 40u; run(45); } for (int i = 60; i >= 0; i--) { h_ped = 700u + (uint32_t)i * 40u; run(45); } }
int main(int c, char **v) {
    dir = c > 1 ? v[1] : 0; map(0x40000000, 0x30000, 0xFF); map(0x08000000, 0x80000, 0xFF); map(0xE000E000, 0x1000, 0); map(0x1FFFF000, 0x1000, 0); *(uint16_t *)0x1FFFF7E0 = 512;
    boot(); ok(!ped_mode && ped_val == 4095, "Neues Geraet: Pedal aus, voll offen"); shot("1_aus");
    sx(4, 0x11, 0, 0, 1); ok(ped_mode && preset_dirty && ped_val == 4095, "Pedal an: Preset geaendert, unkalibriert voll offen");
    uint32_t e = h_erases; sweep(); ok(ped_val == 0, "nach dem Durchtreten: Ferse = 0"); h_ped = 700 + 1512; run(100); ok(ped_val > 2400 && ped_val < 2700, "63 % in der Mitte"); shot("2_an");
    run(4000); ok(h_erases == e + 1, "Kalibrierung genau einmal gespeichert"); ok(!(presets[0].rsv[0] & 4), "Speichern der Kalibrierung laesst das Preset ungespeichert");
    for (int i = 0; i < 400; i++) { h_ped = 700u - (uint32_t)(i % 12); run(45); } ok(h_erases == e + 1, "Rauschen am Anschlag loest kein Schreiben aus");
    boot(); ok(!ped_mode && ped_min <= 700 && ped_max == 3100, "Neustart ohne SAVE: Pedal aus, Kalibrierung da");
    sx(4, 0x11, 0, 0, 1); sx(4, 0x17, 2, 0, 1); preset_save_current(); h_ped = 700; run(100); shot("3_in");
    boot(); ok(ped_mode && ped_tgt && ped_val == 0, "Neustart nach SAVE: an, Ziel IN, richtiger Wert ohne Durchtreten");
    preset_select(1); ok(!ped_mode && ped_val == 4095, "Preset 2: Pedal aus, volle Lautstaerke"); preset_select(0); ok(ped_mode && ped_val == 0, "zurueck zu Preset 1: an, sofort richtiger Wert");
    sx(2, 4, 0); ok(sx_out[4] == 0x44 && sx_out[5 + 30] == 6, "PGET liefert Pedal an + Ziel IN");
    rt_ver_ok = 1; rt_vmin = H_RT_MINOR; stm_open(); shot("4_menu"); stm_sel = 0; stm_change(1, 0); ok(!ped_mode, "Menue, erste Zeile schaltet das Pedal"); stm_close(); shot("5_hinweis"); run(2500); shot("6_wieder_aus");
    stm_open(); stm_sel = 3; stm_change(6, 0); ok(in_trim == 6 && u_[0] == 0xFB && u_[1] == 0x89 && u_[4] == 26, "Input level +6 dB geht als FB 89 an den RT"); shot("9_input");
    stm_change(100, 0); ok(in_trim == 20, "Input level oben begrenzt"); stm_change(-100, 0); ok(in_trim == -20, "Input level unten begrenzt"); stm_change(0, 1); ok(in_trim == 0, "Druck = 0 dB");
    stm_change(-7, 0); stm_close(); in_trim = 0; boot(); ok(in_trim == -7, "Input level nach Neustart erhalten"); preset_select(1); ok(in_trim == -7, "Input level gilt fuer alle Presets"); preset_select(0);
    sx(4, 0x17, 11, 0, 41); ok(sx_out[5] == 1 && in_trim == -7, "SSET 11: 41 abgelehnt"); sx(4, 0x17, 11, 0, 23); ok(sx_out[5] == 0 && in_trim == 3, "SSET 11: +3 dB"); sx(1, 0x16); ok(sx_out[4] == 0x56 && sx_on == 19 && sx_out[17] == 23, "SGET liefert Input level");
    ned_open(); shot("7_name"); ned_close(0); set_flags |= SF_BIG; draw_all(); shot("8_gross"); set_flags &= ~SF_BIG; draw_all();
    h_poll = 1; h_models = 2; sx(9, 0x20, 0, 0x7D, 0x13, 0, 0, 0, 0, 0); run(1000); ok(n_amp == 2, "Upload bei verbundenem Editor (Abfrage alle 100 ms): neue Modelle erscheinen");
    puts(fails ? "FEHLER" : "alle Tests ok"); return fails;
}
'''
t = tempfile.mkdtemp(); c = os.path.join(t, 'host.c'); open(c, 'w', encoding='utf-8').write(pre + s + post)
rtv = re.search(r'OG_RT_MINOR (\d+)', open(os.path.join(H, '..', '..', 'firmware', 'src', 'version.h')).read()).group(1)
subprocess.run(['gcc', '-O1', '-w', '-std=gnu11', '-DH_RT_MINOR=' + rtv, '-I', SRC, c, '-o', t + '/host'], check=True)
sys.exit(subprocess.run(['timeout', '100', t + '/host'] + sys.argv[1:2]).returncode)
