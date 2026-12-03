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

// cl_vision.cpp -- visions: how a character sees the world
//
//   force          Force Sight (a Miraluka, a blind Jedi): the world dark, only its edges drawn, faint
//                  blue-white, what's bright (lights, the sky) as it is; living beings, you too, glow
//                  in the Force; not through walls (that's Sense)
//   night          a night visor: the dark amplified, in green, grain and a little scanline
//   thermal        a thermal visor: the world cold (blues, violets), living beings hot
//   protanopia, deuteranopia, tritanopia, achromatopsia: colour blindness, its colours as seen
//
// Each is the renderer's screen filter over the world's view (re.ext.SetScreenFilter: OpenGL and
// Vulkan; the HUD stays as it is), and for Force Sight and thermal a glow on every living being: any
// animated body the cgame draws gets JKA's Force Sight shell over it (powerups/sightshell); in Force
// Sight it's the colour of the being's aura (cl_aura.cpp), with or without Force Sense on.
//
// The filter has three owners here: a vision under a cinematic's (the storyteller's, the cinematic
// manager's) under photo mode's look. Whichever's highest is drawn; one cleared, the next shows
// again.
//
// Which vision, from two places, the first that has one (no command: only these give one):
//   a visor worn: a gear item in /inventory, used (its technical setting: night or thermal)
//   the character's sight: a trait ticked on Inspect's Traits page (blind: Force Sight, a colour blindness)

#include "client.h"

typedef enum {
	VI_OFF,
	VI_FORCE,
	VI_NIGHT,
	VI_THERMAL,
	VI_PROTANOPIA,
	VI_DEUTERANOPIA,
	VI_TRITANOPIA,
	VI_ACHROMATOPSIA,
	VI_NUM
} vision_t;

static const char *viNames[VI_NUM] = { "off", "force", "night", "thermal", "protanopia", "deuteranopia", "tritanopia", "achromatopsia" };
static const char *viTitles[VI_NUM] = { "none", "Force Sight", "night vision", "thermal vision", "protanopia (no red)",
	"deuteranopia (no green)", "tritanopia (no blue)", "achromatopsia (no colour)" };

static struct {
	vision_t		vision;			// shown now
	vision_t		trait;			// the character's sight
	vision_t		gear;			// a visor worn
	int				gearItem;		// which (its item id), -1 none
	qhandle_t		shell;
	qhandle_t		shellAura, shellFlat, shellDark, shellDarkFlat;	// our own: in a colour, without the push along normals, a dark shade
	qboolean		ownAsked;
	screenFilter_t	owned[SF_NUM_OWNERS];
	qboolean		has[SF_NUM_OWNERS];
	qboolean		canFilter;		// the renderer draws the filter now (Vulkan needs r_fbo 1)
} vi;


/*
===============================================================================

The screen filter, owned

===============================================================================
*/

// the highest owner's filter to the renderer, none if none has one
static void SF_Send( void ) {
	if ( !re || !re->ext.SetScreenFilter )
		return;
	for ( int o = SF_NUM_OWNERS - 1; o >= 0; o-- ) {
		if ( vi.has[o] ) {
			re->ext.SetScreenFilter( &vi.owned[o] );
			return;
		}
	}
	re->ext.SetScreenFilter( NULL );
}

void CL_ScreenFilter_Set( int owner, const screenFilter_t *f ) {
	if ( owner < 0 || owner >= SF_NUM_OWNERS )
		return;
	vi.has[owner] = (qboolean)( f && f->strength > 0.0f );
	if ( vi.has[owner] )
		vi.owned[owner] = *f;
	SF_Send();
}

/*
===============================================================================

The visions' filters

===============================================================================
*/

static void VI_Mix( screenFilter_t *f, const float a[3][4] ) {
	float m[3][4];

	for ( int i = 0; i < 3; i++ ) {
		for ( int j = 0; j < 4; j++ ) {
			m[i][j] = a[i][0] * f->matrix[0][j] + a[i][1] * f->matrix[1][j] + a[i][2] * f->matrix[2][j];
			if ( j == 3 )
				m[i][j] += a[i][3];
		}
	}
	memcpy( f->matrix, m, sizeof( m ) );
}

static void VI_Matrix( screenFilter_t *f, const float m[3][3] ) {
	const float a[3][4] = { { m[0][0], m[0][1], m[0][2], 0 }, { m[1][0], m[1][1], m[1][2], 0 }, { m[2][0], m[2][1], m[2][2], 0 } };

	VI_Mix( f, a );
}

static void VI_Ramp( screenFilter_t *f, float amount, float gain, const byte colors[5][3] ) {
	f->ramp = amount;
	f->rampGain = gain;
	memcpy( f->rampColors, colors, sizeof( f->rampColors ) );
}

static void VI_Build( vision_t v, screenFilter_t *f ) {
	static const byte night[5][3] = { { 0, 10, 0 }, { 12, 80, 14 }, { 50, 185, 50 }, { 150, 255, 130 }, { 235, 255, 225 } };
	static const byte thermal[5][3] = { { 4, 0, 26 }, { 30, 10, 120 }, { 150, 20, 150 }, { 255, 110, 20 }, { 255, 250, 200 } };
	static const float protanopia[3][3] = { { 0.567f, 0.433f, 0 }, { 0.558f, 0.442f, 0 }, { 0, 0.242f, 0.758f } };
	static const float deuteranopia[3][3] = { { 0.625f, 0.375f, 0 }, { 0.7f, 0.3f, 0 }, { 0, 0.3f, 0.7f } };
	static const float tritanopia[3][3] = { { 0.95f, 0.05f, 0 }, { 0, 0.433f, 0.567f }, { 0, 0.475f, 0.525f } };
	static const float achromatopsia[3][3] = { { 0.299f, 0.587f, 0.114f }, { 0.299f, 0.587f, 0.114f }, { 0.299f, 0.587f, 0.114f } };

	memset( f, 0, sizeof( *f ) );
	for ( int i = 0; i < 3; i++ )
		f->matrix[i][i] = 1.0f;
	f->rampGain = 1.0f;
	f->strength = 1.0f;
	switch ( v ) {
	case VI_FORCE:
		// the world as its edges in the dark; what's bright (a lamp, the sky, a being's glow) kept
		f->edges = 1.0f;
		f->vignette = 0.35f;
		f->grain = 0.03f;
		break;
	case VI_NIGHT:
		VI_Ramp( f, 1.0f, 2.4f, night );
		f->grain = 0.18f;
		f->vignette = 0.5f;
		f->scanlines = 0.08f;
		f->scanlineCount = 240.0f;
		break;
	case VI_THERMAL:
		// the world's light turned down to the cold end; the beings' glow goes to the hot end
		VI_Ramp( f, 1.0f, 0.6f, thermal );
		f->vignette = 0.25f;
		f->grain = 0.04f;
		break;
	case VI_PROTANOPIA:
		VI_Matrix( f, protanopia );
		break;
	case VI_DEUTERANOPIA:
		VI_Matrix( f, deuteranopia );
		break;
	case VI_TRITANOPIA:
		VI_Matrix( f, tritanopia );
		break;
	case VI_ACHROMATOPSIA:
		VI_Matrix( f, achromatopsia );
		break;
	default:
		f->strength = 0.0f;
		break;
	}
}

/*
===============================================================================

Switching, each frame, the beings' glow

===============================================================================
*/

static vision_t VI_Named( const char *name ) {
	for ( int v = 0; v < VI_NUM; v++ ) {
		if ( !Q_stricmp( name, viNames[v] ) )
			return (vision_t)v;
	}
	if ( !Q_stricmp( name, "none" ) || !name[0] )
		return VI_OFF;
	if ( !Q_stricmp( name, "sight" ) || !Q_stricmp( name, "forcesight" ) )
		return VI_FORCE;
	return VI_NUM;
}

// the character's sight, as its panel says ("" or unknown: as anyone)
void CL_Vision_SetTrait( const char *sight ) {
	const vision_t v = VI_Named( sight ? sight : "" );

	vi.trait = v == VI_NUM || v == VI_NIGHT || v == VI_THERMAL ? VI_OFF : v;
}

const char *CL_Vision_TraitTitle( const char *sight ) {
	const vision_t v = VI_Named( sight ? sight : "" );

	return v == VI_FORCE ? "Blind: Force Sight" : v == VI_NUM || v == VI_OFF ? "" : viTitles[v];
}

// a visor put on (its item, its technical setting: night or thermal), or taken off (tech NULL);
// another put on takes the first one's place
void CL_Vision_SetGear( int item, const char *tech ) {
	const vision_t v = tech ? VI_Named( tech ) : VI_OFF;

	if ( !tech || ( v != VI_NIGHT && v != VI_THERMAL ) ) {
		if ( item < 0 || item == vi.gearItem ) {
			vi.gear = VI_OFF;
			vi.gearItem = -1;
		}
		return;
	}
	vi.gear = v;
	vi.gearItem = item;
}

// the visor worn, its item id; -1 none
int CL_Vision_GearItem( void ) {
	return vi.gear != VI_OFF ? vi.gearItem : -1;
}

const char *CL_Vision_Current( void ) {
	return viNames[vi.vision];
}

void CL_Vision_Frame( void ) {
	// the visor's, else the character's own
	vision_t v = vi.gear != VI_OFF ? vi.gear : vi.trait;
	// Vulkan draws its filters with r_fbo 1 only; rend2 has none. Without one, no glow either (a
	// shell alone, unfiltered, is only chrome)
	vi.canFilter = (qboolean)( re && re->ext.SetScreenFilter
		&& ( Q_stricmp( Cvar_VariableString( "cl_renderer" ), "rd-vulkan" ) || Cvar_VariableIntegerValue( "r_fbo" ) ) );
	if ( v != vi.vision ) {
		vi.vision = v;
		if ( v != VI_OFF && re && !re->ext.SetScreenFilter )
			Com_Printf( S_COLOR_YELLOW "This renderer can't show visions: OpenGL (rd-vanilla) or Vulkan (rd-vulkan) can\n" );
		else if ( v != VI_OFF && !vi.canFilter )
			Com_Printf( S_COLOR_YELLOW "Vulkan shows visions with r_fbo 1 (then vid_restart)\n" );
	}
	// held by the renderer till changed: sent every frame, so a new map or vid_restart keeps it
	if ( vi.vision != VI_OFF ) {
		screenFilter_t f;

		VI_Build( vi.vision, &f );
		vi.owned[SF_VISION] = f;
		vi.has[SF_VISION] = qtrue;
	} else {
		vi.has[SF_VISION] = qfalse;
	}
	SF_Send();
}

// JKA's Force Sight shell (powerups/sightshell, shaders/mp.shader) in an aura's colour: its sparkle over an
// even glow, enough of it to pass Force Sight's filter (it keeps only what's bright: a red sparkle alone
// goes to its blue-white edges). For a model with no normals: without its bulge along them (it does
// nothing there, and Vulkan's model buffers lose the model), held off the body instead, and on the
// model's own texture coordinates (its environment map is made from the normals: one dark texel all
// over). And as a dark shade (a dark aura), taking away the colour it's given
static const char *viShellTexts[] = {
	"rpmod/sightshellAura\n{\n\tdeformVertexes bulge 0 2 0\n"
	"\t{\n\t\tmap gfx/mp/sightshell\n\t\tblendFunc GL_ONE GL_ONE\n\t\trgbGen entity\n\t\ttcGen environment\n\t\ttcMod scale 0.35 0.35\n\t\ttcMod scroll 0.1 -0.1\n\t}\n"
	"\t{\n\t\tmap gfx/mp/sightshell\n\t\tblendFunc GL_ONE GL_ONE\n\t\trgbGen entity\n\t\ttcGen environment\n\t\ttcMod scale 0.35 0.35\n\t\ttcMod scroll 0.1 0.1\n\t}\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_SRC_ALPHA GL_ONE\n\t\trgbGen entity\n\t\talphaGen const 0.4\n\t}\n}\n",
	"rpmod/sightshellFlat\n{\n\tpolygonOffset\n"
	"\t{\n\t\tmap gfx/mp/sightshell\n\t\tblendFunc GL_ONE GL_ONE\n\t\trgbGen entity\n\t\ttcMod scale 1.5 1.5\n\t\ttcMod scroll 0.1 -0.1\n\t}\n"
	"\t{\n\t\tmap gfx/mp/sightshell\n\t\tblendFunc GL_ONE GL_ONE\n\t\trgbGen entity\n\t\ttcMod scale 1.5 1.5\n\t\ttcMod scroll 0.1 0.1\n\t}\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_SRC_ALPHA GL_ONE\n\t\trgbGen entity\n\t\talphaGen const 0.4\n\t}\n}\n",
	"rpmod/sightshellDark\n{\n\tdeformVertexes bulge 0 2 0\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_ZERO GL_ONE_MINUS_SRC_COLOR\n\t\trgbGen entity\n\t}\n}\n",
	"rpmod/sightshellDarkFlat\n{\n\tpolygonOffset\n"
	"\t{\n\t\tmap $whiteimage\n\t\tblendFunc GL_ZERO GL_ONE_MINUS_SRC_COLOR\n\t\trgbGen entity\n\t}\n}\n",
};

static void VI_Shaders( void ) {
	if ( !vi.shell )
		vi.shell = re->RegisterShader( "powerups/sightshell" );
	if ( vi.ownAsked || !re->ext.MakeShader )
		return;
	vi.ownAsked = qtrue;
	for ( int i = 0; i < (int)ARRAY_LEN( viShellTexts ); i++ )
		re->ext.MakeShader( viShellTexts[i] );
	vi.shellAura = re->RegisterShader( "rpmod/sightshellAura" );
	vi.shellFlat = re->RegisterShader( "rpmod/sightshellFlat" );
	vi.shellDark = re->RegisterShader( "rpmod/sightshellDark" );
	vi.shellDarkFlat = re->RegisterShader( "rpmod/sightshellDarkFlat" );
}

// an entity the cgame draws: in Force Sight and thermal, a living being glows. In Force Sight, in the
// colour of its aura (as Force Sense shows it: its alignment's, or one of its own), whatever your Sense;
// a dark aura as a shade with a dim sparkle; a being with none (a droid) as JKA's blue-white
void CL_Vision_Entity( const refEntity_t *ent ) {
	const char *gla;
	refEntity_t glow;
	float rgb[3] = { 1.0f, 1.0f, 1.0f };
	qboolean dark = qfalse, flat;
	int layers;

	if ( ( vi.vision != VI_FORCE && vi.vision != VI_THERMAL ) || !vi.canFilter || !ent || ent->reType != RT_MODEL || !ent->ghoul2 || ent->customShader
		|| ( ent->renderfx & ( RF_FIRST_PERSON | RF_SHADOW_ONLY ) ) )
		return;
	CGhoul2Info_v &g2 = *(CGhoul2Info_v *)ent->ghoul2;
	// a body with a skeleton of its own that moves (a hilt or a prop has *default)
	if ( !re->G2API_HaveWeGhoul2Models( g2 ) || !( gla = re->G2API_GetGLAName( g2, 0 ) ) || !gla[0] || Q_stristr( gla, "*default" ) )
		return;
	// Force Sight: each being as Force Sense shows it, its aura's outline and light, not a glow all over
	if ( vi.vision == VI_FORCE ) {
		CL_Aura_SightEntity( ent );
		return;
	}
	VI_Shaders();
	if ( !vi.shell )
		return;
	flat = CL_Aura_FlatNormals( ent );
	if ( vi.vision == VI_FORCE && !CL_Aura_BodyColor( ent, rgb, &dark ) ) {
		VectorSet( rgb, 1.0f, 1.0f, 1.0f );
		dark = qfalse;
	}
	if ( dark && !( flat ? vi.shellDarkFlat : vi.shellDark ) )
		dark = qfalse;
	glow = *ent;
	glow.customShader = dark ? ( flat ? vi.shellDarkFlat : vi.shellDark ) : flat && vi.shellFlat ? vi.shellFlat
		: vi.vision == VI_FORCE && vi.shellAura ? vi.shellAura : vi.shell;
	glow.renderfx &= ~( RF_RGB_TINT | RF_FORCE_ENT_ALPHA );
	for ( int i = 0; i < 3; i++ ) {
		// a shade takes away 1 less its colour; a glow, its colour brought up to full (a deep blue still glows)
		const float top = Q_max( rgb[0], Q_max( rgb[1], rgb[2] ) );
		const float c = dark ? 1.0f - rgb[i] * 0.5f : top > 0.01f ? rgb[i] / top : 1.0f;

		glow.shaderRGBA[i] = (byte)Com_Clampi( 0, 255, (int)( c * ( dark ? 0.85f : 1.0f ) * 255.0f ) );
	}
	glow.shaderRGBA[3] = 255;
	// layered: bright enough to blaze through Force Sight's dimmed world (twice); to read hot in
	// thermal, more (the shell's blue counts little in the brightness the thermal palette goes by); a shade once
	layers = dark ? 1 : vi.vision == VI_THERMAL ? 4 : 2;
	for ( int i = layers; i > 0; i-- )
		re->AddRefEntityToScene( &glow );
	// a shade alone is lost in Force Sight's dark: JKA's sparkle over it, dim (its colour, a black one grey),
	// so they're a darkness with the Force flickering in it
	if ( dark ) {
		const float top = Q_max( rgb[0], Q_max( rgb[1], rgb[2] ) );

		glow.customShader = flat && vi.shellFlat ? vi.shellFlat : vi.shell;
		for ( int i = 0; i < 3; i++ )
			glow.shaderRGBA[i] = (byte)Com_Clampi( 0, 255, (int)( ( top > 0.05f ? rgb[i] / top : 1.0f ) * 0.55f * 255.0f ) );
		re->AddRefEntityToScene( &glow );
	}
}

// the renderer starting again: its shaders anew
void CL_Vision_RendererRestart( void ) {
	vi.shell = vi.shellAura = vi.shellFlat = vi.shellDark = vi.shellDarkFlat = 0;
	vi.ownAsked = qfalse;
}

void CL_Vision_Init( void ) {
	memset( &vi, 0, sizeof( vi ) );
	vi.gearItem = -1;
}
