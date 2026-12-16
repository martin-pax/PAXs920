// i8080.h — jadro Intel 8080 (i8080.c)
#ifndef I8080_H
#define I8080_H
#include <stdint.h>
// sbernice - dodava stroj (m_pmd85.c, m_mato.c, m_iq151.c)
typedef struct {
    int  (*rd)(int addr);
    void (*wr)(int addr, int v);
    int  (*in)(int port);
    void (*out)(int port, int v);
} I80Bus;
typedef struct {
    const I80Bus *bus;
    int (*intack)(void);       // radic preruseni (8259): vrati adresu CALL, nebo -1
    int a, b, c, d, e, h, l, sp, pc;
    int fs, fz, fac, fp, fcy;
    int inte, halted, pending_irq;
    uint32_t cycles;
    int video_wait;            // 1 = delky instrukci se zpomalenim videem PMD 85
} I8080;
void i80_tables(void);
void i80_reset(I8080 *c);         // zachova bus, intack a video_wait
int  i80_step(I8080 *c);       // vraci takty
#endif
