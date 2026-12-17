#pragma once
void rtt_init(void);
void rtt_write(const char *s, int n);
void rtt_puts(const char *s);
void rtt_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
