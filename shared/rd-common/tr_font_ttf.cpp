/*
===========================================================================
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// TTF/OTF fonts for the renderers' tr_font.cpp: loading them and the fallback fonts,
// rasterizing glyphs into atlas pages, and joining emoji sequences.

#include "tr_local.h"
#include "rd-common/tr_font.h"
#include "rd-common/tr_font_ttf.h"
#include "rd-common/tr_font_info.h"

#ifdef USE_FREETYPE
#include FT_COLOR_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H	// FT_Load_Sfnt_Table (GSUB, for emoji ZWJ ligatures)

#include <algorithm>	// std::stable_sort (GSUB ligature ordering)
#include <chrono>

static FT_Library	g_FTLibrary = NULL;
static int			g_iTTFFonts = 0;

fontStats_t g_fontStats;

double Font_ProfileClock(void)
{
	if (!r_fontProfile || !r_fontProfile->integer)
	{
		return 0.0;
	}
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct FontProfileScope_t
{
	double* pTotal;
	double	start;

	explicit FontProfileScope_t(double* pTotalMs) : pTotal(pTotalMs), start(Font_ProfileClock()) {}
	~FontProfileScope_t() { if (start) { *pTotal += Font_ProfileClock() - start; } }
};

// ---- per-glyph fallback fonts (r_fontFallbacks) ----
//
// When the main font has no glyph for a codepoint, these faces are searched
// in order and the winning glyph is rasterized into the SAME atlas, at the
// host font's size. That goes for the game's bitmap fonts too.
// The list has file names without the extension, from fonts/ or from the fonts
// installed on the system, for example:
//   r_fontFallbacks "notosans-bold,arial unicode,twemoji"
// Semicolons work as separators too, inside quotes.
//
#define FONT_MAX_FALLBACKS	8

static FT_Face	g_FallbackFaces[FONT_MAX_FALLBACKS];
static byte* g_FallbackData[FONT_MAX_FALLBACKS];
static int		g_iNumFallbacks = 0;
static bool		g_bFallbacksLoaded = false;

// Some emoji fonts are pictures of a fixed size, like Apple Color Emoji and the
// usual Noto Color Emoji on Linux. Those can't be drawn here.
static bool Font_IsUsable(const FT_Face pFace, const char* psPath)
{
	bool bPictures = !FT_IS_SCALABLE(pFace);
#ifdef FT_HAS_SBIX	// FreeType 2.12
	bPictures = bPictures || FT_HAS_SBIX(pFace);
#endif
	if (bPictures)
	{
		ri.Printf(PRINT_WARNING, "%s has pictures instead of outlines, which is not supported\n", psPath);
	}
	return !bPictures;
}

// Opens fonts/<name>.ttf or .otf, or with bSystem the font of that name installed
// on the system when the game has none. FreeType reads from *ppData for as long as
// the face is open; it is NULL for a system font, which FreeType reads by itself.
//
static FT_Face Font_OpenFace(const char* psName, bool bSystem, byte** ppData)
{
	const char*	psExtensions[] = { "ttf", "otf" };
	char		sPath[MAX_OSPATH];
	void*		pvBuff;
	FT_Face		pFace;

	*ppData = NULL;

	for (size_t i = 0; i < ARRAY_LEN(psExtensions); i++)
	{
		Com_sprintf(sPath, sizeof(sPath), "fonts/%s.%s", psName, psExtensions[i]);
		const int iLen = ri.FS_ReadFile(sPath, NULL);
		if (iLen <= 0)
		{
			continue;
		}
		ri.FS_ReadFile(sPath, &pvBuff);
		if (FT_New_Memory_Face(g_FTLibrary, (byte*)pvBuff, iLen, 0, &pFace) != 0)
		{
			ri.Printf(PRINT_WARNING, "%s is not a font that FreeType can read\n", sPath);
			ri.FS_FreeFile(pvBuff);
			return NULL;
		}
		if (!Font_IsUsable(pFace, sPath))
		{
			FT_Done_Face(pFace);
			ri.FS_FreeFile(pvBuff);
			return NULL;
		}
		*ppData = (byte*)pvBuff;
		return pFace;
	}

	if (!bSystem || !Font_FindSystemFont(psName, sPath, sizeof(sPath)))
	{
		return NULL;
	}
	if (FT_New_Face(g_FTLibrary, sPath, 0, &pFace) != 0)
	{
		ri.Printf(PRINT_WARNING, "%s is not a font that FreeType can read\n", sPath);
		return NULL;
	}
	if (!Font_IsUsable(pFace, sPath))
	{
		FT_Done_Face(pFace);
		return NULL;
	}
	return pFace;
}

static void Font_LoadFallbacks(void)
{
	char	sList[MAX_STRING_CHARS];
	char* psName;

	if (!g_FTLibrary)
	{
		return;		// not now, but maybe later
	}
	g_bFallbacksLoaded = true;

	if (!r_fontFallbacks || !r_fontFallbacks->string[0])
	{
		return;
	}

	Q_strncpyz(sList, r_fontFallbacks->string, sizeof(sList));

	for (psName = strtok(sList, ",;"); psName && g_iNumFallbacks < FONT_MAX_FALLBACKS; psName = strtok(NULL, ",;"))
	{
		// spaces around a name are not part of it
		while (*psName == ' ')
		{
			psName++;
		}
		for (size_t iLen = strlen(psName); iLen && psName[iLen - 1] == ' '; iLen--)
		{
			psName[iLen - 1] = '\0';
		}

		g_FallbackFaces[g_iNumFallbacks] = Font_OpenFace(psName, true, &g_FallbackData[g_iNumFallbacks]);
		if (!g_FallbackFaces[g_iNumFallbacks])
		{
			ri.Printf(PRINT_DEVELOPER, "r_fontFallbacks: no font %s\n", psName);
			continue;
		}
		ri.Printf(PRINT_ALL, "Fallback font %d: %s%s\n", g_iNumFallbacks, psName, g_FallbackData[g_iNumFallbacks] ? "" : " (system)");
		g_iNumFallbacks++;
	}
}

// Freshly rasterized glyphs are not sent to the GPU one by one: they queue up
// here and TTF_FlushUploads() sends each run of neighbours on an atlas shelf as
// a single texture update...
//
struct TTFPendingUpload_t
{
	void*				pImage;
	int					iX, iY, iW, iH;
	std::vector<byte>	rgba;
};

static std::vector<TTFPendingUpload_t> g_TTFPendingUploads;

// takes over the contents of rgba...
//
static void TTF_QueueUpload(void* pImage, int iX, int iY, int iW, int iH, std::vector<byte>& rgba)
{
	g_TTFPendingUploads.push_back(TTFPendingUpload_t());

	TTFPendingUpload_t& upload = g_TTFPendingUploads.back();
	upload.pImage = pImage;
	upload.iX = iX;
	upload.iY = iY;
	upload.iW = iW;
	upload.iH = iH;
	upload.rgba.swap(rgba);
}

// one upload: a run of neighbours on a shelf, or several whole shelves...
//
struct TTFUploadRun_t
{
	size_t	iFirst, iEnd;	// [iFirst, iEnd) in g_TTFPendingUploads
	int		iX, iY, iW, iH;
};

void TTF_FlushUploads(void)
{
	const size_t iNumUploads = g_TTFPendingUploads.size();
	if (!iNumUploads)
	{
		return;
	}

	FontProfileScope_t profile(&g_fontStats.uploadMs);
	std::vector<TTFUploadRun_t> runs;

	// the shelf packer hands out space left to right, so glyphs queued one
	// after another on the same shelf are neighbours with nothing but padding
	// (and the unused space below shorter glyphs) between them...
	for (size_t i = 0; i < iNumUploads; )
	{
		const TTFPendingUpload_t& first = g_TTFPendingUploads[i];
		TTFUploadRun_t run;

		run.iFirst = i;
		run.iX = first.iX;
		run.iY = first.iY;
		run.iH = first.iH;
		for (i++; i < iNumUploads
			&& g_TTFPendingUploads[i].pImage == first.pImage
			&& g_TTFPendingUploads[i].iY == first.iY
			&& g_TTFPendingUploads[i].iX > g_TTFPendingUploads[i - 1].iX; i++)
		{
			if (g_TTFPendingUploads[i].iH > run.iH)
			{
				run.iH = g_TTFPendingUploads[i].iH;
			}
		}
		run.iEnd = i;
		run.iW = (g_TTFPendingUploads[i - 1].iX + g_TTFPendingUploads[i - 1].iW) - run.iX;

		// ...and a shelf that was filled from its left edge holds nothing but
		// this run, so it can join the run of the shelf right above it when
		// that one started at the left edge too: whole blocks of new glyphs
		// then go up as one rectangle instead of one per shelf
		if (!runs.empty())
		{
			TTFUploadRun_t& prev = runs.back();
			if (run.iX == 0 && prev.iX == 0 && run.iY > prev.iY
				&& g_TTFPendingUploads[prev.iFirst].pImage == first.pImage)
			{
				prev.iEnd = run.iEnd;
				prev.iH = (run.iY + run.iH) - prev.iY;
				if (run.iW > prev.iW)
				{
					prev.iW = run.iW;
				}
				continue;
			}
		}
		runs.push_back(run);
	}

	std::vector<byte> merged;
	for (size_t r = 0; r < runs.size(); r++)
	{
		const TTFUploadRun_t& run = runs[r];
		const TTFPendingUpload_t& first = g_TTFPendingUploads[run.iFirst];

		if (run.iEnd == run.iFirst + 1)
		{
			R_Font_UpdateAtlasImage(first.pImage, first.iX, first.iY, first.iW, first.iH, &first.rgba[0]);
		}
		else
		{
			merged.assign((size_t)run.iW * run.iH * 4, 0);
			for (size_t k = run.iFirst; k < run.iEnd; k++)
			{
				const TTFPendingUpload_t& upload = g_TTFPendingUploads[k];
				for (int iRow = 0; iRow < upload.iH; iRow++)
				{
					memcpy(&merged[((size_t)(upload.iY - run.iY + iRow) * run.iW + (upload.iX - run.iX)) * 4],
						&upload.rgba[(size_t)iRow * upload.iW * 4],
						(size_t)upload.iW * 4);
				}
			}
			R_Font_UpdateAtlasImage(first.pImage, run.iX, run.iY, run.iW, run.iH, &merged[0]);
		}
		g_fontStats.uploads++;
		g_fontStats.uploadKB += (unsigned int)(((size_t)run.iW * run.iH * 4) >> 10);
	}

	g_TTFPendingUploads.clear();
}

// ==================== TTF/OTF (FreeType) support ====================
//
// Fonts are rasterized at exactly mPointSize pixels; high-res crispness is
// achieved through the existing font-variant system (see RE_RegisterFont).
//
bool g_bTTFRegisteringVariant = false;	// see CFontInfo::TTF_Init

bool CFontInfo::TTF_Init(const char* psName)
{
	char			sBaseName[MAX_QPATH];
	char			sPath[MAX_QPATH];
	int				iPointSize;
	void			*pBuff;

	if (!g_FTLibrary || !r_useFreeType || !r_useFreeType->integer)
	{
		return false;
	}

	Font_SplitSizedName(psName, sBaseName, sizeof(sBaseName), &iPointSize);

	// a TTF standing in for a bitmap font keeps that font's point size, whatever
	// size was asked for: menus and HUD were laid out against the bitmap font's
	// glyph metrics, and text scales are relative to its size. The hi-res
	// variants ask for a multiple of that size, and have to get it.
	Com_sprintf(sPath, sizeof(sPath), "fonts/%s.fontdat", COM_SkipPath(sBaseName));
	const bool bBitmapFont = ri.FS_ReadFile(sPath, NULL) == sizeof(dfontdat_t);
	if (bBitmapFont && !g_bTTFRegisteringVariant)
	{
		ri.FS_ReadFile(sPath, &pBuff);
		const int iBitmapPointSize = LittleShort(((dfontdat_t*)pBuff)->mPointSize);
		ri.FS_FreeFile(pBuff);
		if (iBitmapPointSize > 0)
		{
			iPointSize = iBitmapPointSize;
		}
	}

	// one of the game's fonts is only replaced by a font in fonts/: Microsoft
	// Office installs an arialnb.ttf, and menus shouldn't change because of that
	m_ftFace = Font_OpenFace(COM_SkipPath(sBaseName), !bBitmapFont, &m_pFaceData);
	if (!m_ftFace)
	{
		return false;
	}

	if (FT_Set_Pixel_Sizes(m_ftFace, 0, iPointSize) != 0)
	{
		ri.Printf(PRINT_WARNING, "TTF_Init: FT_Set_Pixel_Sizes(%d) failed on %s\n", iPointSize, sBaseName);
		FT_Done_Face(m_ftFace);
		m_ftFace = NULL;
		if (m_pFaceData)
		{
			ri.FS_FreeFile(m_pFaceData);
			m_pFaceData = NULL;
		}
		return false;
	}

	mPointSize = iPointSize;
	mHeight = (int)(m_ftFace->size->metrics.height >> 6);
	mAscender = (int)(m_ftFace->size->metrics.ascender >> 6);
	mDescender = (int)((-m_ftFace->size->metrics.descender) >> 6);	// FT descender is negative, JA wants positive

	if (mHeight <= 0)
	{
		mHeight = mPointSize;
		mAscender = mPointSize - Round(((float)mPointSize / 10.0f) + 2);
		mDescender = mHeight - mAscender;
	}

	TTF_SetAtlasSize(iPointSize);

	mbRoundCalcs = false;
	m_bTTF = true;
	g_iTTFFonts++;

	return true;
}

// size the atlas pages so that the glyphs of ordinary text end up on one
// page: quads are only batched into a single draw while their shader (ie
// their page) stays the same. Matters for the hi-res variants, whose
// glyphs are several times larger than the base font's...
//
void CFontInfo::TTF_SetAtlasSize(int iPixelSize)
{
	m_iTTFAtlasSize = TTF_ATLAS_SIZE;
	while (m_iTTFAtlasSize < TTF_ATLAS_MAX_SIZE && iPixelSize * 18 > m_iTTFAtlasSize)
	{
		m_iTTFAtlasSize <<= 1;
	}
	while (m_iTTFAtlasSize > TTF_ATLAS_SIZE && glConfig.maxTextureSize > 0 && m_iTTFAtlasSize > glConfig.maxTextureSize)
	{
		m_iTTFAtlasSize >>= 1;
	}
}

// simple shelf packer over up to TTF_ATLAS_MAX_PAGES atlas textures...
//
TTFAtlasPage_t* CFontInfo::TTF_AllocAtlasSpace(int iWidth, int iHeight, int* piX, int* piY, bool bColor)
{
	const int iPaddedW = iWidth + TTF_GLYPH_PADDING;
	const int iPaddedH = iHeight + TTF_GLYPH_PADDING;

	if (iPaddedW > m_iTTFAtlasSize || iPaddedH > m_iTTFAtlasSize)
	{
		return NULL;	// glyph bigger than a whole page?!
	}

	// text glyphs live on vertex-tinted pages, colour glyphs (emoji) on
	// identity-colour pages -- see R_Font_CreateAtlasImage...
	TTFAtlasPage_t* pPageArray = bColor ? m_TTFColorPages : m_TTFPages;
	int& iNumPages = bColor ? m_iTTFNumColorPages : m_iTTFNumPages;

	TTFAtlasPage_t* pPage = (iNumPages > 0) ? &pPageArray[iNumPages - 1] : NULL;

	if (pPage)
	{
		if (pPage->iCursorX + iPaddedW > m_iTTFAtlasSize)
		{
			// start a new shelf...
			pPage->iCursorX = 0;
			pPage->iCursorY += pPage->iRowHeight;
			pPage->iRowHeight = 0;
		}
		if (pPage->iCursorY + iPaddedH > m_iTTFAtlasSize)
		{
			pPage = NULL;	// page is full
		}
	}

	if (!pPage)
	{
		if (iNumPages == TTF_ATLAS_MAX_PAGES)
		{
			if (!m_bTTFAtlasFull)
			{
				m_bTTFAtlasFull = true;
				ri.Printf(PRINT_WARNING, "TTF font %s: out of atlas pages\n", m_sFontName);
			}
			return NULL;
		}
		// creating an image can make the renderer issue the draw commands
		// queued so far, so the glyphs they use must be on the GPU first...
		TTF_FlushUploads();
		pPage = &pPageArray[iNumPages++];
		pPage->iCursorX = pPage->iCursorY = pPage->iRowHeight = 0;
		pPage->pImage = R_Font_CreateAtlasImage(m_iTTFAtlasSize, m_iTTFAtlasSize, &pPage->hShader, bColor ? qtrue : qfalse, &pPage->hShadowShader);
		if (!pPage->pImage)
		{
			iNumPages--;
			return NULL;
		}
	}

	*piX = pPage->iCursorX;
	*piY = pPage->iCursorY;

	pPage->iCursorX += iPaddedW;
	if (iPaddedH > pPage->iRowHeight)
	{
		pPage->iRowHeight = iPaddedH;
	}

	return pPage;
}

// ==================== GSUB ligatures: emoji ZWJ / flag / keycap sequences ====================
//
// FreeType rasterizes single glyphs but does no OpenType shaping, so multi-
// codepoint emoji (families, flags, keycaps, skin tones) fall apart
// into their components. Colour emoji fonts (Twemoji Mozilla, Segoe UI Emoji)
// express those sequences as plain GSUB LigatureSubst lookups, so we parse just
// that one lookup type out of the raw GSUB table and apply it ourselves.
//
struct GSUBLigature_t
{
	std::vector<FT_UInt>	comps;	// component glyphs AFTER the first one
	FT_UInt					lig;	// resulting ligature glyph
};

struct GSUBData_t
{
	std::map<FT_UInt, std::vector<GSUBLigature_t> > ligMap;	// first component glyph -> candidates (longest first)
};

static std::map<FT_Face, GSUBData_t> g_GSUBCache;

// set while RE_Font_DrawString renders its dropshadow pass: colour glyphs then
// hand out their vertex-tinted shadow shader instead of the identity one...
bool g_bFontShadowPass = false;

static inline FT_UInt  GSUB_U16(const byte* p) { return ((FT_UInt)p[0] << 8) | p[1]; }
static inline FT_ULong GSUB_U32(const byte* p) { return ((FT_ULong)p[0] << 24) | ((FT_ULong)p[1] << 16) | ((FT_ULong)p[2] << 8) | p[3]; }

static bool GSUB_LigatureLonger(const GSUBLigature_t& a, const GSUBLigature_t& b)
{
	return a.comps.size() > b.comps.size();
}

// The tables of a broken font can refer to each other so many times that reading
// them takes forever: stop after this many entries. Emoji fonts have a few thousand.
#define GSUB_MAX_ENTRIES	0x40000

// LigatureSubstFormat1 (GSUB LookupType 4)...
static void GSUB_ParseLigSubtable(const byte* pTable, FT_ULong iLen, FT_ULong iOffset, GSUBData_t& data, int& iEntriesLeft)
{
	if (iOffset > iLen || iLen - iOffset < 6)
	{
		return;
	}
	const byte* pSub = pTable + iOffset;
	if (GSUB_U16(pSub) != 1)
	{
		return;
	}
	const FT_ULong	covOff = iOffset + GSUB_U16(pSub + 2);
	const FT_UInt	ligSetCount = GSUB_U16(pSub + 4);

	// coverage table: which glyph starts which LigatureSet (it may list more than there are)...
	std::vector<FT_UInt> coverage;
	if (covOff + 4 > iLen)
	{
		return;
	}
	const byte* pCov = pTable + covOff;
	const FT_UInt covFmt = GSUB_U16(pCov);
	if (covFmt == 1)
	{
		const FT_UInt n = GSUB_U16(pCov + 2);
		if (covOff + 4 + (FT_ULong)n * 2 > iLen)
		{
			return;
		}
		for (FT_UInt i = 0; i < n && i < ligSetCount; i++)
		{
			coverage.push_back(GSUB_U16(pCov + 4 + i * 2));
		}
	}
	else if (covFmt == 2)
	{
		const FT_UInt n = GSUB_U16(pCov + 2);
		if (covOff + 4 + (FT_ULong)n * 6 > iLen)
		{
			return;
		}
		for (FT_UInt i = 0; i < n && coverage.size() < ligSetCount && iEntriesLeft-- > 0; i++)
		{
			const FT_UInt iStart = GSUB_U16(pCov + 4 + i * 6);
			const FT_UInt iEnd = GSUB_U16(pCov + 4 + i * 6 + 2);
			for (FT_UInt g = iStart; g <= iEnd && coverage.size() < ligSetCount; g++)
			{
				coverage.push_back(g);
			}
		}
	}
	else
	{
		return;
	}

	if (iOffset + 6 + (FT_ULong)ligSetCount * 2 > iLen)
	{
		return;
	}

	for (FT_UInt s = 0; s < coverage.size() && iEntriesLeft-- > 0; s++)
	{
		const FT_ULong setOff = iOffset + GSUB_U16(pSub + 6 + s * 2);
		if (setOff + 2 > iLen)
		{
			continue;
		}
		const FT_UInt ligCount = GSUB_U16(pTable + setOff);
		if (setOff + 2 + (FT_ULong)ligCount * 2 > iLen)
		{
			continue;
		}
		for (FT_UInt l = 0; l < ligCount && iEntriesLeft-- > 0; l++)
		{
			const FT_ULong ligOff = setOff + GSUB_U16(pTable + setOff + 2 + l * 2);
			if (ligOff + 4 > iLen)
			{
				continue;
			}
			const FT_UInt ligGlyph = GSUB_U16(pTable + ligOff);
			const FT_UInt compCount = GSUB_U16(pTable + ligOff + 2);
			if (compCount < 2 || compCount > 32 || ligOff + 4 + (FT_ULong)(compCount - 1) * 2 > iLen)
			{
				continue;
			}
			GSUBLigature_t entry;
			entry.lig = ligGlyph;
			for (FT_UInt c = 1; c < compCount; c++)
			{
				entry.comps.push_back(GSUB_U16(pTable + ligOff + 4 + (c - 1) * 2));
			}
			data.ligMap[coverage[s]].push_back(entry);
		}
	}
}

static GSUBData_t* Font_GetGSUB(FT_Face pFace)
{
	std::map<FT_Face, GSUBData_t>::iterator it = g_GSUBCache.find(pFace);
	if (it != g_GSUBCache.end())
	{
		return &(*it).second;
	}

	GSUBData_t& data = g_GSUBCache[pFace];	// inserted empty: negative result caches too

	FT_ULong iLen = 0;
	if (FT_Load_Sfnt_Table(pFace, FT_MAKE_TAG('G', 'S', 'U', 'B'), 0, NULL, &iLen) != 0 || iLen < 10)
	{
		return &data;
	}
	std::vector<byte> table(iLen);
	byte* pTable = &table[0];
	if (FT_Load_Sfnt_Table(pFace, FT_MAKE_TAG('G', 'S', 'U', 'B'), 0, pTable, &iLen) != 0)
	{
		return &data;
	}

	// header: version(4) scriptList(2) featureList(2) lookupList(2). We take
	// every ligature lookup in the font regardless of script/feature: only
	// emoji sequences ever reach the matcher, so 'liga'-style text ligatures
	// (fi/fl) can never fire by accident...
	int iEntriesLeft = GSUB_MAX_ENTRIES;
	const FT_ULong lookupListOff = GSUB_U16(pTable + 8);
	if (lookupListOff + 2 <= iLen)
	{
		const FT_UInt lookupCount = GSUB_U16(pTable + lookupListOff);
		if (lookupListOff + 2 + (FT_ULong)lookupCount * 2 <= iLen)
		{
			for (FT_UInt i = 0; i < lookupCount; i++)
			{
				const FT_ULong lookOff = lookupListOff + GSUB_U16(pTable + lookupListOff + 2 + i * 2);
				if (lookOff + 6 > iLen)
				{
					continue;
				}
				const FT_UInt uiType = GSUB_U16(pTable + lookOff);
				const FT_UInt subCount = GSUB_U16(pTable + lookOff + 4);
				if (lookOff + 6 + (FT_ULong)subCount * 2 > iLen)
				{
					continue;
				}
				for (FT_UInt s = 0; s < subCount && iEntriesLeft-- > 0; s++)
				{
					const FT_ULong subOff = lookOff + GSUB_U16(pTable + lookOff + 6 + s * 2);
					if (uiType == 4)
					{
						GSUB_ParseLigSubtable(pTable, iLen, subOff, data, iEntriesLeft);
					}
					else if (uiType == 7)	// extension: 32-bit offset wrapper
					{
						if (subOff + 8 > iLen || GSUB_U16(pTable + subOff) != 1)
						{
							continue;
						}
						if (GSUB_U16(pTable + subOff + 2) == 4)
						{
							const FT_ULong extOff = GSUB_U32(pTable + subOff + 4);
							if (extOff <= iLen - subOff)
							{
								GSUB_ParseLigSubtable(pTable, iLen, subOff + extOff, data, iEntriesLeft);
							}
						}
					}
				}
			}
		}
	}

	// longest-match-first within each starting glyph...
	for (std::map<FT_UInt, std::vector<GSUBLigature_t> >::iterator itLig = data.ligMap.begin(); itLig != data.ligMap.end(); ++itLig)
	{
		std::stable_sort((*itLig).second.begin(), (*itLig).second.end(), GSUB_LigatureLonger);
	}

	return &data;
}

// repeatedly substitute leftmost-longest ligatures until stable. Multi-stage
// sequences (skin-toned pairs etc) need more than one pass...
static bool GSUB_ApplyLigatures(GSUBData_t* pData, std::vector<FT_UInt>& glyphs)
{
	bool bAny = false;
	for (int iPass = 0; iPass < 8; iPass++)
	{
		bool bSubstituted = false;
		for (size_t i = 0; i < glyphs.size(); i++)
		{
			std::map<FT_UInt, std::vector<GSUBLigature_t> >::const_iterator it = pData->ligMap.find(glyphs[i]);
			if (it == pData->ligMap.end())
			{
				continue;
			}
			const std::vector<GSUBLigature_t>& vLigs = (*it).second;
			for (size_t l = 0; l < vLigs.size(); l++)
			{
				const GSUBLigature_t& lig = vLigs[l];
				if (i + 1 + lig.comps.size() > glyphs.size())
				{
					continue;
				}
				bool bMatch = true;
				for (size_t c = 0; c < lig.comps.size(); c++)
				{
					if (glyphs[i + 1 + c] != lig.comps[c])
					{
						bMatch = false;
						break;
					}
				}
				if (bMatch)
				{
					glyphs[i] = lig.lig;
					glyphs.erase(glyphs.begin() + i + 1, glyphs.begin() + i + 1 + lig.comps.size());
					bSubstituted = bAny = true;
					break;
				}
			}
		}
		if (!bSubstituted)
		{
			break;
		}
	}
	return bAny;
}

// codepoints that glue an emoji sequence together...
static inline bool Font_IsSeqLinker(unsigned int cp)
{
	return cp == 0x200D							// zero-width joiner
		|| cp == 0xFE0E || cp == 0xFE0F			// variation selectors 15/16
		|| (cp >= 0x1F3FB && cp <= 0x1F3FF)		// skin tone modifiers
		|| cp == 0x20E3							// combining keycap
		|| (cp >= 0xE0020 && cp <= 0xE007F);	// tag characters (subdivision flags)
}

static inline bool Font_IsRegionalIndicator(unsigned int cp)
{
	return cp >= 0x1F1E6 && cp <= 0x1F1FF;
}

// Reads the emoji sequence that starts with uiFirst and goes on at psText into
// seq. Returns where the text goes on after it, NULL if there is no sequence.
// Everything that continues one is UTF-8, whatever encoding the rest is in.
//
static const char* Font_ReadSequence(unsigned int uiFirst, const char* psText, std::vector<unsigned int>& seq)
{
	int iAdvance;
	unsigned int cp = Q_UTF8_ReadCharFromString(psText, &iAdvance);
	const bool bFlag = Font_IsRegionalIndicator(uiFirst) && Font_IsRegionalIndicator(cp);

	if (!bFlag && !Font_IsSeqLinker(cp))
	{
		return NULL;
	}
	seq.push_back(uiFirst);

	if (bFlag)
	{
		seq.push_back(cp);
		return psText + iAdvance;	// a flag is two of these
	}

	while (seq.size() < 24 && Font_IsSeqLinker(cp))
	{
		if (cp == 0x200D)
		{
			// joiner must be followed by another emoji...
			int iAdvance2;
			const unsigned int cpNext = Q_UTF8_ReadCharFromString(psText + iAdvance, &iAdvance2);
			if (!cpNext || Font_IsSeqLinker(cpNext))
			{
				break;
			}
			seq.push_back(cp);
			seq.push_back(cpNext);
			psText += iAdvance + iAdvance2;
		}
		else
		{
			seq.push_back(cp);
			psText += iAdvance;
		}
		cp = Q_UTF8_ReadCharFromString(psText, &iAdvance);
	}

	return (seq.size() > 1) ? psText : NULL;
}

// the glyph this font has for a whole sequence, 0 if none
//
static FT_UInt Font_FindSequenceGlyph(FT_Face pFace, const std::vector<unsigned int>& seq)
{
	std::vector<FT_UInt> glyphs;

	for (size_t i = 0; i < seq.size(); i++)
	{
		const FT_UInt uiGlyph = FT_Get_Char_Index(pFace, seq[i]);
		if (uiGlyph)
		{
			glyphs.push_back(uiGlyph);
		}
		else if (seq[i] != 0xFE0E && seq[i] != 0xFE0F)	// fonts routinely omit variation selector glyphs: drop
		{
			return 0;
		}
	}

	if (glyphs.size() > 1)
	{
		GSUBData_t* pGSUB = Font_GetGSUB(pFace);
		GSUB_ApplyLigatures(pGSUB, glyphs);
		if (glyphs.size() > 1)
		{
			// leftover variation selectors that no ligature consumed are
			// ignorable per Unicode: strip their glyphs and retry...
			const FT_UInt uiVS15 = FT_Get_Char_Index(pFace, 0xFE0E);
			const FT_UInt uiVS16 = FT_Get_Char_Index(pFace, 0xFE0F);
			for (size_t i = glyphs.size(); i-- > 0; )
			{
				if ((uiVS15 && glyphs[i] == uiVS15) || (uiVS16 && glyphs[i] == uiVS16))
				{
					glyphs.erase(glyphs.begin() + i);
				}
			}
			GSUB_ApplyLigatures(pGSUB, glyphs);
		}
	}
	return (glyphs.size() == 1) ? glyphs[0] : 0;
}

// Glyphs without a codepoint of their own are cached in m_TTFGlyphs under their
// font (0 = the main one, 1... = the fallbacks) and index, far above the Unicode
// range. Glyph indices are 16-bit in OpenType.
//
static inline unsigned int TTF_GlyphIndexKey(int iFace, FT_UInt uiGlyphIndex)
{
	return 0x40000000u | ((unsigned int)iFace << 16) | (uiGlyphIndex & 0xFFFF);
}

static inline int TTF_GlyphShader(const TTFGlyph_t* pEntry)
{
	return (g_bFontShadowPass && pEntry->hShadowShader) ? pEntry->hShadowShader : pEntry->hShader;
}

// Draws a sequence with the first font that has a glyph for it: the one with the
// digit of a keycap or a plain heart is often not an emoji font. Returns the
// glyph's key in m_TTFGlyphs, 0 if there is none.
//
unsigned int CFontInfo::TTF_CacheSequence(const std::vector<unsigned int>& seq)
{
	if (!g_bFallbacksLoaded)
	{
		Font_LoadFallbacks();
	}
	for (int iFace = m_ftFace ? 0 : 1; iFace <= g_iNumFallbacks; iFace++)
	{
		const FT_Face pFace = iFace ? g_FallbackFaces[iFace - 1] : m_ftFace;
		const FT_UInt uiGlyph = Font_FindSequenceGlyph(pFace, seq);
		if (!uiGlyph)
		{
			continue;
		}
		const unsigned int uiCacheKey = TTF_GlyphIndexKey(iFace, uiGlyph);
		if (m_TTFGlyphs.find(uiCacheKey) != m_TTFGlyphs.end())
		{
			return uiCacheKey;
		}
		if (iFace)
		{
			FT_Set_Pixel_Sizes(pFace, 0, mPointSize * m_iTTFOversample);
		}
		if (TTF_RenderGlyphIndex(pFace, uiGlyph, uiCacheKey))
		{
			return uiCacheKey;
		}
	}
	return 0;
}

// If the text at *ppsText continues uiFirst into an emoji sequence that a font has
// one glyph for, advance *ppsText past it and return the glyph. Returns NULL (and
// leaves *ppsText alone) otherwise.
//
const glyphInfo_t* CFontInfo::GetSequenceGlyph(unsigned int uiFirst, const char** ppsText, int* piShader /* = NULL */)
{
	// cheap gate: every linker/regional-indicator starts with a UTF-8 lead
	// byte >= 0xE2, so plain text bails after one byte compare...
	if (!ppsText || !*ppsText || (byte)(*ppsText)[0] < 0xE2 || !r_useFreeType || !r_useFreeType->integer)
	{
		return NULL;
	}

	std::vector<unsigned int> seq;
	const char* psEnd = Font_ReadSequence(uiFirst, *ppsText, seq);
	if (!psEnd)
	{
		return NULL;
	}

	std::map<std::vector<unsigned int>, unsigned int>::iterator itSeq = m_TTFSeqCache.find(seq);
	if (itSeq == m_TTFSeqCache.end())
	{
		itSeq = m_TTFSeqCache.insert(std::make_pair(seq, TTF_CacheSequence(seq))).first;
	}
	if (!(*itSeq).second)
	{
		return NULL;
	}

	const TTFGlyph_t* pEntry = &m_TTFGlyphs[(*itSeq).second];
	if (piShader)
	{
		*piShader = TTF_GlyphShader(pEntry);
	}
	*ppsText = psEnd;
	return &pEntry->glyph;
}

// Loads and rasterizes a glyph into pFace->glyph. False if it fails, or for one
// that is larger than an atlas page or as far away from the pen: a broken font
// could ask for gigabytes of memory that way.
//
bool CFontInfo::TTF_LoadBitmap(FT_Face pFace, FT_UInt uiGlyphIndex)
{
	const FT_GlyphSlot pSlot = pFace->glyph;

	if (FT_Load_Glyph(pFace, uiGlyphIndex, FT_LOAD_DEFAULT) != 0)
	{
		return false;
	}
	if (pSlot->format == FT_GLYPH_FORMAT_OUTLINE)
	{
		const FT_Pos iLimit = (FT_Pos)m_iTTFAtlasSize * 64;	// outlines are in 1/64 pixels
		FT_BBox box;

		FT_Outline_Get_CBox(&pSlot->outline, &box);
		if (box.xMin < -iLimit || box.yMin < -iLimit || box.xMax > iLimit || box.yMax > iLimit)
		{
			return false;
		}
	}
	if (FT_Render_Glyph(pSlot, FT_RENDER_MODE_NORMAL) != 0)
	{
		return false;
	}
	return (int)pSlot->bitmap.width <= m_iTTFAtlasSize && (int)pSlot->bitmap.rows <= m_iTTFAtlasSize
		&& abs(pSlot->bitmap_left) <= m_iTTFAtlasSize && abs(pSlot->bitmap_top) <= m_iTTFAtlasSize;
}

TTFGlyph_t* CFontInfo::TTF_CacheGlyph(unsigned int uiLetter)
{
	if (uiLetter < TTF_DIRECT_GLYPHS)
	{
		TTFGlyph_t* pDirect = m_TTFDirect[uiLetter];
		if (pDirect)
		{
			return pDirect->bMissing ? NULL : pDirect;
		}
	}
	else
	{
		TTFGlyphMap_t::iterator it = m_TTFGlyphs.find(uiLetter);
		if (it != m_TTFGlyphs.end())
		{
			return (*it).second.bMissing ? NULL : &(*it).second;
		}
	}

	// first use of an alphabetic block: rasterize every glyph the font has in
	// it right away, so they reach the GPU as a few large uploads here rather
	// than trickling in one at a time as text using them shows up...
	if (m_ftFace && uiLetter < TTF_PRECACHE_LIMIT)
	{
		const uint64_t uiBlockBit = (uint64_t)1 << (uiLetter >> 7);
		if (!(m_uiTTFPrecachedBlocks & uiBlockBit))
		{
			m_uiTTFPrecachedBlocks |= uiBlockBit;

			const unsigned int uiBlockStart = uiLetter & ~0x7Fu;
			for (unsigned int uiOther = uiBlockStart; uiOther < uiBlockStart + 0x80; uiOther++)
			{
				if (uiOther != uiLetter && FT_Get_Char_Index(m_ftFace, uiOther))
				{
					TTF_CacheGlyph(uiOther);
				}
			}
		}
	}

	FT_Face pFace = m_ftFace;
	FT_UInt uiGlyphIndex = pFace ? FT_Get_Char_Index(pFace, uiLetter) : 0;

	if (uiGlyphIndex == 0)
	{
		// main font lacks this codepoint: walk the fallback chain. If nothing
		// has it either, we render the main font's ".notdef" box (tofu), or
		// report it missing when the main font is a bitmap one...
		//
		if (!g_bFallbacksLoaded)
		{
			Font_LoadFallbacks();
		}

		// emoji fonts also have signs like (TM), which belong to the text: those
		// come from an emoji font only when no other has them
		//
		const bool bTextSign = uiLetter < 0x2300;
		for (int i = 0; i < g_iNumFallbacks * (bTextSign ? 2 : 1); i++)
		{
			const FT_Face pFallback = g_FallbackFaces[i % g_iNumFallbacks];
			if (bTextSign && i < g_iNumFallbacks && FT_HAS_COLOR(pFallback))
			{
				continue;
			}
			const FT_UInt uiIdx = FT_Get_Char_Index(pFallback, uiLetter);
			if (uiIdx)
			{
				pFace = pFallback;
				uiGlyphIndex = uiIdx;
				FT_Set_Pixel_Sizes(pFace, 0, mPointSize * m_iTTFOversample);	// match the host font's size (incl. hi-res variants)
				break;
			}
		}
	}

	TTFGlyph_t* pEntry = NULL;
	if (uiGlyphIndex)
	{
		pEntry = TTF_RenderGlyphIndex(pFace, uiGlyphIndex, uiLetter);
	}
	else if (pFace)
	{
		// all missing characters share one ".notdef" box, or they would fill up the atlas
		const unsigned int uiCacheKey = TTF_GlyphIndexKey(0, 0);
		TTFGlyphMap_t::iterator it = m_TTFGlyphs.find(uiCacheKey);
		const TTFGlyph_t* pBox = (it != m_TTFGlyphs.end()) ? &(*it).second : TTF_RenderGlyphIndex(pFace, 0, uiCacheKey);
		if (pBox)
		{
			const TTFGlyph_t box = *pBox;
			pEntry = &m_TTFGlyphs[uiLetter];
			*pEntry = box;
		}
	}
	if (!pEntry)
	{
		// broken glyph, atlas full...: cache the failure as well, or every
		// draw of this character would try to rasterize it all over again
		pEntry = &m_TTFGlyphs[uiLetter];
		memset(pEntry, 0, sizeof(*pEntry));
		pEntry->bMissing = true;
	}
	if (uiLetter < TTF_DIRECT_GLYPHS)
	{
		m_TTFDirect[uiLetter] = pEntry;
	}
	return pEntry->bMissing ? NULL : pEntry;
}

// Colour glyphs (COLRv0: Segoe UI Emoji, Twemoji...) are a stack of ordinary
// ones, each in a colour of the font's palette: blend them into one picture.
// False if the glyph is not one of those.
//
struct ColorLayer_t
{
	int					iLeft, iTop, iW, iH;
	FT_UInt				uiColor;
	std::vector<byte>	coverage;
};

bool CFontInfo::TTF_RenderColorGlyph(FT_Face pFace, FT_UInt uiGlyphIndex, TTFGlyph_t& entry)
{
	FT_LayerIterator	iterator;
	FT_UInt				uiLayerGlyph, uiLayerColor;
	FT_Color*			pPalette = NULL;

	iterator.p = NULL;
	if (!FT_Get_Color_Glyph_Layer(pFace, uiGlyphIndex, &uiLayerGlyph, &uiLayerColor, &iterator)
		|| FT_Palette_Select(pFace, 0, &pPalette) != 0 || !pPalette)
	{
		return false;
	}

	// rasterize the layers, and find the box around them all
	std::vector<ColorLayer_t> layers;
	int iXMin = INT_MAX, iYMin = INT_MAX, iXMax = INT_MIN, iYMax = INT_MIN;

	// enough for hundreds of layers as large as the glyph, see TTF_SetAtlasSize
	int iPixelsLeft = m_iTTFAtlasSize * m_iTTFAtlasSize;

	do
	{
		if (!TTF_LoadBitmap(pFace, uiLayerGlyph))
		{
			continue;
		}
		const FT_GlyphSlot	pSlot = pFace->glyph;
		const FT_Bitmap&	bitmap = pSlot->bitmap;
		if (!bitmap.width || !bitmap.rows || bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
		{
			continue;
		}
		iPixelsLeft -= (int)(bitmap.width * bitmap.rows);
		if (iPixelsLeft < 0)
		{
			return false;
		}
		g_fontStats.colorLayers++;

		layers.push_back(ColorLayer_t());
		ColorLayer_t& layer = layers.back();
		layer.iLeft = pSlot->bitmap_left;
		layer.iTop = pSlot->bitmap_top;
		layer.iW = (int)bitmap.width;
		layer.iH = (int)bitmap.rows;
		layer.uiColor = uiLayerColor;
		layer.coverage.resize((size_t)layer.iW * layer.iH);
		for (int iRow = 0; iRow < layer.iH; iRow++)
		{
			memcpy(&layer.coverage[(size_t)iRow * layer.iW], bitmap.buffer + iRow * bitmap.pitch, layer.iW);
		}

		iXMin = Q_min(iXMin, layer.iLeft);
		iXMax = Q_max(iXMax, layer.iLeft + layer.iW);
		iYMin = Q_min(iYMin, layer.iTop - layer.iH);
		iYMax = Q_max(iYMax, layer.iTop);
	} while (FT_Get_Color_Glyph_Layer(pFace, uiGlyphIndex, &uiLayerGlyph, &uiLayerColor, &iterator));

	const int iW = layers.empty() ? 0 : iXMax - iXMin;
	const int iH = layers.empty() ? 0 : iYMax - iYMin;
	if (!iW || iW > m_iTTFAtlasSize || iH > m_iTTFAtlasSize)
	{
		return false;
	}

	// blend them, the first one at the back
	std::vector<byte> rgba((size_t)iW * iH * 4, 0);

	for (size_t iLayer = 0; iLayer < layers.size(); iLayer++)
	{
		const ColorLayer_t& layer = layers[iLayer];

		byte r = 255, g = 255, b = 255, a = 255;	// 0xFFFF = "text foreground": use white
		if (layer.uiColor != 0xFFFF)
		{
			r = pPalette[layer.uiColor].red;
			g = pPalette[layer.uiColor].green;
			b = pPalette[layer.uiColor].blue;
			a = pPalette[layer.uiColor].alpha;
		}

		for (int iRow = 0; iRow < layer.iH; iRow++)
		{
			const byte* pSrc = &layer.coverage[(size_t)iRow * layer.iW];
			byte*		pDst = &rgba[((size_t)(iYMax - layer.iTop + iRow) * iW + (layer.iLeft - iXMin)) * 4];

			for (int iCol = 0; iCol < layer.iW; iCol++, pDst += 4)
			{
				const int iSrcA = (pSrc[iCol] * a) / 255;
				if (!iSrcA)
				{
					continue;
				}
				const int iInvA = 255 - iSrcA;
				pDst[0] = (byte)((r * iSrcA + pDst[0] * iInvA) / 255);
				pDst[1] = (byte)((g * iSrcA + pDst[1] * iInvA) / 255);
				pDst[2] = (byte)((b * iSrcA + pDst[2] * iInvA) / 255);
				pDst[3] = (byte)(iSrcA + (pDst[3] * iInvA) / 255);
			}
		}
	}

	int iAdvance = 0;
	if (FT_Load_Glyph(pFace, uiGlyphIndex, FT_LOAD_DEFAULT) == 0)
	{
		iAdvance = (int)(pFace->glyph->advance.x >> 6);
	}
	return TTF_PlaceGlyph(entry, rgba, iW, iH, iXMin, iYMax, iAdvance ? iAdvance : iW + 1, true);
}

// rasterize a glyph by its index in pFace and cache it in m_TTFGlyphs under
// uiCacheKey. Split out of TTF_CacheGlyph so that emoji ZWJ ligature glyphs
// (which have a glyph index but no codepoint of their own) can be rendered too...
//
TTFGlyph_t* CFontInfo::TTF_RenderGlyphIndex(FT_Face pFace, FT_UInt uiGlyphIndex, unsigned int uiCacheKey)
{
	TTFGlyph_t entry;
	memset(&entry, 0, sizeof(entry));

	FontProfileScope_t profile(&g_fontStats.rasterMs);
	g_fontStats.rasterized++;

	if (TTF_RenderColorGlyph(pFace, uiGlyphIndex, entry))
	{
		m_TTFGlyphs[uiCacheKey] = entry;
		return &m_TTFGlyphs[uiCacheKey];
	}

	// glyph index 0 is the ".notdef" box (tofu), exactly what we want for missing chars...
	//
	if (!TTF_LoadBitmap(pFace, uiGlyphIndex))
	{
		return NULL;
	}

	FT_GlyphSlot	pSlot = pFace->glyph;
	FT_Bitmap* pBitmap = &pSlot->bitmap;

	const int iW = (int)pBitmap->width;
	const int iH = (int)pBitmap->rows;
	const bool bMono = (pBitmap->pixel_mode == FT_PIXEL_MODE_MONO);	// 1 bit per pixel (embedded bitmap strikes)

	if (iW > 0 && iH > 0 && !bMono && pBitmap->pixel_mode != FT_PIXEL_MODE_GRAY)
	{
		return NULL;	// BGRA / LCD bitmaps: not something we can expand below
	}

	if (iW > 0 && iH > 0)
	{
		// expand FreeType's 8-bit coverage bitmap into white RGBA...
		//
		std::vector<byte> rgba((size_t)iW * iH * 4);
		byte* pRGBA = &rgba[0];
		for (int iRow = 0; iRow < iH; iRow++)
		{
			const byte* pSrc = pBitmap->buffer + iRow * pBitmap->pitch;
			byte* pDst = pRGBA + iRow * iW * 4;
			for (int iCol = 0; iCol < iW; iCol++)
			{
				pDst[iCol * 4 + 0] = 255;
				pDst[iCol * 4 + 1] = 255;
				pDst[iCol * 4 + 2] = 255;
				pDst[iCol * 4 + 3] = bMono ? ((pSrc[iCol >> 3] & (0x80 >> (iCol & 7))) ? 255 : 0) : pSrc[iCol];
			}
		}
		if (!TTF_PlaceGlyph(entry, rgba, iW, iH, pSlot->bitmap_left, pSlot->bitmap_top, (int)(pSlot->advance.x >> 6), false))
		{
			return NULL;
		}
	}
	else
	{
		if (m_iTTFNumPages > 0)
		{
			entry.hShader = m_TTFPages[0].hShader;	// eg space: no bitmap, any page will do
			entry.hShadowShader = m_TTFPages[0].hShadowShader;
		}
		entry.glyph.horizAdvance = ((int)(pSlot->advance.x >> 6) + m_iTTFOversample / 2) / m_iTTFOversample;
	}

	m_TTFGlyphs[uiCacheKey] = entry;
	return &m_TTFGlyphs[uiCacheKey];
}

// Puts a rasterized glyph (RGBA, iW x iH, its top left corner at iLeft, iTop
// from the pen position, y up) into the atlas and fills in its glyphInfo_t.
//
// Glyph metrics are whole numbers in the font's own size. A bitmap font's
// fallback glyphs are rasterized m_iTTFOversample times larger than that, so
// they get transparent edges that bring them out to whole units.
//
bool CFontInfo::TTF_PlaceGlyph(TTFGlyph_t& entry, std::vector<byte>& rgba, int iW, int iH, int iLeft, int iTop, int iAdvance, bool bColor)
{
	const int n = m_iTTFOversample;
	const int iUnitLeft = (int)floorf((float)iLeft / n);
	const int iUnitTop = (int)ceilf((float)iTop / n);
	const int iPadLeft = iLeft - iUnitLeft * n;
	const int iPadTop = iUnitTop * n - iTop;
	const int iUnitW = (iPadLeft + iW + n - 1) / n;
	const int iUnitH = (iPadTop + iH + n - 1) / n;
	const int iFullW = iUnitW * n;
	const int iFullH = iUnitH * n;

	int iX, iY;
	TTFAtlasPage_t* pPage = TTF_AllocAtlasSpace(iFullW, iFullH, &iX, &iY, bColor);
	if (!pPage)
	{
		return false;
	}

	if (n == 1)
	{
		TTF_QueueUpload(pPage->pImage, iX, iY, iW, iH, rgba);
	}
	else
	{
		// white rather than black under the transparent edges of text, which
		// texture filtering would otherwise darken
		std::vector<byte> padded((size_t)iFullW * iFullH * 4, bColor ? 0 : 255);
		if (!bColor)
		{
			for (size_t i = 3; i < padded.size(); i += 4)
			{
				padded[i] = 0;
			}
		}
		for (int iRow = 0; iRow < iH; iRow++)
		{
			memcpy(&padded[((size_t)(iPadTop + iRow) * iFullW + iPadLeft) * 4], &rgba[(size_t)iRow * iW * 4], (size_t)iW * 4);
		}
		TTF_QueueUpload(pPage->pImage, iX, iY, iFullW, iFullH, padded);
	}

	entry.glyph.s = (float)iX / (float)m_iTTFAtlasSize;
	entry.glyph.t = (float)iY / (float)m_iTTFAtlasSize;
	entry.glyph.s2 = (float)(iX + iFullW) / (float)m_iTTFAtlasSize;
	entry.glyph.t2 = (float)(iY + iFullH) / (float)m_iTTFAtlasSize;
	entry.glyph.width = iUnitW;
	entry.glyph.height = iUnitH;
	entry.glyph.horizAdvance = (iAdvance + n / 2) / n;
	entry.glyph.horizOffset = iUnitLeft;
	entry.glyph.baseline = iUnitTop;
	entry.hShader = pPage->hShader;
	entry.hShadowShader = pPage->hShadowShader;
	return true;
}

// a letter this bitmap font has no glyph for, from r_fontFallbacks. NULL when
// no fallback font has it either
//
const glyphInfo_t* CFontInfo::GetFallbackLetter(unsigned int uiLetter, int* piShader)
{
	if (m_bTTF || !r_useFreeType || !r_useFreeType->integer)
	{
		return NULL;
	}

	const TTFGlyph_t* pEntry = TTF_CacheGlyph(uiLetter);
	if (!pEntry)
	{
		return NULL;
	}
	if (piShader)
	{
		*piShader = TTF_GlyphShader(pEntry);
	}
	return &pEntry->glyph;
}

const glyphInfo_t* CFontInfo::TTF_GetLetter(const unsigned int uiLetter, int* piShader)
{
	const TTFGlyph_t* pEntry = TTF_CacheGlyph(uiLetter);

	if (!pEntry)
	{
		pEntry = TTF_CacheGlyph('.');	// last-ditch fallback
	}
	if (!pEntry)
	{
		static const TTFGlyph_t emptyGlyph = {};
		pEntry = &emptyGlyph;
	}
	if (piShader)
	{
		*piShader = TTF_GlyphShader(pEntry);
	}
	return &pEntry->glyph;
}
#endif // USE_FREETYPE

#define TTF_DEFAULT_POINTSIZE	16

// font name may carry an "@NN" point size suffix, eg "myfont@24"...
// Needed without FreeType as well: mods may register sized names.
//
void Font_SplitSizedName(const char* psName, char* psBaseName, int iBaseNameSize, int* piPointSize)
{
	char* psAt;

	Q_strncpyz(psBaseName, psName, iBaseNameSize);
	*piPointSize = TTF_DEFAULT_POINTSIZE;

	psAt = strrchr(psBaseName, '@');
	if (psAt && atoi(psAt + 1) > 0)
	{
		*piPointSize = atoi(psAt + 1);
		*psAt = '\0';
	}
}

// Is there an outline font to draw Unicode characters with, a main one or a
// fallback? Without any, text stays what it always was in this game, one byte
// per character: UTF-8 could not be shown anyway, and names and decorations
// made of codepage symbols that happen to look like it keep their look.
//
qboolean RE_Font_ReadsUTF8( void )
{
#ifdef USE_FREETYPE
	if (!r_useFreeType || !r_useFreeType->integer)
	{
		return qfalse;
	}
	if (!g_bFallbacksLoaded)
	{
		Font_LoadFallbacks();
	}
	return (qboolean)(g_iTTFFonts > 0 || g_iNumFallbacks > 0);
#else
	return qfalse;
#endif
}

// Whether any font has this character. Two symbols of a codepage can pass for
// one UTF-8 character that does not exist, or that nobody could see: names like
// that were not meant as UTF-8 and stay what they are. Two bytes make at most
// U+07FF.
//
#ifdef USE_FREETYPE
static int g_iKnownFonts = -1;	// number of TTF fonts there were when iKnown was filled in

bool Font_AnyHasCharacter( unsigned int uiLetter )
{
	static signed char	iKnown[0x800];	// 0 = not looked up yet, 1 = yes, -1 = no

	if (uiLetter >= 0x800)
	{
		return true;
	}
	if (g_iKnownFonts != g_iTTFFonts)
	{
		g_iKnownFonts = g_iTTFFonts;
		memset(iKnown, 0, sizeof(iKnown));
	}
	if (!iKnown[uiLetter])
	{
		bool bFound = (uiLetter >= 0xA0 && uiLetter <= 0xFF);	// the game's own fonts have these
		for (int i = 0; !bFound && i < g_iNumFallbacks; i++)
		{
			bFound = FT_Get_Char_Index(g_FallbackFaces[i], uiLetter) != 0;
		}
		for (size_t i = 0; !bFound && i < g_vFontArray.size(); i++)
		{
			bFound = g_vFontArray[i] && g_vFontArray[i]->HasOutline(uiLetter);
		}
		iKnown[uiLetter] = bFound ? 1 : -1;
	}
	return iKnown[uiLetter] > 0;
}
#else
bool Font_AnyHasCharacter( unsigned int uiLetter )
{
	return true;
}
#endif

#ifdef USE_FREETYPE
void Font_InitFreeType(void)
{
	if (!g_FTLibrary)
	{
		if (FT_Init_FreeType(&g_FTLibrary) == 0)
		{
			FT_Int iMajor, iMinor, iPatch;
			FT_Library_Version(g_FTLibrary, &iMajor, &iMinor, &iPatch);
			ri.Printf(PRINT_ALL, "FreeType %d.%d.%d initialized\n", iMajor, iMinor, iPatch);
		}
		else
		{
			g_FTLibrary = NULL;
			ri.Printf(PRINT_WARNING, "FT_Init_FreeType failed, TTF/OTF fonts unavailable\n");
		}
	}
}

void Font_ShutdownFreeType(void)
{
	for (int i = 0; i < g_iNumFallbacks; i++)
	{
		if (g_FallbackFaces[i])
		{
			FT_Done_Face(g_FallbackFaces[i]);
			g_FallbackFaces[i] = NULL;
		}
		if (g_FallbackData[i])
		{
			ri.FS_FreeFile(g_FallbackData[i]);
			g_FallbackData[i] = NULL;
		}
	}
	g_iNumFallbacks = 0;
	g_bFallbacksLoaded = false;
	g_iTTFFonts = 0;
	g_iKnownFonts = -1;
	g_GSUBCache.clear();	// keyed by FT_Face pointers which are now gone
	g_TTFPendingUploads.clear();

	if (g_FTLibrary)
	{
		FT_Done_FreeType(g_FTLibrary);
		g_FTLibrary = NULL;
	}
}
#endif
