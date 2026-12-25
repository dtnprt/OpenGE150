/* Eigener i.MX-RT1052-Boot-Header (erste 8 KB des Flash), gelesen vom Boot-ROM.
 * Aufbau nach NXP i.MX RT1050 Reference Manual, Kapitel "System Boot" (FlexSPI Configuration Block, Image Vector Table);
 * Flash-Befehle nach Datenblatt Winbond W25Q32 (JEDEC EF 40 16, am Geraet gelesen).
 *
 * Kein DCD: Takte und Pins richtet main.c ein, SDRAM wird nicht benutzt. Wer SDRAM braucht, startet es im C-Code.
 * ACHTUNG: Den Header moeglichst nie aendern. USB-Updates (OTA-Befehl INSTALL) verlangen, dass er mit dem laufenden identisch
 * ist; jede Aenderung zwingt alle Nutzer einmal in den Update-Modus. */
#include <stdint.h>

extern uint32_t __vector_table;

/* LUT-Befehl: Opcode, Leitungen (0 = eine), Operand; je zwei pro Wort */
#define I(op, pads, arg) ((uint32_t)(((op) << 10) | ((pads) << 8) | (arg)))
#define L(a, b) ((a) | ((b) << 16))
enum { CMD = 0x01, RADDR = 0x02, WRITE = 0x08, READ = 0x09, DUMMY = 0x0C, JUMP_ON_CS = 0x1F };

typedef struct {
    uint32_t tag, version, rsv0;
    uint8_t  read_sample_clk, cs_hold, cs_setup, column_width;
    uint8_t  dev_mode_en, dev_mode_type; uint16_t dev_mode_wait;
    uint32_t dev_mode_seq, dev_mode_arg;
    uint8_t  cfg_cmd_en, rsv1[3];
    uint32_t cfg_seq[3], rsv2, cfg_arg[3], rsv3;
    uint32_t controller_opt;                                /* 0x40 */
    uint8_t  device_type, pads, clk_freq, lut_custom;
    uint32_t rsv4[2];
    uint32_t size_a1, size_a2, size_b1, size_b2;            /* 0x50 */
    uint32_t pad_cs, pad_clk, pad_data, pad_dqs;            /* 0x60 */
    uint32_t timeout_ms, cmd_interval; uint16_t data_valid[2]; uint16_t busy_offset, busy_polarity;
    uint32_t lut[64];                                       /* 0x80 */
    uint32_t lut_seq[12], rsv5[4];                          /* 0x180 */
    uint32_t page_size, sector_size;                        /* 0x1C0 */
    uint32_t rsv6[14];
} fcb_t;
_Static_assert(sizeof(fcb_t) == 512, "FCB muss 512 Byte lang sein");

__attribute__((section(".boot_hdr.fcb"), used))
const fcb_t boot_fcb = {
    .tag = 0x42464346u,                                     /* "FCFB" */
    .version = 0x56010400u,
    .read_sample_clk = 0,                                   /* interner Loopback */
    .cs_hold = 3, .cs_setup = 3,
    .dev_mode_en = 1, .dev_mode_type = 1,                   /* Quad-Enable setzen: LUT-Folge 4, eine Folge, Wert 0x0200 */
    .dev_mode_seq = 1u | (4u << 8), .dev_mode_arg = 0x0200u,
    .device_type = 1, .pads = 4, .clk_freq = 5,             /* serielles NOR, 100 MHz */
    .size_a1 = 4u * 1024 * 1024,
    .data_valid = {16, 16},
    .lut = {
        [4 * 0 + 0] = L(I(CMD, 0, 0x0B), I(RADDR, 0, 24)),  /* Fast Read, 24-Bit-Adresse, 8 Leertakte */
        [4 * 0 + 1] = L(I(DUMMY, 0, 8), I(READ, 0, 8)),
        [4 * 0 + 2] = L(I(JUMP_ON_CS, 0, 0), 0),
        [4 * 1 + 0] = L(I(CMD, 0, 0x05), I(READ, 0, 4)),    /* Status lesen */
        [4 * 3 + 0] = L(I(CMD, 0, 0x06), 0),                /* Write Enable */
        [4 * 4 + 0] = L(I(CMD, 0, 0x01), I(WRITE, 0, 2)),   /* Status-/Konfigurationsregister schreiben (Quad Enable) */
    },
    .page_size = 256, .sector_size = 4096,
};

typedef struct { uint32_t start, length, plugin; } boot_data_t;
typedef struct {
    uint32_t hdr; const void *entry; uint32_t rsv1; const void *dcd; const boot_data_t *boot_data; const void *self; uint32_t csf, rsv2;
    boot_data_t data;
} ivt_t;

__attribute__((section(".boot_hdr.ivt"), used))
const ivt_t boot_ivt = {
    .hdr = 0x412000D1u,                                     /* Kennung D1, Laenge 32 (big endian), Version 0x41 */
    .entry = &__vector_table, .dcd = 0, .boot_data = &boot_ivt.data, .self = &boot_ivt,
    .data = {0x60000000u, 4u * 1024 * 1024, 0},             /* Ausfuehrung direkt aus dem Flash (4 MB) */
};
