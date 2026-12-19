/*
 * The Falcon030's sound system, for ST_TT builds only (sdltt, tt_host): the
 * sound matrix (Atari's "crossbar") between its sources (DMA playback, the
 * DSP's transmit, the external input, the ADC) and its destinations (the
 * DAC, DMA record, the DSP's receive, the external output), $FF8900-$FF8943
 * (Hatari's crossbar.c the reference for its bits):
 *
 *   $FF8900  bits 0-1 SNDINT (GPIP 7) on play/record frames, 2-3 SOUNDINT
 *            (Timer A's input) on them
 *   $FF8901  bit 0 play, 1 play repeat, 4 record, 5 record repeat (a
 *            running channel keeps its repeat bit), 7 which channel the
 *            frame registers show
 *   $FF8903-$FF8913  frame start, counter, end (the selected channel's)
 *   $FF8920  play tracks - 1 (bits 1-0), the track the DAC hears (5-4)
 *   $FF8921  bits 1-0 the STE's rate, 6 16 bits, 7 mono (8 bits only)
 *   $FF8930  the sources: DMA play bits 3-0, the DSP's transmit 7-4 (bit 7
 *            connected, 6-5 the clock: 0 25.175 MHz, 1 external, 2 32 MHz)
 *   $FF8932  the destinations: DMA record 3-0, the DSP's receive 7-4 (bit 7
 *            connected), the external output 11-8, the DAC 15-12; each its
 *            source in bits 2-1 of its nybble: 0 DMA play, 1 DSP, 2 external,
 *            3 ADC
 *   $FF8934/5  the external and internal clocks' dividers: the rate is the
 *            clock / 256 / (divider + 1) (25.175 MHz: 49170, 32780, ...;
 *            32 MHz: 62500, ...), 0 the STE's rates from $FF8921
 *   $FF8936  record tracks; $FF8937 the codec's adder: bit 0 the ADC, bit 1
 *            the matrix; $FF8938 the ADC's inputs (1 the YM, 0 the
 *            microphone); $FF8939 its gain (1.5 dB steps, left in the high
 *            nybble); $FF893A the DAC's attenuation (1.5 dB steps, bits 11-8
 *            left, 7-4 right); $FF893C the codec's status; $FF8940/2 GPIO
 *
 * Time: two word clocks (25.175 MHz and 32 MHz, the STE's rate on the first
 * when the divider is 0), each a slot per 16-bit word: 2 x tracks a sample
 * frame. At a slot DMA play reads its word (a byte in 8-bit stereo, a
 * byte every two in mono), the DSP's SSI trades its word (run up to then,
 * slot by slot: its frame sync at the first), and each destination takes
 * its source's: the DAC the heard track's left and right, DMA record its
 * words into RAM, the DSP's receive its RX. The slots are worked through
 * up to the bus's present at every line's end, register access and host
 * interface access (falcon_snd_advance(): the DSP runs inside it). The DAC's
 * value is sampled at the output rate into a ring the render side mixes
 * with the YM2149 as the codec's adder and gains say (audio.c).
 *
 * The handshake from DMA play to the DSP's receive ($FF8932 bits 7-4
 * %1000): a word only when the DSP's PC4 asks (falcon_dsp.c), at 32 MHz two
 * bits late (Hatari's crossbar; NoCrew's MP2 decoders). The ADC a source
 * on its own clock: the YM2149 in time (a second YM here), the microphone
 * silence. Nothing on the DSP's port connector or the external input
 * (silence; a source on the external clock gets no slots). The handshake
 * from the DSP's transmit to DMA record ($FF8932 bits 2-0 %010) records
 * only when the DSP transmits a word (or raises PC5).
 */
#include <string.h>
#include "st_internal.h"

#ifdef ST_TT

#define RING_FRAMES     32768u              /* the DAC at the output rate (power of two) */
#define CLOCK_25        25175000u
#define CLOCK_32        32000000u

typedef struct {
    bool running, loop;
    uint32_t start, end, pos;               /* the frame running: pos the next byte */
} sdma_t;

typedef struct {
    uint64_t next;                          /* the next slot, bus cycles 32.32 */
    uint64_t period;
    int word;                               /* the slot within the sample frame */
    bool on;
} sclock_t;

static struct {
    uint8_t irq;                            /* $FF8900 */
    uint8_t select;                         /* $FF8901 bit 7 */
    uint32_t start[2], end[2];              /* $FF8903-$FF8913 as written: play, record */
    uint8_t tracks, mode;                   /* $FF8920, $FF8921 */
    uint16_t src, dst;                      /* $FF8930, $FF8932 */
    uint8_t ext_div, int_div;               /* $FF8934, $FF8935 */
    uint8_t rec_tracks, codec_in, adc_in, gain;     /* $FF8936-$FF8939 */
    uint16_t atten, status;                 /* $FF893A, $FF893C */
    uint16_t gpio_dir, gpio;                /* $FF8940, $FF8942 */
    uint16_t mw_mask;                       /* $FF8924 */
    uint64_t mw_time;                       /* its write: NOTed for 4 bus cycles (Hatari's) */
    sdma_t play, rec;
    sclock_t clk[2];                        /* 25.175 MHz, 32 MHz */
    int16_t dma_word;                       /* DMA play's last word */
    int16_t dsp_word;                       /* the DSP's last word out */
    bool hs_request;                        /* the DSP's PC4: DMA play's next word wanted (handshake) */
    bool hs_rec_ready;                      /* the DSP's PC5: DSP TX word ready for DMA record (handshake) */
    uint64_t slot_now;                      /* the slot being worked: its bus cycle */
    uint16_t hs_last;                       /* the handshake's word before (its skew at 32 MHz) */
    int16_t dac[2];
    uint64_t out_now;                       /* output samples made */
    int16_t ring[RING_FRAMES][2];
} fs;

static const uint32_t ste_rates[4] = { 6258, 12517, 25033, 50066 };

/* ---- The clocks ---- */

static bool ste_mode(void)
{
    return fs.int_div == 0;
}

/* A source's clock (0 25.175 MHz, 1 32 MHz, -1 none: the external clock) */
static int source_clock(int shift)
{
    if (ste_mode()) {
        return 0;
    }
    int c = (fs.src >> shift) & 3;
    return c == 0 ? 0 : c == 2 ? 1 : -1;
}

static int play_clock(void)
{
    return source_clock(1);
}

/* The ADC's own clock ($FF8930 bits 13-12: 0 25.175 MHz, 1 external, 2 32
 * MHz), running while a destination takes it: the DAC, DMA record (while
 * it records), the external output */
static int adc_clock(void)
{
    return source_clock(12);
}

static bool adc_used(void)
{
    return ((fs.dst >> 13) & 3) == 3 || (fs.rec.running && ((fs.dst >> 1) & 3) == 3) || ((fs.dst >> 9) & 3) == 3;
}

static int dsp_clock(void)
{
    return source_clock(5);
}

static bool dsp_out(void)
{
    return (fs.src & 0x80) != 0;            /* the DSP's transmit connected */
}

static bool dsp_in(void)
{
    return (fs.dst & 0x80) != 0;            /* its receive connected */
}

/* The DSP's receive from DMA play in handshake mode ($FF8932 bits 7-4
 * %1000: connected, DMA play, its bit 4 clear: handshake on): DMA play then
 * moves a word only when the DSP asks, PC4 high (Hatari's crossbar) */
static bool dma_handshake(void)
{
    return ((fs.dst >> 4) & 0xF) == 0x8;
}

/* DMA record from the DSP's transmit in handshake mode ($FF8932 bits 2-0
 * %010: source DSP transmit, bit 0 clear: handshake on) */
static bool rec_handshake(void)
{
    return dsp_out() && (fs.dst & 0x07) == 0x02;
}

void falcon_snd_dsp_request(void)
{
    fs.hs_request = true;
}

void falcon_snd_dsp_rec_ready(void)
{
    fs.hs_rec_ready = true;
}

static int tracks(void)
{
    return (fs.tracks & 3) + 1;
}

static uint32_t rate(int c)
{
    if (ste_mode()) {
        return ste_rates[fs.mode & 3];
    }
    return (c ? CLOCK_32 : CLOCK_25) / 256u / ((fs.int_div & 15) + 1u);
}

/* The clocks something uses run; one starting counts from now */
static void clocks_update(void)
{
    uint64_t now = st_bus_now() << 32;
    for (int c = 0; c < 2; c++) {
        int rec_clock = (fs.dst & 6) == 0 ? play_clock() : (fs.dst & 6) == 2 ? dsp_clock() :
                        (fs.dst & 6) == 6 ? adc_clock() : -1;
        bool on = (fs.play.running && play_clock() == c) || ((dsp_out() || dsp_in()) && dsp_clock() == c) ||
                  (fs.rec.running && rec_clock == c) || (adc_used() && adc_clock() == c);
        sclock_t *k = &fs.clk[c];
        uint64_t period = ((uint64_t)ST_CPU_HZ << 32) / ((uint64_t)rate(c) * 2u * (unsigned)tracks());
        if (on && !k->on) {
            k->next = now + period;
            k->word = 0;
        }
        k->on = on;
        k->period = period;
    }
    /* A DAC whose source stopped hears silence (the matrix sends it 0s) */
    int dac_src = (fs.dst >> 13) & 3;
    int c = dac_src == 0 ? (fs.play.running ? play_clock() : -1) : dac_src == 1 && dsp_out() ? dsp_clock() :
            dac_src == 3 ? adc_clock() : -1;
    if (c < 0 || !fs.clk[c].on) {
        fs.dac[0] = fs.dac[1] = 0;
        fs.dma_word = 0;
    }
}

/* ---- DMA ---- */

static void sndint_update(void)
{
    st_update_gpip7();
}

/* SNDINT (GPIP 7): low while a channel whose bit $FF8900 sets runs (Hatari's
 * measurements of a real Falcon) */
bool falcon_snd_sndint(void)
{
    return !((fs.play.running && (fs.irq & 1)) || (fs.rec.running && (fs.irq & 2)));
}

/* A frame's end: SOUNDINT clocks Timer A, SNDINT pulses idle, the next
 * frame or the end */
static void frame_end(sdma_t *d, int ch)
{
    if (fs.irq & (4 << ch)) {
        mfp_timer_event(MFP_TIMER_A);
    }
    if (d->loop) {
        d->start = fs.start[ch];
        d->end = fs.end[ch];
        d->pos = d->start;
        if (fs.irq & (1 << ch)) {
            mfp_set_gpip(MFP_GPIP_MONO, 1);     /* (idle for a moment: an edge) */
        }
    } else {
        d->running = false;
        clocks_update();
    }
    sndint_update();
}

static void dma_start(sdma_t *d, int ch, bool loop)
{
    d->running = true;
    d->loop = loop;
    d->start = fs.start[ch];
    d->end = fs.end[ch];
    d->pos = d->start;
    clocks_update();
    sndint_update();
}

static inline uint8_t ram8(uint32_t a)
{
    return a < st.ram_size ? st.ram[a ^ 1] : 0xFF;
}

/* DMA play's next word (a byte: 8-bit samples to 16 bits) */
static int16_t play_word(int word)
{
    sdma_t *d = &fs.play;
    if (!d->running) {
        return 0;
    }
    int16_t v;
    if (fs.mode & 0x40) {                   /* 16 bits */
        v = (int16_t)(uint16_t)((ram8(d->pos) << 8) | ram8(d->pos + 1));
        d->pos += 2;
    } else {
        v = (int16_t)(int8_t)ram8(d->pos) * 256;
        if (!(fs.mode & 0x80) || (word & 1)) {
            d->pos += 1;                    /* (mono: each byte to both of a track's words) */
        }
    }
    if (d->pos >= d->end) {
        frame_end(d, 0);
    }
    return v;
}

static void record_word(int16_t v)
{
    sdma_t *d = &fs.rec;
    if (!d->running) {
        return;
    }
    if (d->pos + 1 < st.ram_size) {
        st.ram[d->pos ^ 1] = (uint8_t)((uint16_t)v >> 8);
        st.ram[(d->pos + 1) ^ 1] = (uint8_t)v;
        video_wrote(d->pos);
    }
    d->pos += 2;
    if (d->pos >= d->end) {
        frame_end(d, 1);
    }
}

/* ---- The ADC: the YM2149 (or the microphone) as a matrix source ----
 *
 * The render side synthesises the YM for the DAC through the codec's adder
 * (audio.c); DMA record, the DSP's receive and a DAC routed to the ADC
 * through the matrix need its samples here, in time: a second YM, psg.c's
 * algorithms (250 kHz ticks, the 17-bit noise, the 32-step envelope, the
 * channels' levels averaged over each sample's ticks), fed every register
 * write with its time (falcon_snd_ym_write(), psg.c) and stepped to each
 * slot that takes an ADC word. Then the codec's way: 3/4 of the sum, the
 * ADC's gain (audio.c's table), its DC away. The microphone's input is
 * silence (nothing plugged in).
 */
#define ADC_YM_HZ   250000u

static struct {
    uint8_t reg[14];
    uint16_t tone_count[3];
    uint8_t tone_out[3];
    uint32_t noise_count, lfsr;
    uint8_t noise_out;
    uint32_t env_count;
    uint8_t env_pos, env_attack, env_holding, env_hold;
    uint64_t t;                             /* bus cycles: advanced to here */
    uint64_t frac;                          /* ticks still to come, 32.32 */
    uint64_t sum, ticks;                    /* the channels' level x ticks since the last sample */
    int32_t dc[2];
} ay = { .lfsr = 1 };

static const uint16_t ay_level[32] = {
       0,   40,   48,   57,   68,   81,   97,  115,  137,  163,  194,  231,
     274,  326,  388,  461,  548,  652,  775,  921, 1096, 1303, 1549, 1842,
    2190, 2604, 3097, 3683, 4379, 5207, 6192, 8191,
};

static void ay_env(uint32_t ticks)
{
    uint32_t ep = ay.reg[11] | (ay.reg[12] << 8);
    ep = ep ? ep : 1;
    ay.env_count += ticks;
    while (ay.env_count >= ep && !ay.env_holding) {
        ay.env_count -= ep;
        if (++ay.env_pos > 31) {
            uint8_t sh = ay.reg[13];
            ay.env_pos = 0;
            if (!(sh & 8)) {
                ay.env_holding = 1;
                ay.env_hold = 0;
            } else if (sh & 1) {
                ay.env_holding = 1;
                ay.env_hold = ((sh >> 1) ^ (sh >> 2)) & 1 ? 31 : 0;
            } else if (sh & 2) {
                ay.env_attack ^= 1;
            }
        }
    }
    if (ay.env_holding) {
        ay.env_count = 0;
    }
}

/* Its channels' level through `ticks` ticks into ay.sum */
static void ay_step(uint32_t ticks)
{
    while (ticks) {
        uint32_t n = ticks > 64 ? 64 : ticks;   /* (noise and envelope sampled each 64) */
        ticks -= n;
        ay_env(n);
        uint32_t np = ay.reg[6] ? ay.reg[6] * 2u : 2u;
        ay.noise_count += n;
        while (ay.noise_count >= np) {
            ay.noise_count -= np;
            uint32_t bit = (ay.lfsr ^ (ay.lfsr >> 3)) & 1;
            ay.lfsr = (ay.lfsr >> 1) | (bit << 16);
        }
        ay.noise_out = ay.lfsr & 1;
        uint8_t env = ay.env_holding ? ay.env_hold : ay.env_attack ? ay.env_pos : 31 - ay.env_pos;
        for (int ch = 0; ch < 3; ch++) {
            bool tone_off = (ay.reg[7] >> ch) & 1, noise_off = (ay.reg[7] >> (ch + 3)) & 1;
            uint32_t high = n;
            if (!tone_off) {
                uint32_t period = ay.reg[ch * 2] | ((ay.reg[ch * 2 + 1] & 15) << 8), count = ay.tone_count[ch], left = n;
                period = period ? period : 1;
                count = count >= period ? period - 1 : count;
                high = 0;
                while (left) {
                    uint32_t to = period - count;
                    if (to > left) {
                        high += ay.tone_out[ch] ? left : 0;
                        count += left;
                        break;
                    }
                    high += ay.tone_out[ch] ? to : 0;
                    left -= to;
                    count = 0;
                    ay.tone_out[ch] ^= 1;
                }
                ay.tone_count[ch] = (uint16_t)count;
            }
            if (!(noise_off || ay.noise_out) || high == 0) {
                continue;
            }
            uint8_t vol = ay.reg[8 + ch];
            ay.sum += (uint64_t)ay_level[(vol & 0x10) ? env : (vol & 15) ? (vol & 15) * 2 + 1 : 0] * high;
        }
        ay.ticks += n;
    }
}

static void ay_to(uint64_t now)
{
    if (now <= ay.t) {
        return;
    }
    ay.frac += ((now - ay.t) * (uint64_t)ADC_YM_HZ << 32) / ST_CPU_HZ;
    ay.t = now;
    uint32_t ticks = (uint32_t)(ay.frac >> 32);
    ay.frac &= 0xFFFFFFFFu;
    if (ticks > 65536) {
        ticks = 65536;                      /* (a long quiet stretch: its phase doesn't matter) */
        ay.sum = ay.ticks = 0;
    }
    ay_step(ticks);
}

void falcon_snd_ym_write(uint8_t reg, uint8_t v)
{
    if (reg >= 14) {
        return;
    }
    ay_to(st_access_now());
    ay.reg[reg] = v;
    if (reg == 13) {
        ay.env_count = 0;
        ay.env_pos = 0;
        ay.env_attack = (v & 4) != 0;
        ay.env_holding = 0;
    }
}

/* The ADC's word now: left for a frame's even words, right for odd */
static int16_t adc_word(int word)
{
    static const uint16_t gain[16] = {
        4915, 5841, 6942, 8250, 9806, 11654, 13851, 16462, 19565, 23253, 27636, 32846, 39037, 46396, 55142, 65535,
    };
    static int32_t level;
    if ((word & 1) == 0) {
        ay_to(fs.slot_now);
        if (ay.ticks) {
            level = (int32_t)(ay.sum / ay.ticks) * 3 / 4;
            ay.sum = ay.ticks = 0;
        }
    }
    int ch = word & 1;
    bool ym = ch ? (fs.adc_in & 1) : (fs.adc_in & 2);
    int32_t y = ym ? (int32_t)((int64_t)level * gain[ch ? fs.gain & 15 : fs.gain >> 4] >> 16) : 0;
    ay.dc[ch] += ((y << 8) - ay.dc[ch]) >> 10;     /* (its DC away: ~20 Hz, as the render side's) */
    int32_t v = y - (ay.dc[ch] >> 8);
    return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

/* ---- A slot ---- */

/* A destination's source's word now (nybble's bits 2-1: DMA, DSP, external, ADC) */
static int16_t source_word(int nybble, int word)
{
    switch ((nybble >> 1) & 3) {
    case 0: return fs.dma_word;
    case 1: return fs.dsp_word;
    case 3: return adc_word(word);
    default: return 0;                      /* (the external input: nothing plugged in) */
    }
}

static void slot(int c)
{
    sclock_t *k = &fs.clk[c];
    int word = k->word;
    bool dma_here = play_clock() == c, dsp_here = dsp_clock() == c && (dsp_out() || dsp_in());
    bool adc_here = adc_clock() == c && adc_used();
    if (dma_here && dma_handshake()) {
        /* A word for the DSP's request, one a slot at most: at 32 MHz two
         * bits late, the word before's low 14 and this one's top 2 (Hatari:
         * NoCrew's MP2 decoders shift it back, Amanita and Lost Blubb's
         * kind) */
        if (fs.hs_request && fs.play.running) {
            fs.hs_request = false;
            uint16_t v = (uint16_t)play_word(word);
            fs.dma_word = (int16_t)v;
            if (c == 1) {
                uint16_t late = (uint16_t)(fs.hs_last << 2 | v >> 14);
                fs.hs_last = v;
                v = late;
            }
            falcon_dsp_ssi_receive((uint32_t)v << 8);
        }
    } else if (dma_here) {
        fs.dma_word = play_word(word);
    }
    bool dsp_tx_valid = false;
    if (dsp_here) {
        uint32_t rx = (uint32_t)(uint16_t)source_word(fs.dst >> 4, word) << 8;
        uint32_t tx = falcon_dsp_ssi(rx, dsp_in() && !dma_handshake(), word == 0, &dsp_tx_valid);
        fs.dsp_word = dsp_out() ? (int16_t)(uint16_t)(tx >> 8) : 0;
    }
    /* The DAC hears its source's monitored track (when that source runs on this clock) */
    int dac_src = (fs.dst >> 13) & 3;
    if ((dac_src == 0 && dma_here) || (dac_src == 1 && dsp_here) || (dac_src == 3 && adc_here)) {
        if (word / 2 == ((fs.tracks >> 4) & 3)) {
            fs.dac[word & 1] = source_word(fs.dst >> 12, word);
        }
    }
    int rec_src = (fs.dst >> 1) & 3;
    if ((rec_src == 0 && dma_here) || (rec_src == 1 && dsp_here) || (rec_src == 3 && adc_here)) {
        if (rec_src == 1 && rec_handshake()) {
            if (dsp_tx_valid || fs.hs_rec_ready) {
                fs.hs_rec_ready = false;
                record_word(fs.dsp_word);
            }
        } else {
            record_word(source_word(fs.dst, word));
        }
    }
    k->word = word + 1 >= 2 * tracks() ? 0 : word + 1;
}

/* The DAC sampled at the output rate up to bus time t (the codec's adder
 * taking the matrix, the attenuation's 1.5 dB steps) */
static void out_until(uint64_t t)
{
    uint64_t due = t * ST_AUDIO_HZ / ST_CPU_HZ;
    if (due <= fs.out_now) {
        return;
    }
    int16_t l = 0, r = 0;
    if (fs.codec_in & 2) {
        static const uint16_t att[16] = {
            65535, 55142, 46396, 39037, 32846, 27636, 23253, 19565, 16462, 13851, 11654, 9806, 8250, 6942, 5841, 4915,
        };
        l = (int16_t)(fs.dac[0] * att[(fs.atten >> 8) & 15] >> 16);
        r = (int16_t)(fs.dac[1] * att[(fs.atten >> 4) & 15] >> 16);
    }
    if (due - fs.out_now > RING_FRAMES) {
        fs.out_now = due - RING_FRAMES;
    }
    for (uint64_t k = fs.out_now; k < due; k++) {
        fs.ring[k & (RING_FRAMES - 1)][0] = l;
        fs.ring[k & (RING_FRAMES - 1)][1] = r;
    }
    fs.out_now = due;
}

/* Everything up to the bus's time t: the slots in order, the DSP run
 * between them, the DAC's samples */
void falcon_snd_advance(uint64_t t)
{
    uint64_t t32 = t << 32;
    for (;;) {
        int c = -1;
        for (int i = 0; i < 2; i++) {
            if (fs.clk[i].on && fs.clk[i].next <= t32 && (c < 0 || fs.clk[i].next < fs.clk[c].next)) {
                c = i;
            }
        }
        if (c < 0) {
            break;
        }
        uint64_t when = fs.clk[c].next >> 32;
        falcon_dsp_run(when);
        out_until(when);
        fs.clk[c].next += fs.clk[c].period;
        fs.slot_now = when;
        slot(c);
    }
    falcon_dsp_run(t);
    out_until(t);
}

/* The render side's: the DAC's sample k (left, right) */
void falcon_snd_sample(uint64_t k, int32_t *l, int32_t *r)
{
    *l = fs.ring[k & (RING_FRAMES - 1)][0];
    *r = fs.ring[k & (RING_FRAMES - 1)][1];
}

/* ---- Registers ---- */

void falcon_snd_reset(void)
{
    falcon_snd_advance(st_bus_now());
    uint64_t out_now = fs.out_now;
    memset(&fs, 0, sizeof(fs));
    fs.out_now = out_now;
    memset(&ay, 0, sizeof(ay));                 /* (the YM's registers reset with it: psg_reset()) */
    ay.lfsr = 1;
    ay.reg[7] = 0xFF;
    ay.t = st_bus_now();
    fs.irq = 0x05;
    fs.start[0] = fs.start[1] = fs.end[0] = fs.end[1] = 0xFFFFFE;
    fs.mode = 0x03;
    fs.codec_in = 3;
    fs.adc_in = 3;
    fs.status = 0x2401;
    clocks_update();
    audio_falcon_codec(fs.codec_in, fs.adc_in, fs.gain);
    sndint_update();
}

static uint32_t counter(void)
{
    const sdma_t *d = fs.select ? &fs.rec : &fs.play;
    return d->running ? d->pos : fs.start[fs.select];
}

uint8_t falcon_snd_read(uint32_t a)
{
    falcon_snd_advance(st_access_now());
    int ch = fs.select;
    switch (a) {
    case 0xFF8900: return fs.irq;
    case 0xFF8901:
        return (uint8_t)(fs.select << 7 | (fs.rec.running ? 0x10 : 0) | (fs.rec.loop ? 0x20 : 0) |
                         (fs.play.running ? 0x01 : 0) | (fs.play.loop ? 0x02 : 0));
    case 0xFF8903: return fs.start[ch] >> 16;
    case 0xFF8905: return fs.start[ch] >> 8;
    case 0xFF8907: return fs.start[ch];
    case 0xFF8909: return counter() >> 16;
    case 0xFF890B: return counter() >> 8;
    case 0xFF890D: return counter();
    case 0xFF890F: return fs.end[ch] >> 16;
    case 0xFF8911: return fs.end[ch] >> 8;
    case 0xFF8913: return fs.end[ch];
    case 0xFF8920: return fs.tracks;
    case 0xFF8921: return fs.mode;
    case 0xFF8922: case 0xFF8923: return 0;     /* (no Microwire: its data reads 0, Hatari's) */
    case 0xFF8924: case 0xFF8925: {
        uint16_t m = st_access_now() - fs.mw_time < 4 ? (uint16_t)~fs.mw_mask : fs.mw_mask;
        return a & 1 ? m : m >> 8;
    }
    case 0xFF8930: return fs.src >> 8;
    case 0xFF8931: return fs.src;
    case 0xFF8932: return fs.dst >> 8;
    case 0xFF8933: return fs.dst;
    case 0xFF8934: return fs.ext_div;
    case 0xFF8935: return fs.int_div;
    case 0xFF8936: return fs.rec_tracks;
    case 0xFF8937: return fs.codec_in;
    case 0xFF8938: return fs.adc_in;
    case 0xFF8939: return fs.gain;
    case 0xFF893A: return fs.atten >> 8;
    case 0xFF893B: return fs.atten;
    case 0xFF893C: return fs.status >> 8;
    case 0xFF893D: return fs.status;
    case 0xFF8940: return fs.gpio_dir >> 8;
    case 0xFF8941: return fs.gpio_dir;
    case 0xFF8942: return fs.gpio >> 8;
    case 0xFF8943: return fs.gpio;
    }
    return 0;
}

static void set24(uint32_t *r, uint32_t a, uint32_t base, uint8_t v)
{
    int s = 16 - 8 * (int)((a - base) / 2);
    *r = ((*r & ~(0xFFu << s)) | ((uint32_t)v << s)) & 0xFFFFFE;
}

void falcon_snd_write(uint32_t a, uint8_t v)
{
    if (st_debug_dsp && (a >= 0xFF8930 || a == 0xFF8920 || a == 0xFF8921)) {
        ST_LOGI("matrix write $%06X = $%02X, frame %u", (unsigned)a, v, (unsigned)st.frames);
    }
    falcon_snd_advance(st_access_now());
    int ch = fs.select;
    switch (a) {
    case 0xFF8900: fs.irq = v & 0x0F; sndint_update(); break;
    case 0xFF8901:
        fs.select = v >> 7;
        if ((v & 0x01) && !fs.play.running) {
            dma_start(&fs.play, 0, (v & 0x02) != 0);
        } else if (!(v & 0x01) && fs.play.running) {
            fs.play.running = fs.play.loop = false;
            clocks_update();
            sndint_update();
        }
        if ((v & 0x10) && !fs.rec.running) {
            dma_start(&fs.rec, 1, (v & 0x20) != 0);
        } else if (!(v & 0x10) && fs.rec.running) {
            fs.rec.running = fs.rec.loop = false;
            clocks_update();
            sndint_update();
        }
        break;
    case 0xFF8903: case 0xFF8905: case 0xFF8907: set24(&fs.start[ch], a, 0xFF8903, v); break;
    case 0xFF890F: case 0xFF8911: case 0xFF8913: set24(&fs.end[ch], a, 0xFF890F, v); break;
    case 0xFF8909: case 0xFF890B: case 0xFF890D: break;     /* (the counter: read only here) */
    case 0xFF8920: fs.tracks = v & 0x33; clocks_update(); break;
    case 0xFF8921: fs.mode = v & 0xC3; clocks_update(); break;
    case 0xFF8924: fs.mw_mask = (fs.mw_mask & 0x00FF) | (uint16_t)(v << 8); fs.mw_time = st_access_now(); break;
    case 0xFF8925: fs.mw_mask = (fs.mw_mask & 0xFF00) | v; fs.mw_time = st_access_now(); break;
    case 0xFF8930: fs.src = (fs.src & 0x00FF) | (uint16_t)(v << 8); clocks_update(); break;
    case 0xFF8931: fs.src = (fs.src & 0xFF00) | v; clocks_update(); break;
    case 0xFF8932: fs.dst = (fs.dst & 0x00FF) | (uint16_t)(v << 8); clocks_update(); break;
    case 0xFF8933: fs.dst = (fs.dst & 0xFF00) | v; clocks_update(); break;
    case 0xFF8934: fs.ext_div = v & 15; break;
    case 0xFF8935: fs.int_div = v & 15; clocks_update(); break;
    case 0xFF8936: fs.rec_tracks = v & 3; break;
    case 0xFF8937: fs.codec_in = v & 3; audio_falcon_codec(fs.codec_in, fs.adc_in, fs.gain); break;
    case 0xFF8938: fs.adc_in = v & 3; audio_falcon_codec(fs.codec_in, fs.adc_in, fs.gain); break;
    case 0xFF8939: fs.gain = v; audio_falcon_codec(fs.codec_in, fs.adc_in, fs.gain); break;
    case 0xFF893A: fs.atten = (fs.atten & 0x00FF) | (uint16_t)(v << 8); break;
    case 0xFF893B: fs.atten = (fs.atten & 0xFF00) | v; break;
    case 0xFF893C: fs.status = (fs.status & 0x00FF) | (uint16_t)(v << 8); break;
    case 0xFF893D: fs.status = (fs.status & 0xFF00) | v; break;
    case 0xFF8940: fs.gpio_dir = (fs.gpio_dir & 0x00FF) | (uint16_t)(v << 8); break;
    case 0xFF8941: fs.gpio_dir = (fs.gpio_dir & 0xFF00) | v; break;
    case 0xFF8942: fs.gpio = (fs.gpio & 0x00FF) | (uint16_t)(v << 8); break;
    case 0xFF8943: fs.gpio = (fs.gpio & 0xFF00) | v; break;
    }
}

/* For the front end's status: the rates and what plays */
void st_falcon_sound_status(st_falcon_sound_t *s)
{
    s->play = fs.play.running;
    s->record = fs.rec.running;
    s->play_loop = fs.play.loop;
    s->bits16 = (fs.mode & 0x40) != 0;
    s->mono = (fs.mode & 0xC0) == 0x80;
    s->tracks = tracks();
    s->rate = rate(play_clock() > 0 ? 1 : 0);
    s->dsp_rate = rate(dsp_clock() > 0 ? 1 : 0);
    s->dac_source = (fs.dst >> 13) & 3;
    s->dsp_connected = dsp_out() || dsp_in();
    s->codec_in = fs.codec_in;
    s->adc_in = fs.adc_in;
}

#else
typedef int falcon_snd_unused;              /* (not a TT build: nothing here) */
#endif
