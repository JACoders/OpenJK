#include "q_string.h"

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "q_color.h"

int Q_isprint( int c )
{
	if ( c >= 0x20 && c <= 0x7E )
		return ( 1 );
	return ( 0 );
}

int Q_isascii( int c )
{
	return ( ( c & 0x80 ) == 0 );
}

int Q_isprintext( int c )
{
	if ( c >= 0x20 && c <= 0x7E )
		return (1);
	if ( c >= 0x80 && c <= 0xFE )
		return (1);
	return (0);
}

int Q_isgraph( int c )
{
	if ( c >= 0x21 && c <= 0x7E )
		return (1);
	if ( c >= 0x80 && c <= 0xFE )
		return (1);
	return (0);
}

int Q_islower( int c )
{
	if (c >= 'a' && c <= 'z')
		return ( 1 );
	return ( 0 );
}

int Q_isupper( int c )
{
	if (c >= 'A' && c <= 'Z')
		return ( 1 );
	return ( 0 );
}

int Q_isalpha( int c )
{
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
		return ( 1 );
	return ( 0 );
}

qboolean Q_isanumber( const char *s )
{
	char *p;
	double ret;

	if( *s == '\0' )
		return qfalse;

	ret = strtod( s, &p );

	if ( ret == HUGE_VAL || errno == ERANGE )
		return qfalse;

	return (qboolean)(*p == '\0');
}

qboolean Q_isintegral( float f )
{
	return (qboolean)( (int)f == f );
}

char* Q_strrchr( const char* string, int c )
{
	char cc = c;
	char *s;
	char *sp=(char *)0;

	s = (char*)string;

	while (*s)
	{
		if (*s == cc)
			sp = s;
		s++;
	}
	if (cc == 0)
		sp = s;

	return sp;
}

/*
=============
Q_strncpyz

Safe strncpy that ensures a trailing zero
=============
*/
void Q_strncpyz( char *dest, const char *src, int destsize ) {
	assert(src);
	assert(dest);
	assert(destsize);

	strncpy( dest, src, destsize-1 );
	dest[destsize-1] = 0;
}

int Q_stricmpn (const char *s1, const char *s2, int n) {
	int		c1, c2;

	if ( s1 == NULL ) {
		if ( s2 == NULL )
			return 0;
		else
			return -1;
	}
	else if ( s2==NULL )
		return 1;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if (!n--) {
			return 0;		// strings are equal until end point
		}

		if (c1 != c2) {
			if (c1 >= 'a' && c1 <= 'z') {
				c1 -= ('a' - 'A');
			}
			if (c2 >= 'a' && c2 <= 'z') {
				c2 -= ('a' - 'A');
			}
			if (c1 != c2) {
				return c1 < c2 ? -1 : 1;
			}
		}
	} while (c1);

	return 0;		// strings are equal
}

int Q_stricmp (const char *s1, const char *s2) {
	return (s1 && s2) ? Q_stricmpn (s1, s2, 99999) : -1;
}

int Q_strncmp (const char *s1, const char *s2, int n) {
	int		c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if (!n--) {
			return 0;		// strings are equal until end point
		}

		if (c1 != c2) {
			return c1 < c2 ? -1 : 1;
		}
	} while (c1);

	return 0;		// strings are equal
}

char *Q_strlwr( char *s1 ) {
	char	*s;

	s = s1;
	while ( *s ) {
		*s = tolower(*s);
		s++;
	}
	return s1;
}

char *Q_strupr( char *s1 ) {
	char	*s;

	s = s1;
	while ( *s ) {
		*s = toupper(*s);
		s++;
	}
	return s1;
}

// never goes past bounds or leaves without a terminating 0
void Q_strcat( char *dest, int size, const char *src ) {
	int		l1;

	l1 = strlen( dest );
	if ( l1 >= size ) {
		//Com_Error( ERR_FATAL, "Q_strcat: already overflowed" );
		return;
	}
	if ( strlen(src)+1 > (size_t)(size - l1))
	{	//do the error here instead of in Q_strncpyz to get a meaningful msg
		//Com_Error(ERR_FATAL,"Q_strcat: cannot append \"%s\" to \"%s\"", src, dest);
		return;
	}
	Q_strncpyz( dest + l1, src, size - l1 );
}

/*
* Find the first occurrence of find in s.
*/
const char *Q_stristr( const char *s, const char *find )
{
	char c, sc;
	size_t len;

	if ((c = *find++) != 0)
	{
		if (c >= 'a' && c <= 'z')
		{
			c -= ('a' - 'A');
		}
		len = strlen(find);
		do
		{
			do
			{
				if ((sc = *s++) == 0)
					return NULL;
				if (sc >= 'a' && sc <= 'z')
				{
					sc -= ('a' - 'A');
				}
			} while (sc != c);
		} while (Q_stricmpn(s, find, len) != 0);
		s--;
	}
	return s;
}

int Q_PrintStrlen( const char *string ) {
	int			len;
	const char	*p;

	if( !string ) {
		return 0;
	}

	len = 0;
	p = string;
	while( *p ) {
		if( Q_IsColorString( p ) ) {
			p += 2;
			continue;
		}
		p++;
		len++;
	}

	return len;
}

int Q_PrintStrLenTo(const char *str, int chars, char *color) {
	int		offset = 0;
	char	lastColor = 0;
	int		i;

	for (i = 0; i < chars && str[i]; i++) {
		if (Q_IsColorString(&str[i])) {
			i++;
			lastColor = str[i];
		} else {
			offset++;
		}
	}

	if (color) {
		*color = lastColor;
	}

	return offset;
}


char *Q_CleanStr( char *string ) {
	char*	d;
	char*	s;
	int		c;

	s = string;
	d = string;
	while ((c = *s) != 0 ) {
		if ( Q_IsColorString( s ) ) {
			s++;
		}
		else if ( c >= 0x20 && c <= 0x7E ) {
			*d++ = c;
		}
		s++;
	}
	*d = '\0';

	return string;
}

/*
==================
Q_StripColor

Strips coloured strings in-place using multiple passes: "fgs^^56fds" -> "fgs^6fds" -> "fgsfds"

This function modifies INPUT (is mutable)

(Also strips ^8 and ^9)
==================
*/
void Q_StripColor(char *text)
{
	qboolean doPass = qtrue;
	char *read;
	char *write;

	while ( doPass )
	{
		doPass = qfalse;
		read = write = text;
		while ( *read )
		{
			if ( Q_IsColorStringExt(read) )
			{
				doPass = qtrue;
				read += 2;
			}
			else
			{
				// Avoid writing the same data over itself
				if (write != read)
				{
					*write = *read;
				}
				write++;
				read++;
			}
		}
		if ( write < read )
		{
			// Add trailing NUL byte if string has shortened
			*write = '\0';
		}
	}
}

/*
Q_strstrip

Description:	Replace strip[x] in string with repl[x] or remove characters entirely
Mutates:		string
Return:			--

Examples:		Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", "123" );	// "Bo1b is h2airy33"
Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", "12" );	// "Bo1b is h2airy"
Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", NULL );	// "Bob is hairy"
*/

void Q_strstrip( char *string, const char *strip, const char *repl )
{
	char		*out=string, *p=string, c;
	const char	*s=strip;
	int			replaceLen = repl?strlen( repl ):0, offset=0;
	qboolean	recordChar = qtrue;

	while ( (c = *p++) != '\0' )
	{
		recordChar = qtrue;
		for ( s=strip; *s; s++ )
		{
			offset = s-strip;
			if ( c == *s )
			{
				if ( !repl || offset >= replaceLen )
					recordChar = qfalse;
				else
					c = repl[offset];
				break;
			}
		}
		if ( recordChar )
			*out++ = c;
	}
	*out = '\0';
}

/*
Q_strchrs

Description:	Find any characters in a string. Think of it as a shorthand strchr loop.
Mutates:		--
Return:			first instance of any characters found
otherwise NULL
*/

const char *Q_strchrs( const char *string, const char *search )
{
	const char *p = string, *s = search;

	while ( *p != '\0' )
	{
		for ( s=search; *s; s++ )
		{
			if ( *p == *s )
				return p;
		}
		p++;
	}

	return NULL;
}

#if defined(_MSC_VER)
/*
=============
Q_vsnprintf

Special wrapper function for Microsoft's broken _vsnprintf() function.
MinGW comes with its own snprintf() which is not broken.
=============
*/

int Q_vsnprintf(char *str, size_t size, const char *format, va_list ap)
{
	int retval;

	retval = _vsnprintf(str, size, format, ap);

	if(retval < 0 || retval == size)
	{
		// Microsoft doesn't adhere to the C99 standard of vsnprintf,
		// which states that the return value must be the number of
		// bytes written if the output string had sufficient length.
		//
		// Obviously we cannot determine that value from Microsoft's
		// implementation, so we have no choice but to return size.

		str[size - 1] = '\0';
		return size;
	}

	return retval;
}
#endif

// The decoder is intentionally forgiving: any invalid/truncated sequence
// is returned as a single raw byte with advance=1. This keeps backwards
// compatibility: legacy SBCS strings won't break rendering, they
// are simply processed byte-by-byte as before.
unsigned int Q_UTF8_ReadCharFromString(const char* psText, int* piAdvanceCount)
{
	const byte* s = (const byte*)psText;
	const byte b0 = s[0];
	unsigned int uiCodepoint;
	int iLen, i;

	*piAdvanceCount = 1;

	if (b0 < 0x80)	// plain ASCII, most common case
	{
		return b0;
	}

	if ((b0 & 0xE0) == 0xC0) { uiCodepoint = b0 & 0x1F; iLen = 2; }
	else if ((b0 & 0xF0) == 0xE0) { uiCodepoint = b0 & 0x0F; iLen = 3; }
	else if ((b0 & 0xF8) == 0xF0) { uiCodepoint = b0 & 0x07; iLen = 4; }
	else
	{
		return b0;	// invalid lead byte -> raw byte (legacy string)
	}

	for (i = 1; i < iLen; i++)
	{
		if ((s[i] & 0xC0) != 0x80)
		{
			return b0;	// truncated sequence -> raw byte
		}
		uiCodepoint = (uiCodepoint << 6) | (s[i] & 0x3F);
	}

	// reject overlong encodings, surrogates and out-of-range codepoints
	if ((iLen == 2 && uiCodepoint < 0x80) ||
		(iLen == 3 && uiCodepoint < 0x800) ||
		(iLen == 4 && uiCodepoint < 0x10000) ||
		(uiCodepoint > 0x10FFFF) ||
		(uiCodepoint >= 0xD800 && uiCodepoint <= 0xDFFF))
	{
		return b0;
	}

	*piAdvanceCount = iLen;
	return uiCodepoint;
}

qboolean Q_UTF8_IsContinuationByte(byte b)
{
	return (qboolean)((b & 0xC0) == 0x80);
}

int Q_UTF8_LengthFromLeadByte(byte b)
{
	if (b >= 0xF0 && b <= 0xF4) return 4;
	if (b >= 0xE0 && b <= 0xEF) return 3;
	if (b >= 0xC2 && b <= 0xDF) return 2;
	return 1;
}

int Q_UTF8_Encode(unsigned int uiCodepoint, char* psOutput)
{
	byte* out = (byte*)psOutput;

	if (uiCodepoint > 0x10FFFF || (uiCodepoint >= 0xD800 && uiCodepoint <= 0xDFFF))
	{
		uiCodepoint = 0xFFFD;	// not encodable: replacement character
	}

	if (uiCodepoint < 0x80)
	{
		out[0] = (byte)uiCodepoint;
		return 1;
	}
	if (uiCodepoint < 0x800)
	{
		out[0] = (byte)(0xC0 | (uiCodepoint >> 6));
		out[1] = (byte)(0x80 | (uiCodepoint & 0x3F));
		return 2;
	}
	if (uiCodepoint < 0x10000)
	{
		out[0] = (byte)(0xE0 | (uiCodepoint >> 12));
		out[1] = (byte)(0x80 | ((uiCodepoint >> 6) & 0x3F));
		out[2] = (byte)(0x80 | (uiCodepoint & 0x3F));
		return 3;
	}
	out[0] = (byte)(0xF0 | (uiCodepoint >> 18));
	out[1] = (byte)(0x80 | ((uiCodepoint >> 12) & 0x3F));
	out[2] = (byte)(0x80 | ((uiCodepoint >> 6) & 0x3F));
	out[3] = (byte)(0x80 | (uiCodepoint & 0x3F));
	return 4;
}

int Q_UTF8_Strlen(const char* psText)
{
	int iChars = 0;
	int iAdvance;

	while (*psText)
	{
		Q_UTF8_ReadCharFromString(psText, &iAdvance);
		psText += iAdvance;
		iChars++;
	}
	return iChars;
}

// Start of the character that ends at iPos: 1 byte back, or the whole sequence
// when those bytes are one. (codepage letters can look like continuation bytes,
// so stepping back over those alone would swallow the letter before as well)
int Q_UTF8_PrevCharStart(const char* psText, int iPos)
{
	int iLen, iAdvance;

	for (iLen = 2; iLen <= 4 && iLen <= iPos; iLen++)
	{
		Q_UTF8_ReadCharFromString(psText + iPos - iLen, &iAdvance);
		if (iAdvance == iLen)
		{
			return iPos - iLen;
		}
	}
	return (iPos > 0) ? iPos - 1 : 0;
}

// Start of the character that iPos is in: iPos itself, unless that is inside a sequence
int Q_UTF8_CharStart(const char* psText, int iPos)
{
	int iBack, iAdvance;

	for (iBack = 1; iBack <= 3 && iBack <= iPos; iBack++)
	{
		Q_UTF8_ReadCharFromString(psText + iPos - iBack, &iAdvance);
		if (iAdvance > iBack)
		{
			return iPos - iBack;
		}
	}
	return iPos;
}

// true if the bytes before iPos are the start of a multi-byte character that
// still lacks some of its continuation bytes (text arrives one byte at a time)
qboolean Q_UTF8_CharUnfinished(const char* psText, int iPos)
{
	int iHave = 1, iNeed;

	while (iHave < 4 && iPos - iHave > 0 && Q_UTF8_IsContinuationByte((byte)psText[iPos - iHave]))
	{
		iHave++;
	}
	if (iPos - iHave < 0)
	{
		return qfalse;
	}
	switch ((byte)psText[iPos - iHave] >> 4)
	{
	case 0xC: case 0xD:	iNeed = 2; break;
	case 0xE:			iNeed = 3; break;
	case 0xF:			iNeed = 4; break;
	default:			return qfalse;
	}
	return (qboolean)(iHave < iNeed);
}

// In Windows-1252 and Windows-1250, a capital or sharp s followed by
// a symbol passes for one UTF-8 character: the end of a quoted word (E-acute and
// a guillemet are C9 BB, U+027B), or "sharp s, squared".
static qboolean Q_UTF8_IsLetterAndSymbol( byte b0, byte b1 )
{
	const qboolean bGuillemet = (qboolean)(b1 == 0xAB || b1 == 0xBB);
	const qboolean bQuote = (qboolean)(b1 == 0x93 || b1 == 0x94);
	const qboolean bSymbol = (qboolean)(b1 == 0xAE || b1 == 0xB0 || b1 == 0xB2 || b1 == 0xB3);	// (R), degree, squared, cubed
	const qboolean bAny = (qboolean)(bGuillemet || bQuote || bSymbol || b1 == 0x85);	// 85: ellipsis

	switch (b0)
	{
		case 0xC8:				// E grave
		case 0xCB:				// E diaeresis
		case 0xDC:				// U diaeresis
		case 0xDF:	return bAny;		// sharp s
		case 0xC9:	return (qboolean)(bAny && !bQuote);	// E acute (not the african letters U+0253, U+0254)
		case 0xCA:	return (qboolean)(b1 == 0xAB || b1 == 0x85);	// E circumflex (not the okina, nor small raised letters)
		case 0xCD:	return (qboolean)(bGuillemet || bSymbol);	// I acute
		case 0xD4:	return (qboolean)(bQuote || b1 == 0xAB || b1 == 0xAE || b1 == 0x85);	// O circumflex (not Armenian)
		case 0xD6:	return (qboolean)(bQuote || bGuillemet || b1 == 0xAE);	// O diaeresis (not Armenian, Hebrew vowels)
		case 0xCC:				// I grave
		case 0xD3:				// O acute
		case 0xD9:				// U grave
		case 0xDB:				// U circumflex
		case 0xDD:	return bGuillemet;	// Y acute
		case 0xDA:	return (qboolean)(b1 == 0xBB);	// U acute (not the Pashto gaf)
		default:	return qfalse;		// the rest are letters of living languages
	}
}

// Windows-1250: two Polish, Czech or Slovak letters, or three
static qboolean Q_UTF8_Is1250Letters( byte b0, byte b1, byte b2 )
{
	switch (b0)
	{
		case 0xC5:				// L acute, O circumflex, U ring: Z caron
		case 0xD4:
		case 0xD9:	return (qboolean)(b1 == 0x8E);
		case 0xC9:				// E acute, Y acute: S or Z caron
		case 0xDD:	return (qboolean)(b1 == 0x8A || b1 == 0x8E);
		case 0xCC:				// E caron, I acute: S, T or Z caron
		case 0xCD:	return (qboolean)(b1 == 0x8A || b1 == 0x8D || b1 == 0x8E);
		case 0xDA:	return (qboolean)(b1 == 0x8A || b1 == 0x8E || b1 == 0x9A || b1 == 0x9E);	// U acute: S or Z caron, also small ones
		case 0xCA:	return (qboolean)(b1 == 0x8C || b1 == 0x8F || b1 == 0xA3 || b1 == 0xAF);	// E ogonek: S or Z acute, L stroke, Z dot
		case 0xD3:	return (qboolean)(b1 == 0x8F || b1 == 0xA3 || b1 == 0xAF);	// O acute: Z acute, L stroke, Z dot
		case 0xE1:				// a acute, e acute: s and t caron
		case 0xE9:	return (qboolean)(b1 == 0x9A && b2 == 0x9D);
		case 0xEC:	return (qboolean)((b1 == 0x9A && b2 == 0x9D) || (b1 == 0x9E && b2 == 0x9A));	// e caron: s and t caron, z and s caron
		case 0xEA:	return (qboolean)((b1 == 0xBF && b2 == 0xB9) || (b1 == 0x9F && b2 == 0xB3));	// e ogonek: z dot and a ogonek, z acute and l stroke
		default:	return qfalse;
	}
}

// Windows-1251: a Russian or Ukrainian word whose second letter is io or i
static qboolean Q_UTF8_Is1251Letters( byte b0, byte b1, byte b2 )
{
	const qboolean bIo = (qboolean)(b1 == 0xA8 || b1 == 0xB8);
	const qboolean bI = (qboolean)(b1 == 0xB2 || b1 == 0xB3);

	switch (b0)
	{
		case 0xC2:				// ve
		case 0xC6:				// zhe
		case 0xC7:				// ze
		case 0xCA:				// ka
		case 0xCB:				// el
		case 0xCC:				// em
		case 0xCD:				// en
		case 0xCF:				// pe
		case 0xD1:				// es
		case 0xD2:	return (qboolean)(bIo || bI);	// te
		case 0xC5:	return bIo;	// ie (not Lithuanian)
		case 0xC4:				// de (not Vietnamese)
		case 0xD4:				// ef
		case 0xD6:				// tse
		case 0xD7:	return bI;	// che (not Hebrew)
		case 0xE4:	return (qboolean)((b1 == 0xB3 && (b2 == 0xBA || b2 == 0xBF)) || (b1 == 0x92 && b2 == 0xBA));	// de: i and ye or yi, apostrophe and ye
		case 0xE7:	return (qboolean)(b1 == 0x92 && b2 == 0xBA);	// ze: apostrophe and ye
		default:	return qfalse;	// ghe, er and the rest: letters of living languages
	}
}

// Text in a single-byte codepage can pass for UTF-8: O-acute and L-stroke of
// Windows-1250, as in the Polish for "half", are D3 A3, U+04E3. True if psText
// starts with characters of iCodepage (1250, 1251 or 1252, or 0 for any of them)
// that often go together, and the UTF-8 character is one that is hardly ever
// written. This only goes by the bytes of that one character, as text is also
// drawn and measured in pieces.
qboolean Q_UTF8_IsCodepageText( const char *psText, int iCodepage )
{
	const byte b0 = (byte)psText[0];
	const byte b1 = b0 ? (byte)psText[1] : 0;
	const byte b2 = b1 ? (byte)psText[2] : 0;

	if (b0 == 0xF1 || (b0 == 0xF0 && b1 == 0xB3))
	{
		return qtrue;	// U+33000 to U+7FFFF: not in use
	}
	if (iCodepage != 1251 && Q_UTF8_IsLetterAndSymbol( b0, b1 ))
	{
		return qtrue;
	}
	return (qboolean)(((!iCodepage || iCodepage == 1250) && Q_UTF8_Is1250Letters( b0, b1, b2 ))
		|| ((!iCodepage || iCodepage == 1251) && Q_UTF8_Is1251Letters( b0, b1, b2 )));
}

// true if the text has non-ASCII characters and they are all well-formed UTF-8
qboolean Q_UTF8_IsMultiByteText( const char *psText )
{
	qboolean bMultiByte = qfalse;

	while (*psText)
	{
		int iAdvance;
		Q_UTF8_ReadCharFromString( psText, &iAdvance );
		if ((byte)*psText >= 0x80)
		{
			if (iAdvance == 1)
			{
				return qfalse;	// a codepage byte
			}
			bMultiByte = qtrue;
		}
		psText += iAdvance;
	}
	return bMultiByte;
}
