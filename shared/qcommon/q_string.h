#pragma once

#include "q_platform.h"

#if defined(__cplusplus)
extern "C" {
#endif

int Q_isprint( int c );
int Q_isascii( int c );	// not part of a codepage or UTF-8 character
int Q_isprintext( int c );
int Q_isgraph( int c );
int Q_islower( int c );
int Q_isupper( int c );
int Q_isalpha( int c );
qboolean Q_isanumber( const char *s );
qboolean Q_isintegral( float f );

// portable case insensitive compare
int Q_stricmp(const char *s1, const char *s2);
int	Q_strncmp(const char *s1, const char *s2, int n);
int	Q_stricmpn(const char *s1, const char *s2, int n);
char *Q_strlwr( char *s1 );
char *Q_strupr( char *s1 );
char *Q_strrchr( const char* string, int c );

// buffer size safe library replacements
void Q_strncpyz( char *dest, const char *src, int destsize );
void Q_strcat( char *dest, int size, const char *src );

const char *Q_stristr( const char *s, const char *find);

// strlen that discounts Quake color sequences
int Q_PrintStrlen( const char *string );
int Q_PrintStrLenTo(const char *str, int chars, char *color);

// removes color sequences from string
char *Q_CleanStr( char *string );
void Q_StripColor(char *text);
const char *Q_strchrs( const char *string, const char *search );

void Q_strstrip( char *string, const char *strip, const char *repl );

// UTF-8 text (anything that is not valid UTF-8 reads as single bytes)
unsigned int Q_UTF8_ReadCharFromString( const char *psText, int *piAdvanceCount );
int Q_UTF8_Encode( unsigned int uiCodepoint, char *psOutput );	// psOutput: at least 4 bytes, returns bytes written
int Q_UTF8_Strlen( const char *psText );	// length in characters, not bytes
qboolean Q_UTF8_IsContinuationByte( byte b );
int Q_UTF8_LengthFromLeadByte( byte b );	// bytes a character starting with b takes, 1 if none does
int Q_UTF8_PrevCharStart( const char *psText, int iPos );	// start of the character that ends at iPos
int Q_UTF8_CharStart( const char *psText, int iPos );	// start of the character that iPos is in
qboolean Q_UTF8_CharUnfinished( const char *psText, int iPos );	// the bytes before iPos are only part of a character
qboolean Q_UTF8_IsCodepageText( const char *psText, int iCodepage );	// several characters of a codepage rather than one of UTF-8
qboolean Q_UTF8_IsMultiByteText( const char *psText );	// has non-ASCII characters, all of them well-formed UTF-8

#if defined (_MSC_VER)
	// vsnprintf is ISO/IEC 9899:1999
	// abstracting this to make it portable
	int Q_vsnprintf( char *str, size_t size, const char *format, va_list args );
#else // not using MSVC
	#define Q_vsnprintf vsnprintf
#endif

#if defined(__cplusplus)
} // extern "C"
#endif
