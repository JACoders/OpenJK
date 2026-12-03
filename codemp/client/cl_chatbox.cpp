/*
===========================================================================
Copyright (C) 2026, OpenJK contributors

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

// cl_chatbox.cpp -- an MMO-style chat box in place of the game's chat lines (cl_chatBox 1). From a
// player's idea
//
// Each chat line, once whispers, languages, chat range and the chat log have had it, is kept here
// (CL_ChatBox_ServerCommand) and taken from the cgame (it gets an empty print instead): the line goes
// to the console from here, faded or left out as chat range says, with the chat sound. The box:
//   idle         no background, its last lines, fading after cl_chatBoxFade seconds
//   typing       (messagemode and the others, the engine's own KEYCATCH_MESSAGE) a background, tabs
//                (All, Local, OOC, Whispers, Team, Admin, Tells), a scrollbar, the line typed at
//                the bottom; the mouse picks a tab, drags the tab row to move it and the corner
//                to size it (cl_chatBoxRect), the wheel or PgUp/PgDn scroll it, Up/Down recall
//                lines sent. Enter sends on the tab's channel: Team as team chat, OOC in (( ))
// Off, the game's chat is as it was and nothing's kept

#include "client.h"
#include "cl_widgets.h"

#include <vector>

#define CB_LINES		500
#define CB_HISTORY		20
#define CB_PAD			4.0f
#define CB_GRIP			10.0f		// the corner that sizes it
#define CB_MIN_W		180.0f
#define CB_MIN_H		70.0f

// the chat log's kinds (cl_chatlog.cpp ckKind_t)
enum { CB_K_NORMAL, CB_K_TELL, CB_K_TEAM, CB_K_WHISPER, CB_K_OOC, CB_K_EMOTE, CB_K_ADMIN, CB_K_INFO };

typedef enum { CB_ALL, CB_LOCAL, CB_OOC, CB_WHISPER, CB_TEAM, CB_ADMIN, CB_TELL, CB_NUM_TABS } cbTab_t;
static const char *cbTabNames[CB_NUM_TABS] = { "All", "Local", "OOC", "Whispers", "Team", "Admin", "Tells" };

typedef struct {
	int		time;
	int		kind;
	float	alpha;				// chat range's fade: dimmer from far away
	char	text[MAX_STRING_CHARS / 2];
} cbLine_t;

static struct {
	cbLine_t	lines[CB_LINES];
	int			head, count;		// a ring: the newest at head - 1
	int			tab;
	int			scroll;				// the first row shown, of the tab's rows; -1 the newest
	qboolean	newBelow;			// lines came while scrolled up
	qboolean	typing;
	float		cx, cy;				// the cursor while typing
	int			drag;				// 0 none, 1 moving, 2 sizing
	int			pressTab;			// a tab pressed: picked on release, or the box moved if it's dragged; -1 none
	float		dragX, dragY, dragRect[4];
	qboolean	click;
	float		clickX, clickY;
	qboolean	settings;			// the gear's panel open
	qboolean	selecting;			// the mouse dragging over the line typed
	int			inStart;			// the line typed: its first character shown
	char		history[CB_HISTORY][MAX_STRING_CHARS / 2];
	int			numHistory, recall;
	sfxHandle_t	talk;
} cb;

static cvar_t *cl_chatBox, *cl_chatBoxRect, *cl_chatBoxFade, *cl_chatBoxTime;
static cvar_t *cl_chatBoxTheme, *cl_chatBoxScale, *cl_chatBoxOpacity, *cl_chatBoxIdleOpacity, *cl_chatBoxTabs, *cl_chatBoxLock;

// the colours it can be: its accent (tabs, edges), and its background's tint
typedef struct { const char *name; float accent[3], base[3]; } cbTheme_t;
static const cbTheme_t cbThemes[] = {
	{ "Blue",	{ 0.25f, 0.40f, 0.75f }, { 0.02f, 0.03f, 0.06f } },
	{ "Red",	{ 0.70f, 0.20f, 0.20f }, { 0.06f, 0.02f, 0.02f } },
	{ "Green",	{ 0.20f, 0.60f, 0.30f }, { 0.02f, 0.05f, 0.03f } },
	{ "Purple",	{ 0.50f, 0.30f, 0.75f }, { 0.04f, 0.02f, 0.06f } },
	{ "Gold",	{ 0.75f, 0.60f, 0.20f }, { 0.06f, 0.05f, 0.02f } },
	{ "Grey",	{ 0.45f, 0.45f, 0.50f }, { 0.03f, 0.03f, 0.03f } },
	{ "Black",	{ 0.30f, 0.30f, 0.30f }, { 0.00f, 0.00f, 0.00f } },
};
#define CB_NUM_THEMES	( (int)ARRAY_LEN( cbThemes ) )

static const cbTheme_t *CB_Theme( void ) {
	return &cbThemes[Q_max( 0, Q_min( CB_NUM_THEMES - 1, cl_chatBoxTheme->integer ) )];
}

static float CB_Scale( void ) {
	return Com_Clamp( 0.35f, 0.9f, cl_chatBoxScale->value );
}

// the tab row and the line typed: as tall as the text
static float CB_BarH( void ) {
	return Q_max( 14.0f, (float)re->Font_HeightPixels( CL_RpHooks_Font(), CB_Scale() ) + 4.0f );
}
#define CB_SCALE	CB_Scale()
#define CB_TAB_H	CB_BarH()
#define CB_INPUT_H	CB_BarH()

// a tab shown: All always, the others as the gear's panel says
static qboolean CB_TabShown( int t ) {
	return (qboolean)( t == CB_ALL || ( cl_chatBoxTabs->integer & ( 1 << t ) ) );
}

static int CB_NumShown( void ) {
	int n = 0;

	for ( int t = 0; t < CB_NUM_TABS; t++ )
		n += CB_TabShown( t );
	return n;
}

qboolean CL_ChatBox_On( void ) {
	return (qboolean)( cl_chatBox && cl_chatBox->integer && cls.state == CA_ACTIVE );
}

static void CB_Rect( float r[4] ) {
	if ( sscanf( cl_chatBoxRect->string, "%f %f %f %f", &r[0], &r[1], &r[2], &r[3] ) != 4 ) {
		r[0] = 8.0f;
		r[1] = 255.0f;
		r[2] = 300.0f;
		r[3] = 120.0f;
	}
	r[2] = Com_Clamp( CB_MIN_W, SCREEN_WIDTH, r[2] );
	r[3] = Com_Clamp( CB_MIN_H, SCREEN_HEIGHT, r[3] );
	r[0] = Com_Clamp( 0.0f, SCREEN_WIDTH - r[2], r[0] );
	r[1] = Com_Clamp( 0.0f, SCREEN_HEIGHT - r[3], r[1] );
}

static qboolean CB_InTab( int kind, int tab ) {
	switch ( tab ) {
	case CB_ALL:		return qtrue;
	case CB_LOCAL:		return (qboolean)( kind == CB_K_NORMAL || kind == CB_K_EMOTE || kind == CB_K_INFO );
	case CB_OOC:		return (qboolean)( kind == CB_K_OOC );
	case CB_WHISPER:	return (qboolean)( kind == CB_K_WHISPER );
	case CB_TEAM:		return (qboolean)( kind == CB_K_TEAM );
	case CB_ADMIN:		return (qboolean)( kind == CB_K_ADMIN );
	default:			return (qboolean)( kind == CB_K_TELL );
	}
}

/*
===============================================================================

Taking the lines

===============================================================================
*/

// a chat command about to go to the cgame: kept here, and the cgame's is an empty print
void CL_ChatBox_ServerCommand( void ) {
	char line[MAX_STRING_CHARS];
	int kind, fade;
	qboolean hide;
	cbLine_t *l;

	if ( !CL_ChatBox_On() || !CL_ChatLog_Classify( line, sizeof( line ), &kind ) )
		return;
	fade = CL_ChatRange_Take( &hide );
	Cmd_TokenizeString( "print \"\"" );
	if ( hide )
		return;
	// the console has it as the cgame would have printed it, the chat sound with it
	Con_SetPrintFade( fade );
	// the console's, not its lines at the top: they're the game's chat lines the box takes the place of
	Com_Printf( "[skipnotify]%s\n", line );
	Con_SetPrintFade( 0 );
	if ( !cb.talk )
		cb.talk = S_RegisterSound( "sound/player/talk.wav" );
	if ( cb.talk )
		S_StartLocalSound( cb.talk, CHAN_LOCAL_SOUND );

	l = &cb.lines[cb.head];
	cb.head = ( cb.head + 1 ) % CB_LINES;
	cb.count = Q_min( cb.count + 1, CB_LINES );
	l->time = cls.realtime;
	l->kind = kind;
	l->alpha = fade > 0 ? 0.55f : 1.0f;
	if ( cl_chatBoxTime->integer ) {
		qtime_t t;

		Com_RealTime( &t );
		Com_sprintf( l->text, sizeof( l->text ), S_COLOR_WHITE "[%02i:%02i] %s", t.tm_hour, t.tm_min, line );
	} else {
		Q_strncpyz( l->text, line, sizeof( l->text ) );
	}
	if ( cb.scroll >= 0 && CB_InTab( kind, cb.tab ) )
		cb.newBelow = qtrue;
}

/*
===============================================================================

Drawing

===============================================================================
*/

typedef struct {
	char	text[MAX_STRING_CHARS / 2];
	int		line;				// its line in the ring
} cbRow_t;

static std::vector<cbRow_t> cbRows;

// the last colour code in text up to len, "" none: carried onto the next row
static void CB_LastColour( const char *text, int len, char out[3] ) {
	out[0] = '\0';
	for ( int i = 0; i + 1 < len; i++ ) {
		if ( text[i] == Q_COLOR_ESCAPE && text[i + 1] && text[i + 1] != Q_COLOR_ESCAPE ) {
			out[0] = Q_COLOR_ESCAPE;
			out[1] = text[i + 1];
			out[2] = '\0';
			i++;
		}
	}
}

// a line cut into rows as wide as w, at spaces where it can
static void CB_Wrap( const char *text, int line, float w, int font ) {
	char carry[3] = "";
	const char *p = text;

	while ( *p ) {
		char row[MAX_STRING_CHARS / 2];
		int fit = 0, lastSpace = -1, n = (int)strlen( p );

		// as many characters as fit
		for ( int i = 1; i <= n; i++ ) {
			char test[MAX_STRING_CHARS / 2];

			if ( i >= (int)sizeof( test ) - 4 )
				break;
			Com_sprintf( test, sizeof( test ), "%s%.*s", carry, i, p );
			if ( CL_RpHooks_TextWidth( test, font, CB_SCALE ) > w && fit > 0 )
				break;
			fit = i;
			if ( p[i - 1] == ' ' )
				lastSpace = i;
		}
		if ( fit < n && lastSpace > 0 )
			fit = lastSpace;
		Com_sprintf( row, sizeof( row ), "%s%.*s", carry, fit, p );
		cbRows.push_back( cbRow_t() );
		Q_strncpyz( cbRows.back().text, row, sizeof( cbRows.back().text ) );
		cbRows.back().line = line;
		CB_LastColour( row, (int)strlen( row ), carry );
		p += fit;
		while ( *p == ' ' )
			p++;
	}
}

static void CB_Box( float x, float y, float w, float h, const float *c ) {
	re->SetColor( c );
	re->DrawStretchPic( x, y, w, h, 0, 0, 0, 0, cls.whiteShader );
	re->SetColor( NULL );
}

static qboolean CB_In( float x, float y, float w, float h ) {
	return (qboolean)( cb.cx >= x && cb.cx < x + w && cb.cy >= y && cb.cy < y + h );
}

static qboolean CB_Clicked( float x, float y, float w, float h ) {
	if ( cb.click && cb.clickX >= x && cb.clickX < x + w && cb.clickY >= y && cb.clickY < y + h ) {
		cb.click = qfalse;
		return qtrue;
	}
	return qfalse;
}

// a button with a label; qtrue clicked
static qboolean CB_Button( float x, float y, float w, float h, const char *label, const float *on, const float *off, int font, float scale ) {
	static const float white[4] = { 1, 1, 1, 1 };

	CB_Box( x, y, w, h, CB_In( x, y, w, h ) ? on : off );
	CL_RpHooks_DrawText( x + ( w - CL_RpHooks_TextWidth( label, font, scale ) ) * 0.5f, y + 1, label, white, font, scale );
	return CB_Clicked( x, y, w, h );
}

// a cvar's number stepped by - and + buttons
static void CB_Stepper( float x, float y, float w, float rowH, const char *label, cvar_t *cv, float step, float lo, float hi,
	const char *fmt, float show, const float *on, const float *off, int font ) {
	static const float white[4] = { 1, 1, 1, 1 };
	const float s = 0.5f, bw = rowH;
	const char *val = va( fmt, cv->value * show );
	float v = cv->value;

	CL_RpHooks_DrawText( x, y + 1, label, white, font, s );
	if ( CB_Button( x + w - bw * 3 - 4, y, bw, rowH - 2, "-", on, off, font, s ) )
		v -= step;
	CL_RpHooks_DrawText( x + w - bw * 1.5f - 2 - CL_RpHooks_TextWidth( val, font, s ) * 0.5f, y + 1, val, white, font, s );
	if ( CB_Button( x + w - bw, y, bw, rowH - 2, "+", on, off, font, s ) )
		v += step;
	v = Com_Clamp( lo, hi, v );
	if ( v != cv->value )
		Cvar_Set( cv->name, va( "%g", floorf( v * 100.0f + 0.5f ) / 100.0f ) );
}

// the gear's panel, beside the box: its colour, text size, backgrounds and tabs
static void CB_DrawSettings( const float r[4], const cbTheme_t *th, const float *bg, const float *on, const float *off,
	const float *edge, int font ) {
	static const float white[4] = { 1, 1, 1, 1 }, panelBg[4] = { 0.03f, 0.03f, 0.05f, 0.92f };
	const float s = 0.5f, rowH = 14.0f, w = 170.0f, pad = 6.0f;
	const float h = pad * 2 + rowH * ( 7 + CB_NUM_TABS - 1 ) + 10;
	float x = r[0] + r[2] + 4, y = r[1];

	(void)bg;
	if ( x + w > SCREEN_WIDTH )
		x = r[0] - w - 4;
	if ( x < 0 )
		x = Com_Clamp( 0, SCREEN_WIDTH - w, r[0] + r[2] - w );
	y = Com_Clamp( 0, SCREEN_HEIGHT - h, y );
	CB_Box( x, y, w, h, panelBg );
	CB_Box( x, y, w, 1, edge );
	CB_Box( x, y + h - 1, w, 1, edge );
	x += pad;
	y += pad;
	CL_RpHooks_DrawText( x, y, "^7Chat box", white, font, 0.55f );
	y += rowH + 2;

	// colour
	CL_RpHooks_DrawText( x, y + 1, "Colour", white, font, s );
	for ( int i = 0; i < CB_NUM_THEMES; i++ ) {
		const float sw = 11.0f, sx = x + w - pad * 2 - ( CB_NUM_THEMES - i ) * ( sw + 2 );
		float c[4];

		if ( i == cl_chatBoxTheme->integer )
			CB_Box( sx - 1, y - 1, sw + 2, sw + 2, white );
		VectorCopy( cbThemes[i].accent, c );
		c[3] = 1.0f;
		CB_Box( sx, y, sw, sw, c );
		if ( CB_Clicked( sx, y, sw, sw ) )
			Cvar_SetValue( "cl_chatBoxTheme", (float)i );
	}
	y += rowH;
	CB_Stepper( x, y, w - pad * 2, rowH, "Text size", cl_chatBoxScale, 0.05f, 0.35f, 0.9f, "%.0f%%", 200.0f, on, off, font );
	y += rowH;
	CB_Stepper( x, y, w - pad * 2, rowH, "Background", cl_chatBoxOpacity, 10.0f, 0.0f, 100.0f, "%.0f%%", 1.0f, on, off, font );
	y += rowH;
	CB_Stepper( x, y, w - pad * 2, rowH, "Background idle", cl_chatBoxIdleOpacity, 10.0f, 0.0f, 100.0f, "%.0f%%", 1.0f, on, off, font );
	y += rowH;
	{
		CB_Box( x, y + 1, 10, 10, off );
		if ( cl_chatBoxLock->integer )
			CB_Box( x + 2, y + 3, 6, 6, on );
		CL_RpHooks_DrawText( x + 15, y + 1, "Locked in place", white, font, s );
		if ( CB_Clicked( x, y, w - pad * 2, rowH ) )
			Cvar_SetValue( "cl_chatBoxLock", cl_chatBoxLock->integer ? 0.0f : 1.0f );
	}
	y += rowH + 4;

	// the tabs, All always
	CL_RpHooks_DrawText( x, y + 1, "Tabs", white, font, s );
	y += rowH;
	for ( int t = 1; t < CB_NUM_TABS; t++, y += rowH ) {
		const qboolean shown = CB_TabShown( t );

		CB_Box( x, y + 1, 10, 10, off );
		if ( shown )
			CB_Box( x + 2, y + 3, 6, 6, on );
		CL_RpHooks_DrawText( x + 15, y + 1, cbTabNames[t], white, font, s );
		if ( CB_Clicked( x, y, w - pad * 2, rowH ) )
			Cvar_SetValue( "cl_chatBoxTabs", (float)( cl_chatBoxTabs->integer ^ ( 1 << t ) ) );
	}
	(void)th;
}

void CL_ChatBox_Draw( void ) {
	static const float white[4] = { 1, 1, 1, 1 }, dim[4] = { 0.7f, 0.75f, 0.85f, 1 };
	const cbTheme_t *th = CB_Theme();
	const float op = Com_Clamp( 0, 100, cl_chatBoxOpacity->value ) / 100.0f;
	const float idleOp = Com_Clamp( 0, 100, cl_chatBoxIdleOpacity->value ) / 100.0f;
	float bg[4], strip[4], tabOn[4], tabOff[4], edge[4], sel[4];
	const int font = CL_RpHooks_Font();
	const qboolean typing = (qboolean)( ( Key_GetCatcher() & KEYCATCH_MESSAGE ) != 0 );
	const float lineH = (float)re->Font_HeightPixels( font, CB_SCALE ) + 1.0f;
	float r[4], top, bottom, textW;
	int visible, total, first;

	if ( !CL_ChatBox_On() ) {
		cb.typing = qfalse;
		return;
	}
	CB_Rect( r );
	VectorCopy( th->base, bg );
	bg[3] = op;
	VectorMA( th->base, 0.35f, th->accent, strip );
	strip[3] = Q_min( 1.0f, op + 0.23f );
	VectorCopy( th->accent, tabOn );
	tabOn[3] = 0.9f;
	VectorMA( th->base, 0.4f, th->accent, tabOff );
	tabOff[3] = Q_min( 1.0f, op + 0.23f );
	VectorScale( th->accent, 1.0f, edge );
	edge[0] += 0.15f;
	edge[1] += 0.15f;
	edge[2] += 0.15f;
	edge[3] = 0.6f;
	VectorCopy( th->accent, sel );
	sel[3] = 0.55f;
	if ( !CB_TabShown( cb.tab ) )
		cb.tab = CB_ALL;
	// just opened: on the team tab for team chat, the cursor in the box
	if ( typing && !cb.typing ) {
		if ( chat_team )
			cb.tab = CB_TEAM;
		cb.settings = qfalse;
		cb.selecting = qfalse;
		cb.cx = r[0] + r[2] * 0.5f;
		cb.cy = r[1] + r[3] * 0.5f;
		cb.recall = -1;
	}
	if ( !typing ) {
		cb.drag = 0;
		cb.pressTab = -1;
		cb.click = qfalse;
		if ( cb.typing )
			cb.scroll = -1;
	}
	cb.typing = typing;

	// moving or sizing, while the button's held
	if ( cb.drag ) {
		if ( !Key_IsDown( A_MOUSE1 ) ) {
			Cvar_Set( "cl_chatBoxRect", va( "%i %i %i %i", (int)r[0], (int)r[1], (int)r[2], (int)r[3] ) );
			cb.drag = 0;
		} else {
			float n[4];

			memcpy( n, cb.dragRect, sizeof( n ) );
			if ( cb.drag == 1 ) {
				n[0] += cb.cx - cb.dragX;
				n[1] += cb.cy - cb.dragY;
			} else {
				n[2] += cb.cx - cb.dragX;
				n[3] += cb.cy - cb.dragY;
			}
			Cvar_Set( "cl_chatBoxRect", va( "%i %i %i %i", (int)n[0], (int)n[1], (int)n[2], (int)n[3] ) );
			CB_Rect( r );
		}
	}

	top = r[1] + ( typing ? CB_TAB_H + 2.0f : 0.0f );
	bottom = r[1] + r[3] - ( typing ? CB_INPUT_H + 2.0f : 0.0f );
	textW = r[2] - CB_PAD * 2 - ( typing ? WG_SCROLL_W : 0.0f );

	// the tab's lines, as rows
	cbRows.clear();
	for ( int i = 0; i < cb.count; i++ ) {
		const int at = ( cb.head - cb.count + i + CB_LINES ) % CB_LINES;

		if ( CB_InTab( cb.lines[at].kind, typing ? cb.tab : CB_ALL ) )
			CB_Wrap( cb.lines[at].text, at, textW, font );
	}
	total = (int)cbRows.size();
	visible = Q_max( 1, (int)( ( bottom - top - CB_PAD ) / lineH ) );

	if ( !typing && idleOp > 0.0f ) {
		float ib[4];

		VectorCopy( th->base, ib );
		ib[3] = idleOp;
		CB_Box( r[0], r[1], r[2], r[3], ib );
	}
	if ( typing ) {
		const float gearW = CB_TAB_H + 2.0f;
		const float tabW = ( r[2] - 2.0f - gearW ) / CB_NumShown();
		int shown = 0;

		CB_Box( r[0], r[1], r[2], r[3], bg );
		CB_Box( r[0], r[1], r[2], 1, edge );
		CB_Box( r[0], r[1] + r[3] - 1, r[2], 1, edge );
		// the tabs, the strip that moves it
		for ( int t = 0; t < CB_NUM_TABS; t++ ) {
			if ( !CB_TabShown( t ) )
				continue;
			const float tx = r[0] + 1 + shown++ * tabW;

			CB_Box( tx, r[1] + 1, tabW - 1, CB_TAB_H, t == cb.tab ? tabOn : tabOff );
			CL_RpHooks_DrawText( tx + ( tabW - CL_RpHooks_TextWidth( cbTabNames[t], font, CB_SCALE ) ) * 0.5f, r[1] + 3,
				cbTabNames[t], t == cb.tab ? white : dim, font, CB_SCALE );
			if ( !cb.drag && CB_Clicked( tx, r[1], tabW, CB_TAB_H + 2 ) ) {
				cb.pressTab = t;
				cb.dragX = cb.cx;
				cb.dragY = cb.cy;
				memcpy( cb.dragRect, r, sizeof( cb.dragRect ) );
			}
		}
		// the gear: its panel of settings
		{
			const float gx = r[0] + r[2] - 1 - gearW, gs = CB_TAB_H;
			const float cx = gx + gearW * 0.5f, cy = r[1] + 1 + gs * 0.5f, k = gs / 14.0f;
			const float *gc = cb.settings || CB_In( gx, r[1], gearW, gs + 2 ) ? white : dim;

			CB_Box( gx, r[1] + 1, gearW, gs, cb.settings ? tabOn : tabOff );
			// teeth round a ring, and its hole
			CB_Box( cx - 1.5f * k, cy - 5.5f * k, 3 * k, 11 * k, gc );
			CB_Box( cx - 5.5f * k, cy - 1.5f * k, 11 * k, 3 * k, gc );
			CB_Box( cx - 4 * k, cy - 4 * k, 8 * k, 8 * k, gc );
			CB_Box( cx - 1.5f * k, cy - 1.5f * k, 3 * k, 3 * k, cb.settings ? tabOn : tabOff );
			if ( !cb.drag && CB_Clicked( gx, r[1], gearW, gs + 2 ) )
				cb.settings = (qboolean)!cb.settings;
		}
		// the tab row is its handle: a click picks a tab, a drag moves the box
		if ( cb.pressTab >= 0 ) {
			if ( !cl_chatBoxLock->integer && fabsf( cb.cx - cb.dragX ) + fabsf( cb.cy - cb.dragY ) > 4.0f ) {
				cb.drag = 1;
				cb.pressTab = -1;
			} else if ( !Key_IsDown( A_MOUSE1 ) ) {
				cb.tab = cb.pressTab;
				cb.scroll = -1;
				cb.newBelow = qfalse;
				cb.pressTab = -1;
			}
		}
		// the corner that sizes it; none while it's locked
		if ( !cl_chatBoxLock->integer ) {
		CB_Box( r[0] + r[2] - CB_GRIP + 2, r[1] + r[3] - 3, CB_GRIP - 4, 1, edge );
		CB_Box( r[0] + r[2] - 3, r[1] + r[3] - CB_GRIP + 2, 1, CB_GRIP - 4, edge );
		if ( cb.click && !cb.drag && cb.clickX >= r[0] + r[2] - CB_GRIP && cb.clickY >= r[1] + r[3] - CB_GRIP
			&& cb.clickX < r[0] + r[2] && cb.clickY < r[1] + r[3] ) {
			cb.click = qfalse;
			cb.drag = 2;
		}
		}
		if ( cb.drag && cb.dragX < 0.0f ) {
			cb.dragX = cb.cx;
			cb.dragY = cb.cy;
			memcpy( cb.dragRect, r, sizeof( cb.dragRect ) );
		}
		if ( !cb.drag && cb.pressTab < 0 )
			cb.dragX = -1.0f;
		// the scrollbar
		{
			int scroll = cb.scroll < 0 ? Q_max( 0, total - visible ) : Q_min( cb.scroll, Q_max( 0, total - visible ) );

			WG_Scrollbar( r[0] + r[2] - WG_SCROLL_W - 1, top, bottom - top, total, visible, &scroll, cb.cx, cb.cy, &cb.click, cb.clickX, cb.clickY );
			cb.scroll = scroll >= total - visible ? -1 : scroll;
			if ( cb.scroll < 0 )
				cb.newBelow = qfalse;
		}
		// the line typed
		{
			const float iy = r[1] + r[3] - CB_INPUT_H - 1;
			const char *prompt = cb.tab == CB_TEAM ? "^5Team: ^7" : cb.tab == CB_OOC ? "^3OOC: ^7" : "^7Say: ";
			char shown[MAX_STRING_CHARS];
			float px, cw;

			CB_Box( r[0] + 1, iy, r[2] - 2, CB_INPUT_H, strip );
			px = r[0] + CB_PAD;
			{
				// it scrolls sideways to keep the caret in the box, as a text field does
				int &start = cb.inStart;
				const float avail = r[2] - 2 * CB_PAD - (float)CL_RpHooks_TextWidth( prompt, font, CB_SCALE ) - 2;
				const int len = (int)strlen( chatField.buffer );
				const int cur = Q_min( chatField.cursor, len );
				char part[MAX_STRING_CHARS];
				int end;

				if ( start > cur )
					start = Q_max( 0, cur - 8 );
				for ( ;; ) {
					Com_sprintf( part, sizeof( part ), "%.*s", cur - start, chatField.buffer + start );
					if ( start >= cur || CL_RpHooks_TextWidth( part, font, CB_SCALE ) <= avail )
						break;
					start++;
				}
				for ( end = len; end > cur; end-- ) {
					Com_sprintf( part, sizeof( part ), "%.*s", end - start, chatField.buffer + start );
					if ( CL_RpHooks_TextWidth( part, font, CB_SCALE ) <= avail )
						break;
				}
				// the mouse: a press puts the cursor there, a drag selects
				{
					const float pw = (float)CL_RpHooks_TextWidth( prompt, font, CB_SCALE );
					int at = start;
					float best = 1e9f;

					for ( int i = start; i <= end; i++ ) {
						float d;

						Com_sprintf( part, sizeof( part ), "%.*s", i - start, chatField.buffer + start );
						d = fabsf( px + pw + (float)CL_RpHooks_TextWidth( part, font, CB_SCALE ) - cb.cx );
						if ( d < best ) {
							best = d;
							at = i;
						}
					}
					if ( !cb.drag && CB_Clicked( r[0], iy, r[2] - CB_GRIP, CB_INPUT_H ) ) {
						chatField.cursor = at;
						Field_Select( &chatField, at );
						cb.selecting = qtrue;
					} else if ( cb.selecting ) {
						int a, b;

						if ( !Key_IsDown( A_MOUSE1 ) ) {
							cb.selecting = qfalse;
						} else if ( at != chatField.cursor ) {
							const int anchor = Field_Selection( &chatField, &a, &b ) ? ( a == chatField.cursor ? b : a ) : chatField.cursor;

							chatField.cursor = at;
							Field_Select( &chatField, anchor );
						}
					}
				}
				// the selection, under the letters
				{
					int a, b;

					if ( Field_Selection( &chatField, &a, &b ) ) {
						float x0, x1;

						a = Q_max( start, Q_min( end, a ) );
						b = Q_max( start, Q_min( end, b ) );
						Com_sprintf( part, sizeof( part ), "%s%.*s", prompt, a - start, chatField.buffer + start );
						x0 = (float)CL_RpHooks_TextWidth( part, font, CB_SCALE );
						Com_sprintf( part, sizeof( part ), "%s%.*s", prompt, b - start, chatField.buffer + start );
						x1 = (float)CL_RpHooks_TextWidth( part, font, CB_SCALE );
						if ( x1 > x0 )
							CB_Box( px + x0, iy + 2, x1 - x0, CB_INPUT_H - 4, sel );
					}
				}
				Com_sprintf( shown, sizeof( shown ), "%s%.*s", prompt, end - start, chatField.buffer + start );
				CL_RpHooks_DrawText( px, iy + 2, shown, white, font, CB_SCALE );
				// the caret, blinking
				if ( ( cls.realtime >> 8 ) & 1 ) {
					Com_sprintf( part, sizeof( part ), "%s%.*s", prompt, cur - start, chatField.buffer + start );
					cw = (float)CL_RpHooks_TextWidth( part, font, CB_SCALE );
					CB_Box( px + cw, iy + 2, 1, CB_INPUT_H - 4, white );
				}
			}
		}
		// the gear's panel: before the click's forgotten
		if ( cb.settings )
			CB_DrawSettings( r, th, bg, tabOn, tabOff, edge, font );
		cb.click = qfalse;
	}

	// the rows: the newest at the bottom, or from where it's scrolled to
	first = typing && cb.scroll >= 0 ? cb.scroll : Q_max( 0, total - visible );
	{
		const float fadeMs = Q_max( 1.0f, cl_chatBoxFade->value ) * 1000.0f;
		float y = bottom - CB_PAD - lineH * Q_min( visible, total - first );

		for ( int i = first; i < total && i < first + visible; i++, y += lineH ) {
			const cbLine_t *l = &cb.lines[cbRows[i].line];
			float a = l->alpha;
			float c[4];

			if ( !typing ) {
				const float age = (float)( cls.realtime - l->time );

				if ( age > fadeMs + 1500.0f )
					continue;
				if ( age > fadeMs )
					a *= 1.0f - ( age - fadeMs ) / 1500.0f;
			}
			VectorSet( c, 1, 1, 1 );
			c[3] = a;
			CL_RpHooks_DrawText( r[0] + CB_PAD, y, cbRows[i].text, c, font, CB_SCALE );
		}
	}
	if ( typing && cb.newBelow ) {
		static const float mark[4] = { 1.0f, 0.85f, 0.3f, 1.0f };
		const char *text = "new messages below";

		CL_RpHooks_DrawText( r[0] + r[2] - WG_SCROLL_W - 6 - CL_RpHooks_TextWidth( text, font, CB_SCALE ), bottom - lineH, text, mark, font, CB_SCALE );
	}
	if ( typing ) {
		re->SetColor( NULL );
		re->DrawStretchPic( cb.cx, cb.cy, 32, 32, 0, 0, 1, 1, cls.cursorShader );
	}
}

/*
===============================================================================

Typing and the mouse

===============================================================================
*/

void CL_ChatBox_MouseEvent( int dx, int dy ) {
	cb.cx = Com_Clamp( 0, SCREEN_WIDTH, cb.cx + dx );
	cb.cy = Com_Clamp( 0, SCREEN_HEIGHT, cb.cy + dy );
}

// a key while typing in the box: qtrue taken here; the rest edit the line as the game's prompt does
qboolean CL_ChatBox_Key( int key ) {
	if ( !CL_ChatBox_On() )
		return qfalse;
	switch ( key ) {
	case A_MOUSE1:
		cb.click = qtrue;
		cb.clickX = cb.cx;
		cb.clickY = cb.cy;
		return qtrue;
	case A_MWHEELUP:
	case A_PAGE_UP:
	case A_MWHEELDOWN:
	case A_PAGE_DOWN: {
		const int step = ( key == A_MWHEELUP || key == A_MWHEELDOWN ) ? 3 : 8;
		const qboolean up = (qboolean)( key == A_MWHEELUP || key == A_PAGE_UP );

		// from the bottom: the drawing knows how many rows there are, so a big number pins it there
		if ( cb.scroll < 0 )
			cb.scroll = up ? 100000 : -1;
		if ( cb.scroll >= 0 )
			cb.scroll = up ? Q_max( 0, Q_min( cb.scroll, (int)cbRows.size() ) - step ) : cb.scroll + step;
		return qtrue;
	}
	case A_CURSOR_UP:
	case A_CURSOR_DOWN:
		if ( !cb.numHistory )
			return qtrue;
		cb.recall = key == A_CURSOR_UP ? ( cb.recall < 0 ? cb.numHistory - 1 : Q_max( 0, cb.recall - 1 ) )
			: ( cb.recall < 0 ? -1 : cb.recall + 1 );
		if ( cb.recall >= cb.numHistory )
			cb.recall = -1;
		Field_Clear( &chatField );
		if ( cb.recall >= 0 ) {
			Q_strncpyz( chatField.buffer, cb.history[cb.recall], sizeof( chatField.buffer ) );
			chatField.cursor = (int)strlen( chatField.buffer );
		}
		return qtrue;
	case A_ENTER:
	case A_KP_ENTER: {
		char buffer[MAX_STRING_CHARS];
		const char *text = chatField.buffer;

		if ( text[0] && cls.state == CA_ACTIVE ) {
			if ( chat_playerNum != -1 )
				Com_sprintf( buffer, sizeof( buffer ), "tell %i \"%s\"", chat_playerNum, text );
			else if ( cb.tab == CB_TEAM || chat_team )
				Com_sprintf( buffer, sizeof( buffer ), "say_team \"%s\"", text );
			else if ( cb.tab == CB_OOC && strncmp( text, "((", 2 ) )
				Com_sprintf( buffer, sizeof( buffer ), "say \"(( %s ))\"", text );
			else
				Com_sprintf( buffer, sizeof( buffer ), "say \"%s\"", text );
			// kept to recall
			if ( cb.numHistory == CB_HISTORY ) {
				memmove( cb.history[0], cb.history[1], sizeof( cb.history[0] ) * ( CB_HISTORY - 1 ) );
				cb.numHistory--;
			}
			Q_strncpyz( cb.history[cb.numHistory++], text, sizeof( cb.history[0] ) );
			// as the console's: given its capitals, and in parts when too long
			Cmd_TokenizeString( buffer );
			CL_ForwardCommandToServer( buffer );
		}
		Key_SetCatcher( Key_GetCatcher() & ~KEYCATCH_MESSAGE );
		Field_Clear( &chatField );
		return qtrue;
	}
	case A_TAB:
		do
			cb.tab = ( cb.tab + ( Key_IsDown( A_SHIFT ) ? CB_NUM_TABS - 1 : 1 ) ) % CB_NUM_TABS;
		while ( !CB_TabShown( cb.tab ) );
		cb.scroll = -1;
		return qtrue;
	}
	return qfalse;
}

static void CB_Clear_f( void ) {
	cb.count = cb.head = 0;
	cb.scroll = -1;
}

void CL_ChatBox_Init( void ) {
	memset( &cb, 0, sizeof( cb ) );
	cb.scroll = -1;
	cb.recall = -1;
	cb.dragX = -1.0f;
	cb.pressTab = -1;
	cl_chatBox = Cvar_Get( "cl_chatBox", "0", CVAR_ARCHIVE_ND, "Chat in an MMO-style box in place of the game's chat lines: tabs, scrollback, typed in it, moved and sized with the mouse" );
	cl_chatBoxRect = Cvar_Get( "cl_chatBoxRect", "8 255 300 120", CVAR_ARCHIVE_ND, "The chat box: x y width height (of 640 by 480), set by dragging it" );
	cl_chatBoxFade = Cvar_Get( "cl_chatBoxFade", "15", CVAR_ARCHIVE_ND, "The chat box: seconds its lines stay while you're not typing" );
	cl_chatBoxTime = Cvar_Get( "cl_chatBoxTime", "0", CVAR_ARCHIVE_ND, "The chat box: each line's time before it" );
	cl_chatBoxTheme = Cvar_Get( "cl_chatBoxTheme", "0", CVAR_ARCHIVE_ND, "The chat box's colour: 0 blue, 1 red, 2 green, 3 purple, 4 gold, 5 grey, 6 black (its gear)" );
	cl_chatBoxScale = Cvar_Get( "cl_chatBoxScale", "0.5", CVAR_ARCHIVE_ND, "The chat box's text size, 0.35 to 0.9 (its gear)" );
	cl_chatBoxOpacity = Cvar_Get( "cl_chatBoxOpacity", "62", CVAR_ARCHIVE_ND, "The chat box's background while typing, 0 to 100 percent (its gear)" );
	cl_chatBoxIdleOpacity = Cvar_Get( "cl_chatBoxIdleOpacity", "0", CVAR_ARCHIVE_ND, "The chat box's background while not typing, 0 to 100 percent (its gear)" );
	cl_chatBoxTabs = Cvar_Get( "cl_chatBoxTabs", "127", CVAR_ARCHIVE_ND, "The chat box's tabs shown, bits: 2 Local, 4 OOC, 8 Whispers, 16 Team, 32 Admin, 64 Tells; All always (its gear)" );
	cl_chatBoxLock = Cvar_Get( "cl_chatBoxLock", "0", CVAR_ARCHIVE_ND, "1: the chat box can't be moved or sized by the mouse (its gear)" );
	Cmd_AddCommand( "chatboxclear", CB_Clear_f, "Empties the chat box" );
}

void CL_ChatBox_Shutdown( void ) {
	cbRows.clear();
	cbRows.shrink_to_fit();
}
