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

// cl_battlecruiser.cpp -- Battlecruiser on the datapad: two fleets on ten by ten waters, each hidden
// from the other, sunk a shot at a time. C1B3R deals and checks it (battle_rules.py) and keeps the
// other's fleet from us till its ships are sunk; this places our fleet, fires, and draws both waters.
//
// Squares as C1B3R has them: x 0 to 9 (A to J) left to right, y 0 to 9 (1 to 10) top to bottom.

#include "cl_games.h"

#define BC_SIZE		10
#define BC_SHIPS	5

typedef struct {
	const char	*name;
	int			length;
} bcShipDef_t;

static const bcShipDef_t bcFleet[BC_SHIPS] = {
	{ "Star Destroyer", 5 },
	{ "Mon Calamari Cruiser", 4 },
	{ "Nebulon-B Frigate", 3 },
	{ "CR90 Corvette", 3 },
	{ "Gunship", 2 },
};

typedef struct {
	qboolean	known;			// ours, or theirs once sunk (or it's over)
	int			x, y;
	qboolean	down;			// down (v), or across (h)
	qboolean	sunk;
} bcShip_t;

static const char * const bcRules[] = {
	"^7Two fleets, ten by ten waters each, hidden",
	"from the other.",
	"",
	"^7Your fleet: a Star Destroyer (5 squares),",
	"a Mon Calamari Cruiser (4), a Nebulon-B Frigate (3),",
	"a CR90 Corvette (3) and a Gunship (2). Each lies",
	"in a line across or down, not on another.",
	"",
	"^7Placing: pick a ship from the list, then a square",
	"for its bow; right-click or R turns it. A ship placed",
	"can be clicked to pick it up again. Random places",
	"the rest; Ready when you're happy. You have 2",
	"minutes, then what's left is placed for you.",
	"",
	"^7Firing: one shot a turn at their waters, hit or miss.",
	"A ship with all its squares hit is sunk, and you're",
	"told which. Sink the whole fleet to win.",
	"A turn lasts 60 s, then a shot is fired for you.",
	"Leaving forfeits.",
};

static struct {
	qboolean	dealt;
	qboolean	firing;					// the fleets placed
	int			turn, seconds, secondsAt, winner;
	char		how[16];
	qboolean	ready[2];
	int			last[3];				// the last shot: seat, x, y; -1 none
	bcShip_t	ships[2][BC_SHIPS];
	int			shots[2][BC_SIZE][BC_SIZE];	// each seat's shots at the other's waters: 0 none, 1 miss, 2 hit

	int			sel;					// the ship picked to place, -1 none
	qboolean	down;					// it goes down, not across
	qboolean	oldFiring;
	int			oldTurn, oldWinner, oldLast[3];
} bc;

static const float bcWater[4] = { 0.06f, 0.16f, 0.24f, 0.85f };
static const float bcHull[4] = { 0.62f, 0.64f, 0.68f, 1.0f };
static const float bcHit[4] = { 0.95f, 0.35f, 0.25f, 1.0f };
static const float bcWreck[4] = { 0.42f, 0.16f, 0.13f, 1.0f };
static const float bcGhost[4] = { 0.35f, 0.75f, 1.0f, 0.45f };
static const float bcBad[4] = { 1.0f, 0.3f, 0.25f, 0.45f };
static const float bcAim[4] = { 1.0f, 1.0f, 1.0f, 0.18f };

static const char *BC_Square( int x, int y ) {
	return va( "%c%i", 'A' + x, y + 1 );
}

static qboolean BC_Covers( const bcShip_t *s, int length, int x, int y ) {
	if ( !s->known )
		return qfalse;
	return s->down ? (qboolean)( x == s->x && y >= s->y && y < s->y + length )
		: (qboolean)( y == s->y && x >= s->x && x < s->x + length );
}

// the seat's known ship on that square, -1 none
static int BC_ShipAt( int seat, int x, int y ) {
	for ( int i = 0; i < BC_SHIPS; i++ ) {
		if ( BC_Covers( &bc.ships[seat][i], bcFleet[i].length, x, y ) )
			return i;
	}
	return -1;
}

// our ship fits there: in the waters, on none of the others
static qboolean BC_Fits( int seat, int ship, int x, int y, qboolean down ) {
	for ( int k = 0; k < bcFleet[ship].length; k++ ) {
		const int sx = down ? x : x + k, sy = down ? y + k : y;
		const int on = sx < BC_SIZE && sy < BC_SIZE ? BC_ShipAt( seat, sx, sy ) : -1;

		if ( sx >= BC_SIZE || sy >= BC_SIZE || ( on >= 0 && on != ship ) )
			return qfalse;
	}
	return qtrue;
}

static int BC_Placed( int seat ) {
	int n = 0;

	for ( int i = 0; i < BC_SHIPS; i++ )
		n += bc.ships[seat][i].known;
	return n;
}

/*
===============================================================================

Reading what C1B3R says

===============================================================================
*/

static void BC_Reset( void ) {
	bc.dealt = qfalse;
	bc.winner = -1;
	memset( bc.ships, 0, sizeof( bc.ships ) );
	memset( bc.shots, 0, sizeof( bc.shots ) );
}

static void BC_Line( char **f, int n ) {
	if ( n >= 9 && !strcmp( f[0], "battle" ) ) {
		bc.dealt = qtrue;
		bc.firing = (qboolean)!strcmp( f[1], "fire" );
		bc.turn = atoi( f[2] ) & 1;
		bc.seconds = atoi( f[3] );
		bc.secondsAt = cls.realtime;
		bc.winner = atoi( f[4] );
		Q_strncpyz( bc.how, f[5], sizeof( bc.how ) );
		bc.ready[0] = (qboolean)( atoi( f[6] ) != 0 );
		bc.ready[1] = (qboolean)( atoi( f[7] ) != 0 );
		if ( sscanf( f[8], "%i %i %i", &bc.last[0], &bc.last[1], &bc.last[2] ) != 3 )
			bc.last[0] = -1;
	} else if ( n >= 7 && !strcmp( f[0], "ship" ) ) {
		const int seat = atoi( f[1] ) & 1, i = atoi( f[2] );

		if ( i >= 0 && i < BC_SHIPS ) {
			bcShip_t *s = &bc.ships[seat][i];

			s->known = qtrue;
			s->x = atoi( f[3] );
			s->y = atoi( f[4] );
			s->down = (qboolean)( f[5][0] == 'v' );
			s->sunk = (qboolean)( atoi( f[6] ) != 0 );
		}
	} else if ( n >= 5 && !strcmp( f[0], "shot" ) ) {
		const int seat = atoi( f[1] ) & 1, x = atoi( f[2] ), y = atoi( f[3] );

		if ( x >= 0 && y >= 0 && x < BC_SIZE && y < BC_SIZE )
			bc.shots[seat][x][y] = atoi( f[4] ) ? 2 : 1;
	}
}

static void BC_Read( void ) {
	const gmTable_t *t = GM_Table( &gmBattle );

	if ( !bc.dealt )
		return;
	if ( bc.firing || ( t->you >= 0 && bc.ready[t->you & 1] ) )
		bc.sel = -1;
	else if ( t->you >= 0 && bc.sel < 0 && !BC_Placed( t->you & 1 ) )
		bc.sel = 0;			// a fleet to place: the first ship picked

	if ( bc.winner >= 0 && bc.oldWinner < 0 ) {
		GM_Sound( t->you >= 0 && bc.winner == t->you ? GM_SND_WIN : GM_SND_LOSE );
	} else if ( bc.firing && !bc.oldFiring ) {
		GM_Sound( GM_SND_DEAL );
	} else if ( bc.last[0] >= 0 && memcmp( bc.last, bc.oldLast, sizeof( bc.last ) ) ) {
		// a shot: a hit sounds, a miss splashes quietly; then our turn, if it is
		GM_Sound( bc.shots[bc.last[0]][bc.last[1] % BC_SIZE][bc.last[2] % BC_SIZE] == 2 ? GM_SND_PLAY
			: t->you >= 0 && bc.turn == t->you ? GM_SND_TURN : GM_SND_CLICK );
	}
	bc.oldFiring = bc.firing;
	bc.oldTurn = bc.turn;
	bc.oldWinner = bc.winner;
	memcpy( bc.oldLast, bc.last, sizeof( bc.last ) );
}

/*
===============================================================================

Moves

===============================================================================
*/

static void BC_Place( int ship, int x, int y, qboolean down ) {
	GM_Sound( GM_SND_PLAY );
	GM_Move( &gmBattle, va( ",\"action\":\"place\",\"ship\":%i,\"x\":%i,\"y\":%i,\"dir\":\"%s\"", ship, x, y, down ? "v" : "h" ) );
}

static void BC_Fire( int x, int y ) {
	GM_Sound( GM_SND_CLICK );
	GM_Move( &gmBattle, va( ",\"action\":\"fire\",\"x\":%i,\"y\":%i", x, y ) );
}

// the next ship not placed after this one, -1 all are
static int BC_NextUnplaced( int seat, int after ) {
	for ( int k = 1; k <= BC_SHIPS; k++ ) {
		const int i = ( after + k + BC_SHIPS ) % BC_SHIPS;

		if ( !bc.ships[seat][i].known && i != after )
			return i;
	}
	return -1;
}

/*
===============================================================================

Drawing

===============================================================================
*/

#define BC_LABEL_H	9.0f

typedef struct {
	float	x, y;				// the top left square's corner
	float	cw, ch;				// a square's size
} bcGrid_t;

// the waters of a seat: their ships as known, the other's shots at them; the square under the
// cursor, -1 none (*hx, *hy)
static void BC_DrawWaters( const bcGrid_t *g, int seat, qboolean labels, int *hx, int *hy ) {
	const int shooter = 1 - seat;

	*hx = *hy = -1;
	if ( labels ) {
		for ( int i = 0; i < BC_SIZE; i++ ) {
			DP_Text( g->x + i * g->cw, g->y - BC_LABEL_H, g->cw, va( "%c", 'A' + i ), dpDim, DP_Font(), 0.5f, qtrue );
			DP_Text( g->x - DP_Wide( 11 ), g->y + i * g->ch + g->ch * 0.5f - 4, DP_Wide( 10 ), va( "%i", i + 1 ), dpDim, DP_Font(), 0.5f, qtrue );
		}
	}
	DP_Fill( g->x, g->y, g->cw * BC_SIZE, g->ch * BC_SIZE, bcWater );
	for ( int x = 0; x < BC_SIZE; x++ ) {
		for ( int y = 0; y < BC_SIZE; y++ ) {
			const float cx = g->x + x * g->cw, cy = g->y + y * g->ch;
			const int ship = BC_ShipAt( seat, x, y ), shot = bc.shots[shooter][x][y];

			if ( ship >= 0 )
				DP_Fill( cx + 1, cy + 1, g->cw - 2, g->ch - 2, bc.ships[seat][ship].sunk ? bcWreck : bcHull );
			if ( shot == 2 )
				DP_Fill( cx + g->cw * 0.25f, cy + g->ch * 0.25f, g->cw * 0.5f, g->ch * 0.5f, bcHit );
			else if ( shot == 1 )
				DP_Fill( cx + g->cw * 0.4f, cy + g->ch * 0.4f, g->cw * 0.2f, g->ch * 0.2f, dpDim );
			if ( bc.last[0] == shooter && bc.last[1] == x && bc.last[2] == y )
				DP_Frame( cx, cy, g->cw, g->ch, dpWhite );
			if ( DP_InRect( cx, cy, g->cw, g->ch ) ) {
				*hx = x;
				*hy = y;
			}
		}
	}
	for ( int i = 1; i < BC_SIZE; i++ ) {
		DP_Fill( g->x + i * g->cw, g->y, 1, g->ch * BC_SIZE, dpTile );
		DP_Fill( g->x, g->y + i * g->ch, g->cw * BC_SIZE, 1, dpTile );
	}
	DP_Frame( g->x, g->y, g->cw * BC_SIZE, g->ch * BC_SIZE, dpGlow );
}

static const char *BC_Clock( void ) {
	return va( "%is", Q_max( 0, bc.seconds - ( cls.realtime - bc.secondsAt ) / 1000 ) );
}

// placing: our waters large, the fleet's list under them, Random and Ready
static void BC_DrawPlacing( const gmTable_t *t, float x, float y, float w, float bottom ) {
	const int me = t->you & 1, them = 1 - me;
	const qboolean playing = (qboolean)( t->you >= 0 ), ready = (qboolean)( playing && bc.ready[me] );
	const float listH = BC_SHIPS * 12.0f + 4;
	const float ch = Q_min( 20.0f, ( bottom - y - 14 - BC_LABEL_H - 4 - listH - DP_CTRL_H - 6 ) / BC_SIZE );
	bcGrid_t g;
	int hx, hy;

	if ( !playing ) {
		DP_Text( x, y, w, va( "The fleets are being placed   %s", BC_Clock() ), dpText, DP_Font(), 0.62f, qfalse );
		y += 16;
		for ( int s = 0; s < 2; s++ )
			DP_Text( x, y + s * 12, w, va( "%s: %s", t->seats[s], bc.ready[s] ? "ready" : "placing..." ), bc.ready[s] ? dpWhite : dpDim, DP_Font(), 0.58f, qfalse );
		return;
	}
	DP_Text( x, y, w, ready ? va( "Ready. Waiting for %s...   %s", t->seats[them], BC_Clock() )
		: va( "Place your fleet   %s", BC_Clock() ), dpWhite, DP_Font(), 0.62f, qfalse );
	y += 14 + BC_LABEL_H;

	g.ch = ch;
	g.cw = DP_Wide( ch );
	g.x = x + DP_Wide( 12 );
	g.y = y;
	BC_DrawWaters( &g, me, qtrue, &hx, &hy );

	// the ship picked, where it would go
	if ( !ready && bc.sel >= 0 && hx >= 0 ) {
		const qboolean fits = BC_Fits( me, bc.sel, hx, hy, bc.down );

		for ( int k = 0; k < bcFleet[bc.sel].length; k++ ) {
			const int sx = bc.down ? hx : hx + k, sy = bc.down ? hy + k : hy;

			if ( sx < BC_SIZE && sy < BC_SIZE )
				DP_Fill( g.x + sx * g.cw + 1, g.y + sy * g.ch + 1, g.cw - 2, g.ch - 2, fits ? bcGhost : bcBad );
		}
	}
	if ( !ready && hx >= 0 && DP_Clicked( g.x, g.y, g.cw * BC_SIZE, g.ch * BC_SIZE ) ) {
		const int on = BC_ShipAt( me, hx, hy );

		if ( bc.sel >= 0 && BC_Fits( me, bc.sel, hx, hy, bc.down ) ) {
			BC_Place( bc.sel, hx, hy, bc.down );
			// as C1B3R will have it, till it says so
			bc.ships[me][bc.sel].known = qtrue;
			bc.ships[me][bc.sel].x = hx;
			bc.ships[me][bc.sel].y = hy;
			bc.ships[me][bc.sel].down = bc.down;
			bc.sel = BC_NextUnplaced( me, bc.sel );
		} else if ( on >= 0 && on != bc.sel ) {
			// a ship placed, picked up again
			GM_Sound( GM_SND_CLICK );
			bc.sel = on;
			bc.down = bc.ships[me][on].down;
		} else if ( bc.sel >= 0 ) {
			GM_Message( &gmBattle, va( "The %s doesn't fit there", bcFleet[bc.sel].name ), qtrue );
		}
	}
	y += ch * BC_SIZE + 6;

	// the fleet
	for ( int i = 0; i < BC_SHIPS; i++ ) {
		const float ry = y + i * 12.0f;
		const qboolean placed = bc.ships[me][i].known, picked = (qboolean)( bc.sel == i );

		if ( picked )
			DP_Fill( x, ry - 1, w, 12, dpButtonHover );
		for ( int k = 0; k < bcFleet[i].length; k++ )
			DP_Fill( x + DP_Wide( 4 + k * 7 ), ry + 2, DP_Wide( 6 ), 6, placed ? bcHull : dpDim );
		DP_Text( x + DP_Wide( 44 ), ry, w - DP_Wide( 44 ), va( "%s%s", bcFleet[i].name, placed ? "" : "  (not placed)" ),
			picked ? dpWhite : placed ? dpText : dpDim, DP_Font(), 0.55f, qfalse );
		if ( !ready && DP_Clicked( x, ry - 1, w, 12 ) ) {
			GM_Sound( GM_SND_CLICK );
			bc.sel = picked ? -1 : i;
		}
	}

	// Turn, Random, Ready
	if ( !ready ) {
		const float third = ( w - DP_Wide( 8 ) ) / 3.0f, by = bottom - DP_CTRL_H;

		if ( DP_Button( x, by, third, bc.down ? "Turn (down)" : "Turn (across)", qfalse ) )
			bc.down = (qboolean)!bc.down;
		if ( DP_Button( x + third + DP_Wide( 4 ), by, third, "Random", qfalse ) ) {
			GM_Sound( GM_SND_DEAL );
			GM_Move( &gmBattle, ",\"action\":\"random\"" );
			bc.sel = -1;
		}
		if ( DP_Button( x + ( third + DP_Wide( 4 ) ) * 2, by, third, "Ready", (qboolean)( BC_Placed( me ) == BC_SHIPS ) ) ) {
			if ( BC_Placed( me ) == BC_SHIPS )
				GM_Move( &gmBattle, ",\"action\":\"ready\"" );
			else
				GM_Message( &gmBattle, "Place your whole fleet first", qtrue );
		}
	}
}

// a fleet's ships, sunk or afloat, as a short list
static float BC_DrawFleetList( float x, float y, float w, int seat, const char *whose ) {
	int afloat = 0;

	for ( int i = 0; i < BC_SHIPS; i++ )
		afloat += !bc.ships[seat][i].sunk;
	DP_Text( x, y, w, va( "%s: %i afloat", whose, afloat ), dpText, DP_Font(), 0.52f, qfalse );
	y += 10;
	for ( int i = 0; i < BC_SHIPS; i++ ) {
		DP_Text( x + DP_Wide( 4 ), y, w, va( "%s%s", bcFleet[i].name, bc.ships[seat][i].sunk ? "  (sunk)" : "" ),
			bc.ships[seat][i].sunk ? dpDim : dpText, DP_Font(), 0.46f, qfalse );
		y += 9;
	}
	return y + 3;
}

// firing: their waters large, to fire at; ours small under them, with what's left of each fleet
static void BC_DrawFiring( const gmTable_t *t, float x, float y, float w, float bottom ) {
	const int me = t->you == 1 ? 1 : 0, them = 1 - me;
	const qboolean over = (qboolean)( bc.winner >= 0 || !strcmp( t->status, "over" ) );
	const qboolean myTurn = (qboolean)( t->you >= 0 && !over && bc.turn == t->you );
	const float bigH = 16.0f, smallH = 8.0f;
	bcGrid_t g;
	int hx, hy;

	{
		const char *how = !strcmp( bc.how, "left" ) ? "the other left" : "the whole fleet sunk";
		const char *who = over ? ( bc.winner >= 0 ? va( "%s wins: %s", t->seats[bc.winner & 1], how ) : "It's over" )
			: myTurn ? "Your turn: fire!" : va( "%s's turn", t->seats[bc.turn] );

		DP_Text( x, y, w, va( "%s%s", who, over ? "" : va( "   %s", BC_Clock() ) ), over || myTurn ? dpWhite : dpText, DP_Font(), 0.62f, qfalse );
	}
	y += 14;

	// theirs, to fire at
	DP_Text( x, y, w, t->you >= 0 ? va( "%s's waters", t->seats[them] ) : va( "%s's waters, %s firing", t->seats[them], t->seats[me] ),
		dpText, DP_Font(), 0.52f, qfalse );
	y += 10 + BC_LABEL_H;
	g.ch = bigH;
	g.cw = DP_Wide( bigH );
	g.x = x + DP_Wide( 12 );
	g.y = y;
	BC_DrawWaters( &g, them, qtrue, &hx, &hy );
	if ( myTurn && hx >= 0 && !bc.shots[me][hx][hy] ) {
		DP_Fill( g.x + hx * g.cw, g.y + hy * g.ch, g.cw, g.ch, bcAim );
		DP_Text( g.x + g.cw * BC_SIZE + DP_Wide( 6 ), y + g.ch * 4, DP_Wide( 40 ), BC_Square( hx, hy ), dpWhite, DP_TitleFont(), 0.6f, qfalse );
		if ( DP_Clicked( g.x + hx * g.cw, g.y + hy * g.ch, g.cw, g.ch ) )
			BC_Fire( hx, hy );
	}
	y += bigH * BC_SIZE + 6;

	// ours, small, and the two fleets' ships beside it
	{
		const float listX = x + DP_Wide( 12 + smallH * BC_SIZE + 10 ), listW = w - DP_Wide( 12 + smallH * BC_SIZE + 10 );
		float ly = y;

		DP_Text( x, y, DP_Wide( 120 ), t->you >= 0 ? "Your fleet" : va( "%s's fleet", t->seats[me] ), dpText, DP_Font(), 0.52f, qfalse );
		g.ch = smallH;
		g.cw = DP_Wide( smallH );
		g.y = y + 10;
		BC_DrawWaters( &g, me, qfalse, &hx, &hy );
		ly = BC_DrawFleetList( listX, ly, listW, them, t->you >= 0 ? "Theirs" : t->seats[them] );
		BC_DrawFleetList( listX, ly, listW, me, t->you >= 0 ? "Yours" : t->seats[me] );
		y += 10 + smallH * BC_SIZE + 6;
	}

	// what happened lately
	if ( y + 24 < bottom ) {
		DP_Fill( x, y, w, 1, dpGlow );
		GM_DrawEvents( &gmBattle, x, y + 2, w, Q_min( 3, (int)( ( bottom - y - 4 ) / 11 ) ) );
	}
}

static void BC_Draw( const dpRect_t *s, float y, float bottom ) {
	const gmTable_t *t = GM_Table( &gmBattle );
	const float x = s->x + DP_Wide( 8 ), w = s->w - DP_Wide( 16 );

	if ( !bc.dealt )
		return;
	if ( bc.firing )
		BC_DrawFiring( t, x, y, w, bottom );
	else
		BC_DrawPlacing( t, x, y, w, bottom );
}

// right-click or R turns the ship being placed
static qboolean BC_Key( int key ) {
	if ( !bc.dealt || bc.firing || bc.sel < 0 )
		return qfalse;
	if ( key == A_MOUSE2 || key == 'r' || key == 'R' ) {
		bc.down = (qboolean)!bc.down;
		return qtrue;
	}
	return qfalse;
}

// a square as A1 to J10: qfalse when it isn't one
static qboolean BC_ParseSquare( const char *s, int *x, int *y ) {
	const int col = toupper( (unsigned char)s[0] ) - 'A', row = atoi( s + 1 ) - 1;

	if ( col < 0 || col >= BC_SIZE || row < 0 || row >= BC_SIZE )
		return qfalse;
	*x = col;
	*y = row;
	return qtrue;
}

// battlecruiser place <ship 1-5> <A1> [h|v] | random | ready | fire <A1>
static qboolean BC_Command( void ) {
	const char *arg = Cmd_Argv( 1 );
	int x, y;

	if ( !Q_stricmp( arg, "place" ) && Cmd_Argc() > 3 && BC_ParseSquare( Cmd_Argv( 3 ), &x, &y ) ) {
		BC_Place( atoi( Cmd_Argv( 2 ) ) - 1, x, y, (qboolean)( tolower( (unsigned char)Cmd_Argv( 4 )[0] ) == 'v' ) );
		return qtrue;
	}
	if ( !Q_stricmp( arg, "random" ) || !Q_stricmp( arg, "ready" ) ) {
		GM_Move( &gmBattle, va( ",\"action\":\"%s\"", !Q_stricmp( arg, "random" ) ? "random" : "ready" ) );
		return qtrue;
	}
	if ( !Q_stricmp( arg, "fire" ) && Cmd_Argc() > 2 && BC_ParseSquare( Cmd_Argv( 2 ), &x, &y ) ) {
		BC_Fire( x, y );
		return qtrue;
	}
	return qfalse;
}

static void BC_Reload( void ) {
	bc.sel = -1;
}

const gmGame_t gmBattle = {
	"battle", "BATTLECRUISER", "Two fleets, hidden waters: sink theirs first.",
	bcRules, (int)ARRAY_LEN( bcRules ),
	BC_Reset, BC_Line, BC_Read, BC_Draw, BC_Reload, BC_Command,
	"place <ship 1-5> <A1> [h|v] | random | ready | fire <A1>    (ships: 1 Star Destroyer, 2 Mon Calamari Cruiser, 3 Nebulon-B Frigate, 4 CR90 Corvette, 5 Gunship)",
	BC_Key
};
