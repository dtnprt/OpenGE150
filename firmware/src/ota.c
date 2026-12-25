#include <string.h>
#include "ota.h"
#include "qspi.h"
#include "profiles.h"

#ifndef OTA_FLASH_PTR
#define OTA_FLASH_PTR(off) ((const uint8_t *)(QSPI_BASE_ADDR + (off)))
#endif
void bridge_reload_profiles(void);

uint16_t ota_crc16(const uint8_t *p, uint32_t n)
{
    uint16_t c = 0xFFFF;
    while (n--) { c ^= (uint16_t)(*p++) << 8; for (int k = 0; k < 8; k++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1); }
    return c;
}

static uint32_t crc32_upd(uint32_t c, const uint8_t *p, uint32_t n)
{
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u)); }
    return c;
}

static uint32_t s_install_len;
uint32_t ota_take_install(void) { uint32_t n = s_install_len; s_install_len = 0; return n; }

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

int ota_frame_total(const uint8_t *h)
{
    if (h[0] != OTA_START) return -1;
    uint32_t len = h[2] | (h[3] << 8);
    if (len > OTA_MAX_PAYLOAD) return -1;
    return (int)(4 + len + 2);
}

static int finish(uint8_t *reply, uint8_t cmd, const uint8_t *body, uint32_t blen)
{
    reply[0] = OTA_START; reply[1] = 0x80 | cmd; reply[2] = blen; reply[3] = blen >> 8;
    memcpy(reply + 4, body, blen);
    uint16_t c = ota_crc16(reply + 1, 3 + blen);
    reply[4 + blen] = c; reply[5 + blen] = c >> 8;
    return (int)(6 + blen);
}

int ota_handle(const uint8_t *f, int n, uint8_t *reply)
{
    const int total = ota_frame_total(f);
    if (total < 0 || n < total) return 0;
    const uint8_t cmd = f[1];
    const uint32_t len = f[2] | (f[3] << 8);
    const uint8_t *p = f + 4;
    uint16_t crc = (uint16_t)(f[4 + len] | (f[5 + len] << 8));
    uint8_t body[48]; uint32_t bl = 1; body[0] = 0;

    if (ota_crc16(f + 1, 3 + len) != crc) { body[0] = (uint8_t)-2; return finish(reply, cmd, body, 1); }

    switch (cmd) {
    case 0x01: {
        uint32_t id = 0; int r = qspi_jedec(&id);
        body[0] = (uint8_t)r; body[1] = 2; wr32(body + 2, id); wr32(body + 6, QSPI_USER_START); wr32(body + 10, QSPI_USER_END);
        body[14] = (uint8_t)profiles_init(); body[15] = (uint8_t)profiles_model_count(); body[16] = (uint8_t)profiles_ir_count();
        wr32(body + 17, QSPI_STAGE_START); wr32(body + 21, QSPI_STAGE_END);
        { uint8_t a, m; uint16_t u, o; rt_load(&a, &m, &u, &o); body[25] = a; body[26] = m; body[27] = (uint8_t)u; body[28] = (uint8_t)(u >> 8); body[29] = (uint8_t)o; body[30] = (uint8_t)(o >> 8); }
        bl = 31; break;
    }
    case 0x02: {                                   /* NAME: kind u8 (0 Modell, 1 IR), index u8 -> 40 Byte Name */
        if (len != 2) { body[0] = (uint8_t)-3; break; }
        const char *nm = p[0] == 0 ? profiles_model_name(p[1]) : profiles_ir_name(p[1]);
        memset(body + 1, 0, 40); strncpy((char *)body + 1, nm, 39); bl = 41; break;
    }
    case 0x10:
        body[0] = (len == 4) ? (uint8_t)qspi_erase_4k(rd32(p)) : (uint8_t)-3; break;
    case 0x11:
        body[0] = (len > 4 && len <= 4 + 256) ? (uint8_t)qspi_program(rd32(p), p + 4, len - 4) : (uint8_t)-3; break;
    case 0x12:
        if (len == 8) {
            uint32_t a = rd32(p), l = rd32(p + 4);
            if (l <= QSPI_STAGE_END && a <= QSPI_STAGE_END - l) {
                wr32(body + 1, ~crc32_upd(0xFFFFFFFFu, OTA_FLASH_PTR(a), l)); bl = 5;
            } else body[0] = (uint8_t)-1;
        } else body[0] = (uint8_t)-3;
        break;
    case 0x13:
        bridge_reload_profiles();
        (void)profiles_init(); body[0] = (uint8_t)profiles_user_status(); body[1] = (uint8_t)profiles_model_count(); body[2] = (uint8_t)profiles_ir_count(); bl = 3; break;
    case 0x14: {                                   /* INSTALL: len u32, crc32 u32 */
        if (len != 8) { body[0] = (uint8_t)-3; break; }
        const uint32_t il = rd32(p), ic = rd32(p + 4);
        const uint8_t *st = OTA_FLASH_PTR(QSPI_STAGE_START), *cur = OTA_FLASH_PTR(0);
        if (il < 0x2100u || il > QSPI_FW_MAX) { body[0] = (uint8_t)-5; break; }
        if (~crc32_upd(0xFFFFFFFFu, st, il) != ic) { body[0] = (uint8_t)-6; break; }
        if (memcmp(st, cur, 0x2000) != 0) { body[0] = (uint8_t)-7; break; }       /* FCB, IVT, DCD muessen identisch sein */
        const uint32_t sp = rd32(st + 0x2000), rv = rd32(st + 0x2004);
        if (sp < 0x20000000u || sp > 0x20080000u || !(rv & 1u) || (rv & ~1u) < 0x60002000u || (rv & ~1u) >= 0x60000000u + il) { body[0] = (uint8_t)-8; break; }
        s_install_len = il; break;
    }
    default: body[0] = (uint8_t)-4; break;
    }
    return finish(reply, cmd, body, bl);
}
