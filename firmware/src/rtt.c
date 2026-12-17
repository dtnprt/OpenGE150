/* Minimal SEGGER-RTT compatible up-channel (debug output via SWD, no UART needed).
 * Read it on the PC with:   pyocd rtt -t mimxrt1050_quadspi
 * Non-blocking: if the host does not read, output is dropped. */
#include <stdint.h>
#include <stdarg.h>
#include "rtt.h"

#define RTT_UP_SIZE   4096
#define RTT_DOWN_SIZE 64

typedef struct {
    const char *name;
    char *buf;
    uint32_t size;
    volatile uint32_t wr;
    volatile uint32_t rd;
    uint32_t flags;
} rtt_ring_t;

typedef struct {
    char id[16];
    int32_t max_up, max_down;
    rtt_ring_t up[1];
    rtt_ring_t down[1];
} rtt_cb_t;

static char up_buf[RTT_UP_SIZE];
static char down_buf[RTT_DOWN_SIZE];
__attribute__((used, aligned(16))) volatile rtt_cb_t _SEGGER_RTT;

void rtt_init(void)
{
    volatile rtt_cb_t *cb = &_SEGGER_RTT;
    cb->max_up = 1; cb->max_down = 1;
    cb->up[0] = (rtt_ring_t){ "Terminal", up_buf, RTT_UP_SIZE, 0, 0, 0 };
    cb->down[0] = (rtt_ring_t){ "Terminal", down_buf, RTT_DOWN_SIZE, 0, 0, 0 };
    /* write the ID last so the host never sees a half-initialised block */
    static const char id[] = "SEGGER RTT";
    for (int i = 0; i < 16; i++) cb->id[i] = 0;
    __asm__ volatile("dmb");
    for (int i = 0; id[i]; i++) cb->id[i] = id[i];
}

void rtt_write(const char *s, int n)
{
    volatile rtt_ring_t *r = &_SEGGER_RTT.up[0];
    uint32_t wr = r->wr;
    for (int i = 0; i < n; i++) {
        uint32_t nx = wr + 1; if (nx >= r->size) nx = 0;
        if (nx == r->rd) break;                 /* full: drop */
        r->buf[wr] = s[i];
        wr = nx;
    }
    __asm__ volatile("dmb");
    r->wr = wr;
}

void rtt_puts(const char *s) { int n = 0; while (s[n]) n++; rtt_write(s, n); }

/* tiny printf: %d %u %x %02x %s %c %f(1 decimal) */
void rtt_printf(const char *fmt, ...)
{
    char out[160]; int o = 0;
    va_list ap; va_start(ap, fmt);
    for (const char *p = fmt; *p && o < 150; p++) {
        if (*p != '%') { out[o++] = *p; continue; }
        p++;
        int width = 0, zero = 0;
        if (*p == '0') { zero = 1; p++; }
        while (*p >= '0' && *p <= '9') width = width * 10 + (*p++ - '0');
        char tmp[16]; int t = 0;
        if (*p == 'd' || *p == 'u') {
            int32_t v = va_arg(ap, int32_t); uint32_t u = (*p == 'd' && v < 0) ? (uint32_t)-v : (uint32_t)v;
            do { tmp[t++] = '0' + u % 10; u /= 10; } while (u);
            if (*p == 'd' && v < 0) tmp[t++] = '-';
        } else if (*p == 'x') {
            uint32_t u = va_arg(ap, uint32_t);
            do { tmp[t++] = "0123456789abcdef"[u & 15]; u >>= 4; } while (u);
        } else if (*p == 'f') {
            double f = va_arg(ap, double); int neg = f < 0; if (neg) f = -f;
            int32_t ip = (int32_t)f, fp = (int32_t)((f - ip) * 10 + 0.5);
            if (fp >= 10) { ip++; fp = 0; }
            tmp[t++] = '0' + fp; tmp[t++] = '.';
            do { tmp[t++] = '0' + ip % 10; ip /= 10; } while (ip);
            if (neg) tmp[t++] = '-';
        } else if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && o < 150) out[o++] = *s++;
            continue;
        } else if (*p == 'c') { out[o++] = (char)va_arg(ap, int); continue; }
        else { out[o++] = *p; continue; }
        while (t < width && t < 15) tmp[t++] = zero ? '0' : ' ';
        while (t && o < 150) out[o++] = tmp[--t];
    }
    va_end(ap);
    rtt_write(out, o);
}
