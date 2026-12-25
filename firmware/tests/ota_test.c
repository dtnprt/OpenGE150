/* PC-Test fuer src/ota.c gegen einen simulierten NOR-Flash (Loeschen -> FF, Programmieren = AND). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

static uint8_t g_flash[0x400000];
#define OTA_FLASH_PTR(off) (&g_flash[(off)])   /* ota.c nutzt sonst 0x60000000 + off */
#include "../src/qspi.h"
#include "../src/profiles.h"
#include "../src/ota.h"
#include "../src/ota.c"
/* ---- Stubs ---- */
int qspi_jedec(uint32_t *id) { *id = 0x16 << 16 | 0x40 << 8 | 0xEF; return 0; }
static int okr(uint32_t off, uint32_t n) { return (off >= QSPI_USER_START && off + n <= QSPI_USER_END) || (off >= QSPI_STAGE_START && off + n <= QSPI_STAGE_END); }
int qspi_erase_4k(uint32_t off) { if ((off & 4095) || !okr(off, 4096)) return -1; memset(&g_flash[off], 0xFF, 4096); return 0; }
static uint32_t inst_len; void qspi_install(uint32_t so, uint32_t len) { inst_len = len; for (uint32_t i = 0; i < len; i++) g_flash[i] = g_flash[so + i]; }
int qspi_program(uint32_t off, const uint8_t *d, uint32_t n) {
    if (!n || !okr(off, n)) return -1;
    for (uint32_t i = 0; i < n; i++) g_flash[off + i] &= d[i];
    return 0; }
static int reloads; void bridge_reload_profiles(void) { reloads++; }
int profiles_init(void) { return 0; } int profiles_user_status(void) { return g_flash[0x80000] == 'O' ? 0 : -1; }
const char *profiles_model_name(int i) { (void)i; return "Modell"; } const char *profiles_ir_name(int i) { (void)i; return "IR"; }
void rt_load(uint8_t *a, uint8_t *m, uint16_t *u, uint16_t *o) { *a = 40; *m = 55; *u = 0; *o = 0; }
int profiles_model_count(void) { return 4; } int profiles_ir_count(void) { return 3; }
/* ---- Hilfen ---- */
static uint32_t crc32(const uint8_t *p, uint32_t n) { uint32_t c = ~0u; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u)); } return ~c; }
static int cmd(uint8_t c, const uint8_t *pl, int len, uint8_t *rep) {
    uint8_t f[400]; f[0] = 0xFD; f[1] = c; f[2] = len; f[3] = len >> 8; memcpy(f + 4, pl, len);
    uint16_t cr = ota_crc16(f + 1, 3 + len); f[4 + len] = cr; f[5 + len] = cr >> 8;
    return ota_handle(f, 6 + len, rep); }
static int st(const uint8_t *r) { return (int8_t)r[4]; }
static void le32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
#define CHECK(x) do { if (!(x)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #x); fails++; } } while (0)
int main(int argc, char **argv) {
    int fails = 0; uint8_t rep[400], pl[300];
    memset(g_flash, 0xFF, sizeof g_flash);
    FILE *f = fopen(argc > 1 ? argv[1] : "pack.bin", "rb"); if (!f) { perror("pack"); return 2; }
    static uint8_t pack[0x20000]; uint32_t pn = fread(pack, 1, sizeof pack, f); fclose(f);

    int n = cmd(0x01, 0, 0, rep); CHECK(n == 6 + 31); CHECK(rep[1] == 0x81); CHECK(st(rep) == 0); CHECK(rep[5] == 2);
    CHECK((rep[21] | rep[22] << 8 | rep[23] << 16) == QSPI_STAGE_START && (rep[25] | rep[26] << 8 | rep[27] << 16) == QSPI_STAGE_END);
    /* CRC-Fehler im Rahmen wird abgelehnt */
    { uint8_t f2[16] = {0xFD, 0x01, 0, 0, 0, 0}; n = ota_handle(f2, 6, rep); CHECK(n > 0 && st(rep) == -2); }
    /* Schutz: Firmwarebereich darf weder geloescht noch beschrieben werden */
    le32(pl, 0x1000); n = cmd(0x10, pl, 4, rep); CHECK(st(rep) != 0);
    le32(pl, 0x7F000); n = cmd(0x10, pl, 4, rep); CHECK(st(rep) != 0);
    le32(pl, 0x80010); n = cmd(0x10, pl, 4, rep); CHECK(st(rep) != 0);            /* nicht ausgerichtet */
    le32(pl, 0x7FF00); memset(pl + 4, 0, 16); n = cmd(0x11, pl, 20, rep); CHECK(st(rep) != 0);
    le32(pl, 0xFFFF0); memset(pl + 4, 0, 32); n = cmd(0x11, pl, 36, rep); CHECK(st(rep) != 0);   /* ragt ueber das Ende */
    CHECK(g_flash[0x1000] == 0xFF && g_flash[0x7FF00] == 0xFF);
    /* Upload: erst loeschen, dann schreiben in 256-Byte-Stuecken */
    for (uint32_t a = 0; a < pn; a += 4096) { le32(pl, 0x80000 + a); n = cmd(0x10, pl, 4, rep); CHECK(st(rep) == 0); }
    for (uint32_t a = 0; a < pn; a += 256) { uint32_t l = pn - a < 256 ? pn - a : 256; le32(pl, 0x80000 + a); memcpy(pl + 4, pack + a, l); n = cmd(0x11, pl, 4 + l, rep); CHECK(st(rep) == 0); }
    CHECK(memcmp(&g_flash[0x80000], pack, pn) == 0);
    le32(pl, 0x80000); le32(pl + 4, pn); n = cmd(0x12, pl, 8, rep); CHECK(st(rep) == 0);
    uint32_t got = rep[5] | rep[6] << 8 | rep[7] << 16 | (uint32_t)rep[8] << 24; CHECK(got == crc32(pack, pn));
    printf("CRC32 Paket %08x, Geraet %08x\n", crc32(pack, pn), got);
    n = cmd(0x13, 0, 0, rep); CHECK(st(rep) == 0 && reloads == 1);
    /* ---- Firmware-Update: Image in den Zwischenspeicher, pruefen, installieren ---- */
    {
        static uint8_t img[0x9000]; uint32_t il = sizeof img;
        memset(img, 0xA5, sizeof img);
        memcpy(img, "FCFB", 4); img[0x1000] = 0xD1; img[0x1002] = 0x20; img[0x1003] = 0x41;       /* Boot-Header */
        le32(img + 0x2000, 0x20050000); le32(img + 0x2004, 0x60002201);                           /* SP, Reset (Thumb) */
        memcpy(g_flash, img, 0x2000);                                                              /* laufende Firmware hat denselben Header */
        for (uint32_t a = 0; a < il; a += 4096) { le32(pl, QSPI_STAGE_START + a); n = cmd(0x10, pl, 4, rep); CHECK(st(rep) == 0); }
        for (uint32_t a = 0; a < il; a += 256) { le32(pl, QSPI_STAGE_START + a); memcpy(pl + 4, img + a, 256); n = cmd(0x11, pl, 260, rep); CHECK(st(rep) == 0); }
        le32(pl, QSPI_STAGE_START); le32(pl + 4, il); n = cmd(0x12, pl, 8, rep); CHECK(st(rep) == 0);
        le32(pl, 0); le32(pl + 4, 0x1000); n = cmd(0x12, pl, 8, rep); CHECK(st(rep) == 0);            /* Firmware darf gelesen werden */
        le32(pl, 0x280000 - 16); le32(pl + 4, 64); n = cmd(0x12, pl, 8, rep); CHECK(st(rep) != 0);   /* ueber das Ende */
        uint32_t c = crc32(img, il);
        le32(pl, il); le32(pl + 4, c + 1); n = cmd(0x14, pl, 8, rep); CHECK(st(rep) == -6 && !ota_take_install());
        le32(pl, 0x80001); le32(pl + 4, c); n = cmd(0x14, pl, 8, rep); CHECK(st(rep) == -5 && !ota_take_install());      /* zu gross */
        le32(pl, 0x100); le32(pl + 4, c); n = cmd(0x14, pl, 8, rep); CHECK(st(rep) == -5 && !ota_take_install());        /* zu klein */
        g_flash[5] ^= 1; le32(pl, il); le32(pl + 4, c); n = cmd(0x14, pl, 8, rep); CHECK(st(rep) == -7 && !ota_take_install()); g_flash[5] ^= 1;   /* anderer Header */
        le32(pl, il); le32(pl + 4, c); n = cmd(0x14, pl, 8, rep); CHECK(st(rep) == 0); CHECK(ota_take_install() == il && ota_take_install() == 0);
        qspi_install(QSPI_STAGE_START, il); CHECK(memcmp(g_flash, img, il) == 0);
        /* Schutz bleibt: Firmwarebereich ist per ERASE/WRITE weiter gesperrt */
        le32(pl, 0x2000); n = cmd(0x10, pl, 4, rep); CHECK(st(rep) != 0);
        /* unplausible Vektoren */
        le32(img + 0x2004, 0x00002201); memset(&g_flash[QSPI_STAGE_START], 0xFF, il);
        memcpy(&g_flash[QSPI_STAGE_START], img, il); c = crc32(img, il); le32(pl, il); le32(pl + 4, c); n = cmd(0x14, pl, 8, rep); CHECK(st(rep) == -8 && !ota_take_install());
    }
    n = cmd(0x7E, 0, 0, rep); CHECK(st(rep) == -4);
    CHECK(ota_frame_total((uint8_t[]){0xFD, 1, 0xFF, 0xFF}) < 0);
    printf(fails ? "%d FEHLER\n" : "alle Tests ok\n", fails);
    return fails != 0;
}
