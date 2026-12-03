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

// cl_holotable.cpp -- the Holo Table: a map to plan on together, on the screen and on displays in the
// world
//
// C1B3R keeps the tables of a server (c1b3r/holotable.py): what map, what's on it (numbered markers,
// labels, freehand drawings, arrows, each in one of five colours), who's at it and where they stand
// (those who share it), the points they flash (pings). The map itself each game draws from its own
// copy (cl_holomap.cpp), cut at a height. This is the window (the datapad's Holo Table app, /holotable,
// or using a display): the lobby of the server's tables, the table, your saved tables, the map to
// pick; and the displays placed in the world (cl_worlditems.cpp's kind display), drawn with the table
// put on them, their words projected onto the screen as the world editor's are.

#include "client.h"
#include "cl_datapad.h"
#include "cl_http.h"
#include "cl_presence.h"
#include "cl_holomap.h"
#include "cl_widgets.h"
#include "qcommon/cm_public.h"

#include <string>
#include <vector>

#define HT_MAX_PEOPLE		8
#define HT_MAX_OBJECTS		48
#define HT_MAX_POINTS		128
#define HT_MAX_PINGS		8
#define HT_MAX_EVENTS		6
#define HT_MAX_LOBBIES		8
#define HT_MAX_MAPS			256
#define HT_MAX_DISPLAYS		4
#define HT_LABEL_LEN		24
#define HT_NAME_LEN			32
#define HT_QUEUE			32			// actions waiting to go to C1B3R
#define HT_LOBBY_MS			3000
#define HT_POSITION_MS		1000
#define HT_PING_MS			4000
#define HT_WAIT_TIMEOUT_MS	40000
#define HT_DISPLAY_NEAR		1024.0f		// a display this near is asked what's on it
#define HT_SLICE_STEP		64.0f

enum { HT_MARKER, HT_LABEL, HT_DRAW, HT_ARROW, HT_NUM_KINDS };
static const char *htKinds[HT_NUM_KINDS] = { "marker", "label", "draw", "arrow" };
static const char *htKindTitles[HT_NUM_KINDS] = { "MARKER", "LABEL", "DRAWING", "ARROW" };

enum { HT_SELECT, HT_TOOL_DRAW, HT_TOOL_MARKER, HT_TOOL_ARROW, HT_TOOL_LABEL, HT_TOOL_PING, HT_TOOL_MEASURE, HT_TOOL_ERASE, HT_NUM_TOOLS };
static const char *htToolNames[HT_NUM_TOOLS] = { "Sel", "Draw", "Mark", "Arrow", "Text", "Ping", "Ruler", "Erase" };
static const char *htToolTips[HT_NUM_TOOLS] = {
	"SELECT  drag a thing to move it, the map to pan",
	"DRAW  drag to draw freehand",
	"MARKER  click to drop a marker",
	"ARROW  drag from where to where",
	"LABEL  type the text, then click",
	"PING  click to flash a point for all",
	"MEASURE  drag to measure",
	"ERASE  click a thing to take it away",
};
static const char *htToolHints[HT_NUM_TOOLS] = {
	"Drag the map to move it. The mouse wheel zooms where you point.",
	"Drag on the board to draw.",
	"Click the board to place a marker. Numbered 1 2 3.",
	"Drag on the board: an arrow from where you start.",
	"",		// said with the label's text
	"Click the board to ping everyone at this table.",
	"Drag on the board to measure. Only you see it.",
	"Click a thing on the board to take it away.",
};

static const float htColors[5][4] = {
	{ 1.0f, 0.62f, 0.25f, 1.0f },	// orange
	{ 0.45f, 0.62f, 1.0f, 1.0f },	// blue
	{ 0.55f, 0.9f, 0.35f, 1.0f },	// green
	{ 1.0f, 0.42f, 0.42f, 1.0f },	// red
	{ 0.78f, 0.5f, 1.0f, 1.0f },	// violet
};
static const int htWidths[4] = { 3, 6, 9, 12 };

static const float htBack[4] = { 0.015f, 0.035f, 0.05f, 0.94f };
static const float htPanel[4] = { 0.03f, 0.07f, 0.09f, 0.96f };
static const float htLine[4] = { 0.25f, 0.62f, 0.75f, 0.9f };
static const float htGrid[4] = { 0.25f, 0.62f, 0.75f, 0.12f };
static const float htText[4] = { 0.78f, 0.92f, 0.97f, 1.0f };
static const float htDim[4] = { 0.45f, 0.6f, 0.66f, 1.0f };
static const float htAccent[4] = { 1.0f, 0.62f, 0.25f, 1.0f };
static const float htButton[4] = { 0.06f, 0.14f, 0.18f, 1.0f };
static const float htButtonLit[4] = { 0.12f, 0.27f, 0.33f, 1.0f };
static const float htShade[4] = { 0.0f, 0.0f, 0.0f, 0.6f };
static const float htWhite[4] = { 1, 1, 1, 1 };

/*
===============================================================================

A table, as C1B3R says it

===============================================================================
*/

typedef struct {
	int			id, kind, color, num, width;
	float		x, y;
	char		by[64], text[HT_NAME_LEN];
	int			numPoints;
	float		points[HT_MAX_POINTS][2];
} htObj_t;

typedef struct {
	qboolean	me, owner, hasPos;
	char		name[64];
	float		x, y, yaw;
} htPerson_t;

typedef struct {
	float		x, y;
	char		name[64];
	int			bornAt;			// cls.realtime it was flashed
} htPing_t;

typedef struct {
	qboolean	in;				// a table told
	int			version;
	int			id;
	char		name[64], map[MAX_QPATH], owner[64];
	qboolean	mine, everyone;
	int			display;
	qboolean	framing;		// C1B3R knows framing (its table line has the frame)
	qboolean	framed;			// the owner framed a part of the map, charted for everyone
	float		frame[3];		// its top left x, y and its side
	qboolean	sliced;			// the owner's cut height, for the display
	float		slice;
	htPerson_t	people[HT_MAX_PEOPLE];
	int			numPeople;
	htObj_t		objs[HT_MAX_OBJECTS];
	int			numObjs;
	htPing_t	pings[HT_MAX_PINGS];
	int			numPings;
	char		events[HT_MAX_EVENTS][128];
	int			numEvents;
} htTable_t;

static int HT_Split( char *line, char **f, int max ) {
	int n = 0;

	for ( char *p = line; p && n < max; n++ ) {
		f[n] = p;
		p = strchr( p, '\t' );
		if ( p )
			*p++ = '\0';
	}
	return n;
}

static int HT_KindOf( const char *s ) {
	for ( int i = 0; i < HT_NUM_KINDS; i++ ) {
		if ( !strcmp( s, htKinds[i] ) )
			return i;
	}
	return -1;
}

// a table's state (see holotable.py's wait); qfalse when it's "ok 0": no table
static qboolean HT_Parse( const char *answer, htTable_t *t ) {
	std::string all( answer );
	size_t at = 0;
	qboolean first = qtrue;

	memset( t, 0, sizeof( *t ) );
	while ( at < all.size() ) {
		size_t end = all.find( '\n', at );
		std::string line = all.substr( at, end == std::string::npos ? std::string::npos : end - at );
		char buf[8192], *f[12];
		int n;

		at = end == std::string::npos ? all.size() : end + 1;
		Q_strncpyz( buf, line.c_str(), sizeof( buf ) );
		n = HT_Split( buf, f, 12 );
		if ( first ) {
			first = qfalse;
			if ( n < 2 || strcmp( f[0], "ok" ) || !atoi( f[1] ) )
				return qfalse;
			t->version = atoi( f[1] );
			continue;
		}
		if ( n >= 8 && !strcmp( f[0], "table" ) ) {
			t->in = qtrue;
			t->id = atoi( f[1] );
			Q_strncpyz( t->name, CL_Presence_Unfield( f[2] ).c_str(), sizeof( t->name ) );
			t->mine = (qboolean)( atoi( f[3] ) != 0 );
			Q_strncpyz( t->map, CL_Presence_Unfield( f[4] ).c_str(), sizeof( t->map ) );
			t->everyone = (qboolean)( atoi( f[5] ) != 0 );
			t->display = atoi( f[6] );
			Q_strncpyz( t->owner, CL_Presence_Unfield( f[7] ).c_str(), sizeof( t->owner ) );
			t->framing = (qboolean)( n >= 9 );
			t->sliced = (qboolean)( n >= 10 && strcmp( f[9], "-" ) );
			t->slice = t->sliced ? (float)atof( f[9] ) : 1.0e6f;
			t->framed = (qboolean)( n >= 9 && sscanf( f[8], "%f %f %f", &t->frame[0], &t->frame[1], &t->frame[2] ) == 3 && t->frame[2] > 0.0f );
		} else if ( n >= 5 && !strcmp( f[0], "person" ) && t->numPeople < HT_MAX_PEOPLE ) {
			htPerson_t *p = &t->people[t->numPeople++];

			p->me = (qboolean)!strcmp( f[1], "me" );
			Q_strncpyz( p->name, CL_Presence_Unfield( f[2] ).c_str(), sizeof( p->name ) );
			p->owner = (qboolean)( atoi( f[3] ) != 0 );
			p->hasPos = (qboolean)( sscanf( f[4], "%f %f %f", &p->x, &p->y, &p->yaw ) == 3 );
		} else if ( n >= 10 && !strcmp( f[0], "obj" ) && t->numObjs < HT_MAX_OBJECTS ) {
			htObj_t *o = &t->objs[t->numObjs];

			o->kind = HT_KindOf( f[2] );
			if ( o->kind < 0 )
				continue;
			o->id = atoi( f[1] );
			o->color = Com_Clampi( 0, 4, atoi( f[3] ) );
			o->x = (float)atof( f[4] );
			o->y = (float)atof( f[5] );
			o->num = atoi( f[6] );
			Q_strncpyz( o->by, CL_Presence_Unfield( f[7] ).c_str(), sizeof( o->by ) );
			Q_strncpyz( o->text, CL_Presence_Unfield( f[8] ).c_str(), sizeof( o->text ) );
			o->width = n >= 11 ? Com_Clampi( 1, 24, atoi( f[10] ) ) : 3;
			o->numPoints = 0;
			if ( strcmp( f[9], "-" ) ) {
				for ( char *p = f[9]; p && *p && o->numPoints < HT_MAX_POINTS; ) {
					float x, y;

					if ( sscanf( p, "%f,%f", &x, &y ) == 2 ) {
						o->points[o->numPoints][0] = x;
						o->points[o->numPoints][1] = y;
						o->numPoints++;
					}
					p = strchr( p, ';' );
					if ( p )
						p++;
				}
			}
			t->numObjs++;
		} else if ( n >= 5 && !strcmp( f[0], "ping" ) && t->numPings < HT_MAX_PINGS ) {
			htPing_t *p = &t->pings[t->numPings++];

			p->x = (float)atof( f[1] );
			p->y = (float)atof( f[2] );
			Q_strncpyz( p->name, CL_Presence_Unfield( f[3] ).c_str(), sizeof( p->name ) );
			p->bornAt = cls.realtime - atoi( f[4] );
		} else if ( n >= 2 && !strcmp( f[0], "event" ) && t->numEvents < HT_MAX_EVENTS ) {
			Q_strncpyz( t->events[t->numEvents++], CL_Presence_Unfield( f[1] ).c_str(), sizeof( t->events[0] ) );
		}
	}
	return t->in;
}

/*
===============================================================================

The window's state

===============================================================================
*/

typedef enum { HT_PAGE_LOBBY, HT_PAGE_SAVED, HT_PAGE_TABLE } htPage_t;
typedef enum { HT_DIALOG_NONE, HT_DIALOG_LABEL, HT_DIALOG_RENAME, HT_DIALOG_MAP } htDialog_t;

typedef struct {
	int		id, people, objects;
	char	owner[64], name[64], map[MAX_QPATH];
} htLobby_t;

typedef struct {
	char	verb[16];
	std::string fields;
} htAction_t;

static struct {
	qboolean	open;			// the window on the screen
	htPage_t	page;
	htDialog_t	dialog;
	char		status[128];
	int			statusTime;
	qboolean	inited;

	// at a table
	qboolean	joined;			// C1B3R says we're at one (or we've just sat down)
	htTable_t	t;
	httpRequest_t waitReq;
	int			waitAsked;
	int			waitNext;		// no answer: asked again from then

	// the lobby, and our saves
	htLobby_t	lobbies[HT_MAX_LOBBIES];
	int			numLobbies, lobbyTime;
	httpRequest_t lobbyReq, savedReq;
	char		saved[4][64];		// each slot's name ("" empty)
	char		savedMaps[4][MAX_QPATH];
	qboolean	savedKnown;
	qboolean	saveView;			// the right panel shows the slots to save to

	// actions, one at a time
	htAction_t	queue[HT_QUEUE];
	int			queued;
	httpRequest_t actReq;
	char		acting[16];
	std::vector<int> myAdds;		// what we put there, for undo
	httpRequest_t posReq;
	int			posTime;
	qboolean	share;

	// the view
	float		viewX, viewY;		// the map point at the board's middle
	float		upp;				// map units a screen pixel
	int			sliceSent;			// the owner's cut height as C1B3R has it (for the display), INT_MIN none
	int			sliceWant, sliceSince;	// as it is now, and since when (sent once it's settled)
	float		slice;
	qboolean	viewSet;
	char		viewMap[MAX_QPATH];
	holoMapView_t map;

	// the tools
	int			tool, color, widthIndex;
	char		labelText[HT_LABEL_LEN + 1];
	char		dialogBuf[64];
	char		find[64];
	char		maps[HT_MAX_MAPS][MAX_QPATH];
	int			numMaps, mapScroll, mapPick;
	int			listScroll;
	qboolean	clearArmed;
	int			clearTime;

	// the mouse
	float		cursorX, cursorY;
	qboolean	mouseDown, click, released;
	float		clickX, clickY;
	int			wheel;
	int			drag;				// 0 none, 1 panning, 2 moving a thing, 3 drawing, 4 an arrow, 5 measuring, 6 the slice
	float		dragX, dragY;		// where it started (map), or the thing's offset
	float		dragViewX, dragViewY;
	int			dragObj;
	float		moveX, moveY;
	float		stroke[HT_MAX_POINTS][2];
	int			numStroke;

	qhandle_t	font, titleFont;
} ht;

static cvar_t *cl_holotableHud;

static void HT_Status( const char *text ) {
	Q_strncpyz( ht.status, text, sizeof( ht.status ) );
	for ( char *nl = strchr( ht.status, '\n' ); nl; nl = NULL )
		*nl = '\0';
	ht.statusTime = cls.realtime;
}

// the map we stand on, as "mp/ffa3"
static const char *HT_MyMap( void ) {
	static char name[MAX_QPATH];

	Q_strncpyz( name, cl.mapname, sizeof( name ) );
	if ( !Q_stricmpn( name, "maps/", 5 ) )
		memmove( name, name + 5, strlen( name + 5 ) + 1 );
	COM_StripExtension( name, name, sizeof( name ) );
	return name;
}

static qboolean HT_OnMyMap( void ) {
	return (qboolean)( ht.t.in && cls.state == CA_ACTIVE && !Q_stricmp( ht.t.map, HT_MyMap() ) );
}

static qboolean HT_MayEdit( void ) {
	return (qboolean)( ht.t.in && ( ht.t.mine || ht.t.everyone ) );
}

/*
===============================================================================

Talking to C1B3R

===============================================================================
*/

static qboolean HT_Post( httpRequest_t *req, const char *verb, const std::string &fields ) {
	const char *session = CL_Presence_Session();
	std::string body = "{\"session\":";

	if ( !session ) {
		HT_Status( "Not connected to C1B3R" );
		return qfalse;
	}
	if ( req->state == HTTP_BUSY )
		return qfalse;
	CL_Presence_Json( body, session );
	body += fields + "}";
	return CL_Presence_Post( req, va( "/v2/holotable/%s", verb ), body );
}

// an action, sent when the ones before it are
static void HT_Act( const char *verb, const std::string &fields ) {
	if ( ht.queued >= HT_QUEUE ) {
		HT_Status( "A moment: still sending" );
		return;
	}
	Q_strncpyz( ht.queue[ht.queued].verb, verb, sizeof( ht.queue[0].verb ) );
	ht.queue[ht.queued].fields = fields;
	ht.queued++;
}

static std::string HT_Str( const char *name, const char *value ) {
	std::string out = va( ",\"%s\":", name );

	CL_Presence_Json( out, value );
	return out;
}

static void HT_AddObject( int kind, float x, float y, const char *text, const float points[][2], int numPoints ) {
	std::string obj = va( ",\"object\":{\"kind\":\"%s\",\"color\":%i,\"x\":%.0f,\"y\":%.0f,\"width\":%i", htKinds[kind], ht.color, x, y,
		htWidths[ht.widthIndex] );

	if ( text ) {
		obj += ",\"text\":";
		CL_Presence_Json( obj, text );
	}
	if ( numPoints >= 2 ) {
		obj += ",\"points\":[";
		for ( int i = 0; i < numPoints; i++ )
			obj += va( "%s[%.0f,%.0f]", i ? "," : "", points[i][0], points[i][1] );
		obj += "]";
	}
	obj += "}";
	HT_Act( "add", obj );
}

static void HT_ReadLobbies( const char *answer ) {
	std::string all( answer );
	size_t at = 0;

	ht.numLobbies = 0;
	while ( at < all.size() && ht.numLobbies < HT_MAX_LOBBIES ) {
		size_t end = all.find( '\n', at );
		std::string line = all.substr( at, end == std::string::npos ? std::string::npos : end - at );
		char buf[1024], *f[8];

		at = end == std::string::npos ? all.size() : end + 1;
		Q_strncpyz( buf, line.c_str(), sizeof( buf ) );
		if ( HT_Split( buf, f, 8 ) >= 7 && !strcmp( f[0], "table" ) ) {
			htLobby_t *l = &ht.lobbies[ht.numLobbies++];

			l->id = atoi( f[1] );
			l->people = atoi( f[2] );
			l->objects = atoi( f[3] );
			Q_strncpyz( l->owner, CL_Presence_Unfield( f[4] ).c_str(), sizeof( l->owner ) );
			Q_strncpyz( l->name, CL_Presence_Unfield( f[5] ).c_str(), sizeof( l->name ) );
			Q_strncpyz( l->map, CL_Presence_Unfield( f[6] ).c_str(), sizeof( l->map ) );
		}
	}
}

static void HT_ReadSaved( const char *answer ) {
	std::string all( answer );
	size_t at = 0;

	memset( ht.saved, 0, sizeof( ht.saved ) );
	memset( ht.savedMaps, 0, sizeof( ht.savedMaps ) );
	while ( at < all.size() ) {
		size_t end = all.find( '\n', at );
		std::string line = all.substr( at, end == std::string::npos ? std::string::npos : end - at );
		char buf[1024], *f[6];

		at = end == std::string::npos ? all.size() : end + 1;
		Q_strncpyz( buf, line.c_str(), sizeof( buf ) );
		if ( HT_Split( buf, f, 6 ) >= 4 && !strcmp( f[0], "slot" ) ) {
			const int slot = atoi( f[1] ) - 1;

			if ( slot >= 0 && slot < 4 ) {
				Q_strncpyz( ht.saved[slot], CL_Presence_Unfield( f[2] ).c_str(), sizeof( ht.saved[0] ) );
				Q_strncpyz( ht.savedMaps[slot], CL_Presence_Unfield( f[3] ).c_str(), sizeof( ht.savedMaps[0] ) );
			}
		}
	}
	ht.savedKnown = qtrue;
}

static void HT_AskSaved( void ) {
	ht.savedKnown = qfalse;
	HT_Post( &ht.savedReq, "saved", "" );
}

// the view for a table just sat at: where we stand on our map, else the whole map
static void HT_SetView( void ) {
	ht.viewSet = qtrue;
	ht.sliceSent = ht.sliceWant = INT_MIN;		// a new table or map: the owner's height sent again
	Q_strncpyz( ht.viewMap, ht.t.map, sizeof( ht.viewMap ) );
	if ( HT_OnMyMap() && cl.snap.valid ) {
		ht.viewX = cl.snap.ps.origin[0];
		ht.viewY = cl.snap.ps.origin[1];
		ht.upp = 4.0f;
		ht.slice = cl.snap.ps.origin[2];
	} else {
		ht.upp = 0.0f;		// fitted once the map's known
		ht.slice = 1.0e6f;	// all of it, from above
	}
}

static void HT_Net( void ) {
	// the table: asked again as it changes
	if ( HTTP_Poll( &ht.waitReq ) ) {
		if ( ht.waitReq.status != 200 )
			ht.waitNext = cls.realtime + 2000;
		if ( ht.waitReq.status == 200 ) {
			const char *answer = HTTP_Answer( &ht.waitReq );
			static htTable_t t;

			if ( HT_Parse( answer, &t ) ) {
				const qboolean newTable = (qboolean)( !ht.t.in || t.id != ht.t.id );
				const qboolean reframed = (qboolean)( t.framed != ht.t.framed
					|| ( t.framed && memcmp( t.frame, ht.t.frame, sizeof( t.frame ) ) ) );

				ht.t = t;
				ht.joined = qtrue;
				if ( newTable || Q_stricmp( ht.viewMap, ht.t.map ) )
					HT_SetView();
				else if ( reframed )
					ht.upp = 0.0f;		// the new framing fitted on the board once it's charted
				if ( ht.page != HT_PAGE_TABLE && ht.open && newTable )
					ht.page = HT_PAGE_TABLE;
			} else if ( !strncmp( answer, "ok", 2 ) ) {
				// no table: left, or it's gone
				if ( ht.t.in )
					HT_Status( "You left the table." );
				ht.t.in = qfalse;
				ht.joined = qfalse;
				ht.myAdds.clear();
				if ( ht.page == HT_PAGE_TABLE )
					ht.page = HT_PAGE_LOBBY;
			}
		}
		ht.waitAsked = 0;
	}
	if ( ht.joined && ht.waitReq.state != HTTP_BUSY && !ht.waitAsked && cls.realtime >= ht.waitNext
		&& HT_Post( &ht.waitReq, "wait", va( ",\"after\":%i", ht.t.in ? ht.t.version : 0 ) ) )
		ht.waitAsked = cls.realtime;

	// the lobby, while it's shown
	if ( HTTP_Poll( &ht.lobbyReq ) && ht.lobbyReq.status == 200 )
		HT_ReadLobbies( HTTP_Answer( &ht.lobbyReq ) );
	if ( ht.open && ht.page == HT_PAGE_LOBBY && cls.realtime - ht.lobbyTime > HT_LOBBY_MS && HT_Post( &ht.lobbyReq, "lobbies", "" ) )
		ht.lobbyTime = cls.realtime;
	if ( HTTP_Poll( &ht.savedReq ) ) {
		if ( ht.savedReq.status == 200 )
			HT_ReadSaved( HTTP_Answer( &ht.savedReq ) );
		else
			HT_Status( ht.savedReq.status ? HTTP_Answer( &ht.savedReq ) : "C1B3R didn't answer" );
	}

	// actions: one at a time, the answer said
	if ( HTTP_Poll( &ht.actReq ) ) {
		const char *answer = HTTP_Answer( &ht.actReq );

		if ( ht.actReq.status == 200 && !strncmp( answer, "ok", 2 ) ) {
			const char *tab = strchr( answer, '\t' );

			if ( !strcmp( ht.acting, "add" ) && tab )
				ht.myAdds.push_back( atoi( tab + 1 ) );
			else if ( !strcmp( ht.acting, "create" ) || !strcmp( ht.acting, "join" ) || !strcmp( ht.acting, "load" ) ) {
				ht.joined = qtrue;
				ht.t.in = qfalse;
				ht.myAdds.clear();
				ht.waitAsked = 0;		// asked as soon as no wait is under way (with no table, one's answered at once)
				HT_Status( !strcmp( ht.acting, "create" ) ? "Table created. You are the owner." : !strcmp( ht.acting, "load" )
					? "Saved table opened. You are the owner." : "You sat down at the table." );
			} else if ( !strcmp( ht.acting, "save" ) ) {
				HT_Status( "Table saved to your account." );
				HT_AskSaved();
			} else if ( !strcmp( ht.acting, "leave" ) ) {
				ht.joined = qfalse;
				ht.t.in = qfalse;
				ht.myAdds.clear();
				ht.page = HT_PAGE_LOBBY;
				ht.lobbyTime = 0;
				HT_Status( "You left the table." );
			}
		} else {
			HT_Status( ht.actReq.status ? answer : "C1B3R didn't answer" );
		}
		ht.acting[0] = '\0';
	}
	if ( ht.queued && ht.actReq.state != HTTP_BUSY && HT_Post( &ht.actReq, ht.queue[0].verb, ht.queue[0].fields ) ) {
		Q_strncpyz( ht.acting, ht.queue[0].verb, sizeof( ht.acting ) );
		for ( int i = 1; i < ht.queued; i++ )
			ht.queue[i - 1] = ht.queue[i];
		ht.queued--;
	}

	// where we stand, shared
	HTTP_Poll( &ht.posReq );
	if ( ht.share && HT_OnMyMap() && cl.snap.valid && cls.realtime - ht.posTime > HT_POSITION_MS
		&& HT_Post( &ht.posReq, "position", va( ",\"x\":%.0f,\"y\":%.0f,\"yaw\":%.0f", cl.snap.ps.origin[0], cl.snap.ps.origin[1],
			cl.snap.ps.viewangles[YAW] ) ) )
		ht.posTime = cls.realtime;
}

/*
===============================================================================

Drawing helpers: in the 640x480 screen

===============================================================================
*/

static float HT_Wide( float w ) {
	return w * ( cls.widthRatioCoef > 0.0f ? cls.widthRatioCoef : 1.0f );
}

static void HT_Fill( float x, float y, float w, float h, const float *color ) {
	if ( w <= 0 || h <= 0 )
		return;
	re->SetColor( color );
	re->DrawStretchPic( x, y, w, h, 0, 0, 0, 0, cls.whiteShader );
	re->SetColor( NULL );
}

static void HT_Frame( float x, float y, float w, float h, const float *color ) {
	HT_Fill( x, y, w, 1, color );
	HT_Fill( x, y + h - 1, w, 1, color );
	HT_Fill( x, y, 1, h, color );
	HT_Fill( x + w - 1, y, 1, h, color );
}

// text with its colour codes drawn as colours, RPMod's own too (the renderer knows only the stock
// ones): each run in its colour, ^7 back to the text's own; the alpha always the text's
static void HT_Text( float x, float y, const char *text, const float *color, float scale, qboolean title = qfalse ) {
	const int font = title ? ht.titleFont : ht.font;
	float run[4];
	char buf[256];
	int len = 0;

	memcpy( run, color, sizeof( run ) );
	for ( const char *p = text; ; p++ ) {
		const float *c = *p ? Con_TypedColor( p ) : NULL;

		if ( !*p || c ) {
			if ( len ) {
				buf[len] = '\0';
				re->Font_DrawString( (int)x, (int)y, buf, run, font, -1, scale );
				x += re->Font_StrLenPixels( buf, font, scale );
				len = 0;
			}
			if ( !*p )
				break;
			if ( p[1] == '7' )
				memcpy( run, color, sizeof( float ) * 3 );
			else
				memcpy( run, c, sizeof( float ) * 3 );
			p++;		// the code's letter
			continue;
		}
		if ( len < (int)sizeof( buf ) - 1 )
			buf[len++] = *p;
	}
}

// the text's width as drawn: its colour codes take none
static float HT_TextW( const char *text, float scale, qboolean title = qfalse ) {
	char buf[256];
	int len = 0;

	for ( const char *p = text; *p && len < (int)sizeof( buf ) - 1; p++ ) {
		if ( Con_TypedColor( p ) ) {
			p++;
			continue;
		}
		buf[len++] = *p;
	}
	buf[len] = '\0';
	return (float)re->Font_StrLenPixels( buf, title ? ht.titleFont : ht.font, scale );
}

// text cut with ... to fit w
static void HT_TextFit( float x, float y, float w, const char *text, const float *color, float scale ) {
	char buf[256];
	int len;

	Q_strncpyz( buf, text, sizeof( buf ) );
	len = (int)strlen( buf );
	while ( len > 3 && HT_TextW( buf, scale ) > w ) {
		len--;
		// not cut in the middle of a colour code
		if ( len > 4 && buf[len - 4] == Q_COLOR_ESCAPE )
			len--;
		buf[len - 3] = buf[len - 2] = buf[len - 1] = '.';
		buf[len] = '\0';
	}
	HT_Text( x, y, buf, color, scale );
}

static void HT_Line( float x0, float y0, float x1, float y1, float thick, const float *color ) {
	const float dx = x1 - x0, dy = y1 - y0, len = sqrtf( dx * dx + dy * dy );

	if ( len < 0.01f )
		return;
	re->SetColor( color );
	re->DrawRotatePic2( ( x0 + x1 ) * 0.5f, ( y0 + y1 ) * 0.5f, len, thick, 0, 0, 1, 1, RAD2DEG( atan2f( dy, dx ) ), cls.whiteShader );
	re->SetColor( NULL );
}

static void HT_Ring( float x, float y, float r, float thick, const float *color ) {
	const int steps = 20;

	for ( int i = 0; i < steps; i++ ) {
		const float a0 = i * 2 * (float)M_PI / steps, a1 = ( i + 1 ) * 2 * (float)M_PI / steps;

		HT_Line( x + HT_Wide( r ) * cosf( a0 ), y + r * sinf( a0 ), x + HT_Wide( r ) * cosf( a1 ), y + r * sinf( a1 ), thick, color );
	}
}

static qboolean HT_In( float x, float y, float w, float h, float px, float py ) {
	return (qboolean)( px >= x && px < x + w && py >= y && py < y + h );
}

static qboolean HT_Hover( float x, float y, float w, float h ) {
	return HT_In( x, y, w, h, ht.cursorX, ht.cursorY );
}

// a click in it, taken
static qboolean HT_Clicked( float x, float y, float w, float h ) {
	if ( !ht.click || !HT_In( x, y, w, h, ht.clickX, ht.clickY ) )
		return qfalse;
	ht.click = qfalse;
	return qtrue;
}

static qboolean HT_Button( float x, float y, float w, float h, const char *label, qboolean lit, qboolean enabled = qtrue ) {
	const qboolean hover = (qboolean)( enabled && HT_Hover( x, y, w, h ) );

	HT_Fill( x, y, w, h, lit ? htButtonLit : hover ? htButtonLit : htButton );
	HT_Frame( x, y, w, h, lit ? htAccent : htLine );
	HT_Text( x + ( w - HT_TextW( label, 0.5f ) ) * 0.5f, y + h * 0.5f - 5, label, enabled ? ( lit ? htAccent : htText ) : htDim, 0.5f );
	return (qboolean)( enabled && HT_Clicked( x, y, w, h ) );
}

static qboolean HT_Toggle( float x, float y, float w, const char *label, qboolean on, qboolean enabled ) {
	const float bw = HT_Wide( 16 );

	HT_Fill( x, y + 2, bw, 8, on ? htAccent : htButton );
	HT_Frame( x, y + 2, bw, 8, htLine );
	HT_Fill( x + ( on ? bw - HT_Wide( 7 ) : 1 ), y + 3, HT_Wide( 6 ), 6, on ? htWhite : htDim );
	HT_Text( x + bw + HT_Wide( 6 ), y, label, enabled ? htText : htDim, 0.5f );
	return (qboolean)( enabled && HT_Clicked( x, y, w, 12 ) );
}

/*
===============================================================================

The board: map coordinates and the screen

===============================================================================
*/

static float htBx, htBy, htBw, htBh;		// the board, on the screen

static float HT_Xs( void ) {
	return cls.glconfig.vidWidth / (float)SCREEN_WIDTH;
}

static float HT_Ys( void ) {
	return cls.glconfig.vidHeight / (float)SCREEN_HEIGHT;
}

static float HT_ToX( float mx ) {
	return htBx + htBw * 0.5f + ( mx - ht.viewX ) / ht.upp / HT_Xs();
}

static float HT_ToY( float my ) {
	return htBy + htBh * 0.5f - ( my - ht.viewY ) / ht.upp / HT_Ys();
}

static float HT_MapX( float sx ) {
	return ht.viewX + ( sx - htBx - htBw * 0.5f ) * HT_Xs() * ht.upp;
}

static float HT_MapY( float sy ) {
	return ht.viewY - ( sy - htBy - htBh * 0.5f ) * HT_Ys() * ht.upp;
}

static void HT_Fit( void ) {
	if ( ht.map.span <= 0.0f )
		return;
	ht.viewX = ht.map.originX + ht.map.span * 0.5f;
	ht.viewY = ht.map.originY - ht.map.span * 0.5f;
	ht.upp = ht.map.span / Q_min( htBw * HT_Xs(), htBh * HT_Ys() );
}

// the thing on the board under the cursor, -1 none
static int HT_ObjAt( float sx, float sy ) {
	int best = -1;
	float bestD = 9.0f;

	for ( int i = ht.t.numObjs - 1; i >= 0; i-- ) {
		const htObj_t *o = &ht.t.objs[i];
		float d = 1.0e9f;

		if ( o->numPoints >= 2 ) {
			for ( int k = 0; k + 1 < o->numPoints; k++ ) {
				const float ax = HT_ToX( o->points[k][0] ), ay = HT_ToY( o->points[k][1] );
				const float bx = HT_ToX( o->points[k + 1][0] ), by = HT_ToY( o->points[k + 1][1] );
				const float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
				float t = l2 > 0 ? ( ( sx - ax ) * vx + ( sy - ay ) * vy ) / l2 : 0;
				float qx, qy;

				t = Com_Clamp( 0.0f, 1.0f, t );
				qx = ax + vx * t - sx;
				qy = ay + vy * t - sy;
				d = Q_min( d, sqrtf( qx * qx + qy * qy ) );
			}
		} else {
			const float dx = HT_ToX( o->x ) - sx, dy = HT_ToY( o->y ) - sy;

			d = sqrtf( dx * dx + dy * dy ) - ( o->kind == HT_LABEL ? 6.0f : 0.0f );
		}
		if ( d < bestD ) {
			bestD = d;
			best = i;
		}
	}
	return best;
}

static void HT_DrawArrowHead( float x0, float y0, float x1, float y1, float thick, const float *color ) {
	const float a = atan2f( y1 - y0, x1 - x0 ), len = 9.0f;

	HT_Line( x1, y1, x1 - len * cosf( a - 0.5f ), y1 - len * sinf( a - 0.5f ), thick, color );
	HT_Line( x1, y1, x1 - len * cosf( a + 0.5f ), y1 - len * sinf( a + 0.5f ), thick, color );
}

static void HT_DrawObj( const htObj_t *o, qboolean lit, float offX, float offY ) {
	float color[4];
	const float x = HT_ToX( o->x + offX ), y = HT_ToY( o->y + offY );

	memcpy( color, htColors[o->color], sizeof( color ) );
	if ( lit )
		color[0] = color[1] = color[2] = 1.0f;
	switch ( o->kind ) {
	case HT_MARKER: {
		const char *num = va( "%i", o->num );

		HT_Ring( x, y, 7, 2.0f, color );
		HT_Ring( x, y, 3, 2.0f, color );
		HT_Fill( x - HT_Wide( 5 ), y + 9, HT_Wide( 10 ), 10, htBack );
		HT_Frame( x - HT_Wide( 5 ), y + 9, HT_Wide( 10 ), 10, color );
		HT_Text( x - HT_TextW( num, 0.45f ) * 0.5f, y + 10, num, htWhite, 0.45f );
		break;
	}
	case HT_LABEL: {
		const float w = HT_TextW( o->text, 0.5f ) + HT_Wide( 8 );
		float fill[4] = { color[0] * 0.25f, color[1] * 0.25f, color[2] * 0.25f, 0.85f };

		HT_Fill( x - w * 0.5f, y - 7, w, 13, fill );
		HT_Frame( x - w * 0.5f, y - 7, w, 13, color );
		HT_Text( x - w * 0.5f + HT_Wide( 4 ), y - 6, o->text, color, 0.5f );
		break;
	}
	default: {
		const float thick = 1.0f + o->width * 0.3f;

		for ( int k = 0; k + 1 < o->numPoints; k++ )
			HT_Line( HT_ToX( o->points[k][0] + offX ), HT_ToY( o->points[k][1] + offY ), HT_ToX( o->points[k + 1][0] + offX ),
				HT_ToY( o->points[k + 1][1] + offY ), thick, color );
		if ( o->kind == HT_ARROW && o->numPoints >= 2 ) {
			const int n = o->numPoints;

			HT_DrawArrowHead( HT_ToX( o->points[n - 2][0] + offX ), HT_ToY( o->points[n - 2][1] + offY ), HT_ToX( o->points[n - 1][0] + offX ),
				HT_ToY( o->points[n - 1][1] + offY ), thick, color );
		}
		break;
	}
	}
}

// someone at the map, an arrow their way, their name under it
static void HT_DrawPerson( float mx, float my, float yaw, const char *name, const float *color ) {
	const float x = HT_ToX( mx ), y = HT_ToY( my ), a = DEG2RAD( -yaw ), s = 8.0f;
	const float tx = x + HT_Wide( s ) * cosf( a ), ty = y + s * sinf( a );
	const float lx = x + HT_Wide( s * 0.7f ) * cosf( a + 2.5f ), ly = y + s * 0.7f * sinf( a + 2.5f );
	const float rx = x + HT_Wide( s * 0.7f ) * cosf( a - 2.5f ), ry = y + s * 0.7f * sinf( a - 2.5f );
	const float w = HT_TextW( name, 0.42f ) + HT_Wide( 6 );

	HT_Line( tx, ty, lx, ly, 2, color );
	HT_Line( tx, ty, rx, ry, 2, color );
	HT_Line( lx, ly, x, y, 2, color );
	HT_Line( rx, ry, x, y, 2, color );
	HT_Fill( x - w * 0.5f, y + 9, w, 10, htBack );
	HT_Frame( x - w * 0.5f, y + 9, w, 10, color );
	HT_Text( x - w * 0.5f + HT_Wide( 3 ), y + 10, name, htWhite, 0.42f );
}

static void HT_DrawGrid( void ) {
	static const float steps[] = { 64, 128, 256, 512, 1024, 2048, 4096, 8192 };
	float step = steps[7];

	for ( int i = 0; i < 8; i++ ) {
		if ( steps[i] / ht.upp / HT_Xs() >= 55.0f ) {
			step = steps[i];
			break;
		}
	}
	{
		const float x0 = HT_MapX( htBx ), x1 = HT_MapX( htBx + htBw );
		const float y1 = HT_MapY( htBy ), y0 = HT_MapY( htBy + htBh );

		for ( float gx = floorf( x0 / step ) * step; gx <= x1; gx += step ) {
			const float sx = HT_ToX( gx );

			if ( sx < htBx || sx > htBx + htBw )
				continue;
			HT_Fill( sx, htBy, 1, htBh, htGrid );
			HT_Text( sx + 2, htBy + 2, va( "%.0f", gx ), htDim, 0.4f );
		}
		for ( float gy = floorf( y0 / step ) * step; gy <= y1; gy += step ) {
			const float sy = HT_ToY( gy );

			if ( sy < htBy || sy > htBy + htBh )
				continue;
			HT_Fill( htBx, sy, htBw, 1, htGrid );
			HT_Text( htBx + 2, sy + 2, va( "%.0f", gy ), htDim, 0.4f );
		}
	}
	// the scale bar, and north
	{
		const float len = step / ht.upp / HT_Xs();

		HT_Fill( htBx + HT_Wide( 10 ), htBy + htBh - 10, len, 1, htText );
		HT_Fill( htBx + HT_Wide( 10 ), htBy + htBh - 13, 1, 6, htText );
		HT_Fill( htBx + HT_Wide( 10 ) + len, htBy + htBh - 13, 1, 6, htText );
		HT_Text( htBx + HT_Wide( 12 ), htBy + htBh - 22, va( "%.0f u", step ), htText, 0.42f );
		HT_Text( htBx + htBw - HT_Wide( 12 ), htBy + 14, "N", htText, 0.45f );
		HT_Line( htBx + htBw - HT_Wide( 9 ), htBy + 4, htBx + htBw - HT_Wide( 12 ), htBy + 12, 1, htText );
		HT_Line( htBx + htBw - HT_Wide( 9 ), htBy + 4, htBx + htBw - HT_Wide( 6 ), htBy + 12, 1, htText );
	}
}

/*
===============================================================================

The table's page

===============================================================================
*/

static void HT_TableKeys( void );

static void HT_DrawBoard( void ) {
	const qboolean edit = HT_MayEdit();
	int hover = -1;

	CL_HoloMap_Want( ht.t.map, ht.slice, ht.t.framed ? ht.t.frame : NULL, &ht.map );
	if ( ht.upp <= 0.0f && ht.map.span > 0.0f )
		HT_Fit();
	if ( ht.upp <= 0.0f )
		ht.upp = 8.0f;
	if ( ht.slice > 1.0e5f && ht.map.span > 0.0f )
		ht.slice = ht.map.maxZ;
	// the owner's cut height goes to C1B3R once it's settled, for the table's display
	if ( ht.t.mine && ht.t.framing && ht.map.span > 0.0f ) {
		const int z = (int)ceilf( ht.slice / HT_SLICE_STEP ) * (int)HT_SLICE_STEP;

		if ( z != ht.sliceWant ) {
			ht.sliceWant = z;
			ht.sliceSince = cls.realtime;
		} else if ( z != ht.sliceSent && cls.realtime - ht.sliceSince > 500 ) {
			ht.sliceSent = z;
			HT_Act( "set", va( ",\"slice\":%i", z ) );
		}
	}

	HT_Fill( htBx, htBy, htBw, htBh, htBack );
	// the map's picture, cut to the board
	if ( ht.map.picture && ht.map.span > 0.0f ) {
		const float x0 = HT_ToX( ht.map.originX ), x1 = HT_ToX( ht.map.originX + ht.map.span );
		const float y0 = HT_ToY( ht.map.originY ), y1 = HT_ToY( ht.map.originY - ht.map.span );
		const float cx0 = Q_max( x0, htBx ), cx1 = Q_min( x1, htBx + htBw );
		const float cy0 = Q_max( y0, htBy ), cy1 = Q_min( y1, htBy + htBh );

		if ( cx1 > cx0 && cy1 > cy0 ) {
			re->SetColor( htWhite );
			re->DrawStretchPic( cx0, cy0, cx1 - cx0, cy1 - cy0, ( cx0 - x0 ) / ( x1 - x0 ), ( cy0 - y0 ) / ( y1 - y0 ),
				( cx1 - x0 ) / ( x1 - x0 ), ( cy1 - y0 ) / ( y1 - y0 ), ht.map.picture );
			re->SetColor( NULL );
		}
	}
	HT_DrawGrid();

	// what's on it
	if ( HT_Hover( htBx, htBy, htBw, htBh ) && ( ht.tool == HT_SELECT || ht.tool == HT_TOOL_ERASE ) && !ht.dialog )
		hover = HT_ObjAt( ht.cursorX, ht.cursorY );
	for ( int i = 0; i < ht.t.numObjs; i++ ) {
		const qboolean moving = (qboolean)( ht.drag == 2 && ht.dragObj == ht.t.objs[i].id );

		HT_DrawObj( &ht.t.objs[i], (qboolean)( i == hover ), moving ? ht.moveX : 0, moving ? ht.moveY : 0 );
	}
	// who's here: shared positions; ourselves on our own map
	for ( int i = 0; i < ht.t.numPeople; i++ ) {
		const htPerson_t *p = &ht.t.people[i];

		if ( p->hasPos && !p->me )
			HT_DrawPerson( p->x, p->y, p->yaw, p->name, htColors[1] );
	}
	if ( HT_OnMyMap() && cl.snap.valid )
		HT_DrawPerson( cl.snap.ps.origin[0], cl.snap.ps.origin[1], cl.snap.ps.viewangles[YAW], "YOU", htWhite );
	// pings: a ring growing for a few seconds, whose it is
	for ( int i = 0; i < ht.t.numPings; i++ ) {
		const htPing_t *p = &ht.t.pings[i];
		const int age = cls.realtime - p->bornAt;

		if ( age < 0 || age > HT_PING_MS )
			continue;
		{
			const float f = age / (float)HT_PING_MS, x = HT_ToX( p->x ), y = HT_ToY( p->y );
			float c[4] = { htAccent[0], htAccent[1], htAccent[2], 1.0f - f };

			HT_Ring( x, y, 6 + 26 * f, 2, c );
			HT_Ring( x, y, 4 + 10 * ( ( age % 1000 ) / 1000.0f ), 1, c );
			HT_Text( x + HT_Wide( 10 ), y - 14, p->name, c, 0.42f );
		}
	}
	// being drawn now
	if ( ht.drag == 3 || ht.drag == 4 ) {
		const float thick = 1.0f + htWidths[ht.widthIndex] * 0.3f;

		for ( int k = 0; k + 1 < ht.numStroke; k++ )
			HT_Line( HT_ToX( ht.stroke[k][0] ), HT_ToY( ht.stroke[k][1] ), HT_ToX( ht.stroke[k + 1][0] ), HT_ToY( ht.stroke[k + 1][1] ), thick,
				htColors[ht.color] );
		if ( ht.drag == 4 && ht.numStroke >= 2 )
			HT_DrawArrowHead( HT_ToX( ht.stroke[0][0] ), HT_ToY( ht.stroke[0][1] ), HT_ToX( ht.stroke[1][0] ), HT_ToY( ht.stroke[1][1] ), thick,
				htColors[ht.color] );
	}
	if ( ht.drag == 5 ) {
		const float mx = HT_MapX( ht.cursorX ), my = HT_MapY( ht.cursorY );
		const float d = sqrtf( ( mx - ht.dragX ) * ( mx - ht.dragX ) + ( my - ht.dragY ) * ( my - ht.dragY ) );

		HT_Line( HT_ToX( ht.dragX ), HT_ToY( ht.dragY ), ht.cursorX, ht.cursorY, 1.5f, htWhite );
		HT_Text( ht.cursorX + HT_Wide( 8 ), ht.cursorY - 12, va( "%.0f u", d ), htWhite, 0.5f );
	}
	if ( ht.map.charting ) {
		const char *text = va( "Charting %s... %i%%", ht.t.map, (int)( ht.map.progress * 100 ) );

		HT_Text( htBx + ( htBw - HT_TextW( text, 0.6f ) ) * 0.5f, htBy + htBh * 0.5f - 6, text, htText, 0.6f );
	} else if ( !ht.map.picture && ht.map.span <= 0.0f ) {
		const char *text = va( "%s isn't installed here, and no one with it has shared its chart yet", ht.t.map );

		HT_Text( htBx + ( htBw - HT_TextW( text, 0.55f ) ) * 0.5f, htBy + htBh * 0.5f - 6, text, htDim, 0.55f );
	}
	HT_Frame( htBx, htBy, htBw, htBh, htLine );

	// the mouse on the board
	if ( ht.dialog )
		return;
	if ( ht.click && HT_In( htBx, htBy, htBw, htBh, ht.clickX, ht.clickY ) ) {
		const float mx = HT_MapX( ht.clickX ), my = HT_MapY( ht.clickY );
		const int at = HT_ObjAt( ht.clickX, ht.clickY );

		ht.click = qfalse;
		switch ( ht.tool ) {
		case HT_SELECT:
			if ( at >= 0 && edit ) {
				ht.drag = 2;
				ht.dragObj = ht.t.objs[at].id;
				ht.dragX = mx;
				ht.dragY = my;
				ht.moveX = ht.moveY = 0;
			} else {
				ht.drag = 1;
				ht.dragX = ht.clickX;
				ht.dragY = ht.clickY;
				ht.dragViewX = ht.viewX;
				ht.dragViewY = ht.viewY;
			}
			break;
		case HT_TOOL_DRAW:
		case HT_TOOL_ARROW:
			if ( !edit ) {
				HT_Status( "Only the owner changes this table" );
				break;
			}
			ht.drag = ht.tool == HT_TOOL_DRAW ? 3 : 4;
			ht.numStroke = ht.tool == HT_TOOL_DRAW ? 1 : 2;
			ht.stroke[0][0] = ht.stroke[1][0] = mx;
			ht.stroke[0][1] = ht.stroke[1][1] = my;
			break;
		case HT_TOOL_MARKER:
			if ( edit )
				HT_AddObject( HT_MARKER, mx, my, NULL, NULL, 0 );
			else
				HT_Status( "Only the owner changes this table" );
			break;
		case HT_TOOL_LABEL:
			if ( !edit )
				HT_Status( "Only the owner changes this table" );
			else if ( !ht.labelText[0] ) {
				ht.dialog = HT_DIALOG_LABEL;
				ht.dialogBuf[0] = '\0';
			} else
				HT_AddObject( HT_LABEL, mx, my, ht.labelText, NULL, 0 );
			break;
		case HT_TOOL_PING:
			HT_Act( "ping", va( ",\"x\":%.0f,\"y\":%.0f", mx, my ) );
			break;
		case HT_TOOL_MEASURE:
			ht.drag = 5;
			ht.dragX = mx;
			ht.dragY = my;
			break;
		case HT_TOOL_ERASE:
			if ( at >= 0 )
				HT_Act( "remove", va( ",\"id\":%i", ht.t.objs[at].id ) );
			break;
		}
	}
	// dragging
	if ( ht.mouseDown ) {
		const float mx = HT_MapX( ht.cursorX ), my = HT_MapY( ht.cursorY );

		if ( ht.drag == 1 ) {
			ht.viewX = ht.dragViewX - ( ht.cursorX - ht.dragX ) * HT_Xs() * ht.upp;
			ht.viewY = ht.dragViewY + ( ht.cursorY - ht.dragY ) * HT_Ys() * ht.upp;
		} else if ( ht.drag == 2 ) {
			ht.moveX = mx - ht.dragX;
			ht.moveY = my - ht.dragY;
		} else if ( ht.drag == 3 && ht.numStroke < HT_MAX_POINTS ) {
			const float lx = HT_ToX( ht.stroke[ht.numStroke - 1][0] ), ly = HT_ToY( ht.stroke[ht.numStroke - 1][1] );

			if ( fabsf( ht.cursorX - lx ) + fabsf( ht.cursorY - ly ) >= 4.0f ) {
				ht.stroke[ht.numStroke][0] = mx;
				ht.stroke[ht.numStroke][1] = my;
				ht.numStroke++;
			}
		} else if ( ht.drag == 4 ) {
			ht.stroke[1][0] = mx;
			ht.stroke[1][1] = my;
		}
	}
	if ( ht.released ) {
		if ( ht.drag == 2 && ( fabsf( ht.moveX ) > 0.5f || fabsf( ht.moveY ) > 0.5f ) ) {
			for ( int i = 0; i < ht.t.numObjs; i++ ) {
				htObj_t *o = &ht.t.objs[i];

				if ( o->id != ht.dragObj )
					continue;
				HT_Act( "move", va( ",\"id\":%i,\"x\":%.0f,\"y\":%.0f", o->id, o->x + ht.moveX, o->y + ht.moveY ) );
				// as C1B3R will have it, till it says
				o->x += ht.moveX;
				o->y += ht.moveY;
				for ( int k = 0; k < o->numPoints; k++ ) {
					o->points[k][0] += ht.moveX;
					o->points[k][1] += ht.moveY;
				}
			}
		} else if ( ht.drag == 3 && ht.numStroke >= 2 ) {
			HT_AddObject( HT_DRAW, ht.stroke[0][0], ht.stroke[0][1], NULL, ht.stroke, ht.numStroke );
		} else if ( ht.drag == 4 && ( ht.stroke[0][0] != ht.stroke[1][0] || ht.stroke[0][1] != ht.stroke[1][1] ) ) {
			HT_AddObject( HT_ARROW, ht.stroke[0][0], ht.stroke[0][1], NULL, ht.stroke, 2 );
		}
		ht.drag = 0;
		ht.moveX = ht.moveY = 0;
	}
	// the wheel zooms where you point
	if ( ht.wheel && HT_Hover( htBx, htBy, htBw, htBh ) ) {
		const float mx = HT_MapX( ht.cursorX ), my = HT_MapY( ht.cursorY );

		ht.upp = Com_Clamp( 0.25f, 64.0f, ht.upp * ( ht.wheel > 0 ? 1.25f : 0.8f ) );
		ht.viewX = mx - ( ht.cursorX - htBx - htBw * 0.5f ) * HT_Xs() * ht.upp;
		ht.viewY = my + ( ht.cursorY - htBy - htBh * 0.5f ) * HT_Ys() * ht.upp;
		ht.wheel = 0;
	}
}

// the owner's: the part of the map on the board now, framed for everyone (a square round the board's middle)
static void HT_FrameHere( void ) {
	const float side = Q_min( htBw * HT_Xs(), htBh * HT_Ys() ) * ht.upp;

	if ( !ht.t.framing ) {
		HT_Status( "This C1B3R can't frame the map yet: it needs updating" );
		return;
	}
	if ( side < 64.0f ) {
		HT_Status( "That's too close in to frame: zoom out a little" );
		return;
	}
	HT_Act( "set", va( ",\"frame\":[%.0f,%.0f,%.0f]", ht.viewX - side * 0.5f, ht.viewY + side * 0.5f, side ) );
	HT_Status( "Framed: charting it for everyone..." );
}

// the tools, down the left
static void HT_DrawTools( float x, float y, float w ) {
	const float h = 15;

	for ( int i = 0; i < HT_NUM_TOOLS; i++ ) {
		if ( HT_Button( x, y, w, h, htToolNames[i], (qboolean)( ht.tool == i ) ) ) {
			if ( i == HT_TOOL_LABEL && ht.tool == HT_TOOL_LABEL ) {
				ht.dialog = HT_DIALOG_LABEL;		// clicked again: the text typed again
				Q_strncpyz( ht.dialogBuf, ht.labelText, sizeof( ht.dialogBuf ) );
			} else if ( i == HT_TOOL_LABEL && !ht.labelText[0] ) {
				ht.dialog = HT_DIALOG_LABEL;
				ht.dialogBuf[0] = '\0';
			}
			ht.tool = i;
		}
		if ( HT_Hover( x, y, w, h ) && !ht.dialog ) {
			const char *tip = i == HT_TOOL_LABEL && ht.labelText[0] ? va( "LABEL  '%s' (click to retype)", ht.labelText ) : htToolTips[i];
			const float tw = HT_TextW( tip, 0.45f ) + HT_Wide( 8 );

			HT_Fill( x + w + HT_Wide( 4 ), y, tw, h, htPanel );
			HT_Frame( x + w + HT_Wide( 4 ), y, tw, h, htLine );
			HT_Text( x + w + HT_Wide( 8 ), y + 3, tip, htText, 0.45f );
		}
		y += h + 2;
	}
	y += 4;
	if ( HT_Button( x, y, w, h, va( "%i", htWidths[ht.widthIndex] ), qfalse ) )
		ht.widthIndex = ( ht.widthIndex + 1 ) % 4;
	y += h + 4;
	for ( int c = 0; c < 5; c++ ) {
		HT_Fill( x + 2, y, w - 4, 9, htColors[c] );
		if ( ht.color == c )
			HT_Frame( x, y - 2, w, 13, htWhite );
		if ( HT_Clicked( x, y - 2, w, 13 ) )
			ht.color = c;
		y += 14;
	}
	y += 4;
	if ( HT_Button( x, y, w, h, "Undo", qfalse, (qboolean)!ht.myAdds.empty() ) && !ht.myAdds.empty() ) {
		HT_Act( "remove", va( ",\"id\":%i", ht.myAdds.back() ) );
		ht.myAdds.pop_back();
	}
	// the owner's framing: what's on the board now charted sharp for everyone, or the whole map again
	y = htBy + htBh - ( h + 2 ) * 5;
	if ( HT_Button( x, y, w, h, "Frame", ht.t.framed, ht.t.mine ) )
		HT_FrameHere();
	if ( HT_Hover( x, y, w, h ) && !ht.dialog ) {
		const char *tip = "FRAME  what's on the board now, charted sharp for everyone at the table and on its display";
		const float tw = HT_TextW( tip, 0.45f ) + HT_Wide( 8 );

		HT_Fill( x + w + HT_Wide( 4 ), y, tw, h, htPanel );
		HT_Frame( x + w + HT_Wide( 4 ), y, tw, h, htLine );
		HT_Text( x + w + HT_Wide( 8 ), y + 3, tip, htText, 0.45f );
	}
	y += h + 2;
	if ( ht.t.framed && HT_Button( x, y, w, h, "Whole", qfalse, ht.t.mine ) )
		HT_Act( "set", ",\"frame\":null" );
	// the view
	y = htBy + htBh - ( h + 2 ) * 3;
	if ( HT_Button( x, y, w, h, "Map", qfalse, ht.t.mine ) ) {
		ht.dialog = HT_DIALOG_MAP;
		ht.find[0] = '\0';
		ht.numMaps = CL_HoloMap_List( ht.maps, HT_MAX_MAPS );
		ht.mapScroll = 0;
		ht.mapPick = -1;
	}
	y += h + 2;
	if ( HT_Button( x, y, w, h, "Me", qfalse, HT_OnMyMap() ) && cl.snap.valid ) {
		ht.viewX = cl.snap.ps.origin[0];
		ht.viewY = cl.snap.ps.origin[1];
		ht.slice = cl.snap.ps.origin[2];
	}
	y += h + 2;
	if ( HT_Button( x, y, w, h, "Fit", qfalse ) )
		HT_Fit();
}

// between the board and the panel: zoom, and the height the map's cut at
static void HT_DrawSlice( float x, float y, float w, float h ) {
	const float trackY = y + 60, trackH = h - 110;
	const float lo = ht.map.minZ, hi = ht.map.maxZ + HT_SLICE_STEP;

	if ( HT_Button( x, y, w, 15, "+", qfalse ) )
		ht.upp = Q_max( 0.25f, ht.upp * 0.8f );
	if ( HT_Button( x, y + 18, w, 15, "-", qfalse ) )
		ht.upp = Q_min( 64.0f, ht.upp * 1.25f );
	if ( HT_Button( x, y + 40, w, 15, "^", qfalse ) )
		ht.slice += HT_SLICE_STEP;
	HT_Fill( x + w * 0.5f, trackY, 1, trackH, htLine );
	for ( int i = 0; i <= 8; i++ )
		HT_Fill( x + w * 0.5f - HT_Wide( 3 ), trackY + trackH * i / 8, HT_Wide( 6 ), 1, htLine );
	if ( hi > lo ) {
		const float f = 1.0f - Com_Clamp( 0.0f, 1.0f, ( ht.slice - lo ) / ( hi - lo ) );

		HT_Fill( x + 1, trackY + trackH * f - 2, w - 2, 4, htAccent );
		if ( ht.click && HT_In( x, trackY - 4, w, trackH + 8, ht.clickX, ht.clickY ) ) {
			ht.click = qfalse;
			ht.drag = 6;
		}
		if ( ht.drag == 6 && ht.mouseDown )
			ht.slice = lo + ( 1.0f - Com_Clamp( 0.0f, 1.0f, ( ht.cursorY - trackY ) / trackH ) ) * ( hi - lo );
		if ( ht.drag == 6 && ht.released )
			ht.drag = 0;
	}
	if ( HT_Button( x, trackY + trackH + 6, w, 15, "v", qfalse ) )
		ht.slice -= HT_SLICE_STEP;
	ht.slice = Com_Clamp( lo, hi, ht.slice );
	HT_Text( x, trackY + trackH + 24, va( "%.0f", ht.slice ), htDim, 0.42f );
}

static void HT_PanelList( float x, float *y, float w, float bottom ) {
	const int rows = (int)( ( bottom - *y ) / 12 );

	HT_Text( x, *y, "ON THE TABLE", htAccent, 0.45f );
	HT_Text( x + w - HT_TextW( va( "%i/%i", ht.t.numObjs, HT_MAX_OBJECTS ), 0.45f ), *y, va( "%i/%i", ht.t.numObjs, HT_MAX_OBJECTS ), htDim, 0.45f );
	*y += 13;
	if ( !ht.t.numObjs ) {
		HT_Text( x, *y, "Nothing yet.", htDim, 0.45f );
		return;
	}
	ht.listScroll = Com_Clampi( 0, Q_max( 0, ht.t.numObjs - rows ), ht.listScroll );
	for ( int i = ht.listScroll; i < ht.t.numObjs && i < ht.listScroll + rows; i++ ) {
		const htObj_t *o = &ht.t.objs[i];
		const char *what = o->kind == HT_MARKER ? va( "%s  %i", htKindTitles[o->kind], o->num ) : o->kind == HT_LABEL
			? va( "%s  %s", htKindTitles[o->kind], o->text ) : htKindTitles[o->kind];

		HT_TextFit( x + HT_Wide( 2 ), *y, w - HT_Wide( 20 ), what, htColors[o->color], 0.45f );
		if ( HT_MayEdit() && HT_Button( x + w - HT_Wide( 14 ), *y - 1, HT_Wide( 14 ), 11, "x", qfalse ) )
			HT_Act( "remove", va( ",\"id\":%i", o->id ) );
		*y += 12;
	}
	if ( ht.wheel && HT_Hover( x, *y - rows * 12, w, rows * 12 ) ) {
		ht.listScroll += ht.wheel;
		ht.wheel = 0;
	}
}

static int HT_NearestDisplay( void );

// the right panel: the table, who's at it, what's on it; the buttons under
static void HT_DrawPanel( float x, float y, float w, float bottom ) {
	HT_Fill( x - HT_Wide( 6 ), y - 4, w + HT_Wide( 12 ), bottom - y + 8, htPanel );
	HT_TextFit( x, y, w, ht.t.name, htWhite, 0.75f );
	y += 16;
	HT_Text( x, y, va( "%i/%i objects", ht.t.numObjs, HT_MAX_OBJECTS ), htDim, 0.45f );
	y += 14;
	if ( ht.saveView ) {
		HT_Text( x, y, "SAVE TO SLOT", htAccent, 0.45f );
		y += 14;
		if ( !ht.savedKnown )
			HT_Text( x, y, "...", htDim, 0.45f );
		for ( int s = 0; s < 4 && ht.savedKnown; s++ ) {
			HT_TextFit( x, y + 2, w - HT_Wide( 56 ), va( "%i  %s", s + 1, ht.saved[s][0] ? ht.saved[s] : "Empty" ), ht.saved[s][0] ? htText : htDim, 0.45f );
			if ( HT_Button( x + w - HT_Wide( 52 ), y, HT_Wide( 52 ), 13, ht.saved[s][0] ? "Replace" : "Save", qfalse ) ) {
				HT_Act( "save", va( ",\"slot\":%i", s + 1 ) );
				ht.saveView = qfalse;
			}
			y += 16;
		}
		if ( HT_Button( x + w - HT_Wide( 52 ), y + 4, HT_Wide( 52 ), 13, "Back", qfalse ) )
			ht.saveView = qfalse;
		return;
	}
	HT_Text( x, y, "PEOPLE", htAccent, 0.45f );
	HT_Text( x + w - HT_TextW( va( "%i/%i", ht.t.numPeople, HT_MAX_PEOPLE ), 0.45f ), y, va( "%i/%i", ht.t.numPeople, HT_MAX_PEOPLE ), htDim, 0.45f );
	y += 13;
	for ( int i = 0; i < ht.t.numPeople; i++ ) {
		const htPerson_t *p = &ht.t.people[i];

		if ( p->me )
			HT_Fill( x, y - 1, HT_Wide( 2 ), 11, htAccent );
		HT_TextFit( x + HT_Wide( 5 ), y, w - HT_Wide( 50 ), p->name, p->me ? htWhite : htText, 0.5f );
		if ( p->owner )
			HT_Text( x + w - HT_TextW( "OWNER", 0.42f ), y + 1, "OWNER", htAccent, 0.42f );
		y += 12;
	}
	y += 4;
	if ( HT_Toggle( x, y, w, "SHARE MY POSITION", ht.share, qtrue ) ) {
		ht.share = (qboolean)!ht.share;
		if ( !ht.share )
			HT_Act( "position", ",\"share\":false" );
		ht.posTime = 0;
	}
	y += 15;
	if ( HT_Toggle( x, y, w, "EVERYONE EDITS", ht.t.everyone, ht.t.mine ) )
		HT_Act( "set", va( ",\"everyone\":%s", ht.t.everyone ? "false" : "true" ) );
	y += 16;
	{
		const char *hint = ht.tool == HT_TOOL_LABEL ? ( ht.labelText[0] ? va( "Click to place '%s'. It stays ready.", ht.labelText ) : "Type the label's text first." )
			: htToolHints[ht.tool];

		if ( ht.t.display )
			HT_Text( x, y, va( "On screen: display %i", ht.t.display ), htText, 0.42f ), y += 11;
		HT_TextFit( x, y, w, hint, htDim, 0.42f );
		y += 16;
	}
	HT_PanelList( x, &y, w, bottom - 40 );

	// the buttons under: save, rename, display, clear, leave
	{
		const float bw = ( w - HT_Wide( 8 ) ) / 3.0f, by = bottom - 34;

		if ( HT_Button( x, by, bw, 14, "Save", qfalse, (qboolean)( CL_Presence_Session() != NULL ) ) ) {
			ht.saveView = qtrue;
			HT_AskSaved();
		}
		if ( HT_Button( x + bw + HT_Wide( 4 ), by, bw, 14, "Rename", qfalse, ht.t.mine ) ) {
			ht.dialog = HT_DIALOG_RENAME;
			Q_strncpyz( ht.dialogBuf, ht.t.name, sizeof( ht.dialogBuf ) );
		}
		if ( HT_Button( x + ( bw + HT_Wide( 4 ) ) * 2, by, bw, 14, ht.t.display ? "Off screen" : "Display", (qboolean)( ht.t.display != 0 ), ht.t.mine ) ) {
			if ( ht.t.display )
				HT_Act( "display", ",\"display\":-1" );
			else {
				const int d = HT_NearestDisplay();

				if ( d > 0 )
					HT_Act( "display", va( ",\"display\":%i", d ) );
				else
					HT_Status( "No display near you: stand by one placed in the world" );
			}
		}
		if ( ht.clearArmed && cls.realtime - ht.clearTime > 3000 )
			ht.clearArmed = qfalse;
		if ( HT_Button( x, by + 17, bw, 14, ht.clearArmed ? "Sure?" : "Clear", ht.clearArmed, ht.t.mine ) ) {
			if ( ht.clearArmed ) {
				HT_Act( "clear", "" );
				ht.clearArmed = qfalse;
				ht.myAdds.clear();
			} else {
				ht.clearArmed = qtrue;
				ht.clearTime = cls.realtime;
			}
		}
		if ( HT_Button( x + bw + HT_Wide( 4 ), by + 17, bw * 2 + HT_Wide( 4 ), 14, "Leave the table", qfalse ) )
			HT_Act( "leave", "" );
	}
}

static void HT_DrawTable( void ) {
	const float top = 16, bottom = SCREEN_HEIGHT - 6;
	const float toolsW = HT_Wide( 34 ), panelW = HT_Wide( 150 ), sliceW = HT_Wide( 18 );
	const float boardH = bottom - top - 4;
	float boardW = SCREEN_WIDTH - toolsW - panelW - sliceW - HT_Wide( 30 );

	htBx = HT_Wide( 6 ) + toolsW + HT_Wide( 6 );
	htBy = top + 2;
	htBw = boardW;
	htBh = boardH;
	HT_Fill( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, htShade );
	HT_DrawBoard();
	// the top bar
	HT_Fill( 0, 0, SCREEN_WIDTH, top, htPanel );
	HT_Fill( 0, top - 1, SCREEN_WIDTH, 1, htLine );
	HT_Text( HT_Wide( 6 ), 3, va( "%s%s  /  Z %.0f  /  %.0f U", ht.t.map, HT_OnMyMap() ? "" : " (not your map)", ht.slice,
		htBw * HT_Xs() * ht.upp ), htText, 0.5f );
	if ( ht.status[0] && cls.realtime - ht.statusTime < 6000 )
		HT_Text( SCREEN_WIDTH - HT_Wide( 140 ) - HT_TextW( ht.status, 0.5f ), 3, ht.status, htWhite, 0.5f );
	HT_Text( SCREEN_WIDTH - HT_Wide( 100 ), 3, "Holo Table", htAccent, 0.5f );
	if ( HT_Button( SCREEN_WIDTH - HT_Wide( 18 ), 1, HT_Wide( 16 ), 13, "x", qfalse ) )
		CL_HoloTable_Close();
	// down the left, the slice, the panel
	HT_Fill( 0, top, toolsW + HT_Wide( 12 ), bottom - top + 6, htPanel );
	HT_DrawTools( HT_Wide( 6 ), top + 4, toolsW );
	HT_DrawSlice( htBx + htBw + HT_Wide( 6 ), htBy, sliceW, htBh );
	HT_DrawPanel( SCREEN_WIDTH - panelW - HT_Wide( 6 ), top + 6, panelW, bottom );
	// what happened lately, at the board's foot on the right (the scale bar's on the left)
	for ( int i = 0; i < ht.t.numEvents && i < 2; i++ ) {
		const char *e = ht.t.events[ht.t.numEvents - Q_min( 2, ht.t.numEvents ) + i];

		HT_Text( htBx + htBw - HT_Wide( 8 ) - HT_TextW( e, 0.42f ), htBy + htBh - 24 + i * 10, e, htDim, 0.42f );
	}
}

/*
===============================================================================

The lobby, the saved tables, the dialogs

===============================================================================
*/

static void HT_Box( float x, float y, float w, float h, const char *title, const char *sub ) {
	HT_Fill( x, y, w, h, htPanel );
	HT_Frame( x, y, w, h, htLine );
	HT_Fill( x, y, w, 14, htBack );
	HT_Text( x + HT_Wide( 6 ), y + 2, title, htWhite, 0.55f );
	if ( sub )
		HT_Text( x + HT_Wide( 8 ) + HT_TextW( title, 0.55f ), y + 3, sub, htDim, 0.45f );
	if ( ht.status[0] && cls.realtime - ht.statusTime < 6000 )
		HT_Text( x + w - HT_Wide( 26 ) - HT_TextW( ht.status, 0.45f ), y + 3, ht.status, htText, 0.45f );
	if ( HT_Button( x + w - HT_Wide( 16 ), y + 1, HT_Wide( 14 ), 12, "x", qfalse ) )
		CL_HoloTable_Close();
}

static void HT_DrawLobby( void ) {
	const float w = HT_Wide( 380 ), h = 230, x = ( SCREEN_WIDTH - w ) * 0.5f, y = ( SCREEN_HEIGHT - h ) * 0.5f;
	float ry = y + 22;
	int seats = 0;

	for ( int i = 0; i < ht.numLobbies; i++ )
		seats += ht.lobbies[i].people;
	HT_Box( x, y, w, h, "HOLO TABLE", "Lobby" );
	HT_Text( x + HT_Wide( 12 ), ry, "TABLES ON THIS SERVER", htAccent, 0.45f );
	HT_Text( x + w - HT_Wide( 12 ) - HT_TextW( va( "%i/4 TABLES  %i/32 SEATS", ht.numLobbies, seats ), 0.45f ), ry,
		va( "%i/4 TABLES  %i/32 SEATS", ht.numLobbies, seats ), htDim, 0.45f );
	ry += 14;
	if ( !ht.numLobbies )
		HT_Text( x + HT_Wide( 12 ), ry + 4, "No tables yet. Start one: you can rename it later.", htText, 0.5f ), ry += 18;
	for ( int i = 0; i < ht.numLobbies; i++ ) {
		const htLobby_t *l = &ht.lobbies[i];

		HT_Fill( x + HT_Wide( 10 ), ry, w - HT_Wide( 20 ), 22, htBack );
		HT_TextFit( x + HT_Wide( 14 ), ry + 1, w - HT_Wide( 90 ), l->name, htWhite, 0.55f );
		HT_TextFit( x + HT_Wide( 14 ), ry + 12, w - HT_Wide( 90 ), va( "%s's  .  %s  .  %i at it  .  %i objects", l->owner, l->map, l->people, l->objects ), htDim, 0.42f );
		if ( HT_Button( x + w - HT_Wide( 64 ), ry + 4, HT_Wide( 50 ), 14, "Join", qfalse ) )
			HT_Act( "join", va( ",\"table\":%i", l->id ) );
		ry += 25;
	}
	ry = y + h - 74;
	HT_Fill( x + HT_Wide( 10 ), ry - 4, w - HT_Wide( 20 ), 1, htLine );
	HT_Text( x + HT_Wide( 12 ), ry, "START", htAccent, 0.45f );
	ry += 14;
	if ( HT_Button( x + HT_Wide( 12 ), ry, HT_Wide( 170 ), 30, "", qfalse, (qboolean)( cls.state == CA_ACTIVE ) ) )
		HT_Act( "create", HT_Str( "map", HT_MyMap() ) );
	HT_Text( x + HT_Wide( 22 ), ry + 4, "+  NEW TABLE", htWhite, 0.55f );
	HT_Text( x + HT_Wide( 34 ), ry + 17, "Charted where you stand", htDim, 0.42f );
	if ( HT_Button( x + w - HT_Wide( 182 ), ry, HT_Wide( 170 ), 30, "", qfalse ) ) {
		ht.page = HT_PAGE_SAVED;
		HT_AskSaved();
	}
	HT_Text( x + w - HT_Wide( 172 ), ry + 4, "LOAD SAVED", htWhite, 0.55f );
	HT_Text( x + w - HT_Wide( 172 ), ry + 17, "From your account", htDim, 0.42f );
	if ( HT_Button( x + w - HT_Wide( 70 ), y + h - 18, HT_Wide( 58 ), 13, "Refresh", qfalse ) )
		ht.lobbyTime = 0;
}

static void HT_DrawSaved( void ) {
	const float w = HT_Wide( 380 ), h = 230, x = ( SCREEN_WIDTH - w ) * 0.5f, y = ( SCREEN_HEIGHT - h ) * 0.5f;
	float ry = y + 22;

	HT_Box( x, y, w, h, "HOLO TABLE", "Saved tables: one opens as a new table" );
	HT_Text( x + HT_Wide( 12 ), ry, "YOUR SAVED TABLES", htAccent, 0.45f );
	ry += 14;
	for ( int s = 0; s < 4; s++ ) {
		const qboolean full = (qboolean)( ht.savedKnown && ht.saved[s][0] );

		HT_Fill( x + HT_Wide( 10 ), ry, w - HT_Wide( 20 ), 34, htBack );
		HT_Text( x + HT_Wide( 16 ), ry + 3, va( "SLOT %i", s + 1 ), htDim, 0.42f );
		HT_Text( x + HT_Wide( 16 ), ry + 15, !ht.savedKnown ? "..." : full ? ht.saved[s] : "Empty", full ? htWhite : htDim, 0.55f );
		if ( full )
			HT_Text( x + HT_Wide( 160 ), ry + 17, ht.savedMaps[s], htDim, 0.42f );
		if ( HT_Button( x + w - HT_Wide( 64 ), ry + 10, HT_Wide( 50 ), 14, "Load", qfalse, full ) )
			HT_Act( "load", va( ",\"slot\":%i", s + 1 ) );
		ry += 38;
	}
	if ( HT_Button( x + HT_Wide( 12 ), y + h - 18, HT_Wide( 50 ), 13, "Back", qfalse ) )
		ht.page = HT_PAGE_LOBBY;
}

// a line of text typed: a label's, or the table's name
static void HT_DrawTextDialog( void ) {
	const float w = HT_Wide( 300 ), h = 84, x = ( SCREEN_WIDTH - w ) * 0.5f, y = ( SCREEN_HEIGHT - h ) * 0.5f;
	const int max = ht.dialog == HT_DIALOG_LABEL ? HT_LABEL_LEN : HT_NAME_LEN;

	HT_Fill( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, htShade );
	HT_Fill( x, y, w, h, htPanel );
	HT_Frame( x, y, w, h, htAccent );
	HT_Text( x + ( w - HT_TextW( "HOLO TABLE", 0.6f ) ) * 0.5f, y + 4, "HOLO TABLE", htAccent, 0.6f );
	HT_Text( x + ( w - HT_TextW( ht.dialog == HT_DIALOG_LABEL ? "Label text" : "The table's name", 0.5f ) ) * 0.5f, y + 18,
		ht.dialog == HT_DIALOG_LABEL ? "Label text" : "The table's name", htText, 0.5f );
	HT_Fill( x + HT_Wide( 10 ), y + 32, w - HT_Wide( 20 ), 15, htBack );
	HT_Frame( x + HT_Wide( 10 ), y + 32, w - HT_Wide( 20 ), 15, htAccent );
	HT_Text( x + HT_Wide( 14 ), y + 35, va( "%s%s", ht.dialogBuf, ( cls.realtime >> 9 ) & 1 ? "_" : "" ), htWhite, 0.5f );
	HT_Text( x + HT_Wide( 10 ), y + 50, "Enter saves. Esc cancels.", htDim, 0.4f );
	HT_Text( x + w - HT_Wide( 10 ) - HT_TextW( va( "%i/%i", (int)strlen( ht.dialogBuf ), max ), 0.4f ), y + 50,
		va( "%i/%i", (int)strlen( ht.dialogBuf ), max ), htDim, 0.4f );
	if ( HT_Button( x + w - HT_Wide( 130 ), y + h - 20, HT_Wide( 56 ), 14, "OK", qfalse ) )
		CL_HoloTable_KeyEvent( A_ENTER, qtrue );
	if ( HT_Button( x + w - HT_Wide( 66 ), y + h - 20, HT_Wide( 56 ), 14, "Cancel", qfalse ) )
		ht.dialog = HT_DIALOG_NONE;
}

static void HT_ChooseMap( const char *name ) {
	HT_Act( "set", HT_Str( "map", name ) );
	ht.dialog = HT_DIALOG_NONE;
}

static void HT_DrawMapDialog( void ) {
	const float w = HT_Wide( 380 ), h = 260, x = ( SCREEN_WIDTH - w ) * 0.5f, y = ( SCREEN_HEIGHT - h ) * 0.5f;
	const int rows = 13;
	int shown[HT_MAX_MAPS], count = 0;
	float ry;

	for ( int i = 0; i < ht.numMaps; i++ ) {
		if ( !ht.find[0] || Q_stristr( ht.maps[i], ht.find ) )
			shown[count++] = i;
	}
	HT_Fill( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, htShade );
	HT_Box( x, y, w, h, "PICK MAP", "Maps installed on this computer" );
	HT_Text( x + HT_Wide( 12 ), y + 22, "FIND", htAccent, 0.45f );
	HT_Fill( x + HT_Wide( 50 ), y + 20, w - HT_Wide( 62 ), 13, htBack );
	HT_Text( x + HT_Wide( 54 ), y + 22, ht.find[0] ? va( "%s%s", ht.find, ( cls.realtime >> 9 ) & 1 ? "_" : "" ) : "type part of a name",
		ht.find[0] ? htWhite : htDim, 0.45f );
	ht.mapScroll = Com_Clampi( 0, Q_max( 0, count - rows ), ht.mapScroll );
	ry = y + 40;
	for ( int k = ht.mapScroll; k < count && k < ht.mapScroll + rows; k++ ) {
		const int i = shown[k];
		const qboolean lit = (qboolean)( ht.mapPick == i );

		if ( lit || HT_Hover( x + HT_Wide( 10 ), ry, w - HT_Wide( 20 ), 13 ) )
			HT_Fill( x + HT_Wide( 10 ), ry, w - HT_Wide( 20 ), 13, lit ? htButtonLit : htButton );
		if ( lit )
			HT_Frame( x + HT_Wide( 10 ), ry, w - HT_Wide( 20 ), 13, htAccent );
		HT_Text( x + HT_Wide( 16 ), ry + 2, ht.maps[i], htText, 0.48f );
		if ( HT_Clicked( x + HT_Wide( 10 ), ry, w - HT_Wide( 20 ), 13 ) ) {
			if ( ht.mapPick == i ) {
				HT_ChooseMap( ht.maps[i] );		// a second click chooses
				return;
			}
			ht.mapPick = i;
		}
		ry += 14;
	}
	if ( count )
		HT_Text( x + w - HT_Wide( 12 ) - HT_TextW( va( "%i-%i of %i", ht.mapScroll + 1, Q_min( count, ht.mapScroll + rows ), count ), 0.42f ),
			y + h - 34, va( "%i-%i of %i", ht.mapScroll + 1, Q_min( count, ht.mapScroll + rows ), count ), htDim, 0.42f );
	HT_Text( x + HT_Wide( 12 ), y + h - 16, "Type to find. Enter or a second click chooses. Esc cancels.", htDim, 0.4f );
	if ( HT_Button( x + w - HT_Wide( 130 ), y + h - 19, HT_Wide( 56 ), 14, "Choose", qfalse, (qboolean)( ht.mapPick >= 0 ) ) )
		HT_ChooseMap( ht.maps[ht.mapPick] );
	if ( HT_Button( x + w - HT_Wide( 66 ), y + h - 19, HT_Wide( 56 ), 14, "Cancel", qfalse ) )
		ht.dialog = HT_DIALOG_NONE;
	if ( ht.wheel ) {
		ht.mapScroll += ht.wheel * 3;
		ht.wheel = 0;
	}
}

/*
===============================================================================

The window

===============================================================================
*/

static void HT_Fonts( void ) {
	if ( !ht.font )
		ht.font = re->RegisterFont( "arialnb" );
	if ( !ht.titleFont )
		ht.titleFont = re->RegisterFont( "ergoec" );
	if ( !ht.font )
		ht.font = cls.menuFont;
	if ( !ht.titleFont )
		ht.titleFont = ht.font;
}

void CL_HoloTable_Open( void ) {
	if ( cls.state != CA_ACTIVE )
		return;
	HT_Fonts();
	ht.open = qtrue;
	ht.page = ht.joined ? HT_PAGE_TABLE : HT_PAGE_LOBBY;
	ht.lobbyTime = 0;
	ht.cursorX = SCREEN_WIDTH * 0.5f;
	ht.cursorY = SCREEN_HEIGHT * 0.5f;
	ht.click = ht.released = ht.mouseDown = qfalse;
	ht.drag = 0;
	Key_SetCatcher( Key_GetCatcher() | KEYCATCH_HOLOTABLE );
}

void CL_HoloTable_Close( void ) {
	ht.open = qfalse;
	ht.dialog = HT_DIALOG_NONE;
	ht.drag = 0;
	ht.saveView = qfalse;
	Key_SetCatcher( Key_GetCatcher() & ~KEYCATCH_HOLOTABLE );
}

void CL_HoloTable_Escape( void ) {
	if ( ht.dialog ) {
		ht.dialog = HT_DIALOG_NONE;
		return;
	}
	if ( ht.saveView ) {
		ht.saveView = qfalse;
		return;
	}
	if ( ht.page == HT_PAGE_SAVED ) {
		ht.page = HT_PAGE_LOBBY;
		return;
	}
	CL_HoloTable_Close();
}

void CL_HoloTable_Draw( void ) {
	if ( !ht.open )
		return;
	if ( cls.state != CA_ACTIVE ) {
		CL_HoloTable_Close();
		return;
	}
	HT_Fonts();
	if ( ht.page == HT_PAGE_TABLE && ht.t.in )
		HT_DrawTable();
	else if ( ht.page == HT_PAGE_SAVED )
		HT_DrawSaved();
	else {
		if ( ht.page == HT_PAGE_TABLE )
			HT_Fill( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, htShade );
		if ( ht.page == HT_PAGE_TABLE && ht.joined ) {
			const char *text = "Sitting down at the table...";

			HT_Text( ( SCREEN_WIDTH - HT_TextW( text, 0.6f ) ) * 0.5f, SCREEN_HEIGHT * 0.5f, text, htText, 0.6f );
		} else {
			ht.page = HT_PAGE_LOBBY;
			HT_DrawLobby();
		}
	}
	if ( ht.dialog == HT_DIALOG_LABEL || ht.dialog == HT_DIALOG_RENAME )
		HT_DrawTextDialog();
	else if ( ht.dialog == HT_DIALOG_MAP )
		HT_DrawMapDialog();
	ht.click = qfalse;
	ht.released = qfalse;
	ht.wheel = 0;
	re->DrawStretchPic( ht.cursorX, ht.cursorY, HT_Wide( 32 ), 32, 0, 0, 1, 1, cls.cursorShader );
}

void CL_HoloTable_KeyEvent( int key, qboolean down ) {
	if ( !ht.open )
		return;
	if ( key == A_MOUSE1 ) {
		ht.mouseDown = down;
		if ( down ) {
			ht.click = qtrue;
			ht.clickX = ht.cursorX;
			ht.clickY = ht.cursorY;
		} else {
			ht.released = qtrue;
		}
		return;
	}
	if ( !down )
		return;
	if ( key == A_MWHEELUP || key == A_MWHEELDOWN ) {
		ht.wheel += key == A_MWHEELUP ? -1 : 1;
		return;
	}
	// typing
	if ( ht.dialog == HT_DIALOG_LABEL || ht.dialog == HT_DIALOG_RENAME ) {
		if ( key == A_ENTER || key == A_KP_ENTER ) {
			char text[64];

			Q_strncpyz( text, ht.dialogBuf, sizeof( text ) );
			Q_CleanStr( text );
			if ( ht.dialog == HT_DIALOG_LABEL ) {
				Q_strncpyz( ht.labelText, text, sizeof( ht.labelText ) );
				ht.tool = HT_TOOL_LABEL;
			} else if ( text[0] ) {
				HT_Act( "set", HT_Str( "name", text ) );
			}
			ht.dialog = HT_DIALOG_NONE;
		} else if ( key == A_BACKSPACE ) {
			const int len = (int)strlen( ht.dialogBuf );

			if ( len )
				ht.dialogBuf[len - 1] = '\0';
		}
		return;
	}
	if ( ht.dialog == HT_DIALOG_MAP ) {
		if ( key == A_ENTER || key == A_KP_ENTER ) {
			if ( ht.mapPick >= 0 )
				HT_ChooseMap( ht.maps[ht.mapPick] );
			else {
				for ( int i = 0; i < ht.numMaps; i++ ) {
					if ( !ht.find[0] || Q_stristr( ht.maps[i], ht.find ) ) {
						HT_ChooseMap( ht.maps[i] );
						break;
					}
				}
			}
		} else if ( key == A_BACKSPACE ) {
			const int len = (int)strlen( ht.find );

			if ( len )
				ht.find[len - 1] = '\0';
			ht.mapScroll = 0;
		}
		return;
	}
}

void CL_HoloTable_CharEvent( int ch ) {
	char *buf;
	int max;

	if ( !ht.open || ch < 32 || ch == 127 )
		return;
	if ( ht.dialog == HT_DIALOG_LABEL || ht.dialog == HT_DIALOG_RENAME ) {
		buf = ht.dialogBuf;
		max = ht.dialog == HT_DIALOG_LABEL ? HT_LABEL_LEN : HT_NAME_LEN;
	} else if ( ht.dialog == HT_DIALOG_MAP ) {
		buf = ht.find;
		max = (int)sizeof( ht.find ) - 1;
		ht.mapScroll = 0;
		ht.mapPick = -1;
	} else {
		return;
	}
	{
		const int len = (int)strlen( buf );

		if ( len < max ) {
			buf[len] = (char)ch;
			buf[len + 1] = '\0';
		}
	}
}

void CL_HoloTable_MouseEvent( int dx, int dy ) {
	ht.cursorX = Com_Clamp( 0, SCREEN_WIDTH, ht.cursorX + dx );
	ht.cursorY = Com_Clamp( 0, SCREEN_HEIGHT, ht.cursorY + dy );
}

/*
===============================================================================

Displays in the world (placed with the world editor, cl_worlditems.cpp's kind display)

===============================================================================
*/

typedef struct {
	int				id;
	htTable_t		t;
	qboolean		known;			// asked once at least
	httpRequest_t	req;
	int				reqFor;			// the display it was asked for (its slot may have been taken since)
	int				nextAsk;		// nothing on it, or no answer: asked again from then
	int				seenFrame;
	float			dist;
	// where it stands this frame, for its words
	vec3_t			corner;			// its top left
	vec3_t			right, down, fwd;
	float			w, h;
	qboolean		holo, facing;
} htDisplay_t;

static htDisplay_t htDisplays[HT_MAX_DISPLAYS];
static refdef_t htView;
static int htViewFrame;

typedef struct {
	int		id;
	vec3_t	pos;
} htDisplaySpot_t;
static htDisplaySpot_t htSpots[16];
static int htNumSpots, htSpotsFrame;

static htDisplay_t *HT_Display( int id, qboolean make ) {
	htDisplay_t *free = NULL;

	for ( int i = 0; i < HT_MAX_DISPLAYS; i++ ) {
		if ( htDisplays[i].id == id )
			return &htDisplays[i];
		if ( !free || htDisplays[i].seenFrame < free->seenFrame )
			free = &htDisplays[i];
	}
	if ( !make || !free )
		return NULL;
	memset( &free->t, 0, sizeof( free->t ) );
	free->id = id;
	free->nextAsk = 0;
	free->known = qfalse;
	return free;
}

// the display nearest us this frame (or last), 0 none within reach
static int HT_NearestDisplay( void ) {
	int best = 0;
	float bestD = 1536.0f;

	for ( int i = 0; i < htNumSpots; i++ ) {
		const float d = Distance( htSpots[i].pos, cl.snap.ps.origin );

		if ( d < bestD ) {
			bestD = d;
			best = htSpots[i].id;
		}
	}
	return best;
}

static void HT_Quad( const vec3_t a, const vec3_t b, const vec3_t c, const vec3_t d, const float *color, qhandle_t shader,
	float s0 = 0, float t0 = 0, float s1 = 1, float t1 = 1 ) {
	polyVert_t v[4];
	const float *p[4] = { a, b, c, d };
	const float st[4][2] = { { s0, t0 }, { s1, t0 }, { s1, t1 }, { s0, t1 } };

	for ( int i = 0; i < 4; i++ ) {
		VectorCopy( p[i], v[i].xyz );
		v[i].st[0] = st[i][0];
		v[i].st[1] = st[i][1];
		for ( int k = 0; k < 4; k++ )
			v[i].modulate[k] = (byte)( Com_Clamp( 0.0f, 1.0f, color[k] ) * 255 );
	}
	re->AddPolyToScene( shader, 4, v, 1 );
	{
		polyVert_t back[4];

		for ( int i = 0; i < 4; i++ )
			back[i] = v[3 - i];
		re->AddPolyToScene( shader, 4, back, 1 );
	}
}

// a point on the display, u across and v down (0..1 of its width and height), a little out from it
static void HT_On( const htDisplay_t *d, float u, float v, float out, vec3_t p ) {
	VectorMA( d->corner, u * d->w, d->right, p );
	VectorMA( p, v * d->h, d->down, p );
	VectorMA( p, out, d->fwd, p );
}

static void HT_Rect( const htDisplay_t *d, float u0, float v0, float u1, float v1, float out, const float *color, qhandle_t shader = 0 ) {
	vec3_t a, b, c, e;

	HT_On( d, u0, v0, out, a );
	HT_On( d, u1, v0, out, b );
	HT_On( d, u1, v1, out, c );
	HT_On( d, u0, v1, out, e );
	HT_Quad( a, b, c, e, color, shader ? shader : cls.whiteShader );
}

static void HT_DLine( const htDisplay_t *d, float u0, float v0, float u1, float v1, float thick, float out, const float *color ) {
	vec3_t a, b, side, q[4];
	const float du = ( u1 - u0 ) * d->w, dv = ( v1 - v0 ) * d->h, len = sqrtf( du * du + dv * dv );

	if ( len < 0.01f )
		return;
	HT_On( d, u0, v0, out, a );
	HT_On( d, u1, v1, out, b );
	// across the line, in the display's plane
	VectorScale( d->right, -dv / len * thick * 0.5f, side );
	VectorMA( side, du / len * thick * 0.5f, d->down, side );
	VectorAdd( a, side, q[0] );
	VectorAdd( b, side, q[1] );
	VectorSubtract( b, side, q[2] );
	VectorSubtract( a, side, q[3] );
	HT_Quad( q[0], q[1], q[2], q[3], color, cls.whiteShader );
}

static void HT_DRing( const htDisplay_t *d, float u, float v, float r, float thick, float out, const float *color ) {
	const int steps = 16;

	for ( int i = 0; i < steps; i++ ) {
		const float a0 = i * 2 * (float)M_PI / steps, a1 = ( i + 1 ) * 2 * (float)M_PI / steps;

		HT_DLine( d, u + r * cosf( a0 ) / d->w, v + r * sinf( a0 ) / d->h, u + r * cosf( a1 ) / d->w, v + r * sinf( a1 ) / d->h, thick, out, color );
	}
}

// the display's layout: the map's square, in u and v
static void HT_DisplayMap( const htDisplay_t *d, float *u0, float *v0, float *size ) {
	*size = Q_min( 0.66f * d->h, 0.55f * d->w );
	*u0 = 0.05f;
	*v0 = 0.17f;
}

static void HT_MapOnDisplay( const htDisplay_t *d, const holoMapView_t *m, float mx, float my, float *u, float *v ) {
	float u0, v0, size;

	HT_DisplayMap( d, &u0, &v0, &size );
	*u = u0 + ( mx - m->originX ) / m->span * size / d->w;
	*v = v0 + ( m->originY - my ) / m->span * size / d->h;
}

void CL_HoloTable_AddDisplay( const refdef_t *fd, int id, const vec3_t pos, const vec3_t angles, float w, float h, qboolean holo, qboolean both ) {
	static const float frame[4] = { 0.45f, 0.82f, 0.95f, 0.9f }, black[4] = { 0.01f, 0.025f, 0.035f, 0.97f };
	htDisplay_t *d;
	vec3_t fwd, right, up, toEye;
	const float out = 0.35f;

	// who's near, for the window's Display button
	if ( htSpotsFrame != cls.framecount ) {
		htSpotsFrame = cls.framecount;
		htNumSpots = 0;
	}
	if ( htNumSpots < 16 ) {
		htSpots[htNumSpots].id = id;
		VectorCopy( pos, htSpots[htNumSpots].pos );
		htNumSpots++;
	}
	if ( fd->rdflags & RDF_NOWORLDMODEL )
		return;
	htView = *fd;
	htViewFrame = cls.framecount;

	AngleVectors( angles, fwd, right, up );
	VectorSubtract( fd->vieworg, pos, toEye );
	// written left to right as whoever faces it sees it: from the front that's its own left (it faces
	// them); from behind (seen from both sides), its own right, its face the other way
	if ( DotProduct( toEye, fwd ) < 0 ) {
		if ( !both )
			return;
		VectorNegate( fwd, fwd );
	} else {
		VectorNegate( right, right );
	}
	d = HT_Display( id, qtrue );
	if ( !d )
		return;
	d->seenFrame = cls.framecount;
	d->dist = VectorLength( toEye );
	d->w = w;
	d->h = h;
	d->holo = holo;
	VectorCopy( fwd, d->fwd );
	VectorCopy( right, d->right );
	VectorNegate( up, d->down );
	VectorMA( pos, -w * 0.5f, right, d->corner );
	VectorMA( d->corner, h * 0.5f, up, d->corner );
	d->facing = qtrue;

	if ( !holo )
		HT_Rect( d, 0, 0, 1, 1, 0.1f, black );
	// the corners' brackets
	{
		const float bu = Q_min( 0.08f, 12.0f / w ), bv = Q_min( 0.12f, 12.0f / h ), t = Q_max( 0.6f, w / 240.0f );

		HT_DLine( d, 0, 0, bu, 0, t, out, frame );
		HT_DLine( d, 0, 0, 0, bv, t, out, frame );
		HT_DLine( d, 1, 0, 1 - bu, 0, t, out, frame );
		HT_DLine( d, 1, 0, 1, bv, t, out, frame );
		HT_DLine( d, 0, 1, bu, 1, t, out, frame );
		HT_DLine( d, 0, 1, 0, 1 - bv, t, out, frame );
		HT_DLine( d, 1, 1, 1 - bu, 1, t, out, frame );
		HT_DLine( d, 1, 1, 1, 1 - bv, t, out, frame );
	}
	if ( !d->t.in ) {
		// no signal: a circle struck through
		const float r = Q_min( w, h ) * 0.12f;

		HT_DRing( d, 0.5f, 0.38f, r, Q_max( 0.5f, w / 300.0f ), out, frame );
		HT_DLine( d, 0.5f - r * 0.6f / w, 0.38f + r * 0.6f / h, 0.5f + r * 0.6f / w, 0.38f - r * 0.6f / h, Q_max( 0.5f, w / 300.0f ), out, frame );
		return;
	}
	// the table: its map, and what's on it
	{
		holoMapView_t m;
		float u0, v0, size;
		const float lineT = Q_max( 0.4f, w / 400.0f );

		HT_DisplayMap( d, &u0, &v0, &size );
		HT_DLine( d, 0.03f, 0.13f, 0.97f, 0.13f, lineT * 0.7f, out, frame );
		if ( CL_HoloMap_Want( d->t.map, d->t.slice, d->t.framed ? d->t.frame : NULL, &m ) && m.picture && m.span > 0 ) {
			const float white[4] = { 1, 1, 1, 1 };

			HT_Rect( d, u0, v0, u0 + size / w, v0 + size / h, out * 0.6f, white, m.picture );
			for ( int i = 0; i < d->t.numObjs; i++ ) {
				const htObj_t *o = &d->t.objs[i];
				const float *c = htColors[o->color];
				float u, v;

				if ( o->numPoints >= 2 ) {
					const float thick = lineT * ( 1 + o->width * 0.15f );
					float ua = 0, va2 = 0, ub = 0, vb = 0;

					for ( int k = 0; k + 1 < o->numPoints; k++ ) {
						HT_MapOnDisplay( d, &m, o->points[k][0], o->points[k][1], &ua, &va2 );
						HT_MapOnDisplay( d, &m, o->points[k + 1][0], o->points[k + 1][1], &ub, &vb );
						HT_DLine( d, ua, va2, ub, vb, thick, out, c );
					}
					// an arrow's head at its end: worked out in the display's units, so it isn't stretched
					if ( o->kind == HT_ARROW ) {
						const float dx = ( ub - ua ) * w, dy = ( vb - va2 ) * h, a = atan2f( dy, dx ), len = size * 0.06f;

						for ( int side = -1; side <= 1; side += 2 ) {
							const float b2 = a + side * 0.5f;

							HT_DLine( d, ub, vb, ub - len * cosf( b2 ) / w, vb - len * sinf( b2 ) / h, thick, out, c );
						}
					}
					continue;
				}
				HT_MapOnDisplay( d, &m, o->x, o->y, &u, &v );
				if ( o->kind == HT_MARKER )
					HT_DRing( d, u, v, size * 0.018f, lineT, out, c );
				else {
					const float fill[4] = { c[0] * 0.3f, c[1] * 0.3f, c[2] * 0.3f, 0.9f };
					const float lw = ( (float)strlen( o->text ) * 0.0105f + 0.012f ) * size / w, lh = 0.035f * size / h;

					HT_Rect( d, u - lw * 0.5f, v - lh * 0.5f, u + lw * 0.5f, v + lh * 0.5f, out * 0.8f, fill );
				}
			}
		}
		HT_DLine( d, u0 + size / w + 0.03f, 0.2f, 0.97f, 0.2f, lineT * 0.5f, out, frame );
		HT_DLine( d, 0.03f, 0.92f, 0.97f, 0.92f, lineT * 0.5f, out, frame );
	}
}

// a point of the world, where it is on the 640x480 screen; qfalse behind the eye
static qboolean HT_Project( const vec3_t p, float *x, float *y ) {
	vec3_t delta;
	float depth, sx, sy;

	VectorSubtract( p, htView.vieworg, delta );
	depth = DotProduct( delta, htView.viewaxis[0] );
	if ( depth < 1.0f )
		return qfalse;
	sx = htView.width * 0.5f * ( 1.0f - DotProduct( delta, htView.viewaxis[1] ) / depth / tanf( DEG2RAD( htView.fov_x * 0.5f ) ) );
	sy = htView.height * 0.5f * ( 1.0f - DotProduct( delta, htView.viewaxis[2] ) / depth / tanf( DEG2RAD( htView.fov_y * 0.5f ) ) );
	*x = ( htView.x + sx ) * SCREEN_WIDTH / (float)cls.glconfig.vidWidth;
	*y = ( htView.y + sy ) * SCREEN_HEIGHT / (float)cls.glconfig.vidHeight;
	return qtrue;
}

// words written on a display: projected at u, v, as tall as h of it (a fraction of its height)
static void HT_DText( const htDisplay_t *d, float u, float v, float h, const char *text, const float *color, qboolean centred = qfalse ) {
	vec3_t a, b;
	float ax, ay, bx, by, scale;

	HT_On( d, u, v, 0.5f, a );
	HT_On( d, u, v + h, 0.5f, b );
	if ( !HT_Project( a, &ax, &ay ) || !HT_Project( b, &bx, &by ) )
		return;
	scale = fabsf( by - ay ) / 22.0f;
	if ( scale < 0.18f )
		return;		// too far to read
	scale = Q_min( scale, 2.0f );
	if ( centred )
		ax -= HT_TextW( text, scale ) * 0.5f;
	HT_Text( ax, ay, text, color, scale );
}

// the displays' words: on the 2D screen over the world, each where it's written, when it's in sight
void CL_HoloTable_DrawWorldText( void ) {
	static const float frame[4] = { 0.55f, 0.85f, 0.97f, 1.0f };

	if ( htViewFrame < cls.framecount - 1 || cls.state != CA_ACTIVE || ht.open )
		return;
	HT_Fonts();
	for ( int i = 0; i < HT_MAX_DISPLAYS; i++ ) {
		const htDisplay_t *d = &htDisplays[i];
		vec3_t mid;
		trace_t tr;

		if ( !d->id || d->seenFrame < cls.framecount - 1 || d->dist > HT_DISPLAY_NEAR * 1.5f )
			continue;
		// in sight: nothing between the eye and its middle
		HT_On( d, 0.5f, 0.5f, 2.0f, mid );
		CM_BoxTrace( &tr, htView.vieworg, mid, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse );
		if ( tr.fraction < 0.98f )
			continue;
		if ( !d->t.in ) {
			HT_DText( d, 0.5f, 0.58f, 0.1f, "NO SIGNAL", frame, qtrue );
			HT_DText( d, 0.5f, 0.7f, 0.055f, va( "DISPLAY %i", d->id ), htDim, qtrue );
			continue;
		}
		{
			float u0, v0, size, lu;
			int row = 0;

			HT_DisplayMap( d, &u0, &v0, &size );
			lu = u0 + size / d->w + 0.03f;
			HT_DText( d, 0.04f, 0.035f, 0.075f, d->t.name, htWhite );
			HT_DText( d, 0.93f, 0.05f, 0.045f, va( "D%i", d->id ), htDim );
			HT_DText( d, lu, 0.155f, 0.04f, "ON THE BOARD", htDim );
			for ( int k = 0; k < d->t.numObjs && row < 12; k++ ) {
				const htObj_t *o = &d->t.objs[k];

				if ( o->kind == HT_DRAW || o->kind == HT_ARROW )
					continue;
				HT_DText( d, lu, 0.22f + row * 0.055f, 0.042f, o->kind == HT_MARKER ? va( "o %i", o->num ) : va( "# %s", o->text ), htColors[o->color] );
				row++;
			}
			HT_DText( d, 0.04f, 0.935f, 0.045f, va( "Holo Table  %s", d->t.owner ), htDim );
			// the labels and numbers on the map
			{
				holoMapView_t m;

				if ( CL_HoloMap_Want( d->t.map, d->t.slice, d->t.framed ? d->t.frame : NULL, &m ) && m.span > 0 ) {
					for ( int k = 0; k < d->t.numObjs; k++ ) {
						const htObj_t *o = &d->t.objs[k];
						float u, v;

						if ( o->kind != HT_LABEL && o->kind != HT_MARKER )
							continue;
						HT_MapOnDisplay( d, &m, o->x, o->y, &u, &v );
						if ( o->kind == HT_LABEL )
							HT_DText( d, u, v - 0.016f * size / d->h, 0.03f * size / d->h, o->text, htColors[o->color], qtrue );
						else
							HT_DText( d, u, v + 0.02f * size / d->h, 0.028f * size / d->h, va( "%i", o->num ), htWhite, qtrue );
					}
				}
			}
		}
	}
}

// the displays near: asked what's on them (the nearest first, one at a time each)
static void HT_DisplayFrame( void ) {
	for ( int i = 0; i < HT_MAX_DISPLAYS; i++ ) {
		htDisplay_t *d = &htDisplays[i];

		if ( !d->id )
			continue;
		if ( HTTP_Poll( &d->req ) ) {
			if ( d->req.status == 200 && d->reqFor == d->id ) {
				static htTable_t t;

				if ( HT_Parse( HTTP_Answer( &d->req ), &t ) )
					d->t = t;
				else {
					d->t.in = qfalse;
					d->nextAsk = cls.realtime + 5000;		// nothing on it: answered at once, so not asked every frame
				}
			} else if ( d->req.status != 200 ) {
				d->nextAsk = cls.realtime + 5000;
			}
			d->known = qtrue;
		}
		if ( d->req.state != HTTP_BUSY && cls.realtime >= d->nextAsk && d->seenFrame >= cls.framecount - 2 && d->dist < HT_DISPLAY_NEAR
			&& CL_Presence_Session() ) {
			std::string body = "{\"session\":";

			CL_Presence_Json( body, CL_Presence_Session() );
			body += va( ",\"display\":%i,\"after\":%i}", d->id, d->t.in ? d->t.version : 0 );
			if ( CL_Presence_Post( &d->req, "/v2/holotable/show", body ) )
				d->reqFor = d->id;
		}
	}
}

// a display used: the window, at its table if we're at one, else the lobby
void CL_HoloTable_UseDisplay( int id ) {
	CL_HoloTable_Open();
	(void)id;
}

/*
===============================================================================

Each frame, the HUD's line, the command

===============================================================================
*/

void CL_HoloTable_Frame( void ) {
	// the map's charting: the minimap's too, with no table
	if ( !ht.inited ) {
		if ( cls.state == CA_ACTIVE )
			CL_HoloMap_Frame();
		return;
	}
	if ( cls.state != CA_ACTIVE ) {
		// off the server: C1B3R lets us go (our session's gone with it)
		ht.joined = qfalse;
		ht.t.in = qfalse;
		return;
	}
	HT_Net();
	HT_DisplayFrame();
	CL_HoloMap_Frame();
}

// at a table, the window closed: a line at the top right says which
void CL_HoloTable_DrawHud( void ) {
	char text[160];
	float w;

	if ( !ht.t.in || ht.open || cls.state != CA_ACTIVE || !cl_holotableHud->integer )
		return;
	HT_Fonts();
	Com_sprintf( text, sizeof( text ), "%s  .  %i at the table", ht.t.name, ht.t.numPeople );
	w = HT_TextW( text, 0.5f ) + HT_TextW( "HOLO", 0.5f ) + HT_Wide( 22 );
	HT_Fill( SCREEN_WIDTH - w - HT_Wide( 8 ), 318, w, 14, htPanel );
	HT_Fill( SCREEN_WIDTH - w - HT_Wide( 8 ), 318, HT_Wide( 2 ), 14, htAccent );
	HT_Text( SCREEN_WIDTH - w, 320, "HOLO", htAccent, 0.5f );
	HT_Text( SCREEN_WIDTH - w + HT_TextW( "HOLO", 0.5f ) + HT_Wide( 8 ), 320, text, htText, 0.5f );
}

static void HT_HoloTable_f( void ) {
	const char *arg = Cmd_Argv( 1 );

	if ( !arg[0] || !Q_stricmp( arg, "open" ) ) {
		CL_HoloTable_Open();
	} else if ( !Q_stricmp( arg, "create" ) ) {
		HT_Act( "create", HT_Str( "map", Cmd_Argc() > 2 ? Cmd_Argv( 2 ) : HT_MyMap() ) + ( Cmd_Argc() > 3 ? HT_Str( "name", Cmd_ArgsFrom( 3 ) ) : "" ) );
	} else if ( !Q_stricmp( arg, "join" ) && Cmd_Argc() > 2 ) {
		HT_Act( "join", va( ",\"table\":%i", atoi( Cmd_Argv( 2 ) ) ) );
	} else if ( !Q_stricmp( arg, "leave" ) ) {
		HT_Act( "leave", "" );
	} else if ( !Q_stricmp( arg, "close" ) ) {
		CL_HoloTable_Close();
	} else if ( !Q_stricmp( arg, "map" ) && Cmd_Argc() > 2 ) {
		HT_ChooseMap( Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( arg, "slice" ) && Cmd_Argc() > 2 ) {
		ht.slice = (float)atof( Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( arg, "color" ) && Cmd_Argc() > 2 ) {
		ht.color = Com_Clampi( 0, 4, atoi( Cmd_Argv( 2 ) ) );
	} else if ( ( !Q_stricmp( arg, "marker" ) || !Q_stricmp( arg, "ping" ) ) && Cmd_Argc() > 3 ) {
		const float x = (float)atof( Cmd_Argv( 2 ) ), y = (float)atof( Cmd_Argv( 3 ) );

		if ( !Q_stricmp( arg, "ping" ) )
			HT_Act( "ping", va( ",\"x\":%.0f,\"y\":%.0f", x, y ) );
		else
			HT_AddObject( HT_MARKER, x, y, NULL, NULL, 0 );
	} else if ( !Q_stricmp( arg, "label" ) && Cmd_Argc() > 4 ) {
		char text[HT_LABEL_LEN + 1];

		Q_strncpyz( text, Cmd_ArgsFrom( 4 ), sizeof( text ) );
		HT_AddObject( HT_LABEL, (float)atof( Cmd_Argv( 2 ) ), (float)atof( Cmd_Argv( 3 ) ), text, NULL, 0 );
	} else if ( ( !Q_stricmp( arg, "draw" ) || !Q_stricmp( arg, "arrow" ) ) && Cmd_Argc() > 5 ) {
		float pts[HT_MAX_POINTS][2];
		int n = 0;

		for ( int i = 2; i + 1 < Cmd_Argc() && n < HT_MAX_POINTS; i += 2, n++ ) {
			pts[n][0] = (float)atof( Cmd_Argv( i ) );
			pts[n][1] = (float)atof( Cmd_Argv( i + 1 ) );
		}
		HT_AddObject( !Q_stricmp( arg, "draw" ) ? HT_DRAW : HT_ARROW, pts[0][0], pts[0][1], NULL, pts, n );
	} else if ( !Q_stricmp( arg, "share" ) ) {
		ht.share = (qboolean)( Cmd_Argc() < 3 || atoi( Cmd_Argv( 2 ) ) );
		if ( !ht.share )
			HT_Act( "position", ",\"share\":false" );
	} else if ( !Q_stricmp( arg, "frame" ) ) {
		// what's on the board now, or the whole map again
		if ( Cmd_Argc() > 2 && !Q_stricmp( Cmd_Argv( 2 ), "whole" ) )
			HT_Act( "set", ",\"frame\":null" );
		else if ( Cmd_Argc() > 4 )
			HT_Act( "set", va( ",\"frame\":[%.0f,%.0f,%.0f]", atof( Cmd_Argv( 2 ) ), atof( Cmd_Argv( 3 ) ), atof( Cmd_Argv( 4 ) ) ) );
		else
			HT_FrameHere();
	} else if ( !Q_stricmp( arg, "everyone" ) && Cmd_Argc() > 2 ) {
		HT_Act( "set", va( ",\"everyone\":%s", atoi( Cmd_Argv( 2 ) ) ? "true" : "false" ) );
	} else if ( !Q_stricmp( arg, "display" ) ) {
		const int d = Cmd_Argc() > 2 ? atoi( Cmd_Argv( 2 ) ) : HT_NearestDisplay();

		HT_Act( "display", va( ",\"display\":%i", d ? d : -1 ) );
	} else if ( !Q_stricmp( arg, "save" ) && Cmd_Argc() > 2 ) {
		HT_Act( "save", va( ",\"slot\":%i", atoi( Cmd_Argv( 2 ) ) ) );
	} else if ( !Q_stricmp( arg, "load" ) && Cmd_Argc() > 2 ) {
		HT_Act( "load", va( ",\"slot\":%i", atoi( Cmd_Argv( 2 ) ) ) );
	} else if ( !Q_stricmp( arg, "view" ) && Cmd_Argc() > 4 ) {
		ht.viewX = (float)atof( Cmd_Argv( 2 ) );
		ht.viewY = (float)atof( Cmd_Argv( 3 ) );
		ht.upp = Com_Clamp( 0.25f, 64.0f, (float)atof( Cmd_Argv( 4 ) ) );
	} else {
		Com_Printf( "usage: holotable [open|close]          the Holo Table's window (the datapad's Holo Table)\n" );
		Com_Printf( "       holotable create [map] [name]  a new table, on that map (where you stand)\n" );
		Com_Printf( "       holotable join <table> | leave | map <map> | slice <z> | color <0-4> | share [0|1] | everyone <0|1>\n" );
		Com_Printf( "       holotable frame [whole | <x> <y> <side>]  the owner's: the board's part of the map charted sharp for all\n" );
		Com_Printf( "       holotable marker|ping <x> <y> | label <x> <y> <text> | draw|arrow <x> <y> <x> <y>... \n" );
		Com_Printf( "       holotable display [id] | save <1-4> | load <1-4> | view <x> <y> <units a pixel>\n" );
		Com_Printf( "%s\n", ht.t.in ? va( "At '%s' (%s), %i at it", ht.t.name, ht.t.map, ht.t.numPeople ) : "Not at a table" );
	}
}

void CL_HoloTable_Init( void ) {
	memset( htDisplays, 0, sizeof( htDisplays ) );
	CL_HoloMap_Init();
	ht.inited = qtrue;
	ht.tool = HT_SELECT;
	ht.color = 0;
	ht.widthIndex = 1;
	cl_holotableHud = Cvar_Get( "cl_holotableHud", "1", CVAR_ARCHIVE_ND, "At a Holo Table, a line at the top right says which" );
	Cmd_AddCommand( "holotable", HT_HoloTable_f, "The Holo Table: a map to plan on together (the datapad's Holo Table)" );
}

// the renderer going: the map pictures with it
void CL_HoloTable_Shutdown( void ) {
	CL_HoloMap_Shutdown();
}
