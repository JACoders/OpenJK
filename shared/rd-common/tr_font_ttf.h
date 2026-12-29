#pragma once

// TTF/OTF fonts for the renderers' tr_font.cpp, see tr_font_ttf.cpp.

#ifdef USE_FREETYPE
#include <ft2build.h>
#include FT_FREETYPE_H

#include <map>
#include <unordered_map>
#include <vector>

// the cvars are in tr_font.cpp
extern cvar_t *r_useFreeType;
extern cvar_t *r_fontFallbacks;
extern cvar_t *r_fontProfile;

#define TTF_ATLAS_SIZE			512		// smallest atlas page, see CFontInfo::TTF_Init
#define TTF_ATLAS_MAX_SIZE		2048
#define TTF_ATLAS_MAX_PAGES		16
#define TTF_DIRECT_GLYPHS		256		// codepoints below this are looked up through a flat table
#define TTF_PRECACHE_LIMIT		0x2000	// alphabetic scripts live below this: rasterized a 128 codepoint block at a time
#define TTF_GLYPH_PADDING		2

struct TTFGlyph_t
{
	glyphInfo_t	glyph;
	qhandle_t	hShader;		// atlas page this glyph lives on
	qhandle_t	hShadowShader;	// vertex-tinted twin, used by the dropshadow pass
	bool		bMissing;		// rasterization failed: remembered so it isn't retried on every draw
};

typedef std::unordered_map<unsigned int, TTFGlyph_t> TTFGlyphMap_t;

struct TTFAtlasPage_t
{
	qhandle_t	hShader;
	qhandle_t	hShadowShader;	// vertex-tinted twin of hShader (== hShader for text pages)
	void* pImage;		// opaque renderer image, see R_Font_CreateAtlasImage
	int			iCursorX;
	int			iCursorY;
	int			iRowHeight;
};

// r_fontProfile: counters and timings, printed (and reset) by "fontlist"
struct fontStats_t
{
	unsigned int	draws, quads, pageSwitches;
	unsigned int	rasterized, colorLayers, uploads;
	unsigned int	uploadKB;
	double			drawMs, rasterMs, uploadMs;
};
extern fontStats_t g_fontStats;

double Font_ProfileClock(void);	// in milliseconds, 0 when r_fontProfile is off

extern bool g_bTTFRegisteringVariant;	// see CFontInfo::TTF_Init
extern bool g_bFontShadowPass;	// drawing a drop shadow, see tr_font_ttf.cpp

void Font_InitFreeType(void);
void Font_ShutdownFreeType(void);
void TTF_FlushUploads(void);	// sends new glyphs to the GPU
bool Font_FindSystemFont(const char* psName, char* psPath, int iPathSize);
#endif // USE_FREETYPE

void Font_SplitSizedName(const char* psName, char* psBaseName, int iBaseNameSize, int* piPointSize);
bool Font_AnyHasCharacter( unsigned int uiLetter );
