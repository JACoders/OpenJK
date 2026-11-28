/*
===========================================================================
Copyright (C) 2026, TaystJK contributors

This file is part of the TaystJK source code.

TaystJK is free software; you can redistribute it and/or modify it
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

// cl_mapeditor.cpp -- a map editor on this screen
//
// A free camera over the map, the panel on the right in tabs:
// Map: the map's own entities, triggers boxed in orange and brush entities in blue, with
// all their keys; a brush entity can be hidden.
// Models: models placed here, carried to the crosshair, turned and scaled; other maps too,
// whole ("#name", as misc_bsp has them), to fuse with this one; and the map's own props. Those were melted into the map when it was built, so a click finds the
// triangles under the cursor and the ones joined to them; lifted out, they're hidden in
// the world and drawn as a model of their own, with the light they had. What's joined to
// the whole map is taken a brush at a time instead: the faces lying on the brush clicked.
// What's chosen has red, green and blue arrows to drag it along X, Y and Z.
// Lights: dynamic lights, their colour and reach, and a light style they can follow.
// (Triggers moved to the world editor, cl_worlditems.cpp: zones used or walked into, kept by
// C1B3R for everyone. Old layouts' rpm_trigger entities are skipped.)
// Sounds: speakers playing a sound or a piece of music round and round, heard near them
// or everywhere on the map, as a target_speaker would; saved as one.
// Styles: the map's light styles, the switchable lights it was built with, and style 0,
// the light of the whole map, given a pattern and a colour of our own.
// Locks: RPMod's rplock on the map's doors and trigger_multiples, by rank, with a name; the
// server keeps those, not this screen.
// Fog: the fog the map was built with, over all of it or in volumes, given a colour and a
// thickness of our own, or taken away; and fog volumes of our own, boxes of fog anywhere.
// Textures: the map's surfaces given other textures, picked by a click: the surface, the ones
// of its texture joined to it, or all of its texture. The renderer makes the new texture with
// the surface's own lightmaps, so it's lit as it was. Kept by the bsp's surface numbers.
//
// RPMod has no server side for any of it yet, so only this screen sees the edits. A map
// always starts without any: they're kept only by name as layouts, in
// mapedits/<map>/<name>.ent (entities a server could spawn later), loaded when wanted and
// shared, so no one's edits come back on their own over someone else's.
//
// Shared, an admin's edits go to everyone on the map with this client, hidden in rpnotify
// prints (see cl_rphooks.cpp):
//   cmd:map/begin/<id>/<parts>: <map>      a batch of edits for that map
//   cmd:map/add/<id>/<part>: <edit> | <edit> | ...
//   cmd:map/end/<id>/<parts>               shown in place of the player's own until
//                                          cmd:map/clear: <map>, or another map
// An edit is m (a model), p (a map prop), l (a light), a (a speaker), s (a light style),
// h (a hidden brush entity) or t (surfaces given a texture: their numbers, =, the texture), then its numbers; a model's path and a style's letters come last, with
// spaces put in so no word is long, and taken out again; v is a fog volume, f the map's fog.
// Only what's drawn changes: walls hidden still block,
// props moved don't, as the server knows nothing of it. Players who join later see the
// edits once they're shared again.

#include "client.h"
#include "qcommon/cm_public.h"
#include "qcommon/cm_polylib.h"
#include "cl_widgets.h"
#include <string>
#include <vector>

#define ME_TOGGLE_CMD		"mapedit"
#define ME_DIR				"mapedits"
#define ME_EXT				".ent"
#define ME_HEADER			"// map edits, made with /mapedit; only this screen sees them for now\n"
#define ME_MAX_LAYOUTS		64
#define ME_SHARE_HOOK		"map"
#define ME_SHARE_LEN		700			// a hook's edits, well inside what RPMod passes on
#define ME_SHARE_WORD		32			// longer words go in pieces: RPMod chokes on long ones
#define ME_MAX_SHARE		96			// hooks waiting to go
#define ME_SHARE_BUF		( ME_MAX_SHARE * ( ME_SHARE_LEN + 4 ) )

#define ME_MAX_ENTS			2048
#define ME_MAX_KV			64
#define ME_MAX_ITEMS		256
#define ME_MAX_HIDDEN		64
#define ME_MAX_NAMES		16384
#define ME_NAME_POOL		( ME_MAX_NAMES * 40 )
#define ME_CMD_LEN			256

#define ME_FLY_SPEED		400.0f
#define ME_PANEL_W			236.0f
#define ME_PANEL_X			( SCREEN_WIDTH - ME_PANEL_W )
#define ME_ROW_H			12.0f
#define ME_CTRL_H			15.0f
#define ME_GAP				3.0f
#define ME_TEXT_SCALE		0.7f
#define ME_MESSAGE_MS		4000
#define ME_TRACE_DIST		8192.0f
#define ME_DRAW_DIST		3000.0f		// map entities further than this aren't drawn
#define ME_LABEL_DIST		700.0f		// nor named
#define ME_MAX_LINES		1100
#define ME_MAX_LABELS		48
#define ME_POINT_SIZE		8.0f		// a point entity's cross, and what a click finds it by
#define ME_FLASH_MS			3000
#define ME_MAX_SEEDS		32			// pieces a map prop is found from
#define ME_PROP_MAX_TRIS	20000		// bigger than this it's the map, not a prop
#define ME_PROP_MAX_SIZE	1024.0f
#define ME_MAX_SOUNDS		8192		// sounds and music to pick from
#define ME_SOUND_POOL		( ME_MAX_SOUNDS * 48 )
#define ME_SOUND_NEAR		256.0f		// a speaker's sound is at its loudest this near
#define ME_GIZMO_PX			6.0f		// an arrow is pointed at this near, on the 640x480 screen
#define ME_MAX_FOGS			64
#define ME_FOG_NONE			65536.0f	// a fog this thin isn't seen
#define ME_WEATHER_MAX		4000		// a weather box's particles, at most
#define ME_MAX_TEXNAMES		64			// textures given to the map's surfaces
#define ME_TEX_CHUNK		200			// surface numbers in one saved or shared edit, in characters
#define ME_MAX_TEXEDITS		512			// shared edits of textures
#define ME_TEX_ROWS			8
#define ME_TEX_NAME_LEN		200			// a texture given: a shader, or a ground with sprites growing on it
#define ME_MAX_BFACES		48			// a brush of ours: its faces, all its parts
#define ME_MAX_BPARTS		16
#define ME_MAX_BSHADERS		128			// the textures on them
#define ME_MAX_SIDES		24			// a cylinder's
#define ME_MAX_STEPS		8			// stairs'
#define ME_TEX_SCALE		0.5f		// a face's texture: a texel this many units, as maps mostly have it
#define ME_BRUSH_REBUILD_MS	50			// a brush changing (dragged) is made again at most this often
#define ME_MAX_SHAREFACES	2048		// brushes' faces in one share
#define ME_GROW_PREFIX		"~grow/"	// ~grow/<ground>@<sprite>@<width>@<height>@<spacing>; no ground: each surface's own
#define ME_MAX_GROW_CACHE	32

typedef enum {
	ME_TAB_MAP,
	ME_TAB_MODELS,
	ME_TAB_BRUSHES,
	ME_TAB_LIGHTS,
	ME_TAB_SOUNDS,
	ME_TAB_STYLES,
	ME_TAB_LOCKS,
	ME_TAB_FOG,
	ME_TAB_WEATHER,
	ME_TAB_TEXTURES,
	ME_NUM_TABS
} meTab_t;

static const char *meTabNames[ME_NUM_TABS] = { "Map", "Models", "Brushes", "Lights", "Sounds", "Styles", "Locks", "Fog", "Weather", "Textures" };
#define ME_TABS_PER_ROW		5

// the renderer's weathers, each as it falls by itself (tr_WorldEffects.cpp): its particles, pull
// down, width, height, fade, colour and blending (1 additive)
static const struct {
	const char	*command, *name;
	int			count;
	float		gravity, width, height, fade;
	float		color[4];
	int			blend;
} meWeathers[] = {
	{ "lightrain",		"Light rain",	500,	2000,	1.2f,	80,		100,	{ 0.5f, 0.5f, 0.5f, 0.5f },		1 },
	{ "rain",			"Rain",			1000,	2000,	1.2f,	80,		100,	{ 0.5f, 0.5f, 0.5f, 0.5f },		1 },
	{ "heavyrain",		"Heavy rain",	1000,	2800,	1.2f,	80,		15,		{ 0.5f, 0.5f, 0.5f, 0.5f },		1 },
	{ "acidrain",		"Acid rain",	1000,	2000,	2.0f,	80,		100,	{ 0.34f, 0.7f, 0.34f, 0.7f },	1 },
	{ "snow",			"Snow",			1000,	300,	1.0f,	1,		10,		{ 0.75f, 0.75f, 0.75f, 0.75f },	1 },
	{ "spacedust",		"Space dust",	1000,	0,		1.2f,	1.2f,	10,		{ 0.75f, 0.75f, 0.75f, 0.75f },	1 },
	{ "sand",			"Sand",			400,	0,		70,		70,		5,		{ 0.9f, 0.6f, 0.0f, 0.5f },		0 },
	{ "fog",			"Fog clouds",	60,		0,		70,		70,		5,		{ 0.2f, 0.2f, 0.2f, 0.2f },		1 },
	{ "heavyrainfog",	"Rain fog",		70,		0,		100,	100,	1,		{ 0.3f, 0.3f, 0.3f, 0.3f },		1 },
	{ "light_fog",		"Light fog",	40,		0,		100,	100,	0.1f,	{ 0.19f, 0.6f, 0.7f, 0.12f },	1 },
};
#define ME_NUM_WEATHERS		( (int)ARRAY_LEN( meWeathers ) )

static int ME_WeatherIndex( const char *command ) {
	for ( int i = 0; i < ME_NUM_WEATHERS; i++ ) {
		if ( !Q_stricmp( meWeathers[i].command, command ) )
			return i;
	}
	return 1;		// rain
}

// what can be chosen
typedef enum {
	ME_SEL_NONE,
	ME_SEL_ENT,			// one of the map's own
	ME_SEL_ITEM,		// one of ours
	ME_SEL_STYLE,
	ME_SEL_PROP,		// a prop of the map's, not lifted yet
	ME_SEL_FOG
} meSelKind_t;

typedef enum {
	ME_ENT_POINT,
	ME_ENT_TRIGGER,
	ME_ENT_BRUSH
} meEntKind_t;

// the map's entities, from the bsp's entity string
typedef struct {
	int			ofs;				// where its { is in the string
	char		classname[48];
	char		targetname[48];
	int			kind;
	int			bmodel;				// its *N, 0 for none
	qboolean	hasOrigin;
	vec3_t		origin;
	vec3_t		mins, maxs;			// in the world, for a brush entity
	qboolean	hidden;
} meEnt_t;

typedef enum {
	ME_ITEM_MODEL,
	ME_ITEM_LIGHT,
	ME_ITEM_PROP,		// a prop of the map's, lifted out
	ME_ITEM_SPEAKER,	// a sound playing round and round
	ME_ITEM_FOG,		// a fog volume of ours: a box, its colour, how thick
	ME_ITEM_WEATHER,	// weather of ours: rain, snow, sand... falling in a box
	ME_ITEM_BRUSH		// a brush of ours: faces of planes, drawn as a model of its own
} meItemKind_t;

// a brush's shapes; one from the map's is only its planes
typedef enum {
	ME_SHAPE_BOX,
	ME_SHAPE_WEDGE,
	ME_SHAPE_CYLINDER,
	ME_SHAPE_STAIRS,
	ME_SHAPE_CUSTOM,
	ME_NUM_SHAPES
} meShape_t;

// a face of a brush of ours: its plane in the brush's own space (inside is behind it), the convex
// part it bounds, its texture (one of me.bShaders) and how that's laid on it: scale X and Y (units a
// texel), shift X and Y (texels), turned (degrees)
typedef struct {
	float		plane[4];
	byte		part;
	byte		shader;
	float		tex[5];
} meFace_t;

typedef struct {
	int			kind;
	vec3_t		org;

	// a model
	char		model[MAX_QPATH];	// "models/....md3"
	vec3_t		ang;
	float		scale;
	qhandle_t	h;
	qboolean	registered;

	// a light; it follows a light style unless that's -1
	vec3_t		color;
	float		radius;
	int			style;

	// a speaker: its sound, heard everywhere or fading with distance, playing or not
	char		noise[MAX_QPATH];
	qboolean	global;
	qboolean	off;
	sfxHandle_t	sfx;
	qboolean	sfxRegistered;

	// a fog volume: a box that size either way from org, its colour as a light's, and how deep
	// it takes to see nothing through it
	vec3_t		size;
	float		fogDepth;

	// weather: its kind (meWeathers) in the box size either way from org, and how it falls: its
	// particles, their colour (color, and wAlpha), size, pull down, fading in and out, blending
	// (additive or not), a wind of its own, and whether only where the map is outdoors in it too
	int			wType;
	int			wCount;
	float		wGravity, wWidth, wHeight, wFade, wAlpha;
	int			wBlend;
	vec3_t		wWind;
	qboolean	wOutside;

	// a map prop: the pieces it's found from, surface and triangle, where it was, and
	// whether it's gone; org, ang and scale are a model's
	int			seeds[ME_MAX_SEEDS][2];
	int			numSeeds;
	vec3_t		pivot;
	qboolean	removed;

	// a brush: its shape, made from size (its whole width, depth and height, org at its bottom
	// middle) and bSides (a cylinder's sides, stairs' steps); the map's brush it
	// was made from (-1 none: that one's hidden by a prop of its own); its faces; the key, time and
	// box in its own space of the model made of them
	int			bShape, bSides;
	int			bFrom;
	int			numFaces;
	meFace_t	faces[ME_MAX_BFACES];
	unsigned	bKey;
	int			bTime;
	vec3_t		bMins, bMaxs;
} meItem_t;

// a triangle of the world: its surface, which of the surface's it is, and its corners
typedef struct {
	int			surf, local;
	int			v[3];
} meTri_t;

// a corner where it is, to find the triangles that share it
typedef struct {
	int			x, y, z;
	int			tri;
} meVertKey_t;

typedef struct {
	qboolean	override;
	char		pattern[MAX_QPATH];	// a dark .. z full, one letter each 50 ms
	vec3_t		color;

	// the map's surfaces lit by it
	int			surfaces;
	vec3_t		mins, maxs;
} meStyle_t;

// a fog of the map's: as the map has it, and ours over it
typedef struct {
	vec3_t		mapColor;
	float		mapDepth;
	vec3_t		mins, maxs;
	qboolean	override;
	vec3_t		color;
	float		depth;				// how deep it takes to see nothing through it
} meFog_t;

typedef struct {
	const char	*name;
	const char	*pattern;
} meStylePreset_t;

static const meStylePreset_t meStylePresets[] = {
	{ "Steady",		"z" },
	{ "Off",		"a" },
	{ "Half",		"m" },
	{ "Flicker",	"mmnmmommommnonmmonqnmmo" },
	{ "Candle",		"mmmmmaaaaammmmmaaaaaabcdefgabcdefg" },
	{ "Pulse",		"abcdefghijklmnopqrstuvwxyzyxwvutsrqponmlkjihgfedcb" },
	{ "Strobe",		"mamamamamama" },
	{ "Blink",		"zzzzzzzzzzaaaaaaaaaa" },
};

// a style's colour and pattern together, for the whole map's light most of all
typedef struct {
	const char	*name;
	vec3_t		color;
	const char	*pattern;
} meStyleLook_t;

static const meStyleLook_t meStyleLooks[] = {
	{ "Normal",		{ 1.0f, 1.0f, 1.0f },		"z" },
	{ "Dim",		{ 0.55f, 0.55f, 0.55f },	"z" },
	{ "Night",		{ 0.3f, 0.36f, 0.6f },		"z" },
	{ "Dusk",		{ 1.0f, 0.62f, 0.42f },		"z" },
	{ "Alarm",		{ 1.0f, 0.22f, 0.18f },		"mnopqrstuvwxyzyxwvutsrqpon" },
	{ "Blackout",	{ 1.0f, 1.0f, 1.0f },		"b" },
	{ "Storm",		{ 0.45f, 0.5f, 0.65f },		"jjjjjjjjjjjjjjjjjjjjzjzjjjjjjjjjjjjjjjj" },
	{ "Eerie",		{ 0.45f, 0.9f, 0.6f },		"kklmnmlkkjjkllmnnmlk" },
};

static const vec3_t meLightColors[] = {
	{ 1.0f, 1.0f, 1.0f },
	{ 1.0f, 0.8f, 0.55f },
	{ 0.6f, 0.75f, 1.0f },
	{ 1.0f, 0.2f, 0.15f },
	{ 0.2f, 1.0f, 0.3f },
	{ 0.2f, 0.4f, 1.0f },
	{ 1.0f, 0.4f, 1.0f },
};

// a text box being typed in
typedef enum {
	ME_FIELD_NONE,
	ME_FIELD_FILTER,		// the map's entities, by class or name
	ME_FIELD_SEARCH,		// the models
	ME_FIELD_PATTERN,		// a light style's
	ME_FIELD_LAYOUT,		// a layout's name
	ME_FIELD_SOUND,			// a speaker's sound
	ME_FIELD_LOCKNAME,		// a lock's name
	ME_FIELD_TEXTURE,		// a texture to give the picked surfaces
	ME_FIELD_BTEXTURE,		// a texture to give a brush's faces
	ME_FIELD_GROW			// a sprite image to grow on them
} meField_t;

typedef struct {
	qboolean	open;
	int			font;
	int			tab;

	// the map the edits are for, "" before one is loaded
	char		map[MAX_QPATH];
	qboolean	reparse;			// the cgame restarted: the map's own are read again
	const char	*entString;
	meEnt_t		ents[ME_MAX_ENTS];
	int			numEnts;
	qboolean	showTriggers, showBrushes, showPoints;
	char		filter[32];
	int			entScroll;
	char		kv[ME_MAX_KV][2][MAX_QPATH];
	int			numKv, kvScroll, kvEnt;

	// ours
	meItem_t	items[ME_MAX_ITEMS];
	int			numItems;
	int			itemScroll[ME_NUM_TABS];
	meStyle_t	styles[MAX_LIGHT_STYLES];
	qboolean	allStyles;
	int			styleScroll;
	int			flashStyle, flashUntil;
	meFog_t		fogs[ME_MAX_FOGS];	// 1 on, as the renderer counts them
	int			numFogs, globalFog;
	qboolean	fogsRead, fogsDirty, fogsShown;
	int			fogScroll;
	qboolean	fogAdded;			// the tab shows ours, not the map's
	unsigned	fogItemsSum;		// ours as they were last applied
	unsigned	weatherSum;			// our weather as it was last given the renderer, 0 none
	qboolean	weatherApplied;		// ours is in the renderer, over the map's own
	unsigned	cineFogKey;			// a cinematic's fog as it was last applied
	qhandle_t	hidden[ME_MAX_HIDDEN];
	int			numHidden;
	qboolean	dirty;

	int			selKind, sel;
	int			hoverKind, hover;
	qboolean	grabbing;
	vec3_t		grabFrom;

	// the free camera
	vec3_t		camOrg, camAng;
	float		camFov;
	qboolean	flying;
	qboolean	held[MAX_KEYS];
	int			lastFrameTime;
	qboolean	haveAim;
	vec3_t		aim, aimNormal;

	// the player's view, to start from
	qboolean	havePlayerView;
	vec3_t		playerOrg, playerAng;

	// input; clicks and the wheel go to the control drawn under them
	float		cursorX, cursorY;
	qboolean	click;
	float		clickX, clickY;
	int			wheel;
	int			field;

	// models to choose from
	qboolean	indexed;
	char		*names[ME_MAX_NAMES];
	int			numNames;
	int			poolUsed;
	char		search[48];
	int			searchScroll;
	char		pickModel[MAX_QPATH];

	// sounds and music to choose from
	qboolean	soundsIndexed;
	char		*sounds[ME_MAX_SOUNDS];
	int			numSounds;
	int			soundPoolUsed;
	int			soundScroll;

	// the view drawn, for picking and labels
	qboolean	haveView;
	vec3_t		viewOrg;
	vec3_t		viewAxis[3];
	float		viewFovX, viewFovY;

	// the world's triangles, for its props
	vec3_t		*bspVerts;
	int			numBspVerts;
	meTri_t		*tris;
	int			numTris;
	int			*surfFirstTri;		// -1 for a surface that isn't in it
	int			numBspSurfs;
	meVertKey_t	*keys;
	int			numKeys;
	int			*triStamp;
	int			stamp;
	byte		*triTaken;			// by a lifted prop
	int			*compTris;			// what was found last
	int			numCompTris;
	qboolean	propsDirty, propsShown;

	// textures: each surface's shader in the bsp (-1 one that can't take another), its corners,
	// and the texture it's given (0 none, else 1 + one of texNames)
	int			numTexSurfs;
	int			*surfShader;
	char		( *bspShaders )[MAX_QPATH];
	int			numBspShaders;
	vec3_t		*texVerts;
	int			*surfFirstVert, *surfNumVert;
	short		( *surfGrid )[2];		// a curve's control points across and down, 0 0 for the rest
	meVertKey_t	*surfKeys;				// the surfaces' corners, sorted; .tri is the surface
	int			numSurfKeys;
	int			( *patchTris )[4];		// a curve's triangles from its control points: surface, corners
	int			numPatchTris;
	short		*surfTex;
	byte		*texPicked;
	int			numTexPicked;
	char		texNames[ME_MAX_TEXNAMES][ME_TEX_NAME_LEN];
	int			numTexNames;
	int			texMode;				// what a click takes: 0 the surface, 1 its texture joined to it, 2 all its texture
	char		texSearch[MAX_QPATH];
	int			texScroll, texSwapScroll;
	qboolean	texDirty, texShown;
	char		texPreview[ME_TEX_NAME_LEN];	// shown on the picked surfaces, not kept yet; "" none
	int			texPage;				// the list gives 0 the texture, 1 the sprite growing on it
	char		texGrow[MAX_QPATH];		// the sprite image growing on them, "" none
	int			growWidth, growHeight, growSpacing;
	int			texHover;				// the surface under the cursor, -1 none
	int			*texHoverSet;			// what a click there would take
	int			numTexHover;
	float		texHoverKey[9];			// the cursor, camera and mode it was found for

	// the world's solid brushes, to take one whole: their planes, and boxes to skip them by
	float		( *brushPlanes )[4];
	int			*brushFirst, *brushNum;
	vec3_t		*brushMins, *brushMaxs;
	int			numBrushes;
	int			candBrush;			// the brush under the last click, -1 none
	int			*brushSideShader;	// each plane's texture, one of bspShaders

	// brushes of ours: the textures on their faces, by number; the shape Add makes; the grid moves
	// and sizes snap to (0 none); the panel's page (0 the shape, 1 its faces); the faces picked and
	// whose; the texture search and the last given; the handle dragged (-1 none), from where, which
	// way, and the brush as it was then
	char		bShaders[ME_MAX_BSHADERS][MAX_QPATH];
	int			numBShaders;
	int			bAddShape, grid, bPage;
	unsigned long long bFaces;
	int			bFacesOf;
	char		bTexSearch[MAX_QPATH], bLastTex[MAX_QPATH];
	int			bTexScroll;
	int			bDrag;
	vec3_t		bDragFrom, bDragDir;
	float		bDragT0;
	meItem_t	bDragItem;

	// the arrows on what's chosen: the one pointed at, the one dragged and from where
	int			gizmoAxis, dragAxis;
	vec3_t		dragFrom;
	float		dragT0;

	// opened from the storyteller to click a trigger for a step: 0 a map trigger, 1 a door or
	// button; -1 not
	int			storyPick;

	// a prop chosen in the map, not lifted yet
	int			candSeeds[ME_MAX_SEEDS][2];
	int			numCandSeeds;
	int			candTris;
	vec3_t		candMins, candMaxs;

	int			numLines;
	char		message[MAX_STRING_CHARS];
	int			messageTime;

	// layouts: edits kept by name, the panel showing them in place of a tab
	qboolean	showLayouts;
	char		layoutName[MAX_QPATH];
	char		layouts[ME_MAX_LAYOUTS][MAX_QPATH];

	// a cinematic's layout shown meanwhile, and what was shown before it, kept to put back
	char		cineLayout[MAX_QPATH];
	qboolean	cineKept, cineWasShared, cineWasDirty;
	char		cineWasName[MAX_QPATH];
	int			numLayouts, layoutScroll, layoutSel;
	int			confirmTime;

	// shared: ours going out, a paced hook at a time; someone's coming in
	char		share[ME_MAX_SHARE][ME_SHARE_LEN + 64];
	int			numShare, shareSent, nextShare;
	int			shareId;			// ours, left alone when it comes back
	qboolean	shared;				// what's shown is someone's, not ours
	int			rxId, rxParts, rxGot;
	char		rxBuf[ME_SHARE_BUF];
	int			rxLen;
} meState_t;

static meState_t me;
static char meNamePool[ME_NAME_POOL];
static char meSoundPool[ME_SOUND_POOL];
static cvar_t *rpc_mapEdits;
static cvar_t *rpc_mapShare;

static vec4_t meWhite		= { 1.0f, 1.0f, 1.0f, 1.0f };
static vec4_t mePanel		= { 0.0f, 0.0f, 0.0f, 0.7f };
static vec4_t mePanelLight	= { 0.15f, 0.15f, 0.15f, 0.85f };
static vec4_t meFocus		= { 0.1f, 0.2f, 0.3f, 0.9f };
static vec4_t meHighlight	= { 0.2f, 0.45f, 0.8f, 0.85f };
static vec4_t meHoverBox	= { 0.28f, 0.28f, 0.28f, 0.9f };
static vec4_t meBorder		= { 0.5f, 0.5f, 0.5f, 0.8f };
static vec4_t meDim			= { 0.65f, 0.65f, 0.65f, 1.0f };
static vec4_t mePanelOpaque	= { 0.05f, 0.05f, 0.05f, 0.95f };	// a box over the rest, which would show through

static const byte meTriggerColor[4]	= { 255, 140, 30, 255 };
static const byte meBrushColor[4]	= { 70, 140, 255, 255 };
static const byte mePointColor[4]	= { 90, 230, 110, 255 };
static const byte meHiddenColor[4]	= { 120, 120, 120, 160 };
static const byte meItemColor[4]	= { 60, 220, 255, 255 };
static const byte meSelColor[4]		= { 255, 255, 255, 255 };
static const byte meAimColor[4]		= { 255, 140, 40, 255 };
static const byte meReachColor[4]	= { 255, 255, 255, 70 };
static const byte meCandColor[4]	= { 255, 90, 200, 255 };
static const byte meSpeakerColor[4]	= { 190, 120, 255, 255 };
static const byte meLockedColor[4]	= { 255, 50, 50, 255 };
static const byte meAxisColors[3][4] = { { 255, 60, 60, 255 }, { 60, 230, 60, 255 }, { 70, 120, 255, 255 } };
static const byte meAxisLit[4]		= { 255, 230, 40, 255 };
static const vec3_t meAxes[3]		= { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

static int ME_Round( float f ) {
	return (int)( f < 0 ? f - 0.5f : f + 0.5f );
}

static void ME_Message( const char *text ) {
	Q_strncpyz( me.message, text, sizeof( me.message ) );
	me.messageTime = cls.realtime;
}

static void ME_Changed( void ) {
	me.dirty = qtrue;
}

// the edits show and run outside the editor too, unless rpc_mapEdits is off
static qboolean ME_Shown( void ) {
	return (qboolean)( me.open || ( rpc_mapEdits && rpc_mapEdits->integer ) );
}

static meItem_t *ME_SelectedItem( void ) {
	if ( me.selKind != ME_SEL_ITEM || me.sel < 0 || me.sel >= me.numItems )
		return NULL;
	return &me.items[me.sel];
}

static meEnt_t *ME_SelectedEnt( void ) {
	if ( me.selKind != ME_SEL_ENT || me.sel < 0 || me.sel >= me.numEnts )
		return NULL;
	return &me.ents[me.sel];
}

/*
===============================================================================

Locks: RPMod's rplock on the map's doors and triggers

Only a func_door or a trigger_multiple takes one. It's added by its targetname when every
entity with that name can take it (a pair of doors locks together), else by its entity
number, read from the baselines the server sent with the map. "rplock list" is read, its
reply kept out of the console, to show what's locked.

===============================================================================
*/

#define ME_MAX_LOCKS		256
#define ME_LOCK_HEADER		"List of all current locks in this map:"
#define ME_LOCK_LINE_GAP	1500	// ms between the list's lines before it's over
#define ME_LOCK_ASK_MS		3000	// the list asked for comes this soon
#define ME_LOCK_REPLY_MS	4000	// prints this soon after a command are its reply
#define ME_LOCK_QUEUE		8
#define ME_LOCK_NAME_LEN	64

typedef struct {
	int		num;
	int		rank;
	char	rankName[48];
	char	name[ME_LOCK_NAME_LEN];
	char	type[32];
	char	targetname[64];		// "" for none
} meLock_t;

static struct {
	meLock_t	locks[ME_MAX_LOCKS];
	int			numLocks;
	qboolean	haveList;			// read since the map came up
	int			askTime;			// the list asked for, its reply hidden; 0 not waiting
	qboolean	ours;				// the list being read was asked for here
	int			lineTime;			// the last of its lines, 0 not reading one
	char		queue[ME_LOCK_QUEUE][MAX_STRING_CHARS];	// out one at a time, as the server takes them
	int			numQueue;
	char		reply[MAX_STRING_CHARS];
	int			replyTime, sentTime;
	int			rank;				// what a lock is added with
	char		name[ME_LOCK_NAME_LEN];
	qboolean	showDoors, showTriggers, onlyLocked;
	int			scroll;
	int			confirmTime;		// "Remove every lock" armed
} ml;

static qboolean ME_LocksTab( void ) {
	return (qboolean)( me.open && me.tab == ME_TAB_LOCKS && !me.showLayouts );
}

static qboolean ME_IsDoor( const meEnt_t *e ) {
	return (qboolean)!Q_stricmp( e->classname, "func_door" );
}

static qboolean ME_Lockable( const meEnt_t *e ) {
	return (qboolean)( ME_IsDoor( e ) || !Q_stricmp( e->classname, "trigger_multiple" ) );
}

// its number on the server, from the baselines or what's in view; -1 not known
static int ME_EntNumber( const meEnt_t *e ) {
	if ( !e->bmodel )
		return -1;
	for ( int i = MAX_CLIENTS; i < MAX_GENTITIES; i++ ) {
		const entityState_t *b = &cl.entityBaselines[i];

		if ( b->number == i && b->solid == SOLID_BMODEL && b->modelindex == e->bmodel )
			return i;
	}
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];

		if ( es->solid == SOLID_BMODEL && es->modelindex == e->bmodel )
			return es->number;
	}
	return -1;
}

// how many share its targetname, and whether every one of them takes a lock
static int ME_NamedAlike( const meEnt_t *e, qboolean *allLockable ) {
	int count = 0;

	*allLockable = qtrue;
	if ( !e->targetname[0] )
		return 0;
	for ( int i = 0; i < me.numEnts; i++ ) {
		if ( Q_stricmp( me.ents[i].targetname, e->targetname ) )
			continue;
		count++;
		if ( !ME_Lockable( &me.ents[i] ) )
			*allLockable = qfalse;
	}
	return count;
}

// what rplock is given for it: its targetname, or its number; NULL when neither will do
static const char *ME_LockTarget( const meEnt_t *e ) {
	qboolean allLockable;
	int num;

	if ( ME_NamedAlike( e, &allLockable ) && allLockable )
		return va( "%s", e->targetname );
	num = ME_EntNumber( e );
	return num >= 0 ? va( "%i", num ) : NULL;
}

// its lock in the list read, NULL none
static const meLock_t *ME_FindLock( const meEnt_t *e ) {
	const int num = ME_EntNumber( e );

	for ( int i = 0; i < ml.numLocks; i++ ) {
		const meLock_t *l = &ml.locks[i];

		if ( num >= 0 ? l->num == num : ( e->targetname[0] && !Q_stricmp( l->targetname, e->targetname ) && !Q_stricmp( l->type, e->classname ) ) )
			return l;
	}
	return NULL;
}

static const char *ME_RankLabel( int rank, const char *rankName ) {
	if ( rank < 0 )
		return "no one";
	if ( rankName && rankName[0] )
		return va( "rank %i, %s", rank, rankName );
	return rank ? va( "rank %i", rank ) : "rank 0, no rank";
}

// a command for the server, after the ones waiting; opened from the storyteller, a lock goes
// in the story instead. The list and trace are never a step
static void ME_LockSend( const char *cmd ) {
	const qboolean story = (qboolean)( Q_stricmpn( cmd, "rplock list", 11 ) && Q_stricmpn( cmd, "rplock trace", 12 ) );

	if ( story && CL_Storyteller_Capture( cmd ) ) {
		ME_Message( S_COLOR_GREEN "Put in the story" );
		return;
	}
	for ( int i = 0; i < ml.numQueue; i++ ) {
		if ( !Q_stricmp( ml.queue[i], cmd ) )
			return;
	}
	if ( ml.numQueue >= ME_LOCK_QUEUE ) {
		ME_Message( S_COLOR_YELLOW "Still sending the last ones" );
		return;
	}
	Q_strncpyz( ml.queue[ml.numQueue++], cmd, sizeof( ml.queue[0] ) );
	// what's locked now, once it's done
	if ( story && ml.numQueue < ME_LOCK_QUEUE )
		Q_strncpyz( ml.queue[ml.numQueue++], "rplock list", sizeof( ml.queue[0] ) );
}

// every frame: the next command once the server's flood protection takes it
static void ME_RunLocks( void ) {
	if ( ml.askTime && cls.realtime - ml.askTime > ME_LOCK_ASK_MS )
		ml.askTime = 0;
	if ( !ml.numQueue || cls.state != CA_ACTIVE || !CL_NpcWalk_CanSend() )
		return;
	CL_AddReliableCommand( ml.queue[0], qfalse );
	if ( !Q_stricmp( ml.queue[0], "rplock list" ) ) {
		ml.askTime = cls.realtime;
	} else {
		ml.sentTime = cls.realtime;
		Com_Printf( S_COLOR_GREEN "Map editor: " S_COLOR_WHITE "%s\n", ml.queue[0] );
	}
	ml.numQueue--;
	memmove( ml.queue[0], ml.queue[1], ml.numQueue * sizeof( ml.queue[0] ) );
}

// " 123: rank: 3 (Captain), name: Bridge, type: func_door, target name: bridgedoor"
static qboolean ME_ParseLock( const char *line ) {
	const char *open, *name, *type, *target, *p;
	meLock_t *l;
	int num, rank;

	if ( sscanf( line, "%d: rank: %d", &num, &rank ) != 2 || !( open = strchr( line, '(' ) ) || !( name = strstr( open, "), name: " ) ) )
		return qfalse;
	// the last ones: a lock's name could have them in it
	for ( type = NULL, p = name; ( p = strstr( p, ", type: " ) ) != NULL; p++ )
		type = p;
	for ( target = NULL, p = name; ( p = strstr( p, ", target name: " ) ) != NULL; p++ )
		target = p;
	if ( !type || !target || target < type || ml.numLocks >= ME_MAX_LOCKS )
		return qfalse;
	l = &ml.locks[ml.numLocks++];
	l->num = num;
	l->rank = rank;
	Q_strncpyz( l->rankName, open + 1, Com_Clampi( 1, sizeof( l->rankName ), (int)( name - open ) ) );
	Q_strncpyz( l->name, name + 9, Com_Clampi( 1, sizeof( l->name ), (int)( type - name - 9 ) + 1 ) );
	Q_strncpyz( l->type, type + 8, Com_Clampi( 1, sizeof( l->type ), (int)( target - type - 8 ) + 1 ) );
	Q_strncpyz( l->targetname, target + 15, sizeof( l->targetname ) );
	if ( !Q_stricmp( l->name, "<unnamed>" ) )
		l->name[0] = '\0';
	if ( !Q_stricmp( l->targetname, "<none>" ) )
		l->targetname[0] = '\0';
	return qtrue;
}

// every server print on its way to the cgame: rplock list read, and hidden when asked for here;
// qtrue keeps it out of the console
qboolean CL_MapEditor_ServerPrint( const char *text ) {
	char buf[MAX_STRING_CHARS], *line, *next;
	qboolean swallow = qtrue, any = qfalse;

	Q_strncpyz( buf, text, sizeof( buf ) );
	for ( line = buf; line; line = next ) {
		next = strchr( line, '\n' );
		if ( next )
			*next++ = '\0';
		Q_StripColor( line );
		while ( *line == ' ' || *line == '\t' )
			line++;
		for ( int len = strlen( line ); len > 0 && ( line[len - 1] == ' ' || line[len - 1] == '\r' ); len-- )
			line[len - 1] = '\0';
		if ( !line[0] )
			continue;
		any = qtrue;
		if ( !Q_stricmpn( line, ME_LOCK_HEADER, strlen( ME_LOCK_HEADER ) ) ) {
			// a list someone typed for is read too, and shown
			ml.ours = (qboolean)( ml.askTime != 0 );
			ml.askTime = 0;
			ml.lineTime = cls.realtime;
			ml.numLocks = 0;
			ml.haveList = qtrue;
		} else if ( ml.lineTime && cls.realtime - ml.lineTime < ME_LOCK_LINE_GAP && ( ME_ParseLock( line ) || !Q_stricmp( line, "None." ) ) ) {
			ml.lineTime = cls.realtime;
		} else {
			ml.lineTime = 0;
			swallow = qfalse;
			if ( cls.realtime - ml.sentTime < ME_LOCK_REPLY_MS ) {
				Q_strncpyz( ml.reply, line, sizeof( ml.reply ) );
				ml.replyTime = cls.realtime;
			}
			continue;
		}
		if ( !ml.ours )
			swallow = qfalse;
	}
	return (qboolean)( any && swallow );
}


// the Locks tab shows what takes a lock, doors and triggers as asked
static qboolean ME_LockShown( const meEnt_t *e ) {
	if ( !ME_Lockable( e ) )
		return qfalse;
	return ME_IsDoor( e ) ? ml.showDoors : ml.showTriggers;
}

static char *ME_LockNameBuffer( int *size ) {
	*size = sizeof( ml.name );
	return ml.name;
}

// opened from a storyteller step to click its trigger: 0 a map trigger, 1 a door or button
void CL_MapEditor_PickForStory( int kind ) {
	CL_MapEditor_Open();
	if ( !me.open )
		return;
	me.storyPick = kind;
	me.tab = ME_TAB_MAP;
	me.showLayouts = qfalse;
	me.showTriggers = me.showBrushes = qtrue;
	me.selKind = ME_SEL_NONE;
	me.sel = -1;
	me.grabbing = qfalse;
}

// opened from a storyteller step: Lock and Unlock go in the story, not to the server
void CL_MapEditor_OpenForStory( void ) {
	CL_MapEditor_Open();
	if ( !me.open )
		return;
	me.tab = ME_TAB_LOCKS;
	me.showLayouts = qfalse;
	ME_Message( S_COLOR_GREEN "For the story: Lock and Unlock go in it as steps, not to the server" );
}


static int ME_ItemTab( int kind ) {
	return kind == ME_ITEM_MODEL || kind == ME_ITEM_PROP ? ME_TAB_MODELS : kind == ME_ITEM_BRUSH ? ME_TAB_BRUSHES : kind == ME_ITEM_LIGHT ? ME_TAB_LIGHTS
		: kind == ME_ITEM_SPEAKER ? ME_TAB_SOUNDS : kind == ME_ITEM_WEATHER ? ME_TAB_WEATHER : ME_TAB_FOG;
}

static int ME_TabItemKind( int tab ) {
	return tab == ME_TAB_MODELS ? ME_ITEM_MODEL : tab == ME_TAB_BRUSHES ? ME_ITEM_BRUSH : tab == ME_TAB_LIGHTS ? ME_ITEM_LIGHT : tab == ME_TAB_SOUNDS ? ME_ITEM_SPEAKER
		: tab == ME_TAB_WEATHER ? ME_ITEM_WEATHER : ME_ITEM_FOG;
}

// a weather of a kind as it falls by itself
static void ME_WeatherDefaults( meItem_t *it, int type ) {
	type = Com_Clampi( 0, ME_NUM_WEATHERS - 1, type );
	it->wType = type;
	it->wCount = meWeathers[type].count;
	it->wGravity = meWeathers[type].gravity;
	it->wWidth = meWeathers[type].width;
	it->wHeight = meWeathers[type].height;
	it->wFade = meWeathers[type].fade;
	VectorCopy( meWeathers[type].color, it->color );
	it->wAlpha = meWeathers[type].color[3];
	it->wBlend = meWeathers[type].blend;
}

/*
===============================================================================

The map's own entities

===============================================================================
*/

static void ME_ParseVector( const char *s, vec3_t v ) {
	VectorClear( v );
	sscanf( s, "%f %f %f", &v[0], &v[1], &v[2] );
}

static void ME_ParseEnts( void ) {
	const char *p = CM_EntityString(), *start;
	const int numModels = CM_NumInlineModels();
	char key[MAX_TOKEN_CHARS], *token;

	me.entString = p;
	me.numEnts = 0;
	me.kvEnt = -1;
	if ( !p )
		return;
	COM_BeginParseSession( "mapedit" );
	while ( me.numEnts < ME_MAX_ENTS ) {
		meEnt_t *e = &me.ents[me.numEnts];

		start = p;
		token = COM_ParseExt( &p, qtrue );
		if ( !token[0] || strcmp( token, "{" ) )
			break;
		memset( e, 0, sizeof( *e ) );
		while ( *start && *start != '{' )
			start++;
		e->ofs = start - me.entString;
		for ( ;; ) {
			token = COM_ParseExt( &p, qtrue );
			if ( !token[0] || !strcmp( token, "}" ) )
				break;
			Q_strncpyz( key, token, sizeof( key ) );
			token = COM_ParseExt( &p, qtrue );
			if ( !Q_stricmp( key, "classname" ) )
				Q_strncpyz( e->classname, token, sizeof( e->classname ) );
			else if ( !Q_stricmp( key, "targetname" ) )
				Q_strncpyz( e->targetname, token, sizeof( e->targetname ) );
			else if ( !Q_stricmp( key, "origin" ) ) {
				ME_ParseVector( token, e->origin );
				e->hasOrigin = qtrue;
			} else if ( !Q_stricmp( key, "model" ) && token[0] == '*' )
				e->bmodel = atoi( token + 1 );
		}
		if ( e->bmodel > 0 && e->bmodel < numModels ) {
			CM_ModelBounds( CM_InlineModel( e->bmodel ), e->mins, e->maxs );
			// with an origin the brushes are around it
			if ( e->hasOrigin ) {
				VectorAdd( e->mins, e->origin, e->mins );
				VectorAdd( e->maxs, e->origin, e->maxs );
			}
			e->kind = Q_stricmpn( e->classname, "trigger_", 8 ) ? ME_ENT_BRUSH : ME_ENT_TRIGGER;
		} else {
			e->bmodel = 0;
			e->kind = Q_stricmpn( e->classname, "trigger_", 8 ) ? ME_ENT_POINT : ME_ENT_TRIGGER;
		}
		me.numEnts++;
	}
}

// the chosen entity's keys, read again from the string
static void ME_ReadKeys( int index ) {
	const char *p;
	char *token;

	me.numKv = 0;
	me.kvScroll = 0;
	me.kvEnt = index;
	if ( index < 0 || index >= me.numEnts || me.entString != CM_EntityString() )
		return;
	p = me.entString + me.ents[index].ofs;
	COM_BeginParseSession( "mapedit" );
	token = COM_ParseExt( &p, qtrue );
	if ( strcmp( token, "{" ) )
		return;
	while ( me.numKv < ME_MAX_KV ) {
		token = COM_ParseExt( &p, qtrue );
		if ( !token[0] || !strcmp( token, "}" ) )
			break;
		Q_strncpyz( me.kv[me.numKv][0], token, MAX_QPATH );
		token = COM_ParseExt( &p, qtrue );
		Q_strncpyz( me.kv[me.numKv][1], token, MAX_QPATH );
		me.numKv++;
	}
}

static void ME_EntCenter( const meEnt_t *e, vec3_t out ) {
	if ( e->bmodel ) {
		VectorAdd( e->mins, e->maxs, out );
		VectorScale( out, 0.5f, out );
	} else {
		VectorCopy( e->origin, out );
	}
}

static qboolean ME_EntDrawn( const meEnt_t *e ) {
	if ( !e->bmodel && !e->hasOrigin )
		return qfalse;
	// the Locks tab: what takes a lock, nothing else
	if ( ME_LocksTab() )
		return ME_LockShown( e );
	if ( e->kind == ME_ENT_TRIGGER )
		return me.showTriggers;
	if ( e->kind == ME_ENT_BRUSH )
		return me.showBrushes;
	return me.showPoints;
}

static qboolean ME_EntMatches( const meEnt_t *e ) {
	char lower[64], name[96];

	if ( !me.filter[0] )
		return qtrue;
	Q_strncpyz( lower, me.filter, sizeof( lower ) );
	Q_strlwr( lower );
	Com_sprintf( name, sizeof( name ), "%s %s", e->classname, e->targetname );
	Q_strlwr( name );
	return (qboolean)( strstr( name, lower ) != NULL );
}

// a brush entity hidden here: the cgame's drawing of it is left out
static void ME_RebuildHidden( void ) {
	me.numHidden = 0;
	for ( int i = 0; i < me.numEnts && me.numHidden < ME_MAX_HIDDEN; i++ ) {
		if ( me.ents[i].hidden && me.ents[i].bmodel )
			me.hidden[me.numHidden++] = re->RegisterModel( va( "*%i", me.ents[i].bmodel ) );
	}
}

/*
===============================================================================

The map's props: the world's triangles, and which are joined

===============================================================================
*/

static void ME_FreeTris( void ) {
	void **mem[] = { (void **)&me.bspVerts, (void **)&me.tris, (void **)&me.surfFirstTri, (void **)&me.keys,
		(void **)&me.triStamp, (void **)&me.triTaken, (void **)&me.compTris, (void **)&me.brushPlanes, (void **)&me.brushFirst,
		(void **)&me.brushNum, (void **)&me.brushMins, (void **)&me.brushMaxs, (void **)&me.surfShader, (void **)&me.bspShaders,
		(void **)&me.texVerts, (void **)&me.surfFirstVert, (void **)&me.surfNumVert, (void **)&me.surfGrid, (void **)&me.surfKeys,
		(void **)&me.patchTris, (void **)&me.surfTex, (void **)&me.texPicked, (void **)&me.texHoverSet, (void **)&me.brushSideShader };

	for ( int i = 0; i < (int)ARRAY_LEN( mem ); i++ ) {
		if ( *mem[i] )
			Z_Free( *mem[i] );
		*mem[i] = NULL;
	}
	me.numBspVerts = me.numTris = me.numBspSurfs = me.numKeys = me.numCompTris = 0;
	me.numBrushes = 0;
	me.numCandSeeds = 0;
	me.candBrush = -1;
	me.numTexSurfs = me.numBspShaders = me.numSurfKeys = me.numPatchTris = me.numTexPicked = me.numTexHover = 0;
	me.texHover = -1;
}

static void ME_KeyFor( const vec3_t p, meVertKey_t *k ) {
	// an eighth of a unit apart is the same corner
	k->x = ME_Round( p[0] * 8.0f );
	k->y = ME_Round( p[1] * 8.0f );
	k->z = ME_Round( p[2] * 8.0f );
}

static int ME_CompareKey( const meVertKey_t *a, const meVertKey_t *b ) {
	if ( a->x != b->x )
		return a->x < b->x ? -1 : 1;
	if ( a->y != b->y )
		return a->y < b->y ? -1 : 1;
	if ( a->z != b->z )
		return a->z < b->z ? -1 : 1;
	return 0;
}

static int QDECL ME_CompareKeys( const void *a, const void *b ) {
	return ME_CompareKey( (const meVertKey_t *)a, (const meVertKey_t *)b );
}

static int QDECL ME_CompareInts( const void *a, const void *b ) {
	return *(const int *)a - *(const int *)b;
}

static qboolean ME_LumpOk( const dheader_t *header, int lump, int len, int size ) {
	const int ofs = LittleLong( header->lumps[lump].fileofs ), filelen = LittleLong( header->lumps[lump].filelen );

	return (qboolean)( ofs >= 0 && filelen >= 0 && ofs + filelen <= len && filelen % size == 0 );
}

// the world's flat and model triangles; curves and the sky aren't props
static void ME_BuildTris( const byte *buf, int len ) {
	const dheader_t *header = (const dheader_t *)buf;
	const dsurface_t *surfs;
	const drawVert_t *verts;
	const int *indexes;
	const dshader_t *shaders;
	const dmodel_t *world;
	int numIndexes, numShaders, first, last, count = 0;

	ME_FreeTris();
	if ( !ME_LumpOk( header, LUMP_SURFACES, len, sizeof( dsurface_t ) ) || !ME_LumpOk( header, LUMP_DRAWVERTS, len, sizeof( drawVert_t ) )
		|| !ME_LumpOk( header, LUMP_DRAWINDEXES, len, sizeof( int ) ) || !ME_LumpOk( header, LUMP_SHADERS, len, sizeof( dshader_t ) )
		|| !ME_LumpOk( header, LUMP_MODELS, len, sizeof( dmodel_t ) ) || !LittleLong( header->lumps[LUMP_MODELS].filelen ) )
		return;
	surfs = (const dsurface_t *)( buf + LittleLong( header->lumps[LUMP_SURFACES].fileofs ) );
	me.numBspSurfs = LittleLong( header->lumps[LUMP_SURFACES].filelen ) / sizeof( dsurface_t );
	verts = (const drawVert_t *)( buf + LittleLong( header->lumps[LUMP_DRAWVERTS].fileofs ) );
	me.numBspVerts = LittleLong( header->lumps[LUMP_DRAWVERTS].filelen ) / sizeof( drawVert_t );
	indexes = (const int *)( buf + LittleLong( header->lumps[LUMP_DRAWINDEXES].fileofs ) );
	numIndexes = LittleLong( header->lumps[LUMP_DRAWINDEXES].filelen ) / sizeof( int );
	shaders = (const dshader_t *)( buf + LittleLong( header->lumps[LUMP_SHADERS].fileofs ) );
	numShaders = LittleLong( header->lumps[LUMP_SHADERS].filelen ) / sizeof( dshader_t );
	world = (const dmodel_t *)( buf + LittleLong( header->lumps[LUMP_MODELS].fileofs ) );
	first = Com_Clampi( 0, me.numBspSurfs, LittleLong( world->firstSurface ) );
	last = Com_Clampi( first, me.numBspSurfs, first + LittleLong( world->numSurfaces ) );

	// which surfaces, and how many triangles
	me.surfFirstTri = (int *)Z_Malloc( Q_max( 1, me.numBspSurfs ) * sizeof( int ), TAG_GENERAL, qfalse );
	for ( int i = 0; i < me.numBspSurfs; i++ ) {
		const dsurface_t *ds = &surfs[i];
		const int type = LittleLong( ds->surfaceType ), shader = LittleLong( ds->shaderNum );
		const int fi = LittleLong( ds->firstIndex ), ni = LittleLong( ds->numIndexes );
		const int fv = LittleLong( ds->firstVert ), nv = LittleLong( ds->numVerts );

		me.surfFirstTri[i] = -1;
		if ( i < first || i >= last || ( type != MST_PLANAR && type != MST_TRIANGLE_SOUP ) )
			continue;
		if ( shader < 0 || shader >= numShaders || ( LittleLong( shaders[shader].surfaceFlags ) & ( SURF_SKY | SURF_NODRAW ) ) )
			continue;
		if ( fi < 0 || ni < 3 || fi + ni > numIndexes || fv < 0 || nv <= 0 || fv + nv > me.numBspVerts )
			continue;
		me.surfFirstTri[i] = count;
		count += ni / 3;
	}
	if ( !count ) {
		ME_FreeTris();
		return;
	}

	me.bspVerts = (vec3_t *)Z_Malloc( me.numBspVerts * sizeof( vec3_t ), TAG_GENERAL, qfalse );
	for ( int i = 0; i < me.numBspVerts; i++ ) {
		me.bspVerts[i][0] = LittleFloat( verts[i].xyz[0] );
		me.bspVerts[i][1] = LittleFloat( verts[i].xyz[1] );
		me.bspVerts[i][2] = LittleFloat( verts[i].xyz[2] );
	}
	me.tris = (meTri_t *)Z_Malloc( count * sizeof( meTri_t ), TAG_GENERAL, qfalse );
	me.keys = (meVertKey_t *)Z_Malloc( count * 3 * sizeof( meVertKey_t ), TAG_GENERAL, qfalse );
	me.triStamp = (int *)Z_Malloc( count * sizeof( int ), TAG_GENERAL, qtrue );
	me.triTaken = (byte *)Z_Malloc( count, TAG_GENERAL, qtrue );
	me.compTris = (int *)Z_Malloc( count * sizeof( int ), TAG_GENERAL, qfalse );
	me.stamp = 0;

	for ( int i = 0; i < me.numBspSurfs; i++ ) {
		const dsurface_t *ds = &surfs[i];
		const int fi = LittleLong( ds->firstIndex ), ni = LittleLong( ds->numIndexes );
		const int fv = LittleLong( ds->firstVert ), nv = LittleLong( ds->numVerts );

		if ( me.surfFirstTri[i] < 0 )
			continue;
		for ( int t = 0; t < ni / 3; t++ ) {
			meTri_t *tri = &me.tris[me.numTris];

			tri->surf = i;
			tri->local = t;
			for ( int c = 0; c < 3; c++ ) {
				const int v = LittleLong( indexes[fi + t * 3 + c] );

				tri->v[c] = fv + ( v >= 0 && v < nv ? v : 0 );
				ME_KeyFor( me.bspVerts[tri->v[c]], &me.keys[me.numKeys] );
				me.keys[me.numKeys++].tri = me.numTris;
			}
			me.numTris++;
		}
	}
	qsort( me.keys, me.numKeys, sizeof( me.keys[0] ), ME_CompareKeys );

	// the world's solid brushes, their planes and, from the planes along the axes, their boxes
	if ( ME_LumpOk( header, LUMP_PLANES, len, sizeof( dplane_t ) ) && ME_LumpOk( header, LUMP_BRUSHES, len, sizeof( dbrush_t ) )
		&& ME_LumpOk( header, LUMP_BRUSHSIDES, len, sizeof( dbrushside_t ) ) ) {
		const dplane_t *planes = (const dplane_t *)( buf + LittleLong( header->lumps[LUMP_PLANES].fileofs ) );
		const int numPlanes = LittleLong( header->lumps[LUMP_PLANES].filelen ) / sizeof( dplane_t );
		const dbrush_t *brushes = (const dbrush_t *)( buf + LittleLong( header->lumps[LUMP_BRUSHES].fileofs ) );
		const int numBrushLump = LittleLong( header->lumps[LUMP_BRUSHES].filelen ) / sizeof( dbrush_t );
		const dbrushside_t *sides = (const dbrushside_t *)( buf + LittleLong( header->lumps[LUMP_BRUSHSIDES].fileofs ) );
		const int numSides = LittleLong( header->lumps[LUMP_BRUSHSIDES].filelen ) / sizeof( dbrushside_t );
		const int fb = Com_Clampi( 0, numBrushLump, LittleLong( world->firstBrush ) );
		const int nb = Com_Clampi( 0, numBrushLump - fb, LittleLong( world->numBrushes ) );
		int total = 0, out = 0;

		for ( int i = 0; i < nb; i++ )
			total += Q_max( 0, LittleLong( brushes[fb + i].numSides ) );
		if ( nb > 0 && total > 0 ) {
			me.numBrushes = nb;
			me.brushPlanes = (float ( * )[4])Z_Malloc( total * sizeof( me.brushPlanes[0] ), TAG_GENERAL, qfalse );
			me.brushFirst = (int *)Z_Malloc( nb * sizeof( int ), TAG_GENERAL, qfalse );
			me.brushNum = (int *)Z_Malloc( nb * sizeof( int ), TAG_GENERAL, qtrue );
			me.brushMins = (vec3_t *)Z_Malloc( nb * sizeof( vec3_t ), TAG_GENERAL, qfalse );
			me.brushMaxs = (vec3_t *)Z_Malloc( nb * sizeof( vec3_t ), TAG_GENERAL, qfalse );
			me.brushSideShader = (int *)Z_Malloc( total * sizeof( int ), TAG_GENERAL, qfalse );
			for ( int i = 0; i < nb; i++ ) {
				const dbrush_t *db = &brushes[fb + i];
				const int shader = LittleLong( db->shaderNum ), first = LittleLong( db->firstSide ), n = LittleLong( db->numSides );
				const int contents = shader >= 0 && shader < numShaders ? LittleLong( shaders[shader].contentFlags ) : 0;

				me.brushFirst[i] = out;
				VectorSet( me.brushMins[i], -MAX_WORLD_COORD, -MAX_WORLD_COORD, -MAX_WORLD_COORD );
				VectorSet( me.brushMaxs[i], MAX_WORLD_COORD, MAX_WORLD_COORD, MAX_WORLD_COORD );
				if ( !( contents & CONTENTS_SOLID ) || first < 0 || n <= 0 || first + n > numSides )
					continue;
				for ( int k = 0; k < n && out < total; k++ ) {
					const int pn = LittleLong( sides[first + k].planeNum );
					float *pl;

					if ( pn < 0 || pn >= numPlanes )
						continue;
					me.brushSideShader[out] = LittleLong( sides[first + k].shaderNum );
					pl = me.brushPlanes[out++];
					pl[0] = LittleFloat( planes[pn].normal[0] );
					pl[1] = LittleFloat( planes[pn].normal[1] );
					pl[2] = LittleFloat( planes[pn].normal[2] );
					pl[3] = LittleFloat( planes[pn].dist );
					me.brushNum[i]++;
					for ( int a = 0; a < 3; a++ ) {
						if ( pl[a] == 1.0f )
							me.brushMaxs[i][a] = pl[3];
						else if ( pl[a] == -1.0f )
							me.brushMins[i][a] = -pl[3];
					}
				}
			}
		}
	}
}

// every surface the world draws, curves too, for the Textures tab: its shader, its corners
// and, for a curve, triangles of its control points to click it by
static void ME_BuildSurfData( const byte *buf, int len ) {
	const dheader_t *header = (const dheader_t *)buf;
	const dsurface_t *surfs;
	const drawVert_t *verts;
	const dshader_t *shaders;
	int numSurfs, numVerts, numKeys = 0, numPatchTris = 0;

	if ( !ME_LumpOk( header, LUMP_SURFACES, len, sizeof( dsurface_t ) ) || !ME_LumpOk( header, LUMP_DRAWVERTS, len, sizeof( drawVert_t ) )
		|| !ME_LumpOk( header, LUMP_SHADERS, len, sizeof( dshader_t ) ) )
		return;
	surfs = (const dsurface_t *)( buf + LittleLong( header->lumps[LUMP_SURFACES].fileofs ) );
	numSurfs = LittleLong( header->lumps[LUMP_SURFACES].filelen ) / sizeof( dsurface_t );
	verts = (const drawVert_t *)( buf + LittleLong( header->lumps[LUMP_DRAWVERTS].fileofs ) );
	numVerts = LittleLong( header->lumps[LUMP_DRAWVERTS].filelen ) / sizeof( drawVert_t );
	shaders = (const dshader_t *)( buf + LittleLong( header->lumps[LUMP_SHADERS].fileofs ) );
	me.numBspShaders = LittleLong( header->lumps[LUMP_SHADERS].filelen ) / sizeof( dshader_t );
	if ( numSurfs <= 0 || numVerts <= 0 )
		return;

	me.numTexSurfs = numSurfs;
	me.surfShader = (int *)Z_Malloc( numSurfs * sizeof( int ), TAG_GENERAL, qfalse );
	me.surfFirstVert = (int *)Z_Malloc( numSurfs * sizeof( int ), TAG_GENERAL, qtrue );
	me.surfNumVert = (int *)Z_Malloc( numSurfs * sizeof( int ), TAG_GENERAL, qtrue );
	me.surfGrid = (short ( * )[2])Z_Malloc( numSurfs * sizeof( me.surfGrid[0] ), TAG_GENERAL, qtrue );
	me.surfTex = (short *)Z_Malloc( numSurfs * sizeof( short ), TAG_GENERAL, qtrue );
	me.texPicked = (byte *)Z_Malloc( numSurfs, TAG_GENERAL, qtrue );
	me.bspShaders = (char ( * )[MAX_QPATH])Z_Malloc( Q_max( 1, me.numBspShaders ) * MAX_QPATH, TAG_GENERAL, qtrue );
	for ( int i = 0; i < me.numBspShaders; i++ )
		Q_strncpyz( me.bspShaders[i], shaders[i].shader, MAX_QPATH );
	me.texVerts = (vec3_t *)Z_Malloc( numVerts * sizeof( vec3_t ), TAG_GENERAL, qfalse );
	for ( int i = 0; i < numVerts; i++ ) {
		for ( int k = 0; k < 3; k++ )
			me.texVerts[i][k] = LittleFloat( verts[i].xyz[k] );
	}

	for ( int i = 0; i < numSurfs; i++ ) {
		const dsurface_t *ds = &surfs[i];
		const int type = LittleLong( ds->surfaceType ), shader = LittleLong( ds->shaderNum );
		const int fv = LittleLong( ds->firstVert ), nv = LittleLong( ds->numVerts );

		me.surfShader[i] = -1;
		if ( type != MST_PLANAR && type != MST_TRIANGLE_SOUP && type != MST_PATCH )
			continue;
		if ( shader < 0 || shader >= me.numBspShaders || ( LittleLong( shaders[shader].surfaceFlags ) & ( SURF_SKY | SURF_NODRAW ) ) )
			continue;
		if ( fv < 0 || nv <= 0 || fv + nv > numVerts )
			continue;
		if ( type == MST_PATCH ) {
			const int w = LittleLong( ds->patchWidth ), h = LittleLong( ds->patchHeight );

			if ( w < 2 || h < 2 || w * h > nv || w > 0x7fff || h > 0x7fff )
				continue;
			me.surfGrid[i][0] = (short)w;
			me.surfGrid[i][1] = (short)h;
			numPatchTris += ( w - 1 ) * ( h - 1 ) * 2;
		}
		me.surfShader[i] = shader;
		me.surfFirstVert[i] = fv;
		me.surfNumVert[i] = nv;
		numKeys += nv;
	}

	me.surfKeys = (meVertKey_t *)Z_Malloc( Q_max( 1, numKeys ) * sizeof( meVertKey_t ), TAG_GENERAL, qfalse );
	me.patchTris = (int ( * )[4])Z_Malloc( Q_max( 1, numPatchTris ) * sizeof( me.patchTris[0] ), TAG_GENERAL, qfalse );
	for ( int i = 0; i < numSurfs; i++ ) {
		const int w = me.surfGrid[i][0], h = me.surfGrid[i][1], fv = me.surfFirstVert[i];

		if ( me.surfShader[i] < 0 )
			continue;
		for ( int v = 0; v < me.surfNumVert[i]; v++ ) {
			ME_KeyFor( me.texVerts[fv + v], &me.surfKeys[me.numSurfKeys] );
			me.surfKeys[me.numSurfKeys++].tri = i;
		}
		for ( int r = 0; r + 1 < h; r++ ) {
			for ( int c = 0; c + 1 < w; c++ ) {
				const int a = fv + r * w + c;
				int *t = me.patchTris[me.numPatchTris++];

				t[0] = i; t[1] = a; t[2] = a + 1; t[3] = a + w;
				t = me.patchTris[me.numPatchTris++];
				t[0] = i; t[1] = a + 1; t[2] = a + w + 1; t[3] = a + w;
			}
		}
	}
	qsort( me.surfKeys, me.numSurfKeys, sizeof( me.surfKeys[0] ), ME_CompareKeys );
}

// a point inside a brush, give or take eps
static qboolean ME_PointInBrush( const vec3_t p, int b, float eps ) {
	for ( int i = 0; i < 3; i++ ) {
		if ( p[i] < me.brushMins[b][i] - eps || p[i] > me.brushMaxs[b][i] + eps )
			return qfalse;
	}
	for ( int k = 0; k < me.brushNum[b]; k++ ) {
		const float *pl = me.brushPlanes[me.brushFirst[b] + k];

		if ( DotProduct( p, pl ) - pl[3] > eps )
			return qfalse;
	}
	return qtrue;
}

// a triangle lying on a brush: one of its faces, or part of one
static qboolean ME_TriOnBrush( int tri, int b ) {
	for ( int c = 0; c < 3; c++ ) {
		if ( !ME_PointInBrush( me.bspVerts[me.tris[tri].v[c]], b, 0.5f ) )
			return qfalse;
	}
	return qtrue;
}

// the first key at a corner
static int ME_FindKey( const meVertKey_t *k ) {
	int lo = 0, hi = me.numKeys;

	while ( lo < hi ) {
		const int mid = ( lo + hi ) / 2;

		if ( ME_CompareKey( &me.keys[mid], k ) < 0 )
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

static int ME_SeedTri( int surf, int local ) {
	int tri;

	if ( !me.tris || surf < 0 || surf >= me.numBspSurfs || me.surfFirstTri[surf] < 0 )
		return -1;
	tri = me.surfFirstTri[surf] + local;
	if ( local < 0 || tri >= me.numTris || me.tris[tri].surf != surf )
		return -1;
	return tri;
}

static qboolean ME_TooBig( const vec3_t mins, const vec3_t maxs ) {
	for ( int i = 0; i < 3; i++ ) {
		if ( maxs[i] - mins[i] > ME_PROP_MAX_SIZE )
			return qtrue;
	}
	return qfalse;
}

// a triangle and all joined to it by corners, onto compTris; qfalse if it's more than a prop
static qboolean ME_Grow( int seed, qboolean skipTaken, vec3_t mins, vec3_t maxs ) {
	int head = me.numCompTris;
	const int start = head;

	if ( me.triStamp[seed] == me.stamp )
		return qtrue;
	me.triStamp[seed] = me.stamp;
	me.compTris[me.numCompTris++] = seed;
	while ( head < me.numCompTris ) {
		const meTri_t *t = &me.tris[me.compTris[head++]];

		for ( int c = 0; c < 3; c++ ) {
			meVertKey_t key;

			AddPointToBounds( me.bspVerts[t->v[c]], mins, maxs );
			ME_KeyFor( me.bspVerts[t->v[c]], &key );
			for ( int k = ME_FindKey( &key ); k < me.numKeys && !ME_CompareKey( &me.keys[k], &key ); k++ ) {
				const int n = me.keys[k].tri;

				if ( me.triStamp[n] == me.stamp || ( skipTaken && me.triTaken[n] ) )
					continue;
				me.triStamp[n] = me.stamp;
				me.compTris[me.numCompTris++] = n;
			}
		}
		if ( me.numCompTris - start > ME_PROP_MAX_TRIS || ME_TooBig( mins, maxs ) )
			return qfalse;
	}
	return qtrue;
}

// a brush's faces, the triangles lying on it, onto compTris; qfalse if it has none
static qboolean ME_AddBrush( int b, qboolean skipTaken, vec3_t mins, vec3_t maxs ) {
	int found = 0;

	if ( b < 0 || b >= me.numBrushes || !me.brushNum[b] )
		return qfalse;
	for ( int i = 0; i < me.numTris; i++ ) {
		if ( me.triStamp[i] == me.stamp || ( skipTaken && me.triTaken[i] ) || !ME_TriOnBrush( i, b ) )
			continue;
		me.triStamp[i] = me.stamp;
		me.compTris[me.numCompTris++] = i;
		for ( int c = 0; c < 3; c++ )
			AddPointToBounds( me.bspVerts[me.tris[i].v[c]], mins, maxs );
		found++;
	}
	return (qboolean)( found > 0 );
}

// the triangles of a prop found from its pieces, in order, onto compTris; a piece of -1:<n>
// is brush n's faces
static qboolean ME_CollectSeeds( const int ( *seeds )[2], int numSeeds, qboolean skipTaken, vec3_t mins, vec3_t maxs ) {
	me.stamp++;
	me.numCompTris = 0;
	ClearBounds( mins, maxs );
	if ( !me.tris )
		return qfalse;
	for ( int i = 0; i < numSeeds; i++ ) {
		if ( seeds[i][0] == -1 ) {
			ME_AddBrush( seeds[i][1], skipTaken, mins, maxs );
			continue;
		}
		const int tri = ME_SeedTri( seeds[i][0], seeds[i][1] );

		if ( tri >= 0 && !ME_Grow( tri, skipTaken, mins, maxs ) )
			return qfalse;
	}
	qsort( me.compTris, me.numCompTris, sizeof( me.compTris[0] ), ME_CompareInts );
	return (qboolean)( me.numCompTris > 0 );
}

// the nearest of the world's triangles along the ray, -1 none; what's lifted is gone
static int ME_TriHit( const vec3_t org, const vec3_t dir, float *dist ) {
	float best = ME_TRACE_DIST;
	int hit = -1;

	for ( int i = 0; i < me.numTris; i++ ) {
		const meTri_t *t = &me.tris[i];
		vec3_t e1, e2, pv, tv, qv;
		float det, u, v, d;

		if ( me.triTaken[i] )
			continue;
		VectorSubtract( me.bspVerts[t->v[1]], me.bspVerts[t->v[0]], e1 );
		VectorSubtract( me.bspVerts[t->v[2]], me.bspVerts[t->v[0]], e2 );
		CrossProduct( dir, e2, pv );
		det = DotProduct( e1, pv );
		if ( fabsf( det ) < 0.000001f )
			continue;
		VectorSubtract( org, me.bspVerts[t->v[0]], tv );
		u = DotProduct( tv, pv ) / det;
		if ( u < 0.0f || u > 1.0f )
			continue;
		CrossProduct( tv, e1, qv );
		v = DotProduct( dir, qv ) / det;
		if ( v < 0.0f || u + v > 1.0f )
			continue;
		d = DotProduct( e2, qv ) / det;
		if ( d > 0.1f && d < best ) {
			best = d;
			hit = i;
		}
	}
	*dist = best;
	return hit;
}

// what's lifted out is hidden in the world: all of them, each time one changes
static void ME_ApplyProps( void ) {
	int *surfs, *locals, n = 0;

	me.propsDirty = qfalse;
	me.propsShown = ME_Shown();
	if ( !me.tris )
		return;
	memset( me.triTaken, 0, me.numTris );
	if ( me.propsShown ) {
		for ( int i = 0; i < me.numItems; i++ ) {
			const meItem_t *it = &me.items[i];
			vec3_t mins, maxs;

			if ( it->kind != ME_ITEM_PROP || !ME_CollectSeeds( it->seeds, it->numSeeds, qfalse, mins, maxs ) )
				continue;
			for ( int j = 0; j < me.numCompTris; j++ )
				me.triTaken[me.compTris[j]] = 1;
		}
	}
	if ( !re->ext.HideWorldTriangles )
		return;
	for ( int i = 0; i < me.numTris; i++ ) {
		if ( me.triTaken[i] )
			n++;
	}
	surfs = (int *)Z_Malloc( ( n + 1 ) * sizeof( int ) * 2, TAG_GENERAL, qfalse );
	locals = surfs + n + 1;
	n = 0;
	for ( int i = 0; i < me.numTris; i++ ) {
		if ( me.triTaken[i] ) {
			surfs[n] = me.tris[i].surf;
			locals[n++] = me.tris[i].local;
		}
	}
	re->ext.HideWorldTriangles( surfs, locals, n );
	Z_Free( surfs );
}

// a lifted prop's model: the triangles it was, around where it stood
static void ME_BuildProp( meItem_t *it ) {
	vec3_t mins, maxs;
	int *surfs, *locals;

	it->registered = qtrue;
	it->h = 0;
	if ( !re->ext.WorldPieceModel || !ME_CollectSeeds( it->seeds, it->numSeeds, qfalse, mins, maxs ) )
		return;
	VectorSet( it->pivot, ( mins[0] + maxs[0] ) * 0.5f, ( mins[1] + maxs[1] ) * 0.5f, mins[2] );
	surfs = (int *)Z_Malloc( me.numCompTris * sizeof( int ) * 2, TAG_GENERAL, qfalse );
	locals = surfs + me.numCompTris;
	for ( int i = 0; i < me.numCompTris; i++ ) {
		surfs[i] = me.tris[me.compTris[i]].surf;
		locals[i] = me.tris[me.compTris[i]].local;
	}
	it->h = re->ext.WorldPieceModel( surfs, locals, me.numCompTris, it->pivot );
	Z_Free( surfs );
}

/*
===============================================================================

Textures: the map's surfaces given others

===============================================================================
*/

static qboolean ME_ShiftDown( void );

// a texture's place among the ones given, added if it's new; -1 if there's no room
static int ME_TexName( const char *name ) {
	for ( int i = 0; i < me.numTexNames; i++ ) {
		if ( !Q_stricmp( me.texNames[i], name ) )
			return i;
	}
	if ( me.numTexNames >= ME_MAX_TEXNAMES || !name[0] )
		return -1;
	Q_strncpyz( me.texNames[me.numTexNames], name, sizeof( me.texNames[0] ) );
	return me.numTexNames++;
}

// the textures no surface has any more are let go
static void ME_TexTidy( void ) {
	int used[ME_MAX_TEXNAMES] = { 0 }, map[ME_MAX_TEXNAMES], n = 0;

	for ( int i = 0; i < me.numTexSurfs; i++ ) {
		if ( me.surfTex[i] > 0 && me.surfTex[i] <= me.numTexNames )
			used[me.surfTex[i] - 1]++;
	}
	for ( int i = 0; i < me.numTexNames; i++ ) {
		map[i] = used[i] ? n : -1;
		if ( used[i] ) {
			if ( n != i )
				Q_strncpyz( me.texNames[n], me.texNames[i], sizeof( me.texNames[0] ) );
			n++;
		}
	}
	for ( int i = 0; i < me.numTexSurfs; i++ ) {
		if ( me.surfTex[i] > 0 )
			me.surfTex[i] = me.surfTex[i] <= me.numTexNames ? (short)( map[me.surfTex[i] - 1] + 1 ) : 0;
	}
	me.numTexNames = n;
}

static qboolean ME_IsGrow( const char *name ) {
	return (qboolean)( !Q_stricmpn( name, ME_GROW_PREFIX, strlen( ME_GROW_PREFIX ) ) );
}

// a ground, "" each surface's own, with sprite growing on it as the steppers have it
static const char *ME_GrowName( const char *ground, const char *sprite ) {
	return va( ME_GROW_PREFIX "%s@%s@%i@%i@%i", ground, sprite, me.growWidth, me.growHeight, me.growSpacing );
}

// a grow's ground and sprite, and its numbers; qfalse if it isn't one
static qboolean ME_GrowParts( const char *name, char *ground, char *sprite, int *w, int *h, int *spacing ) {
	const char *p = name + strlen( ME_GROW_PREFIX ), *at;

	if ( !ME_IsGrow( name ) || !( at = strchr( p, '@' ) ) )
		return qfalse;
	Q_strncpyz( ground, p, Q_min( MAX_QPATH, (int)( at - p ) + 1 ) );
	p = at + 1;
	if ( !( at = strchr( p, '@' ) ) )
		return qfalse;
	Q_strncpyz( sprite, p, Q_min( MAX_QPATH, (int)( at - p ) + 1 ) );
	return (qboolean)( sscanf( at + 1, "%d@%d@%d", w, h, spacing ) == 3 );
}

// what a surface is given of name: a grow on its own ground has its shader filled in
static const char *ME_TexFor( const char *name, int surf ) {
	static char out[ME_TEX_NAME_LEN];

	if ( ME_IsGrow( name ) && name[strlen( ME_GROW_PREFIX )] == '@' ) {
		Com_sprintf( out, sizeof( out ), ME_GROW_PREFIX "%s%s", me.bspShaders[me.surfShader[surf]], name + strlen( ME_GROW_PREFIX ) );
		return out;
	}
	return name;
}

// the shader the renderer draws it with: a grow is made, under a name of its own, the same on
// every client
static void ME_TexShader( const char *name, char *out, int size ) {
	char ground[MAX_QPATH], sprite[MAX_QPATH];
	unsigned hash = 2166136261u;
	int w, h, spacing;

	if ( !ME_GrowParts( name, ground, sprite, &w, &h, &spacing ) ) {
		Q_strncpyz( out, name, size );
		return;
	}
	for ( const char *c = name; *c; c++ )
		hash = ( hash ^ (unsigned)tolower( (unsigned char)*c ) ) * 16777619u;
	Com_sprintf( out, size, "mapedit/grow_%08x", hash );
	if ( re->ext.MakeSpriteShader )
		re->ext.MakeSpriteShader( out, ground, sprite, w, h, spacing );
}

// how it's shown in the panel: a grow as its sprite on its ground
static const char *ME_TexLabel( const char *name ) {
	char ground[MAX_QPATH], sprite[MAX_QPATH];
	int w, h, spacing;

	if ( !ME_GrowParts( name, ground, sprite, &w, &h, &spacing ) )
		return name;
	return va( "%s " S_COLOR_GREY "growing on" S_COLOR_WHITE " %s", sprite, ground[0] ? ground : "their own" );
}

// the renderer told: every surface given a texture, the picked ones showing the one being
// looked at, or none while the edits aren't shown
static void ME_ApplyTextures( void ) {
	const qboolean preview = (qboolean)( me.texPreview[0] && me.open );
	const char **names;
	int *surfs, n = 0;

	me.texDirty = qfalse;
	me.texShown = ME_Shown();
	if ( !re->ext.SetWorldShaders )
		return;
	static char cacheName[ME_MAX_GROW_CACHE][ME_TEX_NAME_LEN], cacheShader[ME_MAX_GROW_CACHE][MAX_QPATH];
	char ( *shaders )[MAX_QPATH];
	int numCache = 0;

	surfs = (int *)Z_Malloc( ( me.numTexSurfs + 1 ) * sizeof( int ), TAG_GENERAL, qfalse );
	names = (const char **)Z_Malloc( ( me.numTexSurfs + 1 ) * sizeof( char * ), TAG_GENERAL, qfalse );
	shaders = (char ( * )[MAX_QPATH])Z_Malloc( ( me.numTexSurfs + 1 ) * MAX_QPATH, TAG_GENERAL, qfalse );
	for ( int i = 0; i < me.numTexSurfs && me.texShown; i++ ) {
		const char *name = NULL;
		int c;

		if ( preview && me.texPicked[i] )
			name = ME_TexFor( me.texPreview, i );
		else if ( me.surfTex[i] > 0 && me.surfTex[i] <= me.numTexNames )
			name = me.texNames[me.surfTex[i] - 1];
		if ( !name )
			continue;
		// the same few over and over: each made once
		for ( c = 0; c < numCache && strcmp( cacheName[c], name ); c++ )
			;
		if ( c == numCache ) {
			if ( numCache < ME_MAX_GROW_CACHE ) {
				Q_strncpyz( cacheName[numCache], name, sizeof( cacheName[0] ) );
				ME_TexShader( name, cacheShader[numCache++], MAX_QPATH );
				Q_strncpyz( shaders[n], cacheShader[c], MAX_QPATH );
			} else
				ME_TexShader( name, shaders[n], MAX_QPATH );
		} else
			Q_strncpyz( shaders[n], cacheShader[c], MAX_QPATH );
		surfs[n] = i;
		names[n] = shaders[n];
		n++;
	}
	re->ext.SetWorldShaders( surfs, names, n );
	Z_Free( surfs );
	Z_Free( (void *)names );
	Z_Free( shaders );
}

// the distance along the ray to a triangle, -1 if it misses
static float ME_RayTri( const vec3_t org, const vec3_t dir, const vec3_t a, const vec3_t b, const vec3_t c ) {
	vec3_t e1, e2, pv, tv, qv;
	float det, u, v;

	VectorSubtract( b, a, e1 );
	VectorSubtract( c, a, e2 );
	CrossProduct( dir, e2, pv );
	det = DotProduct( e1, pv );
	if ( fabsf( det ) < 0.000001f )
		return -1.0f;
	VectorSubtract( org, a, tv );
	u = DotProduct( tv, pv ) / det;
	if ( u < 0.0f || u > 1.0f )
		return -1.0f;
	CrossProduct( tv, e1, qv );
	v = DotProduct( dir, qv ) / det;
	if ( v < 0.0f || u + v > 1.0f )
		return -1.0f;
	return DotProduct( e2, qv ) / det;
}

// the surface a ray meets first that can take a texture, -1 none: flat ones and the map's models
// by their triangles, curves by their control points'
static int ME_TexHit( const vec3_t org, const vec3_t dir ) {
	float best;
	const int tri = ME_TriHit( org, dir, &best );
	int hit = tri >= 0 ? me.tris[tri].surf : -1;

	for ( int i = 0; i < me.numPatchTris; i++ ) {
		const int *t = me.patchTris[i];
		const float d = ME_RayTri( org, dir, me.texVerts[t[1]], me.texVerts[t[2]], me.texVerts[t[3]] );

		if ( d > 0.1f && d < best ) {
			best = d;
			hit = t[0];
		}
	}
	return hit >= 0 && hit < me.numTexSurfs && me.surfShader[hit] >= 0 ? hit : -1;
}

static int ME_FindSurfKey( const meVertKey_t *k ) {
	int lo = 0, hi = me.numSurfKeys;

	while ( lo < hi ) {
		const int mid = ( lo + hi ) / 2;

		if ( ME_CompareKey( &me.surfKeys[mid], k ) < 0 )
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

// what a click on seed takes, onto out and marked: the surface, the ones of its texture joined
// to it by corners, or all of its texture; how many
static int ME_TexTake( int seed, int mode, int *out, byte *mark ) {
	const int shader = me.surfShader[seed];
	int n = 0, head = 0;

	if ( mode == 2 ) {
		for ( int i = 0; i < me.numTexSurfs; i++ ) {
			if ( me.surfShader[i] == shader )
				out[n++] = i;
		}
		return n;
	}
	out[n++] = seed;
	mark[seed] = 1;
	while ( mode == 1 && head < n ) {
		const int s = out[head++];

		for ( int v = 0; v < me.surfNumVert[s]; v++ ) {
			meVertKey_t key;

			ME_KeyFor( me.texVerts[me.surfFirstVert[s] + v], &key );
			for ( int k = ME_FindSurfKey( &key ); k < me.numSurfKeys && !ME_CompareKey( &me.surfKeys[k], &key ); k++ ) {
				const int other = me.surfKeys[k].tri;

				if ( mark[other] || me.surfShader[other] != shader )
					continue;
				mark[other] = 1;
				out[n++] = other;
			}
		}
	}
	return n;
}

static void ME_TexCountPicked( void ) {
	me.texDirty = qtrue;
	me.numTexPicked = 0;
	for ( int i = 0; i < me.numTexSurfs; i++ ) {
		if ( me.texPicked[i] )
			me.numTexPicked++;
	}
}

static void ME_TexPickNone( void ) {
	if ( me.texPicked )
		memset( me.texPicked, 0, me.numTexSurfs );
	me.numTexPicked = 0;
	me.texDirty = qtrue;
}

// a click on the map in the Textures tab: what it takes is picked; with Shift, added, or let
// go when it's picked already
static void ME_TexClick( const vec3_t dir ) {
	const qboolean shift = ME_ShiftDown();
	const int surf = me.surfTex ? ME_TexHit( me.camOrg, dir ) : -1;
	qboolean add;
	byte *mark;
	int *out, n;

	if ( surf < 0 ) {
		if ( !shift )
			ME_TexPickNone();
		ME_Message( S_COLOR_YELLOW "No surface there that takes a texture" );
		return;
	}
	out = (int *)Z_Malloc( me.numTexSurfs * sizeof( int ), TAG_GENERAL, qfalse );
	mark = (byte *)Z_Malloc( me.numTexSurfs, TAG_GENERAL, qtrue );
	n = ME_TexTake( surf, me.texMode, out, mark );
	add = (qboolean)( !shift || !me.texPicked[surf] );
	if ( !shift )
		ME_TexPickNone();
	for ( int i = 0; i < n; i++ )
		me.texPicked[out[i]] = add ? 1 : 0;
	Z_Free( out );
	Z_Free( mark );
	ME_TexCountPicked();
	ME_Message( va( "%s: %i surface%s %s", me.bspShaders[me.surfShader[surf]], n, n == 1 ? "" : "s", add ? "picked" : "let go" ) );
}

// the picked surfaces given a texture, or put back as the map has them with NULL
static void ME_TexSet( const char *name ) {
	int n = 0, left = 0;

	for ( int i = 0; i < me.numTexSurfs; i++ ) {
		int index = -1;

		if ( !me.texPicked[i] )
			continue;
		// a grow on their own ground is each one's own
		if ( name && ( index = ME_TexName( ME_TexFor( name, i ) ) ) < 0 ) {
			left++;
			continue;
		}
		me.surfTex[i] = (short)( index + 1 );
		n++;
	}
	if ( left ) {
		ME_TexTidy();
		me.texDirty = qtrue;
		ME_Changed();
		ME_Message( va( S_COLOR_YELLOW "%i left as they were: the map's surfaces can have %i textures given at most", left, ME_MAX_TEXNAMES ) );
		return;
	}
	ME_TexTidy();
	me.texDirty = qtrue;
	ME_Changed();
	if ( !name )
		me.texPreview[0] = '\0';
	ME_Message( name ? va( S_COLOR_GREEN "%i surface%s given %s", n, n == 1 ? "" : "s", ME_TexLabel( name ) ) : va( "%i surface%s put back", n, n == 1 ? "" : "s" ) );
}

// the surfaces given texture n, from *from on, as numbers and runs ("12 40-45"), as many as fit;
// *from where it stopped, numTexSurfs at the end
static void ME_TexRanges( int n, int *from, char *out, int size ) {
	int s = *from;

	out[0] = '\0';
	while ( s < me.numTexSurfs ) {
		char piece[32];
		int e = s;

		if ( me.surfTex[s] != n + 1 ) {
			s++;
			continue;
		}
		while ( e + 1 < me.numTexSurfs && me.surfTex[e + 1] == n + 1 )
			e++;
		if ( e > s )
			Com_sprintf( piece, sizeof( piece ), "%s%i-%i", out[0] ? " " : "", s, e );
		else
			Com_sprintf( piece, sizeof( piece ), "%s%i", out[0] ? " " : "", s );
		if ( (int)( strlen( out ) + strlen( piece ) ) >= size )
			break;
		Q_strcat( out, size, piece );
		s = e + 1;
	}
	*from = s;
}

// numbers and runs of surfaces given texture n
static void ME_TexParseRanges( const char *p, int n ) {
	while ( *p ) {
		char *end;
		long a, b;

		while ( *p == ' ' )
			p++;
		a = strtol( p, &end, 10 );
		if ( end == p )
			break;
		p = end;
		b = a;
		if ( *p == '-' ) {
			b = strtol( p + 1, &end, 10 );
			if ( end == p + 1 )
				break;
			p = end;
		}
		a = Q_max( 0L, a );
		b = Q_min( (long)me.numTexSurfs - 1, b );
		for ( long i = a; i <= b; i++ ) {
			if ( me.surfShader[i] >= 0 )
				me.surfTex[i] = (short)( n + 1 );
		}
	}
}

/*
===============================================================================

Light styles: which the map's surfaces use, and ours over the server's

===============================================================================
*/

// the bsp's surfaces say which styles light them
static void ME_ScanStyles( void ) {
	const dheader_t *header;
	const dsurface_t *surfs;
	const drawVert_t *verts;
	int len, numSurfs, numVerts;
	byte *buf;

	for ( int i = 0; i < MAX_LIGHT_STYLES; i++ ) {
		me.styles[i].surfaces = 0;
		ClearBounds( me.styles[i].mins, me.styles[i].maxs );
	}
	ME_FreeTris();
	len = FS_ReadFile( cl.mapname, (void **)&buf );
	if ( len < (int)sizeof( dheader_t ) || !buf ) {
		if ( buf )
			FS_FreeFile( buf );
		return;
	}
	header = (const dheader_t *)buf;
	if ( LittleLong( header->ident ) != BSP_IDENT || LittleLong( header->version ) != BSP_VERSION
		|| LittleLong( header->lumps[LUMP_SURFACES].fileofs ) + LittleLong( header->lumps[LUMP_SURFACES].filelen ) > len
		|| LittleLong( header->lumps[LUMP_DRAWVERTS].fileofs ) + LittleLong( header->lumps[LUMP_DRAWVERTS].filelen ) > len ) {
		FS_FreeFile( buf );
		return;
	}
	surfs = (const dsurface_t *)( buf + LittleLong( header->lumps[LUMP_SURFACES].fileofs ) );
	numSurfs = LittleLong( header->lumps[LUMP_SURFACES].filelen ) / sizeof( dsurface_t );
	verts = (const drawVert_t *)( buf + LittleLong( header->lumps[LUMP_DRAWVERTS].fileofs ) );
	numVerts = LittleLong( header->lumps[LUMP_DRAWVERTS].filelen ) / sizeof( drawVert_t );

	for ( int i = 0; i < numSurfs; i++ ) {
		const dsurface_t *s = &surfs[i];
		const int first = LittleLong( s->firstVert ), count = LittleLong( s->numVerts );
		qboolean seen[MAX_LIGHT_STYLES] = { qfalse };

		for ( int j = 0; j < MAXLIGHTMAPS * 2; j++ ) {
			const int style = j < MAXLIGHTMAPS ? s->lightmapStyles[j] : s->vertexStyles[j - MAXLIGHTMAPS];
			meStyle_t *st;

			// 0 is everything's normal light
			if ( style <= LS_NORMAL || style >= MAX_LIGHT_STYLES || seen[style] )
				continue;
			seen[style] = qtrue;
			st = &me.styles[style];
			st->surfaces++;
			if ( first < 0 || count < 0 || first + count > numVerts )
				continue;
			for ( int v = 0; v < count; v++ ) {
				vec3_t p;

				p[0] = LittleFloat( verts[first + v].xyz[0] );
				p[1] = LittleFloat( verts[first + v].xyz[1] );
				p[2] = LittleFloat( verts[first + v].xyz[2] );
				AddPointToBounds( p, st->mins, st->maxs );
			}
		}
	}
	// and its triangles, for the props; its surfaces, for the textures
	ME_BuildTris( buf, len );
	ME_BuildSurfData( buf, len );
	FS_FreeFile( buf );
}

// the server's pattern for a style, its red one
static const char *ME_ServerPattern( int style ) {
	const int index = CS_LIGHT_STYLES + style * 3;
	const int ofs = cl.gameState.stringOffsets[index];

	return ofs ? cl.gameState.stringData + ofs : "";
}

static int ME_PatternValue( const char *pattern ) {
	const int len = strlen( pattern );
	int c;

	if ( !len )
		return 255;
	c = pattern[( Q_max( 0, cl.serverTime ) / 50 ) % len];
	return Com_Clampi( 0, 255, ( c - 'a' ) * 255 / ( 'z' - 'a' ) );
}

static int ME_PackColor( int r, int g, int b ) {
	byteAlias_t ba;

	ba.b[0] = (byte)Com_Clampi( 0, 255, r );
	ba.b[1] = (byte)Com_Clampi( 0, 255, g );
	ba.b[2] = (byte)Com_Clampi( 0, 255, b );
	ba.b[3] = 255;
	return ba.i;
}

// what the cgame sets a style to each frame, ours instead when it has one
int CL_MapEditor_LightStyle( int style, int color ) {
	const meStyle_t *s;
	int v;

	if ( style < 0 || style >= MAX_LIGHT_STYLES )
		return color;
	// found by blinking
	if ( me.open && style == me.flashStyle && cls.realtime < me.flashUntil ) {
		v = ( ( cls.realtime / 150 ) & 1 ) ? 255 : 0;
		return ME_PackColor( v, v, v );
	}
	s = &me.styles[style];
	if ( !ME_Shown() || !s->override )
		return color;
	v = ME_PatternValue( s->pattern );
	return ME_PackColor( ME_Round( v * s->color[0] ), ME_Round( v * s->color[1] ), ME_Round( v * s->color[2] ) );
}

/*
===============================================================================

Fog: the map's, ours over it

===============================================================================
*/

// what the map has, once it's up; ours kept
static void ME_ReadFogs( void ) {
	static vec3_t colors[ME_MAX_FOGS], mins[ME_MAX_FOGS], maxs[ME_MAX_FOGS];
	static float depths[ME_MAX_FOGS];

	me.fogsRead = qtrue;
	me.numFogs = 0;
	me.globalFog = -1;
	if ( !re->ext.GetFogs || cls.state != CA_ACTIVE )
		return;
	me.numFogs = re->ext.GetFogs( colors, depths, mins, maxs, &me.globalFog, ME_MAX_FOGS );
	for ( int i = 1; i < me.numFogs; i++ ) {
		meFog_t *f = &me.fogs[i];

		VectorCopy( colors[i], f->mapColor );
		f->mapDepth = depths[i];
		VectorCopy( mins[i], f->mins );
		VectorCopy( maxs[i], f->maxs );
		if ( !f->override ) {
			VectorCopy( f->mapColor, f->color );
			f->depth = f->mapDepth;
		}
	}
	me.fogsDirty = qtrue;
}

// our fog volumes as they are, to tell when one's changed
static unsigned ME_FogItemsSum( void ) {
	unsigned sum = 0;

	for ( int i = 0; i < me.numItems; i++ ) {
		const meItem_t *it = &me.items[i];
		const float v[10] = { it->org[0], it->org[1], it->org[2], it->size[0], it->size[1], it->size[2], it->color[0], it->color[1], it->color[2], it->fogDepth };

		if ( it->kind != ME_ITEM_FOG )
			continue;
		sum = sum * 31 + i;
		for ( int k = 0; k < 10; k++ )
			sum = sum * 31 + (unsigned)ME_Round( v[k] * 64.0f );
	}
	return sum;
}

// a cinematic's fog as it is, to tell when it's changed
static unsigned ME_CineFogKey( void ) {
	vec3_t color;
	float depth;

	if ( !CL_Cinematic_Fog( color, &depth ) )
		return 0;
	return 1 + ( (unsigned)( depth / 8.0f ) * 31 + (unsigned)( color[0] * 64 ) ) * 961 + (unsigned)( color[1] * 64 ) * 31 + (unsigned)( color[2] * 64 );
}

// ours to the renderer, or the map's back: its fogs as we have them, and our volumes
static void ME_ApplyFogs( void ) {
	me.fogsDirty = qfalse;
	me.fogsShown = ME_Shown();
	me.fogItemsSum = ME_FogItemsSum();
	if ( re->ext.SetFog ) {
		for ( int i = 1; i < me.numFogs; i++ ) {
			const meFog_t *f = &me.fogs[i];

			re->ext.SetFog( i, me.fogsShown && f->override ? f->color : NULL, f->depth );
		}
	}
	if ( !re->ext.AddFog || !re->ext.ClearAddedFogs || cls.state != CA_ACTIVE )
		return;
	re->ext.ClearAddedFogs();
	// a cinematic's fog, over everything
	{
		vec3_t color, mins = { -65536.0f, -65536.0f, -65536.0f }, maxs = { 65536.0f, 65536.0f, 65536.0f };
		float depth;

		me.cineFogKey = ME_CineFogKey();
		if ( CL_Cinematic_Fog( color, &depth ) )
			re->ext.AddFog( mins, maxs, color, depth );
	}
	if ( !me.fogsShown )
		return;
	for ( int i = 0; i < me.numItems; i++ ) {
		const meItem_t *it = &me.items[i];
		vec3_t mins, maxs;

		if ( it->kind != ME_ITEM_FOG )
			continue;
		VectorSubtract( it->org, it->size, mins );
		VectorAdd( it->org, it->size, maxs );
		re->ext.AddFog( mins, maxs, it->color, it->fogDepth );
	}
}

/*
===============================================================================

Our things

===============================================================================
*/

static void ME_FreeBrush( meItem_t *it );

static void ME_RegisterItem( meItem_t *it ) {
	if ( it->kind == ME_ITEM_PROP && !it->registered ) {
		ME_BuildProp( it );
		return;
	}
	if ( it->kind != ME_ITEM_MODEL || it->registered )
		return;
	it->registered = qtrue;
	it->h = it->model[0] ? re->RegisterModel( it->model ) : 0;
}

static void ME_ForgetHandles( void ) {
	for ( int i = 0; i < me.numItems; i++ ) {
		ME_FreeBrush( &me.items[i] );
		me.items[i].registered = qfalse;
		me.items[i].h = 0;
		me.items[i].sfxRegistered = qfalse;
		me.items[i].sfx = 0;
	}
	me.numHidden = 0;
	// the renderer's world comes back whole
	me.propsDirty = qtrue;
	me.fogsRead = qfalse;
	me.texDirty = qtrue;
}

static void ME_Clear( void ) {
	for ( int i = 0; i < me.numItems; i++ )
		ME_FreeBrush( &me.items[i] );
	me.numItems = 0;
	me.numBShaders = 0;
	me.bFaces = 0;
	me.bDrag = -1;
	if ( me.surfTex )
		memset( me.surfTex, 0, me.numTexSurfs * sizeof( me.surfTex[0] ) );
	me.numTexNames = 0;
	ME_TexPickNone();
	me.texDirty = qtrue;
	for ( int i = 0; i < MAX_LIGHT_STYLES; i++ ) {
		me.styles[i].override = qfalse;
		me.styles[i].pattern[0] = '\0';
		VectorSet( me.styles[i].color, 1, 1, 1 );
	}
	for ( int i = 0; i < me.numEnts; i++ )
		me.ents[i].hidden = qfalse;
	for ( int i = 0; i < ME_MAX_FOGS; i++ ) {
		me.fogs[i].override = qfalse;
		VectorCopy( me.fogs[i].mapColor, me.fogs[i].color );
		me.fogs[i].depth = me.fogs[i].mapDepth;
	}
	me.fogsDirty = qtrue;
	me.numHidden = 0;
	me.selKind = ME_SEL_NONE;
	me.sel = -1;
	me.grabbing = qfalse;
	me.dirty = qfalse;
	me.propsDirty = qtrue;
}

static const char *ME_ServerPattern( int style );

static void ME_Select( int kind, int index ) {
	me.grabbing = qfalse;
	me.dragAxis = -1;
	me.selKind = kind;
	me.sel = index;
	if ( kind == ME_SEL_ENT )
		ME_ReadKeys( index );
	// a style not ours yet shows the server's, ready to change
	if ( kind == ME_SEL_STYLE && index >= 0 && index < MAX_LIGHT_STYLES && !me.styles[index].override ) {
		Q_strncpyz( me.styles[index].pattern, ME_ServerPattern( index )[0] ? ME_ServerPattern( index ) : "z", sizeof( me.styles[index].pattern ) );
		VectorSet( me.styles[index].color, 1, 1, 1 );
	}
}

static meItem_t *ME_NewItem( int kind ) {
	meItem_t *it;

	if ( me.numItems >= ME_MAX_ITEMS ) {
		ME_Message( S_COLOR_YELLOW "That's as many as there can be" );
		return NULL;
	}
	it = &me.items[me.numItems];
	memset( it, 0, sizeof( *it ) );
	it->kind = kind;
	it->scale = 1.0f;
	it->style = -1;
	it->radius = 200.0f;
	VectorSet( it->color, 1.0f, 0.8f, 0.55f );
	VectorSet( it->size, 32, 32, 32 );
	it->bFrom = -1;
	it->bSides = 12;
	return it;
}

static void ME_DeleteSelected( void );
static void ME_LiftProp( qboolean removed, qboolean grab );
static int ME_TriHit( const vec3_t org, const vec3_t dir, float *dist );
/*
===============================================================================

Brushes of ours: shapes made of planes, drawn as models of their own (re.ext.BrushModel)

A brush is convex parts, each made of the faces of that part, in its own space: its bottom middle
at org, turned by ang. A box, a wedge, a cylinder or stairs is made again from its size (and its
sides or steps) when that changes, its faces keeping their textures; a brush made from one of the
map's is its planes only, each face moved by its handle. A face's texture is laid on it from the
brush's own axes (as Radiant does), so it moves and turns with the brush.

===============================================================================
*/

static const char *meShapeNames[ME_NUM_SHAPES] = { "Box", "Wedge", "Cylinder", "Stairs", "Map brush" };
static const char *meShapeWords[ME_NUM_SHAPES] = { "box", "wedge", "cylinder", "stairs", "custom" };

static int ME_ShapeByWord( const char *word ) {
	for ( int i = 0; i < ME_NUM_SHAPES; i++ ) {
		if ( !Q_stricmp( meShapeWords[i], word ) || !Q_stricmp( meShapeNames[i], word ) )
			return i;
	}
	return -1;
}

// a texture of the brushes' faces, by its number
static int ME_BrushShaderIndex( const char *name ) {
	for ( int i = 0; i < me.numBShaders; i++ ) {
		if ( !Q_stricmp( me.bShaders[i], name ) )
			return i;
	}
	if ( me.numBShaders >= ME_MAX_BSHADERS )
		return 0;
	Q_strncpyz( me.bShaders[me.numBShaders], name, MAX_QPATH );
	return me.numBShaders++;
}

static const char *ME_BrushShaderName( int i ) {
	return i >= 0 && i < me.numBShaders ? me.bShaders[i] : "";
}

static meFace_t *ME_AddFace( meItem_t *it, float nx, float ny, float nz, float d, int part, int shader ) {
	meFace_t *f;
	vec3_t n;

	if ( it->numFaces >= ME_MAX_BFACES )
		return NULL;
	VectorSet( n, nx, ny, nz );
	VectorNormalize( n );
	f = &it->faces[it->numFaces++];
	memset( f, 0, sizeof( *f ) );
	VectorCopy( n, f->plane );
	f->plane[3] = d;
	f->part = (byte)part;
	f->shader = (byte)shader;
	f->tex[0] = f->tex[1] = ME_TEX_SCALE;
	return f;
}

// a shape's faces made again from its size, sides or steps; as many faces as before keep their textures
static void ME_MakeShape( meItem_t *it ) {
	static meFace_t old[ME_MAX_BFACES];
	const int numOld = it->numFaces;
	const float sx = it->size[0] * 0.5f, sy = it->size[1] * 0.5f, sz = it->size[2];
	const int shader = numOld ? it->faces[0].shader : 0;

	if ( it->bShape == ME_SHAPE_CUSTOM )
		return;
	memcpy( old, it->faces, sizeof( old ) );
	it->numFaces = 0;
	switch ( it->bShape ) {
	case ME_SHAPE_WEDGE: {
		// rising toward its +X, tall at the back
		vec3_t n;

		ME_AddFace( it, 1, 0, 0, sx, 0, shader );
		ME_AddFace( it, 0, 1, 0, sy, 0, shader );
		ME_AddFace( it, 0, -1, 0, sy, 0, shader );
		ME_AddFace( it, 0, 0, -1, 0, 0, shader );
		// the slope, through the bottom front edge and the top back one
		VectorSet( n, -sz, 0, 2.0f * sx );
		VectorNormalize( n );
		ME_AddFace( it, n[0], n[1], n[2], -n[0] * sx, 0, shader );
		break;
	}
	case ME_SHAPE_CYLINDER: {
		const int sides = Com_Clampi( 3, ME_MAX_SIDES, it->bSides );

		for ( int k = 0; k < sides; k++ ) {
			const float a0 = 2.0f * M_PI * k / sides, a1 = 2.0f * M_PI * ( k + 1 ) / sides;
			const float x0 = sx * cosf( a0 ), y0 = sy * sinf( a0 ), x1 = sx * cosf( a1 ), y1 = sy * sinf( a1 );
			vec3_t n;

			// outward from the edge between two corners
			VectorSet( n, y1 - y0, x0 - x1, 0 );
			VectorNormalize( n );
			ME_AddFace( it, n[0], n[1], 0, n[0] * x0 + n[1] * y0, 0, shader );
		}
		ME_AddFace( it, 0, 0, 1, sz, 0, shader );
		ME_AddFace( it, 0, 0, -1, 0, 0, shader );
		break;
	}
	case ME_SHAPE_STAIRS: {
		// steps rising toward its +X, each a slab running to the back
		const int steps = Com_Clampi( 2, ME_MAX_STEPS, it->bSides );
		const float w = it->size[0] / steps, h = sz / steps;

		for ( int i = 0; i < steps; i++ ) {
			ME_AddFace( it, 1, 0, 0, sx, i, shader );
			ME_AddFace( it, -1, 0, 0, sx - i * w, i, shader );
			ME_AddFace( it, 0, 1, 0, sy, i, shader );
			ME_AddFace( it, 0, -1, 0, sy, i, shader );
			ME_AddFace( it, 0, 0, 1, ( i + 1 ) * h, i, shader );
			ME_AddFace( it, 0, 0, -1, -i * h, i, shader );
		}
		break;
	}
	default:
		ME_AddFace( it, 1, 0, 0, sx, 0, shader );
		ME_AddFace( it, -1, 0, 0, sx, 0, shader );
		ME_AddFace( it, 0, 1, 0, sy, 0, shader );
		ME_AddFace( it, 0, -1, 0, sy, 0, shader );
		ME_AddFace( it, 0, 0, 1, sz, 0, shader );
		ME_AddFace( it, 0, 0, -1, 0, 0, shader );
		break;
	}
	if ( numOld == it->numFaces ) {
		for ( int i = 0; i < it->numFaces; i++ ) {
			it->faces[i].shader = old[i].shader;
			memcpy( it->faces[i].tex, old[i].tex, sizeof( it->faces[i].tex ) );
		}
	}
}

// a face's polygon in the brush's own space: its plane cut by the others of its part; NULL if it has none
static winding_t *ME_FacePoly( const meItem_t *it, int f ) {
	const meFace_t *face = &it->faces[f];
	vec3_t n;
	winding_t *w;

	VectorCopy( face->plane, n );
	w = BaseWindingForPlane( n, face->plane[3] );
	for ( int g = 0; g < it->numFaces && w; g++ ) {
		if ( g == f || it->faces[g].part != face->part )
			continue;
		VectorNegate( it->faces[g].plane, n );
		ChopWindingInPlace( &w, n, -it->faces[g].plane[3], 0.1f );
	}
	if ( w && w->numpoints < 3 ) {
		FreeWinding( w );
		w = NULL;
	}
	return w;
}

// a point of the brush's own space in the world
static void ME_BrushPoint( const meItem_t *it, const matrix3_t axis, const vec3_t local, vec3_t out ) {
	VectorCopy( it->org, out );
	for ( int k = 0; k < 3; k++ )
		VectorMA( out, local[k], axis[k], out );
}

// a face's texture coordinates at a point, in world units: laid along the brush's axis nearest its
// facing, turned, scaled and shifted as the face has it
static void ME_FaceST( const meFace_t *f, const vec3_t p, float *st ) {
	const float ax = fabsf( f->plane[0] ), ay = fabsf( f->plane[1] ), az = fabsf( f->plane[2] );
	const float r = DEG2RAD( f->tex[4] ), c = cosf( r ), sn = sinf( r );
	float s, t;

	if ( az >= ax && az >= ay ) {
		s = p[0];
		t = -p[1];
	} else if ( ax >= ay ) {
		s = p[1];
		t = -p[2];
	} else {
		s = p[0];
		t = -p[2];
	}
	st[0] = ( s * c - t * sn ) / Q_max( 0.01f, f->tex[0] ) + f->tex[2];
	st[1] = ( s * sn + t * c ) / Q_max( 0.01f, f->tex[1] ) + f->tex[3];
}

// what the brush is drawn from: when it changes, its model is made again
static unsigned ME_BrushKey( const meItem_t *it ) {
	unsigned h = 2166136261u;
	const byte *p;
	int len;

#define ME_HASH( ptr, size ) for ( p = (const byte *)( ptr ), len = ( size ); len > 0; len--, p++ ) h = ( h ^ *p ) * 16777619u
	ME_HASH( it->org, sizeof( it->org ) );
	ME_HASH( it->ang, sizeof( it->ang ) );
	ME_HASH( &it->numFaces, sizeof( it->numFaces ) );
	ME_HASH( it->faces, it->numFaces * sizeof( it->faces[0] ) );
#undef ME_HASH
	return h ? h : 1u;
}

// the brush's model made again: its faces' polygons, their textures, its box in its own space
static void ME_BuildBrush( meItem_t *it ) {
	static brushFace_t out[ME_MAX_BFACES];
	matrix3_t axis;
	int n = 0;

	it->bKey = ME_BrushKey( it );
	it->bTime = cls.realtime;
	ClearBounds( it->bMins, it->bMaxs );
	AnglesToAxis( it->ang, axis );
	for ( int f = 0; f < it->numFaces; f++ ) {
		winding_t *w = ME_FacePoly( it, f );
		brushFace_t *bf = &out[n];

		if ( !w )
			continue;
		Q_strncpyz( bf->shader, ME_BrushShaderName( it->faces[f].shader ), sizeof( bf->shader ) );
		bf->numPoints = Q_min( w->numpoints, BRUSHFACE_MAX_POINTS );
		VectorCopy( it->faces[f].plane, bf->normal );
		for ( int v = 0; v < bf->numPoints; v++ ) {
			VectorCopy( w->p[v], bf->xyz[v] );
			ME_FaceST( &it->faces[f], w->p[v], bf->st[v] );
			AddPointToBounds( w->p[v], it->bMins, it->bMaxs );
		}
		FreeWinding( w );
		n++;
	}
	if ( !re->ext.BrushModel ) {
		it->h = 0;
		return;
	}
	if ( !n ) {
		if ( it->h && re->ext.FreeBrushModel )
			re->ext.FreeBrushModel( it->h );
		it->h = 0;
		return;
	}
	it->h = re->ext.BrushModel( it->h, out, n, it->org, axis );
}

// made again when it changed, not more than every ME_BRUSH_REBUILD_MS while it's dragged
static void ME_BrushUpToDate( meItem_t *it ) {
	if ( it->kind != ME_ITEM_BRUSH )
		return;
	if ( ME_BrushKey( it ) != it->bKey && ( !it->bKey || cls.realtime - it->bTime >= ME_BRUSH_REBUILD_MS || cls.realtime < it->bTime ) )
		ME_BuildBrush( it );
}

static void ME_FreeBrush( meItem_t *it ) {
	if ( it->kind == ME_ITEM_BRUSH && it->h && re && re->ext.FreeBrushModel )
		re->ext.FreeBrushModel( it->h );
	it->h = 0;
	it->bKey = 0;
}

// where the ray meets the brush, -1 not; *face: the face it comes in by
static float ME_BrushRay( const meItem_t *it, const vec3_t org, const vec3_t dir, int *face ) {
	matrix3_t axis;
	vec3_t d, lo, ld;
	float best = -1.0f;
	int bestFace = -1;

	AnglesToAxis( it->ang, axis );
	VectorSubtract( org, it->org, d );
	for ( int i = 0; i < 3; i++ ) {
		lo[i] = DotProduct( d, axis[i] );
		ld[i] = DotProduct( dir, axis[i] );
	}
	for ( int part = 0; part < ME_MAX_BPARTS; part++ ) {
		float tmin = 0.0f, tmax = ME_TRACE_DIST * 2.0f;
		int enter = -1;
		qboolean any = qfalse, miss = qfalse;

		for ( int f = 0; f < it->numFaces && !miss; f++ ) {
			const meFace_t *fc = &it->faces[f];
			float denom, dist, t;

			if ( fc->part != part )
				continue;
			any = qtrue;
			denom = DotProduct( fc->plane, ld );
			dist = fc->plane[3] - DotProduct( fc->plane, lo );
			if ( fabsf( denom ) < 1e-6f ) {
				if ( dist < 0.0f )
					miss = qtrue;
				continue;
			}
			t = dist / denom;
			if ( denom < 0.0f ) {
				if ( t > tmin || enter < 0 ) {
					if ( t > tmin )
						tmin = t;
					enter = f;
				}
			} else if ( t < tmax ) {
				tmax = t;
			}
		}
		if ( !any || miss || tmin > tmax || enter < 0 || tmax <= 0.0f )
			continue;
		if ( best < 0.0f || tmin < best ) {
			best = tmin;
			bestFace = enter;
		}
	}
	if ( face )
		*face = bestFace;
	return best;
}

// the handles that push a brush's faces: on a shape, the middles of its box's sides (id 0..5:
// +X -X +Y -Y top bottom); on a map brush, each face's middle (id: the face). Where they are and
// which way they push, in the world; how many
static int ME_BrushHandles( const meItem_t *it, vec3_t *at, vec3_t *dirs, int *ids ) {
	matrix3_t axis;
	int n = 0;

	AnglesToAxis( it->ang, axis );
	if ( it->bShape != ME_SHAPE_CUSTOM ) {
		for ( int id = 0; id < 6; id++ ) {
			const int a = id / 2;
			const float sign = ( id & 1 ) ? -1.0f : 1.0f;
			vec3_t local = { 0.0f, 0.0f, it->size[2] * 0.5f }, ln = { 0, 0, 0 };

			ln[a] = sign;
			if ( a < 2 )
				local[a] = sign * it->size[a] * 0.5f;
			else
				local[2] = sign > 0.0f ? it->size[2] : 0.0f;
			ME_BrushPoint( it, axis, local, at[n] );
			for ( int k = 0; k < 3; k++ )
				dirs[n][k] = ln[0] * axis[0][k] + ln[1] * axis[1][k] + ln[2] * axis[2][k];
			ids[n++] = id;
		}
		return n;
	}
	for ( int f = 0; f < it->numFaces; f++ ) {
		winding_t *w = ME_FacePoly( it, f );
		vec3_t c = { 0, 0, 0 };

		if ( !w )
			continue;
		for ( int v = 0; v < w->numpoints; v++ )
			VectorAdd( c, w->p[v], c );
		VectorScale( c, 1.0f / w->numpoints, c );
		FreeWinding( w );
		ME_BrushPoint( it, axis, c, at[n] );
		for ( int k = 0; k < 3; k++ )
			dirs[n][k] = it->faces[f].plane[0] * axis[0][k] + it->faces[f].plane[1] * axis[1][k] + it->faces[f].plane[2] * axis[2][k];
		ids[n++] = f;
	}
	return n;
}

// every face still there: a face pushed through another takes it away
static qboolean ME_BrushWhole( const meItem_t *it ) {
	for ( int f = 0; f < it->numFaces; f++ ) {
		winding_t *w = ME_FacePoly( it, f );

		if ( !w )
			return qfalse;
		FreeWinding( w );
	}
	return (qboolean)( it->numFaces >= 4 );
}

// a handle pushed t units out (in, below 0) from how the brush was when the drag began
static void ME_BrushPush( meItem_t *it, const meItem_t *from, int id, float t ) {
	const qhandle_t h = it->h;
	const unsigned key = it->bKey;
	const int time = it->bTime;

	*it = *from;
	it->h = h;
	it->bKey = key;
	it->bTime = time;
	if ( it->bShape != ME_SHAPE_CUSTOM ) {
		const int a = id / 2;
		const float sign = ( id & 1 ) ? -1.0f : 1.0f;
		matrix3_t axis;
		float grown;

		AnglesToAxis( from->ang, axis );
		it->size[a] = Q_max( 1.0f, from->size[a] + t );
		grown = it->size[a] - from->size[a];
		if ( a < 2 )
			VectorMA( from->org, sign * grown * 0.5f, axis[a], it->org );
		else if ( sign < 0.0f )
			VectorMA( from->org, -grown, axis[2], it->org );
		ME_MakeShape( it );
		return;
	}
	if ( id < 0 || id >= it->numFaces )
		return;
	it->faces[id].plane[3] = from->faces[id].plane[3] + t;
	if ( !ME_BrushWhole( it ) )
		it->faces[id].plane[3] = from->faces[id].plane[3];
}

// a map brush made into one of ours: its planes, around its bottom middle, each face its texture;
// the faces that are only the bsp's bevels (no polygon) left out
static qboolean ME_BrushFromMap( meItem_t *it, int b ) {
	if ( b < 0 || b >= me.numBrushes || !me.brushNum[b] )
		return qfalse;
	it->bShape = ME_SHAPE_CUSTOM;
	it->bFrom = b;
	it->org[0] = ( me.brushMins[b][0] + me.brushMaxs[b][0] ) * 0.5f;
	it->org[1] = ( me.brushMins[b][1] + me.brushMaxs[b][1] ) * 0.5f;
	it->org[2] = me.brushMins[b][2];
	VectorSubtract( me.brushMaxs[b], me.brushMins[b], it->size );
	VectorClear( it->ang );
	it->numFaces = 0;
	for ( int k = 0; k < me.brushNum[b]; k++ ) {
		const int pi = me.brushFirst[b] + k;
		const float *pl = me.brushPlanes[pi];
		const int sh = me.brushSideShader ? me.brushSideShader[pi] : -1;
		const char *name = sh >= 0 && sh < me.numBspShaders ? me.bspShaders[sh] : "";

		ME_AddFace( it, pl[0], pl[1], pl[2], pl[3] - DotProduct( pl, it->org ), 0, ME_BrushShaderIndex( name ) );
	}
	// the bevels: planes with no face of their own
	for ( int f = it->numFaces - 1; f >= 0; f-- ) {
		winding_t *w = ME_FacePoly( it, f );

		if ( w ) {
			FreeWinding( w );
			continue;
		}
		memmove( &it->faces[f], &it->faces[f + 1], ( it->numFaces - f - 1 ) * sizeof( it->faces[0] ) );
		it->numFaces--;
	}
	return (qboolean)( it->numFaces >= 4 );
}

// the texture of what's at the middle of the screen, for a new brush; "" none
static const char *ME_AimShader( void ) {
	vec3_t forward;
	float dist;
	int tri, surf;

	AngleVectors( me.camAng, forward, NULL, NULL );
	tri = ME_TriHit( me.camOrg, forward, &dist );
	if ( tri < 0 || tri >= me.numTris || !me.surfShader )
		return "";
	surf = me.tris[tri].surf;
	if ( surf < 0 || surf >= me.numTexSurfs || me.surfShader[surf] < 0 || me.surfShader[surf] >= me.numBspShaders )
		return "";
	return me.bspShaders[me.surfShader[surf]];
}

static qboolean ME_BrushClick( const vec3_t dir );
static float ME_Snap( float v );
static qboolean ME_ItemIsBrush( const meItem_t *it );
static void ME_EditorBrushLines( void );
static qboolean ME_BrushHandlePress( void );
static void ME_BrushHandleFrame( void );
static void ME_MakeEditable( void );
static void ME_DrawBrushesTab( float x, float y, float w );


// where a new thing goes: on what the crosshair is on, or in front of the camera
static const char *ME_ShownName( const char *name );
static void ME_ItemAxis( const meItem_t *it, matrix3_t axis );

// a placed map ("#name") turns and scales around its bottom middle, the point it was put down by,
// not its origin, which can be far from it. That point in its own space; qfalse if it isn't a map
static qboolean ME_MapPivot( const meItem_t *it, vec3_t pivot ) {
	vec3_t mins, maxs;

	if ( it->kind != ME_ITEM_MODEL || it->model[0] != '#' || !it->h )
		return qfalse;
	re->ModelBounds( it->h, mins, maxs );
	pivot[0] = ( mins[0] + maxs[0] ) * 0.5f;
	pivot[1] = ( mins[1] + maxs[1] ) * 0.5f;
	pivot[2] = mins[2];
	return qtrue;
}

// a point in the item's own space, where it is in the world
static void ME_ItemPoint( const meItem_t *it, const vec3_t local, vec3_t out ) {
	matrix3_t axis;

	ME_ItemAxis( it, axis );
	VectorCopy( it->org, out );
	for ( int i = 0; i < 3; i++ )
		VectorMA( out, local[i], axis[i], out );
}

// the item moved so a point in its own space is at that place in the world
static void ME_PutPointAt( meItem_t *it, const vec3_t local, const vec3_t world ) {
	matrix3_t axis;

	ME_ItemAxis( it, axis );
	VectorCopy( world, it->org );
	for ( int i = 0; i < 3; i++ )
		VectorMA( it->org, -local[i], axis[i], it->org );
}

static void ME_PlaceAt( meItem_t *it, const vec3_t at, const vec3_t normal ) {
	switch ( it->kind ) {
	case ME_ITEM_MODEL:
	case ME_ITEM_PROP:
		VectorCopy( at, it->org );
		break;
	case ME_ITEM_LIGHT:
	case ME_ITEM_SPEAKER:
		VectorMA( at, 16.0f, normal, it->org );
		break;
	case ME_ITEM_BRUSH:
		// on a floor, under a ceiling, out from a wall; on the grid
		if ( normal[2] > 0.7f ) {
			VectorCopy( at, it->org );
		} else if ( normal[2] < -0.7f ) {
			VectorCopy( at, it->org );
			it->org[2] -= it->size[2];
		} else {
			VectorMA( at, Q_max( it->size[0], it->size[1] ) * 0.5f, normal, it->org );
			it->org[2] -= it->size[2] * 0.5f;
		}
		if ( me.grid > 0 ) {
			it->org[0] = floorf( it->org[0] / me.grid + 0.5f ) * me.grid;
			it->org[1] = floorf( it->org[1] / me.grid + 0.5f ) * me.grid;
		}
		break;
	default:
		// a box sits on a floor, stands out from a wall
		if ( normal[2] > 0.7f ) {
			VectorCopy( at, it->org );
			it->org[2] += it->size[2];
		} else {
			VectorMA( at, Q_max( it->size[0], it->size[1] ), normal, it->org );
		}
		break;
	}
}

static void ME_AddItem( int kind ) {
	meItem_t *it;
	vec3_t forward, at, normal;
	trace_t tr;

	if ( kind == ME_ITEM_MODEL && !me.pickModel[0] ) {
		ME_Message( S_COLOR_YELLOW "Pick a model from the list first" );
		return;
	}
	if ( !( it = ME_NewItem( kind ) ) )
		return;
	if ( kind == ME_ITEM_FOG ) {
		VectorSet( it->size, 128, 128, 64 );
		VectorSet( it->color, 0.6f, 0.62f, 0.66f );
		it->fogDepth = 768.0f;
	}
	if ( kind == ME_ITEM_WEATHER ) {
		VectorSet( it->size, 512, 512, 256 );
		ME_WeatherDefaults( it, 1 );
		it->wOutside = qtrue;		// the map's outdoors only: no rain under its roofs (a saved box keeps its own)
	}
	if ( kind == ME_ITEM_BRUSH ) {
		static const float sizes[ME_SHAPE_CUSTOM][3] = { { 64, 64, 64 }, { 128, 64, 64 }, { 64, 64, 128 }, { 128, 64, 64 } };
		const char *aim = ME_AimShader();
		const int shader = ME_BrushShaderIndex( aim[0] ? aim : me.bLastTex );

		it->bShape = Com_Clampi( 0, ME_SHAPE_CUSTOM - 1, me.bAddShape );
		VectorCopy( sizes[it->bShape], it->size );
		it->bSides = it->bShape == ME_SHAPE_STAIRS ? 4 : 12;
		ME_MakeShape( it );
		for ( int f = 0; f < it->numFaces; f++ )
			it->faces[f].shader = (byte)shader;
		it->ang[YAW] = AngleNormalize360( ME_Round( ( me.camAng[YAW] + 180.0f ) / 90.0f ) * 90.0f );
	}
	if ( kind == ME_ITEM_MODEL ) {
		Q_strncpyz( it->model, me.pickModel, sizeof( it->model ) );
		if ( it->model[0] != '#' )
			it->ang[YAW] = AngleNormalize360( ME_Round( ( me.camAng[YAW] + 180.0f ) / 15.0f ) * 15.0f );
	}
	// what the middle of the screen is on
	AngleVectors( me.camAng, forward, NULL, NULL );
	VectorMA( me.camOrg, ME_TRACE_DIST, forward, at );
	CM_BoxTrace( &tr, me.camOrg, at, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	if ( tr.fraction < 1.0f && !tr.allsolid ) {
		VectorCopy( tr.endpos, at );
		VectorCopy( tr.plane.normal, normal );
	} else {
		VectorMA( me.camOrg, 128.0f, forward, at );
		VectorSet( normal, 0, 0, 1 );
	}
	ME_PlaceAt( it, at, normal );
	if ( kind == ME_ITEM_MODEL && it->model[0] == '#' ) {
		vec3_t pivot;

		ME_RegisterItem( it );
		if ( !ME_MapPivot( it, pivot ) ) {
			ME_Message( va( S_COLOR_YELLOW "%s couldn't be loaded", ME_ShownName( it->model ) ) );
			return;
		}
		ME_PutPointAt( it, pivot, at );
	}
	me.numItems++;
	ME_Select( ME_SEL_ITEM, me.numItems - 1 );
	me.tab = ME_ItemTab( kind );
	ME_Changed();
}

static void ME_CopySelected( void ) {
	meItem_t *src = ME_SelectedItem(), *it;

	if ( !src || !( it = ME_NewItem( src->kind ) ) )
		return;
	*it = *src;
	it->org[0] += 16.0f;
	it->org[1] += 16.0f;
	// a brush gets a model of its own
	if ( it->kind == ME_ITEM_BRUSH ) {
		it->h = 0;
		it->bKey = 0;
		it->bFrom = -1;
	}
	me.numItems++;
	ME_Select( ME_SEL_ITEM, me.numItems - 1 );
	ME_Changed();
}

static void ME_DeleteSelected( void ) {
	meItem_t *it = ME_SelectedItem();
	int from = -1;

	if ( !it )
		return;
	if ( it->kind == ME_ITEM_PROP )
		me.propsDirty = qtrue;
	if ( it->kind == ME_ITEM_BRUSH ) {
		from = it->bFrom;
		ME_FreeBrush( it );
	}
	memmove( &me.items[me.sel], &me.items[me.sel + 1], ( me.numItems - me.sel - 1 ) * sizeof( me.items[0] ) );
	me.numItems--;
	// a brush made from the map's: the map's comes back
	for ( int i = 0; from >= 0 && i < me.numItems; i++ ) {
		if ( ME_ItemIsBrush( &me.items[i] ) && me.items[i].numSeeds == 1 && me.items[i].seeds[0][1] == from ) {
			memmove( &me.items[i], &me.items[i + 1], ( me.numItems - i - 1 ) * sizeof( me.items[0] ) );
			me.numItems--;
			me.propsDirty = qtrue;
			break;
		}
	}
	me.bFaces = 0;
	me.bDrag = -1;
	me.selKind = ME_SEL_NONE;
	me.sel = -1;
	me.grabbing = qfalse;
	ME_Changed();
}

static void ME_Grab( void ) {
	meItem_t *it = ME_SelectedItem();

	if ( me.grabbing ) {
		me.grabbing = qfalse;
		return;
	}
	if ( !it ) {
		ME_Message( S_COLOR_YELLOW "Only what was placed here can be moved" );
		return;
	}
	VectorCopy( it->org, me.grabFrom );
	me.grabbing = qtrue;
}

static void ME_CancelGrab( void ) {
	meItem_t *it = ME_SelectedItem();

	if ( me.grabbing && it )
		VectorCopy( me.grabFrom, it->org );
	me.grabbing = qfalse;
}

// a click on the world found a prop of the map's
static qboolean ME_ChooseProp( int tri ) {
	if ( tri < 0 )
		return qfalse;
	me.candSeeds[0][0] = me.tris[tri].surf;
	me.candSeeds[0][1] = me.tris[tri].local;
	if ( !ME_CollectSeeds( me.candSeeds, 1, qtrue, me.candMins, me.candMaxs ) )
		return qfalse;
	me.numCandSeeds = 1;
	me.candTris = me.numCompTris;
	me.grabbing = qfalse;
	me.selKind = ME_SEL_PROP;
	me.sel = 0;
	me.tab = ME_TAB_MODELS;
	return qtrue;
}

// the brush a triangle hit lies on: the one just behind where the ray met it, the smallest if
// there are more; -1 none
static int ME_BrushAt( int tri, const vec3_t org, const vec3_t dir, float dist ) {
	vec3_t e1, e2, n, p;
	float best = 0.0f;
	int found = -1;

	if ( tri < 0 || tri >= me.numTris || !me.numBrushes )
		return -1;
	VectorSubtract( me.bspVerts[me.tris[tri].v[1]], me.bspVerts[me.tris[tri].v[0]], e1 );
	VectorSubtract( me.bspVerts[me.tris[tri].v[2]], me.bspVerts[me.tris[tri].v[0]], e2 );
	CrossProduct( e1, e2, n );
	if ( VectorNormalize( n ) <= 0.0f )
		return -1;
	// facing the camera, and a unit behind the face
	if ( DotProduct( n, dir ) > 0.0f )
		VectorNegate( n, n );
	VectorMA( org, dist, dir, p );
	VectorMA( p, -1.0f, n, p );
	for ( int b = 0; b < me.numBrushes; b++ ) {
		float size = 1.0f;

		if ( !me.brushNum[b] || !ME_PointInBrush( p, b, 0.0f ) || !ME_TriOnBrush( tri, b ) )
			continue;
		for ( int a = 0; a < 3; a++ )
			size *= Q_max( 1.0f, me.brushMaxs[b][a] - me.brushMins[b][a] );
		if ( found < 0 || size < best ) {
			best = size;
			found = b;
		}
	}
	return found;
}

static qboolean ME_CandIsBrush( void ) {
	return (qboolean)( me.numCandSeeds == 1 && me.candSeeds[0][0] == -1 );
}

static qboolean ME_ItemIsBrush( const meItem_t *it ) {
	return (qboolean)( it->kind == ME_ITEM_PROP && it->numSeeds >= 1 && it->seeds[0][0] == -1 );
}

// a click on the world found a brush of the map's: its faces, to lift like a prop
static qboolean ME_ChooseBrush( int b ) {
	const int seeds[1][2] = { { -1, b } };

	if ( b < 0 || !ME_CollectSeeds( seeds, 1, qtrue, me.candMins, me.candMaxs ) )
		return qfalse;
	me.candSeeds[0][0] = -1;
	me.candSeeds[0][1] = b;
	me.numCandSeeds = 1;
	me.candTris = me.numCompTris;
	me.grabbing = qfalse;
	me.selKind = ME_SEL_PROP;
	me.sel = 0;
	me.tab = ME_TAB_MODELS;
	return qtrue;
}

// pieces next to the prop that are inside what it covers: a lamp's glass, a table's legs
static void ME_TakeTouching( void ) {
	meItem_t *it = ME_SelectedItem();
	int ( *seeds )[2] = me.candSeeds, *numSeeds = &me.numCandSeeds, added = 0;
	vec3_t mins, maxs, size;

	if ( it && it->kind == ME_ITEM_PROP ) {
		seeds = it->seeds;
		numSeeds = &it->numSeeds;
	} else if ( me.selKind != ME_SEL_PROP ) {
		return;
	}
	if ( !ME_CollectSeeds( seeds, *numSeeds, qfalse, mins, maxs ) )
		return;
	VectorSubtract( maxs, mins, size );
	for ( int i = 0; i < 3; i++ ) {
		mins[i] -= 8.0f + size[i] * 0.25f;
		maxs[i] += 8.0f + size[i] * 0.25f;
	}
	for ( int i = 0; i < me.numTris && *numSeeds < ME_MAX_SEEDS; i++ ) {
		const meTri_t *t = &me.tris[i];
		const int start = me.numCompTris;
		vec3_t pmins, pmaxs;
		qboolean inside = qtrue;

		// not ours already, not another's
		if ( me.triStamp[i] == me.stamp || me.triTaken[i] )
			continue;
		for ( int c = 0; c < 3 && inside; c++ ) {
			for ( int a = 0; a < 3; a++ ) {
				if ( me.bspVerts[t->v[c]][a] < mins[a] || me.bspVerts[t->v[c]][a] > maxs[a] )
					inside = qfalse;
			}
		}
		if ( !inside )
			continue;
		ClearBounds( pmins, pmaxs );
		if ( ME_Grow( i, qtrue, pmins, pmaxs ) ) {
			for ( int a = 0; a < 3; a++ ) {
				if ( pmins[a] < mins[a] || pmaxs[a] > maxs[a] )
					inside = qfalse;
			}
		} else {
			inside = qfalse;
		}
		if ( !inside ) {
			// stays stamped, so it isn't tried again
			me.numCompTris = start;
			continue;
		}
		seeds[*numSeeds][0] = t->surf;
		seeds[*numSeeds][1] = t->local;
		( *numSeeds )++;
		added++;
	}
	if ( me.selKind == ME_SEL_PROP ) {
		ME_CollectSeeds( me.candSeeds, me.numCandSeeds, qtrue, me.candMins, me.candMaxs );
		me.candTris = me.numCompTris;
	}
	if ( it ) {
		it->registered = qfalse;
		me.propsDirty = qtrue;
		ME_Changed();
	}
	ME_Message( added ? va( "Took %i more piece%s", added, added == 1 ? "" : "s" ) : "Nothing else close enough to take" );
}

// the chosen prop out of the map, a model of its own: where it was, or gone
static void ME_LiftProp( qboolean removed, qboolean grab ) {
	meItem_t *it;

	if ( me.selKind != ME_SEL_PROP )
		return;
	if ( !re->ext.WorldPieceModel || !re->ext.HideWorldTriangles ) {
		ME_Message( S_COLOR_YELLOW "Lifting the map's props needs the vanilla renderer" );
		return;
	}
	if ( !( it = ME_NewItem( ME_ITEM_PROP ) ) )
		return;
	memcpy( it->seeds, me.candSeeds, sizeof( it->seeds ) );
	it->numSeeds = me.numCandSeeds;
	ME_BuildProp( it );
	if ( !it->h ) {
		ME_Message( S_COLOR_YELLOW "Couldn't make a model of it" );
		return;
	}
	VectorCopy( it->pivot, it->org );
	it->removed = removed;
	me.numItems++;
	ME_Select( ME_SEL_ITEM, me.numItems - 1 );
	me.tab = ME_TAB_MODELS;
	me.propsDirty = qtrue;
	ME_Changed();
	ME_Message( removed ? "Hidden; Shown brings it back" : "Lifted out: drag its arrows, or G, to move it" );
	if ( grab )
		ME_Grab();
}

static void ME_ItemBounds( meItem_t *it, vec3_t mins, vec3_t maxs );

// the chosen prop, lifted or not, swapped for the model picked in the list: the prop hidden,
// the model standing where it stood, as big as fits in the space it took
static void ME_SwapProp( void ) {
	meItem_t *prop, *it;
	vec3_t mins, maxs, m0, m1;
	float fit = 0.0f;
	qhandle_t h;

	if ( !me.pickModel[0] || me.pickModel[0] == '#' ) {
		ME_Message( S_COLOR_YELLOW "Pick a model in the list first" );
		return;
	}
	if ( !( h = re->RegisterModel( me.pickModel ) ) ) {
		ME_Message( S_COLOR_YELLOW "That model couldn't be loaded" );
		return;
	}
	if ( me.selKind == ME_SEL_PROP ) {
		VectorCopy( me.candMins, mins );
		VectorCopy( me.candMaxs, maxs );
		ME_LiftProp( qtrue, qfalse );
		if ( !( prop = ME_SelectedItem() ) || prop->kind != ME_ITEM_PROP )
			return;
	} else {
		if ( !( prop = ME_SelectedItem() ) || prop->kind != ME_ITEM_PROP )
			return;
		ME_ItemBounds( prop, mins, maxs );
		prop->removed = qtrue;
		me.propsDirty = qtrue;
	}
	if ( me.numItems >= ME_MAX_ITEMS ) {
		ME_Changed();
		ME_Message( S_COLOR_YELLOW "Hidden, but there's no room for another model" );
		return;
	}
	re->ModelBounds( h, m0, m1 );
	for ( int i = 0; i < 3; i++ ) {
		if ( m1[i] - m0[i] > 1.0f && maxs[i] - mins[i] > 1.0f ) {
			const float f = ( maxs[i] - mins[i] ) / ( m1[i] - m0[i] );

			if ( fit <= 0.0f || f < fit )
				fit = f;
		}
	}
	fit = fit > 0.0f ? Com_Clamp( 0.05f, 50.0f, floorf( fit * 100.0f + 0.5f ) / 100.0f ) : 1.0f;
	it = ME_NewItem( ME_ITEM_MODEL );
	Q_strncpyz( it->model, me.pickModel, sizeof( it->model ) );
	it->scale = fit;
	// its bottom middle on the prop's
	it->org[0] = ( mins[0] + maxs[0] ) * 0.5f - ( m0[0] + m1[0] ) * 0.5f * fit;
	it->org[1] = ( mins[1] + maxs[1] ) * 0.5f - ( m0[1] + m1[1] ) * 0.5f * fit;
	it->org[2] = mins[2] - m0[2] * fit;
	me.numItems++;
	ME_Select( ME_SEL_ITEM, me.numItems - 1 );
	me.tab = ME_TAB_MODELS;
	ME_Changed();
	ME_Message( va( "Swapped for %s: turn or scale it to fit; the prop is hidden in the list", ME_ShownName( it->model ) ) );
}

/*
===============================================================================

Saving and loading

===============================================================================
*/

// maps/mp/ffa3.bsp: mp/ffa3
static const char *ME_MapBase( void ) {
	static char name[MAX_QPATH];

	Q_strncpyz( name, !Q_stricmpn( cl.mapname, "maps/", 5 ) ? cl.mapname + 5 : cl.mapname, sizeof( name ) );
	COM_StripExtension( name, name, sizeof( name ) );
	return name;
}

// mapedits/mp/ffa3.ent
static const char *ME_Path( void ) {
	return va( ME_DIR "/%s" ME_EXT, ME_MapBase() );
}

// mapedits/mp/ffa3/<name>.ent
static const char *ME_LayoutDir( void ) {
	return va( ME_DIR "/%s", ME_MapBase() );
}

// the edits a map used to load by itself, mapedits/<map>.ent, now a layout like the others
#define ME_OLD_LAYOUT		"old-saved-edits"

static const char *ME_LayoutPath( const char *name ) {
	if ( !Q_stricmp( name, ME_OLD_LAYOUT ) )
		return ME_Path();
	return va( ME_DIR "/%s/%s" ME_EXT, ME_MapBase(), name );
}

static qboolean ME_LayoutChar( int ch ) {
	return (qboolean)( isalnum( ch ) || ch == '_' || ch == '-' );
}

static qboolean ME_LayoutNameOk( const char *name ) {
	if ( !name[0] )
		return qfalse;
	for ( ; *name; name++ ) {
		if ( !ME_LayoutChar( *name ) )
			return qfalse;
	}
	return qtrue;
}

static void ME_Print( fileHandle_t f, const char *key, const char *value ) {
	FS_Printf( f, "\"%s\" \"%s\"\n", key, value );
}

static const char *ME_Vec( const vec3_t v ) {
	return va( "%g %g %g", ME_Round( v[0] * 10.0f ) / 10.0f, ME_Round( v[1] * 10.0f ) / 10.0f, ME_Round( v[2] * 10.0f ) / 10.0f );
}

// a brush's face as words: its plane, its part, its texture's scale, shift and turn, the texture
static const char *ME_FaceText( const meFace_t *fc ) {
	return va( "%g %g %g %g %i %g %g %g %g %g %s", fc->plane[0], fc->plane[1], fc->plane[2], ME_Round( fc->plane[3] * 100.0f ) / 100.0f, fc->part,
		fc->tex[0], fc->tex[1], fc->tex[2], fc->tex[3], fc->tex[4], ME_BrushShaderName( fc->shader )[0] ? ME_BrushShaderName( fc->shader ) : "-" );
}

// a face back from its words; qfalse if they aren't one
static qboolean ME_ParseFace( const char *text, meFace_t *fc ) {
	char shader[MAX_QPATH];
	int part;

	memset( fc, 0, sizeof( *fc ) );
	if ( sscanf( text, "%f %f %f %f %i %f %f %f %f %f %63s", &fc->plane[0], &fc->plane[1], &fc->plane[2], &fc->plane[3], &part,
		&fc->tex[0], &fc->tex[1], &fc->tex[2], &fc->tex[3], &fc->tex[4], shader ) < 11 )
		return qfalse;
	VectorNormalize( fc->plane );
	fc->part = (byte)Com_Clampi( 0, ME_MAX_BPARTS - 1, part );
	fc->shader = (byte)ME_BrushShaderIndex( strcmp( shader, "-" ) ? shader : "" );
	fc->tex[0] = Com_Clamp( 0.01f, 16.0f, fc->tex[0] );
	fc->tex[1] = Com_Clamp( 0.01f, 16.0f, fc->tex[1] );
	return qtrue;
}

// the edits written to the file; how many, -1 if it couldn't be
static int ME_SaveTo( const char *path ) {
	fileHandle_t f;
	int count = 0;

	if ( !me.map[0] )
		return -1;
	f = FS_FOpenFileWrite( path );
	if ( !f ) {
		ME_Message( S_COLOR_RED "Couldn't write the file" );
		return -1;
	}
	FS_Printf( f, "%s", ME_HEADER );
	for ( int i = 0; i < me.numItems; i++ ) {
		const meItem_t *it = &me.items[i];

		FS_Printf( f, "{\n" );
		if ( it->kind == ME_ITEM_MODEL ) {
			// a misc_model_static is drawn by the cgame from the entity string
			ME_Print( f, "classname", "misc_model_static" );
			ME_Print( f, "model", it->model );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "angles", ME_Vec( it->ang ) );
			if ( it->scale != 1.0f )
				ME_Print( f, "modelscale", va( "%g", it->scale ) );
		} else if ( it->kind == ME_ITEM_PROP ) {
			char seeds[MAX_STRING_CHARS] = "";

			for ( int j = 0; j < it->numSeeds; j++ )
				Q_strcat( seeds, sizeof( seeds ), va( "%s%i:%i", j ? " " : "", it->seeds[j][0], it->seeds[j][1] ) );
			// the map's own, found again by its pieces
			ME_Print( f, "classname", "rpm_prop" );
			ME_Print( f, "seeds", seeds );
			ME_Print( f, "from", ME_Vec( it->pivot ) );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "angles", ME_Vec( it->ang ) );
			if ( it->scale != 1.0f )
				ME_Print( f, "modelscale", va( "%g", it->scale ) );
			if ( it->removed )
				ME_Print( f, "removed", "1" );
		} else if ( it->kind == ME_ITEM_SPEAKER ) {
			// looped on or off, and global: a target_speaker's spawnflags
			ME_Print( f, "classname", "target_speaker" );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "noise", it->noise );
			ME_Print( f, "spawnflags", va( "%i", ( it->off ? 2 : 1 ) | ( it->global ? 4 : 0 ) ) );
		} else if ( it->kind == ME_ITEM_FOG ) {
			ME_Print( f, "classname", "rpm_fogvolume" );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "size", ME_Vec( it->size ) );
			ME_Print( f, "_color", va( "%g %g %g", it->color[0], it->color[1], it->color[2] ) );
			ME_Print( f, "depth", va( "%i", ME_Round( it->fogDepth ) ) );
		} else if ( it->kind == ME_ITEM_WEATHER ) {
			ME_Print( f, "classname", "rpm_weather" );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "size", ME_Vec( it->size ) );
			ME_Print( f, "weather", meWeathers[Com_Clampi( 0, ME_NUM_WEATHERS - 1, it->wType )].command );
			ME_Print( f, "_color", va( "%g %g %g %g", it->color[0], it->color[1], it->color[2], it->wAlpha ) );
			ME_Print( f, "falling", va( "%i %g %g %g %g %i %i", it->wCount, it->wGravity, it->wWidth, it->wHeight, it->wFade, it->wBlend,
				it->wOutside ? 1 : 0 ) );
			ME_Print( f, "wind", ME_Vec( it->wWind ) );
		} else if ( it->kind == ME_ITEM_BRUSH ) {
			// its shape, then every face: plane, part, texture's scale, shift and turn, texture
			ME_Print( f, "classname", "rpm_brush" );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "angles", ME_Vec( it->ang ) );
			ME_Print( f, "shape", meShapeWords[Com_Clampi( 0, ME_NUM_SHAPES - 1, it->bShape )] );
			ME_Print( f, "size", ME_Vec( it->size ) );
			ME_Print( f, "sides", va( "%i", it->bSides ) );
			if ( it->bFrom >= 0 )
				ME_Print( f, "from", va( "%i", it->bFrom ) );
			for ( int k = 0; k < it->numFaces; k++ )
				ME_Print( f, va( "face%i", k ), ME_FaceText( &it->faces[k] ) );
		} else if ( it->kind == ME_ITEM_LIGHT ) {
			ME_Print( f, "classname", "rpm_light" );
			ME_Print( f, "origin", ME_Vec( it->org ) );
			ME_Print( f, "radius", va( "%i", ME_Round( it->radius ) ) );
			ME_Print( f, "_color", va( "%g %g %g", it->color[0], it->color[1], it->color[2] ) );
			if ( it->style >= 0 )
				ME_Print( f, "style", va( "%i", it->style ) );
		}
		FS_Printf( f, "}\n" );
		count++;
	}
	for ( int i = 0; i < MAX_LIGHT_STYLES; i++ ) {
		const meStyle_t *s = &me.styles[i];

		if ( !s->override )
			continue;
		FS_Printf( f, "{\n" );
		ME_Print( f, "classname", "rpm_lightstyle" );
		ME_Print( f, "style", va( "%i", i ) );
		ME_Print( f, "value", s->pattern );
		ME_Print( f, "_color", va( "%g %g %g", s->color[0], s->color[1], s->color[2] ) );
		FS_Printf( f, "}\n" );
		count++;
	}
	for ( int i = 1; i < ME_MAX_FOGS; i++ ) {
		const meFog_t *fog = &me.fogs[i];

		if ( !fog->override )
			continue;
		FS_Printf( f, "{\n" );
		ME_Print( f, "classname", "rpm_fog" );
		ME_Print( f, "fog", va( "%i", i ) );
		ME_Print( f, "_color", va( "%g %g %g", fog->color[0], fog->color[1], fog->color[2] ) );
		ME_Print( f, "depth", va( "%i", ME_Round( fog->depth ) ) );
		FS_Printf( f, "}\n" );
		count++;
	}
	for ( int i = 0; i < me.numEnts; i++ ) {
		if ( !me.ents[i].hidden )
			continue;
		FS_Printf( f, "{\n" );
		ME_Print( f, "classname", "rpm_hide" );
		ME_Print( f, "model", va( "*%i", me.ents[i].bmodel ) );
		FS_Printf( f, "}\n" );
		count++;
	}
	// a texture's surfaces, as many entities as it takes
	for ( int n = 0; n < me.numTexNames; n++ ) {
		for ( int from = 0; from < me.numTexSurfs; ) {
			char ranges[ME_TEX_CHUNK + 16];

			ME_TexRanges( n, &from, ranges, sizeof( ranges ) );
			if ( !ranges[0] )
				break;
			FS_Printf( f, "{\n" );
			ME_Print( f, "classname", "rpm_texture" );
			ME_Print( f, "shader", me.texNames[n] );
			ME_Print( f, "surfaces", ranges );
			FS_Printf( f, "}\n" );
			count++;
		}
	}
	FS_FCloseFile( f );
	return count;
}

static qboolean ME_LayoutNameOk( const char *name );
static void ME_SaveLayout( const char *name );

// edits are kept only as layouts, never by the map itself: the layout named, or the
// Layouts panel to name one
static qboolean ME_Save( void ) {
	if ( ME_LayoutNameOk( me.layoutName ) ) {
		ME_SaveLayout( me.layoutName );
		me.dirty = qfalse;
		return qtrue;
	}
	me.showLayouts = qtrue;
	me.field = ME_FIELD_LAYOUT;
	ME_Message( S_COLOR_YELLOW "Name a layout to keep the edits in" );
	return qfalse;
}

typedef struct {
	char	key[MAX_QPATH];
	char	value[ME_CMD_LEN];
} meKv_t;

static const char *ME_Value( const meKv_t *kv, int num, const char *key, const char *def ) {
	for ( int i = 0; i < num; i++ ) {
		if ( !Q_stricmp( kv[i].key, key ) )
			return kv[i].value;
	}
	return def;
}

static void ME_LoadEntity( const meKv_t *kv, int num ) {
	const char *classname = ME_Value( kv, num, "classname", "" );
	meItem_t *it;

	if ( !Q_stricmp( classname, "misc_model_static" ) ) {
		if ( !( it = ME_NewItem( ME_ITEM_MODEL ) ) )
			return;
		Q_strncpyz( it->model, ME_Value( kv, num, "model", "" ), sizeof( it->model ) );
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		ME_ParseVector( ME_Value( kv, num, "angles", "0 0 0" ), it->ang );
		it->scale = Com_Clamp( 0.05f, 50.0f, atof( ME_Value( kv, num, "modelscale", "1" ) ) );
		me.numItems++;
	} else if ( !Q_stricmp( classname, "rpm_prop" ) ) {
		const char *p = ME_Value( kv, num, "seeds", "" );

		if ( !( it = ME_NewItem( ME_ITEM_PROP ) ) )
			return;
		while ( *p && it->numSeeds < ME_MAX_SEEDS ) {
			int surf, local;

			while ( *p == ' ' )
				p++;
			if ( sscanf( p, "%i:%i", &surf, &local ) != 2 )
				break;
			it->seeds[it->numSeeds][0] = surf;
			it->seeds[it->numSeeds][1] = local;
			it->numSeeds++;
			while ( *p && *p != ' ' )
				p++;
		}
		ME_ParseVector( ME_Value( kv, num, "from", "0 0 0" ), it->pivot );
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		ME_ParseVector( ME_Value( kv, num, "angles", "0 0 0" ), it->ang );
		it->scale = Com_Clamp( 0.05f, 50.0f, atof( ME_Value( kv, num, "modelscale", "1" ) ) );
		it->removed = (qboolean)( atoi( ME_Value( kv, num, "removed", "0" ) ) != 0 );
		if ( it->numSeeds )
			me.numItems++;
	} else if ( !Q_stricmp( classname, "target_speaker" ) ) {
		const int flags = atoi( ME_Value( kv, num, "spawnflags", "1" ) );

		if ( !( it = ME_NewItem( ME_ITEM_SPEAKER ) ) )
			return;
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		Q_strncpyz( it->noise, ME_Value( kv, num, "noise", "" ), sizeof( it->noise ) );
		it->off = (qboolean)( ( flags & 2 ) && !( flags & 1 ) );
		it->global = (qboolean)( ( flags & 4 ) != 0 );
		me.numItems++;
	} else if ( !Q_stricmp( classname, "rpm_light" ) ) {
		if ( !( it = ME_NewItem( ME_ITEM_LIGHT ) ) )
			return;
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		ME_ParseVector( ME_Value( kv, num, "_color", "1 1 1" ), it->color );
		it->radius = Com_Clamp( 8.0f, 2000.0f, atof( ME_Value( kv, num, "radius", "200" ) ) );
		it->style = Com_Clampi( -1, MAX_LIGHT_STYLES - 1, atoi( ME_Value( kv, num, "style", "-1" ) ) );
		me.numItems++;
	} else if ( !Q_stricmp( classname, "rpm_brush" ) ) {
		if ( !( it = ME_NewItem( ME_ITEM_BRUSH ) ) )
			return;
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		ME_ParseVector( ME_Value( kv, num, "angles", "0 0 0" ), it->ang );
		ME_ParseVector( ME_Value( kv, num, "size", "64 64 64" ), it->size );
		for ( int i = 0; i < 3; i++ )
			it->size[i] = Com_Clamp( 1.0f, 8192.0f, it->size[i] );
		it->bShape = ME_ShapeByWord( ME_Value( kv, num, "shape", "box" ) );
		if ( it->bShape < 0 )
			it->bShape = ME_SHAPE_CUSTOM;
		it->bSides = Com_Clampi( 2, ME_MAX_SIDES, atoi( ME_Value( kv, num, "sides", "12" ) ) );
		it->bFrom = atoi( ME_Value( kv, num, "from", "-1" ) );
		for ( int k = 0; k < ME_MAX_BFACES; k++ ) {
			const char *text = ME_Value( kv, num, va( "face%i", k ), "" );

			if ( !text[0] || !ME_ParseFace( text, &it->faces[it->numFaces] ) )
				break;
			it->numFaces++;
		}
		// a shape saved without its faces is made from its size
		if ( !it->numFaces )
			ME_MakeShape( it );
		if ( it->numFaces >= 4 )
			me.numItems++;
	} else if ( !Q_stricmp( classname, "rpm_trigger" ) ) {
		return;		// the old triggers: the world editor has them now (zones)
	} else if ( !Q_stricmp( classname, "rpm_lightstyle" ) ) {
		const int style = atoi( ME_Value( kv, num, "style", "-1" ) );

		if ( style < 0 || style >= MAX_LIGHT_STYLES )
			return;
		me.styles[style].override = qtrue;
		Q_strncpyz( me.styles[style].pattern, ME_Value( kv, num, "value", "z" ), sizeof( me.styles[style].pattern ) );
		ME_ParseVector( ME_Value( kv, num, "_color", "1 1 1" ), me.styles[style].color );
	} else if ( !Q_stricmp( classname, "rpm_fogvolume" ) ) {
		if ( !( it = ME_NewItem( ME_ITEM_FOG ) ) )
			return;
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		ME_ParseVector( ME_Value( kv, num, "size", "128 128 64" ), it->size );
		for ( int i = 0; i < 3; i++ )
			it->size[i] = Com_Clamp( 1.0f, 16384.0f, it->size[i] );
		ME_ParseVector( ME_Value( kv, num, "_color", "0.6 0.6 0.6" ), it->color );
		it->fogDepth = Com_Clamp( 16.0f, ME_FOG_NONE, atof( ME_Value( kv, num, "depth", "768" ) ) );
		me.numItems++;
	} else if ( !Q_stricmp( classname, "rpm_weather" ) ) {
		float c[4] = { 1, 1, 1, 1 }, g[7] = { 0 };

		if ( !( it = ME_NewItem( ME_ITEM_WEATHER ) ) )
			return;
		ME_ParseVector( ME_Value( kv, num, "origin", "0 0 0" ), it->org );
		ME_ParseVector( ME_Value( kv, num, "size", "512 512 256" ), it->size );
		for ( int i = 0; i < 3; i++ )
			it->size[i] = Com_Clamp( 8.0f, 32768.0f, it->size[i] );
		ME_WeatherDefaults( it, ME_WeatherIndex( ME_Value( kv, num, "weather", "rain" ) ) );
		if ( sscanf( ME_Value( kv, num, "_color", "" ), "%f %f %f %f", &c[0], &c[1], &c[2], &c[3] ) == 4 ) {
			for ( int i = 0; i < 3; i++ )
				it->color[i] = Com_Clamp( 0.0f, 1.0f, c[i] );
			it->wAlpha = Com_Clamp( 0.0f, 1.0f, c[3] );
		}
		if ( sscanf( ME_Value( kv, num, "falling", "" ), "%f %f %f %f %f %f %f", &g[0], &g[1], &g[2], &g[3], &g[4], &g[5], &g[6] ) == 7 ) {
			it->wCount = Com_Clampi( 1, ME_WEATHER_MAX, (int)g[0] );
			it->wGravity = Com_Clamp( -8000.0f, 8000.0f, g[1] );
			it->wWidth = Com_Clamp( 0.1f, 512.0f, g[2] );
			it->wHeight = Com_Clamp( 0.1f, 512.0f, g[3] );
			it->wFade = Com_Clamp( 0.01f, 100.0f, g[4] );
			it->wBlend = g[5] != 0.0f;
			it->wOutside = (qboolean)( g[6] != 0.0f );
		}
		ME_ParseVector( ME_Value( kv, num, "wind", "0 0 0" ), it->wWind );
		me.numItems++;
	} else if ( !Q_stricmp( classname, "rpm_fog" ) ) {
		const int fog = atoi( ME_Value( kv, num, "fog", "0" ) );

		if ( fog <= 0 || fog >= ME_MAX_FOGS )
			return;
		me.fogs[fog].override = qtrue;
		ME_ParseVector( ME_Value( kv, num, "_color", "0.5 0.5 0.5" ), me.fogs[fog].color );
		me.fogs[fog].depth = Com_Clamp( 16.0f, ME_FOG_NONE, atof( ME_Value( kv, num, "depth", "1024" ) ) );
		me.fogsDirty = qtrue;
	} else if ( !Q_stricmp( classname, "rpm_hide" ) ) {
		const char *model = ME_Value( kv, num, "model", "" );
		const int bmodel = model[0] == '*' ? atoi( model + 1 ) : 0;

		for ( int i = 0; i < me.numEnts; i++ ) {
			if ( bmodel && me.ents[i].bmodel == bmodel )
				me.ents[i].hidden = qtrue;
		}
	} else if ( !Q_stricmp( classname, "rpm_texture" ) && me.surfTex ) {
		const int n = ME_TexName( ME_Value( kv, num, "shader", "" ) );

		if ( n < 0 )
			return;
		ME_TexParseRanges( ME_Value( kv, num, "surfaces", "" ), n );
		ME_TexTidy();
		me.texDirty = qtrue;
	}
}

// the edits in the file in place of the ones shown; qfalse if there's no file
static qboolean ME_LoadFrom( const char *path ) {
	static meKv_t kv[ME_MAX_KV];
	const char *p;
	char *buf, *token;
	int num;

	ME_Clear();
	me.shared = qfalse;
	if ( FS_ReadFile( path, (void **)&buf ) <= 0 || !buf ) {
		ME_RebuildHidden();
		return qfalse;
	}
	p = buf;
	COM_BeginParseSession( "mapedit" );
	for ( ;; ) {
		token = COM_ParseExt( &p, qtrue );
		if ( !token[0] || strcmp( token, "{" ) )
			break;
		num = 0;
		for ( ;; ) {
			token = COM_ParseExt( &p, qtrue );
			if ( !token[0] || !strcmp( token, "}" ) )
				break;
			if ( num < (int)ARRAY_LEN( kv ) )
				Q_strncpyz( kv[num].key, token, sizeof( kv[num].key ) );
			token = COM_ParseExt( &p, qtrue );
			if ( num < (int)ARRAY_LEN( kv ) ) {
				Q_strncpyz( kv[num].value, token, sizeof( kv[num].value ) );
				num++;
			}
		}
		ME_LoadEntity( kv, num );
	}
	FS_FreeFile( buf );
	ME_RebuildHidden();
	return qtrue;
}

// no edits: a map always starts without any, until a layout is loaded or someone shares theirs
static void ME_Load( void ) {
	ME_Clear();
	me.shared = qfalse;
	ME_RebuildHidden();
}

/*
===============================================================================

Layouts

===============================================================================
*/

static void ME_ListLayouts( void ) {
	char list[16384], *p;
	int count;

	me.numLayouts = 0;
	if ( !me.map[0] )
		return;
	count = FS_GetFileList( ME_LayoutDir(), ME_EXT, list, sizeof( list ) );
	for ( p = list; count-- > 0 && me.numLayouts < ME_MAX_LAYOUTS; p += strlen( p ) + 1 ) {
		Q_strncpyz( me.layouts[me.numLayouts], p, sizeof( me.layouts[0] ) );
		COM_StripExtension( me.layouts[me.numLayouts], me.layouts[me.numLayouts], sizeof( me.layouts[0] ) );
		if ( me.layouts[me.numLayouts][0] )
			me.numLayouts++;
	}
	if ( FS_FileExists( ME_Path() ) && me.numLayouts < ME_MAX_LAYOUTS )
		Q_strncpyz( me.layouts[me.numLayouts++], ME_OLD_LAYOUT, sizeof( me.layouts[0] ) );
	if ( me.layoutSel >= me.numLayouts )
		me.layoutSel = -1;
}

static void ME_SaveLayout( const char *name ) {
	int count;

	if ( !ME_LayoutNameOk( name ) ) {
		ME_Message( S_COLOR_YELLOW "Name it with letters, numbers, - and _" );
		return;
	}
	count = ME_SaveTo( ME_LayoutPath( name ) );
	if ( count < 0 )
		return;
	ME_Message( va( S_COLOR_GREEN "Saved %i edits as %s", count, name ) );
	ME_ListLayouts();
}

static void ME_LoadLayout( const char *name ) {
	if ( !ME_LayoutNameOk( name ) || !ME_LoadFrom( ME_LayoutPath( name ) ) ) {
		ME_Message( va( S_COLOR_YELLOW "No layout %s", name ) );
		ME_Load();
		return;
	}
	me.dirty = qfalse;
	Q_strncpyz( me.layoutName, name, sizeof( me.layoutName ) );
	ME_Message( va( S_COLOR_GREEN "Loaded %s: Share shows it to everyone", name ) );
}

#define ME_CINE_KEPT		"_before-cinematic"

// a cinematic's map edits: a layout of this map shown while it wants it ("" or NULL: done), what
// was shown before saved aside and put back after
void CL_MapEditor_CineLayout( const char *name ) {
	if ( !name )
		name = "";
	if ( !Q_stricmp( name, me.cineLayout ) || cls.state != CA_ACTIVE || !me.map[0] )
		return;
	if ( !me.cineLayout[0] ) {
		// what's there now, kept aside
		me.cineKept = (qboolean)( ME_SaveTo( ME_LayoutPath( ME_CINE_KEPT ) ) >= 0 );
		me.cineWasShared = me.shared;
		me.cineWasDirty = me.dirty;
		Q_strncpyz( me.cineWasName, me.layoutName, sizeof( me.cineWasName ) );
	}
	Q_strncpyz( me.cineLayout, name, sizeof( me.cineLayout ) );
	if ( name[0] ) {
		if ( !ME_LayoutNameOk( name ) || !ME_LoadFrom( ME_LayoutPath( name ) ) )
			ME_Load();
		return;
	}
	// done: what was there back
	if ( me.cineKept && ME_LoadFrom( ME_LayoutPath( ME_CINE_KEPT ) ) )
		FS_HomeRemove( ME_LayoutPath( ME_CINE_KEPT ) );
	else
		ME_Load();
	me.cineKept = qfalse;
	me.shared = me.cineWasShared;
	me.dirty = me.cineWasDirty;
	Q_strncpyz( me.layoutName, me.cineWasName, sizeof( me.layoutName ) );
}

// this map's layouts, by name
int CL_MapEditor_Layouts( char ( *out )[MAX_QPATH], int max ) {
	int n = 0;

	ME_ListLayouts();
	for ( int i = 0; i < me.numLayouts && n < max; i++ ) {
		if ( Q_stricmp( me.layouts[i], ME_CINE_KEPT ) )
			Q_strncpyz( out[n++], me.layouts[i], MAX_QPATH );
	}
	return n;
}

static void ME_DeleteLayout( const char *name ) {
	if ( !ME_LayoutNameOk( name ) )
		return;
	FS_HomeRemove( ME_LayoutPath( name ) );
	ME_Message( va( "Deleted %s", name ) );
	ME_ListLayouts();
}

/*
===============================================================================

Sharing: our edits to everyone on the map with this client, theirs to us

===============================================================================
*/

static void ME_CheckMap( void );

// what the server lets through: one command a second, unless it says otherwise
static int ME_CommandGap( void ) {
	const char *info = cl.gameState.stringData + cl.gameState.stringOffsets[CS_SERVERINFO];
	const char *flood = Info_ValueForKey( info, "sv_floodProtect" );
	int value;

	if ( !flood[0] )
		return 1100;
	value = atoi( flood );
	if ( value <= 0 )
		return 0;
	return ( value == 1 ? 1000 : value ) + 100;
}

// a word, a space put in after each / and every ME_SHARE_WORD characters
static void ME_AppendSplit( char *out, int size, const char *word ) {
	int len = strlen( out ), run = 0;

	for ( ; *word && len < size - 2; word++ ) {
		out[len++] = *word;
		run++;
		if ( word[1] && ( *word == '/' || run >= ME_SHARE_WORD ) ) {
			out[len++] = ' ';
			run = 0;
		}
	}
	out[len] = '\0';
}

static void ME_QueueShare( const char *hook ) {
	if ( me.numShare < ME_MAX_SHARE )
		Q_strncpyz( me.share[me.numShare++], hook, sizeof( me.share[0] ) );
}

// one edit for a hook; "" if it isn't shared
static const char *ME_ShareItem( const meItem_t *it ) {
	static char out[ME_SHARE_LEN];

	out[0] = '\0';
	if ( it->kind == ME_ITEM_MODEL ) {
		Q_strcat( out, sizeof( out ), va( "m %s", ME_Vec( it->org ) ) );
		Q_strcat( out, sizeof( out ), va( " %s %g ", ME_Vec( it->ang ), it->scale ) );
		ME_AppendSplit( out, sizeof( out ), it->model );
	} else if ( it->kind == ME_ITEM_PROP ) {
		Q_strcat( out, sizeof( out ), va( "p %s", ME_Vec( it->pivot ) ) );
		Q_strcat( out, sizeof( out ), va( " %s", ME_Vec( it->org ) ) );
		Q_strcat( out, sizeof( out ), va( " %s %g %i", ME_Vec( it->ang ), it->scale, it->removed ? 1 : 0 ) );
		for ( int j = 0; j < it->numSeeds; j++ )
			Q_strcat( out, sizeof( out ), va( " %i:%i", it->seeds[j][0], it->seeds[j][1] ) );
	} else if ( it->kind == ME_ITEM_LIGHT ) {
		Q_strcat( out, sizeof( out ), va( "l %s %i %g %g %g %i", ME_Vec( it->org ), ME_Round( it->radius ),
			it->color[0], it->color[1], it->color[2], it->style ) );
	} else if ( it->kind == ME_ITEM_FOG ) {
		Q_strcat( out, sizeof( out ), va( "v %s", ME_Vec( it->org ) ) );
		Q_strcat( out, sizeof( out ), va( " %s %g %g %g %i", ME_Vec( it->size ), it->color[0], it->color[1], it->color[2], ME_Round( it->fogDepth ) ) );
	} else if ( it->kind == ME_ITEM_WEATHER ) {
		Q_strcat( out, sizeof( out ), va( "w %s %s %i", ME_Vec( it->org ), ME_Vec( it->size ), it->wType ) );
		Q_strcat( out, sizeof( out ), va( " %g %g %g %g %i %g %g %g %g %i %i %s", it->color[0], it->color[1], it->color[2], it->wAlpha,
			it->wCount, it->wGravity, it->wWidth, it->wHeight, it->wFade, it->wBlend, it->wOutside ? 1 : 0, ME_Vec( it->wWind ) ) );
	} else if ( it->kind == ME_ITEM_SPEAKER && it->noise[0] ) {
		Q_strcat( out, sizeof( out ), va( "a %s %i ", ME_Vec( it->org ), ( it->off ? 2 : 1 ) | ( it->global ? 4 : 0 ) ) );
		ME_AppendSplit( out, sizeof( out ), it->noise );
	} else if ( it->kind == ME_ITEM_BRUSH && it->numFaces ) {
		// b <org> <angles> <shape> <size> <sides> <from>; its faces follow, a B each
		Q_strcat( out, sizeof( out ), va( "b %s", ME_Vec( it->org ) ) );
		Q_strcat( out, sizeof( out ), va( " %s %i", ME_Vec( it->ang ), it->bShape ) );
		Q_strcat( out, sizeof( out ), va( " %s %i %i", ME_Vec( it->size ), it->bSides, it->bFrom ) );
	}
	return out;
}

// a brush's face for a hook: B, its words, the texture last with spaces put in
static const char *ME_ShareFace( const meFace_t *fc ) {
	static char out[160];
	const char *shader = ME_BrushShaderName( fc->shader );

	Com_sprintf( out, sizeof( out ), "B %g %g %g %g %i %g %g %g %g %g ", fc->plane[0], fc->plane[1], fc->plane[2], ME_Round( fc->plane[3] * 100.0f ) / 100.0f,
		fc->part, fc->tex[0], fc->tex[1], fc->tex[2], fc->tex[3], fc->tex[4] );
	ME_AppendSplit( out, sizeof( out ), shader[0] ? shader : "-" );
	return out;
}

// everything shown, to everyone: begin, the edits a hook at a time, end
static void ME_Share( void ) {
	char part[ME_SHARE_LEN + 1] = "";
	static const char *edits[ME_MAX_ITEMS + MAX_LIGHT_STYLES + ME_MAX_HIDDEN + ME_MAX_FOGS + ME_MAX_TEXEDITS + ME_MAX_SHAREFACES];
	static char faceText[ME_MAX_SHAREFACES][160];
	int numFaces = 0;
	static char texText[ME_MAX_TEXEDITS][ME_TEX_CHUNK + ME_TEX_NAME_LEN * 2 + 16];
	int numTex = 0;
	static char styleText[MAX_LIGHT_STYLES][MAX_QPATH * 2 + 32];
	static char fogText[ME_MAX_FOGS][64];
	static char itemText[ME_MAX_ITEMS][ME_SHARE_LEN];
	static char hideText[ME_MAX_HIDDEN][16];
	int numHide = 0;
	int numEdits = 0, numParts = 0, first;

	if ( cls.state != CA_ACTIVE || !me.map[0] )
		return;
	if ( me.shareSent < me.numShare ) {
		ME_Message( S_COLOR_YELLOW "Still sending the last share" );
		return;
	}

	for ( int i = 0; i < me.numItems; i++ ) {
		const char *edit = ME_ShareItem( &me.items[i] );

		if ( edit[0] ) {
			Q_strncpyz( itemText[i], edit, sizeof( itemText[i] ) );
			edits[numEdits++] = itemText[i];
			// a brush's faces, after it
			if ( me.items[i].kind == ME_ITEM_BRUSH ) {
				for ( int k = 0; k < me.items[i].numFaces && numFaces < ME_MAX_SHAREFACES; k++ ) {
					Q_strncpyz( faceText[numFaces], ME_ShareFace( &me.items[i].faces[k] ), sizeof( faceText[0] ) );
					edits[numEdits++] = faceText[numFaces++];
				}
			}
		}
	}
	for ( int i = 0; i < MAX_LIGHT_STYLES; i++ ) {
		const meStyle_t *s = &me.styles[i];

		if ( !s->override )
			continue;
		Com_sprintf( styleText[i], sizeof( styleText[i] ), "s %i %g %g %g ", i, s->color[0], s->color[1], s->color[2] );
		ME_AppendSplit( styleText[i], sizeof( styleText[i] ), s->pattern[0] ? s->pattern : "z" );
		edits[numEdits++] = styleText[i];
	}
	for ( int i = 1; i < ME_MAX_FOGS; i++ ) {
		const meFog_t *fog = &me.fogs[i];

		if ( !fog->override )
			continue;
		Com_sprintf( fogText[i], sizeof( fogText[i] ), "f %i %g %g %g %i", i, fog->color[0], fog->color[1], fog->color[2], ME_Round( fog->depth ) );
		edits[numEdits++] = fogText[i];
	}
	for ( int i = 0; i < me.numEnts && numHide < ME_MAX_HIDDEN; i++ ) {
		if ( me.ents[i].hidden && me.ents[i].bmodel ) {
			Com_sprintf( hideText[numHide], sizeof( hideText[0] ), "h %i", me.ents[i].bmodel );
			edits[numEdits++] = hideText[numHide++];
		}
	}
	// a texture's surfaces, =, the texture
	for ( int n = 0; n < me.numTexNames; n++ ) {
		for ( int from = 0; from < me.numTexSurfs && numTex < ME_MAX_TEXEDITS; ) {
			char ranges[ME_TEX_CHUNK + 16];

			ME_TexRanges( n, &from, ranges, sizeof( ranges ) );
			if ( !ranges[0] )
				break;
			Com_sprintf( texText[numTex], sizeof( texText[0] ), "t %s = ", ranges );
			ME_AppendSplit( texText[numTex], sizeof( texText[0] ), me.texNames[n] );
			edits[numEdits++] = texText[numTex++];
		}
	}

	me.numShare = me.shareSent = 0;
	me.shareId = 1 + ( ( cls.realtime ^ ( rand() << 8 ) ) & 0xffff );
	first = me.numShare;
	ME_QueueShare( "" );		// the begin, once the parts are counted
	for ( int i = 0; i < numEdits; i++ ) {
		if ( part[0] && strlen( part ) + strlen( edits[i] ) + 3 > ME_SHARE_LEN ) {
			ME_QueueShare( va( "cmd:" ME_SHARE_HOOK "/add/%i/%i: %s", me.shareId, ++numParts, part ) );
			part[0] = '\0';
		}
		Q_strcat( part, sizeof( part ), va( "%s%s", part[0] ? " | " : "", edits[i] ) );
	}
	if ( part[0] )
		ME_QueueShare( va( "cmd:" ME_SHARE_HOOK "/add/%i/%i: %s", me.shareId, ++numParts, part ) );
	ME_QueueShare( va( "cmd:" ME_SHARE_HOOK "/end/%i/%i", me.shareId, numParts ) );
	Com_sprintf( me.share[first], sizeof( me.share[0] ), "cmd:" ME_SHARE_HOOK "/begin/%i/%i: %s", me.shareId, numParts, me.map );
	if ( me.numShare == ME_MAX_SHARE ) {
		me.numShare = 0;
		ME_Message( S_COLOR_RED "Too many edits to share at once" );
		return;
	}
	me.nextShare = 0;
	ME_Message( va( S_COLOR_GREEN "Sharing %i edits in %i hooks", numEdits, me.numShare ) );
}

// everyone back to their own edits
static void ME_Unshare( void ) {
	if ( cls.state != CA_ACTIVE || !me.map[0] )
		return;
	// what's still going isn't wanted now
	me.numShare = me.shareSent = 0;
	ME_QueueShare( va( "cmd:" ME_SHARE_HOOK "/clear: %s", me.map ) );
	me.nextShare = 0;
	ME_Message( "Taking the shared edits away from everyone" );
}

static void ME_RunShare( void ) {
	if ( me.shareSent >= me.numShare || cls.realtime < me.nextShare )
		return;
	CL_AddReliableCommand( va( "c1b3rhook all %s", me.share[me.shareSent++] ), qfalse );
	me.nextShare = cls.realtime + ME_CommandGap();
	if ( me.shareSent == me.numShare )
		ME_Message( S_COLOR_GREEN "Shared with everyone on the map with this client" );
}

// the edit's words put back together: spaces were put in to keep them short
static void ME_Unsplit( const char *in, char *out, int size ) {
	int len = 0;

	for ( ; *in && len < size - 1; in++ ) {
		if ( *in != ' ' )
			out[len++] = *in;
	}
	out[len] = '\0';
}

// one shared edit, as an entity from the file
static void ME_ApplyShared( const char *edit ) {
	meKv_t kv[8];
	float f[12];
	int n = 0, used = 0;
	char rest[ME_TEX_NAME_LEN];

	while ( *edit == ' ' )
		edit++;
	memset( kv, 0, sizeof( kv ) );
#define ME_KV( k, v ) ( Q_strncpyz( kv[n].key, k, sizeof( kv[n].key ) ), Q_strncpyz( kv[n].value, v, sizeof( kv[n].value ) ), n++ )
	switch ( *edit ) {
	case 'm':
		if ( sscanf( edit + 1, "%f %f %f %f %f %f %f %n", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6], &used ) < 7 || !used )
			return;
		ME_Unsplit( edit + 1 + used, rest, sizeof( rest ) );
		ME_KV( "classname", "misc_model_static" );
		ME_KV( "model", rest );
		ME_KV( "origin", va( "%g %g %g", f[0], f[1], f[2] ) );
		ME_KV( "angles", va( "%g %g %g", f[3], f[4], f[5] ) );
		ME_KV( "modelscale", va( "%g", f[6] ) );
		break;
	case 'p':
		if ( sscanf( edit + 1, "%f %f %f %f %f %f %f %f %f %f %f %n", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6], &f[7], &f[8],
			&f[9], &f[10], &used ) < 11 || !used )
			return;
		ME_KV( "classname", "rpm_prop" );
		ME_KV( "from", va( "%g %g %g", f[0], f[1], f[2] ) );
		ME_KV( "origin", va( "%g %g %g", f[3], f[4], f[5] ) );
		ME_KV( "angles", va( "%g %g %g", f[6], f[7], f[8] ) );
		ME_KV( "modelscale", va( "%g", f[9] ) );
		ME_KV( "removed", f[10] != 0.0f ? "1" : "0" );
		ME_KV( "seeds", edit + 1 + used );
		break;
	case 'l':
		if ( sscanf( edit + 1, "%f %f %f %f %f %f %f %f", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6], &f[7] ) < 8 )
			return;
		ME_KV( "classname", "rpm_light" );
		ME_KV( "origin", va( "%g %g %g", f[0], f[1], f[2] ) );
		ME_KV( "radius", va( "%g", f[3] ) );
		ME_KV( "_color", va( "%g %g %g", f[4], f[5], f[6] ) );
		ME_KV( "style", va( "%i", (int)f[7] ) );
		break;
	case 'a':
		if ( sscanf( edit + 1, "%f %f %f %f %n", &f[0], &f[1], &f[2], &f[3], &used ) < 4 || !used )
			return;
		ME_Unsplit( edit + 1 + used, rest, sizeof( rest ) );
		ME_KV( "classname", "target_speaker" );
		ME_KV( "origin", va( "%g %g %g", f[0], f[1], f[2] ) );
		ME_KV( "spawnflags", va( "%i", (int)f[3] ) );
		ME_KV( "noise", rest );
		break;
	case 's':
		if ( sscanf( edit + 1, "%f %f %f %f %n", &f[0], &f[1], &f[2], &f[3], &used ) < 4 || !used )
			return;
		ME_Unsplit( edit + 1 + used, rest, sizeof( rest ) );
		ME_KV( "classname", "rpm_lightstyle" );
		ME_KV( "style", va( "%i", (int)f[0] ) );
		ME_KV( "_color", va( "%g %g %g", f[1], f[2], f[3] ) );
		ME_KV( "value", rest );
		break;
	case 'v':
		if ( sscanf( edit + 1, "%f %f %f %f %f %f %f %f %f %f", &f[0], &f[1], &f[2], &f[3], &f[4], &f[5], &f[6], &f[7], &f[8], &f[9] ) < 10 )
			return;
		ME_KV( "classname", "rpm_fogvolume" );
		ME_KV( "origin", va( "%g %g %g", f[0], f[1], f[2] ) );
		ME_KV( "size", va( "%g %g %g", f[3], f[4], f[5] ) );
		ME_KV( "_color", va( "%g %g %g", f[6], f[7], f[8] ) );
		ME_KV( "depth", va( "%g", f[9] ) );
		break;
	case 'w': {
		// w <org> <size> <type> <r g b a> <count gravity width height fade blend outside> <wind>
		float g[21];

		if ( sscanf( edit + 1, "%f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f %f", &g[0], &g[1], &g[2], &g[3], &g[4], &g[5],
			&g[6], &g[7], &g[8], &g[9], &g[10], &g[11], &g[12], &g[13], &g[14], &g[15], &g[16], &g[17], &g[18], &g[19], &g[20] ) < 21 )
			return;
		ME_KV( "classname", "rpm_weather" );
		ME_KV( "origin", va( "%g %g %g", g[0], g[1], g[2] ) );
		ME_KV( "size", va( "%g %g %g", g[3], g[4], g[5] ) );
		ME_KV( "weather", meWeathers[Com_Clampi( 0, ME_NUM_WEATHERS - 1, (int)g[6] )].command );
		ME_KV( "_color", va( "%g %g %g %g", g[7], g[8], g[9], g[10] ) );
		ME_KV( "falling", va( "%g %g %g %g %g %g %g", g[11], g[12], g[13], g[14], g[15], g[16], g[17] ) );
		ME_KV( "wind", va( "%g %g %g", g[18], g[19], g[20] ) );
		break;
	}
	case 'f':
		if ( sscanf( edit + 1, "%f %f %f %f %f", &f[0], &f[1], &f[2], &f[3], &f[4] ) < 5 )
			return;
		ME_KV( "classname", "rpm_fog" );
		ME_KV( "fog", va( "%i", (int)f[0] ) );
		ME_KV( "_color", va( "%g %g %g", f[1], f[2], f[3] ) );
		ME_KV( "depth", va( "%g", f[4] ) );
		break;
	case 'b': {
		// a brush: made here; its faces come after it (B)
		float g[12];
		meItem_t *it;

		if ( sscanf( edit + 1, "%f %f %f %f %f %f %f %f %f %f %f %f", &g[0], &g[1], &g[2], &g[3], &g[4], &g[5], &g[6], &g[7], &g[8],
			&g[9], &g[10], &g[11] ) < 12 || !( it = ME_NewItem( ME_ITEM_BRUSH ) ) )
			return;
		VectorSet( it->org, g[0], g[1], g[2] );
		VectorSet( it->ang, g[3], g[4], g[5] );
		it->bShape = Com_Clampi( 0, ME_NUM_SHAPES - 1, (int)g[6] );
		VectorSet( it->size, Com_Clamp( 1.0f, 8192.0f, g[7] ), Com_Clamp( 1.0f, 8192.0f, g[8] ), Com_Clamp( 1.0f, 8192.0f, g[9] ) );
		it->bSides = Com_Clampi( 2, ME_MAX_SIDES, (int)g[10] );
		it->bFrom = (int)g[11];
		me.numItems++;
		return;
	}
	case 'B': {
		// a face of the brush before it
		meItem_t *it = me.numItems ? &me.items[me.numItems - 1] : NULL;
		char words[ME_TEX_NAME_LEN];
		float g[10];
		int part;

		if ( !it || it->kind != ME_ITEM_BRUSH || it->numFaces >= ME_MAX_BFACES )
			return;
		if ( sscanf( edit + 1, "%f %f %f %f %i %f %f %f %f %f %n", &g[0], &g[1], &g[2], &g[3], &part, &g[5], &g[6], &g[7], &g[8], &g[9], &used ) < 10 || !used )
			return;
		ME_Unsplit( edit + 1 + used, rest, sizeof( rest ) );
		Com_sprintf( words, sizeof( words ), "%g %g %g %g %i %g %g %g %g %g %s", g[0], g[1], g[2], g[3], part, g[5], g[6], g[7], g[8], g[9], rest[0] ? rest : "-" );
		if ( ME_ParseFace( words, &it->faces[it->numFaces] ) )
			it->numFaces++;
		return;
	}
	case 'h':
		if ( sscanf( edit + 1, "%f", &f[0] ) < 1 )
			return;
		ME_KV( "classname", "rpm_hide" );
		ME_KV( "model", va( "*%i", (int)f[0] ) );
		break;
	case 't': {
		const char *eq = strchr( edit, '=' );
		char ranges[ME_CMD_LEN];

		if ( !eq )
			return;
		Q_strncpyz( ranges, edit + 1, Q_min( (int)sizeof( ranges ), (int)( eq - edit ) ) );
		ME_Unsplit( eq + 1, rest, sizeof( rest ) );
		ME_KV( "classname", "rpm_texture" );
		ME_KV( "shader", rest );
		ME_KV( "surfaces", ranges );
		break;
	}
	default:
		return;
	}
#undef ME_KV
	ME_LoadEntity( kv, n );
}

// the batch in, in place of what's shown
static void ME_ApplyBatch( void ) {
	char *p = me.rxBuf, *end;
	int before;

	// ours aren't lost under theirs
	if ( me.dirty && !me.shared && ( me.numItems || me.numTexNames ) ) {
		const char *name = ME_LayoutNameOk( me.layoutName ) ? me.layoutName : "before-shared";

		ME_SaveLayout( name );
		Com_Printf( "Map editor: your edits were kept as the layout %s before the shared ones came in\n", name );
	}
	ME_Clear();
	for ( ; *p; p = end ) {
		end = strchr( p, '|' );
		if ( end )
			*end++ = '\0';
		else
			end = p + strlen( p );
		ME_ApplyShared( p );
	}
	ME_RebuildHidden();
	me.shared = qtrue;
	me.dirty = qfalse;
	before = me.rxParts - me.rxGot;
	ME_Message( va( S_COLOR_GREEN "Map edits shared with you: %i%s", me.numItems, before > 0 ? va( S_COLOR_YELLOW ", %i parts missing", before ) : "" ) );
	Com_Printf( "%s\n", me.message );
	me.rxId = 0;
}

// cmd:map/<verb>/<id>/<n>: <text>
void CL_MapEditor_Hook( char **argv, int argc, const char *message ) {
	const char *verb = argc >= 1 ? argv[0] : "";
	const int id = argc >= 2 ? atoi( argv[1] ) : 0;

	if ( !rpc_mapShare->integer || cls.state != CA_ACTIVE )
		return;
	ME_CheckMap();
	if ( !me.map[0] )
		return;

	if ( !Q_stricmp( verb, "clear" ) ) {
		if ( me.shared && !Q_stricmp( message, me.map ) ) {
			ME_Load();
			ME_Message( "The shared map edits were taken away" );
			Com_Printf( "%s\n", me.message );
		}
		return;
	}
	// ours, back from the server
	if ( !id || id == me.shareId )
		return;
	if ( !Q_stricmp( verb, "begin" ) ) {
		me.rxId = Q_stricmp( message, me.map ) ? 0 : id;
		me.rxParts = argc >= 3 ? atoi( argv[2] ) : 0;
		me.rxGot = 0;
		me.rxLen = 0;
		me.rxBuf[0] = '\0';
	} else if ( !Q_stricmp( verb, "add" ) && id == me.rxId ) {
		const int len = strlen( message );

		if ( me.rxLen + len + 2 < (int)sizeof( me.rxBuf ) ) {
			memcpy( me.rxBuf + me.rxLen, message, len );
			me.rxLen += len;
			me.rxBuf[me.rxLen++] = '|';
			me.rxBuf[me.rxLen] = '\0';
		}
		me.rxGot++;
	} else if ( !Q_stricmp( verb, "end" ) && id == me.rxId ) {
		ME_ApplyBatch();
	}
}

// a new map: its entities, its styles, and the edits made for it
static int meLoad;		// the load of the map (cl.serverId) the shared edits came in

// a new load of the map, the same one too: the edits shared for the last are gone with it (C1B3R
// replays what's kept for this load); your own stay
void CL_MapEditor_NewLoad( void ) {
	if ( cl.serverId == meLoad )
		return;
	meLoad = cl.serverId;
	if ( me.shared ) {
		ME_Load();
		me.rxId = 0;
	}
}

static void ME_CheckMap( void ) {
	if ( !cl.mapname[0] )
		return;
	if ( !Q_stricmp( me.map, cl.mapname ) ) {
		// the same map back, after a vid_restart or a map_restart
		if ( me.reparse ) {
			qboolean hidden[ME_MAX_ENTS];
			const int num = me.numEnts;

			for ( int i = 0; i < num; i++ )
				hidden[i] = me.ents[i].hidden;
			ME_ParseEnts();
			for ( int i = 0; i < num && i < me.numEnts; i++ )
				me.ents[i].hidden = hidden[i];
			ME_RebuildHidden();
			me.reparse = qfalse;
		}
		return;
	}
	if ( me.dirty && me.map[0] )
		Com_Printf( S_COLOR_YELLOW "Map editor: the edits for %s weren't saved\n", me.map );
	me.reparse = qfalse;
	Q_strncpyz( me.map, cl.mapname, sizeof( me.map ) );
	me.weatherSum = 0;
	me.weatherApplied = qfalse;
	me.numShare = me.shareSent = 0;
	me.rxId = 0;
	me.layoutSel = -1;
	ME_ParseEnts();
	ME_ScanStyles();
	ME_Load();
	ME_ListLayouts();
	me.entScroll = me.styleScroll = 0;
	memset( me.itemScroll, 0, sizeof( me.itemScroll ) );
}

/*
===============================================================================

Models to choose from

===============================================================================
*/

static void ME_AddName( const char *name, void *ctx ) {
	const int len = strlen( name ) + 1;
	char *stored;

	if ( me.numNames >= ME_MAX_NAMES || me.poolUsed + len > ME_NAME_POOL || !Q_stricmpn( name, "models/players/", 15 ) )
		return;
	stored = meNamePool + me.poolUsed;
	me.poolUsed += len;
	Q_strncpyz( stored, name, len );
	for ( char *c = stored; *c; c++ )
		*c = ( *c == '\\' ) ? '/' : tolower( *c );
	me.names[me.numNames++] = stored;
}

// another map, by its name in maps/ without .bsp: "#mp/ffa3", as the renderer takes it; not
// the one loaded
static void ME_AddMapName( const char *name, void *ctx ) {
	char map[MAX_QPATH], current[MAX_QPATH];

	if ( Q_stricmpn( name, "maps/", 5 ) )
		return;
	COM_StripExtension( name + 5, map, sizeof( map ) );
	COM_StripExtension( cl.mapname[0] ? cl.mapname + 5 : "", current, sizeof( current ) );
	for ( char *c = map; *c; c++ ) {
		if ( *c == '\\' )
			*c = '/';
	}
	if ( !map[0] || !Q_stricmp( map, current ) )
		return;
	ME_AddName( va( "#%s", map ), ctx );
}

// a name in the list as it's shown: a model's without "models/", a map's as one
static const char *ME_ShownName( const char *name ) {
	if ( name[0] == '#' )
		return va( "map: %s", name + 1 );
	return !Q_stricmpn( name, "models/", 7 ) ? name + 7 : name;
}

static int QDECL ME_CompareNames( const void *a, const void *b ) {
	return strcmp( *(const char **)a, *(const char **)b );
}

static void ME_IndexModels( void ) {
	int kept = 0;

	me.numNames = me.poolUsed = 0;
	FS_ListFilesRecursive( "models", ".md3", ME_AddName, NULL );
	FS_ListFilesRecursive( "maps", ".bsp", ME_AddMapName, NULL );
	qsort( me.names, me.numNames, sizeof( me.names[0] ), ME_CompareNames );
	// a model in a pk3 and loose shows once
	for ( int i = 0; i < me.numNames; i++ ) {
		if ( kept && !strcmp( me.names[kept - 1], me.names[i] ) )
			continue;
		me.names[kept++] = me.names[i];
	}
	me.numNames = kept;
	me.indexed = qtrue;
}

/*
===============================================================================

Opening and closing

===============================================================================
*/

static void ME_ReleaseKeys( void ) {
	memset( me.held, 0, sizeof( me.held ) );
	me.flying = qfalse;
}

void CL_MapEditor_Open( void ) {
	if ( cls.state != CA_ACTIVE || !cls.cgameStarted ) {
		Com_Printf( "Map editor: join a server first\n" );
		return;
	}
	// for RPMod's admins: whoever else can't run what it makes
	if ( !CL_RpAdmin_Allow( "Map editor", "mapedit" ) )
		return;
	CL_ModelManager_Close();
	CL_NpcManager_Close();
	CL_ShaderManager_Close();
	CL_EffectManager_Close();
	CL_Storyteller_Close();
	CL_RpCinematic_EditorClose();
	CL_SoundManager_Close();
	CL_AnimManager_Close();
	CL_Presets_Close();
	CL_SpecialMoves_Close();
	CL_ChatLog_Close();
	CL_Inventory_Close();
	CL_Inspect_Close();
	CL_Holster_Close();
	CL_Characters_Close();
	ME_CheckMap();
	if ( !me.indexed )
		ME_IndexModels();

	me.font = re->RegisterFont( "arialnb" );
	if ( !me.font )
		me.font = cls.menuFont;
	if ( me.havePlayerView ) {
		VectorCopy( me.playerOrg, me.camOrg );
		VectorCopy( me.playerAng, me.camAng );
	} else {
		VectorCopy( cl.snap.ps.origin, me.camOrg );
		me.camOrg[2] += cl.snap.ps.viewheight;
		VectorCopy( cl.viewangles, me.camAng );
	}
	me.camAng[ROLL] = 0;
	me.camAng[PITCH] = Com_Clamp( -89.0f, 89.0f, AngleNormalize180( me.camAng[PITCH] ) );

	me.open = qtrue;
	me.field = ME_FIELD_NONE;
	me.grabbing = qfalse;
	me.cursorX = ME_PANEL_X - 120;
	me.cursorY = SCREEN_HEIGHT * 0.5f;
	me.click = qfalse;
	me.wheel = 0;
	me.lastFrameTime = cls.realtime;
	ME_ReleaseKeys();
	Key_SetCatcher( Key_GetCatcher() | KEYCATCH_MAPEDITOR );
}

void CL_MapEditor_Close( void ) {
	if ( !me.open )
		return;
	ME_CancelGrab();
	WG_PopupClose();
	me.open = qfalse;
	me.field = ME_FIELD_NONE;
	me.storyPick = -1;
	ME_ReleaseKeys();
	Key_SetCatcher( Key_GetCatcher() & ~KEYCATCH_MAPEDITOR );
	if ( me.dirty )
		Com_Printf( S_COLOR_YELLOW "Map editor: the edits aren't saved yet; /mapedit save keeps them\n" );
}

qboolean CL_MapEditor_Active( void ) {
	return me.open;
}

/*
===============================================================================

Picking: what's under the cursor or the crosshair

===============================================================================
*/

// from the camera through the cursor, or straight ahead while flying
static void ME_CursorRay( float x, float y, vec3_t dir ) {
	if ( me.flying || !me.haveView ) {
		AngleVectors( me.camAng, dir, NULL, NULL );
		return;
	}
	VectorCopy( me.viewAxis[0], dir );
	VectorMA( dir, ( 1.0f - 2.0f * x / SCREEN_WIDTH ) * tanf( DEG2RAD( me.viewFovX * 0.5f ) ), me.viewAxis[1], dir );
	VectorMA( dir, ( 1.0f - 2.0f * y / SCREEN_HEIGHT ) * tanf( DEG2RAD( me.viewFovY * 0.5f ) ), me.viewAxis[2], dir );
	VectorNormalize( dir );
}

// how far along the ray it enters the box, -1 if it misses
static float ME_RayBox( const vec3_t org, const vec3_t dir, const vec3_t mins, const vec3_t maxs ) {
	float tmin = 0.0f, tmax = ME_TRACE_DIST;

	for ( int i = 0; i < 3; i++ ) {
		if ( fabsf( dir[i] ) < 0.0001f ) {
			if ( org[i] < mins[i] || org[i] > maxs[i] )
				return -1.0f;
			continue;
		}
		{
			float t1 = ( mins[i] - org[i] ) / dir[i], t2 = ( maxs[i] - org[i] ) / dir[i];

			if ( t1 > t2 ) {
				const float t = t1;
				t1 = t2;
				t2 = t;
			}
			tmin = Q_max( tmin, t1 );
			tmax = Q_min( tmax, t2 );
			if ( tmin > tmax )
				return -1.0f;
		}
	}
	return tmin;
}

static float ME_RayPoint( const vec3_t org, const vec3_t dir, const vec3_t p, float size ) {
	vec3_t mins, maxs;

	VectorSet( mins, p[0] - size, p[1] - size, p[2] - size );
	VectorSet( maxs, p[0] + size, p[1] + size, p[2] + size );
	return ME_RayBox( org, dir, mins, maxs );
}

static void ME_ItemBounds( meItem_t *it, vec3_t mins, vec3_t maxs ) {
	if ( it->kind == ME_ITEM_BRUSH ) {
		matrix3_t axis;

		if ( !it->bKey )
			ME_BuildBrush( it );
		AnglesToAxis( it->ang, axis );
		ClearBounds( mins, maxs );
		for ( int i = 0; i < 8 && it->bMins[0] <= it->bMaxs[0]; i++ ) {
			vec3_t local, p;

			VectorSet( local, ( i & 1 ) ? it->bMaxs[0] : it->bMins[0], ( i & 2 ) ? it->bMaxs[1] : it->bMins[1], ( i & 4 ) ? it->bMaxs[2] : it->bMins[2] );
			ME_BrushPoint( it, axis, local, p );
			AddPointToBounds( p, mins, maxs );
		}
		if ( mins[0] <= maxs[0] )
			return;
	}
	if ( it->kind == ME_ITEM_FOG || it->kind == ME_ITEM_WEATHER ) {
		VectorSubtract( it->org, it->size, mins );
		VectorAdd( it->org, it->size, maxs );
		return;
	}
	if ( it->kind == ME_ITEM_MODEL || it->kind == ME_ITEM_PROP ) {
		ME_RegisterItem( it );
		if ( it->h ) {
			vec3_t m0, m1, axis[3];

			// its own box, turned: the box around that
			re->ModelBounds( it->h, m0, m1 );
			AnglesToAxis( it->ang, axis );
			ClearBounds( mins, maxs );
			for ( int i = 0; i < 8; i++ ) {
				vec3_t p;

				VectorCopy( it->org, p );
				VectorMA( p, ( ( i & 1 ) ? m1[0] : m0[0] ) * it->scale, axis[0], p );
				VectorMA( p, ( ( i & 2 ) ? m1[1] : m0[1] ) * it->scale, axis[1], p );
				VectorMA( p, ( ( i & 4 ) ? m1[2] : m0[2] ) * it->scale, axis[2], p );
				AddPointToBounds( p, mins, maxs );
			}
			if ( maxs[0] - mins[0] > 1.0f )
				return;
		}
	}
	VectorSet( mins, it->org[0] - ME_POINT_SIZE, it->org[1] - ME_POINT_SIZE, it->org[2] - ME_POINT_SIZE );
	VectorSet( maxs, it->org[0] + ME_POINT_SIZE, it->org[1] + ME_POINT_SIZE, it->org[2] + ME_POINT_SIZE );
}

// where the ray meets one of ours; a model by its own box, turned as it is
static float ME_ItemRay( meItem_t *it, const vec3_t org, const vec3_t dir ) {
	vec3_t mins, maxs;

	if ( it->kind == ME_ITEM_BRUSH )
		return ME_BrushRay( it, org, dir, NULL );

	ME_RegisterItem( it );
	if ( ( it->kind == ME_ITEM_MODEL || it->kind == ME_ITEM_PROP ) && it->h ) {
		vec3_t axis[3], d, localOrg, localDir;

		re->ModelBounds( it->h, mins, maxs );
		AnglesToAxis( it->ang, axis );
		VectorSubtract( org, it->org, d );
		for ( int i = 0; i < 3; i++ ) {
			localOrg[i] = DotProduct( d, axis[i] ) / it->scale;
			localDir[i] = DotProduct( dir, axis[i] ) / it->scale;
		}
		return ME_RayBox( localOrg, localDir, mins, maxs );
	}
	ME_ItemBounds( it, mins, maxs );
	return ME_RayBox( org, dir, mins, maxs );
}

// the nearest thing the ray meets: ours first when they overlap, they're smaller
static qboolean ME_Pick( const vec3_t org, const vec3_t dir, int *kind, int *index ) {
	float best = ME_TRACE_DIST;
	trace_t tr;
	vec3_t end;

	*kind = ME_SEL_NONE;
	*index = -1;
	// not through walls
	VectorMA( org, ME_TRACE_DIST, dir, end );
	CM_BoxTrace( &tr, org, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	best = tr.fraction * ME_TRACE_DIST + 8.0f;

	for ( int i = 0; i < me.numItems && !ME_LocksTab(); i++ ) {
		float t;

		// a removed prop is found in the list only
		if ( me.items[i].kind == ME_ITEM_PROP && me.items[i].removed )
			continue;
		t = ME_ItemRay( &me.items[i], org, dir );
		if ( t >= 0.0f && t < best ) {
			best = t;
			*kind = ME_SEL_ITEM;
			*index = i;
		}
	}
	if ( *kind != ME_SEL_NONE )
		return qtrue;
	for ( int i = 0; i < me.numEnts; i++ ) {
		const meEnt_t *e = &me.ents[i];
		float t;

		if ( !ME_EntDrawn( e ) )
			continue;
		if ( e->bmodel ) {
			t = ME_RayBox( org, dir, e->mins, e->maxs );
			// the box we're in is found only by its walls
			if ( t == 0.0f )
				continue;
		} else {
			t = ME_RayPoint( org, dir, e->origin, ME_POINT_SIZE );
		}
		if ( t >= 0.0f && t < best ) {
			best = t;
			*kind = ME_SEL_ENT;
			*index = i;
		}
	}
	return (qboolean)( *kind != ME_SEL_NONE );
}

static void ME_ScrollToSelection( void ) {
	if ( me.selKind == ME_SEL_ENT ) {
		int row = 0;

		for ( int i = 0; i < me.sel; i++ ) {
			if ( ME_EntMatches( &me.ents[i] ) )
				row++;
		}
		me.entScroll = Q_max( 0, row - 4 );
	}
}

// for the storyteller, the map's trigger or door the ray meets: kind ME_SEL_ENT; qfalse if none
static qboolean ME_StoryPickAt( const vec3_t org, const vec3_t dir, int *kind, int *index ) {
	float best;
	trace_t tr;
	vec3_t end;

	*kind = ME_SEL_NONE;
	*index = -1;
	VectorMA( org, ME_TRACE_DIST, dir, end );
	CM_BoxTrace( &tr, org, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	best = tr.fraction * ME_TRACE_DIST + 8.0f;
	for ( int i = 0; i < me.numEnts; i++ ) {
		const meEnt_t *e = &me.ents[i];
		float t;

		if ( !e->bmodel || e->kind != ( me.storyPick == 0 ? ME_ENT_TRIGGER : ME_ENT_BRUSH ) )
			continue;
		t = ME_RayBox( org, dir, e->mins, e->maxs );
		// a door's box we're in is found by its walls; a trigger's we stand in counts
		if ( t < 0.0f || ( t == 0.0f && me.storyPick == 1 ) || t >= best )
			continue;
		best = t;
		*kind = ME_SEL_ENT;
		*index = i;
	}
	return (qboolean)( *kind != ME_SEL_NONE );
}

static void ME_ClickWorld( float x, float y ) {
	vec3_t dir;
	int kind, index;

	// for the storyteller: the trigger clicked goes in its step
	if ( me.storyPick >= 0 ) {
		ME_CursorRay( x, y, dir );
		if ( !ME_StoryPickAt( me.camOrg, dir, &kind, &index ) ) {
			ME_Message( S_COLOR_YELLOW "Nothing of that kind there" );
			return;
		}
		CL_Storyteller_TriggerPicked( va( "*%i", me.ents[index].bmodel ) );
		return;
	}

	if ( me.grabbing ) {
		me.grabbing = qfalse;
		ME_Changed();
		return;
	}
	ME_CursorRay( x, y, dir );
	// the Textures tab picks surfaces
	if ( me.tab == ME_TAB_TEXTURES && !me.showLayouts ) {
		ME_TexClick( dir );
		return;
	}
	// the Brushes tab picks a brush of ours, and its faces
	if ( me.tab == ME_TAB_BRUSHES && !me.showLayouts && ME_BrushClick( dir ) )
		return;
	// the Locks tab picks a door or a trigger, never a prop
	if ( ME_LocksTab() ) {
		if ( ME_Pick( me.camOrg, dir, &kind, &index ) && kind == ME_SEL_ENT )
			ME_Select( kind, index );
		return;
	}
	if ( !ME_Pick( me.camOrg, dir, &kind, &index ) || ( kind == ME_SEL_ENT && me.ents[index].kind == ME_ENT_TRIGGER ) ) {
		float dist;
		const int tri = ME_TriHit( me.camOrg, dir, &dist );

		// a prop of the map's before a trigger it's standing in; joined to the whole map, the
		// brush clicked
		me.candBrush = ME_BrushAt( tri, me.camOrg, dir, dist );
		if ( ME_ChooseProp( tri ) || ME_ChooseBrush( me.candBrush ) )
			return;
		if ( kind == ME_SEL_NONE ) {
			me.selKind = ME_SEL_NONE;
			me.sel = -1;
			return;
		}
	}
	ME_Select( kind, index );
	if ( kind == ME_SEL_ITEM )
		me.tab = ME_ItemTab( me.items[index].kind );
	else
		me.tab = ME_TAB_MAP;
	ME_ScrollToSelection();
}

/*
===============================================================================

The arrows: what's chosen dragged along X, Y or Z

===============================================================================
*/

static qboolean ME_ProjectAny( const vec3_t point, float *x, float *y );

// what they move: ours, not while carried, not a map prop that's hidden
static meItem_t *ME_GizmoItem( void ) {
	meItem_t *it = ME_SelectedItem();

	if ( me.storyPick >= 0 )
		return NULL;
	if ( !it || me.grabbing || ( it->kind == ME_ITEM_PROP && it->removed ) )
		return NULL;
	return it;
}

// about as long on the screen however far it is
static float ME_GizmoLen( const meItem_t *it ) {
	return Com_Clamp( 12.0f, 512.0f, Distance( it->org, me.camOrg ) * 0.15f );
}

// the arrow under the cursor, -1 none
static int ME_GizmoHover( void ) {
	const meItem_t *it = ME_GizmoItem();
	float ox, oy, best = ME_GIZMO_PX;
	int found = -1;

	if ( !it || me.flying || me.cursorX >= ME_PANEL_X || !ME_ProjectAny( it->org, &ox, &oy ) )
		return -1;
	for ( int a = 0; a < 3; a++ ) {
		vec3_t tip;
		float tx, ty, dx, dy, len2, u, d;

		VectorMA( it->org, ME_GizmoLen( it ), meAxes[a], tip );
		if ( !ME_ProjectAny( tip, &tx, &ty ) )
			continue;
		// the cursor to the arrow, on the screen
		dx = tx - ox;
		dy = ty - oy;
		len2 = dx * dx + dy * dy;
		u = len2 > 0.01f ? Com_Clamp( 0.0f, 1.0f, ( ( me.cursorX - ox ) * dx + ( me.cursorY - oy ) * dy ) / len2 ) : 0.0f;
		d = sqrtf( Square( ox + u * dx - me.cursorX ) + Square( oy + u * dy - me.cursorY ) );
		if ( d < best ) {
			best = d;
			found = a;
		}
	}
	return found;
}

// how far along the arrow's line from from the cursor's ray passes nearest; qfalse when the
// camera looks along it
static qboolean ME_LineParam( const vec3_t from, const vec3_t line, float *t ) {
	vec3_t dir, w;
	float b, d, e, denom;

	ME_CursorRay( me.cursorX, me.cursorY, dir );
	VectorSubtract( from, me.camOrg, w );
	b = DotProduct( line, dir );
	d = DotProduct( line, w );
	e = DotProduct( dir, w );
	denom = 1.0f - b * b;
	if ( denom < 0.001f )
		return qfalse;
	*t = ( b * e - d ) / denom;
	return qtrue;
}

static qboolean ME_AxisParam( const vec3_t from, int axis, float *t ) {
	return ME_LineParam( from, meAxes[axis], t );
}

// the camera in front of a spot, looking at it
static void ME_GoTo( const vec3_t spot, float size ) {
	vec3_t forward;

	AngleVectors( me.camAng, forward, NULL, NULL );
	VectorMA( spot, -( 96.0f + Q_min( size, 1024.0f ) ), forward, me.camOrg );
}

/*
===============================================================================

Editor input

===============================================================================
*/

static qboolean ME_Held( int upper ) {
	return (qboolean)( me.held[upper] || me.held[upper + ( 'a' - 'A' )] );
}

static qboolean ME_ShiftDown( void ) {
	return (qboolean)( me.held[A_SHIFT] || me.held[A_SHIFT2] );
}

static qboolean ME_CtrlDown( void ) {
	return (qboolean)( me.held[A_CTRL] || me.held[A_CTRL2] );
}

static qboolean ME_IsToggleKey( int key ) {
	const char *binding;

	if ( me.field && key >= A_SPACE && key <= A_TILDE )
		return qfalse;
	binding = Key_GetBinding( key );
	return (qboolean)( VALIDSTRING( binding ) && !Q_stricmp( binding, ME_TOGGLE_CMD ) );
}

static char *ME_FieldBuffer( int *size ) {
	meItem_t *it = ME_SelectedItem();

	switch ( me.field ) {
	case ME_FIELD_FILTER:
		*size = sizeof( me.filter );
		return me.filter;
	case ME_FIELD_SEARCH:
		*size = sizeof( me.search );
		return me.search;
	case ME_FIELD_PATTERN:
		if ( me.selKind != ME_SEL_STYLE || me.sel < 0 || me.sel >= MAX_LIGHT_STYLES )
			return NULL;
		*size = sizeof( me.styles[me.sel].pattern );
		return me.styles[me.sel].pattern;
	case ME_FIELD_LAYOUT:
		*size = sizeof( me.layoutName );
		return me.layoutName;
	case ME_FIELD_SOUND:
		if ( !it || it->kind != ME_ITEM_SPEAKER )
			return NULL;
		*size = sizeof( it->noise );
		return it->noise;
	case ME_FIELD_LOCKNAME:
		return ME_LockNameBuffer( size );
	case ME_FIELD_TEXTURE:
		*size = sizeof( me.texSearch );
		return me.texSearch;
	case ME_FIELD_GROW:
		*size = sizeof( me.texGrow );
		return me.texGrow;
	case ME_FIELD_BTEXTURE:
		*size = sizeof( me.bTexSearch );
		return me.bTexSearch;
	default:
		return NULL;
	}
}

static void ME_FieldEdited( void ) {
	if ( me.field == ME_FIELD_FILTER )
		me.entScroll = 0;
	else if ( me.field == ME_FIELD_SEARCH )
		me.searchScroll = 0;
	else if ( me.field == ME_FIELD_TEXTURE || me.field == ME_FIELD_GROW )
		me.texScroll = 0;
	else if ( me.field == ME_FIELD_BTEXTURE )
		me.bTexScroll = 0;
	else if ( me.field != ME_FIELD_LAYOUT && me.field != ME_FIELD_LOCKNAME )
		ME_Changed();
	if ( me.field == ME_FIELD_PATTERN && me.selKind == ME_SEL_STYLE && me.sel >= 0 && me.sel < MAX_LIGHT_STYLES )
		me.styles[me.sel].override = qtrue;
	// another sound: heard as typed, once it's one
	if ( me.field == ME_FIELD_SOUND && ME_SelectedItem() ) {
		ME_SelectedItem()->sfxRegistered = qfalse;
		me.soundScroll = 0;
	}
}

static qboolean ME_AllowChar( int ch );

void CL_MapEditor_KeyEvent( int key, qboolean down ) {
	if ( !me.open )
		return;

	if ( key >= 0 && key < MAX_KEYS )
		me.held[key] = down;
	if ( !down ) {
		if ( key == A_MOUSE2 )
			me.flying = qfalse;
		if ( key == A_MOUSE1 && me.dragAxis >= 0 ) {
			me.dragAxis = -1;
			ME_Changed();
		}
		if ( key == A_MOUSE1 && me.bDrag >= 0 ) {
			me.bDrag = -1;
			ME_Changed();
		}
		return;
	}
	if ( ME_IsToggleKey( key ) ) {
		CL_MapEditor_Close();
		return;
	}
	// an open list or number field of the panel's takes its keys
	if ( !me.flying && WG_PopupKey( key ) )
		return;

	switch ( key ) {
	case A_MOUSE1:
		// a brush's face handle pointed at: dragged
		if ( me.gizmoAxis < 0 && ME_BrushHandlePress() )
			return;
		// an arrow pointed at: dragged
		if ( me.gizmoAxis >= 0 && ME_GizmoItem() && ME_AxisParam( ME_GizmoItem()->org, me.gizmoAxis, &me.dragT0 ) ) {
			me.dragAxis = me.gizmoAxis;
			VectorCopy( ME_GizmoItem()->org, me.dragFrom );
			me.field = ME_FIELD_NONE;
			return;
		}
		me.click = qtrue;
		me.clickX = me.cursorX;
		me.clickY = me.cursorY;
		return;
	case A_MOUSE2:
		me.flying = qtrue;
		me.field = ME_FIELD_NONE;
		me.dragAxis = -1;
		return;
	case A_MWHEELUP:
		if ( me.flying )
			me.camFov = Com_Clamp( 10.0f, 130.0f, me.camFov - 5.0f );
		else
			me.wheel--;
		return;
	case A_MWHEELDOWN:
		if ( me.flying )
			me.camFov = Com_Clamp( 10.0f, 130.0f, me.camFov + 5.0f );
		else
			me.wheel++;
		return;
	default:
		break;
	}
	if ( me.flying ) {
		// carrying something while flying: G drops it
		if ( ( key == A_CAP_G || key == A_LOW_G ) && me.grabbing ) {
			me.grabbing = qfalse;
			ME_Changed();
		}
		return;
	}

	if ( me.field ) {
		int size;
		char *buf = ME_FieldBuffer( &size );
		const int edit = buf ? WG_EditKey( buf, size, key, ME_AllowChar ) : WG_EDIT_NONE;

		if ( edit ) {
			if ( edit & WG_EDIT_CHANGED )
				ME_FieldEdited();
		} else if ( key == A_ENTER || key == A_KP_ENTER ) {
			if ( me.field == ME_FIELD_LAYOUT )
				ME_SaveLayout( me.layoutName );
			me.field = ME_FIELD_NONE;
		}
		return;
	}

	switch ( key ) {
	case A_CAP_G:
	case A_LOW_G:
		if ( me.selKind == ME_SEL_PROP ) {
			ME_LiftProp( qfalse, qtrue );
			break;
		}
		ME_Grab();
		if ( !me.grabbing )
			ME_Changed();
		break;
	case A_DELETE:
	case A_BACKSPACE:
		if ( me.selKind == ME_SEL_PROP ) {
			ME_LiftProp( qtrue, qfalse );
		} else if ( ME_SelectedItem() && ME_SelectedItem()->kind == ME_ITEM_PROP ) {
			// a map prop is removed, Put back undoes it
			ME_SelectedItem()->removed = qtrue;
			ME_Changed();
		} else {
			ME_DeleteSelected();
		}
		break;
	case A_CAP_S:
	case A_LOW_S:
		if ( ME_CtrlDown() )
			ME_Save();
		break;
	case A_CAP_D:
	case A_LOW_D:
		if ( ME_CtrlDown() )
			ME_CopySelected();
		break;
	default:
		break;
	}
}

static qboolean ME_FieldChar( int field, int ch ) {
	switch ( field ) {
	case ME_FIELD_PATTERN:
		return (qboolean)( ch >= 'a' && ch <= 'z' );
	case ME_FIELD_LAYOUT:
		return ME_LayoutChar( ch );
	case ME_FIELD_LOCKNAME:
		// a word or more, nothing that would end the command
		return (qboolean)( ch >= ' ' && ch < 127 && ch != '"' && ch != ';' );
	default:
		return (qboolean)( ch > ' ' && ch < 127 && ch != '"' );
	}
}

// a character the box typed in takes
static qboolean ME_AllowChar( int ch ) {
	return ME_FieldChar( me.field, ch );
}

void CL_MapEditor_CharEvent( int ch ) {
	int size;
	char *buf;

	if ( me.open && !me.flying && WG_PopupChar( ch ) )
		return;
	if ( !me.open || !me.field || me.flying )
		return;
	if ( me.field == ME_FIELD_PATTERN && ch >= 'A' && ch <= 'Z' )
		ch += 'a' - 'A';
	if ( !( buf = ME_FieldBuffer( &size ) ) )
		return;
	if ( WG_EditChar( buf, size, ch, ME_AllowChar ) )
		ME_FieldEdited();
}

void CL_MapEditor_MouseEvent( int dx, int dy ) {
	if ( !me.open )
		return;
	if ( me.flying ) {
		me.camAng[YAW] -= dx * cl_sensitivity->value * m_yaw->value;
		me.camAng[PITCH] = Com_Clamp( -89.0f, 89.0f, me.camAng[PITCH] + dy * cl_sensitivity->value * m_pitch->value );
	} else {
		me.cursorX = Com_Clamp( 0, SCREEN_WIDTH, me.cursorX + dx );
		me.cursorY = Com_Clamp( 0, SCREEN_HEIGHT, me.cursorY + dy );
	}
}

// escape backs out one level: the text box, carrying, the selection, then the editor
void CL_MapEditor_Escape( void ) {
	// picking for the storyteller: straight back to it
	if ( me.storyPick >= 0 && !me.field && !WG_PopupOpen() ) {
		CL_MapEditor_Close();
		return;
	}
	if ( WG_PopupOpen() ) {
		WG_PopupClose();
	} else if ( me.field ) {
		me.field = ME_FIELD_NONE;
	} else if ( me.grabbing ) {
		ME_CancelGrab();
	} else if ( me.selKind != ME_SEL_NONE ) {
		me.selKind = ME_SEL_NONE;
		me.sel = -1;
	} else {
		CL_MapEditor_Close();
	}
}

/*
===============================================================================

Every frame

===============================================================================
*/

static void ME_EditorFrame( void ) {
	vec3_t forward, right, move, end, dir;
	float dt, speed;
	trace_t tr;

	if ( !( Key_GetCatcher() & KEYCATCH_MAPEDITOR ) ) {
		// something else cleared the catchers
		ME_CancelGrab();
		me.open = qfalse;
		me.storyPick = -1;
		me.field = ME_FIELD_NONE;
		ME_ReleaseKeys();
		return;
	}

	dt = Com_Clamp( 0.0f, 0.1f, ( cls.realtime - me.lastFrameTime ) / 1000.0f );
	me.lastFrameTime = cls.realtime;

	if ( me.flying ) {
		AngleVectors( me.camAng, forward, right, NULL );
		VectorClear( move );
		if ( ME_Held( A_CAP_W ) )	VectorAdd( move, forward, move );
		if ( ME_Held( A_CAP_S ) )	VectorSubtract( move, forward, move );
		if ( ME_Held( A_CAP_D ) )	VectorAdd( move, right, move );
		if ( ME_Held( A_CAP_A ) )	VectorSubtract( move, right, move );
		if ( me.held[A_SPACE] )		move[2] += 1.0f;
		if ( ME_Held( A_CAP_C ) )	move[2] -= 1.0f;
		speed = ME_FLY_SPEED;
		if ( ME_ShiftDown() )
			speed *= 3.0f;
		if ( ME_CtrlDown() )
			speed *= 0.25f;
		if ( VectorNormalize( move ) > 0.0f )
			VectorMA( me.camOrg, speed * dt, move, me.camOrg );
	}

	// what the crosshair, or the cursor, is on
	ME_CursorRay( me.cursorX, me.cursorY, dir );
	if ( me.flying || me.cursorX < ME_PANEL_X ) {
		VectorMA( me.camOrg, ME_TRACE_DIST, dir, end );
		CM_BoxTrace( &tr, me.camOrg, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
		me.haveAim = (qboolean)( tr.fraction < 1.0f && !tr.allsolid );
		VectorCopy( tr.endpos, me.aim );
		VectorCopy( tr.plane.normal, me.aimNormal );
	}
	// an arrow dragged moves what's chosen along it, in whole units (Shift 16, Ctrl a quarter)
	if ( me.dragAxis >= 0 ) {
		meItem_t *it = ME_GizmoItem();
		float t;

		if ( !it || !me.held[A_MOUSE1] ) {
			me.dragAxis = -1;
		} else if ( ME_AxisParam( me.dragFrom, me.dragAxis, &t ) ) {
			const float snap = ME_ShiftDown() ? 16.0f : ME_CtrlDown() ? 0.25f : 1.0f;
			const float move = floorf( ( t - me.dragT0 ) / snap + 0.5f ) * snap;

			VectorCopy( me.dragFrom, it->org );
			// a brush on the grid (Shift: by a unit)
			if ( it->kind == ME_ITEM_BRUSH )
				it->org[me.dragAxis] = ME_Snap( me.dragFrom[me.dragAxis] + t - me.dragT0 );
			else
				it->org[me.dragAxis] += move;
		}
		me.gizmoAxis = me.dragAxis;
	} else {
		me.gizmoAxis = me.bDrag >= 0 ? -1 : ME_GizmoHover();
	}
	ME_BrushHandleFrame();
	if ( !me.flying && me.cursorX < ME_PANEL_X && me.storyPick >= 0 )
		ME_StoryPickAt( me.camOrg, dir, &me.hoverKind, &me.hover );
	else if ( !me.flying && me.cursorX < ME_PANEL_X && !me.grabbing && me.gizmoAxis < 0 && me.bDrag < 0 )
		ME_Pick( me.camOrg, dir, &me.hoverKind, &me.hover );
	else
		me.hoverKind = ME_SEL_NONE;

	// carried to the crosshair
	if ( me.grabbing ) {
		meItem_t *it = ME_SelectedItem();

		if ( !it )
			me.grabbing = qfalse;
		else if ( me.haveAim )
			ME_PlaceAt( it, me.aim, me.aimNormal );
	}
}

/*
===============================================================================

Weather: the map's own (the cgame's commands, kept), with ours over it

The renderer's weather (tr_WorldEffects.cpp) is its particle clouds; ours each have a box of their
own, and settings after their kind. A change clears them all: the map's are given again, then ours.

===============================================================================
*/

static std::vector<std::string> meMapWeather;

// a weather command of the cgame's (the map's own), on its way to the renderer
void CL_MapEditor_MapWeather( const char *command ) {
	char word[32];
	const char *p = command;

	if ( !command )
		return;
	while ( *p == ' ' )
		p++;
	Q_strncpyz( word, p, sizeof( word ) );
	for ( char *c = word; *c; c++ ) {
		if ( *c == ' ' ) {
			*c = '\0';
			break;
		}
	}
	if ( !Q_stricmp( word, "die" ) || !Q_stricmp( word, "clear" ) ) {
		meMapWeather.clear();
		me.weatherApplied = qfalse;
		me.weatherSum = 0;		// ours given again over what's left
		return;
	}
	// zones stay in the renderer through a clear; the toggles would flip again
	if ( !Q_stricmp( word, "zone" ) || !Q_stricmp( word, "freeze" ) || !Q_stricmp( word, "outsideshake" ) || !Q_stricmp( word, "outsidepain" ) )
		return;
	for ( size_t i = 0; i < meMapWeather.size(); i++ ) {
		if ( !Q_stricmp( meMapWeather[i].c_str(), p ) )
			return;		// the cgame started again: the same weather
	}
	meMapWeather.push_back( p );
}

// a weather box's command: its kind, then its box and how it falls
static const char *ME_WeatherCommand( const meItem_t *it ) {
	static char cmd[512];
	const int type = Com_Clampi( 0, ME_NUM_WEATHERS - 1, it->wType );
	const char *v = meWeathers[type].command;

	Com_sprintf( cmd, sizeof( cmd ), "%s%s box ( %g %g %g ) ( %g %g %g ) outside %i count %i color ( %g %g %g %g ) gravity %g width %g height %g "
		"fade %g wind ( %g %g %g ) blend %i", v, !Q_stricmp( v, "spacedust" ) ? va( " %i", it->wCount ) : "",
		it->org[0] - it->size[0], it->org[1] - it->size[1], it->org[2] - it->size[2], it->org[0] + it->size[0], it->org[1] + it->size[1],
		it->org[2] + it->size[2], it->wOutside ? 1 : 0, it->wCount, it->color[0], it->color[1], it->color[2], it->wAlpha, it->wGravity,
		it->wWidth, it->wHeight, it->wFade, it->wWind[0], it->wWind[1], it->wWind[2], it->wBlend );
	return cmd;
}

// ours as they are (shown), to tell when they changed; 0 none
static unsigned ME_WeatherSum( void ) {
	unsigned sum = 0;

	if ( !ME_Shown() )
		return 0;
	for ( int i = 0; i < me.numItems; i++ ) {
		if ( me.items[i].kind != ME_ITEM_WEATHER )
			continue;
		for ( const char *c = ME_WeatherCommand( &me.items[i] ); *c; c++ )
			sum = sum * 31 + (unsigned char)*c;
		sum += 1;
	}
	return sum;
}

static void ME_ApplyWeather( void ) {
	const unsigned sum = ME_WeatherSum();

	if ( sum == me.weatherSum || !re || !re->WorldEffectCommand )
		return;
	me.weatherSum = sum;
	if ( !sum && !me.weatherApplied )
		return;		// none of ours, the map's left be
	re->WorldEffectCommand( "clear" );
	for ( size_t i = 0; i < meMapWeather.size(); i++ )
		re->WorldEffectCommand( meMapWeather[i].c_str() );
	if ( sum ) {
		for ( int i = 0; i < me.numItems; i++ ) {
			if ( me.items[i].kind == ME_ITEM_WEATHER )
				re->WorldEffectCommand( ME_WeatherCommand( &me.items[i] ) );
		}
	}
	me.weatherApplied = (qboolean)( sum != 0 );
}

// the renderer started again (its weather gone with it): ours given again
void CL_MapEditor_WeatherRestarted( void ) {
	me.weatherSum = 0;
	me.weatherApplied = qfalse;
}


void CL_MapEditor_Frame( void ) {
	if ( cls.state != CA_ACTIVE || !cls.cgameStarted )
		return;
	ME_CheckMap();
	if ( me.numHidden == 0 ) {
		for ( int i = 0; i < me.numEnts; i++ ) {
			if ( me.ents[i].hidden ) {
				ME_RebuildHidden();
				break;
			}
		}
	}
	if ( me.propsDirty || me.propsShown != ME_Shown() )
		ME_ApplyProps();
	// the preview only while the Textures tab is up
	if ( me.texPreview[0] && ( !me.open || me.tab != ME_TAB_TEXTURES || me.showLayouts ) ) {
		me.texPreview[0] = '\0';
		me.texDirty = qtrue;
	}
	if ( me.texDirty || me.texShown != ME_Shown() )
		ME_ApplyTextures();
	if ( !me.fogsRead )
		ME_ReadFogs();
	if ( me.fogsDirty || me.fogsShown != ME_Shown() || me.fogItemsSum != ME_FogItemsSum() || me.cineFogKey != ME_CineFogKey() )
		ME_ApplyFogs();
	ME_ApplyWeather();
	ME_RunShare();
	ME_RunLocks();
	if ( me.open )
		ME_EditorFrame();
}

/*
===============================================================================

The scene: our things always, the editor's lines while it's open

===============================================================================
*/

// a line; fx RF_DEPTHHACK draws it over what's in front of it, thicker
static void ME_LineFx( const vec3_t a, const vec3_t b, const byte *color, int fx ) {
	refEntity_t ent;
	vec3_t mid, toCam;

	if ( me.numLines >= ME_MAX_LINES )
		return;
	me.numLines++;
	VectorAdd( a, b, mid );
	VectorScale( mid, 0.5f, mid );
	VectorSubtract( mid, me.camOrg, toCam );

	memset( &ent, 0, sizeof( ent ) );
	ent.reType = RT_LINE;
	VectorCopy( a, ent.origin );
	VectorCopy( b, ent.oldorigin );
	ent.radius = ( 0.3f + VectorLength( toCam ) * 0.0015f ) * ( ( fx & RF_DEPTHHACK ) ? 2.0f : 1.0f );
	ent.customShader = cls.whiteShader;
	memcpy( ent.shaderRGBA, color, sizeof( ent.shaderRGBA ) );
	ent.renderfx = RF_NOSHADOW | fx;
	re->AddRefEntityToScene( &ent );
}

static void ME_Line( const vec3_t a, const vec3_t b, const byte *color ) {
	ME_LineFx( a, b, color, 0 );
}

static void ME_Cross( const vec3_t p, float size, const byte *color ) {
	for ( int i = 0; i < 3; i++ ) {
		vec3_t a, b;

		VectorCopy( p, a );
		VectorCopy( p, b );
		a[i] -= size;
		b[i] += size;
		ME_Line( a, b, color );
	}
}

static void ME_BoxLines( const vec3_t mins, const vec3_t maxs, const byte *color ) {
	vec3_t c[8];

	for ( int i = 0; i < 8; i++ )
		VectorSet( c[i], ( i & 1 ) ? maxs[0] : mins[0], ( i & 2 ) ? maxs[1] : mins[1], ( i & 4 ) ? maxs[2] : mins[2] );
	for ( int i = 0; i < 8; i++ ) {
		for ( int bit = 1; bit < 8; bit <<= 1 ) {
			if ( !( i & bit ) )
				ME_Line( c[i], c[i | bit], color );
		}
	}
}

static void ME_Circle( const vec3_t center, float radius, int axis, const byte *color ) {
	vec3_t prev, p;

	for ( int i = 0; i <= 32; i++ ) {
		const float a = DEG2RAD( i * 11.25f );
		const int u = ( axis + 1 ) % 3, v = ( axis + 2 ) % 3;

		VectorCopy( center, p );
		p[u] += cosf( a ) * radius;
		p[v] += sinf( a ) * radius;
		if ( i )
			ME_Line( prev, p, color );
		VectorCopy( p, prev );
	}
}

static void ME_ItemAxis( const meItem_t *it, matrix3_t axis ) {
	AnglesToAxis( it->ang, axis );
	if ( it->scale != 1.0f ) {
		for ( int i = 0; i < 3; i++ )
			VectorScale( axis[i], it->scale, axis[i] );
	}
}

// a light's colour now, with its style
static void ME_LightNow( const meItem_t *it, vec3_t color ) {
	VectorCopy( it->color, color );
	if ( it->style >= 0 && it->style < MAX_LIGHT_STYLES ) {
		color4ub_t c;

		re->GetLightStyle( it->style, c );
		color[0] *= c[0] / 255.0f;
		color[1] *= c[1] / 255.0f;
		color[2] *= c[2] / 255.0f;
	}
}

// a speaker's sound, registered when first wanted; 0 if there's none to play. The game keeps
// MP3s of sound/chars to stream, and a stream can't loop
static sfxHandle_t ME_SpeakerSound( meItem_t *it ) {
	if ( !it->sfxRegistered ) {
		it->sfxRegistered = qtrue;
		it->sfx = 0;
		if ( it->noise[0] && Q_stricmpn( it->noise, "sound/chars/", 12 ) && FS_ReadFile( it->noise, NULL ) > 0 )
			it->sfx = S_RegisterSound( it->noise );
	}
	return it->sfx;
}

// the speakers, round and round: near them, or as loud everywhere, where the listener's ear
// is. Each frame, as the cgame hands its own looping sounds to the mixer
void CL_MapEditor_Sounds( const vec3_t ear ) {
	if ( cls.state != CA_ACTIVE || !ME_Shown() || !me.map[0] || Q_stricmp( me.map, cl.mapname ) )
		return;
	for ( int i = 0; i < me.numItems; i++ ) {
		meItem_t *it = &me.items[i];
		sfxHandle_t sfx;

		if ( it->kind != ME_ITEM_SPEAKER || it->off || !( sfx = ME_SpeakerSound( it ) ) )
			continue;
		S_AddLoopingSound( ENTITYNUM_WORLD, it->global ? ear : it->org, vec3_origin, sfx );
	}
}

// the models and lights, in every main view
static void ME_AddItems( void ) {
	for ( int i = 0; i < me.numItems; i++ ) {
		meItem_t *it = &me.items[i];

		if ( it->kind == ME_ITEM_MODEL || it->kind == ME_ITEM_PROP ) {
			refEntity_t ent;

			ME_RegisterItem( it );
			if ( !it->h || ( it->kind == ME_ITEM_PROP && it->removed ) )
				continue;
			memset( &ent, 0, sizeof( ent ) );
			ent.hModel = it->h;
			VectorCopy( it->org, ent.origin );
			VectorCopy( it->org, ent.oldorigin );
			VectorCopy( it->org, ent.lightingOrigin );
			ME_ItemAxis( it, ent.axis );
			ent.nonNormalizedAxes = (qboolean)( it->scale != 1.0f );
			re->AddRefEntityToScene( &ent );
		} else if ( it->kind == ME_ITEM_BRUSH ) {
			refEntity_t ent;

			ME_BrushUpToDate( it );
			if ( !it->h )
				continue;
			memset( &ent, 0, sizeof( ent ) );
			ent.hModel = it->h;
			VectorCopy( it->org, ent.origin );
			VectorCopy( it->org, ent.oldorigin );
			VectorCopy( it->org, ent.lightingOrigin );
			AnglesToAxis( it->ang, ent.axis );
			re->AddRefEntityToScene( &ent );
		} else if ( it->kind == ME_ITEM_LIGHT ) {
			vec3_t color;

			ME_LightNow( it, color );
			if ( color[0] + color[1] + color[2] > 0.01f )
				re->AddLightToScene( it->org, it->radius, color[0], color[1], color[2] );
		}
	}
}

typedef struct {
	int		index;
	float	dist;
} meNear_t;

static int QDECL ME_CompareNear( const void *a, const void *b ) {
	const float d = ( (const meNear_t *)a )->dist - ( (const meNear_t *)b )->dist;

	return d < 0 ? -1 : d > 0 ? 1 : 0;
}

static qboolean ME_IsSel( int kind, int index ) {
	return (qboolean)( me.selKind == kind && me.sel == index );
}

static qboolean ME_IsHover( int kind, int index ) {
	return (qboolean)( me.hoverKind == kind && me.hover == index );
}

// a surface's edges: a flat one's outline, a curve's control points' border, a box round one of
// the map's models
// the outlines' edges, drawn over the picture in 2D: in 3D, the grass and bushes a surface grows
// (surface sprites) can be drawn over them
#define ME_MAX_TEXSEGS		1500

static struct {
	vec3_t		a, b;
	const byte	*color;
} meTexSegs[ME_MAX_TEXSEGS];
static int meNumTexSegs;

static void ME_TexSeg( const vec3_t a, const vec3_t b, const byte *color ) {
	if ( meNumTexSegs >= ME_MAX_TEXSEGS )
		return;
	VectorCopy( a, meTexSegs[meNumTexSegs].a );
	VectorCopy( b, meTexSegs[meNumTexSegs].b );
	meTexSegs[meNumTexSegs++].color = color;
}

static void ME_TexOutline( int s, const byte *color ) {
	const int w = me.surfGrid[s][0], h = me.surfGrid[s][1], fv = me.surfFirstVert[s];
	int first, count = 0;

	if ( w ) {
		for ( int c = 0; c + 1 < w; c++ ) {
			ME_TexSeg( me.texVerts[fv + c], me.texVerts[fv + c + 1], color );
			ME_TexSeg( me.texVerts[fv + ( h - 1 ) * w + c], me.texVerts[fv + ( h - 1 ) * w + c + 1], color );
		}
		for ( int r = 0; r + 1 < h; r++ ) {
			ME_TexSeg( me.texVerts[fv + r * w], me.texVerts[fv + ( r + 1 ) * w], color );
			ME_TexSeg( me.texVerts[fv + r * w + w - 1], me.texVerts[fv + ( r + 1 ) * w + w - 1], color );
		}
		return;
	}
	if ( me.tris && s < me.numBspSurfs && me.surfFirstTri[s] >= 0 ) {
		first = me.surfFirstTri[s];
		while ( first + count < me.numTris && me.tris[first + count].surf == s )
			count++;
	}
	if ( !count || count > 64 ) {
		vec3_t mins, maxs, a, b;

		ClearBounds( mins, maxs );
		for ( int v = 0; v < me.surfNumVert[s]; v++ )
			AddPointToBounds( me.texVerts[fv + v], mins, maxs );
		for ( int e = 0; e < 12; e++ ) {
			// the twelve edges: four along each axis
			const int axis = e / 4, o1 = ( axis + 1 ) % 3, o2 = ( axis + 2 ) % 3;

			a[axis] = mins[axis];
			b[axis] = maxs[axis];
			a[o1] = b[o1] = ( e & 1 ) ? maxs[o1] : mins[o1];
			a[o2] = b[o2] = ( e & 2 ) ? maxs[o2] : mins[o2];
			ME_TexSeg( a, b, color );
		}
		return;
	}
	for ( int t = 0; t < count; t++ ) {
		const meTri_t *tri = &me.tris[first + t];

		for ( int e = 0; e < 3; e++ ) {
			const int a = tri->v[e], b = tri->v[( e + 1 ) % 3];
			qboolean inner = qfalse;

			// an edge two of its triangles share is inside it
			for ( int u = 0; u < count && !inner; u++ ) {
				const meTri_t *o = &me.tris[first + u];

				for ( int f = 0; f < 3 && u != t; f++ ) {
					if ( o->v[f] == b && o->v[( f + 1 ) % 3] == a )
						inner = qtrue;
				}
			}
			if ( !inner )
				ME_TexSeg( me.bspVerts[a], me.bspVerts[b], color );
		}
	}
}

static int QDECL ME_CompareSurfDist( const void *a, const void *b ) {
	const float da = DistanceSquared( me.texVerts[me.surfFirstVert[*(const int *)a]], me.camOrg );
	const float db = DistanceSquared( me.texVerts[me.surfFirstVert[*(const int *)b]], me.camOrg );

	return da < db ? -1 : da > db ? 1 : 0;
}

// the surface under the cursor, and what a click there would take; found again only when the
// cursor, the camera or what a click takes has changed
static void ME_TexFindHover( void ) {
	const float key[9] = { me.cursorX, me.cursorY, me.camOrg[0], me.camOrg[1], me.camOrg[2], me.camAng[0], me.camAng[1],
		(float)me.texMode, (float)me.numTexSurfs };
	vec3_t dir;
	byte *mark;

	if ( !memcmp( key, me.texHoverKey, sizeof( key ) ) )
		return;
	memcpy( me.texHoverKey, key, sizeof( key ) );
	me.texHover = -1;
	me.numTexHover = 0;
	if ( me.flying || me.cursorX >= ME_PANEL_X || !me.surfTex )
		return;
	ME_CursorRay( me.cursorX, me.cursorY, dir );
	me.texHover = ME_TexHit( me.camOrg, dir );
	if ( me.texHover < 0 )
		return;
	if ( !me.texHoverSet )
		me.texHoverSet = (int *)Z_Malloc( me.numTexSurfs * sizeof( int ), TAG_GENERAL, qfalse );
	mark = (byte *)Z_Malloc( me.numTexSurfs, TAG_GENERAL, qtrue );
	me.numTexHover = ME_TexTake( me.texHover, me.texMode, me.texHoverSet, mark );
	Z_Free( mark );
}

// what a click would take outlined, then the picked, the nearest first while there are lines to
// spare
static void ME_TexLines( void ) {
	static const byte hoverColor[4] = { 90, 230, 255, 255 };
	int *list, n = 0;

	meNumTexSegs = 0;
	ME_TexFindHover();
	if ( me.numTexHover ) {
		list = (int *)Z_Malloc( me.numTexHover * sizeof( int ), TAG_GENERAL, qfalse );
		memcpy( list, me.texHoverSet, me.numTexHover * sizeof( int ) );
		qsort( list, me.numTexHover, sizeof( int ), ME_CompareSurfDist );
		for ( int i = 0; i < me.numTexHover && meNumTexSegs < ME_MAX_TEXSEGS / 2; i++ )
			ME_TexOutline( list[i], hoverColor );
		Z_Free( list );
	}
	if ( !me.numTexPicked || !me.texPicked )
		return;
	list = (int *)Z_Malloc( me.numTexPicked * sizeof( int ), TAG_GENERAL, qfalse );
	for ( int i = 0; i < me.numTexSurfs && n < me.numTexPicked; i++ ) {
		if ( me.texPicked[i] )
			list[n++] = i;
	}
	qsort( list, n, sizeof( int ), ME_CompareSurfDist );
	for ( int i = 0; i < n && meNumTexSegs < ME_MAX_TEXSEGS; i++ )
		ME_TexOutline( list[i], meCandColor );
	Z_Free( list );
}

static void ME_AddEditorLines( void ) {
	static meNear_t near_[ME_MAX_ENTS];
	int numNear = 0;

	me.numLines = 0;
	if ( me.haveAim && ( me.flying || me.grabbing ) )
		ME_Cross( me.aim, 4.0f, meAimColor );
	if ( me.tab == ME_TAB_TEXTURES && !me.showLayouts )
		ME_TexLines();

	// ours first, they're what's worked on
	for ( int i = 0; i < me.numItems; i++ ) {
		meItem_t *it = &me.items[i];
		const qboolean sel = ME_IsSel( ME_SEL_ITEM, i ), hover = ME_IsHover( ME_SEL_ITEM, i );
		vec3_t mins, maxs;

		if ( it->kind == ME_ITEM_FOG || it->kind == ME_ITEM_WEATHER ) {
			byte color[4] = { (byte)Com_Clampi( 0, 255, ME_Round( it->color[0] * 255 ) ), (byte)Com_Clampi( 0, 255, ME_Round( it->color[1] * 255 ) ),
				(byte)Com_Clampi( 0, 255, ME_Round( it->color[2] * 255 ) ), 255 };

			if ( it->kind == ME_ITEM_WEATHER ) {
				color[0] = 90; color[1] = 170; color[2] = 255;
			}

			ME_ItemBounds( it, mins, maxs );
			ME_BoxLines( mins, maxs, sel || hover ? meSelColor : color );
		} else if ( it->kind == ME_ITEM_BRUSH ) {
			continue;		// their edges, below
		} else if ( it->kind == ME_ITEM_SPEAKER ) {
			ME_Cross( it->org, sel || hover ? 10.0f : 6.0f, sel || hover ? meSelColor : it->off ? meHiddenColor : meSpeakerColor );
			if ( sel && !it->global )
				ME_Circle( it->org, ME_SOUND_NEAR, 2, meReachColor );
		} else if ( it->kind == ME_ITEM_LIGHT ) {
			byte color[4];
			vec3_t c;

			ME_LightNow( it, c );
			color[0] = (byte)Com_Clampi( 0, 255, ME_Round( it->color[0] * 255 ) );
			color[1] = (byte)Com_Clampi( 0, 255, ME_Round( it->color[1] * 255 ) );
			color[2] = (byte)Com_Clampi( 0, 255, ME_Round( it->color[2] * 255 ) );
			color[3] = 255;
			ME_Cross( it->org, sel || hover ? 10.0f : 6.0f, sel || hover ? meSelColor : color );
			if ( sel ) {
				// how far it reaches
				for ( int a = 0; a < 3; a++ )
					ME_Circle( it->org, it->radius, a, meReachColor );
			}
		} else {
			ME_Cross( it->org, 4.0f, it->kind == ME_ITEM_PROP && it->removed ? meHiddenColor : meItemColor );
			if ( sel || hover ) {
				ME_ItemBounds( it, mins, maxs );
				if ( it->h ) {
					vec3_t m0, m1;

					// its own box, unturned
					re->ModelBounds( it->h, m0, m1 );
					VectorMA( it->org, it->scale, m0, mins );
					VectorMA( it->org, it->scale, m1, maxs );
				}
				ME_BoxLines( mins, maxs, meSelColor );
			}
		}
	}

	ME_EditorBrushLines();

	// a prop of the map's, chosen
	if ( me.selKind == ME_SEL_PROP )
		ME_BoxLines( me.candMins, me.candMaxs, meCandColor );
	// a fog volume of the map's, chosen
	if ( me.selKind == ME_SEL_FOG && me.sel >= 1 && me.sel < me.numFogs && me.sel != me.globalFog )
		ME_BoxLines( me.fogs[me.sel].mins, me.fogs[me.sel].maxs, meCandColor );

	// the arrows on what's chosen, over what's in front of them
	if ( ME_GizmoItem() ) {
		const meItem_t *it = ME_GizmoItem();
		const float len = ME_GizmoLen( it );

		for ( int a = 0; a < 3; a++ ) {
			const byte *color = a == me.gizmoAxis ? meAxisLit : meAxisColors[a];
			vec3_t tip, back, side;

			VectorMA( it->org, len, meAxes[a], tip );
			ME_LineFx( it->org, tip, color, RF_DEPTHHACK );
			VectorMA( tip, -len * 0.2f, meAxes[a], back );
			for ( int k = 1; k <= 2; k++ ) {
				VectorMA( back, len * 0.08f, meAxes[( a + k ) % 3], side );
				ME_LineFx( tip, side, color, RF_DEPTHHACK );
				VectorMA( back, -len * 0.08f, meAxes[( a + k ) % 3], side );
				ME_LineFx( tip, side, color, RF_DEPTHHACK );
			}
		}
	}

	// the map's, nearest first while there are lines to spare
	for ( int i = 0; i < me.numEnts; i++ ) {
		const meEnt_t *e = &me.ents[i];
		vec3_t center;
		float dist;

		if ( !ME_EntDrawn( e ) )
			continue;
		ME_EntCenter( e, center );
		dist = Distance( center, me.camOrg );
		if ( e->bmodel ) {
			// a big box is seen from further
			vec3_t size;

			VectorSubtract( e->maxs, e->mins, size );
			dist = Q_max( 0.0f, dist - VectorLength( size ) * 0.5f );
		}
		if ( dist > ME_DRAW_DIST && !ME_IsSel( ME_SEL_ENT, i ) )
			continue;
		near_[numNear].index = i;
		near_[numNear].dist = ME_IsSel( ME_SEL_ENT, i ) ? -1.0f : dist;
		numNear++;
	}
	qsort( near_, numNear, sizeof( near_[0] ), ME_CompareNear );
	for ( int n = 0; n < numNear && me.numLines < ME_MAX_LINES; n++ ) {
		const int i = near_[n].index;
		const meEnt_t *e = &me.ents[i];
		const qboolean mark = (qboolean)( ME_IsSel( ME_SEL_ENT, i ) || ME_IsHover( ME_SEL_ENT, i ) );
		const byte *color = mark ? meSelColor : ME_LocksTab() && ME_FindLock( e ) ? meLockedColor : e->hidden ? meHiddenColor
			: e->kind == ME_ENT_TRIGGER ? meTriggerColor : e->kind == ME_ENT_BRUSH ? meBrushColor : mePointColor;

		if ( e->bmodel )
			ME_BoxLines( e->mins, e->maxs, color );
		else
			ME_Cross( e->origin, ME_POINT_SIZE, color );
	}
}

// the cgame's main view, before it goes to the renderer: our things are added to it
void CL_MapEditor_AddToScene( const refdef_t *fd ) {
	if ( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL | RDF_AUTOMAP ) )
		return;
	if ( !me.open ) {
		me.havePlayerView = qtrue;
		VectorCopy( fd->vieworg, me.playerOrg );
		VectorCopy( fd->viewangles, me.playerAng );
	}
	if ( !ME_Shown() || !me.map[0] || Q_stricmp( me.map, cl.mapname ) )
		return;
	ME_AddItems();
	if ( me.open )
		ME_AddEditorLines();
}

// the editor's camera in place of the player's. qtrue if drawn here or left out
qboolean CL_MapEditor_RenderScene( const refdef_t *fd ) {
	refdef_t view;

	if ( !me.open )
		return qfalse;
	// the HUD's 3D bits, heads and items
	if ( fd->rdflags & RDF_NOWORLDMODEL )
		return qtrue;
	if ( fd->rdflags & RDF_AUTOMAP )
		return qfalse;

	view = *fd;
	view.fov_x = me.camFov;
	view.fov_y = RAD2DEG( 2.0f * atanf( tanf( DEG2RAD( me.camFov * 0.5f ) ) * fd->height / (float)fd->width ) );
	VectorCopy( me.camAng, view.viewangles );
	AnglesToAxis( me.camAng, view.viewaxis );
	// the sky portal keeps its own origin but looks the way the camera does
	if ( !( fd->rdflags & RDF_SKYBOXPORTAL ) ) {
		VectorCopy( me.camOrg, view.vieworg );
		view.viewContents = CM_PointContents( me.camOrg, 0 );
		// the snapshot's area mask is from the player's position, the camera can be anywhere
		memset( view.areamask, 0, sizeof( view.areamask ) );
		me.haveView = qtrue;
		VectorCopy( view.vieworg, me.viewOrg );
		VectorCopy( view.viewaxis[0], me.viewAxis[0] );
		VectorCopy( view.viewaxis[1], me.viewAxis[1] );
		VectorCopy( view.viewaxis[2], me.viewAxis[2] );
		me.viewFovX = view.fov_x;
		me.viewFovY = view.fov_y;
	}
	re->RenderScene( &view );
	return qtrue;
}

// the camera, for the effects system to cull against
qboolean CL_MapEditor_Camera( vec3_t origin, vec3_t angles ) {
	if ( !me.open )
		return qfalse;
	VectorCopy( me.camOrg, origin );
	VectorCopy( me.camAng, angles );
	return qtrue;
}

// what the cgame adds that's left out: a hidden brush entity, and the view weapon
// floating where the player stands while the camera is elsewhere
qboolean CL_MapEditor_FilterEntity( const refEntity_t *ent ) {
	if ( me.open && ( ent->renderfx & RF_FIRST_PERSON ) )
		return qtrue;
	if ( ME_Shown() && ent->reType == RT_MODEL ) {
		for ( int i = 0; i < me.numHidden; i++ ) {
			if ( me.hidden[i] && ent->hModel == me.hidden[i] )
				return qtrue;
		}
	}
	return qfalse;
}

// the cgame's HUD is left out while editing, but what covers the whole screen still shows
qboolean CL_MapEditor_Hide2D( float x, float y, float w, float h ) {
	if ( !me.open )
		return qfalse;
	return (qboolean)!( x <= 0.0f && y <= 0.0f && x + w >= SCREEN_WIDTH && y + h >= SCREEN_HEIGHT );
}

/*
===============================================================================

The panel

===============================================================================
*/

static void ME_Fill( float x, float y, float w, float h, const float *color ) {
	re->SetColor( color );
	re->DrawStretchPic( x, y, w, h, 0, 0, 0, 0, cls.whiteShader );
	re->SetColor( NULL );
}

static void ME_Box( float x, float y, float w, float h, const float *fill ) {
	ME_Fill( x, y, w, h, fill );
	ME_Fill( x, y, w, 1, meBorder );
	ME_Fill( x, y + h - 1, w, 1, meBorder );
	ME_Fill( x, y, 1, h, meBorder );
	ME_Fill( x + w - 1, y, 1, h, meBorder );
}

static float ME_TextWidth( const char *text ) {
	return (float)re->Font_StrLenPixels( text, me.font, ME_TEXT_SCALE );
}

static void ME_Text( float x, float y, const char *text, const float *color ) {
	re->Font_DrawString( (int)x, (int)y, text, color, me.font | STYLE_DROPSHADOW, -1, ME_TEXT_SCALE );
}

static void ME_TextClipped( float x, float y, float w, const char *text, const float *color ) {
	char buf[MAX_STRING_CHARS];
	int len;

	Q_strncpyz( buf, text, sizeof( buf ) );
	len = strlen( buf );
	while ( len > 3 && ME_TextWidth( buf ) > w ) {
		len--;
		buf[len - 3] = '.';
		buf[len - 2] = '.';
		buf[len - 1] = '.';
		buf[len] = '\0';
	}
	ME_Text( x, y, buf, color );
}

// the end of a long name, which is the part that tells it apart
static void ME_TextTail( float x, float y, float w, const char *text, const float *color ) {
	const char *p = text;

	while ( *p && ME_TextWidth( p ) > w )
		p++;
	if ( p != text && p[0] && p[1] && p[2] )
		ME_Text( x, y, va( "...%s", p + 3 ), color );
	else
		ME_Text( x, y, p, color );
}

static qboolean ME_InRect( float x, float y, float w, float h ) {
	if ( WG_PopupHover( me.cursorX, me.cursorY ) )
		return qfalse;
	return (qboolean)( !me.flying && me.cursorX >= x && me.cursorX < x + w && me.cursorY >= y && me.cursorY < y + h );
}

// eats this frame's click if it landed in the rect
static qboolean ME_Clicked( float x, float y, float w, float h ) {
	if ( !me.click || me.clickX < x || me.clickX >= x + w || me.clickY < y || me.clickY >= y + h )
		return qfalse;
	me.click = qfalse;
	return qtrue;
}

static qboolean ME_Button( float x, float y, float w, const char *label, qboolean selected, qboolean enabled ) {
	const float *fill = selected ? meHighlight : ( enabled && ME_InRect( x, y, w, ME_CTRL_H ) ) ? meHoverBox : mePanelLight;

	ME_Box( x, y, w, ME_CTRL_H, fill );
	ME_Text( x + ( w - ME_TextWidth( label ) ) * 0.5f, y + 2, label, enabled ? meWhite : meDim );
	return (qboolean)( ME_Clicked( x, y, w, ME_CTRL_H ) && enabled );
}

// the shared - value + controls' look: the panel's boxes and text
static const wgStyle_t *ME_CtlStyle( void ) {
	static wgStyle_t style;

	style.font = me.font;
	style.scale = ME_TEXT_SCALE;
	style.lineH = ME_ROW_H;
	style.padX = 4.0f;
	style.padY = 2.0f;
	style.fill = mePanelLight;
	style.border = meBorder;
	style.text = meWhite;
	style.dim = meDim;
	return &style;
}

// the mouse as the controls have it: none while flying or over the open list
static void ME_CtlMouse( wgMouse_t *m ) {
	const qboolean off = (qboolean)( me.flying || WG_PopupHover( me.cursorX, me.cursorY ) );

	m->cursorX = off ? -1.0f : me.cursorX;
	m->cursorY = off ? -1.0f : me.cursorY;
	m->click = me.flying ? NULL : &me.click;
	m->clickX = me.clickX;
	m->clickY = me.clickY;
	m->wheel = off ? NULL : &me.wheel;
}

static float ME_Step( float step );

// a number with - and + either side (Shift more, Ctrl less), the wheel over it too; its value
// clicked is typed in, as *v * scale. qtrue when it changed (the caller marks the edits changed)
static qboolean ME_NumAt( const void *id, float x, float y, float w, const char *label, const char *shown,
	float *v, float step, float min, float max, float scale ) {
	const float lw = 62.0f;
	wgMouse_t m;

	ME_Text( x, y + 2, label, meDim );
	ME_CtlMouse( &m );
	return WG_NumberAt( id, ME_CtlStyle(), &m, x + lw, y, w - lw, ME_CTRL_H, v, ME_Step( step ), min, max, scale, shown );
}

// a float of an edit, kept in min..max, the edits changed with it
static qboolean ME_Num( float x, float y, float w, const char *label, const char *shown, float *v, float step, float min, float max, float scale ) {
	if ( !ME_NumAt( v, x, y, w, label, shown, v, step, min, max, scale ) )
		return qfalse;
	ME_Changed();
	return qtrue;
}

// a whole number, in min..max; the caller marks what changed
static qboolean ME_NumInt( float x, float y, float w, const char *label, const char *shown, int *n, int step, int min, int max ) {
	float v = (float)*n;

	if ( !ME_NumAt( n, x, y, w, label, shown, &v, (float)step, (float)min, (float)max, 1.0f ) )
		return qfalse;
	*n = Com_Clampi( min, max, (int)floorf( v + 0.5f ) );
	return qtrue;
}

// an angle, typed as shown (yaw 0..360, pitch and roll -180..180), kept 0..360
static qboolean ME_NumAngle( float x, float y, float w, const char *label, float *ang, qboolean half ) {
	float v = half ? AngleNormalize180( *ang ) : *ang;

	if ( !ME_NumAt( ang, x, y, w, label, va( "%i", ME_Round( v ) ), &v, 15.0f, -3600.0f, 3600.0f, 1.0f ) )
		return qfalse;
	*ang = AngleNormalize360( v );
	ME_Changed();
	return qtrue;
}

// Shift goes in big steps, Ctrl in small ones
static float ME_Step( float step ) {
	if ( ME_ShiftDown() )
		return step * 5.0f;
	if ( ME_CtrlDown() )
		return step * 0.2f;
	return step;
}

static void ME_FieldStyle( wgStyle_t *style ) {
	style->font = me.font;
	style->scale = ME_TEXT_SCALE;
	style->lineH = ME_ROW_H;
	style->padX = 4.0f;
	style->padY = 2.0f;
	style->fill = meFocus;
	style->border = meBorder;
	style->text = meWhite;
	style->dim = meDim;
}

// a text box; a click on it starts typing, the cursor where it was clicked. Typed in and long,
// it grows down over what's below
static void ME_TextBox( float x, float y, float w, int field, char *text, const char *empty ) {
	const qboolean typing = (qboolean)( me.field == field );
	wgStyle_t style;

	ME_FieldStyle( &style );
	ME_Box( x, y, w, ME_CTRL_H, typing ? meFocus : mePanelLight );
	WG_Field( &style, x, y, w, ME_CTRL_H, text, typing, empty, me.cursorX, me.cursorY );
	if ( ME_Clicked( x, y, w, WG_FieldHeight( &style, w, ME_CTRL_H, text, typing ) ) ) {
		me.field = field;
		WG_FieldClick( text, me.clickX, me.clickY );
	}
}

// a scrolling list, with a scrollbar at its side when it's longer than shown; returns the row
// clicked, -1 none. *rowW is the rows' width, less the scrollbar's
static int ME_ListRows( float x, float y, float w, int rows, int count, int *scroll, float *rowW ) {
	if ( me.wheel && ME_InRect( x, y, w, rows * ME_ROW_H ) ) {
		*scroll += me.wheel;
		me.wheel = 0;
	}
	*scroll = Com_Clampi( 0, Q_max( 0, count - rows ), *scroll );
	ME_Box( x, y, w, rows * ME_ROW_H + 2, mePanelLight );
	if ( WG_Scrollbar( x + w - WG_SCROLL_W - 1, y + 1, rows * ME_ROW_H, count, rows, scroll, me.cursorX, me.cursorY,
		&me.click, me.clickX, me.clickY ) )
		w -= WG_SCROLL_W + 1;
	*rowW = w;
	for ( int i = 0; i < rows && *scroll + i < count; i++ ) {
		const float ry = y + 1 + i * ME_ROW_H;

		if ( ME_InRect( x, ry, w, ME_ROW_H ) )
			ME_Fill( x + 1, ry, w - 2, ME_ROW_H, meHoverBox );
	}
	if ( me.click && me.clickX >= x && me.clickX < x + w && me.clickY >= y + 1 && me.clickY < y + 1 + rows * ME_ROW_H ) {
		const int row = (int)( ( me.clickY - y - 1 ) / ME_ROW_H );

		if ( *scroll + row < count ) {
			me.click = qfalse;
			return *scroll + row;
		}
	}
	return -1;
}

static void ME_RowHighlight( float x, float y, float w, int row, int scroll, int rows ) {
	if ( row >= scroll && row < scroll + rows )
		ME_Fill( x + 1, y + 1 + ( row - scroll ) * ME_ROW_H, w - 2, ME_ROW_H, meHighlight );
}

static const char *ME_EntName( const meEnt_t *e ) {
	if ( e->targetname[0] )
		return va( "%s " S_COLOR_GREY "%s", e->classname, e->targetname );
	return e->classname[0] ? e->classname : "(no class)";
}

static void ME_DrawLockRow( float x, float y, float w, const meEnt_t *e ) {
	const meLock_t *l = ME_FindLock( e );
	const int num = ME_EntNumber( e );
	const char *right = !l ? S_COLOR_GREY "-" : l->rank < 0 ? S_COLOR_RED "no one" : va( S_COLOR_YELLOW "rank %i", l->rank );
	const float rw = ME_TextWidth( right );

	ME_TextClipped( x, y, w - rw - 6, va( "%s%s " S_COLOR_WHITE "%s", ME_IsDoor( e ) ? S_COLOR_CYAN : S_COLOR_ORANGE, ME_IsDoor( e ) ? "door" : "trigger",
		e->targetname[0] ? e->targetname : num >= 0 ? va( S_COLOR_GREY "#%i", num ) : S_COLOR_GREY "(no name)" ), meWhite );
	ME_Text( x + w - rw, y, right, meWhite );
}

static void ME_DrawLocksTab( float x, float y, float w ) {
	const float third = ( w - 8 ) / 3.0f, half = ( w - 4 ) * 0.5f;
	const int rows = 12;
	static int matches[ME_MAX_ENTS];
	int numMatches = 0, doors = 0, triggers = 0, locked = 0, clicked, selRow = -1;
	meEnt_t *e;

	if ( !ml.haveList && !ml.askTime && !ml.numQueue )
		ME_LockSend( "rplock list" );
	if ( ME_Button( x, y, third, "Refresh", qfalse, qtrue ) )
		ME_LockSend( "rplock list" );
	// the server tells the numbers and names of what's used
	if ( ME_Button( x + third + 4, y, third, "Trace on", qfalse, qtrue ) )
		ME_LockSend( "rplock trace on" );
	if ( ME_Button( x + ( third + 4 ) * 2, y, third, "Trace off", qfalse, qtrue ) )
		ME_LockSend( "rplock trace off" );
	y += ME_CTRL_H + ME_GAP;

	for ( int i = 0; i < me.numEnts; i++ ) {
		const meEnt_t *ent = &me.ents[i];

		if ( !ME_Lockable( ent ) )
			continue;
		if ( ME_IsDoor( ent ) )
			doors++;
		else
			triggers++;
		if ( ME_FindLock( ent ) )
			locked++;
		if ( !ME_EntDrawn( ent ) || !ME_EntMatches( ent ) || ( ml.onlyLocked && !ME_FindLock( ent ) ) )
			continue;
		if ( ME_IsSel( ME_SEL_ENT, i ) )
			selRow = numMatches;
		matches[numMatches++] = i;
	}
	if ( ME_Button( x, y, third, va( "Doors (%i)", doors ), ml.showDoors, qtrue ) )
		ml.showDoors = (qboolean)!ml.showDoors;
	if ( ME_Button( x + third + 4, y, third, va( "Triggers (%i)", triggers ), ml.showTriggers, qtrue ) )
		ml.showTriggers = (qboolean)!ml.showTriggers;
	if ( ME_Button( x + ( third + 4 ) * 2, y, third, va( "Locked (%i)", locked ), ml.onlyLocked, qtrue ) )
		ml.onlyLocked = (qboolean)!ml.onlyLocked;
	y += ME_CTRL_H + ME_GAP;
	ME_TextBox( x, y, w, ME_FIELD_FILTER, me.filter, "type to find a class or name" );
	y += ME_CTRL_H + ME_GAP;

	float rowW;

	clicked = ME_ListRows( x, y, w, rows, numMatches, &ml.scroll, &rowW );
	if ( selRow >= 0 )
		ME_RowHighlight( x, y, rowW, selRow, ml.scroll, rows );
	for ( int r = 0; r < rows && ml.scroll + r < numMatches; r++ )
		ME_DrawLockRow( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, &me.ents[matches[ml.scroll + r]] );
	if ( !numMatches )
		ME_Text( x + 4, y + 1, S_COLOR_GREY "No doors or triggers to lock", meWhite );
	if ( clicked >= 0 ) {
		ME_Select( ME_SEL_ENT, matches[clicked] );
		ml.confirmTime = 0;
	}
	y += rows * ME_ROW_H + 8;

	e = ME_SelectedEnt();
	if ( !e || !ME_Lockable( e ) ) {
		ME_TextClipped( x, y, w, S_COLOR_GREY "Click a door or a trigger, in the world or the list", meWhite );
		ME_TextClipped( x, y + ME_ROW_H, w, S_COLOR_GREY "RPMod locks func_door and trigger_multiple", meWhite );
	} else {
		const meLock_t *l = ME_FindLock( e );
		const char *target = ME_LockTarget( e );
		qboolean allLockable;
		const int alike = ME_NamedAlike( e, &allLockable );
		vec3_t center, size;

		ME_TextClipped( x, y, w, va( "%s " S_COLOR_GREY "%s", e->classname, !target ? "number not known: Trace on, then use it"
			: alike > 1 && allLockable ? va( "%s, with the %i named alike", target, alike - 1 ) : Q_isanumber( target ) ? va( "entity %s", target ) : target ), meWhite );
		y += ME_ROW_H;
		if ( l )
			ME_TextClipped( x, y, w, va( S_COLOR_YELLOW "Locked" S_COLOR_WHITE ": %s%s", ME_RankLabel( l->rank, l->rankName ), l->name[0] ? va( ", \"%s" S_COLOR_WHITE "\"", l->name ) : "" ), meWhite );
		else
			ME_TextClipped( x, y, w, ml.haveList ? S_COLOR_GREEN "Not locked" : S_COLOR_GREY "Asking the server...", meWhite );
		y += ME_ROW_H + 2;

		ME_NumInt( x, y, w, "Rank", ml.rank < 0 ? "-1: no one" : ml.rank ? va( "%i", ml.rank ) : "0: no rank", &ml.rank, 1, -1, 15 );
		y += ME_CTRL_H + ME_GAP;
		ME_TextBox( x, y, w, ME_FIELD_LOCKNAME, ml.name, "lock name, shown when it's refused" );
		y += ME_CTRL_H + ME_GAP;
		if ( ME_Button( x, y, third, l ? "Change lock" : "Lock", qfalse, (qboolean)( target != NULL ) ) )
			ME_LockSend( va( "rplock add %s %i%s%s", target, ml.rank, ml.name[0] ? " " : "", ml.name ) );
		if ( ME_Button( x + third + 4, y, third, "Unlock", qfalse, (qboolean)( target != NULL && ( l || !ml.haveList ) ) ) )
			ME_LockSend( va( "rplock remove %s", target ) );
		ME_EntCenter( e, center );
		VectorSubtract( e->maxs, e->mins, size );
		if ( ME_Button( x + ( third + 4 ) * 2, y, third, "Go to it", qfalse, qtrue ) )
			ME_GoTo( center, VectorLength( size ) * 0.5f );
		y += ME_CTRL_H + ME_GAP;
		if ( target )
			ME_TextClipped( x, y, w, va( S_COLOR_GREY "rplock add %s %i%s%s", target, ml.rank, ml.name[0] ? " " : "", ml.name ), meWhite );
	}
	y += ME_ROW_H + 6;

	// every lock in the map, a click to arm it and one to do it
	{
		const qboolean armed = (qboolean)( ml.confirmTime && cls.realtime - ml.confirmTime < 3000 );

		if ( ME_Button( x, y, w, armed ? "Click again to remove every lock" : "Remove every lock in the map", armed, (qboolean)( ml.numLocks > 0 || !ml.haveList ) ) ) {
			if ( armed ) {
				ml.confirmTime = 0;
				ME_LockSend( "rplock remove all" );
			} else {
				ml.confirmTime = cls.realtime;
			}
		}
		y += ME_CTRL_H + ME_GAP;
	}
	if ( ml.numQueue )
		ME_TextClipped( x, y, w, va( S_COLOR_YELLOW "Sending, %i to go", ml.numQueue ), meWhite );
	else if ( ml.reply[0] && cls.realtime - ml.replyTime < 8000 )
		ME_TextClipped( x, y, w, va( S_COLOR_YELLOW "Server: " S_COLOR_WHITE "%s", ml.reply ), meWhite );
	else
		ME_TextClipped( x, y, w, S_COLOR_GREY "RPMod's rp_locks has to be 2 to add or remove", meWhite );
}

static void ME_DrawMapTab( float x, float y, float w ) {
	const float third = ( w - 8 ) / 3.0f;
	const int rows = 11, kvRows = 12;
	static int matches[ME_MAX_ENTS];
	meEnt_t *e;
	int numMatches = 0, clicked, selRow = -1;

	if ( ME_Button( x, y, third, "Triggers", me.showTriggers, qtrue ) )
		me.showTriggers = (qboolean)!me.showTriggers;
	if ( ME_Button( x + third + 4, y, third, "Brushes", me.showBrushes, qtrue ) )
		me.showBrushes = (qboolean)!me.showBrushes;
	if ( ME_Button( x + ( third + 4 ) * 2, y, third, "Points", me.showPoints, qtrue ) )
		me.showPoints = (qboolean)!me.showPoints;
	y += ME_CTRL_H + ME_GAP;
	ME_TextBox( x, y, w, ME_FIELD_FILTER, me.filter, "type to find a class or name" );
	y += ME_CTRL_H + ME_GAP;

	for ( int i = 0; i < me.numEnts; i++ ) {
		if ( ME_EntMatches( &me.ents[i] ) ) {
			if ( ME_IsSel( ME_SEL_ENT, i ) )
				selRow = numMatches;
			matches[numMatches++] = i;
		}
	}
	ME_Text( x, y, va( "Entities (%i of %i)", numMatches, me.numEnts ), meWhite );
	y += ME_ROW_H + 2;
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, numMatches, &me.entScroll, &rowW );
	if ( selRow >= 0 )
		ME_RowHighlight( x, y, rowW, selRow, me.entScroll, rows );
	for ( int r = 0; r < rows && me.entScroll + r < numMatches; r++ ) {
		const meEnt_t *row = &me.ents[matches[me.entScroll + r]];

		ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, va( "%s%i " S_COLOR_WHITE "%s",
			row->kind == ME_ENT_TRIGGER ? S_COLOR_ORANGE : row->kind == ME_ENT_BRUSH ? S_COLOR_CYAN : S_COLOR_GREEN,
			matches[me.entScroll + r], ME_EntName( row ) ), meWhite );
	}
	if ( clicked >= 0 )
		ME_Select( ME_SEL_ENT, matches[clicked] );
	y += rows * ME_ROW_H + 8;

	e = ME_SelectedEnt();
	if ( !e ) {
		ME_Text( x, y, S_COLOR_GREY "Click one in the world or the list", meWhite );
		return;
	}
	{
		const float half = ( w - 4 ) * 0.5f;
		vec3_t center, size;

		ME_EntCenter( e, center );
		VectorSubtract( e->maxs, e->mins, size );
		if ( ME_Button( x, y, half, "Go to it", qfalse, (qboolean)( e->bmodel || e->hasOrigin ) ) )
			ME_GoTo( center, e->bmodel ? VectorLength( size ) * 0.5f : 0.0f );
		if ( ME_Button( x + half + 4, y, half, e->hidden ? "Hidden here" : "Hide here", e->hidden, (qboolean)( e->bmodel != 0 ) ) ) {
			e->hidden = (qboolean)!e->hidden;
			ME_RebuildHidden();
			ME_Changed();
		}
		y += ME_CTRL_H + ME_GAP;
	}
	if ( me.kvEnt != me.sel )
		ME_ReadKeys( me.sel );
	float kvW;

	clicked = ME_ListRows( x, y, w, kvRows, me.numKv, &me.kvScroll, &kvW );
	for ( int r = 0; r < kvRows && me.kvScroll + r < me.numKv; r++ ) {
		const float ry = y + 1 + r * ME_ROW_H;

		ME_TextClipped( x + 4, ry, 70, me.kv[me.kvScroll + r][0], meDim );
		ME_TextClipped( x + 78, ry, kvW - 82, me.kv[me.kvScroll + r][1], meWhite );
	}
	// a click on a target finds what it targets
	if ( clicked >= 0 && ( !Q_stricmp( me.kv[clicked][0], "target" ) || !Q_stricmp( me.kv[clicked][0], "target2" ) ) ) {
		for ( int i = 0; i < me.numEnts; i++ ) {
			if ( me.ents[i].targetname[0] && !Q_stricmp( me.ents[i].targetname, me.kv[clicked][1] ) ) {
				ME_Select( ME_SEL_ENT, i );
				ME_ScrollToSelection();
				break;
			}
		}
	}
	y += kvRows * ME_ROW_H + 4;
	ME_Text( x, y, S_COLOR_GREY "The server runs these; a click on a target finds it", meWhite );
}

// the list of ours of a kind, and add, copy, delete; the item chosen, NULL none
static meItem_t *ME_DrawItemList( float *py, float x, float w, int kind, const char *addLabel ) {
	const int tab = ME_ItemTab( kind ), rows = 6;
	const float third = ( w - 8 ) / 3.0f;
	static int matches[ME_MAX_ITEMS];
	int numMatches = 0, clicked, selRow = -1;
	float y = *py;
	meItem_t *it;

	for ( int i = 0; i < me.numItems; i++ ) {
		if ( me.items[i].kind == kind || ( kind == ME_ITEM_MODEL && me.items[i].kind == ME_ITEM_PROP ) ) {
			if ( ME_IsSel( ME_SEL_ITEM, i ) )
				selRow = numMatches;
			matches[numMatches++] = i;
		}
	}
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, numMatches, &me.itemScroll[tab], &rowW );
	if ( selRow >= 0 )
		ME_RowHighlight( x, y, rowW, selRow, me.itemScroll[tab], rows );
	for ( int r = 0; r < rows && me.itemScroll[tab] + r < numMatches; r++ ) {
		const meItem_t *row = &me.items[matches[me.itemScroll[tab] + r]];
		const float ry = y + 1 + r * ME_ROW_H;
		const char *text;

		if ( row->kind == ME_ITEM_PROP )
			text = va( "%i  map %s%s", r + me.itemScroll[tab] + 1, ME_ItemIsBrush( row ) ? "brush" : "prop", row->removed ? S_COLOR_GREY " (hidden)" : "" );
		else if ( kind == ME_ITEM_MODEL )
			text = va( "%i  %s", r + me.itemScroll[tab] + 1, COM_SkipPath( (char *)row->model ) );
		else if ( kind == ME_ITEM_LIGHT )
			text = va( "%i  reach %i%s", r + me.itemScroll[tab] + 1, ME_Round( row->radius ), row->style >= 0 ? va( ", style %i", row->style ) : "" );
		else if ( kind == ME_ITEM_BRUSH )
			text = row->bShape == ME_SHAPE_CUSTOM ? va( "%i  map brush" S_COLOR_GREY "  %i faces", r + me.itemScroll[tab] + 1, row->numFaces )
				: va( "%i  %s" S_COLOR_GREY "  %i x %i x %i", r + me.itemScroll[tab] + 1, meShapeNames[Com_Clampi( 0, ME_NUM_SHAPES - 1, row->bShape )],
				ME_Round( row->size[0] ), ME_Round( row->size[1] ), ME_Round( row->size[2] ) );
		else if ( kind == ME_ITEM_FOG )
			text = va( "%i  fog volume" S_COLOR_GREY "  %i x %i x %i, opaque at %i", r + me.itemScroll[tab] + 1, ME_Round( row->size[0] * 2 ),
				ME_Round( row->size[1] * 2 ), ME_Round( row->size[2] * 2 ), ME_Round( row->fogDepth ) );
		else if ( kind == ME_ITEM_WEATHER )
			text = va( "%i  %s" S_COLOR_GREY "  %i x %i x %i, %i falling", r + me.itemScroll[tab] + 1, meWeathers[Com_Clampi( 0, ME_NUM_WEATHERS - 1, row->wType )].name,
				ME_Round( row->size[0] * 2 ), ME_Round( row->size[1] * 2 ), ME_Round( row->size[2] * 2 ), row->wCount );
		else
			text = va( "%i  %s" S_COLOR_GREY "  %s%s", r + me.itemScroll[tab] + 1, row->noise[0] ? COM_SkipPath( (char *)row->noise ) : S_COLOR_YELLOW "no sound",
				row->global ? "everywhere" : "here", row->off ? ", stopped" : "" );
		ME_TextClipped( x + 4, ry, rowW - 8, text, meWhite );
	}
	if ( !numMatches )
		ME_Text( x + 4, y + 2, S_COLOR_GREY "None yet", meWhite );
	if ( clicked >= 0 )
		ME_Select( ME_SEL_ITEM, matches[clicked] );
	y += rows * ME_ROW_H + 6;

	it = ME_SelectedItem();
	if ( it && it->kind != kind && !( kind == ME_ITEM_MODEL && it->kind == ME_ITEM_PROP ) )
		it = NULL;
	if ( ME_Button( x, y, third, addLabel, qfalse, qtrue ) ) {
		ME_AddItem( kind );
		it = ME_SelectedItem();
	}
	if ( ME_Button( x + third + 4, y, third, "Copy", qfalse, (qboolean)( it != NULL ) ) ) {
		ME_CopySelected();
		it = ME_SelectedItem();
	}
	// a map prop goes back where it was
	if ( ME_Button( x + ( third + 4 ) * 2, y, third, it && it->kind == ME_ITEM_PROP ? "Put back" : "Delete", qfalse, (qboolean)( it != NULL ) ) ) {
		ME_DeleteSelected();
		it = NULL;
	}
	y += ME_CTRL_H + ME_GAP;
	if ( it ) {
		const float half = ( w - 4 ) * 0.5f;
		vec3_t mins, maxs, size;

		if ( ME_Button( x, y, half, me.grabbing ? "Carrying (G)" : "Move (G)", me.grabbing, qtrue ) ) {
			ME_Grab();
			if ( !me.grabbing )
				ME_Changed();
		}
		ME_ItemBounds( it, mins, maxs );
		VectorSubtract( maxs, mins, size );
		if ( ME_Button( x + half + 4, y, half, "Go to it", qfalse, qtrue ) )
			ME_GoTo( it->org, VectorLength( size ) * 0.5f );
		y += ME_CTRL_H + ME_GAP;
		ME_Num( x, y, w, "Height", va( "%i", ME_Round( it->org[2] ) ), &it->org[2], 4.0f, -65536.0f, 65536.0f, 1.0f );
		y += ME_CTRL_H + ME_GAP;
	}
	*py = y;
	return it;
}

// swap the chosen prop for the model picked in the list below
static void ME_SwapButton( float *py, float x, float w ) {
	const qboolean picked = (qboolean)( me.pickModel[0] && me.pickModel[0] != '#' );

	if ( ME_Button( x, *py, w, picked ? va( "Swap for %s", COM_SkipPath( me.pickModel ) ) : "Swap: pick a model below", qfalse, picked ) )
		ME_SwapProp();
	*py += ME_CTRL_H + ME_GAP;
}

// a prop of the map's, chosen with a click: lift it out, or take it away
static void ME_DrawPropChoice( float *py, float x, float w ) {
	const float third = ( w - 8 ) / 3.0f;
	vec3_t size;
	float y = *py;

	VectorSubtract( me.candMaxs, me.candMins, size );
	ME_Text( x, y, va( "%s" S_COLOR_GREY "   %i triangles, %i x %i x %i", ME_CandIsBrush() ? "Map brush" : "Map prop", me.candTris,
		ME_Round( size[0] ), ME_Round( size[1] ), ME_Round( size[2] ) ), meWhite );
	y += ME_ROW_H + 2;
	if ( ME_Button( x, y, third, "Lift out (G)", qfalse, qtrue ) )
		ME_LiftProp( qfalse, qfalse );
	if ( ME_Button( x + third + 4, y, third, "Hide (Del)", qfalse, qtrue ) )
		ME_LiftProp( qtrue, qfalse );
	if ( ME_Button( x + ( third + 4 ) * 2, y, third, "Take more", qfalse, (qboolean)( me.numCandSeeds < ME_MAX_SEEDS ) ) )
		ME_TakeTouching();
	y += ME_CTRL_H + ME_GAP;
	// a prop made of brushes: just the one clicked
	if ( !ME_CandIsBrush() && me.candBrush >= 0 ) {
		if ( ME_Button( x, y, w, "Just the brush clicked", qfalse, qtrue ) )
			ME_ChooseBrush( me.candBrush );
		y += ME_CTRL_H + ME_GAP;
	}
	// one brush: made into one of ours, to reshape and retexture
	if ( ME_CandIsBrush() ) {
		if ( ME_Button( x, y, w, "Make editable (a brush of ours)", qfalse, (qboolean)( re->ext.BrushModel != NULL ) ) )
			ME_MakeEditable();
		y += ME_CTRL_H + ME_GAP;
	}
	ME_Text( x, y, ME_CandIsBrush() ? S_COLOR_GREY "One brush of the map's: the faces on it" : S_COLOR_GREY "Take more adds loose pieces inside it", meWhite );
	y += ME_ROW_H + 6;
	ME_SwapButton( &y, x, w );
	*py = y;
}

static void ME_DrawModelsTab( float x, float y, float w ) {
	meItem_t *it;
	const int rows = 9;
	static int matches[ME_MAX_NAMES];
	int numMatches = 0, clicked;
	char lower[sizeof( me.search )];

	if ( me.selKind == ME_SEL_PROP )
		ME_DrawPropChoice( &y, x, w );
	it = ME_DrawItemList( &y, x, w, ME_ITEM_MODEL, "Add" );
	if ( it && it->kind == ME_ITEM_PROP ) {
		const float half = ( w - 4 ) * 0.5f;

		if ( ME_Button( x, y, half, it->removed ? "Hidden" : "Shown", (qboolean)!it->removed, qtrue ) ) {
			it->removed = (qboolean)!it->removed;
			ME_Changed();
		}
		if ( ME_Button( x + half + 4, y, half, "Take more", qfalse, (qboolean)( it->numSeeds < ME_MAX_SEEDS ) ) )
			ME_TakeTouching();
		y += ME_CTRL_H + ME_GAP;
		ME_SwapButton( &y, x, w );
		it = ME_SelectedItem();
		if ( it && it->kind != ME_ITEM_MODEL && it->kind != ME_ITEM_PROP )
			it = NULL;
	}

	if ( it ) {
		vec3_t pivot, pivotAt;
		const qboolean isMap = ME_MapPivot( it, pivot );

		if ( isMap )
			ME_ItemPoint( it, pivot, pivotAt );
		ME_NumAngle( x, y, w, "Yaw", &it->ang[YAW], qfalse );
		y += ME_CTRL_H + ME_GAP;
		ME_NumAngle( x, y, w, "Pitch", &it->ang[PITCH], qtrue );
		y += ME_CTRL_H + ME_GAP;
		ME_NumAngle( x, y, w, "Roll", &it->ang[ROLL], qtrue );
		y += ME_CTRL_H + ME_GAP;
		ME_Num( x, y, w, "Scale", va( "%.2f", it->scale ), &it->scale, 0.1f, 0.05f, 50.0f, 1.0f );
		y += ME_CTRL_H + ME_GAP + 4;
		// a map turned or scaled stays where it was put
		if ( isMap )
			ME_PutPointAt( it, pivot, pivotAt );
	} else {
		y += 4;
	}

	// the models there are
	ME_TextBox( x, y, w, ME_FIELD_SEARCH, me.search, "type to find a model" );
	y += ME_CTRL_H + ME_GAP;
	Q_strncpyz( lower, me.search, sizeof( lower ) );
	Q_strlwr( lower );
	for ( int i = 0; i < me.numNames; i++ ) {
		if ( !lower[0] || Q_stristr( ME_ShownName( me.names[i] ), lower ) )
			matches[numMatches++] = i;
	}
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, numMatches, &me.searchScroll, &rowW );
	for ( int r = 0; r < rows && me.searchScroll + r < numMatches; r++ ) {
		const char *name = me.names[matches[me.searchScroll + r]];

		if ( !Q_stricmp( name, me.pickModel ) )
			ME_Fill( x + 1, y + 1 + r * ME_ROW_H, rowW - 2, ME_ROW_H, meHighlight );
		ME_TextTail( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, ME_ShownName( name ), meWhite );
	}
	if ( clicked >= 0 ) {
		Q_strncpyz( me.pickModel, me.names[matches[clicked]], sizeof( me.pickModel ) );
		// the one chosen takes it
		if ( it && it->kind == ME_ITEM_MODEL ) {
			Q_strncpyz( it->model, me.pickModel, sizeof( it->model ) );
			it->registered = qfalse;
			ME_Changed();
		}
	}
	y += rows * ME_ROW_H + 4;
	if ( me.selKind == ME_SEL_PROP || ( it && it->kind == ME_ITEM_PROP ) )
		ME_TextTail( x, y, w, "Pick a model, then Swap puts it in the prop's place", meDim );
	else
		ME_TextTail( x, y, w, me.pickModel[0] ? va( "Adds %s", ME_ShownName( me.pickModel ) ) : "Pick a model or a map (type map), then Add puts it at the crosshair", meDim );
}

static void ME_DrawLightsTab( float x, float y, float w ) {
	meItem_t *it = ME_DrawItemList( &y, x, w, ME_ITEM_LIGHT, "Add" );
	const float sw = ( w - 4.0f * ( ARRAY_LEN( meLightColors ) - 1 ) ) / ARRAY_LEN( meLightColors );

	if ( !it ) {
		ME_Text( x, y + 4, S_COLOR_GREY "Add puts a light at the crosshair", meWhite );
		ME_Text( x, y + 4 + ME_ROW_H, S_COLOR_GREY "Only dynamic lights can be added at runtime", meWhite );
		return;
	}
	ME_Num( x, y, w, "Reach", va( "%i", ME_Round( it->radius ) ), &it->radius, 25.0f, 8.0f, 2000.0f, 1.0f );
	y += ME_CTRL_H + ME_GAP;
	ME_Num( x, y, w, "Red", va( "%i", ME_Round( it->color[0] * 255 ) ), &it->color[0], 0.1f, 0.0f, 1.0f, 255.0f );
	y += ME_CTRL_H + ME_GAP;
	ME_Num( x, y, w, "Green", va( "%i", ME_Round( it->color[1] * 255 ) ), &it->color[1], 0.1f, 0.0f, 1.0f, 255.0f );
	y += ME_CTRL_H + ME_GAP;
	ME_Num( x, y, w, "Blue", va( "%i", ME_Round( it->color[2] * 255 ) ), &it->color[2], 0.1f, 0.0f, 1.0f, 255.0f );
	y += ME_CTRL_H + ME_GAP;
	// the colours most lights are
	for ( int i = 0; i < (int)ARRAY_LEN( meLightColors ); i++ ) {
		const float sx = x + i * ( sw + 4 );
		vec4_t c;

		VectorCopy( meLightColors[i], c );
		c[3] = 1.0f;
		ME_Box( sx, y, sw, ME_CTRL_H, ME_InRect( sx, y, sw, ME_CTRL_H ) ? meHoverBox : mePanelLight );
		ME_Fill( sx + 3, y + 3, sw - 6, ME_CTRL_H - 6, c );
		if ( ME_Clicked( sx, y, sw, ME_CTRL_H ) ) {
			VectorCopy( meLightColors[i], it->color );
			ME_Changed();
		}
	}
	y += ME_CTRL_H + ME_GAP;
	if ( ME_NumInt( x, y, w, "Style", it->style >= 0 ? va( "%i", it->style ) : "none", &it->style, 1, -1, MAX_LIGHT_STYLES - 1 ) )
		ME_Changed();
	y += ME_CTRL_H + ME_GAP;
	ME_Text( x, y, S_COLOR_GREY "With a style it flickers or pulses as that does;", meWhite );
	ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "set the style's pattern in Styles", meWhite );
}

static void ME_AddSound( const char *name, const char *source, void *ctx ) {
	char path[MAX_QPATH];
	const int len = strlen( name );

	if ( me.numSounds >= ME_MAX_SOUNDS || me.soundPoolUsed + len + 1 > ME_SOUND_POOL || len >= MAX_QPATH )
		return;
	// streamed, these can't loop
	if ( !Q_stricmpn( name, "sound/chars/", 12 ) )
		return;
	Q_strncpyz( path, name, sizeof( path ) );
	for ( char *c = path; *c; c++ ) {
		if ( *c == '\\' )
			*c = '/';
	}
	me.sounds[me.numSounds++] = strcpy( meSoundPool + me.soundPoolUsed, path );
	me.soundPoolUsed += len + 1;
}

static int QDECL ME_CompareSounds( const void *a, const void *b ) {
	return Q_stricmp( *(const char * const *)a, *(const char * const *)b );
}

// the music first, then the sounds, each found once
static void ME_IndexSounds( void ) {
	static const char *roots[] = { "music", "sound" };
	static const char *exts[] = { ".mp3", ".wav" };
	int count = 0;

	me.numSounds = me.soundPoolUsed = 0;
	for ( int r = 0; r < (int)ARRAY_LEN( roots ); r++ ) {
		const int from = me.numSounds;

		for ( int e = 0; e < (int)ARRAY_LEN( exts ); e++ )
			FS_ListFilesRecursiveFrom( roots[r], exts[e], ME_AddSound, NULL );
		qsort( me.sounds + from, me.numSounds - from, sizeof( me.sounds[0] ), ME_CompareSounds );
		// the same file in several pk3s
		count = from;
		for ( int i = from; i < me.numSounds; i++ ) {
			if ( count == from || Q_stricmp( me.sounds[i], me.sounds[count - 1] ) )
				me.sounds[count++] = me.sounds[i];
		}
		me.numSounds = count;
	}
	me.soundsIndexed = qtrue;
}

static void ME_DrawSoundsTab( float x, float y, float w ) {
	meItem_t *it = ME_DrawItemList( &y, x, w, ME_ITEM_SPEAKER, "Add" );
	const float half = ( w - 4 ) * 0.5f;
	static int matches[ME_MAX_SOUNDS];
	int numMatches = 0, clicked;
	const int rows = 10;

	if ( !it ) {
		ME_Text( x, y + 4, S_COLOR_GREY "A speaker at the crosshair, playing a sound", meWhite );
		ME_Text( x, y + 4 + ME_ROW_H, S_COLOR_GREY "or music round and round, as a target_speaker", meWhite );
		return;
	}
	if ( ME_Button( x, y, half, it->global ? "Heard everywhere" : "Heard near it", it->global, qtrue ) ) {
		it->global = (qboolean)!it->global;
		ME_Changed();
	}
	if ( ME_Button( x + half + 4, y, half, it->off ? "Stopped" : "Playing", (qboolean)!it->off, qtrue ) ) {
		it->off = (qboolean)!it->off;
		ME_Changed();
	}
	y += ME_CTRL_H + ME_GAP + 4;

	// the sound: typed, or picked from the ones that match what's typed
	ME_Text( x, y, va( "Sound%s", it->noise[0] && !ME_SpeakerSound( it ) ? S_COLOR_RED "  not found" : "" ), meDim );
	y += ME_ROW_H;
	ME_TextBox( x, y, w, ME_FIELD_SOUND, it->noise, "type to look for one, e.g. music/" );
	y += ME_CTRL_H + ME_GAP;
	if ( !me.soundsIndexed )
		ME_IndexSounds();
	for ( int i = 0; i < me.numSounds; i++ ) {
		if ( !it->noise[0] || Q_stristr( me.sounds[i], it->noise ) )
			matches[numMatches++] = i;
	}
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, numMatches, &me.soundScroll, &rowW );
	for ( int r = 0; r < rows && me.soundScroll + r < numMatches; r++ ) {
		const char *name = me.sounds[matches[me.soundScroll + r]];

		if ( !Q_stricmp( name, it->noise ) )
			ME_RowHighlight( x, y, rowW, r + me.soundScroll, me.soundScroll, rows );
		ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, name, meWhite );
	}
	if ( !numMatches )
		ME_Text( x + 4, y + 2, S_COLOR_GREY "None match", meWhite );
	if ( clicked >= 0 ) {
		Q_strncpyz( it->noise, me.sounds[matches[clicked]], sizeof( it->noise ) );
		it->sfxRegistered = qfalse;
		me.field = ME_FIELD_NONE;
		ME_Changed();
	}
	y += rows * ME_ROW_H + 6;
	ME_Text( x, y, va( S_COLOR_GREY "%i of %i: the music, then the sounds", numMatches, me.numSounds ), meWhite );
	ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "Shared, everyone with this client hears it", meWhite );
}

// a pattern as bars, dark to full, the letter now marked
static void ME_DrawPattern( float x, float y, float w, float h, const char *pattern ) {
	const int len = strlen( pattern ), now = len ? ( Q_max( 0, cl.serverTime ) / 50 ) % len : 0;
	const int shown = Q_min( len, (int)w );
	const float bw = shown ? w / shown : w;
	static vec4_t bar = { 0.75f, 0.75f, 0.4f, 0.9f }, lit = { 1.0f, 1.0f, 1.0f, 1.0f };

	ME_Box( x, y, w, h, mePanelLight );
	for ( int i = 0; i < shown; i++ ) {
		const float v = Com_Clamp( 0.0f, 1.0f, ( pattern[i] - 'a' ) / (float)( 'z' - 'a' ) );

		ME_Fill( x + i * bw, y + h - 1 - v * ( h - 2 ), Q_max( 1.0f, bw - 1.0f ), v * ( h - 2 ), i == now ? lit : bar );
	}
}

static void ME_FogEdited( meFog_t *f ) {
	f->override = qtrue;
	me.fogsDirty = qtrue;
	ME_Changed();
}

// a fog's thickness and colour; qtrue if either changed. Where the next row goes in *py
static qboolean ME_DrawFogLook( float x, float *py, float w, vec3_t color, float *depth ) {
	const float sw = ( w - 4.0f * ( ARRAY_LEN( meLightColors ) ) ) / ( ARRAY_LEN( meLightColors ) + 1 );
	static const char *thick[] = { "Thick", "Misty", "Thin", "Haze" };
	static const float thickDepth[] = { 256.0f, 1024.0f, 3072.0f, 8192.0f };
	const float quarter = ( w - 12 ) / 4.0f;
	qboolean changed = qfalse;
	float y = *py;

	// how deep it takes to see nothing through it: stepped by a fiftieth of it (Shift a tenth), typed as it is
	if ( ME_NumAt( depth, x, y, w, "Opaque at", *depth >= ME_FOG_NONE ? "none" : va( "%i", ME_Round( *depth ) ), depth,
		Q_max( 1.0f, *depth * ( ME_ShiftDown() ? 0.1f : 0.02f ) ), 16.0f, ME_FOG_NONE, 1.0f ) )
		changed = qtrue;
	y += ME_CTRL_H + ME_GAP;
	for ( int i = 0; i < 4; i++ ) {
		if ( ME_Button( x + i * ( quarter + 4 ), y, quarter, thick[i], (qboolean)( ME_Round( *depth ) == ME_Round( thickDepth[i] ) ), qtrue ) ) {
			*depth = thickDepth[i];
			changed = qtrue;
		}
	}
	y += ME_CTRL_H + ME_GAP + 4;
	{
		static const char *names[3] = { "Red", "Green", "Blue" };

		for ( int c = 0; c < 3; c++ ) {
			if ( ME_Num( x, y, w, names[c], va( "%i", ME_Round( color[c] * 255 ) ), &color[c], 0.05f, 0.0f, 1.0f, 255.0f ) )
				changed = qtrue;
			y += ME_CTRL_H + ME_GAP;
		}
	}
	// the colours most fogs are, and black
	for ( int i = 0; i <= (int)ARRAY_LEN( meLightColors ); i++ ) {
		const float sx = x + i * ( sw + 4 );
		vec4_t c = { 0.0f, 0.0f, 0.0f, 1.0f };

		if ( i < (int)ARRAY_LEN( meLightColors ) )
			VectorScale( meLightColors[i], 0.75f, c );
		ME_Box( sx, y, sw, ME_CTRL_H, ME_InRect( sx, y, sw, ME_CTRL_H ) ? meHoverBox : mePanelLight );
		ME_Fill( sx + 3, y + 3, sw - 6, ME_CTRL_H - 6, c );
		if ( ME_Clicked( sx, y, sw, ME_CTRL_H ) ) {
			VectorCopy( c, color );
			changed = qtrue;
		}
	}
	*py = y + ME_CTRL_H + ME_GAP + 4;
	return changed;
}

// the map's own fogs: its list, and the one chosen
static void ME_DrawMapFogs( float x, float y, float w ) {
	const int rows = 6;
	const float half = ( w - 4 ) * 0.5f;
	int clicked, selRow = -1;
	meFog_t *f;

	if ( me.numFogs <= 1 ) {
		ME_Text( x, y, S_COLOR_GREY "This map was built without fog; Added", meWhite );
		ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "volumes puts boxes of fog of our own", meWhite );
		return;
	}
	if ( me.selKind == ME_SEL_FOG && me.sel >= 1 && me.sel < me.numFogs )
		selRow = me.sel - 1;
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, me.numFogs - 1, &me.fogScroll, &rowW );
	if ( selRow >= 0 )
		ME_RowHighlight( x, y, rowW, selRow, me.fogScroll, rows );
	for ( int r = 0; r < rows && me.fogScroll + r < me.numFogs - 1; r++ ) {
		const int i = me.fogScroll + r + 1;
		const meFog_t *row = &me.fogs[i];
		const float ry = y + 1 + r * ME_ROW_H;
		const qboolean none = (qboolean)( row->override && row->depth >= ME_FOG_NONE );
		vec4_t c;
		vec3_t size;

		VectorCopy( row->override ? row->color : row->mapColor, c );
		c[3] = 1.0f;
		ME_Fill( x + 4, ry + 2, 8, ME_ROW_H - 4, c );
		VectorSubtract( row->maxs, row->mins, size );
		ME_TextClipped( x + 16, ry, rowW - 20, va( "%s%s" S_COLOR_GREY "  %s", row->override ? S_COLOR_YELLOW : "",
			i == me.globalFog ? "The whole map" : va( "Fog volume %i", i ),
			none ? "taken away" : i == me.globalFog ? va( "opaque at %i", ME_Round( row->override ? row->depth : row->mapDepth ) )
			: va( "%i x %i x %i", ME_Round( size[0] ), ME_Round( size[1] ), ME_Round( size[2] ) ) ), meWhite );
	}
	if ( clicked >= 0 )
		ME_Select( ME_SEL_FOG, clicked + 1 );
	y += rows * ME_ROW_H + 8;

	if ( me.selKind != ME_SEL_FOG || me.sel < 1 || me.sel >= me.numFogs ) {
		ME_Text( x, y, S_COLOR_GREY "Pick one to change its colour and how thick", meWhite );
		ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "it is, or to take it away", meWhite );
		return;
	}
	f = &me.fogs[me.sel];
	ME_TextClipped( x, y, w, me.sel == me.globalFog ? "The fog over the whole map" : va( "Fog volume %i", me.sel ), meWhite );
	y += ME_ROW_H + 2;
	if ( ME_Button( x, y, half, f->override ? "Ours: back to the map's" : "The map's", f->override, f->override ) ) {
		f->override = qfalse;
		VectorCopy( f->mapColor, f->color );
		f->depth = f->mapDepth;
		me.fogsDirty = qtrue;
		ME_Changed();
	}
	if ( ME_Button( x + half + 4, y, half, "No fog", (qboolean)( f->override && f->depth >= ME_FOG_NONE ), qtrue ) ) {
		f->depth = ME_FOG_NONE;
		ME_FogEdited( f );
	}
	y += ME_CTRL_H + ME_GAP;
	if ( me.sel != me.globalFog ) {
		if ( ME_Button( x, y, w, "Go to it", qfalse, qtrue ) ) {
			vec3_t center, size;

			VectorAdd( f->mins, f->maxs, center );
			VectorScale( center, 0.5f, center );
			VectorSubtract( f->maxs, f->mins, size );
			ME_GoTo( center, VectorLength( size ) * 0.5f );
		}
		y += ME_CTRL_H + ME_GAP;
	}
	y += 4;
	if ( ME_DrawFogLook( x, &y, w, f->color, &f->depth ) )
		ME_FogEdited( f );
	ME_Text( x, y, S_COLOR_GREY "Everyone with this client sees it once shared", meWhite );
}

// our own fog volumes: boxes of fog anywhere
static void ME_DrawAddedFogs( float x, float y, float w ) {
	meItem_t *it = ME_DrawItemList( &y, x, w, ME_ITEM_FOG, "Add" );

	if ( !it ) {
		ME_Text( x, y + 4, S_COLOR_GREY "Add puts a box of fog at the crosshair;", meWhite );
		ME_Text( x, y + 4 + ME_ROW_H, S_COLOR_GREY "what's in it is fogged, models too", meWhite );
		return;
	}
	y += 2;
	if ( ME_DrawFogLook( x, &y, w, it->color, &it->fogDepth ) )
		ME_Changed();
	{
		static const char *names[3] = { "Width", "Depth", "Tall" };

		for ( int a = 0; a < 3; a++ ) {
			ME_Num( x, y, w, names[a], va( "%i", ME_Round( it->size[a] * 2 ) ), &it->size[a], 16.0f, 4.0f, 16384.0f, 2.0f );
			y += ME_CTRL_H + ME_GAP;
		}
	}
}

/*
===============================================================================

Brushes: the tab, the handles on their faces, the faces picked

===============================================================================
*/

static const byte meFacePickColor[4]	= { 255, 90, 200, 255 };
static const byte meHandleColor[4]		= { 255, 210, 60, 255 };

static float ME_Snap( float v ) {
	const float g = ME_ShiftDown() || me.grid <= 0 ? 1.0f : (float)me.grid;

	return floorf( v / g + 0.5f ) * g;
}

static meItem_t *ME_SelectedBrush( void ) {
	meItem_t *it = ME_SelectedItem();

	return it && it->kind == ME_ITEM_BRUSH ? it : NULL;
}

// the faces picked are the chosen brush's
static void ME_CheckFacePick( void ) {
	if ( me.selKind != ME_SEL_ITEM || me.sel != me.bFacesOf ) {
		me.bFaces = 0;
		me.bFacesOf = me.selKind == ME_SEL_ITEM ? me.sel : -1;
	}
}

static int ME_NumFacesPicked( const meItem_t *it ) {
	int n = 0;

	for ( int f = 0; f < it->numFaces; f++ ) {
		if ( me.bFaces & ( 1ull << f ) )
			n++;
	}
	return n;
}

// a face the panel's changes go to: picked, or every one when none is
static qboolean ME_FaceEdited( const meItem_t *it, int f ) {
	return (qboolean)( !me.bFaces || ( me.bFaces & ( 1ull << f ) ) );
}

// the handle under the cursor, -1 none; *index: which of the brush's handles
static int ME_BrushHandleHover( int *index ) {
	vec3_t at[ME_MAX_BFACES], dirs[ME_MAX_BFACES];
	int ids[ME_MAX_BFACES], n, found = -1;
	float best = ME_GIZMO_PX + 2.0f;
	const meItem_t *it = ME_SelectedBrush();

	if ( !it || me.tab != ME_TAB_BRUSHES || me.showLayouts || me.bPage != 0 || me.flying || me.grabbing || me.cursorX >= ME_PANEL_X )
		return -1;
	n = ME_BrushHandles( it, at, dirs, ids );
	for ( int i = 0; i < n; i++ ) {
		float sx, sy, d;

		if ( !ME_ProjectAny( at[i], &sx, &sy ) )
			continue;
		d = sqrtf( Square( sx - me.cursorX ) + Square( sy - me.cursorY ) );
		if ( d < best ) {
			best = d;
			found = ids[i];
			if ( index )
				*index = i;
		}
	}
	return found;
}

// a press on a handle: dragged until let go
static qboolean ME_BrushHandlePress( void ) {
	vec3_t at[ME_MAX_BFACES], dirs[ME_MAX_BFACES];
	int ids[ME_MAX_BFACES], index = -1;
	meItem_t *it = ME_SelectedBrush();
	const int id = ME_BrushHandleHover( &index );

	if ( !it || id < 0 || index < 0 )
		return qfalse;
	ME_BrushHandles( it, at, dirs, ids );
	VectorCopy( at[index], me.bDragFrom );
	VectorCopy( dirs[index], me.bDragDir );
	if ( !ME_LineParam( me.bDragFrom, me.bDragDir, &me.bDragT0 ) )
		return qfalse;
	me.bDragItem = *it;
	me.bDrag = id;
	me.field = ME_FIELD_NONE;
	return qtrue;
}

// every frame a handle's dragged: the face pushed out or in, by the grid
static void ME_BrushHandleFrame( void ) {
	meItem_t *it = ME_SelectedBrush();
	float t;

	if ( me.bDrag < 0 )
		return;
	if ( !it || !me.held[A_MOUSE1] ) {
		me.bDrag = -1;
		ME_Changed();
		return;
	}
	if ( ME_LineParam( me.bDragFrom, me.bDragDir, &t ) )
		ME_BrushPush( it, &me.bDragItem, me.bDrag, ME_Snap( t - me.bDragT0 ) );
}

// a click on the world in the Brushes tab: the brush clicked chosen, on the Faces page its face
// picked (Shift adds or takes off); qfalse if it met none of them
static qboolean ME_BrushClick( const vec3_t dir ) {
	float best;
	int found = -1, foundFace = -1;
	trace_t tr;
	vec3_t end;

	VectorMA( me.camOrg, ME_TRACE_DIST, dir, end );
	CM_BoxTrace( &tr, me.camOrg, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	best = tr.fraction * ME_TRACE_DIST + 8.0f;
	for ( int i = 0; i < me.numItems; i++ ) {
		int face;
		float t;

		if ( me.items[i].kind != ME_ITEM_BRUSH )
			continue;
		t = ME_BrushRay( &me.items[i], me.camOrg, dir, &face );
		if ( t >= 0.0f && t < best ) {
			best = t;
			found = i;
			foundFace = face;
		}
	}
	if ( found < 0 )
		return qfalse;
	if ( !ME_IsSel( ME_SEL_ITEM, found ) )
		ME_Select( ME_SEL_ITEM, found );
	ME_CheckFacePick();
	if ( me.bPage == 1 && foundFace >= 0 ) {
		const unsigned long long bit = 1ull << foundFace;

		if ( ME_ShiftDown() )
			me.bFaces ^= bit;
		else
			me.bFaces = bit;
	}
	return qtrue;
}

// a brush's edges, and its picked faces' in their colour
static void ME_BrushLines( const meItem_t *it, const byte *color, qboolean picked ) {
	matrix3_t axis;

	AnglesToAxis( it->ang, axis );
	for ( int f = 0; f < it->numFaces; f++ ) {
		winding_t *w = ME_FacePoly( it, f );
		const qboolean isPicked = (qboolean)( picked && ( me.bFaces & ( 1ull << f ) ) );

		if ( !w )
			continue;
		for ( int v = 0; v < w->numpoints; v++ ) {
			vec3_t a, b;

			ME_BrushPoint( it, axis, w->p[v], a );
			ME_BrushPoint( it, axis, w->p[( v + 1 ) % w->numpoints], b );
			ME_LineFx( a, b, isPicked ? meFacePickColor : color, isPicked ? RF_DEPTHHACK : 0 );
		}
		FreeWinding( w );
	}
}

static void ME_BrushHandleLines( const meItem_t *it ) {
	vec3_t at[ME_MAX_BFACES], dirs[ME_MAX_BFACES];
	int ids[ME_MAX_BFACES], n, hoverIndex = -1;
	const int hover = me.bDrag >= 0 ? me.bDrag : ME_BrushHandleHover( &hoverIndex );

	n = ME_BrushHandles( it, at, dirs, ids );
	for ( int i = 0; i < n; i++ ) {
		const float size = Com_Clamp( 1.5f, 24.0f, Distance( at[i], me.camOrg ) * 0.012f );
		const byte *color = ids[i] == hover ? meSelColor : meHandleColor;
		vec3_t mins, maxs, tip;

		VectorSet( mins, at[i][0] - size, at[i][1] - size, at[i][2] - size );
		VectorSet( maxs, at[i][0] + size, at[i][1] + size, at[i][2] + size );
		for ( int k = 0; k < 4; k++ ) {
			vec3_t a, b;

			// a small box, drawn over what's in front of it
			VectorSet( a, k & 1 ? maxs[0] : mins[0], k & 2 ? maxs[1] : mins[1], mins[2] );
			VectorSet( b, a[0], a[1], maxs[2] );
			ME_LineFx( a, b, color, RF_DEPTHHACK );
		}
		VectorMA( at[i], size * 4.0f, dirs[i], tip );
		ME_LineFx( at[i], tip, color, RF_DEPTHHACK );
	}
}

static void ME_EditorBrushLines( void ) {
	const meItem_t *sel = ME_SelectedBrush();

	ME_CheckFacePick();
	for ( int i = 0; i < me.numItems; i++ ) {
		const meItem_t *it = &me.items[i];

		if ( it->kind != ME_ITEM_BRUSH )
			continue;
		if ( it == sel )
			ME_BrushLines( it, meSelColor, (qboolean)( me.tab == ME_TAB_BRUSHES ) );
		else if ( ME_IsHover( ME_SEL_ITEM, i ) )
			ME_BrushLines( it, meItemColor, qfalse );
	}
	if ( sel && me.tab == ME_TAB_BRUSHES && !me.showLayouts && me.bPage == 0 )
		ME_BrushHandleLines( sel );
}

// a map brush, chosen, made into one of ours: the map's hidden, ours in its place
static void ME_MakeEditable( void ) {
	const int b = me.candSeeds[0][1];
	meItem_t *it;

	if ( !ME_CandIsBrush() )
		return;
	if ( !re->ext.BrushModel ) {
		ME_Message( S_COLOR_YELLOW "Brushes need the release's renderers, OpenGL or Vulkan" );
		return;
	}
	if ( me.numItems + 2 > ME_MAX_ITEMS ) {
		ME_Message( S_COLOR_YELLOW "That's as many as there can be" );
		return;
	}
	ME_LiftProp( qtrue, qfalse );
	if ( !ME_SelectedItem() || ME_SelectedItem()->kind != ME_ITEM_PROP )
		return;
	it = ME_NewItem( ME_ITEM_BRUSH );
	if ( !it )
		return;
	if ( !ME_BrushFromMap( it, b ) ) {
		ME_DeleteSelected();
		ME_Message( S_COLOR_YELLOW "That brush couldn't be made into one of ours" );
		return;
	}
	me.numItems++;
	ME_Select( ME_SEL_ITEM, me.numItems - 1 );
	me.tab = ME_TAB_BRUSHES;
	me.bPage = 0;
	ME_Changed();
	ME_Message( "Editable: drag the handles on its faces; Delete puts the map's back" );
}

// the textures there are, to give the picked faces: typed, or picked from the ones that match
static void ME_DrawFaceTextures( float x, float *py, float w, meItem_t *it ) {
	static int matches[32768];
	const int total = CL_ShaderManager_ShaderCount(), rows = 6;
	int numMatches = 0, clicked;
	qboolean found = qfalse;
	float rowW, y = *py;

	for ( int i = 0; i < total; i++ ) {
		const char *name = CL_ShaderManager_ShaderName( i );

		if ( me.bTexSearch[0] && !Q_stricmp( name, me.bTexSearch ) )
			found = qtrue;
		if ( numMatches < (int)ARRAY_LEN( matches ) && ( me.bTexSearch[0] ? Q_stristr( name, me.bTexSearch ) != NULL : !Q_stricmpn( name, "textures/", 9 ) ) )
			matches[numMatches++] = i;
	}
	ME_TextBox( x, y, w, ME_FIELD_BTEXTURE, me.bTexSearch, "type to look for a texture, e.g. stone" );
	if ( me.bTexSearch[0] && !found )
		ME_Text( x + w - 4 - ME_TextWidth( "not found" ), y + 2, S_COLOR_RED "not found", meWhite );
	y += ME_CTRL_H + ME_GAP;
	clicked = ME_ListRows( x, y, w, rows, numMatches, &me.bTexScroll, &rowW );
	for ( int r = 0; r < rows && me.bTexScroll + r < numMatches; r++ ) {
		const char *name = CL_ShaderManager_ShaderName( matches[me.bTexScroll + r] );

		if ( !Q_stricmp( name, me.bTexSearch ) )
			ME_RowHighlight( x, y, rowW, r + me.bTexScroll, me.bTexScroll, rows );
		ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, name, meWhite );
	}
	if ( !numMatches )
		ME_Text( x + 4, y + 2, S_COLOR_GREY "None match", meWhite );
	if ( clicked >= 0 ) {
		const char *name = CL_ShaderManager_ShaderName( matches[clicked] );
		const int index = ME_BrushShaderIndex( name );

		Q_strncpyz( me.bTexSearch, name, sizeof( me.bTexSearch ) );
		Q_strncpyz( me.bLastTex, name, sizeof( me.bLastTex ) );
		me.field = ME_FIELD_NONE;
		for ( int f = 0; f < it->numFaces; f++ ) {
			if ( ME_FaceEdited( it, f ) )
				it->faces[f].shader = (byte)index;
		}
		ME_Changed();
	}
	y += rows * ME_ROW_H + 4;
	*py = y;
}

// a face's texture setting, shown as the first edited face has it, given to all the edited ones
static void ME_FaceTexNum( float x, float y, float w, meItem_t *it, int k, const char *label, float step, float min, float max ) {
	int first = -1;
	float v;

	for ( int f = 0; f < it->numFaces && first < 0; f++ ) {
		if ( ME_FaceEdited( it, f ) )
			first = f;
	}
	if ( first < 0 )
		return;
	v = it->faces[first].tex[k];
	if ( ME_NumAt( &it->faces[first].tex[k], x, y, w, label, k < 2 ? va( "%.3g", v ) : va( "%i", ME_Round( v ) ), &v, step, min, max, 1.0f ) ) {
		for ( int f = 0; f < it->numFaces; f++ ) {
			if ( ME_FaceEdited( it, f ) )
				it->faces[f].tex[k] = v;
		}
		ME_Changed();
	}
}

static void ME_DrawBrushesTab( float x, float y, float w ) {
	const float quarter = ( w - 12 ) / 4.0f, half = ( w - 4 ) * 0.5f;
	meItem_t *it;

	if ( !re->ext.BrushModel ) {
		ME_Text( x, y, S_COLOR_GREY "Brushes need the release's renderers,", meWhite );
		ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "OpenGL or Vulkan", meWhite );
		return;
	}
	// the shape Add makes
	for ( int i = 0; i < ME_SHAPE_CUSTOM; i++ ) {
		if ( ME_Button( x + i * ( quarter + 4 ), y, quarter, meShapeNames[i], (qboolean)( me.bAddShape == i ), qtrue ) )
			me.bAddShape = i;
	}
	y += ME_CTRL_H + ME_GAP;
	it = ME_DrawItemList( &y, x, w, ME_ITEM_BRUSH, "Add" );
	ME_CheckFacePick();
	if ( !it ) {
		ME_Text( x, y + 4, S_COLOR_GREY "Pick a shape, then Add puts it at the crosshair", meWhite );
		ME_Text( x, y + 4 + ME_ROW_H, S_COLOR_GREY "with the texture it's on. A map brush clicked", meWhite );
		ME_Text( x, y + 4 + ME_ROW_H * 2, S_COLOR_GREY "in Models can be made editable too", meWhite );
		return;
	}
	if ( ME_Button( x, y, half, "Shape", (qboolean)( me.bPage == 0 ), qtrue ) )
		me.bPage = 0;
	if ( ME_Button( x + half + 4, y, half, me.bFaces ? va( "Faces (%i picked)", ME_NumFacesPicked( it ) ) : "Faces", (qboolean)( me.bPage == 1 ), qtrue ) )
		me.bPage = 1;
	y += ME_CTRL_H + ME_GAP + 2;

	if ( me.bPage == 0 ) {
		const float fifth = ( w - 34 - 16 ) / 4.0f;
		static const int grids[4] = { 8, 16, 32, 0 };

		if ( it->bShape == ME_SHAPE_CUSTOM ) {
			ME_TextClipped( x, y, w, va( "%s" S_COLOR_GREY "  %i faces: drag the handles on them", it->bFrom >= 0 ? "From the map" : "Map brush",
				it->numFaces ), meWhite );
			y += ME_ROW_H + 4;
		} else {
			static const char *names[3] = { "Width", "Depth", "Tall" };
			qboolean changed = qfalse;

			for ( int a = 0; a < 3; a++ ) {
				if ( ME_Num( x, y, w, names[a], va( "%i", ME_Round( it->size[a] ) ), &it->size[a], (float)Q_max( 1, me.grid ), 1.0f, 8192.0f, 1.0f ) )
					changed = qtrue;
				y += ME_CTRL_H + ME_GAP;
			}
			if ( it->bShape == ME_SHAPE_CYLINDER || it->bShape == ME_SHAPE_STAIRS ) {
				const qboolean cyl = (qboolean)( it->bShape == ME_SHAPE_CYLINDER );

				if ( ME_NumInt( x, y, w, cyl ? "Sides" : "Steps", va( "%i", it->bSides ), &it->bSides, 1, cyl ? 3 : 2, cyl ? ME_MAX_SIDES : ME_MAX_STEPS ) ) {
					changed = qtrue;
					ME_Changed();
				}
				y += ME_CTRL_H + ME_GAP;
			}
			if ( changed )
				ME_MakeShape( it );
		}
		ME_NumAngle( x, y, w, "Yaw", &it->ang[YAW], qfalse );
		y += ME_CTRL_H + ME_GAP;
		ME_NumAngle( x, y, w, "Pitch", &it->ang[PITCH], qtrue );
		y += ME_CTRL_H + ME_GAP;
		ME_NumAngle( x, y, w, "Roll", &it->ang[ROLL], qtrue );
		y += ME_CTRL_H + ME_GAP + 2;
		// the grid moves and sizes snap to (Shift: a unit)
		ME_Text( x, y + 2, "Grid", meDim );
		for ( int i = 0; i < 4; i++ ) {
			if ( ME_Button( x + 34 + i * ( fifth + 4 ), y, fifth, grids[i] ? va( "%i", grids[i] ) : "Off", (qboolean)( me.grid == grids[i] ), qtrue ) )
				me.grid = grids[i];
		}
		y += ME_CTRL_H + ME_GAP;
		ME_TextClipped( x, y, w, S_COLOR_GREY "Drag the yellow handles to size it; Shift: by a unit", meWhite );
	} else {
		const int picked = ME_NumFacesPicked( it );
		int first = -1;

		for ( int f = 0; f < it->numFaces && first < 0; f++ ) {
			if ( ME_FaceEdited( it, f ) )
				first = f;
		}
		ME_TextClipped( x, y, w, picked ? va( "%i of %i faces" S_COLOR_GREY "  %s", picked, it->numFaces, first >= 0 ? ME_BrushShaderName( it->faces[first].shader ) : "" )
			: va( "All %i faces" S_COLOR_GREY "  click faces to pick; Shift adds", it->numFaces ), meWhite );
		y += ME_ROW_H + 2;
		if ( ME_Button( x, y, half, "Pick all", qfalse, qtrue ) )
			me.bFaces = it->numFaces >= 64 ? ~0ull : ( ( 1ull << it->numFaces ) - 1 );
		if ( ME_Button( x + half + 4, y, half, "Pick none", qfalse, (qboolean)( me.bFaces != 0 ) ) )
			me.bFaces = 0;
		y += ME_CTRL_H + ME_GAP + 2;
		ME_DrawFaceTextures( x, &y, w, it );
		ME_FaceTexNum( x, y, half, it, 0, "Scale X", 0.05f, 0.01f, 16.0f );
		ME_FaceTexNum( x + half + 4, y, half, it, 1, "Scale Y", 0.05f, 0.01f, 16.0f );
		y += ME_CTRL_H + ME_GAP;
		ME_FaceTexNum( x, y, half, it, 2, "Shift X", 8.0f, -4096.0f, 4096.0f );
		ME_FaceTexNum( x + half + 4, y, half, it, 3, "Shift Y", 8.0f, -4096.0f, 4096.0f );
		y += ME_CTRL_H + ME_GAP;
		ME_FaceTexNum( x, y, w, it, 4, "Rotate", 15.0f, -360.0f, 360.0f );
		y += ME_CTRL_H + ME_GAP;
	}
}

static void ME_DrawTexturesTab( float x, float y, float w ) {
	static const char *modes[3] = { "Surface", "Joined", "All of it" };
	static int matches[32768];
	const float third = ( w - 8 ) / 3.0f, half = ( w - 4 ) * 0.5f;
	const int total = CL_ShaderManager_ShaderCount(), rows = 3;
	int numMatches = 0, clicked, firstPicked = -1, pickedGiven = 0, counts[ME_MAX_TEXNAMES] = { 0 };
	qboolean found = qfalse, growFound = qfalse;
	float rowW;

	if ( !re->ext.SetWorldShaders ) {
		ME_Text( x, y, S_COLOR_GREY "Textures can be changed with the release's", meWhite );
		ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "renderers, OpenGL or Vulkan", meWhite );
		return;
	}
	if ( !me.surfTex ) {
		ME_Text( x, y, S_COLOR_GREY "The map's surfaces couldn't be read", meWhite );
		return;
	}
	for ( int i = 0; i < me.numTexSurfs; i++ ) {
		if ( me.texPicked[i] ) {
			if ( firstPicked < 0 )
				firstPicked = i;
			if ( me.surfTex[i] )
				pickedGiven++;
		}
		if ( me.surfTex[i] > 0 && me.surfTex[i] <= me.numTexNames )
			counts[me.surfTex[i] - 1]++;
	}

	// what a click on the map picks
	ME_Text( x, y, "A click on the map picks", meDim );
	y += ME_ROW_H;
	for ( int i = 0; i < 3; i++ ) {
		if ( ME_Button( x + i * ( third + 4 ), y, third, modes[i], (qboolean)( me.texMode == i ), qtrue ) )
			me.texMode = i;
	}
	y += ME_CTRL_H + ME_GAP;
	ME_TextClipped( x, y, w, me.texMode == 0 ? S_COLOR_GREY "the surface clicked" : me.texMode == 1 ? S_COLOR_GREY "it and the ones of its texture joined to it"
		: S_COLOR_GREY "every surface of its texture in the map", meWhite );
	y += ME_ROW_H + 2;
	if ( firstPicked >= 0 )
		ME_TextClipped( x, y, w, va( "%i picked" S_COLOR_GREY "  %s", me.numTexPicked, me.bspShaders[me.surfShader[firstPicked]] ), meWhite );
	else
		ME_TextClipped( x, y, w, S_COLOR_GREY "Click a surface; Shift+click adds or takes off", meWhite );
	y += ME_ROW_H + 2;
	if ( ME_Button( x, y, half, "Pick none", qfalse, (qboolean)( me.numTexPicked > 0 ) ) )
		ME_TexPickNone();
	if ( ME_Button( x + half + 4, y, half, "Put back", qfalse, (qboolean)( pickedGiven > 0 ) ) )
		ME_TexSet( NULL );
	y += ME_CTRL_H + ME_GAP + 4;

	// the texture to give them, or the sprite to grow on them: typed, or picked from the ones
	// that match
	if ( ME_Button( x, y, half, "Texture", (qboolean)( me.texPage == 0 ), qtrue ) && me.texPage != 0 ) {
		me.texPage = 0;
		me.texScroll = 0;
		me.field = ME_FIELD_NONE;
	}
	if ( ME_Button( x + half + 4, y, half, me.texGrow[0] ? "Grows on it: on" : "Grows on it", (qboolean)( me.texPage == 1 ), qtrue ) && me.texPage != 1 ) {
		me.texPage = 1;
		me.texScroll = 0;
		me.field = ME_FIELD_NONE;
	}
	y += ME_CTRL_H + ME_GAP;
	{
		char *field = me.texPage ? me.texGrow : me.texSearch;

		for ( int i = 0; i < total; i++ ) {
			const char *name = CL_ShaderManager_ShaderName( i );

			if ( me.texSearch[0] && !Q_stricmp( name, me.texSearch ) )
				found = qtrue;
			if ( me.texGrow[0] && !Q_stricmp( name, me.texGrow ) )
				growFound = qtrue;
			if ( numMatches < (int)ARRAY_LEN( matches ) && ( field[0] ? Q_stristr( name, field ) != NULL
				: me.texPage ? Q_stristr( name, "sprite" ) != NULL : !Q_stricmpn( name, "textures/", 9 ) ) )
				matches[numMatches++] = i;
		}
		ME_TextBox( x, y, w, me.texPage ? ME_FIELD_GROW : ME_FIELD_TEXTURE, field, me.texPage ? "a sprite image to grow; empty: none"
			: me.texGrow[0] ? "the ground; empty: their own" : "type to look for one, e.g. snow" );
		if ( field[0] && !( me.texPage ? growFound : found ) )
			ME_Text( x + w - 4 - ME_TextWidth( "not found" ), y + 2, S_COLOR_RED "not found", meWhite );
		y += ME_CTRL_H + ME_GAP;
		clicked = ME_ListRows( x, y, w, ME_TEX_ROWS, numMatches, &me.texScroll, &rowW );
		for ( int r = 0; r < ME_TEX_ROWS && me.texScroll + r < numMatches; r++ ) {
			const char *name = CL_ShaderManager_ShaderName( matches[me.texScroll + r] );
			const qboolean grows = CL_ShaderManager_Grows( name );

			if ( !Q_stricmp( name, field ) )
				ME_RowHighlight( x, y, rowW, r + me.texScroll, me.texScroll, ME_TEX_ROWS );
			// one that grows grass and such says so
			ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 8 - ( grows ? ME_TextWidth( "grows" ) + 4 : 0 ), name, meWhite );
			if ( grows )
				ME_Text( x + rowW - 4 - ME_TextWidth( "grows" ), y + 1 + r * ME_ROW_H, S_COLOR_GREEN "grows", meWhite );
		}
		if ( !numMatches )
			ME_Text( x + 4, y + 2, S_COLOR_GREY "None match", meWhite );
		if ( clicked >= 0 ) {
			Q_strncpyz( field, CL_ShaderManager_ShaderName( matches[clicked] ), MAX_QPATH );
			me.field = ME_FIELD_NONE;
			if ( me.texPage )
				growFound = qtrue;
			else
				found = qtrue;
		}
		// shown on the picked as it's looked at: the row under the mouse, else the ones chosen
		{
			const char *hover = "", *ground, *sprite;
			char want[ME_TEX_NAME_LEN];

			for ( int r = 0; r < ME_TEX_ROWS && me.texScroll + r < numMatches; r++ ) {
				if ( ME_InRect( x, y + 1 + r * ME_ROW_H, rowW, ME_ROW_H ) )
					hover = CL_ShaderManager_ShaderName( matches[me.texScroll + r] );
			}
			ground = !me.texPage && hover[0] ? hover : found ? me.texSearch : "";
			sprite = me.texPage && hover[0] ? hover : growFound ? me.texGrow : "";
			Q_strncpyz( want, !me.numTexPicked ? "" : sprite[0] ? ME_GrowName( ground, sprite ) : ground, sizeof( want ) );
			if ( Q_stricmp( want, me.texPreview ) ) {
				Q_strncpyz( me.texPreview, want, sizeof( me.texPreview ) );
				me.texDirty = qtrue;
			}
		}
		y += ME_TEX_ROWS * ME_ROW_H + 4;
	}

	// the sprites' size and how far apart, as surfaceSprites has them
	{
		static const char *labels[3] = { "Width", "Height", "Apart" };
		int *values[3] = { &me.growWidth, &me.growHeight, &me.growSpacing };

		for ( int k = 0; k < 3; k++ ) {
			const float cx = x + k * ( third + 4 );
			const char *value = va( "%i", *values[k] );
			const qboolean on = (qboolean)( me.texGrow[0] != '\0' );

			ME_Text( cx, y + 2, labels[k], on ? meDim : meBorder );
			if ( !on ) {
				ME_Text( cx + third - 23 - ME_TextWidth( value ) * 0.5f, y + 2, value, meBorder );
			} else {
				float v = (float)*values[k];
				wgMouse_t m;

				ME_CtlMouse( &m );
				if ( WG_NumberAt( values[k], ME_CtlStyle(), &m, cx + third - 46, y, 46, ME_CTRL_H, &v, ME_Step( 4.0f ), 4.0f, 256.0f, 1.0f, value ) ) {
					*values[k] = Com_Clampi( 4, 256, (int)floorf( v + 0.5f ) );
					me.texDirty = qtrue;
				}
			}
		}
		y += ME_CTRL_H + ME_GAP;
	}
	ME_TextClipped( x, y, w, me.texPreview[0] ? va( S_COLOR_CYAN "Showing: " S_COLOR_WHITE "%s", ME_TexLabel( me.texPreview ) )
		: me.numTexPicked ? S_COLOR_GREY "Point at one in the list to see it on the picked" : S_COLOR_GREY "Pick surfaces to try textures on them", meWhite );
	y += ME_ROW_H + 2;
	{
		const char *keep = growFound ? ME_GrowName( found ? me.texSearch : "", me.texGrow ) : found ? me.texSearch : "";
		char kept[ME_TEX_NAME_LEN];

		Q_strncpyz( kept, keep, sizeof( kept ) );
		if ( ME_Button( x, y, w, me.numTexPicked ? va( "Keep it on the %i picked", me.numTexPicked ) : "Keep it on the picked", qfalse,
			(qboolean)( me.numTexPicked > 0 && kept[0] ) ) )
			ME_TexSet( kept );
	}
	y += ME_CTRL_H + ME_GAP + 6;

	// the textures given, each picking its surfaces again
	ME_Text( x, y, va( "Given (%i)", me.numTexNames ), meDim );
	y += ME_ROW_H;
	clicked = ME_ListRows( x, y, w, rows, me.numTexNames, &me.texSwapScroll, &rowW );
	for ( int r = 0; r < rows && me.texSwapScroll + r < me.numTexNames; r++ ) {
		const int n = me.texSwapScroll + r;
		const char *count = va( "%i", counts[n] );

		ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 12 - ME_TextWidth( count ), ME_TexLabel( me.texNames[n] ), meWhite );
		ME_Text( x + rowW - 4 - ME_TextWidth( count ), y + 1 + r * ME_ROW_H, count, meDim );
	}
	if ( !me.numTexNames )
		ME_Text( x + 4, y + 2, S_COLOR_GREY "None yet", meWhite );
	if ( clicked >= 0 ) {
		for ( int i = 0; i < me.numTexSurfs; i++ )
			me.texPicked[i] = (byte)( me.surfTex[i] == clicked + 1 );
		ME_TexCountPicked();
		// what it was made of, back in the fields
		{
			char ground[MAX_QPATH], sprite[MAX_QPATH];
			int gw, gh, gs;

			if ( ME_GrowParts( me.texNames[clicked], ground, sprite, &gw, &gh, &gs ) ) {
				Q_strncpyz( me.texSearch, ground, sizeof( me.texSearch ) );
				Q_strncpyz( me.texGrow, sprite, sizeof( me.texGrow ) );
				me.growWidth = gw;
				me.growHeight = gh;
				me.growSpacing = gs;
			} else {
				Q_strncpyz( me.texSearch, me.texNames[clicked], sizeof( me.texSearch ) );
				me.texGrow[0] = '\0';
			}
		}
	}
	y += rows * ME_ROW_H + 6;
	ME_Text( x, y, S_COLOR_GREY "Click one to pick its surfaces again; kept", meWhite );
	ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "ones are saved and shared with the layout", meWhite );
}

static const char *ME_WeatherAt( int i, void *ctx ) {
	return i >= 0 && i < ME_NUM_WEATHERS ? meWeathers[i].name : "";
}

// our weather: boxes of rain, snow, sand or fog, each falling as set
static void ME_DrawWeatherTab( float x, float y, float w ) {
	const float half = ( w - 4 ) * 0.5f, row = ME_CTRL_H + ME_GAP;
	meItem_t *it = ME_DrawItemList( &y, x, w, ME_ITEM_WEATHER, "Add" );

	if ( !re || !re->WorldEffectCommand ) {
		ME_Text( x, y + 4, S_COLOR_GREY "This renderer has no weather", meWhite );
		return;
	}
	if ( !it ) {
		ME_Text( x, y + 4, S_COLOR_GREY "Add puts a box of rain at the crosshair:", meWhite );
		ME_Text( x, y + 4 + ME_ROW_H, S_COLOR_GREY "it falls in the box only, as set below", meWhite );
		return;
	}
	y += 2;
	// its kind, and the way that kind falls by itself
	{
		int type = it->wType;
		wgMouse_t m;

		ME_Text( x, y + 2, "Kind", meDim );
		ME_CtlMouse( &m );
		if ( WG_Choice( ME_CtlStyle(), &m, x + 62, y, half - 62 + half * 0.4f, ME_CTRL_H, &type, ME_NUM_WEATHERS, ME_WeatherAt, NULL, qtrue )
			&& type != it->wType ) {
			ME_WeatherDefaults( it, type );
			ME_Changed();
		}
		if ( ME_Button( x + half + 4 + half * 0.4f, y, half * 0.6f, "As it falls", qfalse, qtrue ) ) {
			ME_WeatherDefaults( it, it->wType );
			ME_Changed();
		}
	}
	y += row;
	if ( ME_NumInt( x, y, half, "Count", va( "%i", it->wCount ), &it->wCount, 50, 1, ME_WEATHER_MAX ) )
		ME_Changed();
	ME_Num( x + half + 4, y, half, "Falls", va( "%i", ME_Round( it->wGravity ) ), &it->wGravity, 50.0f, -8000.0f, 8000.0f, 1.0f );
	y += row;
	ME_Num( x, y, half, "Width", va( "%g", it->wWidth ), &it->wWidth, 0.5f, 0.1f, 512.0f, 1.0f );
	ME_Num( x + half + 4, y, half, "Height", va( "%g", it->wHeight ), &it->wHeight, 1.0f, 0.1f, 512.0f, 1.0f );
	y += row;
	ME_Num( x, y, half, "Fade", va( "%g", it->wFade ), &it->wFade, 1.0f, 0.01f, 100.0f, 1.0f );
	ME_Num( x + half + 4, y, half, "Alpha", va( "%i", ME_Round( it->wAlpha * 255 ) ), &it->wAlpha, 0.05f, 0.0f, 1.0f, 255.0f );
	y += row;
	ME_Num( x, y, half, "Red", va( "%i", ME_Round( it->color[0] * 255 ) ), &it->color[0], 0.05f, 0.0f, 1.0f, 255.0f );
	ME_Num( x + half + 4, y, half, "Green", va( "%i", ME_Round( it->color[1] * 255 ) ), &it->color[1], 0.05f, 0.0f, 1.0f, 255.0f );
	y += row;
	ME_Num( x, y, half, "Blue", va( "%i", ME_Round( it->color[2] * 255 ) ), &it->color[2], 0.05f, 0.0f, 1.0f, 255.0f );
	if ( ME_Button( x + half + 4, y, half, it->wBlend ? "Glowing (adds)" : "Solid (blends)", qfalse, qtrue ) ) {
		it->wBlend = !it->wBlend;
		ME_Changed();
	}
	y += row;
	ME_Num( x, y, half, "Wind X", va( "%i", ME_Round( it->wWind[0] ) ), &it->wWind[0], 50.0f, -5000.0f, 5000.0f, 1.0f );
	ME_Num( x + half + 4, y, half, "Wind Y", va( "%i", ME_Round( it->wWind[1] ) ), &it->wWind[1], 50.0f, -5000.0f, 5000.0f, 1.0f );
	y += row;
	ME_Num( x, y, half, "Wind Z", va( "%i", ME_Round( it->wWind[2] ) ), &it->wWind[2], 50.0f, -5000.0f, 5000.0f, 1.0f );
	if ( ME_Button( x + half + 4, y, half, it->wOutside ? "Map's outdoors only" : "The whole box", it->wOutside, qtrue ) ) {
		it->wOutside = (qboolean)!it->wOutside;
		ME_Changed();
	}
	y += row;
	{
		static const char *names[3] = { "Width", "Depth", "Tall" };
		const float third = ( w - 8 ) / 3.0f;

		for ( int a = 0; a < 3; a++ )
			ME_Num( x + a * ( third + 4 ), y, third, names[a], va( "%i", ME_Round( it->size[a] * 2 ) ), &it->size[a], 32.0f, 8.0f, 32768.0f, 2.0f );
	}
	y += row + 2;
	ME_Text( x, y, S_COLOR_GREY "Falls where you are near it; everyone with this client sees it once shared", meWhite );
}

static void ME_DrawFogTab( float x, float y, float w ) {
	const float half = ( w - 4 ) * 0.5f;
	const meItem_t *sel = ME_SelectedItem();
	int added = 0;

	if ( !re->ext.GetFogs || !re->ext.SetFog ) {
		ME_Text( x, y, S_COLOR_GREY "Fog can be changed with the vanilla renderer", meWhite );
		return;
	}
	// what's chosen picks which
	if ( sel && sel->kind == ME_ITEM_FOG )
		me.fogAdded = qtrue;
	else if ( me.selKind == ME_SEL_FOG )
		me.fogAdded = qfalse;
	for ( int i = 0; i < me.numItems; i++ ) {
		if ( me.items[i].kind == ME_ITEM_FOG )
			added++;
	}
	// the other page: what's chosen on this one is let go, its changes kept, or it would pull
	// the tab straight back
	if ( ME_Button( x, y, half, va( "The map's (%i)", Q_max( 0, me.numFogs - 1 ) ), (qboolean)!me.fogAdded, qtrue ) && me.fogAdded ) {
		me.fogAdded = qfalse;
		if ( sel && sel->kind == ME_ITEM_FOG )
			ME_Select( ME_SEL_NONE, -1 );
	}
	if ( ME_Button( x + half + 4, y, half, va( "Added volumes (%i)", added ), me.fogAdded, qtrue ) && !me.fogAdded ) {
		me.fogAdded = qtrue;
		if ( me.selKind == ME_SEL_FOG )
			ME_Select( ME_SEL_NONE, -1 );
	}
	y += ME_CTRL_H + ME_GAP + 4;
	if ( me.fogAdded )
		ME_DrawAddedFogs( x, y, w );
	else
		ME_DrawMapFogs( x, y, w );
}

static void ME_DrawStylesTab( float x, float y, float w ) {
	const int rows = 8;
	const float half = ( w - 4 ) * 0.5f, quarter = ( w - 12 ) / 4.0f;
	static int matches[MAX_LIGHT_STYLES];
	int numMatches = 0, clicked, selRow = -1;
	meStyle_t *s;

	if ( ME_Button( x, y, w, me.allStyles ? "Showing all 64" : "Showing the map's", me.allStyles, qtrue ) )
		me.allStyles = (qboolean)!me.allStyles;
	y += ME_CTRL_H + ME_GAP;
	// 0, the whole map's light, first and always
	for ( int i = 0; i < MAX_LIGHT_STYLES; i++ ) {
		if ( !i || me.allStyles || me.styles[i].surfaces || me.styles[i].override ) {
			if ( ME_IsSel( ME_SEL_STYLE, i ) )
				selRow = numMatches;
			matches[numMatches++] = i;
		}
	}
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, numMatches, &me.styleScroll, &rowW );
	if ( selRow >= 0 )
		ME_RowHighlight( x, y, rowW, selRow, me.styleScroll, rows );
	for ( int r = 0; r < rows && me.styleScroll + r < numMatches; r++ ) {
		const int i = matches[me.styleScroll + r];
		const meStyle_t *row = &me.styles[i];
		const char *pattern = row->override ? row->pattern : ME_ServerPattern( i );

		ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, va( "%s%i  " S_COLOR_GREY "%s  %s%s", row->override ? S_COLOR_YELLOW : S_COLOR_WHITE, i,
			i ? va( "%i surfaces", row->surfaces ) : "the whole map", row->override ? S_COLOR_YELLOW : S_COLOR_WHITE,
			pattern[0] ? pattern : "steady" ), meWhite );
	}
	if ( clicked >= 0 )
		ME_Select( ME_SEL_STYLE, matches[clicked] );
	y += rows * ME_ROW_H + 6;

	if ( me.selKind != ME_SEL_STYLE || me.sel < 0 || me.sel >= MAX_LIGHT_STYLES ) {
		ME_Text( x, y, S_COLOR_GREY "0 is the whole map's light; the others the", meWhite );
		ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "switchable lights it was built with, and", meWhite );
		ME_Text( x, y + ME_ROW_H * 2, S_COLOR_GREY "our lights set to follow them", meWhite );
		return;
	}
	s = &me.styles[me.sel];
	ME_TextClipped( x, y, w, va( "Style %i%s" S_COLOR_GREY "   the server's: %s", me.sel, me.sel ? "" : ", the whole map",
		ME_ServerPattern( me.sel )[0] ? ME_ServerPattern( me.sel ) : "steady" ), meWhite );
	y += ME_ROW_H + 2;
	// as the server has it, or ours: changing anything makes it ours
	if ( ME_Button( x, y, half, s->override ? "Ours: back to server's" : "The server's", s->override, s->override ) ) {
		s->override = qfalse;
		ME_Select( ME_SEL_STYLE, me.sel );
		ME_Changed();
	}
	if ( ME_Button( x + half + 4, y, half, "Blink it", (qboolean)( me.flashStyle == me.sel && cls.realtime < me.flashUntil ), qtrue ) ) {
		me.flashStyle = me.sel;
		me.flashUntil = cls.realtime + ME_FLASH_MS;
	}
	y += ME_CTRL_H + ME_GAP;
	if ( me.sel ) {
		if ( ME_Button( x, y, w, "Go to its lights", qfalse, (qboolean)( s->surfaces > 0 ) ) ) {
			vec3_t center, size;

			VectorAdd( s->mins, s->maxs, center );
			VectorScale( center, 0.5f, center );
			VectorSubtract( s->maxs, s->mins, size );
			ME_GoTo( center, VectorLength( size ) * 0.5f );
		}
		y += ME_CTRL_H + ME_GAP;
	}
	y += 2;

	// its pattern, typed or picked, and how it goes
	ME_TextBox( x, y, w, ME_FIELD_PATTERN, s->pattern, "letters a (dark) to z (full)" );
	y += ME_CTRL_H + ME_GAP;
	ME_DrawPattern( x, y, w, 14, s->pattern[0] ? s->pattern : "z" );
	y += 14 + ME_GAP;
	for ( int i = 0; i < (int)ARRAY_LEN( meStylePresets ); i++ ) {
		const float bx = x + ( i % 4 ) * ( quarter + 4 ), by = y + ( i / 4 ) * ( ME_CTRL_H + ME_GAP );

		if ( ME_Button( bx, by, quarter, meStylePresets[i].name, (qboolean)!strcmp( s->pattern, meStylePresets[i].pattern ), qtrue ) ) {
			Q_strncpyz( s->pattern, meStylePresets[i].pattern, sizeof( s->pattern ) );
			s->override = qtrue;
			ME_Changed();
		}
	}
	y += ( ME_CTRL_H + ME_GAP ) * 2 + 2;

	// a colour and pattern at once
	ME_Text( x, y, "Looks", meDim );
	y += ME_ROW_H;
	for ( int i = 0; i < (int)ARRAY_LEN( meStyleLooks ); i++ ) {
		const meStyleLook_t *l = &meStyleLooks[i];
		const float bx = x + ( i % 4 ) * ( quarter + 4 ), by = y + ( i / 4 ) * ( ME_CTRL_H + ME_GAP );
		const qboolean on = (qboolean)( s->override && VectorCompare( s->color, l->color ) && !strcmp( s->pattern, l->pattern ) );

		if ( ME_Button( bx, by, quarter, l->name, on, qtrue ) ) {
			VectorCopy( l->color, s->color );
			Q_strncpyz( s->pattern, l->pattern, sizeof( s->pattern ) );
			s->override = qtrue;
			ME_Changed();
		}
	}
	y += ( ME_CTRL_H + ME_GAP ) * 2 + 2;
	{
		static const char *names[3] = { "Red", "Green", "Blue" };

		for ( int c = 0; c < 3; c++ ) {
			if ( ME_Num( x, y, w, names[c], va( "%i%%", ME_Round( s->color[c] * 100 ) ), &s->color[c], 0.05f, 0.0f, 1.0f, 100.0f ) )
				s->override = qtrue;
			y += ME_CTRL_H + ME_GAP;
		}
	}
	if ( !me.sel )
		ME_TextClipped( x, y, w, S_COLOR_GREY "The whole world follows it", meWhite );
}

// where a point is on the screen, anywhere on it or off it; qfalse behind the camera
static qboolean ME_ProjectAny( const vec3_t point, float *x, float *y ) {
	vec3_t d;
	float forward;

	if ( !me.haveView )
		return qfalse;
	VectorSubtract( point, me.viewOrg, d );
	forward = DotProduct( d, me.viewAxis[0] );
	if ( forward < 4.0f )
		return qfalse;
	*x = SCREEN_WIDTH * 0.5f * ( 1.0f - DotProduct( d, me.viewAxis[1] ) / forward / tanf( DEG2RAD( me.viewFovX * 0.5f ) ) );
	*y = SCREEN_HEIGHT * 0.5f * ( 1.0f - DotProduct( d, me.viewAxis[2] ) / forward / tanf( DEG2RAD( me.viewFovY * 0.5f ) ) );
	return qtrue;
}

// the same, qfalse off the world's part of the screen
static qboolean ME_Project( const vec3_t point, float *x, float *y ) {
	if ( !ME_ProjectAny( point, x, y ) )
		return qfalse;
	return (qboolean)( *x >= 0 && *x <= ME_PANEL_X && *y >= 0 && *y <= SCREEN_HEIGHT );
}

// the outlines' edges on the screen, cut where they go behind the camera; the panel, drawn
// after, covers what goes past it
static void ME_DrawTexSegs( void ) {
	for ( int i = 0; i < meNumTexSegs; i++ ) {
		vec3_t a, b, d;
		float fa, fb, x0, y0, x1, y1, len;

		VectorCopy( meTexSegs[i].a, a );
		VectorCopy( meTexSegs[i].b, b );
		VectorSubtract( a, me.viewOrg, d );
		fa = DotProduct( d, me.viewAxis[0] );
		VectorSubtract( b, me.viewOrg, d );
		fb = DotProduct( d, me.viewAxis[0] );
		if ( fa < 5.0f && fb < 5.0f )
			continue;
		// the end behind moved up to where it's just in front
		if ( fa < 5.0f ) {
			const float t = ( fb - 5.0f ) / ( fb - fa );

			for ( int k = 0; k < 3; k++ )
				a[k] = b[k] + t * ( a[k] - b[k] );
		} else if ( fb < 5.0f ) {
			const float t = ( fa - 5.0f ) / ( fa - fb );

			for ( int k = 0; k < 3; k++ )
				b[k] = a[k] + t * ( b[k] - a[k] );
		}
		if ( !ME_ProjectAny( a, &x0, &y0 ) || !ME_ProjectAny( b, &x1, &y1 ) )
			continue;
		len = sqrtf( ( x1 - x0 ) * ( x1 - x0 ) + ( y1 - y0 ) * ( y1 - y0 ) );
		if ( len < 0.5f || len > 4000.0f )
			continue;
		{
			const vec4_t color = { meTexSegs[i].color[0] / 255.0f, meTexSegs[i].color[1] / 255.0f, meTexSegs[i].color[2] / 255.0f, 1.0f };

			re->SetColor( color );
			re->DrawRotatePic2( ( x0 + x1 ) * 0.5f, ( y0 + y1 ) * 0.5f, len, 1.2f, 0, 0, 1, 1, RAD2DEG( atan2f( y1 - y0, x1 - x0 ) ), cls.whiteShader );
		}
	}
	re->SetColor( NULL );
}

// names over what's near, and over what's chosen or under the cursor
static void ME_DrawLabels( void ) {
	int labels = 0;
	float sx, sy;

	for ( int i = 0; i < me.numEnts && labels < ME_MAX_LABELS; i++ ) {
		const meEnt_t *e = &me.ents[i];
		const qboolean mark = (qboolean)( ME_IsSel( ME_SEL_ENT, i ) || ME_IsHover( ME_SEL_ENT, i ) );
		vec3_t center;

		if ( !ME_EntDrawn( e ) )
			continue;
		ME_EntCenter( e, center );
		if ( !mark && Distance( center, me.camOrg ) > ME_LABEL_DIST )
			continue;
		if ( !ME_Project( center, &sx, &sy ) )
			continue;
		if ( ME_LocksTab() && ME_FindLock( e ) ) {
			const meLock_t *l = ME_FindLock( e );

			ME_Text( sx + 4, sy - 12, va( "%s%s " S_COLOR_RED "[%s%s]", mark ? S_COLOR_WHITE : S_COLOR_GREY, ME_EntName( e ),
				l->rank < 0 ? "no one" : va( "rank %i", l->rank ), l->name[0] ? va( " %s", l->name ) : "" ), meWhite );
		} else {
			ME_Text( sx + 4, sy - 12, va( "%s%s", mark ? S_COLOR_WHITE : S_COLOR_GREY, ME_EntName( e ) ), meWhite );
		}
		labels++;
	}
	for ( int i = 0; i < me.numItems; i++ ) {
		const meItem_t *it = &me.items[i];
		const qboolean mark = (qboolean)( ME_IsSel( ME_SEL_ITEM, i ) || ME_IsHover( ME_SEL_ITEM, i ) );

		if ( !mark || !ME_Project( it->org, &sx, &sy ) )
			continue;
		if ( it->kind == ME_ITEM_MODEL )
			ME_Text( sx + 4, sy - 12, COM_SkipPath( (char *)it->model ), meWhite );
		else if ( it->kind == ME_ITEM_PROP )
			ME_Text( sx + 4, sy - 12, va( "map %s%s", ME_ItemIsBrush( it ) ? "brush" : "prop", it->removed ? " (hidden)" : "" ), meWhite );
		else if ( it->kind == ME_ITEM_LIGHT )
			ME_Text( sx + 4, sy - 12, "light", meWhite );
		else if ( it->kind == ME_ITEM_FOG )
			ME_Text( sx + 4, sy - 12, "fog volume", meWhite );
		else if ( it->kind == ME_ITEM_WEATHER )
			ME_Text( sx + 4, sy - 12, meWeathers[Com_Clampi( 0, ME_NUM_WEATHERS - 1, it->wType )].name, meWhite );
		else
			ME_Text( sx + 4, sy - 12, "speaker", meWhite );
	}
	// the arrows' letters
	if ( ME_GizmoItem() ) {
		static const char *letters[3] = { S_COLOR_RED "X", S_COLOR_GREEN "Y", S_COLOR_BLUE "Z" };
		const meItem_t *it = ME_GizmoItem();

		for ( int a = 0; a < 3; a++ ) {
			vec3_t tip;

			VectorMA( it->org, ME_GizmoLen( it ) * 1.12f, meAxes[a], tip );
			if ( ME_Project( tip, &sx, &sy ) )
				ME_Text( sx - 3, sy - 6, a == me.gizmoAxis ? va( S_COLOR_YELLOW "%s", letters[a] + 2 ) : letters[a], meWhite );
		}
	}
}

// the edits kept by name, and shared with everyone
static void ME_DrawLayouts( float x, float y, float w ) {
	const float half = ( w - 4 ) * 0.5f;
	const qboolean armed = (qboolean)( me.confirmTime && cls.realtime - me.confirmTime < 3000 );
	const qboolean sending = (qboolean)( me.shareSent < me.numShare );
	const int rows = 10;
	int clicked;

	ME_Text( x, y, "Layouts, kept by name", meWhite );
	y += ME_ROW_H + 2;
	ME_TextBox( x, y, w - 64, ME_FIELD_LAYOUT, me.layoutName, "a name for these edits" );
	if ( ME_Button( x + w - 60, y, 60, "Save as", qfalse, ME_LayoutNameOk( me.layoutName ) ) )
		ME_SaveLayout( me.layoutName );
	y += ME_CTRL_H + ME_GAP;
	float rowW;

	clicked = ME_ListRows( x, y, w, rows, me.numLayouts, &me.layoutScroll, &rowW );
	if ( me.layoutSel >= 0 )
		ME_RowHighlight( x, y, rowW, me.layoutSel, me.layoutScroll, rows );
	for ( int r = 0; r < rows && me.layoutScroll + r < me.numLayouts; r++ )
		ME_TextClipped( x + 4, y + 1 + r * ME_ROW_H, rowW - 8, me.layouts[me.layoutScroll + r], meWhite );
	if ( !me.numLayouts )
		ME_Text( x + 4, y + 1, S_COLOR_GREY "None for this map yet", meWhite );
	if ( clicked >= 0 ) {
		me.layoutSel = clicked;
		me.confirmTime = 0;
		Q_strncpyz( me.layoutName, me.layouts[clicked], sizeof( me.layoutName ) );
	}
	y += rows * ME_ROW_H + 6;
	if ( ME_Button( x, y, half, "Load", qfalse, (qboolean)( me.layoutSel >= 0 ) ) )
		ME_LoadLayout( me.layouts[me.layoutSel] );
	if ( ME_Button( x + half + 4, y, half, armed ? "Click again" : "Delete", armed, (qboolean)( me.layoutSel >= 0 ) ) ) {
		if ( armed ) {
			me.confirmTime = 0;
			ME_DeleteLayout( me.layouts[me.layoutSel] );
		} else {
			me.confirmTime = cls.realtime;
		}
	}
	y += ME_CTRL_H + ME_GAP;
	if ( ME_Button( x, y, w, "Clear: no edits", qfalse, qtrue ) ) {
		ME_Load();
		ME_Message( "No edits now; a layout loads them again" );
	}
	y += ME_CTRL_H + ME_GAP + 10;

	ME_Text( x, y, "Everyone on the map with this client", meWhite );
	y += ME_ROW_H + 2;
	if ( ME_Button( x, y, half, sending ? va( "Sending %i/%i", me.shareSent, me.numShare ) : "Share", sending, (qboolean)!sending ) )
		ME_Share();
	if ( ME_Button( x + half + 4, y, half, "Unshare", qfalse, qtrue ) )
		ME_Unshare();
	y += ME_CTRL_H + ME_GAP;
	if ( me.shared ) {
		ME_TextClipped( x, y, w, S_COLOR_CYAN "Showing edits shared with you", meWhite );
		y += ME_ROW_H + 2;
	}
	ME_Text( x, y, S_COLOR_GREY "Models, props, lights, styles, fog and hidden", meWhite );
	ME_Text( x, y + ME_ROW_H, S_COLOR_GREY "brushes go (triggers: the world editor's).", meWhite );
	ME_Text( x, y + ME_ROW_H * 2, S_COLOR_GREY "Only the look changes: no collision.", meWhite );
	ME_Text( x, y + ME_ROW_H * 3, S_COLOR_GREY "Who joins later needs it shared again.", meWhite );
}

static void ME_DrawEditor( void ) {
	const float x = ME_PANEL_X + 6, w = ME_PANEL_W - 12;
	const float third = ( w - 8 ) / 3.0f, tabW = ( w - 4.0f * ( ME_TABS_PER_ROW - 1 ) ) / ME_TABS_PER_ROW;
	float y = 8;

	// the shared controls' open list or number field: a click on it is its own, one elsewhere
	// closes it; no text box is typed in meanwhile
	{
		wgMouse_t m;

		m.cursorX = me.cursorX;
		m.cursorY = me.cursorY;
		m.click = me.flying ? NULL : &me.click;
		m.clickX = me.clickX;
		m.clickY = me.clickY;
		m.wheel = me.flying ? NULL : &me.wheel;
		WG_PopupBegin( &m );
		if ( WG_PopupTyping() )
			me.field = ME_FIELD_NONE;
	}

	ME_DrawLabels();

	// in the Textures tab, the outlines over the picture, and what's under the cursor and what a
	// click takes
	if ( me.tab == ME_TAB_TEXTURES && !me.showLayouts )
		ME_DrawTexSegs();
	if ( me.tab == ME_TAB_TEXTURES && !me.showLayouts && !me.flying && me.cursorX < ME_PANEL_X ) {
		if ( me.texHover >= 0 && me.texHover < me.numTexSurfs ) {
			const char *name = me.bspShaders[me.surfShader[me.texHover]];

			ME_TextClipped( me.cursorX + 18, me.cursorY + 4, ME_PANEL_X - me.cursorX - 22, name, meWhite );
			ME_TextClipped( me.cursorX + 18, me.cursorY + 4 + ME_ROW_H, ME_PANEL_X - me.cursorX - 22,
				va( S_COLOR_CYAN "click: %i surface%s%s", me.numTexHover, me.numTexHover == 1 ? "" : "s", ME_ShiftDown() ? ", Shift: add or take off" : "" ), meWhite );
		} else if ( me.surfTex ) {
			ME_TextClipped( me.cursorX + 18, me.cursorY + 4, ME_PANEL_X - me.cursorX - 22, S_COLOR_GREY "nothing here takes a texture", meWhite );
		}
	}

	// top left: what this is, how it went
	ME_Text( 8, 40, va( "Map editor" S_COLOR_GREY "   %s   fov %i", me.map, ME_Round( me.camFov ) ), meWhite );
	if ( me.storyPick >= 0 )
		ME_Text( 8, 40 + ME_ROW_H, va( S_COLOR_CYAN "For the story: click the %s it waits on   " S_COLOR_GREY "Esc goes back",
			me.storyPick == 0 ? "map trigger" : "door" ), meWhite );
	else if ( me.grabbing )
		ME_Text( 8, 40 + ME_ROW_H, S_COLOR_CYAN "Carrying: it goes where you point; click or G puts it down, Esc puts it back", meWhite );
	if ( me.message[0] && cls.realtime - me.messageTime < ME_MESSAGE_MS )
		ME_TextClipped( 8, 40 + ME_ROW_H * 2, ME_PANEL_X - 16, me.message, meWhite );
	ME_Fill( ME_PANEL_X * 0.5f - 6, SCREEN_HEIGHT * 0.5f, 13, 1, meDim );
	ME_Fill( ME_PANEL_X * 0.5f, SCREEN_HEIGHT * 0.5f - 6, 1, 13, meDim );

	// bottom left: the keys
	{
		static const char *help[] = {
			"Hold right mouse: look and fly   WASD  Space/C up/down",
			"Shift fast  Ctrl slow  wheel zooms while flying",
			"Click: pick, a map prop or brush too   G: carry it   Del: delete   Ctrl+D: copy",
			"Drag an arrow: along X, Y or Z (Shift 16, Ctrl 1/4)   Ctrl+S: save   Esc: back"
		};
		for ( int i = 0; i < (int)ARRAY_LEN( help ); i++ )
			ME_Text( 8, SCREEN_HEIGHT - 12 - ( ARRAY_LEN( help ) - 1 - i ) * ME_ROW_H, va( S_COLOR_GREY "%s", help[i] ), meWhite );
	}

	ME_Fill( ME_PANEL_X, 0, ME_PANEL_W, SCREEN_HEIGHT, mePanel );
	ME_Text( x, y, va( "Edits%s", me.shared ? S_COLOR_CYAN " (shared with you)" : me.dirty ? S_COLOR_YELLOW " (not saved)" : "" ), meWhite );
	y += ME_ROW_H + 2;
	if ( ME_Button( x, y, third, "Save", qfalse, qtrue ) )
		ME_Save();
	if ( ME_Button( x + third + 4, y, third, "Layouts", me.showLayouts, qtrue ) ) {
		me.showLayouts = (qboolean)!me.showLayouts;
		me.field = ME_FIELD_NONE;
		if ( me.showLayouts )
			ME_ListLayouts();
	}
	if ( ME_Button( x + ( third + 4 ) * 2, y, third, rpc_mapEdits->integer ? "Always on" : "Editor only", (qboolean)( rpc_mapEdits->integer != 0 ), qtrue ) )
		Cvar_SetValue( "rpc_mapEdits", rpc_mapEdits->integer ? 0 : 1 );
	y += ME_CTRL_H + ME_GAP + 4;

	for ( int i = 0; i < ME_NUM_TABS; i++ ) {
		const float tx = x + ( i % ME_TABS_PER_ROW ) * ( tabW + 4 ), ty = y + ( i / ME_TABS_PER_ROW ) * ( ME_CTRL_H + 2 );

		if ( ME_Button( tx, ty, tabW, meTabNames[i], (qboolean)( me.tab == i && !me.showLayouts ), qtrue ) ) {
			me.tab = i;
			me.showLayouts = qfalse;
			me.field = ME_FIELD_NONE;
		}
	}
	y += ( ME_CTRL_H + 2 ) * ( ( ME_NUM_TABS + ME_TABS_PER_ROW - 1 ) / ME_TABS_PER_ROW ) + ME_GAP + 4;

	if ( me.showLayouts )
		ME_DrawLayouts( x, y, w );
	else switch ( me.tab ) {
	case ME_TAB_MAP:		ME_DrawMapTab( x, y, w );		break;
	case ME_TAB_MODELS:		ME_DrawModelsTab( x, y, w );	break;
	case ME_TAB_BRUSHES:	ME_DrawBrushesTab( x, y, w );	break;
	case ME_TAB_LIGHTS:		ME_DrawLightsTab( x, y, w );	break;
	case ME_TAB_SOUNDS:		ME_DrawSoundsTab( x, y, w );	break;
	case ME_TAB_LOCKS:		ME_DrawLocksTab( x, y, w );		break;
	case ME_TAB_FOG:		ME_DrawFogTab( x, y, w );		break;
	case ME_TAB_WEATHER:	ME_DrawWeatherTab( x, y, w );	break;
	case ME_TAB_TEXTURES:	ME_DrawTexturesTab( x, y, w );	break;
	default:				ME_DrawStylesTab( x, y, w );	break;
	}

	WG_DrawOverlay();

	// a click that's left: on the world it picks, on the panel it leaves the text box
	if ( me.click ) {
		me.field = ME_FIELD_NONE;
		if ( me.clickX < ME_PANEL_X )
			ME_ClickWorld( me.clickX, me.clickY );
	}
	me.click = qfalse;
	me.wheel = 0;

	if ( !me.flying )
		re->DrawStretchPic( me.cursorX, me.cursorY, 32, 32, 0, 0, 1, 1, cls.cursorShader );
}

void CL_MapEditor_Draw( void ) {
	if ( me.open )
		ME_DrawEditor();
}

/*
===============================================================================

Commands

===============================================================================
*/

// mapedit: the editor; mapedit save|load|clear: the edits; mapedit on|off: shown outside it
void CL_MapEditor_f( void ) {
	const char *arg = Cmd_Argv( 1 );

	if ( !arg[0] ) {
		if ( me.open )
			CL_MapEditor_Close();
		else
			CL_MapEditor_Open();
		return;
	}
	if ( !Q_stricmp( arg, "on" ) || !Q_stricmp( arg, "off" ) ) {
		Cvar_Set( "rpc_mapEdits", Q_stricmp( arg, "on" ) ? "0" : "1" );
		return;
	}
	if ( cls.state != CA_ACTIVE ) {
		Com_Printf( "Not on a map.\n" );
		return;
	}
	ME_CheckMap();
	if ( !Q_stricmp( arg, "save" ) ) {
		if ( Cmd_Argv( 2 )[0] )
			ME_SaveLayout( Cmd_Argv( 2 ) );
		else
			ME_Save();
		Com_Printf( "%s\n", me.message );
	} else if ( !Q_stricmp( arg, "load" ) && Cmd_Argv( 2 )[0] ) {
		ME_LoadLayout( Cmd_Argv( 2 ) );
		Com_Printf( "%s\n", me.message );
	} else if ( !Q_stricmp( arg, "clear" ) || !Q_stricmp( arg, "reload" ) ) {
		ME_Load();
		Com_Printf( "Map edits cleared: a layout loads them again\n" );
	} else if ( !Q_stricmp( arg, "layouts" ) ) {
		ME_ListLayouts();
		Com_Printf( "Layouts for %s, in %s:\n", me.map, ME_LayoutDir() );
		for ( int i = 0; i < me.numLayouts; i++ )
			Com_Printf( "  %s\n", me.layouts[i] );
		if ( !me.numLayouts )
			Com_Printf( "  none\n" );
	} else if ( !Q_stricmp( arg, "share" ) ) {
		ME_Share();
		Com_Printf( "%s\n", me.message );
	} else if ( !Q_stricmp( arg, "unshare" ) ) {
		ME_Unshare();
		Com_Printf( "%s\n", me.message );
	} else if ( !Q_stricmp( arg, "brush" ) && !Q_stricmp( Cmd_Argv( 2 ), "add" ) ) {
		const int shape = ME_ShapeByWord( Cmd_Argv( 3 )[0] ? Cmd_Argv( 3 ) : "box" );

		if ( shape < 0 || shape == ME_SHAPE_CUSTOM ) {
			Com_Printf( "mapedit brush add <box|wedge|cylinder|stairs>\n" );
			return;
		}
		// at the editor's crosshair: it's opened for it
		if ( !me.open )
			CL_MapEditor_Open();
		if ( !me.open )
			return;
		me.bAddShape = shape;
		ME_AddItem( ME_ITEM_BRUSH );
	} else if ( !Q_stricmp( arg, "brush" ) && !Q_stricmp( Cmd_Argv( 2 ), "edit" ) ) {
		// the map's brush at the crosshair, made into one of ours
		vec3_t forward;
		float dist;
		int tri;

		if ( !me.open )
			CL_MapEditor_Open();
		if ( !me.open )
			return;
		AngleVectors( me.camAng, forward, NULL, NULL );
		tri = ME_TriHit( me.camOrg, forward, &dist );
		if ( !ME_ChooseBrush( ME_BrushAt( tri, me.camOrg, forward, dist ) ) ) {
			Com_Printf( "No brush of the map's at the crosshair\n" );
			return;
		}
		ME_MakeEditable();
		Com_Printf( "%s\n", me.message );
	} else if ( !Q_stricmp( arg, "grid" ) ) {
		const char *g = Cmd_Argv( 2 );

		if ( g[0] )
			me.grid = !Q_stricmp( g, "off" ) ? 0 : Com_Clampi( 0, 256, atoi( g ) );
		Com_Printf( "Map editor grid: %s\n", me.grid ? va( "%i", me.grid ) : "off" );
	} else {
		Com_Printf( "mapedit : open or close the map editor\n"
			"mapedit save [name] : keep the edits as a layout: the one loaded, or of that name\n"
			"mapedit load <name> : a layout in place of the edits shown\n"
			"mapedit layouts : the layouts kept for this map, in %s\n"
			"mapedit clear : no edits; a map always starts without any\n"
			"mapedit share : the edits to everyone on the map with this client\n"
			"mapedit unshare : everyone back to their own\n"
			"mapedit brush add <box|wedge|cylinder|stairs> : a brush of ours at the crosshair\n"
			"mapedit brush edit : the map's brush at the crosshair made into one of ours, to reshape and retexture\n"
			"mapedit grid <8|16|32|off> : what brushes move and size by\n"
			"mapedit on|off : show them outside the editor too, or not\n", ME_LayoutDir() );
	}
}

void CL_MapEditor_Init( void ) {
	memset( &me, 0, sizeof( me ) );
	me.sel = -1;
	me.camFov = 90.0f;
	me.growWidth = 24;
	me.growHeight = 32;
	me.growSpacing = 40;
	me.flashStyle = -1;
	me.kvEnt = -1;
	me.showTriggers = me.showBrushes = qtrue;
	me.showPoints = qtrue;
	for ( int i = 0; i < MAX_LIGHT_STYLES; i++ )
		VectorSet( me.styles[i].color, 1, 1, 1 );
	rpc_mapEdits = Cvar_Get( "rpc_mapEdits", "1", CVAR_ARCHIVE_ND, "Show the map edits made with /mapedit outside the editor too" );
	rpc_mapShare = Cvar_Get( "rpc_mapShare", "1", CVAR_ARCHIVE_ND, "Show the map edits an admin shares with everyone" );
	me.layoutSel = -1;
	me.candBrush = -1;
	me.gizmoAxis = me.dragAxis = -1;
	me.storyPick = -1;
	me.grid = 8;
	me.bDrag = -1;
	me.bFacesOf = -1;
	memset( &ml, 0, sizeof( ml ) );
	ml.showDoors = ml.showTriggers = qtrue;
}

// the cgame is going, maybe to another map: the renderer's handles go with it
void CL_MapEditor_Shutdown( void ) {
	CL_MapEditor_Close();
	ME_ForgetHandles();
	me.haveView = qfalse;
	me.havePlayerView = qfalse;
	// the pure pk3 list can change with the next map or server
	me.indexed = qfalse;
	// the map's own are read again when it's up; ours stay if it's this map again
	me.reparse = qtrue;
	me.numCandSeeds = 0;
	if ( me.selKind == ME_SEL_PROP )
		me.selKind = ME_SEL_NONE;
	// the next map's locks are its own
	ml.numLocks = ml.numQueue = 0;
	ml.haveList = qfalse;
	ml.askTime = ml.lineTime = 0;
	ml.scroll = 0;
}
