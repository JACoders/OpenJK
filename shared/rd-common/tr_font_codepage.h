
// Text encodings for the renderers' tr_font.cpp: which text is UTF-8, and what the
// bytes of the Windows codepages stand for. Needs tr_font_ttf.h, tr_font_info.h and tr_font_sjis.h.

// Windows-1250 (central european: polish, hungarian, czech...) 0x80-0xFF as Unicode
static const unsigned short g_cp1250[128] =
{
	0x20AC,0x0081,0x201A,0x0083,0x201E,0x2026,0x2020,0x2021,0x0088,0x2030,0x0160,0x2039,0x015A,0x0164,0x017D,0x0179,
	0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x2122,0x0161,0x203A,0x015B,0x0165,0x017E,0x017A,
	0x00A0,0x02C7,0x02D8,0x0141,0x00A4,0x0104,0x00A6,0x00A7,0x00A8,0x00A9,0x015E,0x00AB,0x00AC,0x00AD,0x00AE,0x017B,
	0x00B0,0x00B1,0x02DB,0x0142,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x0105,0x015F,0x00BB,0x013D,0x02DD,0x013E,0x017C,
	0x0154,0x00C1,0x00C2,0x0102,0x00C4,0x0139,0x0106,0x00C7,0x010C,0x00C9,0x0118,0x00CB,0x011A,0x00CD,0x00CE,0x010E,
	0x0110,0x0143,0x0147,0x00D3,0x00D4,0x0150,0x00D6,0x00D7,0x0158,0x016E,0x00DA,0x0170,0x00DC,0x00DD,0x0162,0x00DF,
	0x0155,0x00E1,0x00E2,0x0103,0x00E4,0x013A,0x0107,0x00E7,0x010D,0x00E9,0x0119,0x00EB,0x011B,0x00ED,0x00EE,0x010F,
	0x0111,0x0144,0x0148,0x00F3,0x00F4,0x0151,0x00F6,0x00F7,0x0159,0x016F,0x00FA,0x0171,0x00FC,0x00FD,0x0163,0x02D9
};

// Windows-1252 (western european) 0x80-0x9F as Unicode; 0xA0-0xFF are the same in both
static const unsigned short g_cp1252[32] =
{
	0x20AC,0x0081,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0x008D,0x017D,0x008F,
	0x0090,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0x009D,0x017E,0x0178
};

// Windows-1251 (cyrillic) 0x80-0xBF as Unicode; 0xC0-0xFF are U+0410..U+044F
static const unsigned short g_cp1251[64] =
{
	0x0402,0x0403,0x201A,0x0453,0x201E,0x2026,0x2020,0x2021,0x20AC,0x2030,0x0409,0x2039,0x040A,0x040C,0x040B,0x040F,
	0x0452,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x0098,0x2122,0x0459,0x203A,0x045A,0x045C,0x045B,0x045F,
	0x00A0,0x040E,0x045E,0x0408,0x00A4,0x0490,0x00A6,0x00A7,0x0401,0x00A9,0x0404,0x00AB,0x00AC,0x00AD,0x00AE,0x0407,
	0x00B0,0x00B1,0x0406,0x0456,0x0491,0x00B5,0x00B6,0x00B7,0x0451,0x2116,0x0454,0x00BB,0x0458,0x0405,0x0455,0x0457
};

// Text that is not valid UTF-8 is in the single-byte codepage of the game's
// language: stock string files, old translations, chat from other clients.
// Characters are passed around as Unicode, so a raw high byte is translated
// here, on the way in...
//
static cvar_t *r_fontCodepage;

// Is there an outline font to draw Unicode characters with, a main one or a
// fallback? Without any, text stays what it always was in this game, one byte
// per character: UTF-8 could not be shown anyway, and names and decorations
// made of codepage symbols that happen to look like it keep their look.
//
#ifdef USE_FREETYPE
static int g_iTTFFonts = 0;

qboolean RE_Font_ReadsUTF8( void )
{
	if (!r_useFreeType || !r_useFreeType->integer)
	{
		return qfalse;
	}
	if (!g_bFallbacksLoaded)
	{
		Font_LoadFallbacks();
	}
	return (qboolean)(g_iTTFFonts > 0 || g_iNumFallbacks > 0);
}
#else
qboolean RE_Font_ReadsUTF8( void )
{
	return qfalse;
}
#endif

// the language the glyphs of the bitmap fonts are laid out for
static Language_e Font_GlyphLanguage( void )
{
	// Russian localisations that replace the base fonts rather than use the
	// engine's "russian" override name their language "Rus"
	//
	if (se_language && !Q_stricmpn( se_language->string, "rus", 3 ))
	{
		return eRussian;
	}
	return GetLanguageEnum();
}

// which codepage text is in: r_fontCodepage, or the game's language when it is 0
static Language_e Font_LegacyLanguage( void )
{
	switch ( r_fontCodepage ? r_fontCodepage->integer : 0 )
	{
		case 1250:	return ePolish;
		case 1251:	return eRussian;
		case 1252:	return eWestern;
		default:	return Font_GlyphLanguage();
	}
}

static bool Font_IsCodepagePair( const byte *psString )
{
	switch ( Font_LegacyLanguage() )
	{
		case eWestern:
		case ePolish:	return Q_UTF8_IsCodepagePair( (const char *)psString ) != qfalse;
		default:		return false;
	}
}

static unsigned int Font_LegacyByteToUnicode( unsigned int uiByte )
{
	if (uiByte < 0x80 || uiByte > 0xFF || !RE_Font_ReadsUTF8())
	{
		return uiByte;
	}
	switch ( Font_LegacyLanguage() )
	{
		case eRussian:	return (uiByte >= 0xC0) ? uiByte - 0xC0 + 0x0410 : g_cp1251[uiByte - 0x80];
		case ePolish:	return g_cp1250[uiByte - 0x80];
		case eWestern:	return (uiByte <= 0x9F) ? g_cp1252[uiByte - 0x80] : uiByte;
		case eJapanese:	return (uiByte >= 0xA1 && uiByte <= 0xDF) ? g_sjisHalfWidth[uiByte - 0xA1] : uiByte;
		default:		return uiByte;
	}
}

// ...and back again for the bitmap fonts, whose glyphs sit in codepage slots.
// Returns 0 for a character the codepage has no slot for.
//
static unsigned int Font_UnicodeToLegacyByte( unsigned int uiLetter, Language_e eLanguage )
{
	if (uiLetter < 0x80 || !RE_Font_ReadsUTF8())
	{
		return uiLetter;
	}
	switch ( eLanguage )
	{
		case eRussian:
			if (uiLetter >= 0x0410 && uiLetter <= 0x044F)
			{
				return uiLetter - 0x0410 + 0xC0;
			}
			for (int i = 0; i < 64; i++)
			{
				if (g_cp1251[i] == uiLetter) return 0x80 + i;
			}
			return 0;
		case ePolish:
			for (int i = 0; i < 128; i++)
			{
				if (g_cp1250[i] == uiLetter) return 0x80 + i;
			}
			return 0;
		case eWestern:
			for (int i = 0; i < 32; i++)
			{
				if (g_cp1252[i] == uiLetter) return 0x80 + i;
			}
			break;
		default:
			break;
	}
	return (uiLetter <= 0xFF) ? uiLetter : 0;
}

// Whether any font has this character. Two symbols of a codepage can pass for
// one UTF-8 character that does not exist, or that nobody could see: names like
// that were not meant as UTF-8 and stay what they are. Two bytes make at most
// U+07FF.
//
#ifdef USE_FREETYPE
static int g_iKnownFonts = -1;	// number of TTF fonts there were when iKnown was filled in

static bool Font_AnyHasCharacter( unsigned int uiLetter )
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
static bool Font_AnyHasCharacter( unsigned int uiLetter )
{
	return true;
}
#endif
