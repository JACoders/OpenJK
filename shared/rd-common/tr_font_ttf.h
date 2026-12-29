
// TTF/OTF fonts for the renderers' tr_font.cpp: loading of the fallback fonts, the
// glyph atlas upload queue and font names with a size. Included at the top of it.

// the cvars are in tr_font.cpp
extern cvar_t *r_fontCodepage;

#ifdef USE_FREETYPE
extern cvar_t *r_useFreeType;
extern cvar_t *r_fontFallbacks;
extern cvar_t *r_fontProfile;

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_COLOR_H
#include FT_TRUETYPE_TABLES_H	// FT_Load_Sfnt_Table (GSUB, for emoji ZWJ ligatures)

#include <vector>
#include <unordered_map>
#include <algorithm>	// std::stable_sort (GSUB ligature ordering)

static FT_Library g_FTLibrary = NULL;

// ---- r_fontProfile: counters and timings, printed (and reset) by "fontlist" ----
//
#include <chrono>

static struct fontStats_t
{
	unsigned int	draws, quads, pageSwitches;
	unsigned int	rasterized, colorLayers, uploads;
	unsigned int	uploadKB;
	double			drawMs, rasterMs, uploadMs;
} g_fontStats;

static inline double Font_ProfileClock(void)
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
// Comma/space/semicolon separated file names, eg "notoemoji" (a semicolon ends
// a console command unless the list is quoted).
//
#define FONT_MAX_FALLBACKS	8

static FT_Face	g_FallbackFaces[FONT_MAX_FALLBACKS];
static byte* g_FallbackData[FONT_MAX_FALLBACKS];
static int		g_iNumFallbacks = 0;
static bool		g_bFallbacksLoaded = false;

static void Font_LoadFallbacks(void)
{
	char	sList[MAX_STRING_CHARS];
	char* psName;

	g_bFallbacksLoaded = true;

	if (!g_FTLibrary || !r_fontFallbacks || !r_fontFallbacks->string[0])
	{
		return;
	}

	Q_strncpyz(sList, r_fontFallbacks->string, sizeof(sList));

	for (psName = strtok(sList, "; ,"); psName && g_iNumFallbacks < FONT_MAX_FALLBACKS; psName = strtok(NULL, "; ,"))
	{
		char		sPath[MAX_QPATH];
		int			iLen = -1;
		const char* psExtensions[] = { "ttf", "otf" };
		void* pvBuff;

		for (size_t i = 0; i < ARRAY_LEN(psExtensions); i++)
		{
			Com_sprintf(sPath, sizeof(sPath), "fonts/%s.%s", psName, psExtensions[i]);
			iLen = ri.FS_ReadFile(sPath, NULL);
			if (iLen > 0)
			{
				break;
			}
		}

		if (iLen <= 0)
		{
			ri.Printf(PRINT_DEVELOPER, "r_fontFallbacks: fonts/%s.ttf|otf not found\n", psName);
			continue;
		}

		ri.FS_ReadFile(sPath, &pvBuff);
		g_FallbackData[g_iNumFallbacks] = (byte*)pvBuff;	// FreeType reads from it for as long as the font is in use

		if (FT_New_Memory_Face(g_FTLibrary, g_FallbackData[g_iNumFallbacks], iLen, 0, &g_FallbackFaces[g_iNumFallbacks]) != 0)
		{
			ri.Printf(PRINT_WARNING, "r_fontFallbacks: FT_New_Memory_Face failed on %s\n", sPath);
			ri.FS_FreeFile(pvBuff);
			g_FallbackData[g_iNumFallbacks] = NULL;
			continue;
		}

		ri.Printf(PRINT_ALL, "Fallback font %d: %s\n", g_iNumFallbacks, sPath);
		g_iNumFallbacks++;
	}
}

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

static void TTF_FlushUploads(void)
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

#endif // USE_FREETYPE

#define TTF_DEFAULT_POINTSIZE	16

// font name may carry an "@NN" point size suffix, eg "myfont@24"...
// Needed without FreeType as well: cgame and ui always register sized names.
//
static void Font_SplitSizedName(const char* psName, char* psBaseName, int iBaseNameSize, int* piPointSize)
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
