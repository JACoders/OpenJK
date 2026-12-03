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

// cl_saberlight.cpp -- each lightsaber blade lights what's around it in the blade's colour, the
// light pulsing as a light style does and following the blade along its length. Drawn here only,
// nothing is sent: every blade cgame draws is seen here, whoever holds it. The game's own steady
// light at the middle of a blade is left out while this one is on, and gives it its colour: the
// blade's, an RGB one too.
//
//	cg_saberlight		0 off (the default), 1 every blade, 2 only your own
//	cg_saberlightPulse	how the light pulses: base (the slow pulse, the default), or as the films' blades
//						flickered: ep1 to ep6 (slPulses). From a player's idea

#include "client.h"

#define SL_MAX_BLADES		32
#define SL_MAX_GAMELIGHTS	64
#define SL_MAX_LIGHTS		24		// of the renderer's 32, the rest left to the map and the effects
#define SL_STEP_MS			50
#define SL_STYLE			"tuvwxyzzzyxwvutsrqqrs"	// the pulse: a (dark) to z (full), one letter each step
#define SL_BRIGHT			1.0f	// as the game's own light
#define SL_SIZE				3.0f	// how far it reaches, times the game's own
#define SL_GAME_LIGHT_NEAR	2.0f	// the game's light this close to a blade's middle is the blade's

static cvar_t *cg_saberlight, *cg_saberlightPulse;

// how the light pulses: base's slow swell (SL_STYLE), or the films' blades as they were seen. Each is
// a steady level, a slow swell under it (depth, Hz) and a flicker over it (depth, its new value this
// often), every blade its own; the flicker runs smoothly from value to value, but for the originals'
// hard, fast one
typedef struct {
	const char	*name;
	const char	*title;
	qboolean	style;				// base's light style
	float		level;				// the light, at its brightest
	float		swell, swellHz;
	float		flicker;			// how deep, 0 none
	int			flickerMs;
	qboolean	hard;				// jumps, not glides
} slPulse_t;

static const slPulse_t slPulses[] = {
	{ "base", "the slow pulse",                          qtrue,  1.0f,  0.0f,  0.0f, 0.04f, 0,  qfalse },
	{ "ep1",  "Episode I: steady, a subtle flicker",     qfalse, 0.97f, 0.0f,  0.0f, 0.07f, 45, qfalse },
	{ "ep2",  "Episode II: a flicker barely seen",       qfalse, 0.98f, 0.0f,  0.0f, 0.03f, 60, qfalse },
	{ "ep3",  "Episode III: steady, no flicker",         qfalse, 1.0f,  0.0f,  0.0f, 0.0f,  0,  qfalse },
	{ "ep4",  "Episode IV: a fast, hard flicker",        qfalse, 1.0f,  0.0f,  0.0f, 0.3f,  35, qtrue },
	{ "ep5",  "Episode V: a fast flicker",               qfalse, 1.0f,  0.0f,  0.0f, 0.22f, 40, qtrue },
	{ "ep6",  "Episode VI: subtle, quicker than base",   qfalse, 1.0f,  0.08f, 4.0f, 0.06f, 50, qfalse },
};

typedef struct {
	vec3_t		base, dir;
	float		length;
	vec3_t		rgb;
} slBlade_t;

typedef struct {
	vec3_t		org;
	float		radius, r, g, b;
} slLight_t;

// the base game's blade colours, by their glow shader
static const struct {
	const char	*shader;
	float		rgb[3];
} slColours[] = {
	{ "gfx/effects/sabers/red_glow",	{ 1.0f, 0.2f, 0.2f } },
	{ "gfx/effects/sabers/orange_glow",	{ 1.0f, 0.5f, 0.1f } },
	{ "gfx/effects/sabers/yellow_glow",	{ 1.0f, 1.0f, 0.2f } },
	{ "gfx/effects/sabers/green_glow",	{ 0.2f, 1.0f, 0.2f } },
	{ "gfx/effects/sabers/blue_glow",	{ 0.2f, 0.4f, 1.0f } },
	{ "gfx/effects/sabers/purple_glow",	{ 0.9f, 0.2f, 1.0f } },
};

static struct {
	slBlade_t	blades[SL_MAX_BLADES];
	int			numBlades;
	slLight_t	game[SL_MAX_GAMELIGHTS];	// the game's lights, held until the scene is drawn
	int			numGame;
	qhandle_t	glow[ARRAY_LEN( slColours )];
	qhandle_t	rgbGlow;					// a blade of any colour, its colour the entity's
	qboolean	registered;
} sl;

void CL_SaberLight_Init( void ) {
	cg_saberlight = Cvar_Get( "cg_saberlight", "0", CVAR_ARCHIVE_ND, "Lightsabers light what's around them, pulsing: 0 off, 1 every blade, 2 only your own" );
	cg_saberlightPulse = Cvar_Get( "cg_saberlightPulse", "base", CVAR_ARCHIVE_ND, "How the saber light pulses: base (the slow pulse), or as the films' blades flickered: "
		"ep1 (steady, subtle flicker), ep2 (barely seen), ep3 (none), ep4 (fast, hard), ep5 (fast), ep6 (subtle, quicker)" );
}

void CL_SaberLight_Shutdown( void ) {
}

// the shaders' handles are the renderer's: looked up again once it's started anew
void CL_SaberLight_RendererRestarted( void ) {
	sl.registered = qfalse;
	sl.numBlades = sl.numGame = 0;
}

static qboolean SL_On( void ) {
	return (qboolean)( cg_saberlight && cg_saberlight->integer > 0 && cls.state == CA_ACTIVE );
}

// a blade's colour, when the game gives it no light of its own: an RGB blade's tint, else its glow's
static void SL_BladeColour( const refEntity_t *ent, vec3_t rgb ) {
	const byte *c = ent->shaderRGBA;

	if ( !sl.registered ) {
		for ( size_t i = 0; i < ARRAY_LEN( slColours ); i++ )
			sl.glow[i] = re->RegisterShader( slColours[i].shader );
		sl.rgbGlow = re->RegisterShader( "gfx/effects/sabers/rgb_glow" );
		sl.registered = qtrue;
	}
	if ( ( ent->customShader && ent->customShader == sl.rgbGlow )
		|| ( ( c[0] || c[1] || c[2] ) && !( c[0] == 255 && c[1] == 255 && c[2] == 255 ) ) ) {
		VectorSet( rgb, c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f );
		return;
	}
	for ( size_t i = 0; i < ARRAY_LEN( slColours ); i++ ) {
		if ( ent->customShader && ent->customShader == sl.glow[i] ) {
			VectorCopy( slColours[i].rgb, rgb );
			return;
		}
	}
	VectorSet( rgb, 1.0f, 1.0f, 1.0f );
}

// an entity on its way to the renderer: a blade's noted, to light around it
void CL_SaberLight_Entity( const refEntity_t *ent ) {
	slBlade_t *b;

	if ( ent->reType != RT_SABER_GLOW || !SL_On() || sl.numBlades >= SL_MAX_BLADES || ent->saberLength < 1.0f )
		return;
	// only your own: the blade nearer you than anyone else
	if ( cg_saberlight->integer == 2 && CL_ShaderManager_NearestPlayer( ent->origin ) != clc.clientNum )
		return;
	b = &sl.blades[sl.numBlades++];
	VectorCopy( ent->origin, b->base );
	VectorCopy( ent->axis[0], b->dir );
	VectorNormalize( b->dir );
	b->length = ent->saberLength;
	SL_BladeColour( ent, b->rgb );
}

// a light cgame adds: held until the scene's drawn, so the one it gives a blade can be left out.
// qtrue if it's held
qboolean CL_SaberLight_GameLight( const vec3_t org, float radius, float r, float g, float b ) {
	slLight_t *l;

	if ( !SL_On() )
		return qfalse;
	if ( sl.numGame >= SL_MAX_GAMELIGHTS )
		return qfalse;
	l = &sl.game[sl.numGame++];
	VectorCopy( org, l->org );
	l->radius = radius;
	l->r = r;
	l->g = g;
	l->b = b;
	return qtrue;
}

void CL_SaberLight_ClearScene( void ) {
	sl.numBlades = sl.numGame = 0;
}

// the pulse now, 0 dark .. 1 full: the style's letters run smoothly into each other
static float SL_Pulse( int phase ) {
	const char *style = SL_STYLE;
	const int len = (int)strlen( style );
	float pos, frac, a, b;
	int i;

	pos = ( Q_max( 0, cls.realtime ) / (float)SL_STEP_MS ) + phase;
	i = (int)pos;
	frac = pos - i;
	a = Com_Clamp( 0.0f, 1.0f, ( tolower( style[i % len] ) - 'a' ) / (float)( 'z' - 'a' ) );
	b = Com_Clamp( 0.0f, 1.0f, ( tolower( style[( i + 1 ) % len] ) - 'a' ) / (float)( 'z' - 'a' ) );
	return a + ( b - a ) * frac;
}

// a blade's noise at a step: 0 .. 1, the same for the same blade and step
static float SL_Noise( int blade, int step ) {
	unsigned int h = (unsigned int)step * 374761393u + (unsigned int)blade * 668265263u;

	h = ( h ^ ( h >> 13 ) ) * 1274126177u;
	return ( ( h ^ ( h >> 16 ) ) & 0xffff ) / 65535.0f;
}

static const slPulse_t *SL_PulseStyle( void ) {
	const char *want = cg_saberlightPulse ? cg_saberlightPulse->string : "";

	for ( int i = 0; i < (int)ARRAY_LEN( slPulses ); i++ ) {
		// ep4, or 4, or episode4
		if ( !Q_stricmp( want, slPulses[i].name ) || ( i && atoi( want ) == i && Q_isanumber( want ) )
			|| ( i && !Q_stricmpn( want, "episode", 7 ) && atoi( want + 7 ) == i ) )
			return &slPulses[i];
	}
	return &slPulses[0];
}

// a blade's light now, 0 dark .. 1 full, as the pulse style has it
static float SL_Light( int blade ) {
	const slPulse_t *p = SL_PulseStyle();
	const float t = Q_max( 0, cls.realtime ) * 0.001f;
	float light = p->style ? SL_Pulse( blade * 7 ) : p->level;

	if ( p->swell > 0.0f )
		light -= p->swell * 0.5f * ( 1.0f + sinf( ( t * p->swellHz + blade * 0.37f ) * 2.0f * M_PI ) );
	if ( p->flicker > 0.0f ) {
		float n;

		if ( p->flickerMs <= 0 ) {
			// base: a little every frame, as it was
			n = Q_flrand( 0.0f, 1.0f );
		} else {
			const float pos = Q_max( 0, cls.realtime ) / (float)p->flickerMs;
			const int step = (int)pos;
			const float a = SL_Noise( blade, step ), b = SL_Noise( blade, step + 1 );

			n = p->hard ? a : a + ( b - a ) * ( pos - step );
		}
		light *= 1.0f - p->flicker + p->flicker * n;
	}
	return Com_Clamp( 0.0f, 1.0f, light );
}

// before the scene's drawn: the game's lights but a blade's, then each blade's own along it
void CL_SaberLight_RenderScene( void ) {
	int budget = SL_MAX_LIGHTS, perBlade;

	if ( !sl.numGame && !sl.numBlades )
		return;
	for ( int i = 0; i < sl.numGame; i++ ) {
		const slLight_t *l = &sl.game[i];
		qboolean blades = qfalse;

		// the blade's own: left out, its colour the blade's
		for ( int j = 0; j < sl.numBlades; j++ ) {
			vec3_t mid;

			VectorMA( sl.blades[j].base, sl.blades[j].length * 0.5f, sl.blades[j].dir, mid );
			if ( Distance( mid, l->org ) < SL_GAME_LIGHT_NEAR ) {
				VectorSet( sl.blades[j].rgb, l->r, l->g, l->b );
				blades = qtrue;
			}
		}
		if ( !blades )
			re->AddLightToScene( l->org, l->radius, l->r, l->g, l->b );
	}
	// more lights to a blade while there are few blades, one each when there are many
	perBlade = sl.numBlades ? Com_Clampi( 1, 3, budget / sl.numBlades ) : 1;
	for ( int j = 0; j < sl.numBlades && budget > 0; j++ ) {
		const slBlade_t *bl = &sl.blades[j];
		const int n = Q_min( budget, bl->length > 40.0f ? perBlade : bl->length > 16.0f ? Q_min( 2, perBlade ) : 1 );
		// the blades out of step with each other, each flickering as its pulse style has it
		const float pulse = SL_Light( j );
		const float bright = SL_BRIGHT * pulse * ( n > 1 ? 1.4f / n : 1.0f );
		const float radius = bl->length * 1.4f * SL_SIZE * ( n > 1 ? 0.8f : 1.0f );

		for ( int i = 0; i < n; i++ ) {
			vec3_t at;

			VectorMA( bl->base, bl->length * ( i + 0.5f ) / n, bl->dir, at );
			re->AddLightToScene( at, radius, bl->rgb[0] * bright, bl->rgb[1] * bright, bl->rgb[2] * bright );
		}
		budget -= n;
	}
	sl.numBlades = sl.numGame = 0;
}
