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

// cl_dejarik.cpp -- Dejarik on the datapad, contributed by Vytorin: the holochess of the films for
// two, eight creatures dealt four a side on a round board. C1B3R deals it, rolls every attack and
// checks every move (dejarik_rules.py), and says what the player in control can do (legal) and the
// odds of each attack; this draws the holotable, plays out what changed, and sends the moves.
//
// The holotable is drawn in a little scene of its own: the board's rings as polys, each creature a
// token over its cell in its side's colour. A pk3 can give the creatures bodies: with
// models/dejarik/<id>/model.glm (its model.cfg naming rootBone, an animation.cfg of DJ_IDLE, DJ_WALK,
// DJ_ATTACK, DJ_HIT, DJ_DEATH, DJ_VICTORY, DJ_DEATH_V_<killer>, DJ_FINISH as first count loop fps,
// model_default.skin and model_holo.skin), it's drawn animated instead, with a close-up of each
// attack; sound/dejarik/<id>/<attack|hit|death|step|idle|finish><1-3>.wav play with it. None are
// shipped: tokens are the game's own look.
//
// Cells: A1 the centre, B1 to B12 the inner ring, C1 to C12 the outer, sector 1 at the top going
// clockwise. Pieces: <seat>-<0..3>.

#include "cl_games.h"
#include "ghoul2/G2.h"
#include <cmath>

#define DJ_TYPES	8
#define DJ_PIECES	8
#define DJ_CELLS	25
#define DJ_LEGAL	256
#define DJ_QUEUE	8

typedef struct {
	const char	*id, *name, *shortName;
	int			attack, defense, move;
} djType_t;

static const djType_t djTypes[DJ_TYPES] = {
	{ "savrip",		"Mantellian Savrip",	"Savrip",	6, 6, 2 },
	{ "monnok",		"Monnok",				"Monnok",	6, 5, 3 },
	{ "ghhhk",		"Ghhhk",				"Ghhhk",	4, 3, 2 },
	{ "houjix",		"Houjix",				"Houjix",	4, 4, 1 },
	{ "strider",	"Kintan Strider",		"Strider",	2, 7, 3 },
	{ "ngok",		"Ng'ok",				"Ng'ok",	3, 8, 1 },
	{ "klorslug",	"K'lor'slug",			"K'lor",	7, 3, 2 },
	{ "molator",	"Molator",				"Molator",	8, 2, 2 },
};

static const float djSide[2][4] = { { 0.20f, 0.78f, 1.0f, 1.0f }, { 1.0f, 0.52f, 0.20f, 1.0f } };	// Cyan, Amber
static const float djSideDim[2][4] = { { 0.05f, 0.22f, 0.32f, 0.92f }, { 0.34f, 0.17f, 0.05f, 0.92f } };
static const char *djSideNames[2] = { "Cyan", "Amber" };

enum { DJ_MOVE, DJ_ATTACK_ACT, DJ_PUSH, DJ_DUEL };
enum { DJ_KILL, DJ_PUSHED, DJ_COUNTER_PUSH, DJ_COUNTER_KILL };
enum { DJ_PLAY = 1, DJ_DUELLING, DJ_FINISHED };

static const char * const djRules[] = {
	"^7Contributed by Vytorin. Eight creatures, dealt at",
	"random, four a side: Cyan and Amber.",
	"",
	"^7A turn is two actions: move a creature exactly its",
	"move rating (through empty cells, none twice), or attack",
	"an enemy next to it. Click your creature, then a lit cell",
	"or enemy; an attack shows its odds first: Confirm it.",
	"",
	"^7Kelly D6: a D6 for each point of attack, against one",
	"for each point of defence. DalsianDon D20: a D20 and a",
	"second die, plus the rating, each side.",
	"The margin: 7 or more eliminates the defender; 1 to 6,",
	"the attacker pushes it to an empty cell beside it (a free",
	"action); 0 to -6, the defender pushes the attacker;",
	"-7 or less eliminates the attacker. No hit points.",
	"",
	"^7One creature a side left: the final duel, both on their",
	"highest rating, rolled till one wins by 7.",
	"DalsianDon: holding the centre for three of your turns,",
	"unattacked, also wins.",
	"",
	"A turn lasts 90 s, then a move is made for you.",
	"Leaving forfeits.",
};

/*
===============================================================================

The table, as C1B3R last said

===============================================================================
*/

typedef struct {
	int			team, type, cell;		// type -1 unknown
	qboolean	alive;
} djPiece_t;

typedef struct {
	int		kind, piece, dest;			// dest a cell, or for an attack the target piece
} djLegal_t;

typedef struct {
	char		match[32], ruleset[16];
	int			phase;					// 0 not dealt, DJ_PLAY, DJ_DUELLING, DJ_FINISHED
	int			turn, ap, round, seconds, secondsAt, winner, control, duelRound;	// winner -1 none, 2 a draw
	djPiece_t	pieces[DJ_PIECES];
	int			pending;				// the piece to push, -1 none
	int			lastPiece, path[8], pathCount;
	int			serial, attacker, defender, outcome, duel, total[2], margin;
	char		dice[2][64];
	int			center[2];
	djLegal_t	legal[DJ_LEGAL];
	int			numLegal;
	float		odds[DJ_PIECES][DJ_PIECES][4];
} djState_t;

static djState_t dj, djBefore;

/*
===============================================================================

What's shown: each piece where it's drawn, and what's being played out

===============================================================================
*/

typedef struct {
	float		x, y;
	qboolean	alive;
} djVisual_t;

typedef struct {
	int			kind;					// DJ_MOVE: a walk along path; DJ_ATTACK_ACT: an attack or the duel
	int			piece, target, outcome;
	int			path[8], pathCount;
	qboolean	duel;
	int			start, end, impact, lastStep;
	qboolean	sounded;
} djEvent_t;

// a creature's body, when a pk3 gives it one
enum { DJ_IDLE, DJ_WALK, DJ_ATTACK, DJ_HIT, DJ_DEATH, DJ_VICTORY, DJ_V_HOUJIX, DJ_V_NGOK, DJ_V_SAVRIP, DJ_V_STRIDER, DJ_FINISH, DJ_CLIPS };
static const char *djClipNames[DJ_CLIPS] = { "DJ_IDLE", "DJ_WALK", "DJ_ATTACK", "DJ_HIT", "DJ_DEATH", "DJ_VICTORY",
	"DJ_DEATH_V_HOUJIX", "DJ_DEATH_V_NGOK", "DJ_DEATH_V_SAVRIP", "DJ_DEATH_V_STRIDER", "DJ_FINISH" };
enum { DJ_SND_ATTACK, DJ_SND_HIT, DJ_SND_DEATH, DJ_SND_STEP, DJ_SND_IDLE, DJ_SND_FINISH, DJ_NUM_SNDS };
static const char *djSoundNames[DJ_NUM_SNDS] = { "attack", "hit", "death", "step", "idle", "finish" };

typedef struct {
	int		first, count, loop;
	float	fps;
} djClip_t;

typedef struct {
	CGhoul2Info_v	*g2;
	qhandle_t		skin[2];			// its own, a hologram's
	char			root[64];
	djClip_t		clips[DJ_CLIPS];
	sfxHandle_t		sounds[DJ_NUM_SNDS][3];
	int				playing;
} djBody_t;

static struct {
	djVisual_t	visual[DJ_PIECES];
	qboolean	haveVisual;
	djEvent_t	queue[DJ_QUEUE], active;
	int			queued;
	qboolean	busy;					// active is being played

	int			selected, preview;		// our creature picked, the enemy its attack would be on; -1 none
	int			lastIdleSound;

	qboolean	shown, loaded;
	qboolean	freeWanted;				// the bodies let go of at the next frame's start
	djBody_t	bodies[DJ_TYPES];
} djv;

static cvar_t *cl_dejarik3d, *cl_dejarikHolo, *cl_dejarikCloseup, *cl_dejarikRuleset;

static void DJ_Cvars( void ) {
	if ( cl_dejarik3d )
		return;
	cl_dejarik3d = Cvar_Get( "cl_dejarik3d", "1", CVAR_ARCHIVE_ND, "Dejarik's creatures drawn as animated bodies when a pk3 gives them (models/dejarik/<creature>), else as tokens" );
	cl_dejarikHolo = Cvar_Get( "cl_dejarikHolo", "0", CVAR_ARCHIVE_ND, "Dejarik's creature bodies as holograms in their side's colour" );
	cl_dejarikCloseup = Cvar_Get( "cl_dejarikCloseup", "1", CVAR_ARCHIVE_ND, "Dejarik's attacks played as a close-up, when both creatures have bodies" );
	cl_dejarikRuleset = Cvar_Get( "cl_dejarikRuleset", "kelly", CVAR_ARCHIVE_ND, "The rules a new Dejarik table is dealt with: kelly (D6) or dalsian (D20)" );
}

/*
===============================================================================

Cells, pieces, words

===============================================================================
*/

static int DJ_PieceId( const char *s ) {
	int team, slot, used = 0;

	if ( sscanf( s, "%d-%d%n", &team, &slot, &used ) != 2 || s[used] || team < 0 || team > 1 || slot < 0 || slot > 3 )
		return -1;
	return team * 4 + slot;
}

static const char *DJ_PieceName( int p ) {
	return va( "%i-%i", p / 4, p % 4 );
}

static int DJ_TypeOf( const char *s ) {
	for ( int i = 0; i < DJ_TYPES; i++ ) {
		if ( !Q_stricmp( s, djTypes[i].id ) )
			return i;
	}
	return -1;
}

// A1 is 0, B1..B12 1..12, C1..C12 13..24; -1 none
static int DJ_CellOf( const char *s ) {
	char *end;
	int n;

	if ( !Q_stricmp( s, "A1" ) )
		return 0;
	if ( ( toupper( (unsigned char)s[0] ) != 'B' && toupper( (unsigned char)s[0] ) != 'C' ) || !s[1] )
		return -1;
	n = (int)strtol( s + 1, &end, 10 );
	if ( *end || n < 1 || n > 12 )
		return -1;
	return toupper( (unsigned char)s[0] ) == 'B' ? n : n + 12;
}

static const char *DJ_CellName( int c ) {
	return c == 0 ? "A1" : va( "%c%i", c <= 12 ? 'B' : 'C', ( c - 1 ) % 12 + 1 );
}

// a cell's middle on the board, in the scene's units
static void DJ_CellSpot( int c, float *x, float *y ) {
	float a, radius;

	*x = *y = 0.0f;
	if ( c < 1 || c >= DJ_CELLS )
		return;
	a = (float)M_PI / 2 - ( ( c - 1 ) % 12 + 0.5f ) * (float)M_PI / 6;
	radius = c <= 12 ? 13.75f : 29.0f;
	*x = radius * cosf( a );
	*y = radius * sinf( a );
}

static int DJ_At( int cell ) {
	for ( int i = 0; i < DJ_PIECES; i++ ) {
		if ( dj.pieces[i].alive && dj.pieces[i].cell == cell )
			return i;
	}
	return -1;
}

static const char *DJ_Who( int seat ) {
	const gmTable_t *t = GM_Table( &gmDejarik );

	return seat >= 0 && seat < t->numSeats && t->seats[seat][0] ? va( "%s (%s)", t->seats[seat], djSideNames[seat & 1] ) : djSideNames[seat & 1];
}

static qboolean DJ_Legal( int kind, int piece, int dest ) {
	for ( int i = 0; i < dj.numLegal; i++ ) {
		const djLegal_t *l = &dj.legal[i];

		if ( l->kind == kind && ( piece < 0 || l->piece == piece ) && ( dest < 0 || l->dest == dest ) )
			return qtrue;
	}
	return qfalse;
}

static qboolean DJ_CanAct( void ) {
	return (qboolean)( dj.phase && dj.phase != DJ_FINISHED && dj.winner < 0 && GM_Table( &gmDejarik )->you == dj.control );
}

/*
===============================================================================

Bodies, when a pk3 gives them

===============================================================================
*/

static void DJ_FreeBodies( void ) {
	for ( int i = 0; i < DJ_TYPES; i++ ) {
		if ( djv.bodies[i].g2 && re )
			re->G2API_CleanGhoul2Models( &djv.bodies[i].g2 );
		memset( &djv.bodies[i], 0, sizeof( djv.bodies[i] ) );
	}
	djv.loaded = qfalse;
}

static int DJ_ClipFor( const djBody_t *b, int clip ) {
	if ( clip >= DJ_V_HOUJIX && clip <= DJ_V_STRIDER && !b->clips[clip].count )
		clip = DJ_DEATH;
	if ( clip == DJ_FINISH && !b->clips[clip].count )
		clip = DJ_ATTACK;
	if ( clip == DJ_VICTORY && !b->clips[clip].count )
		clip = DJ_IDLE;
	return b->clips[clip].count ? clip : DJ_IDLE;
}

static void DJ_Animate( int type, int clip, float rate = 1.0f ) {
	djBody_t *b;
	const djClip_t *c;

	if ( type < 0 || type >= DJ_TYPES )
		return;
	b = &djv.bodies[type];
	b->playing = DJ_ClipFor( b, clip );
	c = &b->clips[b->playing];
	if ( !b->g2 || !c->count )
		return;
	re->G2API_SetBoneAnim( *b->g2, 0, b->root, c->first, c->first + c->count, c->loop >= 0 ? BONE_ANIM_OVERRIDE_LOOP : BONE_ANIM_OVERRIDE_FREEZE,
		c->fps * rate / 20.0f, re->G2API_GetTime( cl.serverTime ), -1, -1 );
}

static int DJ_ClipMs( int type, int clip ) {
	const djClip_t *c;

	if ( type < 0 || type >= DJ_TYPES )
		return 900;
	c = &djv.bodies[type].clips[DJ_ClipFor( &djv.bodies[type], clip )];
	return c->count && c->fps > 0 ? (int)( 1000 * c->count / c->fps ) : 900;
}

static qboolean DJ_HasBody( int piece ) {
	const int type = piece >= 0 && piece < DJ_PIECES ? dj.pieces[piece].type : -1;

	return (qboolean)( cl_dejarik3d && cl_dejarik3d->integer && type >= 0 && djv.bodies[type].g2 );
}

// what a pk3 gives each creature: a body, its clips, its sounds
static void DJ_LoadBodies( void ) {
	DJ_Cvars();
	DJ_FreeBodies();
	for ( int t = 0; t < DJ_TYPES; t++ ) {
		djBody_t *b = &djv.bodies[t];
		const char *dir = va( "models/dejarik/%s", djTypes[t].id );
		char *buf = NULL;
		const char *model;

		if ( FS_ReadFile( va( "%s/model.cfg", dir ), (void **)&buf ) > 0 && buf ) {
			const char *at = buf;

			for ( const char *s = COM_Parse( &at ); s[0]; s = COM_Parse( &at ) ) {
				if ( !Q_stricmp( s, "rootBone" ) )
					Q_strncpyz( b->root, COM_Parse( &at ), sizeof( b->root ) );
				else
					COM_Parse( &at );
			}
			FS_FreeFile( buf );
			buf = NULL;
		}
		if ( FS_ReadFile( va( "%s/animation.cfg", dir ), (void **)&buf ) > 0 && buf ) {
			const char *at = buf;

			for ( const char *s = COM_Parse( &at ); s[0]; s = COM_Parse( &at ) ) {
				int code = -1;
				djClip_t c;

				for ( int n = 0; n < DJ_CLIPS; n++ ) {
					if ( !Q_stricmp( s, djClipNames[n] ) )
						code = n;
				}
				c.first = atoi( COM_Parse( &at ) );
				c.count = atoi( COM_Parse( &at ) );
				c.loop = atoi( COM_Parse( &at ) );
				c.fps = (float)atof( COM_Parse( &at ) );
				if ( code >= 0 && c.first >= 0 && c.count > 0 && c.count < 10000 && c.fps > 0 && c.fps <= 120 )
					b->clips[code] = c;
			}
			FS_FreeFile( buf );
		}
		model = va( "%s/model.glm", dir );
		if ( b->root[0] && b->clips[DJ_IDLE].count && FS_ReadFile( model, NULL ) > 0 ) {
			b->skin[0] = re->RegisterSkin( va( "%s/model_default.skin", dir ) );
			b->skin[1] = re->RegisterSkin( va( "%s/model_holo.skin", dir ) );
			if ( re->G2API_InitGhoul2Model( &b->g2, model, 0, b->skin[0], 0, 0, 0 ) < 0 )
				b->g2 = NULL;
		}
		for ( int e = 0; e < DJ_NUM_SNDS; e++ ) {
			for ( int v = 0; v < 3; v++ ) {
				const char *file = va( "sound/dejarik/%s/%s%i.wav", djTypes[t].id, djSoundNames[e], v + 1 );

				if ( FS_ReadFile( file, NULL ) > 0 )
					b->sounds[e][v] = S_RegisterSound( file );
			}
		}
		DJ_Animate( t, DJ_IDLE );
	}
	djv.loaded = qtrue;
}

// a creature's sound for it, one of up to three; the games' own for an attack, a hit, a death
static void DJ_Sound( int type, int sound ) {
	int count = 0;

	if ( type < 0 || type >= DJ_TYPES )
		return;
	while ( count < 3 && djv.bodies[type].sounds[sound][count] )
		count++;
	if ( count )
		DP_PlaySound( djv.bodies[type].sounds[sound][Q_irand( 0, count - 1 )] );
	else if ( sound == DJ_SND_ATTACK || sound == DJ_SND_HIT || sound == DJ_SND_DEATH || sound == DJ_SND_FINISH )
		GM_Sound( GM_SND_PLAY );
}

// between frames: never while a body may be in the scene being drawn
void CL_Dejarik_Frame( void ) {
	if ( djv.freeWanted ) {
		djv.freeWanted = qfalse;
		if ( !djv.shown )
			DJ_FreeBodies();
	}
}

void CL_Dejarik_Shutdown( void ) {
	DJ_FreeBodies();
	djv.freeWanted = qfalse;
	djv.busy = qfalse;
	djv.queued = 0;
}

/*
===============================================================================

Playing out what changed

===============================================================================
*/

// everything where C1B3R says, nothing being played
static void DJ_Snap( void ) {
	djv.queued = 0;
	djv.busy = qfalse;
	for ( int i = 0; i < DJ_PIECES; i++ ) {
		DJ_CellSpot( dj.pieces[i].cell, &djv.visual[i].x, &djv.visual[i].y );
		djv.visual[i].alive = dj.pieces[i].alive;
		DJ_Animate( dj.pieces[i].type, dj.winner >= 0 && dj.winner < 2 && dj.winner == dj.pieces[i].team ? DJ_VICTORY : DJ_IDLE );
	}
	djv.haveVisual = qtrue;
}

static void DJ_Enqueue( const djEvent_t *e ) {
	if ( djv.queued >= DJ_QUEUE ) {
		DJ_Snap();
		return;
	}
	djv.queue[djv.queued++] = *e;
}

static int DJ_DeathBy( int killerType ) {
	return killerType == 3 ? DJ_V_HOUJIX : killerType == 5 ? DJ_V_NGOK : killerType == 0 ? DJ_V_SAVRIP : killerType == 4 ? DJ_V_STRIDER : DJ_DEATH;
}

static void DJ_EndEvent( void ) {
	const djEvent_t *e = &djv.active;

	if ( !djv.busy )
		return;
	if ( e->kind == DJ_MOVE && e->pathCount )
		DJ_CellSpot( e->path[e->pathCount - 1], &djv.visual[e->piece].x, &djv.visual[e->piece].y );
	else if ( e->kind == DJ_ATTACK_ACT && ( e->outcome == DJ_KILL || e->outcome == DJ_COUNTER_KILL ) )
		djv.visual[e->outcome == DJ_KILL ? e->target : e->piece].alive = qfalse;
	for ( int i = 0; i < 2; i++ ) {
		const int p = i ? e->target : e->piece;

		if ( p >= 0 && p < DJ_PIECES && djv.visual[p].alive )
			DJ_Animate( dj.pieces[p].type, dj.winner == dj.pieces[p].team ? DJ_VICTORY : DJ_IDLE );
	}
	djv.busy = qfalse;
}

static void DJ_BeginEvent( void ) {
	djEvent_t *e = &djv.active;
	int a, d;

	*e = djv.queue[0];
	memmove( djv.queue, djv.queue + 1, sizeof( djv.queue[0] ) * --djv.queued );
	djv.busy = qtrue;
	e->start = cls.realtime;
	e->lastStep = -1;
	a = dj.pieces[e->piece].type;
	d = e->target >= 0 ? dj.pieces[e->target].type : -1;
	if ( e->kind == DJ_MOVE ) {
		e->end = cls.realtime + 350 * Q_max( 1, e->pathCount - 1 );
		DJ_Animate( a, DJ_WALK );
		return;
	}
	// an attack: as long as its bodies' clips (1 s for tokens), the hit a third of the way in
	{
		int ac = DJ_ATTACK, dc = e->duel ? DJ_ATTACK : DJ_HIT;
		int full, length;

		if ( e->outcome == DJ_KILL ) {
			ac = DJ_FINISH;
			dc = DJ_DeathBy( a );
		} else if ( e->outcome == DJ_COUNTER_KILL ) {
			ac = DJ_DeathBy( d );
			dc = DJ_FINISH;
		}
		full = DJ_HasBody( e->piece ) || DJ_HasBody( e->target ) ? Q_max( DJ_ClipMs( a, ac ), DJ_ClipMs( d, dc ) ) : 1000;
		length = Com_Clampi( 650, 2800, full );
		e->end = cls.realtime + length;
		e->impact = cls.realtime + Q_min( 450, length / 3 );
		DJ_Animate( a, ac, full / (float)length );
		DJ_Animate( d, dc, full / (float)length );
		DJ_Sound( e->outcome == DJ_COUNTER_KILL ? d : a, e->outcome == DJ_KILL || e->outcome == DJ_COUNTER_KILL ? DJ_SND_FINISH : DJ_SND_ATTACK );
	}
}

static void DJ_Update( void ) {
	djEvent_t *e = &djv.active;

	if ( djv.busy && cls.realtime >= e->end )
		DJ_EndEvent();
	if ( !djv.busy && djv.queued )
		DJ_BeginEvent();
	// a walk: from cell to cell along its path, a step sound each
	if ( djv.busy && e->kind == DJ_MOVE && e->pathCount >= 2 ) {
		const float q = ( cls.realtime - e->start ) / (float)Q_max( 1, e->end - e->start ) * ( e->pathCount - 1 );
		const int step = Com_Clampi( 0, e->pathCount - 2, (int)q );
		const float t = Com_Clamp( 0.0f, 1.0f, q - step );
		float ax, ay, bx, by;

		DJ_CellSpot( e->path[step], &ax, &ay );
		DJ_CellSpot( e->path[step + 1], &bx, &by );
		djv.visual[e->piece].x = ax + ( bx - ax ) * t;
		djv.visual[e->piece].y = ay + ( by - ay ) * t;
		if ( step != e->lastStep ) {
			DJ_Sound( dj.pieces[e->piece].type, DJ_SND_STEP );
			e->lastStep = step;
		}
	}
	// the blow landing
	if ( djv.busy && e->kind == DJ_ATTACK_ACT && !e->sounded && cls.realtime >= e->impact ) {
		const int p = e->outcome == DJ_COUNTER_KILL || e->outcome == DJ_COUNTER_PUSH ? e->piece : e->target;

		DJ_Sound( dj.pieces[p].type, e->outcome == DJ_KILL || e->outcome == DJ_COUNTER_KILL ? DJ_SND_DEATH : DJ_SND_HIT );
		if ( e->duel && ( e->outcome == DJ_PUSHED || e->outcome == DJ_COUNTER_PUSH ) ) {
			DJ_Animate( dj.pieces[e->piece].type, DJ_HIT );
			DJ_Animate( dj.pieces[e->target].type, DJ_HIT );
		}
		e->sounded = qtrue;
	}
	// now and then, a creature's idle sound
	if ( !djv.busy && cls.realtime - djv.lastIdleSound > 12000 ) {
		for ( int i = 0; i < DJ_PIECES; i++ ) {
			if ( djv.visual[i].alive && djv.bodies[dj.pieces[i].type & 7].sounds[DJ_SND_IDLE][0] ) {
				DJ_Sound( dj.pieces[i].type, DJ_SND_IDLE );
				break;
			}
		}
		djv.lastIdleSound = cls.realtime;
	}
}

/*
===============================================================================

Reading what C1B3R says

===============================================================================
*/

static void DJ_Reset( void ) {
	djBefore = dj;
	memset( &dj, 0, sizeof( dj ) );
	dj.winner = dj.pending = dj.attacker = dj.defender = dj.lastPiece = dj.outcome = -1;
	for ( int i = 0; i < DJ_PIECES; i++ )
		dj.pieces[i].type = -1;
}

static int DJ_KindOf( const char *s ) {
	return !strcmp( s, "move" ) ? DJ_MOVE : !strcmp( s, "attack" ) ? DJ_ATTACK_ACT : !strcmp( s, "push" ) ? DJ_PUSH : !strcmp( s, "duel" ) ? DJ_DUEL : -1;
}

static int DJ_OutcomeOf( const char *s ) {
	return !strcmp( s, "kill" ) ? DJ_KILL : !strcmp( s, "push" ) ? DJ_PUSHED : !strcmp( s, "counter-push" ) ? DJ_COUNTER_PUSH : !strcmp( s, "counter-kill" ) ? DJ_COUNTER_KILL : -1;
}

static void DJ_Line( char **f, int n ) {
	if ( n >= 10 && !strcmp( f[0], "dejarik" ) ) {
		Q_strncpyz( dj.ruleset, f[1], sizeof( dj.ruleset ) );
		dj.phase = !strcmp( f[2], "play" ) ? DJ_PLAY : !strcmp( f[2], "duel" ) ? DJ_DUELLING : !strcmp( f[2], "finished" ) ? DJ_FINISHED : 0;
		dj.turn = atoi( f[3] ) & 1;
		dj.ap = Com_Clampi( 0, 2, atoi( f[4] ) );
		dj.round = atoi( f[5] );
		dj.seconds = Com_Clampi( 0, 999, atoi( f[6] ) );
		dj.secondsAt = cls.realtime;
		dj.winner = !strcmp( f[7], "draw" ) ? 2 : Com_Clampi( -1, 1, atoi( f[7] ) );
		dj.control = atoi( f[8] ) & 1;
		dj.duelRound = atoi( f[9] );
	} else if ( n >= 2 && !strcmp( f[0], "match" ) ) {
		Q_strncpyz( dj.match, f[1], sizeof( dj.match ) );
	} else if ( n >= 6 && !strcmp( f[0], "piece" ) ) {
		const int i = DJ_PieceId( f[1] );

		if ( i < 0 )
			return;
		dj.pieces[i].team = i / 4;
		dj.pieces[i].type = DJ_TypeOf( f[3] );
		dj.pieces[i].cell = DJ_CellOf( f[4] );
		dj.pieces[i].alive = (qboolean)( atoi( f[5] ) && dj.pieces[i].type >= 0 && dj.pieces[i].cell >= 0 );
	} else if ( n >= 5 && !strcmp( f[0], "pending" ) ) {
		dj.pending = DJ_PieceId( f[1] );
	} else if ( n >= 3 && !strcmp( f[0], "last" ) ) {
		char path[128], *at = path;

		dj.lastPiece = DJ_PieceId( f[1] );
		Q_strncpyz( path, f[2], sizeof( path ) );
		while ( at && dj.pathCount < 8 ) {
			char *comma = strchr( at, ',' );
			int c;

			if ( comma )
				*comma = '\0';
			if ( ( c = DJ_CellOf( at ) ) < 0 ) {
				dj.pathCount = 0;
				break;
			}
			dj.path[dj.pathCount++] = c;
			at = comma ? comma + 1 : NULL;
		}
	} else if ( n >= 11 && !strcmp( f[0], "combat" ) ) {
		dj.attacker = DJ_PieceId( f[1] );
		dj.defender = DJ_PieceId( f[2] );
		Q_strncpyz( dj.dice[0], f[3], sizeof( dj.dice[0] ) );
		Q_strncpyz( dj.dice[1], f[4], sizeof( dj.dice[1] ) );
		dj.total[0] = atoi( f[5] );
		dj.total[1] = atoi( f[6] );
		dj.margin = atoi( f[7] );
		dj.outcome = DJ_OutcomeOf( f[8] );
		dj.duel = atoi( f[9] );
		dj.serial = atoi( f[10] );
	} else if ( n >= 3 && !strcmp( f[0], "center" ) ) {
		dj.center[0] = atoi( f[1] );
		dj.center[1] = atoi( f[2] );
	} else if ( n >= 4 && !strcmp( f[0], "legal" ) && dj.numLegal < DJ_LEGAL ) {
		djLegal_t *l = &dj.legal[dj.numLegal];

		l->kind = DJ_KindOf( f[1] );
		l->piece = DJ_PieceId( f[2] );
		l->dest = l->kind == DJ_ATTACK_ACT ? DJ_PieceId( f[3] ) : DJ_CellOf( f[3] );
		if ( l->kind >= 0 )
			dj.numLegal++;
	} else if ( n >= 7 && !strcmp( f[0], "odds" ) ) {
		const int a = DJ_PieceId( f[1] ), d = DJ_PieceId( f[2] );

		if ( a < 0 || d < 0 )
			return;
		for ( int i = 0; i < 4; i++ ) {
			const float p = (float)atof( f[3 + i] );

			dj.odds[a][d][i] = std::isfinite( p ) ? Com_Clamp( 0.0f, 1.0f, p ) : 0.0f;
		}
	}
}

// what changed since the last state: a walk and an attack to play out, or everything snapped
static void DJ_Read( void ) {
	const gmTable_t *t = GM_Table( &gmDejarik );

	if ( !dj.phase )
		return;
	if ( !djv.haveVisual || strcmp( dj.match, djBefore.match ) || !djv.shown || dj.serial < djBefore.serial || dj.serial > djBefore.serial + 1 ) {
		if ( strcmp( dj.match, djBefore.match ) ) {
			djv.selected = djv.preview = -1;
			GM_Sound( GM_SND_DEAL );
		}
		DJ_Snap();
	} else {
		if ( dj.serial == djBefore.serial + 1 && dj.attacker >= 0 && dj.defender >= 0 && dj.outcome >= 0 ) {
			djEvent_t e;

			memset( &e, 0, sizeof( e ) );
			e.kind = DJ_ATTACK_ACT;
			e.piece = dj.attacker;
			e.target = dj.defender;
			e.outcome = dj.outcome;
			e.duel = (qboolean)( dj.duel != 0 );
			DJ_Enqueue( &e );
		}
		if ( dj.lastPiece >= 0 && dj.pathCount >= 2 && dj.pieces[dj.lastPiece].cell != djBefore.pieces[dj.lastPiece].cell ) {
			djEvent_t e;

			memset( &e, 0, sizeof( e ) );
			e.kind = DJ_MOVE;
			e.piece = dj.lastPiece;
			e.target = -1;
			e.pathCount = dj.pathCount;
			memcpy( e.path, dj.path, sizeof( e.path ) );
			DJ_Enqueue( &e );
		}
		// anything else moved (a timeout's move, a pass): where it is now
		for ( int i = 0; i < DJ_PIECES; i++ ) {
			if ( i != dj.lastPiece && dj.pieces[i].cell != djBefore.pieces[i].cell )
				DJ_CellSpot( dj.pieces[i].cell, &djv.visual[i].x, &djv.visual[i].y );
		}
	}
	if ( djv.selected >= 0 && ( !dj.pieces[djv.selected].alive || dj.pieces[djv.selected].team != t->you ) )
		djv.selected = -1;
	if ( djv.preview >= 0 && ( djv.selected < 0 || !DJ_CanAct() || !DJ_Legal( DJ_ATTACK_ACT, djv.selected, djv.preview ) ) )
		djv.preview = -1;
	if ( dj.winner >= 0 && djBefore.winner < 0 && djBefore.phase )
		GM_Sound( dj.winner < 2 && t->you >= 0 && dj.winner == t->you ? GM_SND_WIN : GM_SND_LOSE );
	else if ( DJ_CanAct() && ( djBefore.control != dj.control || !djBefore.phase || djBefore.turn != dj.turn ) )
		GM_Sound( GM_SND_TURN );
}

/*
===============================================================================

Moves

===============================================================================
*/

static void DJ_Send( int kind, int piece, int dest ) {
	const int version = GM_Version( &gmDejarik );

	if ( !DJ_CanAct() ) {
		GM_Message( &gmDejarik, "It's not your turn", qtrue );
		return;
	}
	if ( !DJ_Legal( kind, kind == DJ_PUSH || kind == DJ_DUEL ? -1 : piece, kind == DJ_DUEL ? -1 : dest ) ) {
		GM_Message( &gmDejarik, "That isn't one you can make", qtrue );
		return;
	}
	if ( kind == DJ_MOVE )
		GM_Move( &gmDejarik, va( ",\"version\":%i,\"action\":\"move\",\"piece\":\"%s\",\"to\":\"%s\"", version, DJ_PieceName( piece ), DJ_CellName( dest ) ) );
	else if ( kind == DJ_ATTACK_ACT )
		GM_Move( &gmDejarik, va( ",\"version\":%i,\"action\":\"attack\",\"piece\":\"%s\",\"target\":\"%s\"", version, DJ_PieceName( piece ), DJ_PieceName( dest ) ) );
	else if ( kind == DJ_PUSH )
		GM_Move( &gmDejarik, va( ",\"version\":%i,\"action\":\"push\",\"to\":\"%s\"", version, DJ_CellName( dest ) ) );
	else
		GM_Move( &gmDejarik, va( ",\"version\":%i,\"action\":\"duel\"", version ) );
	GM_Sound( GM_SND_CLICK );
	djv.preview = -1;
}

// a cell clicked: a push's cell, a move there, an enemy to attack (its odds first), or our creature picked
static void DJ_ClickCell( int cell ) {
	const int at = DJ_At( cell );

	if ( DJ_CanAct() && dj.pending >= 0 ) {
		if ( DJ_Legal( DJ_PUSH, -1, cell ) )
			DJ_Send( DJ_PUSH, -1, cell );
		return;
	}
	if ( DJ_CanAct() && djv.selected >= 0 ) {
		if ( at >= 0 && DJ_Legal( DJ_ATTACK_ACT, djv.selected, at ) ) {
			GM_Sound( GM_SND_CLICK );
			djv.preview = at;
			return;
		}
		if ( at < 0 && DJ_Legal( DJ_MOVE, djv.selected, cell ) ) {
			DJ_Send( DJ_MOVE, djv.selected, cell );
			return;
		}
	}
	djv.selected = at >= 0 && dj.pieces[at].team == GM_Table( &gmDejarik )->you ? at : -1;
	djv.preview = -1;
	if ( djv.selected >= 0 )
		GM_Sound( GM_SND_CLICK );
}

/*
===============================================================================

Drawing

===============================================================================
*/

#define DJ_BOARD_H	176.0f

static void DJ_Camera( refdef_t *rd, const dpRect_t *r, qboolean close ) {
	const float xs = cls.glconfig.vidWidth / (float)SCREEN_WIDTH, ys = cls.glconfig.vidHeight / (float)SCREEN_HEIGHT;
	vec3_t angles;

	memset( rd, 0, sizeof( *rd ) );
	rd->x = (int)( r->x * xs );
	rd->y = (int)( r->y * ys );
	rd->width = Q_max( 1, (int)( r->w * xs ) );
	rd->height = Q_max( 1, (int)( r->h * ys ) );
	rd->fov_y = 34.0f;
	rd->fov_x = RAD2DEG( 2 * atanf( tanf( DEG2RAD( rd->fov_y * 0.5f ) ) * rd->width / (float)rd->height ) );
	rd->time = cl.serverTime;
	rd->rdflags = RDF_NOWORLDMODEL;
	if ( close ) {
		VectorSet( rd->vieworg, 0, -36, 17 );
		VectorSet( angles, 15, 90, 0 );
	} else {
		VectorSet( rd->vieworg, 0, -74, 105 );
		VectorSet( angles, 55, 90, 0 );
	}
	AnglesToAxis( angles, rd->viewaxis );
}

// a point of the scene, where it is on the screen
static void DJ_Project( const refdef_t *rd, const dpRect_t *r, const vec3_t point, float *x, float *y ) {
	vec3_t delta;
	float depth;

	VectorSubtract( point, rd->vieworg, delta );
	depth = Q_max( 1.0f, DotProduct( delta, rd->viewaxis[0] ) );
	*x = r->x + r->w * 0.5f - DotProduct( delta, rd->viewaxis[1] ) / depth * r->w * 0.5f / tanf( DEG2RAD( rd->fov_x * 0.5f ) );
	*y = r->y + r->h * 0.5f - DotProduct( delta, rd->viewaxis[2] ) / depth * r->h * 0.5f / tanf( DEG2RAD( rd->fov_y * 0.5f ) );
}

static void DJ_Quad( const vec3_t a, const vec3_t b, const vec3_t c, const vec3_t d, const byte *color ) {
	polyVert_t v[4], back[4];
	const float *p[4] = { a, b, c, d };

	memset( v, 0, sizeof( v ) );
	for ( int i = 0; i < 4; i++ ) {
		VectorCopy( p[i], v[i].xyz );
		memcpy( v[i].modulate, color, 4 );
	}
	for ( int i = 0; i < 4; i++ )
		back[i] = v[3 - i];
	re->AddPolyToScene( cls.whiteShader, 4, v, 1 );
	re->AddPolyToScene( cls.whiteShader, 4, back, 1 );
}

// the board: the centre, then each ring's twelve cells, light and dark in turn, a glowing rim between
static void DJ_Board( float turn ) {
	static const byte centre[4] = { 40, 120, 160, 255 }, light[4] = { 34, 96, 132, 255 }, dark[4] = { 10, 40, 60, 255 }, rim[4] = { 90, 200, 255, 255 };

	for ( int ring = 0; ring < 3; ring++ ) {
		const float r0 = ring == 0 ? 0.0f : ring == 1 ? 6.75f : 20.75f;
		const float r1 = ring == 0 ? 6.55f : ring == 1 ? 20.55f : 37.0f;

		for ( int s = 0; s < 12; s++ ) {
			const byte *color = ring == 0 ? centre : ( s + ring ) & 1 ? dark : light;

			// each cell's arc in five slices, a hair apart from the next cell's
			for ( int k = 0; k < 5; k++ ) {
				const float a = turn + DEG2RAD( 90.0f - s * 30.0f - k * 6.0f - ( k == 0 && ring ? 0.6f : 0.0f ) );
				const float b = turn + DEG2RAD( 90.0f - s * 30.0f - ( k + 1 ) * 6.0f + ( k == 4 && ring ? 0.6f : 0.0f ) );
				vec3_t q[4];

				VectorSet( q[0], r0 * cosf( a ), r0 * sinf( a ), -0.15f );
				VectorSet( q[1], r1 * cosf( a ), r1 * sinf( a ), -0.15f );
				VectorSet( q[2], r1 * cosf( b ), r1 * sinf( b ), -0.15f );
				VectorSet( q[3], r0 * cosf( b ), r0 * sinf( b ), -0.15f );
				DJ_Quad( q[0], q[1], q[2], q[3], color );
			}
		}
		// the rim outside the ring
		for ( int k = 0; k < 60; k++ ) {
			const float a = DEG2RAD( k * 6.0f ), b = DEG2RAD( ( k + 1 ) * 6.0f ), ro = r1 + 0.2f;
			vec3_t q[4];

			VectorSet( q[0], r1 * cosf( a ), r1 * sinf( a ), -0.1f );
			VectorSet( q[1], ro * cosf( a ), ro * sinf( a ), -0.1f );
			VectorSet( q[2], ro * cosf( b ), ro * sinf( b ), -0.1f );
			VectorSet( q[3], r1 * cosf( b ), r1 * sinf( b ), -0.1f );
			DJ_Quad( q[0], q[1], q[2], q[3], rim );
		}
	}
}

static void DJ_Body( int p, float x, float y, float yaw, float alpha ) {
	djBody_t *b;
	refEntity_t ent;
	qhandle_t skin;

	if ( !DJ_HasBody( p ) )
		return;
	b = &djv.bodies[dj.pieces[p].type];
	memset( &ent, 0, sizeof( ent ) );
	ent.reType = RT_MODEL;
	ent.ghoul2 = b->g2;
	ent.renderfx = RF_NOSHADOW;
	VectorSet( ent.origin, x, y, 0 );
	VectorSet( ent.angles, 0, yaw, 0 );
	AnglesToAxis( ent.angles, ent.axis );
	VectorSet( ent.modelScale, 1, 1, 1 );
	ent.radius = 18;
	skin = b->skin[cl_dejarikHolo->integer ? 1 : 0];
	re->G2API_SetSkin( *b->g2, 0, skin, skin );
	for ( int i = 0; i < 3; i++ )
		ent.shaderRGBA[i] = (byte)( 255 * ( cl_dejarikHolo->integer ? djSide[dj.pieces[p].team][i] : 1.0f ) );
	ent.shaderRGBA[3] = (byte)( 255 * Com_Clamp( 0.0f, 1.0f, alpha ) );
	if ( alpha < 1.0f )
		ent.renderfx |= RF_FORCE_ENT_ALPHA;
	re->AddRefEntityToScene( &ent );
}

// a creature without a body: a token over its cell in its side's colour, its short name on it
static void DJ_Token( int p, float sx, float sy, float alpha, qboolean lit ) {
	const djPiece_t *pc = &dj.pieces[p];
	const float tw = DP_Wide( 30 ), th = 13.0f;
	float back[4], edge[4];

	memcpy( back, djSideDim[pc->team], sizeof( back ) );
	memcpy( edge, djSide[pc->team], sizeof( edge ) );
	back[3] *= alpha;
	edge[3] *= alpha;
	DP_Fill( sx - tw * 0.5f, sy - th + 2, tw, th, back );
	DP_Frame( sx - tw * 0.5f, sy - th + 2, tw, th, lit ? dpWhite : edge );
	DP_Text( sx - tw * 0.5f, sy - th + 4, tw, djTypes[pc->type & 7].shortName, lit ? dpWhite : edge, DP_Font(), 0.38f, qtrue );
}

static void DJ_DrawBoard( const dpRect_t *area ) {
	const gmTable_t *t = GM_Table( &gmDejarik );
	const djEvent_t *e = &djv.active;
	const qboolean flipped = (qboolean)( t->you == 1 );
	const float sign = flipped ? -1.0f : 1.0f;
	const qboolean close = (qboolean)( djv.busy && e->kind == DJ_ATTACK_ACT && cl_dejarikCloseup->integer && DJ_HasBody( e->piece ) && DJ_HasBody( e->target ) );
	refdef_t rd;
	vec3_t light = { 0, -20, 50 };
	float spot[DJ_CELLS][2];
	qboolean lit[DJ_CELLS];

	DJ_Camera( &rd, area, close );
	re->ClearScene();
	re->AddLightToScene( light, 160, 1, 1, 1 );
	if ( close ) {
		DJ_Body( e->piece, -7, 0, 0, 1 );
		DJ_Body( e->target, 7, 0, 180, 1 );
		re->RenderScene( &rd );
		DP_Text( area->x, area->y + 5, area->w, va( "%s attacks the %s", djTypes[dj.pieces[e->piece].type & 7].name, djTypes[dj.pieces[e->target].type & 7].name ),
			dpText, DP_Font(), 0.5f, qtrue );
		if ( DP_Button( area->x + DP_Wide( 5 ), area->y + area->h - 18, DP_Wide( 50 ), "Skip", qfalse ) )
			DJ_EndEvent();
		return;
	}
	DJ_Board( flipped ? (float)M_PI : 0.0f );
	for ( int i = 0; i < DJ_PIECES; i++ ) {
		const float x = djv.visual[i].x * sign, y = djv.visual[i].y * sign;
		float yaw = RAD2DEG( atan2f( -y, -x ) ), alpha = 1.0f;

		if ( !djv.visual[i].alive || !DJ_HasBody( i ) )
			continue;
		if ( djv.busy && e->kind == DJ_MOVE && e->piece == i && e->pathCount ) {
			float tx, ty;

			DJ_CellSpot( e->path[e->pathCount - 1], &tx, &ty );
			yaw = RAD2DEG( atan2f( ty * sign - y, tx * sign - x ) );
		}
		if ( djv.busy && e->kind == DJ_ATTACK_ACT && ( i == e->piece || i == e->target ) ) {
			const int other = i == e->piece ? e->target : e->piece;
			const int victim = e->outcome == DJ_KILL ? e->target : e->outcome == DJ_COUNTER_KILL ? e->piece : -1;

			yaw = RAD2DEG( atan2f( djv.visual[other].y * sign - y, djv.visual[other].x * sign - x ) );
			if ( i == victim )
				alpha = Com_Clamp( 0.0f, 1.0f, ( e->end - cls.realtime ) / 300.0f );
		}
		DJ_Body( i, x, y, yaw, alpha );
	}
	re->RenderScene( &rd );

	// where each cell is on the screen, and which are lit: where we can go, push or attack
	for ( int c = 0; c < DJ_CELLS; c++ ) {
		float cx, cy;
		vec3_t point;
		const int p = DJ_At( c );

		DJ_CellSpot( c, &cx, &cy );
		VectorSet( point, cx * sign, cy * sign, 0 );
		DJ_Project( &rd, area, point, &spot[c][0], &spot[c][1] );
		lit[c] = (qboolean)( p < 0 && DJ_CanAct() && ( dj.pending >= 0 ? DJ_Legal( DJ_PUSH, -1, c ) : djv.selected >= 0 && DJ_Legal( DJ_MOVE, djv.selected, c ) ) );
	}
	// the creatures without bodies, over the board where they're drawn now
	for ( int i = 0; i < DJ_PIECES; i++ ) {
		vec3_t point;
		float sx, sy, alpha = 1.0f;
		qboolean lit;

		if ( !djv.visual[i].alive || DJ_HasBody( i ) || dj.pieces[i].type < 0 )
			continue;
		VectorSet( point, djv.visual[i].x * sign, djv.visual[i].y * sign, 0 );
		DJ_Project( &rd, area, point, &sx, &sy );
		if ( djv.busy && e->kind == DJ_ATTACK_ACT && ( i == e->piece || i == e->target ) ) {
			const int victim = e->outcome == DJ_KILL ? e->target : e->outcome == DJ_COUNTER_KILL ? e->piece : -1;

			// the blow: the two shake, the one eliminated fades
			if ( cls.realtime >= e->impact && cls.realtime < e->impact + 250 )
				sx += DP_Wide( ( cls.realtime / 40 ) & 1 ? 1.5f : -1.5f );
			if ( i == victim )
				alpha = Com_Clamp( 0.0f, 1.0f, ( e->end - cls.realtime ) / 400.0f );
		}
		lit = (qboolean)( i == djv.selected || i == djv.preview || ( dj.pending == i ) || ( DJ_CanAct() && djv.selected >= 0 && DJ_Legal( DJ_ATTACK_ACT, djv.selected, i ) ) );
		DJ_Token( i, sx, sy, alpha, lit );
	}
	// the lit cells over the tokens, so none hides one; then the click
	for ( int c = 0; c < DJ_CELLS; c++ ) {
		if ( lit[c] ) {
			DP_Fill( spot[c][0] - DP_Wide( 9 ), spot[c][1] - 6, DP_Wide( 18 ), 11, djSideDim[0] );
			DP_Frame( spot[c][0] - DP_Wide( 9 ), spot[c][1] - 6, DP_Wide( 18 ), 11, dpWhite );
			DP_Text( spot[c][0] - DP_Wide( 12 ), spot[c][1] - 4, DP_Wide( 24 ), DJ_CellName( c ), dpWhite, DP_Font(), 0.32f, qtrue );
		}
	}
	for ( int c = 0; c < DJ_CELLS; c++ ) {
		if ( DP_Clicked( spot[c][0] - DP_Wide( 14 ), spot[c][1] - 11, DP_Wide( 28 ), 18 ) )
			DJ_ClickCell( c );
	}
}

static void DJ_Draw( const dpRect_t *s, float y, float bottom ) {
	const gmTable_t *t = GM_Table( &gmDejarik );
	const float x = s->x + DP_Wide( 8 ), w = s->w - DP_Wide( 16 );
	const int left = Q_max( 0, dj.seconds - ( cls.realtime - dj.secondsAt ) / 1000 );
	const qboolean dalsian = (qboolean)!strcmp( dj.ruleset, "dalsian" );
	const char *status;
	dpRect_t area;

	DJ_Cvars();
	DJ_Update();
	if ( !dj.phase ) {
		DP_Text( x, y, w, "Dealing...", dpText, DP_Font(), 0.6f, qfalse );
		return;
	}

	// whose it is, the clock
	if ( dj.winner == 2 )
		status = "A draw: neither side can act";
	else if ( dj.winner >= 0 )
		status = va( "%s wins", DJ_Who( dj.winner ) );
	else if ( dj.phase == DJ_FINISHED )
		status = "It's over";
	else if ( dj.phase == DJ_DUELLING )
		status = DJ_CanAct() ? va( "The final duel, round %i: roll it", dj.duelRound ) : va( "The final duel, round %i", dj.duelRound );
	else if ( dj.pending >= 0 )
		status = DJ_CanAct() ? "Push it: pick a lit cell" : va( "%s chooses where it's pushed", DJ_Who( dj.control ) );
	else
		status = DJ_CanAct() ? va( "Your turn: %i action%s left", dj.ap, dj.ap == 1 ? "" : "s" ) : va( "%s's turn", DJ_Who( dj.turn ) );
	DP_Text( x, y, w, va( "%s%s", status, dj.winner < 0 && dj.phase != DJ_FINISHED ? va( "   %is", left ) : "" ),
		DJ_CanAct() || dj.winner >= 0 ? dpWhite : djSide[dj.control], DP_Font(), 0.6f, qfalse );
	y += 13;
	DP_Text( x, y, w, va( "%s   %s", dalsian ? "DalsianDon D20" : "Kelly D6",
		t->you < 0 ? "Watching" : va( "You're %s", djSideNames[t->you & 1] ) ), dpDim, DP_Font(), 0.5f, qfalse );
	y += 11;

	area.x = x;
	area.y = y;
	area.w = w;
	area.h = DJ_BOARD_H;
	DJ_DrawBoard( &area );
	y += DJ_BOARD_H + 3;

	// the creature picked; an attack's odds; the last roll
	if ( djv.selected >= 0 && dj.pieces[djv.selected].type >= 0 ) {
		const djType_t *ty = &djTypes[dj.pieces[djv.selected].type];

		DP_Text( x, y, w, va( "%s   attack %i  defence %i  move %i", ty->name, ty->attack, ty->defense, ty->move ), dpText, DP_Font(), 0.5f, qfalse );
	} else {
		DP_Text( x, y, w, DJ_CanAct() && dj.pending < 0 && dj.phase == DJ_PLAY ? "Click your creature, then a lit cell or enemy." : "",
			dpDim, DP_Font(), 0.5f, qfalse );
	}
	y += 12;
	if ( djv.preview >= 0 && djv.selected >= 0 ) {
		const djType_t *a = &djTypes[dj.pieces[djv.selected].type & 7], *d = &djTypes[dj.pieces[djv.preview].type & 7];
		const float *o = dj.odds[djv.selected][djv.preview];
		const float half = ( w - DP_Wide( 4 ) ) * 0.5f;

		DP_Text( x, y, w, va( "Attack the %s: %i against %i", d->name, a->attack, d->defense ), dpWhite, DP_Font(), 0.5f, qfalse );
		y += 11;
		DP_Text( x, y, w, va( "Eliminate %.0f%%   push %.0f%%   pushed back %.0f%%   eliminated %.0f%%", 100 * o[0], 100 * o[1], 100 * o[2], 100 * o[3] ),
			dpText, DP_Font(), 0.46f, qfalse );
		y += 12;
		if ( DP_Button( x, y, half, "Confirm attack", qfalse ) )
			DJ_Send( DJ_ATTACK_ACT, djv.selected, djv.preview );
		if ( DP_Button( x + half + DP_Wide( 4 ), y, half, "Cancel", qfalse ) )
			djv.preview = -1;
		y += DP_CTRL_H + 4;
	} else if ( dj.serial && dj.attacker >= 0 && dj.defender >= 0 ) {
		static const char *outcomes[4] = { "the defender is eliminated", "the defender is pushed", "the attacker is pushed back", "the attacker is eliminated" };
		const djType_t *a = &djTypes[dj.pieces[dj.attacker].type & 7], *d = &djTypes[dj.pieces[dj.defender].type & 7];

		DP_Text( x, y, w, va( "%s %s [%s] = %i", dj.duel ? "Cyan's" : "The", dj.duel ? a->name : va( "%s attacks", a->name ), dj.dice[0], dj.total[0] ),
			dpText, DP_Font(), 0.48f, qfalse );
		y += 11;
		DP_Text( x, y, w, va( "%s %s [%s] = %i", dj.duel ? "Amber's" : "The", dj.duel ? d->name : va( "%s defends", d->name ), dj.dice[1], dj.total[1] ),
			dpText, DP_Font(), 0.48f, qfalse );
		y += 11;
		DP_Text( x, y, w, va( "Margin %+i: %s", dj.margin, dj.duel && ( dj.outcome == DJ_PUSHED || dj.outcome == DJ_COUNTER_PUSH ) ? "not by 7, roll again"
			: dj.outcome >= 0 ? outcomes[dj.outcome] : "" ), dpWhite, DP_Font(), 0.48f, qfalse );
		y += 12;
	}
	if ( dj.phase == DJ_DUELLING && DJ_CanAct() ) {
		if ( DP_Button( x, y, w, "Roll the final duel", qfalse ) )
			DJ_Send( DJ_DUEL, -1, -1 );
		y += DP_CTRL_H + 4;
	}
	if ( dalsian && y + 11 < bottom ) {
		DP_Text( x, y, w, va( "The centre held: Cyan %i of 3, Amber %i of 3", dj.center[0], dj.center[1] ), dpDim, DP_Font(), 0.46f, qfalse );
		y += 11;
	}
	if ( y + 11 < bottom )
		GM_DrawEvents( &gmDejarik, x, y, w, Q_min( 3, (int)( ( bottom - y ) / 11 ) ) );
}

// the lobbies' Start a table: which rules
static void DJ_Options( float x, float y, float w ) {
	const float half = ( w - DP_Wide( 4 ) ) * 0.5f;
	qboolean dalsian;

	DJ_Cvars();
	dalsian = (qboolean)!Q_stricmp( cl_dejarikRuleset->string, "dalsian" );
	if ( DP_Button( x, y, half, "Kelly D6", (qboolean)!dalsian ) )
		Cvar_Set( "cl_dejarikRuleset", "kelly" );
	if ( DP_Button( x + half + DP_Wide( 4 ), y, half, "DalsianDon D20", dalsian ) )
		Cvar_Set( "cl_dejarikRuleset", "dalsian" );
}

static const char *DJ_CreateFields( void ) {
	DJ_Cvars();
	return va( ",\"ruleset\":\"%s\"", !Q_stricmp( cl_dejarikRuleset->string, "dalsian" ) ? "dalsian" : "kelly" );
}

static void DJ_Shown( qboolean shown ) {
	djv.shown = shown;
	if ( !shown ) {
		djv.freeWanted = qtrue;		// not now: the scene with them may be in this frame
		return;
	}
	djv.freeWanted = qfalse;
	if ( !djv.loaded )
		DJ_LoadBodies();
	if ( dj.phase )
		DJ_Snap();
}

static void DJ_Reload( void ) {
	DJ_Cvars();
	djv.selected = djv.preview = -1;
}

// Space skips what's being played out
static qboolean DJ_Key( int key ) {
	if ( key == A_SPACE && djv.busy ) {
		DJ_EndEvent();
		return qtrue;
	}
	return qfalse;
}

// dejarik move <piece> <cell> | attack <piece> <target> | push <cell> | duel | skip | ruleset kelly|dalsian
static qboolean DJ_Command( void ) {
	const char *arg = Cmd_Argv( 1 );

	DJ_Cvars();
	if ( !Q_stricmp( arg, "ruleset" ) ) {
		if ( !Q_stricmp( Cmd_Argv( 2 ), "kelly" ) || !Q_stricmp( Cmd_Argv( 2 ), "dalsian" ) )
			Cvar_Set( "cl_dejarikRuleset", Q_strlwr( (char *)va( "%s", Cmd_Argv( 2 ) ) ) );
		Com_Printf( "Dejarik: new tables are dealt with %s\n", !Q_stricmp( cl_dejarikRuleset->string, "dalsian" ) ? "DalsianDon D20" : "Kelly D6" );
		return qtrue;
	}
	if ( !Q_stricmp( arg, "move" ) && Cmd_Argc() > 3 ) {
		DJ_Send( DJ_MOVE, DJ_PieceId( Cmd_Argv( 2 ) ), DJ_CellOf( Cmd_Argv( 3 ) ) );
		return qtrue;
	}
	if ( !Q_stricmp( arg, "attack" ) && Cmd_Argc() > 3 ) {
		const int a = DJ_PieceId( Cmd_Argv( 2 ) ), d = DJ_PieceId( Cmd_Argv( 3 ) );

		// as a click does: the odds first, confirmed on the datapad (or with "attack ... confirm")
		if ( a >= 0 && d >= 0 && DJ_Legal( DJ_ATTACK_ACT, a, d ) ) {
			djv.selected = a;
			djv.preview = d;
			if ( !Q_stricmp( Cmd_Argv( 4 ), "confirm" ) )
				DJ_Send( DJ_ATTACK_ACT, a, d );
		} else {
			GM_Message( &gmDejarik, "That isn't one you can make", qtrue );
		}
		return qtrue;
	}
	if ( !Q_stricmp( arg, "push" ) && Cmd_Argc() > 2 ) {
		DJ_Send( DJ_PUSH, -1, DJ_CellOf( Cmd_Argv( 2 ) ) );
		return qtrue;
	}
	if ( !Q_stricmp( arg, "duel" ) ) {
		DJ_Send( DJ_DUEL, -1, -1 );
		return qtrue;
	}
	if ( !Q_stricmp( arg, "skip" ) ) {
		DJ_EndEvent();
		return qtrue;
	}
	return qfalse;
}

const gmGame_t gmDejarik = {
	"dejarik", "DEJARIK", "The holochess of the films, for two. Contributed by Vytorin.",
	djRules, (int)ARRAY_LEN( djRules ),
	DJ_Reset, DJ_Line, DJ_Read, DJ_Draw, DJ_Reload, DJ_Command,
	"move <piece> <cell> | attack <piece> <target> [confirm] | push <cell> | duel | skip | ruleset kelly|dalsian    (pieces 0-0..1-3; cells A1, B1..B12, C1..C12)",
	DJ_Key, DJ_CreateFields, DJ_Options, DJ_Shown
};
