#include <stdint.h>
#include <platform.h>
#include <xs1.h>
#include <xcore/clock.h>
#include <xcore/port.h>
#include "gamepi13.h"

#define AUDIO_CAPACITY 2048
#define SAMPLE_RATE 44100
#define AUDIO_PREROLL (2 * SAMPLE_RATE / 60)
#define PWM_CLOCK_DIVIDE 5
#define PWM_PERIOD_BITS 32
#define PWM_RATE (PLATFORM_REFERENCE_HZ / (2 * PWM_CLOCK_DIVIDE * PWM_PERIOD_BITS))
#define PWM_FRACTION_BITS 5
#define PWM_IDLE_DUTY ((PWM_PERIOD_BITS / 2) << PWM_FRACTION_BITS)

static uint8_t samples[AUDIO_CAPACITY];
static volatile unsigned written;
static volatile unsigned played;

void gamepi_queue_audio(unsigned count, const uint8_t *pulse1, const uint8_t *pulse2,
                         const uint8_t *triangle, const uint8_t *noise, const uint8_t *dpcm)
{
    unsigned next = written;
    if (count > AUDIO_CAPACITY - (next - played))
        return;

    for (unsigned i = 0; i < count; ++i) {
        // Pulse and triangle are 8-bit, noise 4-bit and DPCM 7-bit.
        // Their sum fits in one byte after rounding away two low bits.
        unsigned sum = pulse1[i] + pulse2[i] + triangle[i] + noise[i] + dpcm[i];
        samples[(next + i) % AUDIO_CAPACITY] = (sum + 2) >> 2;
    }
    // Single producer and consumer on tile 1; publish only completed samples.
    asm volatile("" ::: "memory");
    written = next + count;
}

void gamepi_audio(void)
{
    const xclock_t clock = XS1_CLKBLK_2;
    unsigned next = 0, phase = 0, level = 0, remainder = 0;
    int playing = 0;

    clock_enable(clock);
    // 10 MHz bit clock gives a 312.5 kHz carrier, farther from the audio band.
    clock_set_divide(clock, PWM_CLOCK_DIVIDE);
    port_start_buffered(PORT_AUDIO, PWM_PERIOD_BITS);
    port_set_clock(PORT_AUDIO, clock);
    port_out(PORT_AUDIO, 0xffff);
    clock_start(clock);

    while (1) {
        phase += SAMPLE_RATE;
        if (phase >= PWM_RATE) {
            phase -= PWM_RATE;
            const unsigned available = written - next;
            if (available >= AUDIO_PREROLL)
                playing = 1;
            if (playing && available != 0) {
                asm volatile("" ::: "memory");
                level = samples[next % AUDIO_CAPACITY];
                asm volatile("" ::: "memory");
                played = ++next;
            } else {
                playing = 0;
                level = 0;
            }
        }

        // Carry fractional duty across periods. This preserves two more bits
        // of the mix at the same gain without enlarging the queue.
        const unsigned duty = PWM_IDLE_DUTY + level + remainder;
        remainder = duty & ((1u << PWM_FRACTION_BITS) - 1);
        const unsigned high_bits = duty >> PWM_FRACTION_BITS;
        port_out(PORT_AUDIO, (1u << high_bits) - 1);
    }
}
