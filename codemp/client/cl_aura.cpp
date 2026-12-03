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

// cl_aura.cpp -- Force Sense's auras, as in KOTOR, in place of the game's shell (powerups/sightshell)
//
// While your Sense is on, each being around you shows an aura in the colour of their character's
// alignment (the Traits page: Light Side blue, Neutral white, Dark Side red), and a light around it
// as big as their RPMod level (worked out by C1B3R from their class and XP: rpmodlevels.py), the
// same whatever your Sense level:
//
//   Sense 1-2      an energy cloud drifting round them, and the light
//   Sense 3        their body's outline, and the light
//   Sense 4-5      the outline, and the Force's energy flowing through them in lines (brighter at 5)
//
// From Sense 2 they're sensed through walls, as the shell was. C1B3R's /v2/aura says each player's
// alignment and level (asked while Sense is on, and again when a character changes: cmd:char), and
// your own Sense level as RPMod's account has it (the game's snapshot can't tell 3, 4 and 5 apart; the
// snapshot wins when the two disagree: a level dialled down in game isn't on the account). Those it doesn't
// know are Neutral at level 1. NPCs go by their team, as the crosshair colours them: enemies (red) the
// Dark Side, allies (green) the Light Side, those of no team (yellow) Neutral; level 1. Droids (R2
// units, protocol droids) and vehicles have none, but an animal ridden (VH_ANIMAL).
//
// The outline is a shader of the client's own (re.ext.MakeShader), a body pushed out a little and
// drawn from behind; renderers without it (rend2) tint the old shell instead. cl_senseAura 0 keeps
// the game's shell. /aura self shows your own on you (third person), as others sense it.

#include <map>
#include <string>
#include <vector>
#include "client.h"
#include "qcommon/cm_public.h"
#include "cl_presence.h"
#include "cl_rpcinematic.h"

#define AU_ASK_MS		15000		// asked again this often while Sense is on
#define AU_RETRY_MS		30000		// C1B3R didn't answer: asked again after this
#define AU_NEAR			64.0f		// a body this near a player or NPC is theirs
#define AU_MAX_BODIES	64
#define AU_PUFFS		9			// the cloud's
#define AU_LINGER_MS	1000		// after Sense goes off, the game still draws for it a moment (an older snapshot)

typedef enum { AU_LIGHT, AU_NEUTRAL, AU_DARK, AU_NUM_ALIGNS } auAlign_t;

static const struct {
	const char	*key;
	float		color[3];
} auAligns[AU_NUM_ALIGNS] = {
	{ "light",		{ 0.35f, 0.6f, 1.0f } },
	{ "neutral",	{ 0.9f, 0.9f, 0.95f } },
	{ "dark",		{ 1.0f, 0.2f, 0.15f } },
};

typedef enum { AU_COLOR_OWN, AU_COLOR_RGB, AU_COLOR_OFF } auColor_t;

typedef struct {
	qboolean	known;
	auAlign_t	align;
	int			level;
	auColor_t	color;					// the alignment's own, one of their own, or none (a droid)
	float		rgb[3];
	int			trick;					// their Mind Trick level, RPMod's: a Sense below it doesn't find them; 0 not known
} auBeing_t;

static struct {
	auBeing_t	clients[MAX_CLIENTS];
	auBeing_t	me;						// yours, as others sense you
	int			sense;					// your Sense level, RPMod's; 0 not known

	// the asking
	char		session[64];
	int			speaks;
	int			nextAsk;
	qboolean	wanted;					// a character changed: asked at once

	// this frame's: whose aura is drawn already
	int			drawn[AU_MAX_BODIES];
	int			numDrawn;

	// the self look: your own, on you; and what /aura self <sense> <level> <alignment> tries
	qboolean	self;
	int			selfSense, selfLevel;
	int			selfAlign;				// -1 your own

	qhandle_t	shell, outline, flow, cloud, halo;
	qhandle_t	outlineFlat, flowFlat, outlineDarkFlat, flowDarkFlat;	// without the push along the normals
	qhandle_t	outlineSight, outlineSightFlat;	// Force Sight's: its colour laid over what's behind, not added to it
	qhandle_t	sightGlow[2];					// and its soft glow: wider and fainter, twice
	qhandle_t	outlineDark, flowDark, cloudDark, haloDark;
	qboolean	shadersAsked;
	int			senseUntil;
	vec3_t		camera;					// where the last main view was seen from
	qboolean	cameraKnown;
	qboolean	viewDone;				// this frame's main view seen
	int			debug;					// /aura debug: the next frame's bodies printed (2: printing now)
	int			visionUntil;			// Force Sight colours its glow by the auras: C1B3R asked till then				// Sense on, or just gone off: what the game draws for it is undone till then
} au;

// each body's tint as the game draws it without Sense (by entity number), put back over Sense's yellow
typedef struct {
	qboolean	known;
	const void	*ghoul2;				// the model it's of
	byte		rgba[4];
	int			renderfx;				// RF_MINLIGHT, RF_RGB_TINT as they were
} auTint_t;
static auTint_t auTints[MAX_GENTITIES];

static httpRequest_t auHttp;
static cvar_t *cl_senseAura;

/*
===============================================================================

C1B3R's word: alignments and levels

===============================================================================
*/

static auAlign_t AU_AlignOf( const char *s ) {
	for ( int i = 0; i < AU_NUM_ALIGNS; i++ ) {
		if ( !Q_stricmp( s, auAligns[i].key ) )
			return (auAlign_t)i;
	}
	return AU_NEUTRAL;
}

// an aura's colour as C1B3R says it: "r g b", off, or "" the alignment's own
static void AU_ReadColor( auBeing_t *b, const char *s ) {
	int r, g, bl;

	b->color = AU_COLOR_OWN;
	if ( !s )
		return;
	if ( !Q_stricmp( s, "off" ) ) {
		b->color = AU_COLOR_OFF;
	} else if ( sscanf( s, "%i %i %i", &r, &g, &bl ) == 3 ) {
		b->color = AU_COLOR_RGB;
		VectorSet( b->rgb, Com_Clampi( 0, 255, r ) / 255.0f, Com_Clampi( 0, 255, g ) / 255.0f, Com_Clampi( 0, 255, bl ) / 255.0f );
	}
}

// ok, me <sense> <alignment> <level> <colour>, then aura <client> <alignment> <level> <colour> <mind trick>
static void AU_Read( const char *answer ) {
	std::string all( answer );
	size_t at = 0;

	for ( int i = 0; i < MAX_CLIENTS; i++ )
		au.clients[i].known = qfalse;
	while ( at < all.size() ) {
		size_t end = all.find( '\n', at );
		std::string line;
		char *f[6] = { NULL };
		int n = 0;

		if ( end == std::string::npos )
			end = all.size();
		line = all.substr( at, end - at );
		at = end + 1;
		std::vector<char> buf( line.begin(), line.end() );
		buf.push_back( '\0' );
		for ( char *p = buf.data(); p && n < 6; n++ ) {
			f[n] = p;
			p = strchr( p, '\t' );
			if ( p )
				*p++ = '\0';
		}
		if ( !strcmp( f[0], "me" ) ) {
			au.sense = n > 1 ? atoi( f[1] ) : 0;
			au.me.known = qtrue;
			au.me.align = AU_AlignOf( n > 2 ? f[2] : "" );
			au.me.level = n > 3 ? Com_Clampi( 1, 99, atoi( f[3] ) ) : 1;
			AU_ReadColor( &au.me, n > 4 ? f[4] : NULL );
		} else if ( !strcmp( f[0], "aura" ) && n >= 4 ) {
			const int c = atoi( f[1] );

			if ( c >= 0 && c < MAX_CLIENTS ) {
				au.clients[c].known = qtrue;
				au.clients[c].align = AU_AlignOf( f[2] );
				au.clients[c].level = Com_Clampi( 1, 99, atoi( f[3] ) );
				AU_ReadColor( &au.clients[c], n > 4 ? f[4] : NULL );
				au.clients[c].trick = n > 5 ? Com_Clampi( 0, 9, atoi( f[5] ) ) : 0;
			}
		}
	}
}

// your forcepowers' Sense: "<rank>-<side>-<a digit a power>", Sense the 15th; RPMod keeps it as your
// Sense is now, dialled up or down; -1 not there
static int AU_ForcepowersSense( void ) {
	const char *fp = Cvar_VariableString( "forcepowers" ), *digits = strrchr( fp, '-' );

	if ( !digits || strlen( digits ) <= 15 || digits[15] < '0' || digits[15] > '9' )
		return -1;
	return digits[15] - '0';
}

// your Sense level now: your forcepowers' (RPMod keeps it as your Sense is). Without it: the game's
// snapshot sends it in 2 bits, 0 to 3, so RPMod's 4 and 5 can't come through as they are (cut to 3,
// or to their low bits); RPMod's account (C1B3R's me line) has your character's, but not a level
// dialled down in game: it's taken only while the snapshot's fits it
static int AU_SenseLevel( void ) {
	const int v = cl.snap.ps.fd.forcePowerLevel[FP_SEE] & 3, r = au.sense, fp = AU_ForcepowersSense();

	if ( fp > 0 )
		return Com_Clampi( 1, 5, fp );

	if ( r >= 4 && ( v == 3 || v == ( r & 3 ) ) )
		return r;
	if ( r >= 4 && v == 0 )
		return 4;
	return Com_Clampi( 1, 3, v );
}

// your Sense level, on or not, 0 none (AU_SenseLevel is at least 1, for auras): for telepathy's reach
int CL_Aura_SenseLevel( void ) {
	const int fp = AU_ForcepowersSense();

	if ( cls.state != CA_ACTIVE || fp == 0 )
		return 0;
	if ( fp < 0 && !cl.snap.ps.fd.forcePowerLevel[FP_SEE] && au.sense <= 0 )
		return 0;
	return AU_SenseLevel();
}

// your Sense on now: its level; 0 off
static int AU_SenseOn( void ) {
	if ( cls.state != CA_ACTIVE || !( cl.snap.ps.fd.forcePowersActive & ( 1 << FP_SEE ) ) )
		return 0;
	return AU_SenseLevel();
}

static void AU_Ask( void ) {
	const char *session = CL_Presence_Session();
	std::string body = "{\"session\":";

	if ( HTTP_Poll( &auHttp ) ) {
		if ( auHttp.status == 200 ) {
			AU_Read( auHttp.answer );
		} else {
			au.nextAsk = cls.realtime + AU_RETRY_MS;
		}
	}
	if ( !session ) {
		au.session[0] = '\0';
		au.sense = 0;
		au.me.known = qfalse;
		for ( int i = 0; i < MAX_CLIENTS; i++ )
			au.clients[i].known = qfalse;
		return;
	}
	if ( strcmp( session, au.session ) || au.speaks != CL_Presence_Speaks() ) {
		Q_strncpyz( au.session, session, sizeof( au.session ) );
		au.speaks = CL_Presence_Speaks();
		au.wanted = qtrue;
	}
	// only while it's seen: Sense on, your own shown, or Force Sight colouring beings by theirs
	if ( ( !AU_SenseOn() && !au.self && cls.realtime >= au.visionUntil ) || auHttp.state == HTTP_BUSY || ( !au.wanted && cls.realtime < au.nextAsk ) )
		return;
	CL_Presence_Json( body, session );
	body += "}";
	if ( CL_Presence_Post( &auHttp, "/v2/aura", body ) ) {
		au.wanted = qfalse;
		au.nextAsk = cls.realtime + AU_ASK_MS;
	}
}

// cmd:char/<client>/<version>: a character changed (its alignment may have)
void CL_Aura_CharHook( char **argv, int argc ) {
	au.wanted = qtrue;
}

/*
===============================================================================

Drawing

===============================================================================
*/

// Force Sight's outline: its colour over what's behind it (added, it goes white over Sight's bright edges)
static const char *auOutlineSightText =
	"rpmod/auraOutlineSight\n"
	"{\n"
	"\tdeformVertexes wave 100 sin 1.4 0 0 0\n"
	"\tcull back\n"
	"\t{\n"
	"\t\tmap $whiteimage\n"
	"\t\tblendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA\n"
	"\t\trgbGen entity\n"
	"\t\talphaGen entity\n"
	"\t}\n"
	"}\n";

// Force Sight's soft glow round the outline: the body pushed further out, faint, twice
static const char *auSightGlowTexts[2] = {
	"rpmod/auraSightGlow1\n{\n\tdeformVertexes wave 100 sin 3.2 0 0 0\n\tcull back\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA\n\t\trgbGen entity\n\t\talphaGen entity\n\t}\n}\n",
	"rpmod/auraSightGlow2\n{\n\tdeformVertexes wave 100 sin 5.2 0 0 0\n\tcull back\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA\n\t\trgbGen entity\n\t\talphaGen entity\n\t}\n}\n",
};

static const char *auOutlineText =
	"rpmod/auraOutline\n"
	"{\n"
	"\tdeformVertexes wave 100 sin 1.4 0 0 0\n"
	"\tcull back\n"
	"\t{\n"
	"\t\tmap $whiteimage\n"
	"\t\tblendFunc GL_ONE GL_ONE\n"
	"\t\trgbGen entity\n"
	"\t\tglow\n"
	"\t}\n"
	"}\n";

// a dark aura (black, a deep colour) darkens what's behind it, tinted, as no light can: its own shaders,
// each taking away the colour it's given (1 less the aura's)
static const char *auDarkTexts[] = {
	"rpmod/auraOutlineDark\n{\n\tdeformVertexes wave 100 sin 2.2 0 0 0\n\tcull back\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_ZERO GL_ONE_MINUS_SRC_COLOR\n\t\trgbGen entity\n\t}\n}\n",
	"rpmod/auraFlowDark\n{\n\tdeformVertexes wave 100 sin 0.25 0 0 0\n"
	"\t{\n\t\tmap gfx/effects/caustic1\n\t\tblendFunc GL_ZERO GL_ONE_MINUS_SRC_COLOR\n\t\trgbGen entity\n\t\ttcMod scale 1.5 3\n\t\ttcMod scroll 0.05 -0.9\n\t}\n}\n",
	"rpmod/auraCloudDark\n{\n\tcull twosided\n"
	"\t{\n\t\tmap gfx/effects/wcloud\n\t\tblendFunc GL_ZERO GL_ONE_MINUS_SRC_COLOR\n\t\trgbGen vertex\n\t}\n}\n",
	"rpmod/auraHaloDark\n{\n\tcull twosided\n"
	"\t{\n\t\tmap gfx/effects/whiteglow\n\t\tblendFunc GL_ZERO GL_ONE_MINUS_SRC_COLOR\n\t\trgbGen vertex\n\t}\n}\n",
};

// Sense 4-5: the Force's energy in lines flowing along the body, just over its skin
static const char *auFlowText =
	"rpmod/auraFlow\n"
	"{\n"
	"\tdeformVertexes wave 100 sin 0.25 0 0 0\n"
	"\t{\n"
	"\t\tmap gfx/effects/caustic1\n"
	"\t\tblendFunc GL_ONE GL_ONE\n"
	"\t\trgbGen entity\n"
	"\t\ttcMod scale 1.5 3\n"
	"\t\ttcMod scroll 0.05 -0.9\n"
	"\t}\n"
	"\t{\n"
	"\t\tmap gfx/effects/caustic1\n"
	"\t\tblendFunc GL_ONE GL_ONE\n"
	"\t\trgbGen entity\n"
	"\t\ttcMod scale 2.5 1.5\n"
	"\t\ttcMod scroll -0.2 0.5\n"
	"\t}\n"
	"}\n";

// a shader's text again, named name+"Flat" and without its deformVertexes: for models with no normals,
// where Vulkan's model buffers (r_vbo_models) push along them on the card and lose the model
static qhandle_t AU_MakeFlat( const char *text ) {
	std::string s = text;
	const size_t nameEnd = s.find( '\n' ), deform = s.find( "\tdeformVertexes" );

	if ( nameEnd == std::string::npos )
		return 0;
	if ( deform != std::string::npos )
		s.erase( deform, s.find( '\n', deform ) - deform + 1 );
	s.insert( nameEnd, "Flat" );
	re->ext.MakeShader( s.c_str() );
	return re->RegisterShader( s.substr( 0, nameEnd + 4 ).c_str() );
}

static void AU_Shaders( void ) {
	if ( au.shadersAsked )
		return;
	au.shadersAsked = qtrue;
	au.shell = re->RegisterShader( "powerups/sightshell" );
	au.cloud = re->RegisterShader( "gfx/effects/Wcloud" );
	au.halo = re->RegisterShader( "gfx/effects/whiteGlow" );
	if ( re->ext.MakeShader ) {
		re->ext.MakeShader( auOutlineText );
		re->ext.MakeShader( auFlowText );
		au.outline = re->RegisterShader( "rpmod/auraOutline" );
		au.flow = re->RegisterShader( "rpmod/auraFlow" );
		for ( int i = 0; i < (int)ARRAY_LEN( auDarkTexts ); i++ )
			re->ext.MakeShader( auDarkTexts[i] );
		au.outlineDark = re->RegisterShader( "rpmod/auraOutlineDark" );
		au.flowDark = re->RegisterShader( "rpmod/auraFlowDark" );
		au.cloudDark = re->RegisterShader( "rpmod/auraCloudDark" );
		au.haloDark = re->RegisterShader( "rpmod/auraHaloDark" );
		au.outlineFlat = AU_MakeFlat( auOutlineText );
		re->ext.MakeShader( auOutlineSightText );
		au.outlineSight = re->RegisterShader( "rpmod/auraOutlineSight" );
		au.outlineSightFlat = AU_MakeFlat( auOutlineSightText );
		for ( int i = 0; i < 2; i++ ) {
			re->ext.MakeShader( auSightGlowTexts[i] );
			au.sightGlow[i] = re->RegisterShader( i ? "rpmod/auraSightGlow2" : "rpmod/auraSightGlow1" );
		}
		au.flowFlat = AU_MakeFlat( auFlowText );
		au.outlineDarkFlat = AU_MakeFlat( auDarkTexts[0] );
		au.flowDarkFlat = AU_MakeFlat( auDarkTexts[1] );
	}
}

// the renderer starting again: its shaders anew
void CL_Aura_RendererRestart( void ) {
	au.shadersAsked = qfalse;
	au.shell = au.outline = au.flow = au.cloud = au.halo = 0;
	au.outlineDark = au.flowDark = au.cloudDark = au.haloDark = 0;
	au.outlineFlat = au.flowFlat = au.outlineDarkFlat = au.flowDarkFlat = 0;
}

// the colour an aura's part is given: its own, scaled; a dark one's (dark shaders take it away) 1 less it
static qboolean auShadow;
static qboolean auSight;		// drawn for Force Sight: no light thrown round (its world is dark, the light floods it white), a softer outline

static void AU_Color( byte out[4], const float c[3], float scale ) {
	for ( int i = 0; i < 3; i++ )
		out[i] = (byte)Com_Clampi( 0, 255, (int)( ( auShadow ? 1.0f - c[i] : c[i] ) * scale * 255.0f ) );
	out[3] = 255;
}

// whether an aura's colour suits the alignment (C1B3R's aura_fits): the Light Side bright colours but
// red, Neutral white or very faint ones, the Dark Side dark ones, red, black
qboolean CL_Aura_Fits( const char *alignment, int r, int g, int b ) {
	const int top = Q_max( r, Q_max( g, b ) ), low = Q_min( r, Q_min( g, b ) );
	const float value = top / 255.0f, sat = top ? (float)( top - low ) / top : 0.0f;
	float hue = 0.0f;
	qboolean red;

	if ( top != low ) {
		if ( top == r )
			hue = fmodf( 60.0f * ( g - b ) / ( top - low ) + 360.0f, 360.0f );
		else if ( top == g )
			hue = 60.0f * ( b - r ) / ( top - low ) + 120.0f;
		else
			hue = 60.0f * ( r - g ) / ( top - low ) + 240.0f;
	}
	red = (qboolean)( sat >= 0.35f && ( hue <= 25.0f || hue >= 335.0f ) );
	if ( !Q_stricmp( alignment, "light" ) )
		return (qboolean)( value >= 0.6f && !red );
	if ( !Q_stricmp( alignment, "dark" ) )
		return (qboolean)( value <= 0.5f || red );
	return (qboolean)( value >= 0.6f && sat <= 0.2f );
}

// an alignment's own aura colour, 0-1
void CL_Aura_OwnColor( const char *alignment, float rgb[3] ) {
	VectorCopy( auAligns[AU_AlignOf( alignment )].color, rgb );
}

// an NPC's aura, as the crosshair colours it: on no team (yellow) Neutral, on the players' team (green)
// the Light Side, any other team (red) the Dark Side; the alignment's own colour, level 1. Droids (R2
// units, protocol droids) and vehicles (speeders, fighters, walkers) have none; an animal ridden
// (VH_ANIMAL, a tauntaun) is a being, and has its own
static qboolean AU_RiddenAnimal( const entityState_t *es ) {
	const char *model;

	if ( es->modelindex <= 0 || es->modelindex >= MAX_MODELS )
		return qfalse;
	// vehicles send their .veh name as their model
	model = cl.gameState.stringData + cl.gameState.stringOffsets[CS_MODELS + es->modelindex];
	return (qboolean)( model[0] == '$' && !Q_stricmp( CL_VehicleType( model + 1 ), "VH_ANIMAL" ) );
}

static auBeing_t AU_NpcBeing( int num ) {
	auBeing_t b = { qtrue, AU_NEUTRAL, 1 };

	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];

		if ( es->number != num )
			continue;
		if ( es->eType != ET_NPC )
			break;
		if ( es->NPC_class == CLASS_R2D2 || es->NPC_class == CLASS_PROTOCOL || ( es->NPC_class == CLASS_VEHICLE && !AU_RiddenAnimal( es ) ) )
			b.color = AU_COLOR_OFF;
		else if ( es->teamowner )
			b.align = es->teamowner == NPCTEAM_PLAYER ? AU_LIGHT : AU_DARK;
		break;
	}
	return b;
}

// whoever it is: a player C1B3R knows, a player it doesn't (Neutral), an NPC by its team
static auBeing_t AU_BeingOf( int who ) {
	if ( who >= MAX_CLIENTS )
		return AU_NpcBeing( who );
	return au.clients[who].known ? au.clients[who] : auBeing_t{ qtrue, AU_NEUTRAL, 1 };
}

// an entity in this snapshot, NULL not there
static const entityState_t *AU_State( int num ) {
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];

		if ( es->number == num )
			return es;
	}
	return NULL;
}

// they're mind tricking you: your client number in their tricked bits, as the server sends them (the
// game hides them by these, as the cgame's CG_IsMindTricked)
static qboolean AU_TricksMe( const entityState_t *es ) {
	const int me = cl.snap.ps.clientNum;
	int bits;

	if ( !es || es->number >= MAX_CLIENTS || me < 0 || me >= MAX_CLIENTS )
		return qfalse;
	bits = me < 16 ? es->trickedentindex : me < 32 ? es->trickedentindex2 : me < 48 ? es->trickedentindex3 : es->trickedentindex4;
	return (qboolean)( ( bits >> ( me & 15 ) ) & 1 );
}

// their Mind Trick hides them from you, aura and all: a Sense on below its level (Sense 1 finds Mind
// Trick 1, 2 finds 2... 5 finds 5). A level C1B3R doesn't know: hidden, as the server has you tricked
static qboolean AU_Hidden( const entityState_t *es ) {
	const int sense = AU_SenseOn();
	int trick;

	if ( !AU_TricksMe( es ) )
		return qfalse;
	trick = au.clients[es->number].known ? au.clients[es->number].trick : 0;
	return (qboolean)( !sense || !trick || sense < trick );
}

#define AU_OUTLINE_BEHIND	8.0f	// the outline's copy this far behind the body, as seen

// the outline's copy of a body moved back from the camera and grown to match, so on screen it's where
// the body is but a little behind it all over: wherever the body is there it hides it (the eyes, a
// mouth, a hood's or beard's layers pushed out through the face), and only its rim, past the body's
// edges, is seen
// a model whose vertices have no normals (all zero: some Blender exports): the outline's push along them
// does nothing there, so its rim is made of copies nudged round the body instead. Looked at once a model, in its first LOD
static qboolean AU_FlatNormals( const refEntity_t *body ) {
	static std::map<std::string, qboolean> known;
	CGhoul2Info_v &g2 = *(CGhoul2Info_v *)body->ghoul2;
	const char *name;
	qboolean flat = qfalse;
	byte *buf = NULL;
	int len;

	if ( !re->G2API_HaveWeGhoul2Models( g2 ) || !( name = re->G2API_GetModelName( g2, 0 ) ) || !name[0] )
		return qfalse;
	std::map<std::string, qboolean>::const_iterator it = known.find( name );
	if ( it != known.end() )
		return it->second;
	// the model as the renderer has it (a pure server may not let the file be read again)
	if ( re->ext.ModelFlatNormals ) {
		flat = re->ext.ModelFlatNormals( name );
		Com_DPrintf( "Aura: %s %s\n", name, flat ? "has no normals: its outline is made of nudged copies instead" : "has its normals" );
		known[name] = flat;
		return flat;
	}
	len = FS_ReadFile( name, (void **)&buf );
	if ( len > 168 && buf ) {
		int numLODs, ofsLODs, numSurfaces, seen = 0, zero = 0;

		memcpy( &numLODs, buf + 144, 4 );
		memcpy( &ofsLODs, buf + 148, 4 );
		memcpy( &numSurfaces, buf + 152, 4 );
		if ( numLODs > 0 && ofsLODs > 0 && ofsLODs + 4 + numSurfaces * 4 <= len ) {
			const int table = ofsLODs + 4;

			for ( int s = 0; s < numSurfaces && seen < 4096; s++ ) {
				int ofs, numVerts, ofsVerts;

				memcpy( &ofs, buf + table + s * 4, 4 );
				if ( table + ofs + 40 > len )
					break;
				memcpy( &numVerts, buf + table + ofs + 12, 4 );
				memcpy( &ofsVerts, buf + table + ofs + 16, 4 );
				for ( int v = 0; v < numVerts && seen < 4096; v++ ) {
					const int at = table + ofs + ofsVerts + v * 32;
					float n[3];

					if ( at + 12 > len )
						break;
					memcpy( n, buf + at, 12 );
					seen++;
					if ( fabsf( n[0] ) + fabsf( n[1] ) + fabsf( n[2] ) < 0.01f )
						zero++;
				}
			}
		}
		flat = (qboolean)( seen > 0 && zero * 10 >= seen * 9 );
	}
	if ( buf )
		FS_FreeFile( buf );
	if ( flat )
		Com_DPrintf( "Aura: %s has no normals: its outline is made of nudged copies instead\n", name );
	known[name] = flat;
	return flat;
}

qboolean CL_Aura_FlatNormals( const refEntity_t *body ) {
	return body && body->ghoul2 ? AU_FlatNormals( body ) : qfalse;
}

// a body drawn: its being's aura colour, for Force Sight's glow (C1B3R asked for them meanwhile); dark
// one too dark to glow; qfalse for none (a droid, a body nobody's)
qboolean CL_Aura_BodyColor( const refEntity_t *ent, float rgb[3], qboolean *dark ) {
	int who;
	auBeing_t b;
	const float *c;

	au.visionUntil = cls.realtime + 2000;
	if ( !ent || ( who = CL_BodyOwner( ent->origin, AU_NEAR ) ) < 0 || who >= MAX_GENTITIES )
		return qfalse;
	if ( who == cl.snap.ps.clientNum )
		b = au.me.known ? au.me : auBeing_t{ qtrue, AU_NEUTRAL, 1 };
	else
		b = AU_BeingOf( who );
	if ( b.color == AU_COLOR_OFF )
		return qfalse;
	c = b.color == AU_COLOR_RGB ? b.rgb : auAligns[b.align].color;
	VectorCopy( c, rgb );
	if ( dark )
		*dark = (qboolean)( Q_max( c[0], Q_max( c[1], c[2] ) ) < 0.45f );
	return qtrue;
}

static void AU_BehindBody( refEntity_t *e ) {
	vec3_t away;
	float dist, k;

	if ( !au.cameraKnown )
		return;
	VectorSubtract( e->origin, au.camera, away );
	dist = VectorLength( away );
	if ( dist < 1.0f )
		return;
	k = ( dist + AU_OUTLINE_BEHIND ) / dist;
	VectorMA( au.camera, k, away, e->origin );
	// grown as a body is scaled: its axes (the model's matrix), and its cull size with them
	for ( int i = 0; i < 3; i++ ) {
		VectorScale( e->axis[i], k, e->axis[i] );
		e->modelScale[i] = ( e->modelScale[i] ? e->modelScale[i] : 1.0f ) * k;
	}
	e->nonNormalizedAxes = qtrue;
}

// a being's aura, around center (their middle), in the colour of their alignment, as big as their
// level: a cloud below Sense 3, their body's outline from it
static void AU_Draw( const refEntity_t *body, const vec3_t center, int who, const auBeing_t *b, int sense, qboolean throughWalls ) {
	const float s = Com_Clamp( 0.0f, 1.0f, ( b->level - 1 ) / 24.0f );
	const float *c = b->color == AU_COLOR_RGB ? b->rgb : auAligns[b->align].color;
	const float t = cls.realtime * 0.001f;
	// the cloud and its light: through everything from Sense 2 (a soft glow, over them in sight too); the
	// outline only when they're out of sight
	const int fx = sense >= 2 ? RF_NODEPTH : 0;
	vec3_t chest;
	refEntity_t e;

	// a droid's: nothing at all
	if ( b->color == AU_COLOR_OFF )
		return;
	VectorCopy( center, chest );
	chest[2] += 10.0f;
	// a dark colour darkens round them (its own shaders); renderers without them show it as dim light
	auShadow = (qboolean)( Q_max( c[0], Q_max( c[1], c[2] ) ) < 0.45f && au.cloudDark && au.outlineDark );

	// the light, whatever your Sense: a halo, and the walls near them lit (a dark aura: a shade)
	if ( !auSight && ( auShadow ? au.haloDark : au.halo ) ) {
		memset( &e, 0, sizeof( e ) );
		e.reType = RT_SPRITE;
		e.customShader = auShadow ? au.haloDark : au.halo;
		VectorCopy( chest, e.origin );
		e.radius = 40.0f + 90.0f * s;
		e.renderfx = fx;
		AU_Color( e.shaderRGBA, c, auShadow ? 0.5f + 0.1f * sinf( t * 1.7f + who ) : 0.22f + 0.06f * sinf( t * 1.7f + who ) );
		re->AddRefEntityToScene( &e );
	}
	if ( !auShadow && !auSight )
		re->AddLightToScene( chest, 45.0f + 75.0f * s, c[0] * 0.55f, c[1] * 0.55f, c[2] * 0.55f );

	if ( sense >= 3 && body ) {
		// the outline: the body as it stands, pushed out and drawn from behind
		const qboolean flat = AU_FlatNormals( body );
		const qhandle_t sightShader = flat ? au.outlineSightFlat : au.outlineSight;
		const qhandle_t shader = auSight && sightShader ? sightShader : flat && ( auShadow ? au.outlineDarkFlat : au.outlineFlat ) ? ( auShadow ? au.outlineDarkFlat : au.outlineFlat )
			: auShadow ? au.outlineDark : au.outline ? au.outline : au.shell;

		if ( !shader )
			return;
		e = *body;
		e.customShader = shader;
		e.renderfx &= ~( RF_RGB_TINT | RF_FORCE_ENT_ALPHA | RF_MINLIGHT );
		if ( throughWalls )
			e.renderfx |= RF_NODEPTH;
		AU_Color( e.shaderRGBA, c, auShadow ? ( throughWalls ? 0.75f : 1.0f ) : throughWalls ? 0.45f : auSight ? 1.0f : 0.9f );
		if ( auSight ) {
			// breathing slowly, each their own
			const float breath = 0.5f + 0.5f * sinf( t * 1.6f + who * 1.3f );

			e.shaderRGBA[3] = (byte)( 200 + 40 * breath );
			// its soft glow, wider and fainter, swelling with it (a body without normals: the outline alone)
			if ( !flat ) {
				for ( int i = 0; i < 2; i++ ) {
					refEntity_t g = e;

					if ( !au.sightGlow[i] )
						continue;
					g.customShader = au.sightGlow[i];
					g.shaderRGBA[3] = (byte)( ( i ? 22.0f : 45.0f ) * ( 0.6f + 0.6f * breath ) );
					AU_BehindBody( &g );
					re->AddRefEntityToScene( &g );
				}
			}
		}
		if ( flat && au.cameraKnown ) {
			// no normals to push it out along: copies nudged round it, across the view (left, right,
			// up, down), make its rim instead. Only moved, never scaled: every renderer path draws that alike
			vec3_t away, right, up, worldUp = { 0, 0, 1 };
			const float nudge = auShadow ? 2.2f : 1.5f;

			VectorSubtract( body->origin, au.camera, away );
			VectorNormalize( away );
			CrossProduct( away, worldUp, right );
			if ( VectorNormalize( right ) < 0.01f )
				VectorSet( right, 1, 0, 0 );
			CrossProduct( right, away, up );
			for ( int n = 0; n < 4; n++ ) {
				refEntity_t copy = e;
				const float *dir = n < 2 ? right : up;

				VectorMA( copy.origin, ( n & 1 ) ? -nudge : nudge, dir, copy.origin );
				if ( !throughWalls )
					AU_BehindBody( &copy );
				re->AddRefEntityToScene( &copy );
			}
		} else {
			if ( !throughWalls )
				AU_BehindBody( &e );
			re->AddRefEntityToScene( &e );
		}
		// Sense 4-5: the energy flowing through them, on the body as it is
		if ( sense >= 4 && ( auShadow ? au.flowDark : au.flow ) ) {
			e = *body;
			e.renderfx &= ~( RF_RGB_TINT | RF_FORCE_ENT_ALPHA | RF_MINLIGHT );
			if ( throughWalls )
				e.renderfx |= RF_NODEPTH;
			e.customShader = auShadow ? ( flat && au.flowDarkFlat ? au.flowDarkFlat : au.flowDark ) : ( flat && au.flowFlat ? au.flowFlat : au.flow );
			AU_Color( e.shaderRGBA, c, ( sense >= 5 ? 0.6f : 0.35f ) * ( throughWalls ? 0.6f : 1.0f ) * ( auShadow ? 1.6f : 1.0f ) );
			re->AddRefEntityToScene( &e );
		}
		return;
	}
	if ( !au.cloud )
		return;
	const qhandle_t puff = auShadow ? au.cloudDark : au.cloud;
	// the cloud: puffs drifting round them from their feet to above their head, each its own size and turn
	for ( int i = 0; i < AU_PUFFS; i++ ) {
		const float seed = i * 1.7f + who * 0.37f;
		const float angle = i * ( 2.0f * M_PI / AU_PUFFS ) * 2.0f + t * ( 0.35f + 0.08f * ( i % 4 ) );
		const float spread = ( 6.0f + 14.0f * s ) * ( 0.5f + 0.5f * sinf( t * 0.6f + seed ) );
		const float height = -22.0f + 62.0f * ( i + 0.5f ) / AU_PUFFS;

		memset( &e, 0, sizeof( e ) );
		e.reType = RT_SPRITE;
		e.customShader = puff;
		e.origin[0] = center[0] + cosf( angle ) * spread;
		e.origin[1] = center[1] + sinf( angle ) * spread;
		e.origin[2] = center[2] + height + 6.0f * sinf( t * 0.8f + seed * 2.0f );
		e.radius = ( 10.0f + 12.0f * s ) * ( 0.8f + 0.4f * ( 0.5f + 0.5f * sinf( seed * 3.1f ) ) );
		e.rotation = fmodf( t * ( 20.0f + 7.0f * i ) + seed * 60.0f, 360.0f );
		e.renderfx = fx;
		AU_Color( e.shaderRGBA, c, auShadow ? 0.5f + 0.08f * sinf( t * 1.3f + seed ) : 0.22f + 0.07f * sinf( t * 1.3f + seed ) );
		re->AddRefEntityToScene( &e );
	}
}

// from where you look (the last main view's camera, else your eyes): can you see their middle, the
// map's walls and its doors, lifts and other brush entities in the way
static qboolean AU_InSight( const vec3_t at ) {
	trace_t tr;
	vec3_t eye;

	if ( au.cameraKnown ) {
		VectorCopy( au.camera, eye );
	} else {
		VectorCopy( cl.snap.ps.origin, eye );
		eye[2] += cl.snap.ps.viewheight;
	}
	CM_BoxTrace( &tr, eye, at, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse );
	if ( tr.fraction < 1.0f )
		return qfalse;
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];

		if ( es->solid != SOLID_BMODEL || es->modelindex <= 0 )
			continue;
		CM_TransformedBoxTrace( &tr, eye, at, vec3_origin, vec3_origin, CM_InlineModel( es->modelindex ), CONTENTS_SOLID,
			es->pos.trBase, es->apos.trBase, qfalse );
		if ( tr.fraction < 1.0f )
			return qfalse;
	}
	return qtrue;
}

// the main view about to be rendered: where it's seen from, for next frame's; and, from Sense 2, those
// the snapshot has whose body didn't come this frame (the game skips a body it thinks hidden) get
// their aura where they stand: the cloud and the light (an outline needs the body). Someone mind
// tricking you only when your Sense is as high as their Mind Trick (then from Sense 1)
void CL_Aura_View( const refdef_t *fd ) {
	const int sense = AU_SenseOn();
	vec3_t center;

	if ( !fd || ( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) || au.viewDone )
		return;
	au.viewDone = qtrue;
	VectorCopy( fd->vieworg, au.camera );
	au.cameraKnown = qtrue;
	if ( sense < 1 || !cl_senseAura || !cl_senseAura->integer )
		return;
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
		const int who = es->number;
		qboolean drawn = qfalse;
		auBeing_t b;

		if ( who == cl.snap.ps.clientNum || ( es->eType != ET_PLAYER && es->eType != ET_NPC ) || ( es->eFlags & EF_NODRAW )
			|| !RC_EntityOrigin( who, center ) )
			continue;
		for ( int d = 0; d < au.numDrawn && !drawn; d++ )
			drawn = (qboolean)( au.drawn[d] == who );
		if ( drawn )
			continue;
		// mind tricking you: a Sense at least its level finds them (Sense 1 too, though the game hides
		// their body), a lower one doesn't; nobody else is found below Sense 2
		if ( AU_TricksMe( es ) ? AU_Hidden( es ) : sense < 2 )
			continue;
		b = AU_BeingOf( who );
		if ( au.numDrawn < AU_MAX_BODIES )
			au.drawn[au.numDrawn++] = who;
		if ( au.debug == 1 )
			Com_Printf( "  %4i: no body or shell came: its cloud where it stands\n", who );
		AU_Draw( NULL, center, who, &b, sense, qtrue );
	}
}

// each frame, before the cgame draws: no aura drawn yet; C1B3R asked
void CL_Aura_Frame( void ) {
	au.numDrawn = 0;
	au.viewDone = qfalse;
	if ( au.debug )
		au.debug--;
	AU_Ask();
}

// a model on its way to the renderer, as it goes on (NULL: dropped). While auras show (cl_senseAura 1),
// what the game draws for Sense is undone: its shell dropped, always (the game draws from an older
// snapshot than ours, so it lingers a moment after Sense goes off), and the yellow it tints bodies
// with, brightened, put back as each body was without Sense. A body gets its aura, once a frame
const refEntity_t *CL_Aura_Entity( const refEntity_t *ent ) {
	static refEntity_t fixed, shellBody;
	qboolean fromShell = qfalse;
	const int sense = AU_SenseOn();
	const qboolean on = (qboolean)( cl_senseAura && cl_senseAura->integer );
	const char *gla;
	int who, own;
	vec3_t center;
	auBeing_t b;

	if ( !ent || ent->reType != RT_MODEL || !ent->ghoul2 || ( ent->renderfx & ( RF_FIRST_PERSON | RF_SHADOW_ONLY ) ) )
		return ent;
	if ( au.debug == 1 )
		Com_Printf( "  %4i: shader %s, rgba %i %i %i %i, renderfx 0x%x\n", CL_BodyOwner( ent->origin, AU_NEAR ),
			ent->customShader ? re->ShaderNameFromIndex( ent->customShader ) : "(its own)", ent->shaderRGBA[0], ent->shaderRGBA[1],
			ent->shaderRGBA[2], ent->shaderRGBA[3], ent->renderfx );
	if ( sense )
		au.senseUntil = cls.realtime + AU_LINGER_MS;
	AU_Shaders();
	if ( ent->customShader ) {
		if ( !on || ent->customShader != au.shell )
			return ent;
		// the game's Sense shell: dropped. It's the body in its pose (behind a wall the game may draw the
		// shell alone, without the body): their aura goes on it, if the body hasn't had it
		if ( !sense )
			return NULL;
		shellBody = *ent;
		shellBody.customShader = 0;
		shellBody.renderfx &= ~( RF_NODEPTH | RF_MINLIGHT | RF_RGB_TINT );
		shellBody.shaderRGBA[0] = shellBody.shaderRGBA[1] = shellBody.shaderRGBA[2] = shellBody.shaderRGBA[3] = 255;
		ent = &shellBody;
		fromShell = qtrue;
	}
	if ( !on && !au.self )
		return ent;
	CGhoul2Info_v &g2 = *(CGhoul2Info_v *)ent->ghoul2;
	// a body with a skeleton of its own that moves (a hilt or a prop has *default)
	if ( !re->G2API_HaveWeGhoul2Models( g2 ) || !( gla = re->G2API_GetGLAName( g2, 0 ) ) || !gla[0] || Q_stristr( gla, "*default" ) )
		return fromShell ? NULL : ent;
	if ( ( who = CL_BodyOwner( ent->origin, AU_NEAR ) ) < 0 || who >= MAX_GENTITIES || !RC_EntityOrigin( who, center ) )
		return fromShell ? NULL : ent;
	if ( on && !fromShell ) {
		auTint_t *tint = &auTints[who];

		if ( cls.realtime >= au.senseUntil ) {
			// as it is without Sense: kept
			memcpy( tint->rgba, ent->shaderRGBA, sizeof( tint->rgba ) );
			tint->renderfx = ent->renderfx & ( RF_MINLIGHT | RF_RGB_TINT );
			tint->ghoul2 = ent->ghoul2;
			tint->known = qtrue;
		} else {
			// Sense's tint (its colour, brightened): as it was without it
			fixed = *ent;
			fixed.renderfx &= ~( RF_MINLIGHT | RF_RGB_TINT );
			if ( tint->known && tint->ghoul2 == ent->ghoul2 ) {
				memcpy( fixed.shaderRGBA, tint->rgba, sizeof( fixed.shaderRGBA ) );
				fixed.renderfx |= tint->renderfx;
			} else {
				fixed.shaderRGBA[0] = fixed.shaderRGBA[1] = fixed.shaderRGBA[2] = fixed.shaderRGBA[3] = 255;
			}
			ent = &fixed;
		}
	}
	if ( !sense && !au.self )
		return fromShell ? NULL : ent;
	for ( int i = 0; i < au.numDrawn; i++ ) {
		if ( au.drawn[i] == who )
			return fromShell ? NULL : ent;
	}
	own = (qboolean)( who == cl.snap.ps.clientNum );
	if ( own ) {
		// yours, shown on you only by /aura self
		if ( !au.self )
			return fromShell ? NULL : ent;
		b = au.me.known ? au.me : auBeing_t{ qtrue, AU_NEUTRAL, 1 };
		if ( au.selfAlign >= 0 ) {
			b.align = (auAlign_t)au.selfAlign;
			b.color = AU_COLOR_OWN;
		}
		if ( au.selfLevel > 0 )
			b.level = au.selfLevel;
	} else {
		if ( !sense || !on || ( who < MAX_CLIENTS && AU_Hidden( AU_State( who ) ) ) )
			return fromShell ? NULL : ent;
		b = AU_BeingOf( who );
	}
	if ( au.numDrawn < AU_MAX_BODIES )
		au.drawn[au.numDrawn++] = who;
	{
		int look = own ? ( au.selfSense > 0 ? au.selfSense : sense > 0 ? sense : AU_SenseLevel() ) : sense;
		const qboolean inSight = (qboolean)( own || AU_InSight( center ) );

		// Sense 1-2: in sight, their outline as Sense 3's; the cloud only for one behind a wall
		if ( look < 3 && inSight )
			look = 3;
		AU_Draw( ent, center, who, &b, look, (qboolean)( !own && look >= 3 && !inSight ) );
	}
	return fromShell ? NULL : ent;
}

// Force Sight: a being drawn gets its aura as Sense 3 shows it (the outline, the light), whatever your
// Sense, in place of a glow of its own; once a frame, not again if Sense drew it. qfalse: none (a droid,
// no one's body), the vision draws nothing on it
qboolean CL_Aura_SightEntity( const refEntity_t *ent ) {
	int who;
	vec3_t center;
	auBeing_t b;

	au.visionUntil = cls.realtime + 2000;
	AU_Shaders();
	if ( !ent || ( who = CL_BodyOwner( ent->origin, AU_NEAR ) ) < 0 || who >= MAX_GENTITIES || !RC_EntityOrigin( who, center ) )
		return qfalse;
	for ( int i = 0; i < au.numDrawn; i++ ) {
		if ( au.drawn[i] == who )
			return qtrue;
	}
	if ( who == cl.snap.ps.clientNum )
		b = au.me.known ? au.me : auBeing_t{ qtrue, AU_NEUTRAL, 1 };
	else
		b = AU_BeingOf( who );
	if ( b.color == AU_COLOR_OFF )
		return qfalse;
	{
		// a dark colour would darken round them, lost in Force Sight's dark: its hue brought up to be seen
		// (black a dim grey)
		float c[3];
		float top;

		VectorCopy( b.color == AU_COLOR_RGB ? b.rgb : auAligns[b.align].color, c );
		top = Q_max( c[0], Q_max( c[1], c[2] ) );
		if ( top < 0.7f ) {
			if ( top < 0.05f )
				VectorSet( c, 0.5f, 0.5f, 0.5f );
			else
				VectorScale( c, 0.7f / top, c );
			VectorCopy( c, b.rgb );
			b.color = AU_COLOR_RGB;
		}
	}
	if ( au.numDrawn < AU_MAX_BODIES )
		au.drawn[au.numDrawn++] = who;
	auSight = qtrue;
	AU_Draw( ent, center, who, &b, 3, qfalse );
	auSight = qfalse;
	return qtrue;
}

/*
===============================================================================

/aura

===============================================================================
*/

static void AU_Aura_f( void ) {
	const char *what = Cmd_Argv( 1 );

	if ( !Q_stricmp( what, "self" ) ) {
		au.self = qtrue;
		au.selfSense = Cmd_Argc() > 2 ? Com_Clampi( 1, 5, atoi( Cmd_Argv( 2 ) ) ) : 0;
		au.selfLevel = Cmd_Argc() > 3 ? Com_Clampi( 1, 25, atoi( Cmd_Argv( 3 ) ) ) : 0;
		au.selfAlign = Cmd_Argc() > 4 ? (int)AU_AlignOf( Cmd_Argv( 4 ) ) : -1;
		au.wanted = qtrue;
		Com_Printf( "Your aura shows on you (third person: cg_thirdPerson 1). /aura off hides it.\n" );
		return;
	}
	if ( !Q_stricmp( what, "debug" ) ) {
		// the next frame's models with a skeleton, as the game sends them: whose, their shader, colour, flags
		au.debug = 2;
		Com_Printf( "Force Sense %s; the models the game draws next frame (whose: client or NPC number, -1 none):\n", AU_SenseOn() ? "on" : "off" );
		return;
	}
	if ( !Q_stricmp( what, "off" ) ) {
		au.self = qfalse;
		Com_Printf( "Your aura is hidden again.\n" );
		return;
	}
	{
		const char *fp = Cvar_VariableString( "forcepowers" ), *digits = strrchr( fp, '-' );

		Com_Printf( "Force Sense shows auras: %s. You: %s, level %i.\n", cl_senseAura->integer ? "on (cl_senseAura 1)" : "off, the game's shell (cl_senseAura 0)",
			auAligns[au.me.known ? au.me.align : AU_NEUTRAL].key, au.me.known ? au.me.level : 1 );
		Com_Printf( "Your Sense: %i, %s (the game says %i, RPMod's account %s, forcepowers %c)\n", AU_SenseLevel(),
			( cl.snap.ps.fd.forcePowersActive & ( 1 << FP_SEE ) ) ? "on" : "off", cl.snap.ps.fd.forcePowerLevel[FP_SEE],
			au.sense > 0 ? va( "%i", au.sense ) : "not known", digits && strlen( digits ) > 15 ? digits[15] : '?' );
		// who's mind tricking you now, and whether your Sense finds them
		for ( int i = 0; i < cl.snap.numEntities; i++ ) {
			const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];

			if ( !AU_TricksMe( es ) )
				continue;
			Com_Printf( "Client %i mind tricks you: their Mind Trick %s, your Sense %i on: %s\n", es->number,
				au.clients[es->number].known && au.clients[es->number].trick ? va( "%i", au.clients[es->number].trick ) : "not known",
				AU_SenseOn(), AU_Hidden( es ) ? "hidden" : "sensed" );
		}
	}
	Com_Printf( "/aura self [sense] [level] [light|neutral|dark]: your own on you, as others sense it (or as you try it); /aura off; /aura debug lists what the game draws on bodies\n" );
}

void CL_Aura_Init( void ) {
	cl_senseAura = Cvar_Get( "cl_senseAura", "1", CVAR_ARCHIVE_ND, "Force Sense shows auras (alignment colours, a cloud or an outline, a light as big "
		"as their level) in place of the game's shell; 0 keeps the shell" );
	Cmd_AddCommand( "aura", AU_Aura_f, "Force Sense's auras: /aura self shows yours on you, /aura off hides it" );
	au.selfAlign = -1;
}

// the minimap's: someone your Sense finds now, through walls too (as their aura is drawn)
qboolean CL_Aura_Senses( const entityState_t *es ) {
	const int sense = AU_SenseOn();

	if ( sense < 1 || !es )
		return qfalse;
	return (qboolean)( AU_TricksMe( es ) ? !AU_Hidden( es ) : sense >= 2 );
}
