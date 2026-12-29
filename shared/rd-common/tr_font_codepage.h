#pragma once

// Text encodings for the renderers' tr_font.cpp, see tr_font_codepage.cpp.

#include "rd-common/tr_font_info.h"

extern cvar_t *r_fontCodepage;	// in tr_font.cpp

Language_e Font_GlyphLanguage( void );
Language_e Font_LegacyLanguage( void );
bool Font_IsCodepagePair( const byte *psString );
unsigned int Font_LegacyByteToUnicode( unsigned int uiByte );
unsigned int Font_UnicodeToLegacyByte( unsigned int uiLetter, Language_e eLanguage );
