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

// cl_minimap.cpp -- a minimap in a corner, in place of the game's radar (cl_drawMinimap)
//
// The map from above, as the Holo Table charts it (cl_holomap.cpp), but this game's own charts only:
// nothing goes through C1B3R. It's cut at the floor you stand on, so climbing stairs to another floor
// shows that one, and going down the one below; a few steps up or down keep the floor shown. North up
// (or turning with you: cl_minimapRotate), you in the middle as an arrow, and the people you see now
// (nothing in the way) or sense (Force Sense, as their auras: from Sense 2 through walls) as dots:
// players blue, NPCs yellow, sensed ones dimmer.

#include "client.h"
#include "cl_holomap.h"
#include "cl_rpcinematic.h"
#include "qcommon/cm_public.h"

#define MM_FLOOR_KEEP	48.0f		// feet moved this far up or down from the floor shown: another floor
#define MM_ABOVE_FEET	40.0f		// the cut: this far over the feet, so the floor and its steps show
#define MM_SEE_RANGE	4096.0f

qboolean CL_Aura_Senses( const entityState_t *es );

static cvar_t *cl_drawMinimap, *cl_minimapSize, *cl_minimapRange, *cl_minimapRotate, *cl_minimapX, *cl_minimapY, *cl_minimapAlpha;

static struct {
	float		floorZ;			// the feet's height the floor shown was picked at
	qboolean	haveFloor;
	char		map[MAX_QPATH];
	int			serverId;
} mm;

void CL_Minimap_Init( void ) {
	cl_drawMinimap = Cvar_Get( "cl_drawMinimap", "0", CVAR_ARCHIVE_ND, "1: a minimap in place of the game's radar: the floor you're on, you, and who you see or sense" );
	cl_minimapSize = Cvar_Get( "cl_minimapSize", "120", CVAR_ARCHIVE_ND, "The minimap's side (of 640 by 480)" );
	cl_minimapRange = Cvar_Get( "cl_minimapRange", "1500", CVAR_ARCHIVE_ND, "How far the minimap shows round you, in map units (its side)" );
	cl_minimapRotate = Cvar_Get( "cl_minimapRotate", "0", CVAR_ARCHIVE_ND, "1: the minimap turns with you, ahead up; 0: north up" );
	cl_minimapX = Cvar_Get( "cl_minimapX", "-1", CVAR_ARCHIVE_ND, "The minimap's left edge; -1 at the top right" );
	cl_minimapY = Cvar_Get( "cl_minimapY", "160", CVAR_ARCHIVE_ND, "The minimap's top edge" );
	cl_minimapAlpha = Cvar_Get( "cl_minimapAlpha", "0.85", CVAR_ARCHIVE_ND, "The minimap's opacity, 0.2 to 1" );
}

static void MM_Box( float x, float y, float w, float h, const float *c ) {
	re->SetColor( c );
	re->DrawStretchPic( x, y, w, h, 0, 0, 0, 0, cls.whiteShader );
	re->SetColor( NULL );
}

static void MM_Line( float x0, float y0, float x1, float y1, float thick, const float *color ) {
	const float dx = x1 - x0, dy = y1 - y0, len = sqrtf( dx * dx + dy * dy );

	if ( len < 0.01f )
		return;
	re->SetColor( color );
	re->DrawRotatePic2( ( x0 + x1 ) * 0.5f, ( y0 + y1 ) * 0.5f, len, thick, 0, 0, 1, 1, RAD2DEG( atan2f( dy, dx ) ), cls.whiteShader );
	re->SetColor( NULL );
}

// someone in sight: nothing solid between your eye and their chest
static qboolean MM_InSight( const vec3_t eye, const vec3_t at ) {
	trace_t tr;
	vec3_t chest;

	VectorCopy( at, chest );
	chest[2] += 16.0f;
	CM_BoxTrace( &tr, eye, chest, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	return (qboolean)( tr.fraction >= 1.0f );
}

void CL_Minimap_Draw( void ) {
	static const float white[4] = { 1, 1, 1, 1 }, edge[4] = { 0.45f, 0.6f, 0.9f, 0.8f };
	const playerState_t *ps = &cl.snap.ps;
	const float wr = cls.widthRatioCoef > 0.0f ? cls.widthRatioCoef : 1.0f;
	float size, range, x, y, h, w, upp, rot, cs, sn, alpha;
	float back[4] = { 0.02f, 0.03f, 0.05f, 0.7f };
	holoMapView_t view;
	vec3_t eye;
	float feet;

	if ( !cl_drawMinimap || !cl_drawMinimap->integer || cls.state != CA_ACTIVE || !cl.snap.valid || !cl.mapname[0]
		|| ( Key_GetCatcher() & ( KEYCATCH_UI | KEYCATCH_CGAME ) ) )
		return;
	// a new map: its floor picked again; its name as the charts know it, "mp/ffa3"
	if ( mm.serverId != cl.serverId || !mm.map[0] ) {
		Q_strncpyz( mm.map, cl.mapname, sizeof( mm.map ) );
		if ( !Q_stricmpn( mm.map, "maps/", 5 ) )
			memmove( mm.map, mm.map + 5, strlen( mm.map + 5 ) + 1 );
		COM_StripExtension( mm.map, mm.map, sizeof( mm.map ) );
		mm.serverId = cl.serverId;
		mm.haveFloor = qfalse;
	}
	// the floor: kept till the feet are well above or below it (stairs climbed, not a jump)
	feet = ps->origin[2] - 24.0f;
	if ( !mm.haveFloor || ( ps->groundEntityNum != ENTITYNUM_NONE && fabsf( feet - mm.floorZ ) > MM_FLOOR_KEEP ) ) {
		mm.floorZ = feet;
		mm.haveFloor = qtrue;
	}

	size = Com_Clamp( 60.0f, 300.0f, cl_minimapSize->value );
	range = Com_Clamp( 300.0f, 16384.0f, cl_minimapRange->value );
	alpha = Com_Clamp( 0.2f, 1.0f, cl_minimapAlpha->value );
	h = size;
	w = size * wr;
	x = cl_minimapX->value < 0.0f ? SCREEN_WIDTH - w - 8.0f : cl_minimapX->value;
	y = cl_minimapY->value;
	upp = range / size;						// map units a (virtual) pixel, up and down
	rot = cl_minimapRotate->integer ? DEG2RAD( 90.0f - ps->viewangles[YAW] ) : 0.0f;
	cs = cosf( rot );
	sn = sinf( rot );
	back[3] *= alpha;

	const qboolean round = (qboolean)( cl_minimapRotate->integer != 0 );
	const int tiles = 28;

	// turning, it's round: drawn in squares laid along the map, each turned with it, those in the circle
	static struct { float mu, mv, tx, ty; } tile[28 * 28];
	int numTiles = 0;
	const float tw = w / tiles * 1.06f, th = h / tiles * 1.06f;

	for ( int i = 0; round && i < tiles; i++ ) {
		for ( int j = 0; j < tiles; j++ ) {
			const float mu = ( i + 0.5f ) / tiles - 0.5f, mv = ( j + 0.5f ) / tiles - 0.5f;
			const float su = mu * cs + mv * sn, sv = -mu * sn + mv * cs;

			if ( su * su + sv * sv > 0.25f )
				continue;
			tile[numTiles].mu = mu;
			tile[numTiles].mv = mv;
			tile[numTiles].tx = x + w * 0.5f + su * w;
			tile[numTiles].ty = y + h * 0.5f + sv * h;
			numTiles++;
		}
	}
	if ( !round ) {
		MM_Box( x, y, w, h, back );
	} else {
		re->SetColor( back );
		for ( int k = 0; k < numTiles; k++ )
			re->DrawRotatePic2( tile[k].tx, tile[k].ty, tw, th, 0, 0, 1, 1, RAD2DEG( -rot ), cls.whiteShader );
		re->SetColor( NULL );
	}
	// the map, cut at the floor: the square round you, turned when it turns
	if ( CL_HoloMap_WantLocal( mm.map, mm.floorZ + MM_ABOVE_FEET, &view ) && view.picture && view.span > 0.0f ) {
		const float cs0 = ( ps->origin[0] - view.originX ) / view.span;		// you, on the picture
		const float ct0 = ( view.originY - ps->origin[1] ) / view.span;
		const float half = range * 0.5f / view.span;
		float c[4] = { 1, 1, 1, alpha };

		re->SetColor( c );
		if ( !cl_minimapRotate->integer ) {
			re->DrawStretchPic( x, y, w, h, cs0 - half, ct0 - half, cs0 + half, ct0 + half, view.picture );
		} else {
			const float d = half / tiles * 1.06f;

			for ( int k = 0; k < numTiles; k++ ) {
				const float s = cs0 + tile[k].mu * half * 2.0f, t = ct0 + tile[k].mv * half * 2.0f;

				re->DrawRotatePic2( tile[k].tx, tile[k].ty, tw, th, s - d, t - d, s + d, t + d, RAD2DEG( -rot ), view.picture );
			}
		}
		re->SetColor( NULL );
	} else {
		const char *text = "charting the map...";

		CL_RpHooks_DrawText( x + 4, y + h * 0.5f - 4, text, white, CL_RpHooks_Font(), 0.45f );
	}

	// who you see or sense
	VectorCopy( ps->origin, eye );
	eye[2] += ps->viewheight;
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
		qboolean seen, sensed;
		vec3_t at;
		float dx, dy, sx, sy;
		float c[4];

		if ( es->number == ps->clientNum || ( es->eType != ET_PLAYER && es->eType != ET_NPC ) || ( es->eFlags & EF_DEAD ) )
			continue;
		if ( !RC_EntityOrigin( es->number, at ) )
			VectorCopy( es->pos.trBase, at );
		if ( Distance( at, ps->origin ) > MM_SEE_RANGE )
			continue;
		seen = (qboolean)( !( es->eFlags & EF_NODRAW ) && MM_InSight( eye, at ) );
		sensed = seen ? qfalse : CL_Aura_Senses( es );
		if ( !seen && !sensed )
			continue;
		dx = ( at[0] - ps->origin[0] ) / upp;
		dy = -( at[1] - ps->origin[1] ) / upp;
		// turned with the view: back to the screen's
		sx = dx * cs + dy * sn;
		sy = -dx * sn + dy * cs;
		if ( round ? sx * sx + sy * sy > ( size * 0.5f - 3 ) * ( size * 0.5f - 3 )
			: fabsf( sx ) > size * 0.5f - 2 || fabsf( sy ) > size * 0.5f - 2 )
			continue;
		if ( es->eType == ET_NPC )
			VectorSet( c, 1.0f, 0.85f, 0.25f );
		else
			VectorSet( c, 0.35f, 0.7f, 1.0f );
		c[3] = sensed ? 0.55f : 1.0f;
		// above or below you: a smaller dot
		{
			const float s = fabsf( at[2] - ps->origin[2] ) > 96.0f ? 3.0f : 4.0f;

			MM_Box( x + w * 0.5f + sx * wr - s * wr * 0.5f, y + h * 0.5f + sy - s * 0.5f, s * wr, s, c );
		}
	}

	// you: an arrow, where you look
	{
		const float a = cl_minimapRotate->integer ? DEG2RAD( -90.0f ) : DEG2RAD( -ps->viewangles[YAW] ), s = 6.0f;
		const float cx = x + w * 0.5f, cy = y + h * 0.5f;
		const float tx = cx + s * wr * cosf( a ), ty = cy + s * sinf( a );
		const float lx = cx + s * 0.7f * wr * cosf( a + 2.5f ), ly = cy + s * 0.7f * sinf( a + 2.5f );
		const float rx = cx + s * 0.7f * wr * cosf( a - 2.5f ), ry = cy + s * 0.7f * sinf( a - 2.5f );

		MM_Line( tx, ty, lx, ly, 1.5f, white );
		MM_Line( tx, ty, rx, ry, 1.5f, white );
		MM_Line( lx, ly, cx, cy, 1.5f, white );
		MM_Line( rx, ry, cx, cy, 1.5f, white );
	}
	// its frame, and north
	if ( !round ) {
		MM_Box( x, y, w, 1, edge );
		MM_Box( x, y + h - 1, w, 1, edge );
		MM_Box( x, y, 1, h, edge );
		MM_Box( x + w - 1, y, 1, h, edge );
	} else {
		const int steps = 48;

		for ( int k = 0; k < steps; k++ ) {
			const float a0 = k * 2.0f * M_PI / steps, a1 = ( k + 1 ) * 2.0f * M_PI / steps;

			MM_Line( x + w * 0.5f + cosf( a0 ) * w * 0.5f, y + h * 0.5f + sinf( a0 ) * h * 0.5f,
				x + w * 0.5f + cosf( a1 ) * w * 0.5f, y + h * 0.5f + sinf( a1 ) * h * 0.5f, 1.5f, edge );
		}
	}
	{
		// north on the picture is (0, -1); on the screen, turned back
		const float r = h * 0.5f - 7.0f;
		const float nx = x + w * 0.5f - sn * r * wr, ny = y + h * 0.5f - cs * r;
		const int font = CL_RpHooks_Font();

		CL_RpHooks_DrawText( nx - CL_RpHooks_TextWidth( "N", font, 0.6f ) * 0.5f, ny - 5, "N", white, font, 0.6f );
	}
}
