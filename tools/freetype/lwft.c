/* The few FreeType calls the scene player makes, as Wallpaper Engine makes them (FINDINGS.md "Why WE's
   small text looks thinner"): the font at point size x 64 at 300 dpi, the Unicode map, and each glyph
   loaded with FT_LOAD_RENDER | FT_LOAD_COLOR (hinted, anti-aliased). */
#include <ft2build.h>
#include FT_FREETYPE_H
#define EXPORT(n) __attribute__((export_name(n)))
static FT_Library lib;
static int out[9];
EXPORT("lw_init") int lw_init(void) { return FT_Init_FreeType(&lib); }
EXPORT("lw_alloc") void *lw_alloc(int n) { return malloc((size_t)n); }
EXPORT("lw_free") void lw_free(void *p) { free(p); }
/* data must stay allocated while the face lives. */
EXPORT("lw_face") FT_Face lw_face(const unsigned char *data, int len) {
  FT_Face f;
  if (FT_New_Memory_Face(lib, data, len, 0, &f)) return 0;
  FT_Select_Charmap(f, FT_ENCODING_UNICODE);
  return f;
}
EXPORT("lw_done") void lw_done(FT_Face f) { FT_Done_Face(f); }
EXPORT("lw_size") int lw_size(FT_Face f, int height26) { return FT_Set_Char_Size(f, 0, height26, 300, 300); }
/* The glyph for a code point: unhinted advance (16.16), hinted advance (26.6), bitmap left and top,
   width, rows, pitch, buffer and pixel mode. Null if it fails. */
EXPORT("lw_glyph") int *lw_glyph(FT_Face f, unsigned cp) {
  FT_GlyphSlot g;
  if (FT_Load_Glyph(f, FT_Get_Char_Index(f, cp), FT_LOAD_RENDER | FT_LOAD_COLOR)) return 0;
  g = f->glyph;
  out[0] = (int)g->linearHoriAdvance; out[1] = (int)g->advance.x;
  out[2] = g->bitmap_left; out[3] = g->bitmap_top;
  out[4] = (int)g->bitmap.width; out[5] = (int)g->bitmap.rows; out[6] = g->bitmap.pitch;
  out[7] = (int)(size_t)g->bitmap.buffer; out[8] = g->bitmap.pixel_mode;
  return out;
}
