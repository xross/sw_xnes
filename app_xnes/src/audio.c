#include <stdint.h>
#include <platform.h>
#include <xs1.h>
#include <xcore/clock.h>
#include <xcore/port.h>
#include "gamepi13.h"

#define AUDIO_CAPACITY 2048
#define PWM_RATE 62500
#define SAMPLE_RATE 44100
#define AUDIO_PREROLL (2 * SAMPLE_RATE / 60)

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
        // The APU produces unsigned component amplitudes. Leave room for
        // simultaneous voices and hold 50% duty when all voices are idle.
        unsigned sum = pulse1[i] + pulse2[i] + triangle[i] + noise[i] + dpcm[i];
        samples[(next + i) % AUDIO_CAPACITY] = 128 + (sum >> 4);
    }
    // Single producer and consumer on tile 1; publish only completed samples.
    asm volatile("" ::: "memory");
    written = next + count;
}

void gamepi_audio(void)
{
    const xclock_t clock = XS1_CLKBLK_2;
    unsigned next = 0, phase = 0, level = 128, remainder = 0;
    int playing = 0;

    clock_enable(clock);
    clock_set_divide(clock, 25);  // 100 MHz / (2 * 25) = 2 MHz
    port_start_buffered(PORT_AUDIO, 32);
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
                level = 128;
            }
        }

        // Keep the low three bits as fractional PWM duty across periods.
        unsigned duty = level + remainder;
        remainder = duty & 7;
        unsigned high_bits = duty >> 3;
        port_out(PORT_AUDIO, (1u << high_bits) - 1);
    }
}
