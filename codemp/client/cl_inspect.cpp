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

// cl_inspect.cpp -- /inspect: another player's character, or yours. Their model and sabers turning
// on the left; on the right their character panel (name, species, age... biography) and the items
// they show, as C1B3R keeps them for their RPMod account (its /v2/char/view, by client number on
// this server: their account is never said). Yours is edited here and saved to C1B3R.
//
// Aiming at someone with a character panel shows a small orange [i] under the crosshair: they can
// be inspected (cl_inspectHint, off by default). C1B3R tells every game on the server when a character
// changes (cmd:char/<client>/<version>): it's asked again then.

#include <string>
#include <vector>
#include "client.h"
#include "cl_presence.h"
#include "cl_widgets.h"

#define INS_CMD				"inspect"
#define INS_RANGE			1024.0f		// whom /inspect picks
#define INS_HINT_RANGE		512.0f		// whom the hint is shown for
#define INS_HINT_WAIT_MS	300			// aimed at this long before C1B3R is asked
#define INS_ITEMS			24
#define INS_MESSAGE_MS		5000

#define IS_X			40.0f
#define IS_Y			34.0f
#define IS_W			560.0f
#define IS_H			412.0f
#define IS_TOP			( IS_Y + 42 )
#define IS_BOTTOM		( IS_Y + IS_H - 28 )
#define IS_MODEL_X		( IS_X + 12 )
#define IS_MODEL_W		190.0f
#define IS_RIGHT_X		( IS_MODEL_X + IS_MODEL_W + 14 )
#define IS_RIGHT_W		( IS_X + IS_W - 12 - IS_RIGHT_X )
#define IS_CTRL_H		16.0f
#define IS_TEXT			0.8f
#define IS_SMALL		0.65f
#define IS_ITEM			0.6f
#define IS_LINE_H		13.0f

static const float isPanel[4]		= { 0.0f, 0.0f, 0.08f, 0.88f };
static const float isBorder[4]		= { 0.5f, 0.5f, 0.7f, 1.0f };
static const float isItem[4]		= { 0.15f, 0.15f, 0.25f, 0.8f };
static const float isItemHover[4]	= { 0.25f, 0.25f, 0.4f, 0.9f };
static const float isItemOn[4]		= { 0.35f, 0.24f, 0.05f, 0.9f };
static const float isField[4]		= { 0.05f, 0.05f, 0.12f, 0.95f };
static const float isOrange[4]		= { 1.0f, 0.682f, 0.0f, 1.0f };
static const float isWhite[4]		= { 1.0f, 1.0f, 1.0f, 1.0f };
static const float isDim[4]			= { 0.6f, 0.6f, 0.7f, 1.0f };
static const float isYellow[4]		= { 1.0f, 0.85f, 0.3f, 1.0f };
static const float isGreen[4]		= { 0.4f, 1.0f, 0.4f, 1.0f };

// the character panel's fields, as C1B3R names them, and their longest (characters.py)
typedef enum {
	IF_NAME, IF_SPECIES, IF_AGE, IF_GENDER, IF_FACTION, IF_TITLE, IF_APPEARANCE, IF_BIOGRAPHY, IF_OOC,
	IF_POSE,		// the emote the model plays: <emote>|<torso animation>|<legs animation>
	IF_BLADE,		// the blades' colour: "<r> <g> <b>", 0-255; "" none lit
	IF_SIGHT,		// a trait: how they see (cl_vision.cpp), one of insSights; "" as anyone
	IF_ALIGN,		// a trait: the side of the Force they lean to (their aura to Sense, cl_aura.cpp), one of insAligns
	IF_AURA,		// their aura's colour: "<r> <g> <b>" suiting the alignment (CL_Aura_Fits), "off" none; "" its own
	IF_NUM
} insField_t;

static const struct {
	const char	*key;
	const char	*label;
	int			max;
} insFields[IF_NUM] = {
	{ "name",		"Name",			64 },
	{ "species",	"Species",		32 },
	{ "age",		"Age",			16 },
	{ "gender",		"Gender",		16 },
	{ "faction",	"Faction",		64 },
	{ "title",		"Title",		64 },
	{ "appearance",	"Appearance",	500 },
	{ "biography",	"Biography",	2000 },
	{ "ooc",		"OOC note",		200 },
	{ "pose",		"Pose",			96 },
	{ "blade",		"R G B",		16 },
	{ "sight",		"Sight",		16 },
	{ "alignment",	"Alignment",	8 },
	{ "aura",		"Aura",			16 },
};

// the sight traits, one at a time (C1B3R's SIGHTS), and what each is
static const struct {
	const char	*key;
	const char	*title;
	const char	*about;
} insSights[] = {
	{ "",				"None",					"Sees as anyone does" },
	{ "force",			"Blind: Force Sight",	"A Miraluka, a blind Jedi: the world as its edges, living beings glowing in the Force" },
	{ "protanopia",		"Protanopia",			"Colour blind, no red: reds and greens mixed up, reds dark" },
	{ "deuteranopia",	"Deuteranopia",			"Colour blind, no green: reds and greens mixed up" },
	{ "tritanopia",		"Tritanopia",			"Colour blind, no blue: blues and yellows mixed up" },
	{ "achromatopsia",	"Achromatopsia",		"No colour at all: the world in greys" },
};

// the alignments, one at a time (C1B3R's ALIGNMENTS); not set is neutral
static const struct {
	const char	*key;
	const char	*title;
} insAligns[] = {
	{ "light",		"Light Side" },
	{ "neutral",	"Neutral" },
	{ "dark",		"Dark Side" },
};

// aura colours that suit each alignment, to pick from (insAligns' order)
static const byte insAuraSwatches[3][6][3] = {
	{ { 130, 190, 255 }, { 120, 255, 230 }, { 140, 255, 140 }, { 255, 215, 90 }, { 200, 150, 255 }, { 255, 255, 255 } },
	{ { 255, 255, 255 }, { 225, 235, 255 }, { 255, 245, 225 }, { 230, 255, 235 }, { 240, 230, 255 }, { 235, 235, 235 } },
	{ { 230, 25, 25 }, { 150, 0, 20 }, { 90, 0, 0 }, { 70, 0, 90 }, { 50, 50, 60 }, { 0, 0, 0 } },
};
#define INS_FIELD_LEN	2001

// noticeable things: short lines, as many as C1B3R keeps (characters.py QUIRKS_MAX, QUIRK_LEN)
#define INS_QUIRKS		10
#define INS_QUIRK_LEN	101

// what can be kept from others: a field (its insField_t bit), the noticeable things, the carried items
#define IH_QUIRKS		IF_NUM
#define IH_ITEMS		( IF_NUM + 1 )
#define IH_NUM			( IF_NUM + 2 )
#define IH_BIT( i )		( 1 << ( i ) )

// the field typed in: a field, or a noticeable thing from INS_FOCUS_QUIRK
#define INS_FOCUS_QUIRK	100

typedef struct {
	char	kind[16];
	char	name[64];
} insItem_t;

// a character as C1B3R said it
typedef struct {
	qboolean	known;			// answered
	qboolean	none;			// no character: their game isn't linked
	qboolean	off;			// the character played keeps itself from Inspect (C1B3R's "off")
	int			version;
	char		fields[IF_NUM][INS_FIELD_LEN];
	char		quirks[INS_QUIRKS][INS_QUIRK_LEN];
	int			numQuirks;
	insItem_t	items[INS_ITEMS];
	int			numItems;
	int			hidden;			// yours: what others don't see (IH_BIT), as profile/get says
	qboolean	ownKnown;		// yours: profile/get answered
} insChar_t;

// what the hint knows of each player: whether they've a character, and its name
typedef struct {
	int		state;				// 0 not asked, 1 asked, 2 has one, 3 none
	char	slotName[MAX_INFO_VALUE];	// the player it was for (all of it: a coloured name is long), another in the slot asked again
	qboolean	linked;			// as C1B3R's list said when it was asked: linked since, asked again
	char	charName[64];
} insHint_t;

static struct {
	qboolean	open;
	int			font, titleFont;
	sfxHandle_t	clickSound;
	float		cursorX, cursorY;
	qboolean	click;
	float		clickX, clickY;

	int			client;			// whom
	insChar_t	ch;
	float		scroll;			// the panel, in pixels
	float		content;

	qboolean	editing;		// yours, its fields typed in
	int			page;			// 0 the profile, 1 noticeable things and privacy, 2 traits
	int			editWanted;		// /inspect edit: that page edited once your panel has come; -1 none
	char		edit[IF_NUM][INS_FIELD_LEN];
	char		editQuirks[INS_QUIRKS][INS_QUIRK_LEN];
	int			editNumQuirks;
	int			editHidden;
	int			focus;			// the field typed in, -1 none

	char		message[160];
	int			messageTime;
	qboolean	messageBad;
} ins;

static insHint_t	insHints[MAX_CLIENTS];
static struct {
	int		aimed, since;		// the player aimed at, from when
	int		asking;				// the client the request is for
} insHint;

static httpRequest_t insViewHttp, insSaveHttp, insHintHttp, insOwnHttp, insTraitHttp;
// your character's traits, for the game to show (its sight: cl_vision.cpp): asked once linked, again
// when your character changes (another played, its panel saved)
static struct {
	qboolean	known;
	char		session[64];	// the C1B3R session they were asked on: another, asked again
	int			speaks;			// and for whom it spoke (CL_Presence_Speaks): another, asked again
	int			retryTime;
} insTraits;
static int insViewFor = -1;		// the client the view request is for
static cvar_t *cl_inspectHint;
static cvar_t *cl_inspectOthers;	// the character played: 0 kept from Inspect (Characters keeps it per character)

/*
===============================================================================

Talking to C1B3R

===============================================================================
*/

static qboolean INS_IsMe( void );
static void INS_TraitsFrame( void );

static void INS_Message( const char *text, qboolean bad ) {
	Q_strncpyz( ins.message, text, sizeof( ins.message ) );
	for ( char *nl = strchr( ins.message, '\n' ); nl; nl = NULL )
		*nl = '\0';
	ins.messageTime = cls.realtime;
	ins.messageBad = bad;
}

static qboolean INS_Post( httpRequest_t *req, const char *path, const std::string &fields ) {
	const char *session = CL_Presence_Session();
	std::string body = "{\"session\":";

	if ( !session || req->state == HTTP_BUSY )
		return qfalse;
	CL_Presence_Json( body, session );
	body += fields + "}";
	return CL_Presence_Post( req, path, body );
}

static void INS_AskView( void ) {
	if ( insViewHttp.state == HTTP_BUSY )
		return;
	if ( INS_Post( &insViewHttp, "/v2/char/view", va( ",\"client\":%i", ins.client ) ) )
		insViewFor = ins.client;
}

// a line's tab-separated fields: how many
static int INS_Split( char *line, char **field, int max ) {
	int n = 0;

	for ( char *f = line; f && n < max; n++ ) {
		field[n] = f;
		f = strchr( f, '\t' );
		if ( f )
			*f++ = '\0';
	}
	return n;
}

// a hideable part by C1B3R's name for it, -1 none
static int INS_HideBit( const char *name ) {
	if ( !strcmp( name, "quirks" ) )
		return IH_QUIRKS;
	if ( !strcmp( name, "items" ) )
		return IH_ITEMS;
	for ( int i = 0; i < IF_NUM; i++ ) {
		if ( i != IF_POSE && i != IF_BLADE && i != IF_AURA && !strcmp( name, insFields[i].key ) )
			return i;
	}
	return -1;
}

static const char *INS_HideName( int bit ) {
	return bit == IH_QUIRKS ? "quirks" : bit == IH_ITEMS ? "items" : insFields[bit].key;
}

// field <name> <value>: the noticeable things are one value, a line each
static void INS_ReadField( insChar_t *ch, const char *key, const char *value ) {
	const std::string text = CL_Presence_Unfield( value );

	if ( !strcmp( key, "quirks" ) ) {
		size_t at = 0;

		ch->numQuirks = 0;
		while ( at <= text.size() && ch->numQuirks < INS_QUIRKS ) {
			size_t end = text.find( '\n', at );

			if ( end == std::string::npos )
				end = text.size();
			if ( end > at )
				Q_strncpyz( ch->quirks[ch->numQuirks++], text.substr( at, end - at ).c_str(), INS_QUIRK_LEN );
			at = end + 1;
		}
		return;
	}
	for ( int i = 0; i < IF_NUM; i++ ) {
		if ( !strcmp( key, insFields[i].key ) )
			Q_strncpyz( ch->fields[i], text.c_str(), sizeof( ch->fields[i] ) );
	}
}

// "none", or ok <version>, then: field <name> <value>, holster ..., item <id> <kind> <shown> <name> ...
static void INS_ReadView( const char *answer, insChar_t *ch ) {
	std::string all( answer );
	size_t at = 0;
	qboolean first = qtrue;

	memset( ch, 0, sizeof( *ch ) );
	ch->known = qtrue;
	while ( at < all.size() ) {
		size_t end = all.find( '\n', at );
		std::string text;
		char *f[8];

		if ( end == std::string::npos )
			end = all.size();
		text = all.substr( at, end - at );
		at = end + 1;
		std::vector<char> line( text.begin(), text.end() );
		line.push_back( '\0' );
		const int n = INS_Split( line.data(), f, 8 );

		if ( first ) {
			first = qfalse;
			if ( strcmp( f[0], "ok" ) ) {
				ch->none = qtrue;
				return;
			}
			ch->version = n > 1 ? atoi( f[1] ) : 0;
			continue;
		}
		if ( !strcmp( f[0], "off" ) ) {
			ch->off = qtrue;
		} else if ( !strcmp( f[0], "field" ) && n >= 3 ) {
			INS_ReadField( ch, f[1], f[2] );
		} else if ( !strcmp( f[0], "item" ) && n >= 5 && ch->numItems < INS_ITEMS ) {
			insItem_t *it = &ch->items[ch->numItems++];

			Q_strncpyz( it->kind, f[2], sizeof( it->kind ) );
			Q_strncpyz( it->name, CL_Presence_Unfield( f[4] ).c_str(), sizeof( it->name ) );
		}
	}
}

// yours as profile/get says it, all of it (what's kept from others too): field <name> <value>, hidden <name>
static void INS_ReadOwn( const char *answer, insChar_t *ch ) {
	std::string all( answer );
	size_t at = 0;

	memset( ch->fields, 0, sizeof( ch->fields ) );
	ch->numQuirks = 0;
	ch->hidden = 0;
	while ( at < all.size() ) {
		size_t end = all.find( '\n', at );
		char *f[4];

		if ( end == std::string::npos )
			end = all.size();
		std::string text = all.substr( at, end - at );
		at = end + 1;
		std::vector<char> line( text.begin(), text.end() );
		line.push_back( '\0' );
		const int n = INS_Split( line.data(), f, 4 );

		if ( !strcmp( f[0], "field" ) && n >= 3 ) {
			INS_ReadField( ch, f[1], f[2] );
		} else if ( !strcmp( f[0], "hidden" ) && n >= 2 ) {
			const int bit = INS_HideBit( f[1] );

			if ( bit >= 0 )
				ch->hidden |= IH_BIT( bit );
		}
	}
	ch->ownKnown = qtrue;
}

static void INS_AskOwn( void ) {
	if ( insOwnHttp.state != HTTP_BUSY )
		INS_Post( &insOwnHttp, "/v2/char/profile/get", "" );
}

// the panel saved: every field, empty ones too; the noticeable things, and what's kept from others
static void INS_Save( void ) {
	std::string fields = ",\"fields\":{";
	int n = 0;

	for ( int i = 0; i < IF_NUM; i++ ) {
		fields += va( "%s\"%s\":", i ? "," : "", insFields[i].key );
		CL_Presence_Json( fields, ins.edit[i] );
	}
	fields += ",\"quirks\":[";
	for ( int i = 0; i < ins.editNumQuirks; i++ ) {
		if ( !ins.editQuirks[i][0] )
			continue;
		if ( n++ )
			fields += ",";
		CL_Presence_Json( fields, ins.editQuirks[i] );
	}
	fields += "],\"hidden\":[";
	n = 0;
	for ( int i = 0; i < IH_NUM; i++ ) {
		if ( !( ins.editHidden & IH_BIT( i ) ) || ( i < IF_NUM && INS_HideBit( insFields[i].key ) < 0 ) )
			continue;
		if ( n++ )
			fields += ",";
		CL_Presence_Json( fields, INS_HideName( i ) );
	}
	fields += "]}";
	if ( !INS_Post( &insSaveHttp, "/v2/char/profile/set", fields ) )
		INS_Message( CL_Presence_Session() ? "Wait: still saving" : "Not connected to C1B3R", qtrue );
}

/*
===============================================================================

The hint under the crosshair

===============================================================================
*/

static insHint_t *INS_HintFor( int client ) {
	insHint_t *h = &insHints[client];

	// someone else in the slot now, or they've linked since
	if ( Q_stricmp( h->slotName, CL_PlayerSlotName( client ) ) || h->linked != CL_Presence_Linked( client ) ) {
		memset( h, 0, sizeof( *h ) );
		Q_strncpyz( h->slotName, CL_PlayerSlotName( client ), sizeof( h->slotName ) );
		h->linked = CL_Presence_Linked( client );
	}
	return h;
}

static void INS_HintFrame( void ) {
	const int aimed = cls.state == CA_ACTIVE ? CL_AimedPlayer( INS_HINT_RANGE ) : -1;

	if ( aimed != insHint.aimed ) {
		insHint.aimed = aimed;
		insHint.since = cls.realtime;
	}
	if ( aimed < 0 || !cl_inspectHint->integer || !cl_inspectOthers->integer || cls.realtime - insHint.since < INS_HINT_WAIT_MS )
		return;
	if ( INS_HintFor( aimed )->state == 0 && insHintHttp.state != HTTP_BUSY
		&& INS_Post( &insHintHttp, "/v2/char/view", va( ",\"client\":%i", aimed ) ) ) {
		insHints[aimed].state = 1;
		insHint.asking = aimed;
	}
}

void CL_Inspect_DrawHint( void ) {
	const insHint_t *h;
	vec4_t orange = { 1.0f, 0.55f, 0.1f, 0.9f };

	if ( !cl_inspectHint || !cl_inspectHint->integer || !cl_inspectOthers || !cl_inspectOthers->integer || cls.state != CA_ACTIVE || insHint.aimed < 0 || Key_GetCatcher()
		|| !Cvar_VariableIntegerValue( "cg_draw2D" ) || cls.realtime - insHint.since < INS_HINT_WAIT_MS )
		return;
	h = &insHints[insHint.aimed];
	if ( h->state != 2 )
		return;
	// only that they can be: a small orange [i]
	WG_TypedText( 0, SCREEN_HEIGHT / 2 + 14, SCREEN_WIDTH, "[i]", orange, cls.menuFont, 0.45f, qtrue, qtrue );
}

/*
===============================================================================

Each frame, and C1B3R's word that a character changed

===============================================================================
*/

static void INS_StartEdit( void );

void CL_Inspect_Frame( void ) {
	if ( HTTP_Poll( &insViewHttp ) ) {
		if ( insViewHttp.status == 200 && ins.open && insViewFor == ins.client ) {
			INS_ReadView( insViewHttp.answer, &ins.ch );
			// the hint knows too
			if ( ins.client >= 0 && ins.client < MAX_CLIENTS ) {
				insHint_t *h = INS_HintFor( ins.client );

				h->state = ins.ch.none || ins.ch.off ? 3 : 2;
				Q_strncpyz( h->charName, ins.ch.fields[IF_NAME], sizeof( h->charName ) );
			}
			// yours: all of it, what others don't see too
			if ( INS_IsMe() && !ins.ch.none )
				INS_AskOwn();
			else
				ins.editWanted = -1;
		} else if ( insViewHttp.status != 200 && ins.open ) {
			ins.ch.known = qtrue;
			ins.ch.none = qtrue;
			INS_Message( insViewHttp.answer[0] ? insViewHttp.answer : "C1B3R didn't answer", qtrue );
		}
	}
	if ( HTTP_Poll( &insOwnHttp ) && insOwnHttp.status == 200 && ins.open && INS_IsMe() && ins.ch.known && !ins.ch.none ) {
		INS_ReadOwn( insOwnHttp.answer, &ins.ch );
		CL_Vision_SetTrait( ins.ch.fields[IF_SIGHT] );
		// /inspect edit: edited now it's all here
		if ( ins.editWanted >= 0 && !ins.editing ) {
			INS_StartEdit();
			ins.page = ins.editWanted;
		}
		ins.editWanted = -1;
	}
	if ( HTTP_Poll( &insSaveHttp ) ) {
		if ( insSaveHttp.status == 200 ) {
			INS_Message( "Saved", qfalse );
			CL_Vision_SetTrait( ins.edit[IF_SIGHT] );		// seen at once (C1B3R's cmd:char asks it again too)
			ins.editing = qfalse;
			ins.focus = -1;
			INS_AskView();
		} else {
			INS_Message( insSaveHttp.answer[0] ? insSaveHttp.answer : "C1B3R didn't answer", qtrue );
		}
	}
	if ( HTTP_Poll( &insHintHttp ) && insHint.asking >= 0 && insHint.asking < MAX_CLIENTS ) {
		insHint_t *h = &insHints[insHint.asking];

		if ( insHintHttp.status == 200 ) {
			static insChar_t ch;

			INS_ReadView( insHintHttp.answer, &ch );
			h->state = ch.none || ch.off ? 3 : 2;
			Q_strncpyz( h->charName, ch.fields[IF_NAME], sizeof( h->charName ) );
		} else {
			h->state = 3;
		}
	}
	if ( ins.open && !ins.ch.known && CL_Presence_Session() )
		INS_AskView();
	INS_TraitsFrame();
	if ( cl_inspectHint )
		INS_HintFrame();
}

// your character's sight, from its whole panel (profile/get)
static void INS_ReadTraits( const char *answer ) {
	static insChar_t ch;

	INS_ReadOwn( answer, &ch );
	CL_Vision_SetTrait( ch.fields[IF_SIGHT] );
}

static void INS_TraitsFrame( void ) {
	const char *session = CL_Presence_Session();

	if ( HTTP_Poll( &insTraitHttp ) ) {
		if ( insTraitHttp.status == 200 ) {
			INS_ReadTraits( insTraitHttp.answer );
		} else {
			insTraits.known = qfalse;		// asked again in a while
			insTraits.retryTime = cls.realtime + 30000;
		}
	}
	if ( !session ) {
		insTraits.session[0] = '\0';
		return;
	}
	if ( strcmp( session, insTraits.session ) || insTraits.speaks != CL_Presence_Speaks() ) {
		Q_strncpyz( insTraits.session, session, sizeof( insTraits.session ) );
		insTraits.speaks = CL_Presence_Speaks();
		insTraits.known = qfalse;
		insTraits.retryTime = 0;
	}
	if ( !insTraits.known && cls.realtime >= insTraits.retryTime && insTraitHttp.state != HTTP_BUSY
		&& INS_Post( &insTraitHttp, "/v2/char/profile/get", "" ) )
		insTraits.known = qtrue;
}

// cmd:char/<client>/<version>: a character on this server changed
void CL_Inspect_CharHook( char **argv, int argc ) {
	int client;

	if ( argc < 1 || !argv[0][0] )
		return;
	client = atoi( argv[0] );
	if ( client < 0 || client >= MAX_CLIENTS )
		return;
	insHints[client].state = 0;
	if ( client == clc.clientNum )
		insTraits.known = qfalse;		// yours: its sight asked again
	if ( ins.open && ins.client == client && !ins.editing && ( argc < 2 || atoi( argv[1] ) != ins.ch.version ) )
		INS_AskView();
}

/*
===============================================================================

Drawing: the tools' look

===============================================================================
*/

static void INS_Fill( float x, float y, float w, float h, const float *color ) {
	re->SetColor( color );
	re->DrawStretchPic( x, y, w, h, 0, 0, 0, 0, cls.whiteShader );
	re->SetColor( NULL );
}

static void INS_Box( float x, float y, float w, float h, const float *fill ) {
	INS_Fill( x, y, w, h, fill );
	INS_Fill( x, y, w, 1, isBorder );
	INS_Fill( x, y + h - 1, w, 1, isBorder );
	INS_Fill( x, y, 1, h, isBorder );
	INS_Fill( x + w - 1, y, 1, h, isBorder );
}

// one line, colour codes in it drawn as colours (RPMod's too); cut with ... to fit w
static void INS_Text( float x, float y, float w, const char *text, const float *color, int font, float scale, qboolean centred ) {
	WG_TypedText( x, y, w, text, color, font, scale, centred, qtrue );
}

static qboolean INS_InRect( float x, float y, float w, float h ) {
	return (qboolean)( ins.cursorX >= x && ins.cursorX < x + w && ins.cursorY >= y && ins.cursorY < y + h );
}

static qboolean INS_Clicked( float x, float y, float w, float h ) {
	if ( !ins.click || ins.clickX < x || ins.clickX >= x + w || ins.clickY < y || ins.clickY >= y + h )
		return qfalse;
	ins.click = qfalse;
	if ( ins.clickSound )
		S_StartLocalSound( ins.clickSound, CHAN_LOCAL_SOUND );
	return qtrue;
}

static qboolean INS_Button( float x, float y, float w, const char *label, qboolean on, qboolean enabled ) {
	INS_Box( x, y, w, IS_CTRL_H, on ? isItemOn : enabled && INS_InRect( x, y, w, IS_CTRL_H ) ? isItemHover : isItem );
	INS_Text( x, y + 2, w, label, enabled ? isWhite : isDim, ins.font, IS_TEXT, qtrue );
	return enabled ? INS_Clicked( x, y, w, IS_CTRL_H ) : qfalse;
}

static void INS_Style( wgStyle_t *style ) {
	memset( style, 0, sizeof( *style ) );
	style->font = ins.font;
	style->scale = IS_TEXT;
	style->lineH = IS_LINE_H;
	style->padX = 4;
	style->padY = 2;
	style->fill = isField;
	style->border = isBorder;
	style->text = isWhite;
	style->dim = isDim;
}

// wrapped text from *y, moved down past it; only its lines between top and bottom drawn
static void INS_Para( float x, float *y, float w, const char *text, const float *color, float top, float bottom ) {
	wgStyle_t style;
	int lines, first, count;

	INS_Style( &style );
	lines = WG_TextLines( &style, text, w );
	first = *y < top ? (int)ceilf( ( top - *y ) / IS_LINE_H ) : 0;
	count = Q_min( lines - first, (int)( ( bottom - Q_max( *y, top ) ) / IS_LINE_H ) );
	if ( count > 0 && first < lines )
		WG_DrawText( &style, x, *y + first * IS_LINE_H, w, text, first, count, color );
	*y += lines * IS_LINE_H;
}

// one line, drawn only when it's between top and bottom
static void INS_Line( float x, float *y, float w, const char *text, const float *color, int font, float scale, float h, float top, float bottom ) {
	if ( *y >= top && *y + h <= bottom )
		INS_Text( x, *y, w, text, color, font, scale, qfalse );
	*y += h;
}

// a text field, known by its number
static void INS_Field( float x, float y, float w, float h, int which, qboolean box ) {
	wgStyle_t style;
	char *buf = ins.edit[which];
	const qboolean focused = (qboolean)( ins.focus == which );

	INS_Style( &style );
	INS_Box( x, y, w, h, isField );
	if ( focused )
		INS_Fill( x, y + h - 1, w, 1, isOrange );		// the one typed in
	if ( box )
		WG_TextBox( &style, x, y, w, h, buf, focused, insFields[which].label, ins.cursorX, ins.cursorY );
	else
		WG_Field( &style, x, y, w, h, buf, focused, insFields[which].label, ins.cursorX, ins.cursorY );
	// a field grows down while it's typed in; a box doesn't
	if ( INS_Clicked( x, y, w, box ? h : WG_FieldHeight( &style, w, h, buf, focused ) ) ) {
		if ( !focused )
			WG_EditReset();
		ins.focus = which;
		WG_FieldClick( buf, ins.clickX, ins.clickY );
	}
}

// each kind's picture, small
static void INS_Icon( const char *kind, float x, float y, float size ) {
	INS_Box( x, y, size, size, isField );
	if ( !Q_stricmp( kind, "hilt" ) ) {
		INS_Fill( x + size * 0.44f, y + size * 0.38f, size * 0.12f, size * 0.5f, isOrange );
		INS_Fill( x + size * 0.47f, y + size * 0.1f, size * 0.06f, size * 0.26f, isGreen );
	} else if ( !Q_stricmp( kind, "datapad" ) ) {
		INS_Fill( x + size * 0.28f, y + size * 0.15f, size * 0.44f, size * 0.7f, isOrange );
	} else {
		INS_Fill( x + size * 0.26f, y + size * 0.3f, size * 0.48f, size * 0.44f, isOrange );
	}
}

// a pose's animations: <emote>|<torso>|<legs>; "" when it has none
static void INS_PoseAnims( const char *pose, char *torso, char *legs ) {
	const char *a = strchr( pose, '|' ), *b = a ? strchr( a + 1, '|' ) : NULL;

	torso[0] = legs[0] = '\0';
	if ( !a )
		return;
	Q_strncpyz( torso, a + 1, b ? Q_min( MAX_QPATH, (int)( b - a ) ) : MAX_QPATH );
	if ( b )
		Q_strncpyz( legs, b + 1, MAX_QPATH );
}

// its emote's name: "" when it's the stance
static void INS_PoseEmote( const char *pose, char *out, int size ) {
	const char *a = strchr( pose, '|' );

	Q_strncpyz( out, pose, a ? Q_min( size, (int)( a - pose ) + 1 ) : size );
}

// "r g b", 0-255, as 0..1: qfalse when it isn't one
static qboolean INS_BladeRGB( const char *text, vec3_t rgb ) {
	int r, g, b;

	if ( sscanf( text, "%i %i %i", &r, &g, &b ) != 3 )
		return qfalse;
	VectorSet( rgb, Com_Clampi( 0, 255, r ) / 255.0f, Com_Clampi( 0, 255, g ) / 255.0f, Com_Clampi( 0, 255, b ) / 255.0f );
	return qtrue;
}

static qboolean INS_IsMe( void ) {
	return (qboolean)( ins.client == clc.clientNum );
}

// on your own panel: a part others don't see, said
static const char *INS_HidTag( int bit ) {
	return INS_IsMe() && ( ins.ch.hidden & IH_BIT( bit ) ) ? S_COLOR_GREY "  (hidden)" : "";
}

/*
===============================================================================

The window

===============================================================================
*/

// their character panel, scrolled
static void INS_DrawPanel( void ) {
	const float x = IS_RIGHT_X, w = IS_RIGHT_W, top = IS_TOP, bottom = IS_BOTTOM - ( INS_IsMe() ? IS_CTRL_H + 8 : 0 );
	const insChar_t *ch = &ins.ch;
	float y;
	char line[256];

	if ( !CL_Presence_Session() ) {
		INS_Text( x, top + 40, w, "Not connected to C1B3R", isOrange, ins.titleFont, IS_ITEM + 0.1f, qtrue );
		INS_Text( x, top + 64, w, "Character panels are kept there: /c1b3r says why", isDim, ins.font, IS_TEXT, qtrue );
		return;
	}
	if ( !ch->known ) {
		INS_Text( x, top + 40, w, "Asking C1B3R...", isDim, ins.font, IS_TEXT, qtrue );
		return;
	}
	if ( ch->none ) {
		INS_Text( x, top + 40, w, "No character panel", isOrange, ins.titleFont, IS_ITEM + 0.1f, qtrue );
		INS_Text( x, top + 64, w, INS_IsMe() ? "Link your game to C1B3R (/c1b3r link) to have one" : "Their game isn't linked to C1B3R, or hasn't this client",
			isDim, ins.font, IS_TEXT, qtrue );
		return;
	}
	if ( ch->off && !INS_IsMe() ) {
		INS_Text( x, top + 40, w, "This character can't be inspected", isOrange, ins.titleFont, IS_ITEM + 0.1f, qtrue );
		INS_Text( x, top + 64, w, "Its player keeps it from Inspect", isDim, ins.font, IS_TEXT, qtrue );
		return;
	}
	if ( INS_IsMe() && ch->off && !ch->ownKnown ) {
		INS_Text( x, top + 40, w, "Asking C1B3R...", isDim, ins.font, IS_TEXT, qtrue );
		return;
	}

	ins.scroll = Com_Clamp( 0, Q_max( 0.0f, ins.content - ( bottom - top ) ), ins.scroll );
	y = top - ins.scroll;
	if ( INS_IsMe() && ch->off )
		INS_Line( x, &y, w, S_COLOR_YELLOW "(Inspect is off)" S_COLOR_GREY "  others can't see this: " INS_CMD " on", isDim, ins.font, IS_SMALL, 14, top, bottom );
	INS_Line( x, &y, w, ch->fields[IF_NAME][0] ? va( "%s%s", ch->fields[IF_NAME], INS_HidTag( IF_NAME ) ) : "No name given",
		ch->fields[IF_NAME][0] ? isOrange : isDim, ins.titleFont, IS_ITEM + 0.15f, 24, top, bottom );
	if ( ch->fields[IF_TITLE][0] || ch->fields[IF_FACTION][0] ) {
		Com_sprintf( line, sizeof( line ), "%s%s%s%s%s", ch->fields[IF_TITLE], ch->fields[IF_TITLE][0] ? INS_HidTag( IF_TITLE ) : "",
			ch->fields[IF_TITLE][0] && ch->fields[IF_FACTION][0] ? S_COLOR_WHITE ", " : "", ch->fields[IF_FACTION],
			ch->fields[IF_FACTION][0] ? INS_HidTag( IF_FACTION ) : "" );
		INS_Line( x, &y, w, line, isWhite, ins.font, IS_TEXT, 16, top, bottom );
	}
	line[0] = '\0';
	for ( int i = IF_SPECIES; i <= IF_GENDER; i++ ) {
		if ( ch->fields[i][0] )
			Q_strcat( line, sizeof( line ), va( "%s" S_COLOR_GREY "%s: " S_COLOR_WHITE "%s%s", line[0] ? "     " : "", insFields[i].label,
				ch->fields[i], INS_HidTag( i ) ) );
	}
	if ( line[0] )
		INS_Line( x, &y, w, line, isWhite, ins.font, IS_TEXT, 16, top, bottom );
	if ( CL_Vision_TraitTitle( ch->fields[IF_SIGHT] )[0] )
		INS_Line( x, &y, w, va( S_COLOR_GREY "Sight: " S_COLOR_WHITE "%s%s", CL_Vision_TraitTitle( ch->fields[IF_SIGHT] ), INS_HidTag( IF_SIGHT ) ),
			isWhite, ins.font, IS_TEXT, 16, top, bottom );
	for ( int i = 0; i < (int)ARRAY_LEN( insAligns ); i++ ) {
		if ( !Q_stricmp( ch->fields[IF_ALIGN], insAligns[i].key ) )
			INS_Line( x, &y, w, va( S_COLOR_GREY "Alignment: " S_COLOR_WHITE "%s%s", insAligns[i].title, INS_HidTag( IF_ALIGN ) ),
				isWhite, ins.font, IS_TEXT, 16, top, bottom );
	}
	y += 6;
	for ( int i = IF_APPEARANCE; i <= IF_BIOGRAPHY; i++ ) {
		if ( ch->fields[i][0] ) {
			INS_Line( x, &y, w, va( "%s%s", insFields[i].label, INS_HidTag( i ) ), isOrange, ins.font, IS_TEXT, 14, top, bottom );
			INS_Para( x + 6, &y, w - 6, ch->fields[i], isWhite, top, bottom );
			y += 8;
		}
		// what anyone would notice, after how they look
		if ( i == IF_APPEARANCE && ch->numQuirks ) {
			INS_Line( x, &y, w, va( "Noticeable%s", INS_HidTag( IH_QUIRKS ) ), isOrange, ins.font, IS_TEXT, 14, top, bottom );
			for ( int q = 0; q < ch->numQuirks; q++ ) {
				const float at = y;

				INS_Para( x + 16, &y, w - 16, ch->quirks[q], isWhite, top, bottom );
				if ( at >= top && at + IS_LINE_H <= bottom )
					INS_Fill( x + 7, at + 5, 4, 4, isOrange );
			}
			y += 8;
		}
	}
	if ( INS_IsMe() && ( ch->hidden & IH_BIT( IH_ITEMS ) ) ) {
		INS_Line( x, &y, w, "Carries" S_COLOR_GREY "  (hidden from others)", isOrange, ins.font, IS_TEXT, 16, top, bottom );
		y += 4;
	} else if ( ch->numItems ) {
		INS_Line( x, &y, w, "Carries", isOrange, ins.font, IS_TEXT, 16, top, bottom );
		for ( int i = 0; i < ch->numItems; i++ ) {
			if ( y >= top && y + 16 <= bottom ) {
				INS_Icon( ch->items[i].kind, x + 6, y, 14 );
				INS_Text( x + 26, y, w - 26, ch->items[i].name, isWhite, ins.font, IS_TEXT, qfalse );
			}
			y += 17;
		}
		y += 6;
	}
	if ( CL_Holster_Missing( ins.client )[0] ) {
		INS_Line( x, &y, w, "Worn, but you haven't the model", isDim, ins.font, IS_TEXT, 14, top, bottom );
		INS_Para( x + 6, &y, w - 6, CL_Holster_Missing( ins.client ), isDim, top, bottom );
		y += 8;
	}
	if ( ch->fields[IF_OOC][0] ) {
		INS_Line( x, &y, w, va( "OOC%s", INS_HidTag( IF_OOC ) ), isDim, ins.font, IS_TEXT, 14, top, bottom );
		INS_Para( x + 6, &y, w - 6, ch->fields[IF_OOC], isDim, top, bottom );
	}
	if ( y + ins.scroll - top <= 34 && !ch->numItems )
		INS_Line( x, &y, w, INS_IsMe() ? "Nothing written yet: Edit fills it in" : "Nothing written yet", isDim, ins.font, IS_TEXT, 16, top, bottom );
	ins.content = y + ins.scroll - top;
	if ( ins.content > bottom - top ) {
		const float h = bottom - top;

		INS_Fill( x + w + 4, top, 3, h, isItem );
		INS_Fill( x + w + 4, top + h * ins.scroll / ins.content, 3, Q_max( 8.0f, h * h / ins.content ), isOrange );
	}
}

// the next or the last emote for the pose; the stance before the first
static void INS_StepPose( int dir ) {
	char emote[64];
	const int count = CL_EmotePreview_Count();
	int at = -1;

	INS_PoseEmote( ins.edit[IF_POSE], emote, sizeof( emote ) );
	for ( int i = 0; i < count && emote[0]; i++ ) {
		if ( !Q_stricmp( CL_EmotePreview_Name( i ), emote ) )
			at = i;
	}
	at += dir;
	if ( at < -1 )
		at = count - 1;
	else if ( at >= count )
		at = -1;
	if ( at < 0 ) {
		ins.edit[IF_POSE][0] = '\0';
		return;
	}
	{
		const char *name = CL_EmotePreview_Name( at ), *torso = CL_EmotePreview_Anim( name ), *legs = CL_EmotePreview_Legs( name );

		Com_sprintf( ins.edit[IF_POSE], insFields[IF_POSE].max + 1, "%s|%s|%s", name, torso ? torso : "", legs ? legs : "" );
	}
}

// under your model, while it's edited: the pose it plays and its blades' colour
static void INS_DrawLook( float y ) {
	static const struct {
		const char	*name;
		int			r, g, b;
	} swatches[] = {
		{ "red", 255, 40, 40 }, { "orange", 255, 128, 20 }, { "yellow", 255, 240, 40 }, { "green", 40, 255, 40 },
		{ "blue", 40, 100, 255 }, { "purple", 190, 40, 255 }, { "white", 255, 255, 255 },
	};
	const float x = IS_MODEL_X, w = IS_MODEL_W, label = 38;
	char emote[64];
	vec3_t rgb;

	// the pose: one of RPMod's emotes, or the stance
	INS_PoseEmote( ins.edit[IF_POSE], emote, sizeof( emote ) );
	INS_Text( x, y + 2, label, "Pose", isOrange, ins.font, IS_SMALL, qfalse );
	if ( INS_Button( x + label, y, 18, "<", qfalse, qtrue ) )
		INS_StepPose( -1 );
	INS_Box( x + label + 20, y, w - label - 40, IS_CTRL_H, isField );
	INS_Text( x + label + 20, y + 2, w - label - 40, emote[0] ? emote : "Stance", emote[0] ? isWhite : isDim, ins.font, IS_TEXT, qtrue );
	if ( INS_Button( x + w - 18, y, 18, ">", qfalse, qtrue ) )
		INS_StepPose( 1 );
	y += IS_CTRL_H + 5;

	// the blades: typed, or picked from the swatches; Off for none lit
	INS_Text( x, y + 2, label, "Blade", isOrange, ins.font, IS_SMALL, qfalse );
	INS_Field( x + label, y, w - label - 64, IS_CTRL_H, IF_BLADE, qfalse );
	if ( INS_BladeRGB( ins.edit[IF_BLADE], rgb ) ) {
		const float c[4] = { rgb[0], rgb[1], rgb[2], 1.0f };

		INS_Box( x + w - 60, y, 22, IS_CTRL_H, c );
	}
	if ( INS_Button( x + w - 34, y, 34, "Off", (qboolean)!ins.edit[IF_BLADE][0], qtrue ) ) {
		ins.edit[IF_BLADE][0] = '\0';
		if ( ins.focus == IF_BLADE )
			ins.focus = -1;
	}
	y += IS_CTRL_H + 5;
	{
		const float sw = ( w - ( ARRAY_LEN( swatches ) - 1 ) * 3 ) / ARRAY_LEN( swatches );

		for ( int i = 0; i < (int)ARRAY_LEN( swatches ); i++ ) {
			const float sx = x + i * ( sw + 3 );
			const float c[4] = { swatches[i].r / 255.0f, swatches[i].g / 255.0f, swatches[i].b / 255.0f, 1.0f };

			INS_Box( sx, y, sw, 12, c );
			if ( INS_InRect( sx, y, sw, 12 ) )
				INS_Fill( sx, y + 11, sw, 1, isWhite );
			if ( INS_Clicked( sx, y, sw, 12 ) )
				Com_sprintf( ins.edit[IF_BLADE], insFields[IF_BLADE].max + 1, "%i %i %i", swatches[i].r, swatches[i].g, swatches[i].b );
		}
	}
}

#define IS_EYE		14.0f

// whether others see a part: an open eye (orange) or a shut one (a dim line); hovered, it's said
static void INS_Eye( float x, float y, int bit ) {
	const qboolean hidden = (qboolean)( ( ins.editHidden & IH_BIT( bit ) ) != 0 );
	static const float isShut[4] = { 0.45f, 0.45f, 0.5f, 1.0f };

	INS_Box( x, y + 1, IS_EYE, IS_EYE, INS_InRect( x, y + 1, IS_EYE, IS_EYE ) ? isItemHover : isItem );
	if ( hidden ) {
		INS_Fill( x + 3, y + 1 + IS_EYE * 0.5f, IS_EYE - 6, 2, isShut );
	} else {
		INS_Fill( x + 3, y + 1 + IS_EYE * 0.5f - 1, IS_EYE - 6, 2, isOrange );
		INS_Fill( x + IS_EYE * 0.5f - 2, y + 1 + IS_EYE * 0.5f - 3, 4, 6, isOrange );
	}
	if ( INS_InRect( x, y + 1, IS_EYE, IS_EYE ) && !( ins.message[0] && cls.realtime - ins.messageTime < INS_MESSAGE_MS ) )
		INS_Text( IS_MODEL_X, IS_Y + IS_H - 20, IS_W - 24, hidden ? "Hidden: only you see it. Click to show it to others"
			: "Seen by everyone who inspects you. Click to keep it to yourself", isDim, ins.font, IS_TEXT, qfalse );
	if ( INS_Clicked( x, y + 1, IS_EYE, IS_EYE ) )
		ins.editHidden ^= IH_BIT( bit );
}

// a one-line field with its eye beside it
static void INS_EyeField( float x, float y, float w, int which ) {
	INS_Field( x, y, w - IS_EYE - 3, IS_CTRL_H, which, qfalse );
	INS_Eye( x + w - IS_EYE, y, which );
}

// yours, typed in: the profile
static void INS_DrawEditProfile( float y ) {
	const float x = IS_RIGHT_X, w = IS_RIGHT_W, half = ( w - 8 ) * 0.5f;

	INS_EyeField( x, y, w, IF_NAME );
	y += IS_CTRL_H + 5;
	INS_EyeField( x, y, half, IF_SPECIES );
	INS_EyeField( x + half + 8, y, half, IF_AGE );
	y += IS_CTRL_H + 5;
	INS_EyeField( x, y, half, IF_GENDER );
	INS_EyeField( x + half + 8, y, half, IF_FACTION );
	y += IS_CTRL_H + 5;
	INS_EyeField( x, y, w, IF_TITLE );
	y += IS_CTRL_H + 7;
	INS_Text( x, y, w - IS_EYE, "Appearance", isOrange, ins.font, IS_SMALL, qfalse );
	INS_Eye( x + w - IS_EYE, y - 3, IF_APPEARANCE );
	y += 13;
	INS_Field( x, y, w, 50, IF_APPEARANCE, qtrue );
	y += 55;
	INS_Text( x, y, w - IS_EYE, va( "Biography" S_COLOR_GREY "  (%i of %i)", (int)strlen( ins.edit[IF_BIOGRAPHY] ), insFields[IF_BIOGRAPHY].max ),
		isOrange, ins.font, IS_SMALL, qfalse );
	INS_Eye( x + w - IS_EYE, y - 3, IF_BIOGRAPHY );
	y += 13;
	INS_Field( x, y, w, IS_BOTTOM - IS_CTRL_H - 8 - 50 - y, IF_BIOGRAPHY, qtrue );
	y = IS_BOTTOM - IS_CTRL_H - 8 - 44;
	INS_Text( x, y, w - IS_EYE, "OOC note: anything out of character (how to reach you, what you're up for)", isOrange, ins.font, IS_SMALL, qfalse );
	INS_Eye( x + w - IS_EYE, y - 3, IF_OOC );
	y += 13;
	INS_Field( x, y, w, IS_CTRL_H, IF_OOC, qfalse );
}

static void INS_FocusQuirk( int q ) {
	if ( ins.focus != INS_FOCUS_QUIRK + q )
		WG_EditReset();
	ins.focus = INS_FOCUS_QUIRK + q;
}

// yours, typed in: what anyone would notice, and what others see at all
static void INS_DrawEditNoticeable( float y ) {
	const float x = IS_RIGHT_X, w = IS_RIGHT_W;
	wgStyle_t style;

	INS_Style( &style );
	INS_Text( x, y, w - IS_EYE, va( "Noticeable things" S_COLOR_GREY "  (%i of %i)", ins.editNumQuirks, INS_QUIRKS ), isOrange, ins.font, IS_SMALL, qfalse );
	INS_Eye( x + w - IS_EYE, y - 3, IH_QUIRKS );
	y += 13;
	INS_Text( x, y, w, "What anyone would notice: a scar, a limp, an accent, a smell of engine oil", isDim, ins.font, IS_SMALL, qfalse );
	y += 15;
	for ( int q = 0; q < ins.editNumQuirks; q++ ) {
		char *buf = ins.editQuirks[q];
		const qboolean focused = (qboolean)( ins.focus == INS_FOCUS_QUIRK + q );
		const float fw = w - 24;

		INS_Fill( x + 2, y + 6, 4, 4, isOrange );
		INS_Box( x + 10, y, fw - 10, IS_CTRL_H, isField );
		if ( focused )
			INS_Fill( x + 10, y + IS_CTRL_H - 1, fw - 10, 1, isOrange );
		WG_Field( &style, x + 10, y, fw - 10, IS_CTRL_H, buf, focused, "A noticeable thing", ins.cursorX, ins.cursorY );
		if ( INS_Clicked( x + 10, y, fw - 10, WG_FieldHeight( &style, fw - 10, IS_CTRL_H, buf, focused ) ) ) {
			INS_FocusQuirk( q );
			WG_FieldClick( buf, ins.clickX, ins.clickY );
		}
		// taken out: the ones after it move up
		if ( INS_Button( x + w - 20, y, 20, "x", qfalse, qtrue ) ) {
			memmove( ins.editQuirks[q], ins.editQuirks[q + 1], ( ins.editNumQuirks - q - 1 ) * INS_QUIRK_LEN );
			ins.editNumQuirks--;
			ins.editQuirks[ins.editNumQuirks][0] = '\0';
			ins.focus = -1;
			WG_EditReset();
			break;
		}
		y += IS_CTRL_H + 4;
	}
	if ( ins.editNumQuirks < INS_QUIRKS && INS_Button( x + 10, y, 120, "Add one", qfalse, qtrue ) ) {
		ins.editQuirks[ins.editNumQuirks][0] = '\0';
		INS_FocusQuirk( ins.editNumQuirks++ );
	}
	y += IS_CTRL_H + 14;

	INS_Text( x, y, w, "What others see", isOrange, ins.font, IS_SMALL, qfalse );
	y += 15;
	INS_Eye( x, y - 1, IH_ITEMS );
	INS_Text( x + IS_EYE + 6, y, w - IS_EYE - 6, "The items you carry  " S_COLOR_GREY "(which ones: Show on Inspect in /inventory)", isWhite, ins.font, IS_SMALL, qfalse );
	y += 18;
	INS_Text( x, y, w, "Each field's eye on the Profile page keeps it to yourself. Hidden parts stay saved:", isDim, ins.font, IS_SMALL, qfalse );
	y += 12;
	INS_Text( x, y, w, "only you see them, marked (hidden), and you can show them again at any time.", isDim, ins.font, IS_SMALL, qfalse );
}

// yours, ticked: traits, one sight at a time, one alignment
static void INS_DrawEditTraits( float y ) {
	const float x = IS_RIGHT_X, w = IS_RIGHT_W, box = 12;

	INS_Text( x, y, w - IS_EYE, "Sight", isOrange, ins.font, IS_SMALL, qfalse );
	INS_Eye( x + w - IS_EYE, y - 3, IF_SIGHT );
	y += 13;
	INS_Text( x, y, w, "How your character sees: the game shows you the world that way", isDim, ins.font, IS_SMALL, qfalse );
	y += 17;
	for ( int i = 0; i < (int)ARRAY_LEN( insSights ); i++ ) {
		const qboolean on = (qboolean)!Q_stricmp( ins.edit[IF_SIGHT], insSights[i].key );
		const float h = 25;

		if ( INS_InRect( x, y - 2, w, h - 2 ) )
			INS_Fill( x, y - 2, w, h - 2, isItem );
		INS_Box( x + 4, y + 2, box, box, on ? isItemOn : isField );
		if ( on )
			INS_Fill( x + 7, y + 5, box - 6, box - 6, isOrange );
		INS_Text( x + box + 12, y, w - box - 12, insSights[i].title, on ? isOrange : isWhite, ins.font, IS_TEXT, qfalse );
		INS_Text( x + box + 12, y + 13, w - box - 12, insSights[i].about, isDim, ins.font, IS_SMALL, qfalse );
		if ( INS_Clicked( x, y - 2, w, h - 2 ) )
			Q_strncpyz( ins.edit[IF_SIGHT], insSights[i].key, insFields[IF_SIGHT].max + 1 );
		y += h;
	}
	y += 2;
	INS_Text( x, y, w, "A visor (gear in /inventory) shows its own while worn; /vision tries any out.", isDim, ins.font, IS_SMALL, qfalse );

	// the alignment: three side by side, none ticked is neutral
	y += 18;
	INS_Text( x, y, w - IS_EYE, "Alignment", isOrange, ins.font, IS_SMALL, qfalse );
	INS_Eye( x + w - IS_EYE, y - 3, IF_ALIGN );
	y += 13;
	INS_Text( x, y, w, "The side of the Force you lean to: your aura's colour to Force Sense", isDim, ins.font, IS_SMALL, qfalse );
	y += 16;
	for ( int i = 0; i < (int)ARRAY_LEN( insAligns ); i++ ) {
		const float cw = w / ARRAY_LEN( insAligns ), cx = x + i * cw, h = 18;
		const qboolean on = (qboolean)( !Q_stricmp( ins.edit[IF_ALIGN], insAligns[i].key )
			|| ( !ins.edit[IF_ALIGN][0] && !strcmp( insAligns[i].key, "neutral" ) ) );

		if ( INS_InRect( cx, y - 2, cw - 4, h ) )
			INS_Fill( cx, y - 2, cw - 4, h, isItem );
		INS_Box( cx + 4, y + 1, box, box, on ? isItemOn : isField );
		if ( on )
			INS_Fill( cx + 7, y + 4, box - 6, box - 6, isOrange );
		INS_Text( cx + box + 10, y, cw - box - 14, insAligns[i].title, on ? isOrange : isWhite, ins.font, IS_TEXT, qfalse );
		if ( INS_Clicked( cx, y - 2, cw - 4, h ) )
			Q_strncpyz( ins.edit[IF_ALIGN], insAligns[i].key, insFields[IF_ALIGN].max + 1 );
	}

	// the aura's colour: typed, or picked from those suiting the alignment; its own; off for a droid
	y += 24;
	{
		const char *align = ins.edit[IF_ALIGN][0] ? ins.edit[IF_ALIGN] : "neutral";
		const int side = !Q_stricmp( align, "light" ) ? 0 : !Q_stricmp( align, "dark" ) ? 2 : 1;
		const char *aura = ins.edit[IF_AURA];
		const qboolean off = (qboolean)!Q_stricmp( aura, "off" );
		const float label = 34, field = 84, sw = 16;
		vec3_t rgb;
		int r, g, b;

		INS_Text( x, y + 2, label, "Aura", isOrange, ins.font, IS_SMALL, qfalse );
		INS_Field( x + label, y, field, IS_CTRL_H, IF_AURA, qfalse );
		if ( !off ) {
			if ( !INS_BladeRGB( aura, rgb ) )
				CL_Aura_OwnColor( align, rgb );
			const float c[4] = { rgb[0], rgb[1], rgb[2], 1.0f };

			INS_Box( x + label + field + 4, y, 22, IS_CTRL_H, c );
		}
		if ( INS_Button( x + label + field + 30, y, 76, "Own colour", (qboolean)!aura[0], qtrue ) ) {
			ins.edit[IF_AURA][0] = '\0';
			if ( ins.focus == IF_AURA )
				ins.focus = -1;
		}
		if ( INS_Button( x + label + field + 110, y, w - label - field - 110, "Off (droid)", off, qtrue ) ) {
			Q_strncpyz( ins.edit[IF_AURA], "off", insFields[IF_AURA].max + 1 );
			if ( ins.focus == IF_AURA )
				ins.focus = -1;
		}
		y += IS_CTRL_H + 5;
		for ( int i = 0; i < 6; i++ ) {
			const byte *s = insAuraSwatches[side][i];
			const float sx = x + i * ( sw + 3 );
			const float c[4] = { s[0] / 255.0f, s[1] / 255.0f, s[2] / 255.0f, 1.0f };

			INS_Box( sx, y, sw, 12, c );
			if ( INS_InRect( sx, y, sw, 12 ) )
				INS_Fill( sx, y + 11, sw, 1, isWhite );
			if ( INS_Clicked( sx, y, sw, 12 ) )
				Com_sprintf( ins.edit[IF_AURA], insFields[IF_AURA].max + 1, "%i %i %i", s[0], s[1], s[2] );
		}
		{
			const float hx = x + 6 * ( sw + 3 ) + 6;

			if ( off )
				INS_Text( hx, y, w - ( hx - x ), "No aura at all: a droid", isDim, ins.font, IS_SMALL, qfalse );
			else if ( aura[0] && sscanf( aura, "%i %i %i", &r, &g, &b ) == 3 && !CL_Aura_Fits( align, r, g, b ) )
				INS_Text( hx, y, w - ( hx - x ), va( "Not a %s colour: your own shows", insAligns[side].title ), isYellow, ins.font, IS_SMALL, qfalse );
			else
				INS_Text( hx, y, w - ( hx - x ), side == 0 ? "Bright colours, not red" : side == 2 ? "Dark colours, red, black"
					: "White, or very faint colours", isDim, ins.font, IS_SMALL, qfalse );
		}
	}
}

// yours, typed in: three pages
static void INS_DrawEdit( void ) {
	static const char *pages[] = { "Profile", "Noticeable & privacy", "Traits" };
	static const float widths[] = { 0.25f, 0.5f, 0.25f };
	const float x = IS_RIGHT_X, w = IS_RIGHT_W - 12;
	float at = x;

	for ( int p = 0; p < (int)ARRAY_LEN( pages ); p++ ) {
		if ( INS_Button( at, IS_TOP - 4, w * widths[p], pages[p], (qboolean)( ins.page == p ), qtrue ) && ins.page != p ) {
			ins.page = p;
			ins.focus = -1;
			WG_EditReset();
		}
		at += w * widths[p] + 6;
	}
	if ( ins.page == 0 )
		INS_DrawEditProfile( IS_TOP + IS_CTRL_H + 4 );
	else if ( ins.page == 1 )
		INS_DrawEditNoticeable( IS_TOP + IS_CTRL_H + 8 );
	else
		INS_DrawEditTraits( IS_TOP + IS_CTRL_H + 8 );
}

static void INS_Close( void ) {
	if ( !ins.open )
		return;
	ins.open = qfalse;
	ins.editing = qfalse;
	ins.focus = -1;
	CL_Presets_FreeCharacter();
	Key_SetCatcher( Key_GetCatcher() & ~KEYCATCH_INSPECT );
}

void CL_Inspect_Close( void ) {
	INS_Close();
}

static void INS_StartEdit( void ) {
	ins.editing = qtrue;
	ins.page = 0;
	ins.focus = IF_NAME;
	WG_EditReset();
	for ( int i = 0; i < IF_NUM; i++ )
		Q_strncpyz( ins.edit[i], ins.ch.fields[i], insFields[i].max + 1 );
	memcpy( ins.editQuirks, ins.ch.quirks, sizeof( ins.editQuirks ) );
	ins.editNumQuirks = ins.ch.numQuirks;
	ins.editHidden = ins.ch.hidden;
}

void CL_Inspect_Draw( void ) {
	char model[MAX_QPATH], saber1[MAX_QPATH], saber2[MAX_QPATH];
	const char *error;

	if ( !ins.open )
		return;
	// they left
	if ( !CL_PlayerSlotName( ins.client )[0] ) {
		INS_Close();
		return;
	}
	INS_Box( IS_X, IS_Y, IS_W, IS_H, isPanel );
	INS_Text( IS_MODEL_X, IS_Y + 8, 120, INS_IsMe() ? "YOU" : "INSPECT", isOrange, ins.titleFont, IS_ITEM + 0.2f, qfalse );
	INS_Text( IS_MODEL_X + 110, IS_Y + 12, IS_W - 200, CL_PlayerSlotName( ins.client ), isWhite, ins.font, IS_TEXT, qfalse );
	if ( INS_Button( IS_X + IS_W - 12 - 56, IS_Y + 10, 56, "Close", qfalse, qtrue ) ) {
		INS_Close();
		return;
	}

	// their model, turning slowly: posed, its blades lit, as their panel says (yours as you type it)
	Q_strncpyz( model, CL_PlayerInfo( ins.client, "model" ), sizeof( model ) );
	Q_strncpyz( saber1, CL_PlayerInfo( ins.client, "st" ), sizeof( saber1 ) );
	Q_strncpyz( saber2, CL_PlayerInfo( ins.client, "st2" ), sizeof( saber2 ) );
	{
		const char *pose = ins.editing ? ins.edit[IF_POSE] : ins.ch.fields[IF_POSE];
		const char *blade = ins.editing ? ins.edit[IF_BLADE] : ins.ch.fields[IF_BLADE];
		const float modelBottom = ins.editing ? IS_BOTTOM - 74 : IS_BOTTOM;
		char torso[MAX_QPATH], legs[MAX_QPATH];
		vec3_t rgb;
		const qboolean lit = INS_BladeRGB( blade, rgb );

		INS_PoseAnims( pose, torso, legs );
		INS_Box( IS_MODEL_X, IS_TOP - 4, IS_MODEL_W, modelBottom - IS_TOP + 4, isField );
		CL_Presets_DrawCharacter( model, saber1, saber2, torso, legs, lit ? rgb : NULL, IS_MODEL_X + 1, IS_TOP - 3, IS_MODEL_W - 2,
			modelBottom - IS_TOP + 2, (float)( cls.realtime % 20000 ) * 0.018f, CL_Holster_DrawOn, (void *)(intptr_t)ins.client );
		if ( ( error = CL_Presets_CharacterError() ) != NULL )
			INS_Text( IS_MODEL_X, ( IS_TOP + modelBottom ) * 0.5f, IS_MODEL_W, error, isDim, ins.font, IS_SMALL, qtrue );
		if ( ins.editing )
			INS_DrawLook( modelBottom + 6 );
	}

	if ( ins.editing )
		INS_DrawEdit();
	else
		INS_DrawPanel();

	// yours: edited and saved here
	if ( INS_IsMe() && ins.ch.known && !ins.ch.none ) {
		const float by = IS_BOTTOM - IS_CTRL_H;

		if ( ins.editing ) {
			if ( INS_Button( IS_RIGHT_X, by, 80, "Cancel", qfalse, qtrue ) ) {
				ins.editing = qfalse;
				ins.focus = -1;
			}
			if ( INS_Button( IS_RIGHT_X + IS_RIGHT_W - 120, by, 120, insSaveHttp.state == HTTP_BUSY ? "Saving..." : "Save", qtrue, qtrue ) ) {
				ins.focus = -1;
				INS_Save();
			}
		} else if ( INS_Button( IS_RIGHT_X + IS_RIGHT_W - 120, by, 120, ins.ch.ownKnown ? "Edit" : "Asking C1B3R...", qfalse, ins.ch.ownKnown ) ) {
			INS_StartEdit();		// only once all of it is known: what's hidden too, or Save would show it
		}
	}

	if ( ins.message[0] && cls.realtime - ins.messageTime < INS_MESSAGE_MS )
		INS_Text( IS_MODEL_X, IS_Y + IS_H - 20, IS_W - 24, ins.message, ins.messageBad ? isYellow : isGreen, ins.font, IS_TEXT, qfalse );
	else if ( !ins.editing )
		INS_Text( IS_MODEL_X, IS_Y + IS_H - 20, IS_W - 24, INS_IsMe() ? "Everyone with this client sees this when they inspect you."
			: "Kept by C1B3R for their RPMod account.", isDim, ins.font, IS_TEXT, qfalse );
	ins.click = qfalse;
	WG_DrawOverlay();
	re->SetColor( NULL );
	re->DrawStretchPic( ins.cursorX, ins.cursorY, 32, 32, 0, 0, 1, 1, cls.cursorShader );
}

static void INS_Open( int client ) {
	if ( cls.state != CA_ACTIVE || !cls.cgameStarted ) {
		Com_Printf( "Inspect: join a server first\n" );
		return;
	}
	if ( client < 0 || client >= MAX_CLIENTS || !CL_PlayerSlotName( client )[0] ) {
		Com_Printf( "Inspect: nobody's there\n" );
		return;
	}
	if ( !ins.open ) {
		CL_ModelManager_Close();
		CL_NpcManager_Close();
		CL_ShaderManager_Close();
		CL_EffectManager_Close();
		CL_Storyteller_Close();
		CL_RpCinematic_EditorClose();
		CL_MapEditor_Close();
		CL_SoundManager_Close();
		CL_AnimManager_Close();
		CL_Presets_Close();
		CL_AssetManager_Close();
		CL_RadialMenu_CloseSettings();
		CL_Languages_Close();
		CL_SpecialMoves_Close();
		CL_ChatLog_Close();
		CL_Inventory_Close();
		CL_Holster_Close();
		CL_Characters_Close();
		CL_Datapad_Close();

		ins.font = re->RegisterFont( "arialnb" );
		if ( !ins.font )
			ins.font = cls.menuFont;
		ins.titleFont = re->RegisterFont( "ergoec" );
		if ( !ins.titleFont )
			ins.titleFont = ins.font;
		ins.clickSound = S_RegisterSound( "sound/interface/button1.wav" );
		ins.cursorX = SCREEN_WIDTH * 0.5f;
		ins.cursorY = SCREEN_HEIGHT * 0.5f;
		Key_SetCatcher( Key_GetCatcher() | KEYCATCH_INSPECT );
	}
	ins.open = qtrue;
	ins.click = qfalse;
	ins.client = client;
	ins.scroll = 0;
	ins.editing = qfalse;
	ins.editWanted = -1;
	ins.focus = -1;
	memset( &ins.ch, 0, sizeof( ins.ch ) );
	if ( !CL_Presence_Session() )
		ins.ch.known = qtrue;
}

/*
===============================================================================

Keys, the mouse, and the command

===============================================================================
*/

static qboolean INS_IsToggleKey( int key ) {
	const char *binding = Key_GetBinding( key );

	return (qboolean)( VALIDSTRING( binding ) && !Q_stricmp( binding, INS_CMD ) );
}

// the text typed in, and its size; NULL none
static char *INS_FocusBuf( int *size ) {
	if ( ins.focus >= INS_FOCUS_QUIRK ) {
		const int q = ins.focus - INS_FOCUS_QUIRK;

		*size = INS_QUIRK_LEN;
		return q < ins.editNumQuirks ? ins.editQuirks[q] : NULL;
	}
	if ( ins.focus < 0 || ins.focus >= IF_NUM )
		return NULL;
	*size = insFields[ins.focus].max + 1;
	return ins.edit[ins.focus];
}

void CL_Inspect_KeyEvent( int key, qboolean down ) {
	if ( !ins.open || !down )
		return;
	if ( key == A_MOUSE1 ) {
		ins.click = qtrue;
		ins.clickX = ins.cursorX;
		ins.clickY = ins.cursorY;
		return;
	}
	if ( ins.editing && ins.focus >= 0 ) {
		int size;
		char *buf = INS_FocusBuf( &size );
		const qboolean box = (qboolean)( ins.focus == IF_APPEARANCE || ins.focus == IF_BIOGRAPHY );

		if ( !buf ) {
			ins.focus = -1;
			return;
		}
		if ( ( key == A_ENTER || key == A_KP_ENTER ) && box ) {
			WG_EditChar( buf, size, '\n', NULL );
		} else if ( key == A_TAB && ins.focus >= INS_FOCUS_QUIRK ) {
			// the noticeable things, round
			if ( ins.editNumQuirks > 0 )
				ins.focus = INS_FOCUS_QUIRK + ( ins.focus - INS_FOCUS_QUIRK + ( kg.keys[A_SHIFT].down ? ins.editNumQuirks - 1 : 1 ) ) % ins.editNumQuirks;
			WG_EditReset();
		} else if ( key == A_TAB ) {
			// the profile's fields (the blade's too: it's under the model), the pose left out
			do
				ins.focus = ( ins.focus + ( kg.keys[A_SHIFT].down ? IF_NUM - 1 : 1 ) ) % IF_NUM;
			while ( ins.focus == IF_POSE || ins.focus == IF_SIGHT || ins.focus == IF_ALIGN || ins.focus == IF_AURA );
			WG_EditReset();
		} else if ( key == A_ENTER || key == A_KP_ENTER ) {
			ins.focus = -1;
			WG_EditReset();
		} else {
			WG_EditKey( buf, size, key, NULL );
		}
		return;
	}
	if ( INS_IsToggleKey( key ) ) {
		INS_Close();
		return;
	}
	switch ( key ) {
	case A_MWHEELUP:
	case A_CURSOR_UP:
		ins.scroll -= IS_LINE_H * 3;
		break;
	case A_MWHEELDOWN:
	case A_CURSOR_DOWN:
		ins.scroll += IS_LINE_H * 3;		// held in range as it's drawn
		break;
	default:
		break;
	}
}

void CL_Inspect_CharEvent( int ch ) {
	int size;
	char *buf;

	if ( ins.open && ins.editing && ins.focus >= 0 && ( buf = INS_FocusBuf( &size ) ) != NULL )
		WG_EditChar( buf, size, ch, NULL );
}

void CL_Inspect_MouseEvent( int dx, int dy ) {
	ins.cursorX = Com_Clamp( 0, SCREEN_WIDTH, ins.cursorX + dx );
	ins.cursorY = Com_Clamp( 0, SCREEN_HEIGHT, ins.cursorY + dy );
}

// a field typed in first, then the edit (kept for Save), then closed
void CL_Inspect_Escape( void ) {
	if ( ins.editing && ins.focus >= 0 ) {
		ins.focus = -1;
		WG_EditReset();
		return;
	}
	INS_Close();
}

void CL_Inspect_Disconnect( void ) {
	INS_Close();
	memset( insHints, 0, sizeof( insHints ) );
	insHint.aimed = insHint.asking = -1;
}

// a player by their client number, or a part of their name (colours left out)
static int INS_FindPlayer( const char *arg ) {
	char want[MAX_NETNAME], name[MAX_NETNAME];

	if ( arg[0] >= '0' && arg[0] <= '9' )
		return atoi( arg );
	Q_strncpyz( want, arg, sizeof( want ) );
	Q_StripColor( want );
	for ( int c = 0; c < MAX_CLIENTS; c++ ) {
		Q_strncpyz( name, CL_PlayerSlotName( c ), sizeof( name ) );
		Q_StripColor( name );
		if ( name[0] && Q_stristr( name, want ) )
			return c;
	}
	return -1;
}

static void INS_Inspect_f( void ) {
	const char *arg = Cmd_Argv( 1 );

	if ( !arg[0] ) {
		const int aimed = CL_AimedPlayer( INS_RANGE );

		// the key again closes it
		if ( ins.open ) {
			INS_Close();
			return;
		}
		// kept from Inspect: only your own
		INS_Open( aimed >= 0 && cl_inspectOthers->integer ? aimed : clc.clientNum );
	} else if ( !Q_stricmp( arg, "off" ) || !Q_stricmp( arg, "on" ) ) {
		const qboolean on = (qboolean)!Q_stricmp( arg, "on" );

		Cvar_Set( "cl_inspectOthers", on ? "1" : "0" );
		Com_Printf( on ? "Inspect: others can inspect the character you play again\n"
			: "Inspect: the character you play is kept from Inspect; you don't inspect others either\n" );
		if ( !CL_Characters_ActiveId() )
			Com_Printf( S_COLOR_YELLOW "Your characters aren't known yet (is your game linked?): kept once they are\n" );
		else
			Com_Printf( "Kept for this character within a few seconds\n" );
	} else if ( !Q_stricmp( arg, "me" ) ) {
		INS_Open( clc.clientNum );
	} else if ( !Q_stricmp( arg, "edit" ) ) {
		if ( CL_Characters_NeedSetup( "Character panel" ) )
			return;
		INS_Open( clc.clientNum );
		// edited once your panel has come (traits: on that page)
		if ( ins.open )
			ins.editWanted = !Q_stricmp( Cmd_Argv( 2 ), "traits" ) ? 2 : 0;
	} else if ( !Q_stricmp( arg, "help" ) || !Q_stricmp( arg, "?" ) ) {
		Com_Printf( "usage: " INS_CMD "                 the player you aim at, or yourself (again: closes it)\n" );
		Com_Printf( "       " INS_CMD " me              your own character panel, to edit it\n" );
		Com_Printf( "       " INS_CMD " edit [traits]   your own, edited (on its Traits page)\n" );
		Com_Printf( "       " INS_CMD " <client|name>   a player by their client number or a part of their name\n" );
		Com_Printf( "       " INS_CMD " off|on          keep the character you play from Inspect, or not\n" );
		Com_Printf( "cl_inspectHint 0|1: a small orange [i] under the crosshair when you aim at someone who can be inspected (off by default)\n" );
	} else {
		const int client = INS_FindPlayer( Cmd_Args() );

		if ( client < 0 )
			Com_Printf( "Inspect: no player called %s\n", Cmd_Args() );
		else
			INS_Open( client );
	}
}

void CL_Inspect_Init( void ) {
	memset( &ins, 0, sizeof( ins ) );
	ins.focus = -1;
	ins.editWanted = -1;
	insHint.aimed = insHint.asking = -1;
	cl_inspectOthers = Cvar_Get( "cl_inspectOthers", "1", CVAR_ARCHIVE_ND, "0: the character you play is kept from Inspect (set per character by /characters or /inspect off|on)" );
	cl_inspectHint = Cvar_Get( "cl_inspectHint", "0", CVAR_ARCHIVE_ND, "1: aiming at a player who can be inspected shows a small orange [i] under the crosshair" );
	Cmd_AddCommand( INS_CMD, INS_Inspect_f, "A player's character: their model, character panel and what they show (yours, to edit it)" );
}

void CL_Inspect_Shutdown( void ) {
	INS_Close();
}
