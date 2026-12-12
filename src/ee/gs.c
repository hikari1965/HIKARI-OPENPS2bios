// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - Graphics Synthesizer setup and simple 2D drawing.
//
// Register layouts come from ps2tek's GS pages and the Linux PS2 GS driver
// documentation. Drawing goes through GIF PATH3 using DMA channel 2 with
// PACKED A+D packets.

#include <hikari/ee_hw.h>
#include <hikari/font.h>
#include <hikari/gs.h>

// --- Display setup ----------------------------------------------------

// SMODE1 for NTSC: RC=4, LC=32, T1248=1, CMOD=2 (NTSC), SPML=4, CLKSEL=1,
// NVCK=1, SLCK2=1, VCKSEL=1.
// SINT (bit 17) is left at 0: in PCSX2 2.8.2, writing SMODE1 with SINT=1
// stops VBlank timing entirely (found by bisecting SMODE1, 2026-12-11).
// TODO(real hardware): check what SINT does on a console.
#define SMODE1_NTSC 0x0000000740804504ull
// PAL: same fields with CMOD=3.
// TODO: check the PAL PLL fields (LC/RC/SPML) against hardware docs.
#define SMODE1_PAL (SMODE1_NTSC | (3ull << 13))
#define GS_IMR 0xB2001010u

// PMODE: EN1=1, CRTMD=1, MMOD=1 (use ALP), ALP=0xFF.
#define PMODE_CIRCUIT1 0xFF25ull

#define FB_WIDTH_PAGES (GS_WIDTH / 64)
#define ZBUF_BASE_PAGE ((GS_WIDTH * GS_HEIGHT * 4) / 8192)

static u64 dispfb(u32 fbp, u32 fbw, u32 psm)
{
	return (u64)fbp | ((u64)fbw << 9) | ((u64)psm << 15);
}

static u64 display(u32 dx, u32 dy, u32 magh, u32 magv, u32 dw, u32 dh)
{
	return (u64)dx | ((u64)dy << 12) | ((u64)magh << 23) | ((u64)magv << 27) |
	       ((u64)dw << 32) | ((u64)dh << 44);
}

// --- GIF packet queue ---------------------------------------------------

enum {
	GS_REG_PRIM = 0x00,
	GS_REG_RGBAQ = 0x01,
	GS_REG_XYZ2 = 0x05,
	GS_REG_XYOFFSET_1 = 0x18,
	GS_REG_PRMODECONT = 0x1A,
	GS_REG_SCISSOR_1 = 0x40,
	GS_REG_TEST_1 = 0x47,
	GS_REG_FRAME_1 = 0x4C,
	GS_REG_ZBUF_1 = 0x4E,
	GIF_REG_AD = 0x0E,
};

enum {
	PRIM_TRIANGLE_STRIP = 4,
	PRIM_SPRITE = 6,
	PRIM_IIP = 1 << 3, // Gouraud shading
};

#define PKT_QWORDS 4096
static u64 packet[PKT_QWORDS * 2] ALIGNED(64);
static u32 packet_qw = 1; // quadword 0 is the GIFtag

static volatile u64 *packet_uncached(void)
{
	return (volatile u64 *)KSEG1(packet);
}

static void dma_gif_send(u32 phys, u32 qwc)
{
	while (REG32(D2_CHCR) & CHCR_STR) {
	}
	REG32(D2_MADR) = phys;
	REG32(D2_QWC) = qwc;
	REG32(D2_CHCR) = CHCR_DIR_FROM_MEM | CHCR_STR;
	while (REG32(D2_CHCR) & CHCR_STR) {
	}
}

void gs_flush(void)
{
	volatile u64 *p = packet_uncached();
	u32 nloop = packet_qw - 1;

	if (nloop == 0)
		return;
	// GIFtag: NLOOP, EOP=1, FLG=PACKED, NREG=1; REGS[0]=A+D.
	p[0] = (u64)nloop | (1ull << 15) | (1ull << 60);
	p[1] = GIF_REG_AD;
	dma_gif_send(PHYS(packet), packet_qw);
	packet_qw = 1;
}

// Make room for 'n' quadwords so a primitive never splits across packets.
static void reserve(u32 n)
{
	if (packet_qw + n > PKT_QWORDS)
		gs_flush();
}

static void ad(u32 reg, u64 value)
{
	volatile u64 *p = packet_uncached() + packet_qw * 2;
	p[0] = value;
	p[1] = reg;
	packet_qw++;
}

static u64 rgbaq(rgb_t c)
{
	// A=0x80 (opaque), Q=1.0f
	return (u64)c.r | ((u64)c.g << 8) | ((u64)c.b << 16) | (0x80ull << 24) |
	       (0x3F800000ull << 32);
}

static u64 xyz(int x, int y)
{
	return (u64)((u32)x << 4) | ((u64)((u32)y << 4) << 16);
}

void gs_set_crt(u32 interlace, u32 mode, u32 field)
{
	u32 ffmd = field ? 0 : 1; // SMODE2.FFMD: 1 = read every other line
	// No GS reset here: PCSX2 reads the video mode from the SetGsCrt
	// syscall itself, and a CSR reset afterwards clears that mode and stops
	// VBlank timing (found 2026-12-11). The reset happens once at boot.
	write64(GS_SMODE1, mode == 3 ? SMODE1_PAL : SMODE1_NTSC);
	write64(GS_SMODE2, (u64)(interlace & 1) | ((u64)ffmd << 1));
}

void gs_reset(void)
{
	REG32(GS_CSR) = 0x200;
}

void gs_put_imr(u64 imr)
{
	write64(GS_IMR, imr);
}

void gs_init_draw(void)
{
	REG32(GIF_CTRL) = 1; // GIF reset
	REG32(D_CTRL) |= 1;  // DMAE: enable the DMAC

	write64(GS_PMODE, PMODE_CIRCUIT1);
	write64(GS_DISPFB1, dispfb(0, FB_WIDTH_PAGES, 0 /* PSMCT32 */));
	// 640 wide at MAGH=3 means 2560 VCK; 448 lines in frame mode.
	write64(GS_DISPLAY1, display(636, 50, 3, 0, GS_WIDTH * 4 - 1, GS_HEIGHT - 1));
	write64(GS_BGCOLOR, 0);

	// Drawing environment for context 1.
	reserve(6);
	ad(GS_REG_FRAME_1, (u64)0 | ((u64)FB_WIDTH_PAGES << 16)); // FBP=0, PSMCT32
	ad(GS_REG_ZBUF_1, (u64)ZBUF_BASE_PAGE | (1ull << 32));     // ZMSK: no Z writes
	ad(GS_REG_XYOFFSET_1, 0);
	ad(GS_REG_SCISSOR_1, ((u64)(GS_WIDTH - 1) << 16) | ((u64)(GS_HEIGHT - 1) << 48));
	ad(GS_REG_TEST_1, (1ull << 16) | (1ull << 17)); // ZTE=1, ZTST=ALWAYS
	ad(GS_REG_PRMODECONT, 1);
	gs_flush();
}

void gs_gradient(int x0, int y0, int x1, int y1, rgb_t top, rgb_t bottom)
{
	reserve(9);
	ad(GS_REG_PRIM, PRIM_TRIANGLE_STRIP | PRIM_IIP);
	ad(GS_REG_RGBAQ, rgbaq(top));
	ad(GS_REG_XYZ2, xyz(x0, y0));
	ad(GS_REG_RGBAQ, rgbaq(top));
	ad(GS_REG_XYZ2, xyz(x1, y0));
	ad(GS_REG_RGBAQ, rgbaq(bottom));
	ad(GS_REG_XYZ2, xyz(x0, y1));
	ad(GS_REG_RGBAQ, rgbaq(bottom));
	ad(GS_REG_XYZ2, xyz(x1, y1));
}

void gs_rect(int x0, int y0, int x1, int y1, rgb_t color)
{
	reserve(4);
	ad(GS_REG_PRIM, PRIM_SPRITE);
	ad(GS_REG_RGBAQ, rgbaq(color));
	ad(GS_REG_XYZ2, xyz(x0, y0));
	ad(GS_REG_XYZ2, xyz(x1, y1));
}

// --- Text ---------------------------------------------------------------

int gs_text_width(const char *s, int scale)
{
	int n = 0;
	while (s[n])
		n++;
	return n == 0 ? 0 : (n * (FONT_W + 1) - 1) * scale;
}

void gs_text(int x, int y, int scale, rgb_t color, const char *s)
{
	reserve(2);
	ad(GS_REG_PRIM, PRIM_SPRITE);
	ad(GS_REG_RGBAQ, rgbaq(color));

	for (; *s; s++, x += (FONT_W + 1) * scale) {
		const u8 *rows = font_glyph(*s);
		for (int row = 0; row < FONT_H; row++) {
			for (int col = 0; col < FONT_W; col++) {
				if (!(rows[row] & (0x10 >> col)))
					continue;
				if (packet_qw + 2 > PKT_QWORDS) {
					gs_flush();
					reserve(2);
					ad(GS_REG_PRIM, PRIM_SPRITE);
					ad(GS_REG_RGBAQ, rgbaq(color));
				}
				int px = x + col * scale, py = y + row * scale;
				if (px < 0 || py < 0 || px >= GS_WIDTH || py >= GS_HEIGHT)
					continue; // GS coordinates are unsigned: never wrap
				ad(GS_REG_XYZ2, xyz(px, py));
				ad(GS_REG_XYZ2, xyz(px + scale, py + scale));
			}
		}
	}
}

void gs_text_centered(int y, int scale, rgb_t color, const char *s)
{
	int x = (GS_WIDTH - gs_text_width(s, scale)) / 2;
	gs_text(x < 0 ? 0 : x, y, scale, color, s); // too wide: left-align, not wrap
}
