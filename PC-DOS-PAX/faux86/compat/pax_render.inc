// pax_render.inc — rychly renderer VGA primo do 320x240 RGB565 pro PAX.
// Vklada se na konec Faux86 Video.cpp (#ifdef PAX), aby videl staticke vga_RAM / vgaColor.
//
// Puvodni cesta: vga_update() do 640x400 (23 ms na PAXu) + zmenseni na 320x240 (10 ms).
// Tady: text 80x25 -> bunky 4x9 px (font zuzeny OR dvojic bitu), grafika 320x200 1:1
// na stred, vetsi rozliseni podvzorkovane. Vraci false = rezim neumime -> puvodni cesta.

extern int g_pax_fast;             // pc.cpp: 1 = pouzit tento renderer
extern uint16_t *g_pax_dst;        // pc.cpp: cil 320x240
extern void pax_frame_done(void);  // pc.cpp: snimek hotov

#define PAX_W 320
#define PAX_H 240

static void pax_fill(uint16_t *dst, uint16_t c){ for (int i = 0; i < PAX_W * PAX_H; i++) dst[i] = c; }

bool Video::pax_render(uint16_t *dst)
{
	uint32_t startaddr = ((uint32_t)vga_crtcd[0xC] << 8) | (uint32_t)vga_crtcd[0xD];
	uint16_t cs4 = (vga_attrd[0x14] & 0xC) << 4;
	uint16_t c3s4 = (vga_attrd[0x14] & 3) << 4;
	int p54 = vga_attrd[0x10] & 0x80;
	// barva atributoveho indexu 0..15 -> RGB565 (stejne jako vga_update)
	uint16_t pal16[16];
	for (int i = 0; i < 16; i++){
		uint16_t c = vga_attrd[i] | cs4;
		if (p54) c = (c & 0xCF) | c3s4;
		pal16[i] = vgaColor[c & 0xFF];
	}

	if (!(vga_gfxd[0x06] & 1)){
		// ---------------- textovy rezim ----------------
		uint32_t hchars = vga_dbl ? 40 : 80;
		uint32_t maxscan = (vga_crtcd[0x09] & 0x1F) + 1;
		uint32_t rows = vga_h / maxscan;
		if (rows == 0) return false;
		if (rows > 60) rows = 60;
		uint32_t cw = PAX_W / hchars;            // 4 nebo 8 px
		uint32_t ch = PAX_H / rows;              // 9 px pro 25 radku
		if (ch > maxscan) ch = maxscan;
		if (ch == 0) ch = 1;
		uint32_t oy = (PAX_H - rows * ch) / 2;
		uint32_t fontbase = vga_fontbases[vga_seqd[0x03] & 7];
		uint8_t rowmap[32];
		for (uint32_t r = 0; r < ch; r++) rowmap[r] = (uint8_t)(r * maxscan / ch);
		// 8 bitu fontu -> 4 pixely (OR sousednich bitu = tucnejsi, citelnejsi)
		static uint8_t squeeze[256]; static int sq_ok = 0;
		if (!sq_ok){
			for (int b = 0; b < 256; b++){
				uint8_t o = 0;
				for (int i = 0; i < 4; i++) if (b & (0xC0 >> (2 * i))) o |= 0x8 >> i;
				squeeze[b] = o;
			}
			sq_ok = 1;
		}
		uint32_t cursorloc = ((uint32_t)vga_crtcd[0xE] << 8) | (uint32_t)vga_crtcd[0xF];
		uint32_t cur_x = cursorloc % hchars, cur_y = cursorloc / hchars;
		int cursor_on = !(vga_crtcd[0x0A] & 0x20) && vga_cursor_blink_state;
		uint32_t cur_b = vga_crtcd[0x0A] & 31, cur_e = vga_crtcd[0x0B] & 31;
		int blinkattr = vga_attrd[0x10] & 0x08;

		if (oy) pax_fill(dst, pal16[0] & 0);   // okraje cerne
		for (uint32_t ty = 0; ty < rows; ty++){
			for (uint32_t tx = 0; tx < hchars; tx++){
				uint32_t addr = (startaddr + ty * hchars + tx) & 0xFFFF;
				uint8_t cc = vga_RAM[0][addr];
				uint8_t attr = vga_RAM[1][addr];
				uint16_t fg = pal16[attr & 0x0F];
				uint16_t bg = pal16[blinkattr ? ((attr >> 4) & 7) : (attr >> 4)];
				int hide = blinkattr && (attr & 0x80) && !vga_cursor_blink_state;
				int curs = cursor_on && tx == cur_x && ty == cur_y;
				const uint8_t *font = &vga_RAM[2][(fontbase + ((uint32_t)cc << 5)) & 0xFFFF];
				uint16_t *d = dst + (oy + ty * ch) * PAX_W + tx * cw;
				for (uint32_t r = 0; r < ch; r++, d += PAX_W){
					uint8_t fr = rowmap[r];
					uint8_t bits = hide ? 0 : font[fr];
					if (curs && fr >= cur_b && fr <= cur_e) bits = 0xFF;
					if (cw == 4){
						uint8_t q = squeeze[bits];
						d[0] = (q & 8) ? fg : bg; d[1] = (q & 4) ? fg : bg;
						d[2] = (q & 2) ? fg : bg; d[3] = (q & 1) ? fg : bg;
					} else {
						for (uint32_t i = 0; i < cw && i < 8; i++) d[i] = (bits & (0x80 >> i)) ? fg : bg;
					}
				}
			}
		}
		return true;
	}

	// ---------------- graficke rezimy ----------------
	uint32_t xs, ys;
	if (vga_shiftmode & 0x02){ xs = 2; ys = (vga_crtcd[0x09] & 0x1F) + 1; }
	else { xs = (vga_seqd[0x01] & 0x08) ? 2 : 1; ys = (vga_crtcd[0x09] & 0x80) ? 2 : 1; }
	int mode; uint32_t ppb;
	switch (vga_shiftmode){
	case 0x00:
		if ((vga_attrd[0x12] & 0x0F) == 0x01){ mode = 1; ppb = 8; }
		else { mode = 4; ppb = 8; }
		break;
	case 0x01: mode = 2; ppb = 4; break;
	default:   mode = 8; ppb = 1; break;
	}
	uint32_t W = vga_w / xs, H = vga_h / ys;
	if (W == 0 || H == 0 || W > 1024 || H > 1024) return false;
	uint32_t xstride = W / ppb;
	uint8_t pmask = vga_attrd[0x12] & 0x0F;

	// mapovani cil -> zdroj: <=320x240 1:1 na stred, jinak roztazeni na cely displej
	uint32_t ox = 0, oy = 0, dw = PAX_W, dh = PAX_H;
	if (W <= PAX_W && H <= PAX_H){ ox = (PAX_W - W) / 2; oy = (PAX_H - H) / 2; dw = W; dh = H; pax_fill(dst, 0); }
	static uint16_t xmap[PAX_W]; static uint32_t xm_w = 0, xm_dw = 0;
	if (xm_w != W || xm_dw != dw){ for (uint32_t x = 0; x < dw; x++) xmap[x] = (uint16_t)(x * W / dw); xm_w = W; xm_dw = dw; }

	for (uint32_t y = 0; y < dh; y++){
		uint32_t sy = y * H / dh;
		uint16_t *d = dst + (oy + y) * PAX_W + ox;
		switch (mode){
		case 8: {
			uint32_t rowa = sy * xstride;
			for (uint32_t x = 0; x < dw; x++){
				uint32_t a = (rowa + xmap[x]) & 0xFFFF;
				d[x] = vgaColor[vga_RAM[a & 3][((a >> 2) + startaddr) & 0xFFFF]];
			}
		} break;
		case 4: {
			uint32_t rowa = startaddr + sy * xstride;
			for (uint32_t x = 0; x < dw; x++){
				uint32_t sx = xmap[x];
				uint32_t a = (rowa + (sx >> 3)) & 0xFFFF;
				uint32_t b = 7 - (sx & 7);
				uint32_t cc = ((vga_RAM[0][a] >> b) & 1) | (((vga_RAM[1][a] >> b) & 1) << 1)
				            | (((vga_RAM[2][a] >> b) & 1) << 2) | (((vga_RAM[3][a] >> b) & 1) << 3);
				d[x] = pal16[cc & pmask];
			}
		} break;
		case 2: {
			uint32_t rowa = 8192 * (sy & 1) + (sy >> 1) * xstride;
			for (uint32_t x = 0; x < dw; x++){
				uint32_t sx = xmap[x];
				uint32_t a = ((rowa + (sx >> 2)) & 0xFFFF) + startaddr;
				uint32_t sh = (3 - (sx & 3)) << 1;
				uint32_t cc = (vga_RAM[a & 1][(a >> 1) & 0xFFFF] >> sh) & 3;
				cc |= ((vga_RAM[(2 + a) & 1][(a >> 1) & 0xFFFF] >> sh) & 3) << 2;
				d[x] = pal16[cc & pmask];
			}
		} break;
		case 1: {
			uint32_t rowa = 8192 * (sy & 1) + (sy >> 1) * xstride;
			for (uint32_t x = 0; x < dw; x++){
				uint32_t sx = xmap[x];
				uint32_t a = (((rowa + (sx >> 3)) & 0xFFFF) + startaddr) & 0xFFFF;
				d[x] = ((vga_RAM[0][a] >> (7 - (sx & 7))) & 1) ? 0xFFFF : 0x0000;
			}
		} break;
		}
	}
	return true;
}
