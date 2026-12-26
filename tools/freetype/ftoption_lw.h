/* livewall's FreeType options: FreeType's defaults, less what a font read from memory in a web page
   never needs (files, compressed fonts, PNG colour glyphs, the environment). */
#include <freetype/config/ftoption.h>
#undef FT_CONFIG_OPTION_USE_ZLIB
#undef FT_CONFIG_OPTION_USE_BZIP2
#undef FT_CONFIG_OPTION_USE_PNG
#undef FT_CONFIG_OPTION_USE_HARFBUZZ
#undef FT_CONFIG_OPTION_USE_BROTLI
#undef FT_CONFIG_OPTION_ENVIRONMENT_PROPERTIES
#undef FT_CONFIG_OPTION_USE_LZW
#undef FT_CONFIG_OPTION_MAC_FONTS
#undef FT_CONFIG_OPTION_INCREMENTAL
#undef TT_CONFIG_OPTION_BDF
#undef TT_CONFIG_OPTION_GX_VAR_SUPPORT /* fonts that change their shape by a number: always drawn as they come */
#undef TT_CONFIG_OPTION_VARC
#undef TT_CONFIG_OPTION_GPOS_KERNING
#define FT_CONFIG_OPTION_DISABLE_STREAM_SUPPORT
