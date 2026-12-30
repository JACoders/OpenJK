#pragma once

// The font class of the renderers' tr_font.cpp, and the languages it knows.

#include <vector>

#include "rd-common/tr_font_ttf.h"

typedef enum
{
	eWestern,	// ( I only care about asian languages in here at the moment )
	eRussian,	//  .. but now I need to care about this, since it uses a different TP
	ePolish,	// ditto
	eKorean,
	eTaiwanese,	// 15x15 glyphs tucked against BR of 16x16 space
	eJapanese,	// 15x15 glyphs tucked against TL of 16x16 space
	eChinese,	// 15x15 glyphs tucked against TL of 16x16 space
	eThai,		// 16x16 cells with glyphs against left edge, special file (tha_widths.dat) for variable widths
} Language_e;

Language_e GetLanguageEnum();

struct ThaiCodes_t;

#define GLYPH_MAX_KOREAN_SHADERS	3
#define GLYPH_MAX_TAIWANESE_SHADERS 4
#define GLYPH_MAX_JAPANESE_SHADERS	3
#define GLYPH_MAX_CHINESE_SHADERS	3
#define GLYPH_MAX_THAI_SHADERS		3
#define GLYPH_MAX_ASIAN_SHADERS		4	// this MUST equal the larger of the above defines

#define MAX_FONT_VARIANTS 8

class CFontInfo
{
private:
	// From the fontdat file
	glyphInfo_t		mGlyphs[GLYPH_COUNT];

//	int				mAsianHack;				// unused junk from John's fontdat file format.
	// end of fontdat data

	int				mShader;   				// handle to the shader with the glyph

	int				m_hAsianShaders[GLYPH_MAX_ASIAN_SHADERS];	// shaders for Korean glyphs where applicable
	glyphInfo_t		m_AsianGlyph;			// special glyph containing asian->western scaling info for all glyphs
	int				m_iAsianGlyphsAcross;	// needed to dynamically calculate S,T coords
	int				m_iAsianPagesLoaded;
	bool			m_bAsianLastPageHalfHeight;
	int				m_iLanguageModificationCount;	// doesn't matter what this is, so long as it's comparable as being changed

	ThaiCodes_t		*m_pThaiData;

#ifdef USE_FREETYPE
	FT_Face			m_ftFace;
	byte* m_pFaceData;		// FreeType requires the font file data to stay alive
	TTFAtlasPage_t	m_TTFPages[TTF_ATLAS_MAX_PAGES];
	int				m_iTTFNumPages;
	TTFAtlasPage_t	m_TTFColorPages[TTF_ATLAS_MAX_PAGES];	// identity-colour pages for emoji/colour glyphs
	int				m_iTTFNumColorPages;
	int				m_iTTFAtlasSize;		// width and height of this font's atlas pages
	int				m_iTTFOversample;		// fallback glyphs of a bitmap font: rasterized this many times larger than its glyphs
	bool			m_bTTFAtlasFull;
	TTFGlyphMap_t	m_TTFGlyphs;
	TTFGlyph_t*		m_TTFDirect[TTF_DIRECT_GLYPHS];	// m_TTFGlyphs entries of the low codepoints, NULL until cached
	uint64_t		m_uiTTFPrecachedBlocks;	// one bit per 128 codepoint block below TTF_PRECACHE_LIMIT
	std::map<std::vector<unsigned int>, unsigned int> m_TTFSeqCache;	// emoji sequence -> synthetic m_TTFGlyphs key (0 = known failure)

	TTFGlyph_t* TTF_CacheGlyph(unsigned int uiLetter);
	bool TTF_LoadBitmap(FT_Face pFace, FT_UInt uiGlyphIndex);
	bool TTF_RenderColorGlyph(FT_Face pFace, FT_UInt uiGlyphIndex, TTFGlyph_t& entry);
	TTFGlyph_t* TTF_RenderGlyphIndex(FT_Face pFace, FT_UInt uiGlyphIndex, unsigned int uiCacheKey);
	unsigned int TTF_CacheSequence(const std::vector<unsigned int>& seq);
	TTFAtlasPage_t* TTF_AllocAtlasSpace(int iWidth, int iHeight, int* piX, int* piY, bool bColor);
	void TTF_SetAtlasSize(int iPixelSize);
	bool TTF_PlaceGlyph(TTFGlyph_t& entry, std::vector<byte>& rgba, int iW, int iH, int iLeft, int iTop, int iAdvance, bool bColor);
	const glyphInfo_t* GetFallbackLetter(unsigned int uiLetter, int* piShader);
#endif

public:
	char			m_sFontName[MAX_QPATH];	// eg "fonts/lcd"	// needed for korean font-hint if we need >1 hangul set
	int				mPointSize;
	int				mHeight;
	int				mAscender;
	int				mDescender;

	bool			mbRoundCalcs;	// trying to make this !@#$%^ thing work with scaling
	int				m_iThisFont;	// handle to itself
	int				m_iAltSBCSFont;	// -1 == NULL // alternative single-byte font for languages like russian/polish etc that need to override high characters ?
	int				m_iOriginalFontWhenSBCSOverriden;
	float			m_fAltSBCSFontScaleFactor;	// -1, else amount to adjust returned values by to make them fit the master western font they're substituting for
	bool			m_bIsFakeAlienLanguage;	// ... if true, don't process as MBCS or override as SBCS etc

	CFontInfo		*m_variants[MAX_FONT_VARIANTS];
	int				m_numVariants;
	int				m_handle;
	qboolean		m_isVariant;

#ifdef USE_FREETYPE
	bool			m_bTTF;

	bool TTF_Init(const char* psName);
	const glyphInfo_t* TTF_GetLetter(const unsigned int uiLetter, int* piShader);
	const glyphInfo_t* GetSequenceGlyph(unsigned int uiFirst, const char** ppsText, int* piShader = NULL);
	bool IsTTF(void) const { return m_bTTF; }
	bool HasOutline(unsigned int uiLetter) const { return m_ftFace && FT_Get_Char_Index(m_ftFace, uiLetter); }
	void TTF_Warm(void) { TTF_CacheGlyph('a'); }	// rasterizes the whole ASCII block
#else
	const glyphInfo_t* GetSequenceGlyph(unsigned int, const char**, int* = NULL) { return NULL; }
	bool IsTTF(void) const { return false; }
#endif

	CFontInfo(const char *fontName);
//	CFontInfo(int fill) { memset(this, fill, sizeof(*this)); }	// wtf?
	~CFontInfo(void)
	{
#ifdef USE_FREETYPE
		if (m_ftFace)
		{
			FT_Done_Face(m_ftFace);
			m_ftFace = NULL;
		}
		if (m_pFaceData)
		{
			ri.FS_FreeFile(m_pFaceData);
			m_pFaceData = NULL;
		}
#endif
	}

	const int GetPointSize(void) const { return(mPointSize); }
	const int GetHeight(void) const { return(mHeight); }
	const int GetAscender(void) const { return(mAscender); }
	const int GetDescender(void) const { return(mDescender); }

	const glyphInfo_t *GetLetter(const unsigned int uiLetter, int *piShader = NULL);
	const int GetCollapsedAsianCode(ulong uiLetter) const;

	const int GetLetterWidth(const unsigned int uiLetter);
	const int GetLetterHorizAdvance(const unsigned int uiLetter);
	const int GetShader(void) const { return(mShader); }
	bool IsScaledSBCSGlyph(const glyphInfo_t *pGlyph) const { return m_fAltSBCSFontScaleFactor != -1 && pGlyph == &m_AsianGlyph; }

	void FlagNoAsianGlyphs(void) { m_hAsianShaders[0] = 0; m_iLanguageModificationCount = -1; }	// used during constructor
	bool AsianGlyphsAvailable(void) const { return !!(m_hAsianShaders[0]); }

	void UpdateAsianIfNeeded( bool bForceReEval = false);

	int GetHandle();

	void AddVariant(CFontInfo *variant);
	int GetNumVariants();
	CFontInfo *GetVariant(int index);
};

extern int						g_iCurrentFontIndex;	// entry 0 is reserved index for missing/invalid, else ++ with each new font registered
extern std::vector<CFontInfo *>	g_vFontArray;
