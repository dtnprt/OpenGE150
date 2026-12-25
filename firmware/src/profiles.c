#include "profiles.h"
#include "nam_a2lite.h"

typedef struct { char name[40]; uint32_t off, nw; float trim, rsv; uint32_t r[2]; } mdl_ent_t;
typedef struct { char name[40]; uint32_t off, len, rate; float gain; uint32_t r[2]; } ir_ent_t;
typedef struct { uint32_t magic, version; uint8_t nm, ni; uint16_t pad; uint32_t total, crc; } pack_hdr_t;

static const uint8_t *s_base;
static const pack_hdr_t *s_h;
static int s_nm, s_ni;

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u)); }
    return ~c;
}

/* Demo pack inside the firmware image (demo/demo_pack.bin: A2.nam from NeuralAmpModelerCore, MIT, and our own synthetic cab IR) */
__asm__(".section .rodata.demo_pack,\"a\",%progbits\n.balign 8\n.global g_demo_pack\ng_demo_pack:\n.incbin \"../demo/demo_pack.bin\"\n.previous\n");
extern const uint8_t g_demo_pack[];
static int s_user = -1;

static int pack_open(const uint8_t *base)
{
    s_nm = s_ni = 0;
    s_base = base;
    s_h = (const pack_hdr_t *)s_base;
    if (s_h->magic != 0x4B50474Fu /* 'OGPK' */ || s_h->version != 1) return -1;
    if (s_h->total < 64 || s_h->total > 0x100000u) return -2;
    if (crc32(s_base + 64, s_h->total - 64) != s_h->crc) return -3;
    if (s_h->nm == 0 || s_h->nm > 16 || s_h->ni > 16) return -4;
    s_nm = s_h->nm; s_ni = s_h->ni;
    return 0;
}

/* The user's pack wins; without a valid one the built-in demo is used, so the device never starts without a model. */
int profiles_init(void)
{
    s_user = pack_open((const uint8_t *)PACK_ADDR);
    return s_user == 0 ? 0 : pack_open(g_demo_pack);
}
int profiles_user_status(void) { return s_user; }

static const mdl_ent_t *mdl(int i) { return (const mdl_ent_t *)(s_base + 64) + i; }
static const ir_ent_t *irent(int i) { return (const ir_ent_t *)(s_base + 64 + 64 * s_nm) + i; }

int profiles_model_count(void) { return s_nm; }
int profiles_ir_count(void) { return s_ni; }
const char *profiles_model_name(int i) { return (i >= 0 && i < s_nm) ? mdl(i)->name : "-"; }
const float *profiles_model_weights(int i) { return (i >= 0 && i < s_nm && mdl(i)->nw == NAM_A2L_NWEIGHTS) ? (const float *)(s_base + mdl(i)->off) : 0; }
float profiles_model_trim_db(int i) { return (i >= 0 && i < s_nm) ? mdl(i)->trim : 0.0f; }
const char *profiles_ir_name(int i) { return (i >= 0 && i < s_ni) ? irent(i)->name : "-"; }
const float *profiles_ir_taps(int i, int *len)
{
    if (i < 0 || i >= s_ni) { *len = 0; return 0; }
    *len = (int)irent(i)->len;
    return (const float *)(s_base + irent(i)->off);
}
