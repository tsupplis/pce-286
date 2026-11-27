/* Exercise EGA memory through its normal register and memory callbacks. */
#include <devices/video/ega.h>
#include <stdio.h>

static unsigned checks, failures;

#define CHECK(expr) do { \
    checks++; \
    if (!(expr)) { \
        printf("FAIL line %u: %s\n", __LINE__, #expr); \
        failures++; \
    } \
} while (0)

static void reg_write(mem_blk_t *regs, unsigned port, unsigned index, unsigned value)
{
    regs->set_uint8(regs->ext, port - 0x3b0, index);
    regs->set_uint8(regs->ext, port + 1 - 0x3b0, value);
}

static void check_memory(unsigned long size, int explicit_size)
{
    ini_sct_t *cfg = ini_sct_new(NULL);
    video_t *video;
    mem_blk_t *mem, *regs;
    unsigned plane, bank;
    unsigned long stride = size / 4;

    if (explicit_size) ini_set_uint32(cfg, "memory", size);
    video = ega_new_ini(cfg);
    ini_sct_del(cfg);
    CHECK(video != NULL);
    if (video == NULL) return;
    mem = pce_video_get_mem(video);
    regs = pce_video_get_reg(video);
    regs->set_uint8(regs->ext, 0x12, 0x03); /* enable RAM, color I/O */
    reg_write(regs, 0x3c4, 4, 0x06); /* sequential addressing */
    reg_write(regs, 0x3ce, 6, 0x05); /* 64K window at A0000 */
    reg_write(regs, 0x3ce, 8, 0xff);

    for (plane = 0; plane < 4; plane++) {
        reg_write(regs, 0x3c4, 2, 1U << plane);
        reg_write(regs, 0x3ce, 4, plane);
        for (bank = 0; bank < 65536UL / stride; bank++) {
            mem->set_uint8(mem->ext, bank * stride + 7, 0x30 + plane + bank);
            CHECK(mem->get_uint8(mem->ext, 7) == 0x30 + plane);
            if (bank != 0) CHECK(mem->get_uint8(mem->ext, bank * stride + 7) == 0xff);
        }
        mem->set_uint8(mem->ext, 8, 0xa0 + plane);
        CHECK(mem->get_uint8(mem->ext, 8) == 0xa0 + plane);
    }
    /* Selecting another plane must not alias the previously selected plane. */
    for (plane = 0; plane < 4; plane++) {
        reg_write(regs, 0x3ce, 4, plane);
        CHECK(mem->get_uint8(mem->ext, 8) == 0xa0 + plane);
    }
    /* Within the installed capacity, addresses remain distinct. */
    reg_write(regs, 0x3c4, 2, 1);
    reg_write(regs, 0x3ce, 4, 0);
    mem->set_uint8(mem->ext, 0, 0x11);
    mem->set_uint8(mem->ext, stride - 1, 0x22);
    CHECK(mem->get_uint8(mem->ext, 0) == 0x11);
    CHECK(mem->get_uint8(mem->ext, stride - 1) == 0x22);
    /* Addresses outside the selected host aperture stay unmapped. */
    CHECK(mem->get_uint8(mem->ext, 0x10000) == 0xff);
    pce_video_del(video);
}

static void check_64k_graphics(void)
{
    /* IBM EGA BIOS mode 10h registers for a 64K adapter. */
    static const unsigned char crtc[] = {
        0x5b,0x4f,0x53,0x17,0x50,0xba,0x6c,0x1f,
        0,0,0,1,0,0,0,0,0x5e,0x2b,0x5d,0x14,
        0x0f,0x5f,0x0a,0x8b,0xff
    };
    ini_sct_t *cfg = ini_sct_new(NULL);
    terminal_t terminal = {0};
    video_t *video;
    ega_t *ega;
    mem_blk_t *mem, *regs;
    unsigned i;

    ini_set_uint32(cfg, "memory", 65536);
    video = ega_new_ini(cfg);
    ini_sct_del(cfg);
    CHECK(video != NULL);
    if (video == NULL) return;
    ega = video->ext;
    mem = pce_video_get_mem(video);
    regs = pce_video_get_reg(video);
    trm_init(&terminal, NULL);
    pce_video_set_terminal(video, &terminal);
    regs->set_uint8(regs->ext, 0x12, 0xa7);
    reg_write(regs, 0x3c4, 0, 3);
    reg_write(regs, 0x3c4, 1, 5);
    reg_write(regs, 0x3c4, 4, 0);
    reg_write(regs, 0x3ce, 5, 0x10);
    reg_write(regs, 0x3ce, 6, 7);
    reg_write(regs, 0x3ce, 8, 0xff);
    for (i = 0; i < sizeof(crtc); i++) reg_write(regs, 0x3d4, i, crtc[i]);
    /* Black background, bright white foreground, displayed planes 0 and 2. */
    for (i = 0; i < 16; i++) {
        regs->get_uint8(regs->ext, 0x2a);
        regs->set_uint8(regs->ext, 0x10, 0x20 | i);
        regs->set_uint8(regs->ext, 0x10, i == 1 ? 0x3f : 0);
    }
    regs->get_uint8(regs->ext, 0x2a);
    regs->set_uint8(regs->ext, 0x10, 0x30);
    regs->set_uint8(regs->ext, 0x10, 1);
    regs->set_uint8(regs->ext, 0x10, 0x32);
    regs->set_uint8(regs->ext, 0x10, 5);
    reg_write(regs, 0x3c4, 2, 3);
    mem->set_uint8(mem->ext, 0, 0x80);
    mem->set_uint8(mem->ext, 1, 0x40);
    mem->set_uint8(mem->ext, 2, 0x20);
    mem->set_uint8(mem->ext, 349UL * 80, 0x80);
    reg_write(regs, 0x3ce, 4, 0);
    CHECK(mem->get_uint8(mem->ext, 0) == 0x80);
    CHECK(mem->get_uint8(mem->ext, 1) == 0x40);
    CHECK(mem->get_uint8(mem->ext, 349UL * 80) == 0x80);
    pce_video_redraw(video, 1);
    CHECK(ega->buf_w == 640 && ega->buf_h == 350);
    CHECK(ega->buf[3 * 0] == 255);
    CHECK(ega->buf[3 * 1] == 0);
    CHECK(ega->buf[3 * 8] == 0);
    CHECK(ega->buf[3 * 9] == 255);
    CHECK(ega->buf[3 * 18] == 255);
    CHECK(ega->buf[3 * (349UL * 640)] == 255);
    CHECK(ega->buf[3 * (349UL * 640 + 1)] == 0);
    pce_video_set_terminal(video, NULL);
    pce_video_del(video);
    trm_free(&terminal);
}

int main(void)
{
    ini_sct_t *cfg;
    video_t *video;
    unsigned long invalid[] = { 0, 32768, 98304, 524288 };
    unsigned i;

    check_64k_graphics();
    check_memory(65536, 1);
    check_memory(131072, 1);
    check_memory(262144, 1);
    check_memory(262144, 0);
    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        cfg = ini_sct_new(NULL);
        ini_set_uint32(cfg, "memory", invalid[i]);
        video = ega_new_ini(cfg);
        CHECK(video == NULL);
        if (video != NULL) pce_video_del(video);
        ini_sct_del(cfg);
    }
    printf("EGA memory: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
