#include "rt1052.h"
#include "qspi.h"

#define RAMF __attribute__((section(".ramfunc"), noinline, optimize("no-tree-loop-distribute-patterns")))

#define FSPI          0x402A8000u
#define FSPI_MCR0     REG32(FSPI + 0x00)
#define FSPI_INTR     REG32(FSPI + 0x14)
#define FSPI_LUTKEY   REG32(FSPI + 0x18)
#define FSPI_LUTCR    REG32(FSPI + 0x1C)
#define FSPI_IPCR0    REG32(FSPI + 0xA0)
#define FSPI_IPCR1    REG32(FSPI + 0xA4)
#define FSPI_IPCMD    REG32(FSPI + 0xB0)
#define FSPI_IPRXFCR  REG32(FSPI + 0xB8)
#define FSPI_IPTXFCR  REG32(FSPI + 0xBC)
#define FSPI_RFDR(i)  REG32(FSPI + 0x100 + 4u * (i))
#define FSPI_TFDR(i)  REG32(FSPI + 0x180 + 4u * (i))
#define FSPI_LUT(i)   REG32(FSPI + 0x200 + 4u * (i))

#define DWT_CYCCNT 0xE0001004u
#define INTR_TXWE 0x40u
#define INTR_DONE 0x01u
#define INTR_ERR  0x08u
#define INTR_CLR_ALL 0x0000FFFFu

/* LUT-Sequenzen: 1/3/4 stammen aus dem Original-FCB (Status lesen, Write-Enable), die uebrigen ergaenze ich */
enum { SEQ_RDSR = 1, SEQ_ERASE4K = 5, SEQ_PP = 9, SEQ_JEDEC = 10, SEQ_WREN = 11 };   /* Seq 3 im Original-FCB ist NICHT WREN (am Geraet gelesen: Zufallswerte) */

#define INS(op, pads, arg) ((uint32_t)(((op) << 10) | ((pads) << 8) | (arg)))
#define OP_CMD 1u
#define OP_RADDR 2u
#define OP_WRITE 8u
#define OP_READ 9u

static RAMF void lut_setup(void)
{
    FSPI_LUTKEY = 0x5AF05AF0u;
    FSPI_LUTCR = 2;                                   /* unlock */
    /* 5: Sector Erase 4 KB (0x20, 24-Bit-Adresse) */
    FSPI_LUT(SEQ_ERASE4K * 4 + 0) = INS(OP_CMD, 0, 0x20) | (INS(OP_RADDR, 0, 0x18) << 16);
    FSPI_LUT(SEQ_ERASE4K * 4 + 1) = 0;
    FSPI_LUT(SEQ_ERASE4K * 4 + 2) = 0;
    FSPI_LUT(SEQ_ERASE4K * 4 + 3) = 0;
    /* 9: Page Program (0x02, 24-Bit-Adresse, Daten) */
    FSPI_LUT(SEQ_PP * 4 + 0) = INS(OP_CMD, 0, 0x02) | (INS(OP_RADDR, 0, 0x18) << 16);
    FSPI_LUT(SEQ_PP * 4 + 1) = INS(OP_WRITE, 0, 0x04);
    FSPI_LUT(SEQ_PP * 4 + 2) = 0;
    FSPI_LUT(SEQ_PP * 4 + 3) = 0;
    /* 10: JEDEC-ID (0x9F, 4 Byte lesen) */
    FSPI_LUT(SEQ_JEDEC * 4 + 0) = INS(OP_CMD, 0, 0x9F) | (INS(OP_READ, 0, 0x04) << 16);
    FSPI_LUT(SEQ_JEDEC * 4 + 1) = 0;
    FSPI_LUT(SEQ_JEDEC * 4 + 2) = 0;
    FSPI_LUT(SEQ_JEDEC * 4 + 3) = 0;
    /* 11: Write Enable (0x06) */
    FSPI_LUT(SEQ_WREN * 4 + 0) = INS(OP_CMD, 0, 0x06);
    FSPI_LUT(SEQ_WREN * 4 + 1) = 0;
    FSPI_LUT(SEQ_WREN * 4 + 2) = 0;
    FSPI_LUT(SEQ_WREN * 4 + 3) = 0;
    FSPI_LUTKEY = 0x5AF05AF0u;
    FSPI_LUTCR = 1;                                   /* lock */
}

static RAMF uint32_t cyc(void) { return REG32(DWT_CYCCNT); }

/* IP-Kommando ausfuehren; 0 = ok. tx/txn: Daten fuer Schreibkommandos (werden im Takt des FIFO-Wasserstands nachgefuellt) */
static RAMF int ip(uint32_t seq, uint32_t addr, uint32_t size, const uint8_t *tx, uint32_t txn)
{
    FSPI_INTR = INTR_CLR_ALL;
    if (txn) {                                              /* TX-FIFO garantiert leer starten (Reste fuehren zu Versatz im Flash) */
        FSPI_IPTXFCR = 1;
        for (uint32_t t = 0; t < 1000 && (REG32(FSPI + 0xF4) & 0xFFu); t++) FSPI_IPTXFCR = 1;
    }
    FSPI_IPCR0 = addr;
    FSPI_IPCR1 = (seq << 16) | (size & 0xFFFFu);
    FSPI_IPCMD = 1;
    const uint32_t t0 = cyc();
    while (txn) {                                           /* Wasserstand 8 Byte: je 2 Worte nachfuellen */
        uint32_t f = FSPI_INTR;
        if (f & INTR_ERR) break;
        if (f & INTR_TXWE) {
            for (int k = 0; k < 2 && txn; k++) {
                uint32_t w = 0xFFFFFFFFu;
                for (uint32_t b = 0; b < 4 && txn; b++, txn--) w = (w & ~(0xFFu << (8 * b))) | ((uint32_t)*tx++ << (8 * b));
                FSPI_TFDR(k) = w;
            }
            FSPI_INTR = INTR_TXWE;
        }
        if ((cyc() - t0) > 600000000u) return -10;
    }
    while (!(FSPI_INTR & (INTR_DONE | INTR_ERR))) {
        if ((cyc() - t0) > 600000000u) return -10;          /* 1 s */
    }
    const int err = (FSPI_INTR & INTR_ERR) ? -11 : 0;
    FSPI_INTR = INTR_DONE | INTR_ERR;
    if (tx) FSPI_IPTXFCR = 1;                               /* uebrig gebliebene TX-Worte verwerfen */
    return err;
}

static RAMF int wait_ready(uint32_t ms)
{
    const uint32_t t0 = cyc(), lim = ms * 600000u;
    for (;;) {
        FSPI_IPRXFCR = 1;                                   /* RX-FIFO leeren */
        int r = ip(SEQ_RDSR, 0, 1, 0, 0);
        if (r) return r;
        uint32_t st = FSPI_RFDR(0) & 0xFFu;
        FSPI_IPRXFCR = 1;
        if (!(st & 1u)) return 0;                           /* WIP = 0 */
        if ((cyc() - t0) > lim) return -12;
    }
}

static RAMF void post_write(void)
{
    FSPI_MCR0 |= 1u;                                        /* SWRESET: AHB-Puffer verwerfen (Lese-Cache im FlexSPI) */
    while (FSPI_MCR0 & 1u) { }
    __asm__ volatile("dsb\n isb");
    REG32(0xE000EF50) = 0;                                  /* ICIALLU */
    __asm__ volatile("dsb\n isb");
}

static RAMF int in_rng(uint32_t off, uint32_t n, uint32_t s, uint32_t e)
{
    return off >= s && n <= e - s && off + n <= e && off + n >= off;
}
/* beschreibbar: Benutzerbereich (Profilpaket) und Zwischenspeicher; die Firmware selbst nur ueber qspi_install() */
static RAMF int range_ok(uint32_t off, uint32_t n)
{
    return in_rng(off, n, QSPI_USER_START, QSPI_USER_END) || in_rng(off, n, QSPI_STAGE_START, QSPI_STAGE_END);
}

RAMF int qspi_jedec(uint32_t *id)
{
    uint32_t pm; __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(pm));
    lut_setup();
    FSPI_IPRXFCR = 1;
    int r = ip(SEQ_JEDEC, 0, 4, 0, 0);
    if (!r) *id = FSPI_RFDR(0) & 0x00FFFFFFu;
    FSPI_IPRXFCR = 1;
    post_write();
    __asm__ volatile("msr primask, %0" :: "r"(pm));
    return r;
}

/* Kerne ohne Bereichspruefung, Interrupts gesperrt und LUT eingerichtet vorausgesetzt */
static RAMF int erase_core(uint32_t off)
{
    int r = wait_ready(500);
    if (!r) r = ip(SEQ_WREN, 0, 0, 0, 0);
    if (!r) r = ip(SEQ_ERASE4K, off, 0, 0, 0);
    if (!r) r = wait_ready(1000);
    post_write();
    return r;
}

static RAMF int prog_core(uint32_t off, const uint8_t *d, uint32_t n)
{
    int r = wait_ready(500);
    while (!r && n) {
        uint32_t chunk = 256u - (off & 255u);                /* nicht ueber eine Page-Grenze */
        if (chunk > n) chunk = n;
        FSPI_IPTXFCR = 1;                                    /* TX-FIFO leeren */
        r = ip(SEQ_WREN, 0, 0, 0, 0);
        if (!r) r = ip(SEQ_PP, off, chunk, d, chunk);
        if (!r) r = wait_ready(100);
        if (!r) {                                            /* sofort pruefen: AHB-Lesecache verwerfen, dann vergleichen */
            post_write();
            const volatile uint8_t *f = (const volatile uint8_t *)(0x60000000u + off);
            for (uint32_t i = 0; i < chunk; i++) if (f[i] != d[i]) { r = -20; break; }
        }
        off += chunk; d += chunk; n -= chunk;
    }
    post_write();
    return r;
}

RAMF int qspi_erase_4k(uint32_t off)
{
    if ((off & (QSPI_SECTOR - 1)) || !range_ok(off, QSPI_SECTOR)) return -1;
    uint32_t pm; __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(pm));
    lut_setup();
    int r = erase_core(off);
    __asm__ volatile("msr primask, %0" :: "r"(pm));
    return r;
}

RAMF int qspi_program(uint32_t off, const uint8_t *d, uint32_t n)
{
    if (n == 0 || !range_ok(off, n)) return -1;
    uint32_t pm; __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(pm));
    lut_setup();
    int r = prog_core(off, d, n);
    __asm__ volatile("msr primask, %0" :: "r"(pm));
    return r;
}

/* Sektor fuer Sektor: loeschen, die Quelle aus dem Zwischenspeicher in 256-Byte-Stuecken ins RAM holen, programmieren
 * (mit Vergleich je Page). Bei Fehler bis zu zweimal wiederholen. Danach in jedem Fall Reset (bei Erfolg startet die
 * neue Firmware; bei einem harten Fehler bleibt nur SWD bzw. der Serial-Downloader des Boot-ROMs). */
RAMF void qspi_install(uint32_t stage_off, uint32_t len)
{
    __asm__ volatile("cpsid i");
    lut_setup();
    uint8_t buf[256];
    for (uint32_t sec = 0; sec < len && sec < QSPI_FW_MAX; sec += QSPI_SECTOR) {
        for (int tries = 0; tries < 3; tries++) {
            int r = erase_core(sec);
            for (uint32_t pg = 0; !r && pg < QSPI_SECTOR; pg += 256) {
                const volatile uint8_t *s = (const volatile uint8_t *)(QSPI_BASE_ADDR + stage_off + sec + pg);
                uint32_t blank = 1;
                for (uint32_t i = 0; i < 256; i++) { buf[i] = s[i]; if (buf[i] != 0xFFu) blank = 0; }
                if (!blank) r = prog_core(sec + pg, buf, 256);
            }
            if (!r) break;
        }
    }
    __asm__ volatile("dsb\n isb");
    REG32(0xE000ED0C) = 0x05FA0004u;                        /* SYSRESETREQ */
    for (;;) { }
}
