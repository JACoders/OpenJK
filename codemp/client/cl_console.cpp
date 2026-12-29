/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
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

// console.c

#include "client.h"
#include "cl_cgameapi.h"
#include "qcommon/stringed_ingame.h"
#include "qcommon/game_version.h"
#include "qcommon/q_version.h"


int g_console_field_width = 78;

console_t	con;

cvar_t		*con_conspeed;
cvar_t		*con_notifytime;
cvar_t		*con_opacity; // background alpha multiplier
cvar_t		*con_autoclear;
cvar_t		*con_height;
cvar_t		*con_scale;
cvar_t		*con_timestamps;
cvar_t		*con_useFont;

#define	DEFAULT_CONSOLE_WIDTH	78

#define CON_BLANK_CHAR			' '
#define CON_SCROLL_L_CHAR		'$'
#define CON_SCROLL_R_CHAR		'$'
#define CON_TIMESTAMP_LEN		11 // "[13:37:00] "
#define CON_MIN_WIDTH			20


static const conChar_t CON_WRAP = { { ColorIndex(COLOR_GREY), '\\' } };
static const conChar_t CON_BLANK = { { ColorIndex(COLOR_WHITE), CON_BLANK_CHAR } };

vec4_t	console_color = {0.509f, 0.609f, 0.847f, 1.0f};

/*
================
Con_ToggleConsole_f
================
*/
void Con_ToggleConsole_f (void) {
	// closing a full screen console restarts the demo loop
	if ( cls.state == CA_DISCONNECTED && Key_GetCatcher( ) == KEYCATCH_CONSOLE ) {
		CL_StartDemoLoop();
		return;
	}

	if( con_autoclear->integer )
		Field_Clear( &g_consoleField );
	g_consoleField.widthInChars = g_console_field_width;

	Con_ClearNotify ();
	Key_SetCatcher( Key_GetCatcher( ) ^ KEYCATCH_CONSOLE );
}

/*
===================
Con_ToggleMenu_f
===================
*/
void Con_ToggleMenu_f( void ) {
	CL_KeyEvent( A_ESCAPE, qtrue, Sys_Milliseconds() );
	CL_KeyEvent( A_ESCAPE, qfalse, Sys_Milliseconds() );
}

/*
================
Con_MessageMode_f
================
*/
void Con_MessageMode_f (void) {	//yell
	chat_playerNum = -1;
	chat_team = qfalse;
	Field_Clear( &chatField );
	chatField.widthInChars = 30;

	Key_SetCatcher( Key_GetCatcher( ) ^ KEYCATCH_MESSAGE );
}

/*
================
Con_MessageMode2_f
================
*/
void Con_MessageMode2_f (void) {	//team chat
	chat_playerNum = -1;
	chat_team = qtrue;
	Field_Clear( &chatField );
	chatField.widthInChars = 25;
	Key_SetCatcher( Key_GetCatcher( ) ^ KEYCATCH_MESSAGE );
}

/*
================
Con_MessageMode3_f
================
*/
void Con_MessageMode3_f (void)
{		//target chat
	if (!cls.cgameStarted)
	{
		assert(!"null cgvm");
		return;
	}

	chat_playerNum = CGVM_CrosshairPlayer();
	if ( chat_playerNum < 0 || chat_playerNum >= MAX_CLIENTS ) {
		chat_playerNum = -1;
		return;
	}
	chat_team = qfalse;
	Field_Clear( &chatField );
	chatField.widthInChars = 30;
	Key_SetCatcher( Key_GetCatcher( ) ^ KEYCATCH_MESSAGE );
}

/*
================
Con_MessageMode4_f
================
*/
void Con_MessageMode4_f (void)
{	//attacker
	if (!cls.cgameStarted)
	{
		assert(!"null cgvm");
		return;
	}

	chat_playerNum = CGVM_LastAttacker();
	if ( chat_playerNum < 0 || chat_playerNum >= MAX_CLIENTS ) {
		chat_playerNum = -1;
		return;
	}
	chat_team = qfalse;
	Field_Clear( &chatField );
	chatField.widthInChars = 30;
	Key_SetCatcher( Key_GetCatcher( ) ^ KEYCATCH_MESSAGE );
}

/*
================
Con_Clear_f
================
*/
void Con_Clear_f (void) {
	int		i;

	for ( i = 0 ; i < CON_TEXTSIZE ; i++ ) {
		con.text[i] = CON_BLANK;
	}

	Con_Bottom();		// go to end
}


/*
================
Con_Dump_f

Save the console contents out to a file
================
*/
void Con_Dump_f (void)
{
	char			filename[MAX_QPATH];
	qboolean		empty;
	int				l, i, j;
	int				line;
	int				lineLen;
	fileHandle_t	f;
#ifdef WIN32
	char			buffer[CON_TIMESTAMP_LEN + MAXPRINTMSG + 2];
#else
	char			buffer[CON_TIMESTAMP_LEN + MAXPRINTMSG + 1];
#endif

	if (Cmd_Argc() != 2)
	{
		Com_Printf ("%s\n", SE_GetString("CON_TEXT_DUMP_USAGE"));
		return;
	}

	Q_strncpyz( filename, Cmd_Argv( 1 ), sizeof( filename ) );
	COM_DefaultExtension( filename, sizeof( filename ), ".txt" );

	if(!COM_CompareExtension(filename, ".txt"))
	{
		Com_Printf( "Con_Dump_f: Only the \".txt\" extension is supported by this command!\n" );
		return;
	}

	f = FS_FOpenFileWrite( filename );
	if (!f)
	{
		Com_Printf ("ERROR: couldn't open %s.\n", filename);
		return;
	}

	Com_Printf ("Dumped console text to %s.\n", filename );

	// skip empty lines
	for (l = 1, empty = qtrue ; l < con.totallines && empty ; l++)
	{
		line = ((con.current + l) % con.totallines) * con.rowwidth;

		for (j = CON_TIMESTAMP_LEN ; j < con.rowwidth - 1 ; j++)
			if (con.text[line + j].f.character != CON_BLANK_CHAR)
				empty = qfalse;
	}

	for ( ; l < con.totallines ; l++)
	{
		lineLen = 0;
		i = 0;

		// Print timestamp
		if (con_timestamps->integer) {
			line = ((con.current + l) % con.totallines) * con.rowwidth;

			for (i = 0; i < CON_TIMESTAMP_LEN; i++)
				buffer[i] = con.text[line + i].f.character;

			lineLen = CON_TIMESTAMP_LEN;
		}

		// Concatenate wrapped lines
		for ( ; l < con.totallines ; l++)
		{
			line = ((con.current + l) % con.totallines) * con.rowwidth;

			for (j = CON_TIMESTAMP_LEN; j < con.rowwidth - 1 && i < (int)sizeof(buffer) - 1; j++, i++) {
				buffer[i] = con.text[line + j].f.character;

				if (con.text[line + j].f.character != CON_BLANK_CHAR)
					lineLen = i + 1;
			}

			if (i == sizeof(buffer) - 1)
				break;

			if (con.text[line + j].compare != CON_WRAP.compare)
				break;
		}

#ifdef WIN32 // I really don't like this inconsistency, but OpenJK has been doing this since April 2013
		buffer[lineLen] = '\r';
		buffer[lineLen+1] = '\n';
		FS_Write(buffer, lineLen + 2, f);
#else
		buffer[lineLen] = '\n';
		FS_Write(buffer, lineLen + 1, f);
#endif
	}

	FS_FCloseFile( f );
}


/*
================
Con_ClearNotify
================
*/
void Con_ClearNotify( void ) {
	int		i;

	for ( i = 0 ; i < NUM_CON_TIMES ; i++ ) {
		con.times[i] = 0;
	}
}

/*
================
Con_Initialize

Initialize console for the first time.
================
*/
void Con_Initialize(void)
{
	int	i;

	VectorCopy4(colorWhite, con.color);
	con.charWidth = SMALLCHAR_WIDTH;
	con.charHeight = SMALLCHAR_HEIGHT;
	con.linewidth = DEFAULT_CONSOLE_WIDTH;
	con.rowwidth = CON_TIMESTAMP_LEN + con.linewidth + 1;
	con.totallines = CON_TEXTSIZE / con.rowwidth;
	con.current = con.totallines - 1;
	con.display = con.current;
	con.xadjust = 1.0f;
	con.yadjust = 1.0f;
	con.fontAspect = 1.0f;
	for(i=0; i<CON_TEXTSIZE; i++)
	{
		con.text[i] = CON_BLANK;
	}

	con.initialized = qtrue;
}



/*
================
Con_Resize

Reformat the buffer for new row width
================
*/
static void Con_Resize(int rowwidth)
{
	static conChar_t tbuf[CON_TEXTSIZE];
	int		i, j;
	int		oldrowwidth;
	int		oldtotallines;

	oldrowwidth = con.rowwidth;
	oldtotallines = con.totallines;

	con.rowwidth = rowwidth;
	con.totallines = CON_TEXTSIZE / rowwidth;

	Com_Memcpy (tbuf, con.text, sizeof(tbuf));
	for(i=0; i<CON_TEXTSIZE; i++)
		con.text[i] = CON_BLANK;

	int oi = 0;
	int ni = 0;

	while (oi < oldtotallines)
		{
			conChar_t	line[MAXPRINTMSG];
			conChar_t	timestamp[CON_TIMESTAMP_LEN];
			int		lineLen = 0;
			int		oldline = ((con.current + oi) % oldtotallines) * oldrowwidth;
			int		newline = (ni % con.totallines) * con.rowwidth;

			// Store timestamp
			for (i = 0; i < CON_TIMESTAMP_LEN; i++)
				timestamp[i] = tbuf[oldline + i];

			// Store whole line concatenating on CON_WRAP
			for (i = 0; oi < oldtotallines; oi++)
				{
					oldline = ((con.current + oi) % oldtotallines) * oldrowwidth;

					for (j = CON_TIMESTAMP_LEN; j < oldrowwidth - 1 && i < (int)ARRAY_LEN(line); j++, i++) {
						line[i] = tbuf[oldline + j];

						if (line[i].f.character != CON_BLANK_CHAR)
							lineLen = i + 1;
					}

					if (i == ARRAY_LEN(line))
						break;

					if (tbuf[oldline + j].compare != CON_WRAP.compare)
						break;
				}

			oi++;

			// Print stored line to a new text buffer
			for (i = 0; ; ni++) {
				newline = (ni % con.totallines) * con.rowwidth;

				// Print timestamp at the begining of each line
				for (j = 0; j < CON_TIMESTAMP_LEN; j++)
					con.text[newline + j] = timestamp[j];

				for (j = CON_TIMESTAMP_LEN; j < con.rowwidth - 1 && i < lineLen; j++, i++)
					con.text[newline + j] = line[i];

				if (i == lineLen) {
					// Erase remaining chars in case newline wrapped
					for (; j < con.rowwidth - 1; j++)
						con.text[newline + j] = CON_BLANK;

					ni++;
					break;
				}

				con.text[newline + j] = CON_WRAP;
			}
		}

	con.current = ni;

	// Erase con.current line for next CL_ConsolePrint
	int newline = (con.current % con.totallines) * con.rowwidth;
	for (j = 0; j < con.rowwidth; j++)
		con.text[newline + j] = CON_BLANK;

	Con_ClearNotify ();

	con.display = con.current;
}

/*
================
Con_CheckResize

If the line width has changed, reformat the buffer.
================
*/
void Con_CheckResize (void)
{
	int		charWidth, rowwidth, width;
	float	scale;

	assert(SMALLCHAR_HEIGHT >= SMALLCHAR_WIDTH);

	scale = ((con_scale->value > 0.0f) ? con_scale->value : 1.0f);
	charWidth = scale * SMALLCHAR_WIDTH;

	if (charWidth < 1) {
		charWidth = 1;
		scale = (float)charWidth / SMALLCHAR_WIDTH;
	}

	width = (cls.glconfig.vidWidth / charWidth) - 2;

	if (width < 20) {
		width = 20;
		charWidth = cls.glconfig.vidWidth / 22;
		scale = (float)charWidth / SMALLCHAR_WIDTH;
	}

	if (charWidth < 1) {
		Com_Error(ERR_FATAL, "Con_CheckResize: Window too small to draw a console");
	}

	rowwidth = width + 1 + (con_timestamps->integer ? 0 : CON_TIMESTAMP_LEN);

	con.charWidth = charWidth;
	con.charHeight = scale * SMALLCHAR_HEIGHT;
	con.linewidth = width;
	con.xadjust = ((float)SCREEN_WIDTH) / cls.glconfig.vidWidth;
	con.yadjust = ((float)SCREEN_HEIGHT) / cls.glconfig.vidHeight;
	con.fontAspect = con.xadjust / con.yadjust;
	g_consoleField.widthInChars = width - 1; // Command prompt

	if (con.rowwidth != rowwidth)
	{
		Con_Resize(rowwidth);
	}
}


/*
==================
Cmd_CompleteTxtName
==================
*/
void Cmd_CompleteTxtName( char *args, int argNum ) {
	if ( argNum == 2 )
		Field_CompleteFilename( "", "txt", qfalse, qtrue );
}

/*
================
Con_Init
================
*/
void Con_Init (void) {
	int		i;

	con_notifytime = Cvar_Get ("con_notifytime", "3", 0, "How many seconds notify messages should be shown before they fade away");
	con_conspeed = Cvar_Get ("scr_conspeed", "3", 0, "Console open/close speed");
	Cvar_CheckRange (con_conspeed, 1.0f, 100.0f, qfalse);

	con_opacity = Cvar_Get ("con_opacity", "1.0", CVAR_ARCHIVE_ND, "Opacity of console background");
	con_autoclear = Cvar_Get ("con_autoclear", "1", CVAR_ARCHIVE_ND, "Automatically clear console input on close");
	con_height = Cvar_Get ("con_height", "0.5", CVAR_ARCHIVE_ND);

	con_scale = Cvar_Get ("con_scale", "1", CVAR_ARCHIVE_ND, "Scale console font");
	con_timestamps = Cvar_Get ("con_timestamps", "0", CVAR_ARCHIVE_ND, "Display timestamps infront of console lines");
	con_useFont = Cvar_Get ("con_useFont", "1", CVAR_ARCHIVE_ND, "Console text: 0 = original character grid, 1 = grid plus fonts for characters it lacks, 2 = console font for everything");
	Cvar_Get ("con_fontName", "ocr_a", CVAR_ARCHIVE_ND|CVAR_LATCH, "Console font: name or name@size");

	Field_Clear( &g_consoleField );
	g_consoleField.widthInChars = g_console_field_width;
	for ( i = 0 ; i < COMMAND_HISTORY ; i++ ) {
		Field_Clear( &historyEditLines[i] );
		historyEditLines[i].widthInChars = g_console_field_width;
	}

	Cmd_AddCommand( "toggleconsole", Con_ToggleConsole_f, "Show/hide console" );
	Cmd_AddCommand( "togglemenu", Con_ToggleMenu_f, "Show/hide the menu" );
	Cmd_AddCommand( "messagemode", Con_MessageMode_f, "Global Chat" );
	Cmd_AddCommand( "messagemode2", Con_MessageMode2_f, "Team Chat" );
	Cmd_AddCommand( "messagemode3", Con_MessageMode3_f, "Private Chat with Target Player" );
	Cmd_AddCommand( "messagemode4", Con_MessageMode4_f, "Private Chat with Last Attacker" );
	Cmd_AddCommand( "clear", Con_Clear_f, "Clear console text" );
	Cmd_AddCommand( "condump", Con_Dump_f, "Dump console text to file" );
	Cmd_SetCommandCompletionFunc( "condump", Cmd_CompleteTxtName );

	//Initialize values on first print
	con.initialized = qfalse;
}

/*
================
Con_Shutdown
================
*/
void Con_Shutdown(void)
{
	Cmd_RemoveCommand("toggleconsole");
	Cmd_RemoveCommand("togglemenu");
	Cmd_RemoveCommand("messagemode");
	Cmd_RemoveCommand("messagemode2");
	Cmd_RemoveCommand("messagemode3");
	Cmd_RemoveCommand("messagemode4");
	Cmd_RemoveCommand("clear");
	Cmd_RemoveCommand("condump");
}

/*
===============
Con_Linefeed
===============
*/
static void Con_Linefeed (qboolean skipnotify)
{
	int		i;
	int		line = (con.current % con.totallines) * con.rowwidth;

	// print timestamp on the PREVIOUS line
	{
		time_t t = time( NULL );
		struct tm *tms = localtime( &t );
		char	timestamp[CON_TIMESTAMP_LEN + 1];
		const unsigned char color = ColorIndex(COLOR_GREY);

		Com_sprintf(timestamp, sizeof(timestamp), "[%02d:%02d:%02d] ",
			tms->tm_hour, tms->tm_min, tms->tm_sec);

		for ( i = 0; i < CON_TIMESTAMP_LEN; i++ ) {
			con.text[line + i].f = { color, timestamp[i] };
		}
	}

	// mark time for transparent overlay
	if (con.current >= 0)
		con.times[con.current % NUM_CON_TIMES] = skipnotify ? 0 : cls.realtime;

	con.x = 0;

	if (con.display == con.current)
		con.display++;
	con.current++;

	line = (con.current % con.totallines) * con.rowwidth;

	for ( i = 0; i < con.rowwidth; i++ )
		con.text[line + i] = CON_BLANK;
}

/*
================
CL_ConsolePrint

Handles cursor positioning, line wrapping, etc
All console printing must go through this in order to be logged to disk
If no console is visible, the text will appear at the top of the game window
================
*/
void CL_ConsolePrint( const char *txt) {
	int		y;
	char			c;
	unsigned char	color;
	qboolean skipnotify = qfalse;		// NERVE - SMF
	int prev;							// NERVE - SMF

	// TTimo - prefix for text that shows up in console but not in notify
	// backported from RTCW
	if ( !Q_strncmp( txt, "[skipnotify]", 12 ) ) {
		skipnotify = qtrue;
		txt += 12;
	}
	if ( txt[0] == '*' ) {
		skipnotify = qtrue;
		txt += 1;
	}

	// for some demos we don't want to ever show anything on the console
	if ( cl_noprint && cl_noprint->integer ) {
		return;
	}

	if (!con.initialized) {
		Con_Initialize();
	}

	color = ColorIndex(COLOR_WHITE);

	while ( (c = (unsigned char) *txt) != 0 ) {
		if ( Q_IsColorString( (unsigned char*) txt ) ) {
			color = ColorIndex( *(txt+1) );
			txt += 2;
			continue;
		}

		txt++;

		switch (c)
		{
		case '\n':
			Con_Linefeed (skipnotify);
			break;
		case '\r':
			con.x = 0;
			break;
		default:	// display character and advance
			y = con.current % con.totallines;

			if (con.x == con.rowwidth - CON_TIMESTAMP_LEN - 1) {
				con.text[y * con.rowwidth + CON_TIMESTAMP_LEN + con.x] = CON_WRAP;
				Con_Linefeed( skipnotify );
				y = con.current % con.totallines;
			}

			con.text[y * con.rowwidth + CON_TIMESTAMP_LEN + con.x].f = { color, c };
			con.x++;
			break;
		}
	}


	// mark time for transparent overlay

	if (con.current >= 0 )
	{
		// NERVE - SMF
		if ( skipnotify ) {
			prev = con.current % NUM_CON_TIMES - 1;
			if ( prev < 0 )
				prev = NUM_CON_TIMES - 1;
			con.times[prev] = 0;
		}
		else
		// -NERVE - SMF
			con.times[con.current % NUM_CON_TIMES] = cls.realtime;
	}
}


/*
==============================================================================

DRAWING

==============================================================================
*/

/*
================
Con_FontMode

How console text is drawn (con_useFont):
0 - the charset grid image only, as always
1 - the charset grid, plus the font system for the multi-byte UTF-8
    characters the grid has no glyphs for. With fonts/charsgrid_med.ttf
    installed the grid itself is drawn from that font: same cells and
    typeface, at the display's resolution
2 - everything in the console font (what asian languages always did)
================
*/
int Con_FontMode(void)
{
	if (re->Language_IsAsian() || con_useFont->integer >= 2)
	{
		return 2;
	}
	// without a TTF font there is nothing to add to the grid
	return (con_useFont->integer > 0 && CL_ReadsUTF8()) ? 1 : 0;
}

static qboolean Con_UseFontSystem(void)
{
	return (qboolean)(Con_FontMode() == 2);
}

// width in virtual units of text drawn with SCR_DrawFontString at that aspect,
// which is the same whatever r_aspectCorrectFonts is
float Con_FontStrWidth(const char *psText, int iFontIndex, float fScale, float fAspect)
{
	// large, as r_aspectCorrectFonts 2 rounds every character up to a whole unit
	float fWidth = re->ext.Font_StrLenPixels(psText, iFontIndex, fScale * 16.0f) / 16.0f;

	if (Cvar_VariableIntegerValue("r_aspectCorrectFonts"))
	{
		// the renderer's measuring has that correction in it: take it out again
		fWidth *= (float)(SCREEN_HEIGHT * cls.glconfig.vidWidth) / (float)(SCREEN_WIDTH * cls.glconfig.vidHeight);
	}
	return fWidth * fAspect;
}

// scale at which ten letters are as wide as ten cells of the charset grid
float Con_FontScale(int iFontIndex, float fCellWidth, float fAspect)
{
	const float fTenChars = Con_FontStrWidth("aaaaaaaaaa", iFontIndex, 1.0f, fAspect);

	return (fTenChars > 0.0f) ? fCellWidth * 10.0f / fTenChars : 1.0f;
}

static float Con_RowFontScale(int iFontIndex)
{
	return Con_FontScale(iFontIndex, con.charWidth * con.xadjust, con.fontAspect);
}

// A font's letters stand two of the 16 pixel rows of a cell lower than the
// ones in the charset grid image
#define GRID_FONT_RISE	( 2.0f / 16.0f )

// Text in a font among text from the charset grid image (con_useFont 1 without
// an outline version of the grid): the font is drawn as tall as the grid's
// cells, raised so that both stand on the same line, and its letters are
// stretched or squeezed to the width of a cell.
void Con_GridFontLayout(int iFontIndex, float fCellWidth, float fCellHeight, float *pfScale, float *pfAspect, float *pfRise)
{
	const float fHeight = (float)re->Font_HeightPixels(iFontIndex, 1.0f);

	*pfScale = (fHeight > 0.0f) ? fCellHeight / fHeight : 1.0f;
	*pfRise = fCellHeight * GRID_FONT_RISE;

	const float fTenChars = Con_FontStrWidth("aaaaaaaaaa", iFontIndex, *pfScale, 1.0f);
	*pfAspect = (fTenChars > 0.0f) ? fCellWidth * 10.0f / fTenChars : 1.0f;
}

// The charset grid has ASCII and Latin-1. A byte that stands for something else
// in the game's codepage (Cyrillic, Polish...) needs a font
qboolean Con_GridHasChar(byte ch)
{
	return (qboolean)(Q_isascii(ch) || CL_LegacyByteToUnicode(ch) == ch);
}

// Bytes of the character at the start of psText, iLen bytes long: a whole
// emoji sequence (family, flag, skin tone, keycap) when the font draws it as one
// glyph. Read a text from its start: the renderer tells UTF-8 from codepage
// characters by what comes before them as well.
int Con_CharLength(const char *psText, int iLen, int iFontIndex)
{
	char	sSeq[64];
	int		iAdvance, iUTF8Advance;

	re->AnyLanguage_ReadCharFromString(psText, &iAdvance, NULL);
	Q_UTF8_ReadCharFromString(psText, &iUTF8Advance);
	const bool bCodepage = iAdvance != iUTF8Advance || (iAdvance == 1 && !Q_isascii(*psText));

	if (iLen <= iAdvance || Q_isascii(psText[iAdvance]) || bCodepage || !CL_ReadsUTF8())
	{
		return iAdvance;
	}
	const int iEnd = Field_ClusterEnd(psText, 0, iLen);
	if (iEnd <= iAdvance || iEnd >= (int)sizeof(sSeq))
	{
		return iAdvance;
	}

	Q_strncpyz(sSeq, psText, iEnd + 1);
	const float fWhole = Con_FontStrWidth(sSeq, iFontIndex, 1.0f, 1.0f);
	if (Q_isascii(*psText))
	{
		// a keycap is wider than the digit in it, but not than all its parts
		const float fParts = Con_FontStrWidth(sSeq + iAdvance, iFontIndex, 1.0f, 1.0f);
		sSeq[iAdvance] = '\0';
		return (fWhole < fParts + Con_FontStrWidth(sSeq, iFontIndex, 1.0f, 1.0f)) ? iEnd : iAdvance;
	}
	sSeq[iAdvance] = '\0';
	// a font that lacks the sequence draws its parts side by side: at least two characters wide
	return (fWhole < Con_FontStrWidth(sSeq, iFontIndex, 1.0f, 1.0f) * 1.5f) ? iEnd : iAdvance;
}

// How much wider than its "i" the "W" of a monospaced font can be. They are not
// always the same: in the stock ocr_a they are 10 and 9 wide.
#define MONO_FONT_TOLERANCE	1.25f

qboolean Con_FontIsMono(int iFontIndex)
{
	const float fNarrow = Con_FontStrWidth("i", iFontIndex, 1.0f, 1.0f);

	return (qboolean)(Con_FontStrWidth("W", iFontIndex, 1.0f, 1.0f) < fNarrow * MONO_FONT_TOLERANCE);
}

// How one character fits the columns of the console. Returns the
// number of columns it takes: one for letters, whatever their width in the
// font, or the text would be spaced unevenly; one or two for CJK, symbols and
// emoji; none for combining marks. *pfAspect gets the aspect to draw it with,
// so that it stays inside its columns, *pfOffset where it starts in them.
// Letters are drawn at fLetterAspect, the rest at fNaturalAspect.
int Con_FitGlyph(const char *psChar, int iFontIndex, float fScale, float fCellWidth, float fLetterAspect, float fNaturalAspect, float *pfAspect, float *pfOffset)
{
	int iAdvance;
	const unsigned int uiCode = Q_UTF8_ReadCharFromString(psChar, &iAdvance);
	const qboolean bLetter = (qboolean)(uiCode < 0x2000 && iAdvance == (int)strlen(psChar));	// else CJK, or a legacy double-byte code
	const float fAspect = bLetter ? fLetterAspect : fNaturalAspect;
	const float fWidth = Con_FontStrWidth(psChar, iFontIndex, fScale, fAspect);

	*pfAspect = fAspect;
	*pfOffset = 0.0f;
	if (fWidth < fCellWidth * 0.1f)	// next to no width: a combining mark
	{
		return 0;
	}

	const int iColumns = bLetter ? 1 : Com_Clampi(1, 2, (int)(fWidth / fCellWidth + 0.5f));
	const float fRoom = iColumns * fCellWidth;
	if (fWidth > fRoom)
	{
		*pfAspect *= fRoom / fWidth;
	}
	else
	{
		*pfOffset = (fRoom - fWidth) * 0.5f;
	}
	return iColumns;
}

static qboolean Con_RowHasUTF8(const conChar_t* rowText, int iNumCells)
{
	for (int x = 0; x < iNumCells; x++)
	{
		if (!Q_isascii(rowText[x].f.character))
		{
			return qtrue;
		}
	}
	return qfalse;
}

/*
================
Con_DrawFontRowGridded

Draws one console row through the font system while preserving the legacy
byte grid: every buffer cell is one fixed-width column, so mods' sprintf-
padded tables stay aligned with any font (monospace not required).
Multi-byte UTF-8 sequences take one column, or two when they are wide (see
Con_FitGlyph). With bGridASCII, single-byte characters are still drawn from
the charset grid and only multi-byte ones use the font, at a size that goes
with it (fFontScale is not used).
iCellZeroX = real-pixel x of column 0.
================
*/
static void Con_DrawFontRowGridded(const conChar_t* rowText, int iNumCells, int iCellZeroX, float fY, int iFontIndex, float fFontScale, qboolean bGridASCII)
{
	static char	sRow[CON_TEXTSIZE + 1];	// a row can be as long as the screen is wide
	char	sSeq[64];
	int		x = 0;			// byte cell being read from the buffer
	int		iColumn = 0;	// visual column being drawn: single bytes always
							// advance exactly 1 (mod tables stay aligned), wider
							// things (CJK, emoji) advance by measured width
	int		iGridColor = -1;
	const float	fCellVirtual = (float)con.charWidth * con.xadjust;
	float	fLetterAspect = con.fontAspect;
	float	fRise = 0.0f;

	const qboolean bMono = Con_FontIsMono(iFontIndex);
	if (bGridASCII || !bMono)
	{
		Con_GridFontLayout(iFontIndex, fCellVirtual, con.charHeight * con.yadjust, &fFontScale, &fLetterAspect, &fRise);
	}

	for (int i = 0; i < iNumCells; i++)
	{
		sRow[i] = rowText[i].f.character;
	}
	sRow[iNumCells] = '\0';

	while (x < iNumCells)
	{
		if (rowText[x].f.character == ' ')
		{
			// tables are padded by the byte: after a gap, go on in the column
			// that byte has always had, or characters of several bytes would
			// pull the rest of their row to the left. Mods pad with ASCII spaces:
			// Unicode ones are drawn like any other character
			const int iGapStart = x;
			while (x < iNumCells && rowText[x].f.character == ' ')
			{
				x++;
			}
			iColumn = (x - iGapStart > 1) ? x : iColumn + 1;
			continue;
		}
		if (rowText[x].f.character == '|')
		{
			iColumn = x;	// the same for a table with lines between its columns
		}

		const int iSeqLen = Con_CharLength(sRow + x, iNumCells - x, iFontIndex);
		Q_strncpyz(sSeq, sRow + x, iSeqLen + 1);

		if (bGridASCII && iSeqLen == 1 && Con_GridHasChar(sSeq[0]))
		{
			if ((int)rowText[x].f.color != iGridColor)
			{
				iGridColor = rowText[x].f.color;
				re->SetColor(g_color_table[iGridColor]);
			}
			SCR_DrawSmallChar(iCellZeroX + iColumn * con.charWidth, (int)fY, rowText[x].f.character);
			x++;
			iColumn++;
			continue;
		}

		int iCols = 1;		// plain ASCII: always exactly one column
		float fAspect = fLetterAspect;
		float fOffset = 0.0f;
		if (iSeqLen > 1 || bGridASCII || !bMono)
		{
			iCols = Con_FitGlyph(sSeq, iFontIndex, fFontScale, fCellVirtual, fLetterAspect, con.fontAspect, &fAspect, &fOffset);
		}

		SCR_DrawFontString(
			con.xadjust * (float)(iCellZeroX + iColumn * con.charWidth) + fOffset,
			con.yadjust * fY - fRise,
			sSeq, g_color_table[rowText[x].f.color], iFontIndex, -1, fFontScale, fAspect, qfalse);
		iGridColor = -1;	// the font system leaves its own colour set
		iColumn += iCols;

		x += iSeqLen;
	}
}


/*
================
Con_DrawInput

Draw the editline after a ] prompt
================
*/
void Con_DrawInput (void) {
	int		y;

	if ( cls.state != CA_DISCONNECTED && !(Key_GetCatcher( ) & KEYCATCH_CONSOLE ) ) {
		return;
	}

	y = con.vislines - ( con.charHeight * (re->Language_IsAsian() ? 1.5 : 2) );

	re->SetColor( con.color );

	Field_Draw( &g_consoleField, 2 * con.charWidth, y, qtrue, qtrue );

	SCR_DrawSmallChar( con.charWidth, y, CONSOLE_PROMPT_CHAR );

	re->SetColor( g_color_table[ColorIndex(COLOR_GREY)] );

	if ( g_consoleField.scroll > 0 )
		SCR_DrawSmallChar( 0, y, CON_SCROLL_L_CHAR );

	int len = Q_PrintStrlen( g_consoleField.buffer );
	int pos = Q_PrintStrLenTo( g_consoleField.buffer, g_consoleField.scroll, NULL );
	if ( pos + g_consoleField.widthInChars < len )
		SCR_DrawSmallChar( cls.glconfig.vidWidth - con.charWidth, y, CON_SCROLL_R_CHAR );
}




/*
================
Con_DrawNotify

Draws the last few lines of output transparently over the game top
================
*/
void Con_DrawNotify (void)
{
	int		x, v;
	int		lineLimit = con.linewidth;
	conChar_t		*text;
	int		i;
	int		time;
	int		skip;
	int		currentColor;
	const char* chattext;

	currentColor = 7;
	re->SetColor( g_color_table[currentColor] );

	int iFontIndex = cls.consoleFont;
	float fFontScale = 1.0f;
	int iPixelHeightToAdvance = 0;
	if (Con_UseFontSystem())
	{
		fFontScale = Con_RowFontScale(iFontIndex);
		iPixelHeightToAdvance = 2+(1.3/con.yadjust) * re->Font_HeightPixels(iFontIndex, fFontScale);
	}

	v = 0;
	for (i= con.current-NUM_CON_TIMES+1 ; i<=con.current ; i++)
	{
		if (i < 0)
			continue;
		time = con.times[i % NUM_CON_TIMES];
		if (time == 0)
			continue;
		time = cls.realtime - time;
		if (time > con_notifytime->value*1000)
			continue;
		text = con.text + (i % con.totallines)*con.rowwidth;
		if (con_timestamps->integer == 0 || con_timestamps->integer == 2) {
			// don't show timestamps in the notify lines
			text += CON_TIMESTAMP_LEN;
			lineLimit -= CON_TIMESTAMP_LEN;
		}

		if (cl.snap.ps.pm_type != PM_INTERMISSION && Key_GetCatcher( ) & (KEYCATCH_UI | KEYCATCH_CGAME) ) {
			continue;
		}


		if (!cl_conXOffset)
		{
			cl_conXOffset = Cvar_Get ("cl_conXOffset", "0", 0);
		}

		// UTF-8 and asian languages need the font system to print glyphs...
		//
		if (Con_UseFontSystem())
		{
			Con_DrawFontRowGridded(text, lineLimit, cl_conXOffset->integer + con.charWidth, (float)v, iFontIndex, fFontScale, qfalse);

			v +=  iPixelHeightToAdvance;
		}
		else if (Con_FontMode() == 1 && cls.gridFont)
		{
			// the grid's own typeface as an outline font: same cells, full resolution
			Con_DrawFontRowGridded(text, lineLimit, cl_conXOffset->integer + con.charWidth, (float)v, cls.gridFont, Con_RowFontScale(cls.gridFont), qfalse);
			currentColor = -1;

			v += con.charHeight;
		}
		else if (Con_FontMode() == 1 && Con_RowHasUTF8(text, lineLimit))
		{
			Con_DrawFontRowGridded(text, lineLimit, cl_conXOffset->integer + con.charWidth, (float)v, iFontIndex, Con_RowFontScale(iFontIndex), qtrue);
			currentColor = -1;

			v += con.charHeight;
		}
		else
		{
			for (x = 0 ; x < lineLimit ; x++) {
				if ( text[x].f.character == ' ' ) {
					continue;
				}
				if ( text[x].f.color != currentColor ) {
					currentColor = text[x].f.color;
					re->SetColor( g_color_table[currentColor] );
				}
				if (!cl_conXOffset)
				{
					cl_conXOffset = Cvar_Get ("cl_conXOffset", "0", 0);
				}
				SCR_DrawSmallChar( (int)(cl_conXOffset->integer + (x+1)*con.charWidth), v, text[x].f.character );
			}

			v += con.charHeight;
		}
	}

	re->SetColor( NULL );

	if (Key_GetCatcher( ) & (KEYCATCH_UI | KEYCATCH_CGAME) ) {
		return;
	}

	// draw the chat line
	if ( Key_GetCatcher( ) & KEYCATCH_MESSAGE )
	{
		chattext = SE_GetString("MP_SVGAME", chat_team ? "SAY_TEAM" : "SAY");

		skip = ( Field_DrawPrompt( chattext, 8, v ) + 1 ) * BIGCHAR_WIDTH;
		Field_BigDraw( &chatField, skip, v, qtrue, qtrue );

		v += BIGCHAR_HEIGHT;
	}

}

/*
================
Con_DrawSolidConsole

Draws the console with the solid background
================
*/
void Con_DrawSolidConsole( float frac ) {
	int				i, x, y;
	int				rows;
	conChar_t		*text;
	int				row;
	int				lines;
//	qhandle_t		conShader;
	int				currentColor;

	lines = (int) (cls.glconfig.vidHeight * frac);
	if (lines <= 0)
		return;

	if (lines > cls.glconfig.vidHeight )
		lines = cls.glconfig.vidHeight;

	// draw the background
	y = (int) (frac * SCREEN_HEIGHT - 2);
	if ( y < 1 ) {
		y = 0;
	}
	else {
		// draw the background at full opacity only if fullscreen
		if (frac < 1.0f)
		{
			vec4_t con_color;
			MAKERGBA(con_color, 1.0f, 1.0f, 1.0f, Com_Clamp(0.0f, 1.0f, con_opacity->value));
			re->SetColor(con_color);
		}
		else
		{
			re->SetColor(NULL);
		}
		SCR_DrawPic( 0, 0, SCREEN_WIDTH, (float) y, cls.consoleShader );
	}

	// draw the bottom bar and version number

	re->SetColor( console_color );
	re->DrawStretchPic( 0, y, SCREEN_WIDTH, 2, 0, 0, 0, 0, cls.whiteShader );

	i = strlen( JK_VERSION );

	for (x=0 ; x<i ; x++) {
		SCR_DrawSmallChar( cls.glconfig.vidWidth - ( i - x + 1 ) * con.charWidth,
			(lines-(con.charHeight+con.charHeight/2)), JK_VERSION[x] );
	}

	// draw the input prompt, user text, and cursor if desired
	Con_DrawInput ();

	// draw the text
	con.vislines = lines;
	rows = (lines-con.charHeight)/con.charHeight;		// rows of text to draw

	y = lines - (con.charHeight*3);

	// draw from the bottom up
	if (con.display != con.current)
	{
	// draw arrows to show the buffer is backscrolled
		re->SetColor( console_color );
		for (x=0 ; x<con.linewidth ; x+=4)
			SCR_DrawSmallChar( (x+1)*con.charWidth, y, '^' );
		y -= con.charHeight;
		rows--;
	}

	row = con.display;

	if ( con.x == 0 ) {
		row--;
	}

	currentColor = 7;
	re->SetColor( g_color_table[currentColor] );

	int iFontIndex = cls.consoleFont;
	float fFontScale = 1.0f;
	int iPixelHeightToAdvance = con.charHeight;
	if (Con_UseFontSystem())
	{
		fFontScale = Con_RowFontScale(iFontIndex);
		iPixelHeightToAdvance = 2+(1.3/con.yadjust) * re->Font_HeightPixels(iFontIndex, fFontScale);
	}

	for (i=0 ; i<rows ; i++, y -= iPixelHeightToAdvance, row--)
	{
		if (row < 0)
			break;
		if (con.current - row >= con.totallines) {
			// past scrollback wrap point
			continue;
		}

		text = con.text + (row % con.totallines)*con.rowwidth;
		if (!con_timestamps->integer)
			text += CON_TIMESTAMP_LEN;

		// UTF-8 and asian languages need the font system to print glyphs...
		//
		if (Con_UseFontSystem())
		{
			Con_DrawFontRowGridded(text, con.linewidth + 1, con.charWidth, (float)y, iFontIndex, fFontScale, qfalse);
		}
		else if (Con_FontMode() == 1 && cls.gridFont)
		{
			Con_DrawFontRowGridded(text, con.linewidth + 1, con.charWidth, (float)y, cls.gridFont, Con_RowFontScale(cls.gridFont), qfalse);
			currentColor = -1;
		}
		else if (Con_FontMode() == 1 && Con_RowHasUTF8(text, con.linewidth + 1))
		{
			Con_DrawFontRowGridded(text, con.linewidth + 1, con.charWidth, (float)y, iFontIndex, Con_RowFontScale(iFontIndex), qtrue);
			currentColor = -1;
		}
		else
		{
			for (x = 0; x < con.linewidth + 1 ; x++) {
				if ( text[x].f.character == ' ' ) {
					continue;
				}

				if ( text[x].f.color != currentColor ) {
					currentColor = text[x].f.color;
					re->SetColor( g_color_table[currentColor] );
				}
				SCR_DrawSmallChar( (x+1)*con.charWidth, y, text[x].f.character );
			}
		}
	}

	re->SetColor( NULL );
}



/*
==================
Con_DrawConsole
==================
*/
void Con_DrawConsole( void ) {
	// check for console width changes from a vid mode change
	Con_CheckResize ();

	// if disconnected, render console full screen
	if ( cls.state == CA_DISCONNECTED ) {
		if ( !( Key_GetCatcher( ) & (KEYCATCH_UI | KEYCATCH_CGAME)) ) {
			Con_DrawSolidConsole( 1.0 );
			return;
		}
	}

	if ( con.displayFrac ) {
		Con_DrawSolidConsole( con.displayFrac );
	} else {
		// draw notify lines
		if ( cls.state == CA_ACTIVE ) {
			Con_DrawNotify ();
		}
	}
}

//================================================================

/*
==================
Con_RunConsole

Scroll it up or down
==================
*/
void Con_RunConsole (void) {
	// decide on the destination height of the console
	if ( Key_GetCatcher( ) & KEYCATCH_CONSOLE )
		con.finalFrac = con_height->value;
	else
		con.finalFrac = 0;				// none visible

	// scroll towards the destination height
	if (con.finalFrac < con.displayFrac)
	{
		con.displayFrac -= con_conspeed->value*(float)(cls.realFrametime*0.001);
		if (con.finalFrac > con.displayFrac)
			con.displayFrac = con.finalFrac;

	}
	else if (con.finalFrac > con.displayFrac)
	{
		con.displayFrac += con_conspeed->value*(float)(cls.realFrametime*0.001);
		if (con.finalFrac < con.displayFrac)
			con.displayFrac = con.finalFrac;
	}

}


void Con_PageUp( void ) {
	con.display -= 2;
	if ( con.current - con.display >= con.totallines ) {
		con.display = con.current - con.totallines + 1;
	}
}

void Con_PageDown( void ) {
	con.display += 2;
	if (con.display > con.current) {
		con.display = con.current;
	}
}

void Con_Top( void ) {
	con.display = con.totallines;
	if ( con.current - con.display >= con.totallines ) {
		con.display = con.current - con.totallines + 1;
	}
}

void Con_Bottom( void ) {
	con.display = con.current;
}


void Con_Close( void ) {
	if ( !com_cl_running->integer ) {
		return;
	}
	Field_Clear( &g_consoleField );
	Con_ClearNotify ();
	Key_SetCatcher( Key_GetCatcher( ) & ~KEYCATCH_CONSOLE );
	con.finalFrac = 0;				// none visible
	con.displayFrac = 0;
}
