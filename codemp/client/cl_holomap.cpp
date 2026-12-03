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

// cl_holomap.cpp -- the Holo Table's map: any installed map seen from above, charted from its .bsp
//
// The world's drawn surfaces are read (planar, triangle soups, patches tessellated; sky and nodraw
// left out) and their floors drawn into a square picture of the map, as cut at a height (the
// slice): every floor at or below it, the highest one under each point shown, the nearer the slice
// the brighter; water deeper blue; where a floor meets nothing or a step, a bright edge, the walls.
// Charting is spread over frames, one picture at a time: the table's window and the displays near
// may each want another, and wait their turn (showing another slice of the same map meanwhile). Each
// picture is kept (holotable/maps/<map>_<size>_<slice>.tga in the home folder) and only made once;
// a map's size and place are kept for the session, its triangles only while it's being charted.

#include "client.h"
#include "cl_holomap.h"
#include "cl_presence.h"
#include <string>
#include "cl_html.h"
#include "qcommon/qfiles.h"
#include "qcommon/q_shared.h"

#include <vector>

#define HM_SIZE				1024		// the picture's side, in pixels
#define HM_KEY				128			// a chart's key: the map, and the frame after @ when there's one

// a part of the map a table's owner framed (its top left and its side, whole units), or none: the whole
typedef struct {
	qboolean	on;
	int			x, y, span;
} hmFrame_t;

static hmFrame_t HM_FrameOf( const float *frame ) {
	hmFrame_t f = { qfalse, 0, 0, 0 };

	if ( frame && frame[2] >= 64.0f ) {
		f.on = qtrue;
		f.x = (int)floorf( frame[0] + 0.5f );
		f.y = (int)floorf( frame[1] + 0.5f );
		f.span = (int)floorf( frame[2] + 0.5f );
	}
	return f;
}

// what a chart's kept by: the map, and its frame
static const char *HM_Key( const char *map, const hmFrame_t *f ) {
	return f->on ? va( "%s@%i,%i,%i", map, f->x, f->y, f->span ) : map;
}

// the frame as C1B3R takes it: "" none
static const char *HM_FrameField( const hmFrame_t *f ) {
	return f->on ? va( ",\"frame\":[%i,%i,%i]", f->x, f->y, f->span ) : "";
}

// the frame in a file name: "" none
static const char *HM_FrameTail( const hmFrame_t *f ) {
	return f->on ? va( "_f%i_%i_%i", f->x, f->y, f->span ) : "";
}
#define HM_MARGIN			96.0f		// round the map's bounds
#define HM_SLICE_STEP		64			// slices charted in steps this tall
#define HM_ABOVE			16.0f		// a floor this far over the slice still counts as at it
#define HM_DEPTH			1024.0f		// below the slice by this much, a floor's at its dimmest
#define HM_STEP				40.0f		// a drop or rise this tall between floors is an edge
#define HM_TRIS_A_FRAME		6000
#define HM_PATCH_STEPS		4
#define HM_UP				0.6f		// a triangle facing up this much (its normal's z) is a floor

#define HM_MAPS				8			// maps whose size and place are kept
#define HM_PICTURES			24			// pictures kept

typedef struct {
	vec3_t		v[3];
	qboolean	water;
} hmTri_t;

typedef struct {
	char		map[MAX_QPATH];
	int			fileLen;
	qboolean	failed;
	float		originX, originY, span;	// the picture: its top left (x, the largest y), its side in units
	float		minZ, maxZ;
	int			used;
} hmMap_t;

typedef struct {
	char		map[HM_KEY];		// the chart's key (HM_Key)
	int			slice;
	qhandle_t	picture;
	int			used;
} hmPicture_t;

static struct {
	hmMap_t					maps[HM_MAPS];
	hmPicture_t				pictures[HM_PICTURES];

	// the map whose triangles are read, and the picture being charted from them
	char					map[MAX_QPATH];		// "" none
	std::vector<hmTri_t>	tris;				// floors only
	const hmMap_t			*info;
	int						slice;
	char					key[HM_KEY];		// the chart's (HM_Key)
	hmFrame_t				frame;
	float					ox, oy, span;		// its top left and side: the map's, or the frame's
	int						next;				// the next triangle to draw, -1 none being charted
	std::vector<float>		heights;			// per pixel: the highest floor at or under the slice
	std::vector<unsigned char> water;
	int						idleSince;
} hm;

/*
Charts shared through C1B3R (its /v2/holotable/chart/*): a game that has the map sends each slice it has
a picture of, once a session, as a JPEG with the map's size and place; a game without the map asks for
those and draws the picture C1B3R keeps (the slice nearest the one asked), in the datapad's picture
cache after. While no one has sent one, it asks again now and then
*/
#define HM_REMOTE			8
#define HM_REMOTE_AGAIN		60000		// ms before asking again for a map no one's sent
#define HM_CHART_MAX		( 600 * 1024 )
#define HM_CHART_QUALITY	80

typedef struct {
	char				map[HM_KEY];	// the chart's key (HM_Key)
	char				name[MAX_QPATH];	// the map's
	hmFrame_t			frame;
	int					state;			// 0 to ask, 1 asked, 2 known, 3 none sent
	int					askedAt;
	float				originX, originY, span, minZ, maxZ;
	std::vector<int>	slices;
	int					used;
} hmRemote_t;

typedef struct {
	char	map[MAX_QPATH];
	int		slice;
	hmFrame_t	frame;
	char	path[MAX_QPATH];		// its picture, as made here (path.tga)
	float	originX, originY, span, minZ, maxZ;
} hmOffer_t;

static int HM_SliceOf( float z );

static hmRemote_t					hmRemote[HM_REMOTE];
static std::vector<hmOffer_t>		hmOffers;			// to send
static std::vector<std::string>		hmOffered;			// sent (or tried) this session: "map|slice"
static httpRequest_t				hmInfoHttp, hmGetHttp, hmPutHttp;
static hmRemote_t					*hmInfoFor;
static char							hmGetMap[MAX_QPATH];
static int							hmGetSlice;
static hmFrame_t					hmGetFrame;

static qboolean HM_PostChart( httpRequest_t *req, const char *verb, const std::string &fields ) {
	const char *session = CL_Presence_Session();
	std::string body = "{\"session\":";

	if ( !session || req->state == HTTP_BUSY )
		return qfalse;
	CL_Presence_Json( body, session );
	body += fields + "}";
	return CL_Presence_Post( req, va( "/v2/holotable/chart/%s", verb ), body );
}

static std::string HM_MapField( const char *map ) {
	std::string s = ",\"map\":";

	CL_Presence_Json( s, map );
	return s;
}

// a chart from C1B3R, as kept here (holotable/shared/<map>_<slice>[_f<frame>].tga)
static const char *HM_SharedPath( const char *map, int slice, const hmFrame_t *f ) {
	char name[MAX_QPATH];

	Q_strncpyz( name, map, sizeof( name ) );
	for ( char *c = name; *c; c++ ) {
		if ( *c == '/' || *c == '\\' )
			*c = '_';
	}
	return va( "holotable/shared/%s_%i%s", name, slice, HM_FrameTail( f ) );
}

static std::string HM_Base64( const std::vector<unsigned char> &in ) {
	static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;

	out.reserve( ( in.size() + 2 ) / 3 * 4 );
	for ( size_t i = 0; i < in.size(); i += 3 ) {
		const unsigned n = ( in[i] << 16 ) | ( i + 1 < in.size() ? in[i + 1] << 8 : 0 ) | ( i + 2 < in.size() ? in[i + 2] : 0 );

		out += abc[( n >> 18 ) & 63];
		out += abc[( n >> 12 ) & 63];
		out += i + 1 < in.size() ? abc[( n >> 6 ) & 63] : '=';
		out += i + 2 < in.size() ? abc[n & 63] : '=';
	}
	return out;
}

// a slice this game has a picture of: sent to C1B3R, once a session
// the minimap's: this game's own charts only, none offered to C1B3R or asked of it
static qboolean hmLocal;

static void HM_Offer( const hmMap_t *info, int slice, const hmFrame_t *f, const char *path ) {
	if ( hmLocal )
		return;
	const std::string key = va( "%s|%i", HM_Key( info->map, f ), slice );
	hmOffer_t o;

	for ( const std::string &k : hmOffered ) {
		if ( k == key )
			return;
	}
	hmOffered.push_back( key );
	Q_strncpyz( o.map, info->map, sizeof( o.map ) );
	o.slice = slice;
	o.frame = *f;
	Q_strncpyz( o.path, path, sizeof( o.path ) );
	o.originX = f->on ? f->x : info->originX;
	o.originY = f->on ? f->y : info->originY;
	o.span = f->on ? f->span : info->span;
	o.minZ = info->minZ;
	o.maxZ = info->maxZ;
	hmOffers.push_back( o );
}

static hmRemote_t *HM_RemoteOf( const char *name, const hmFrame_t *f ) {
	hmRemote_t *oldest = &hmRemote[0];
	const char *map = HM_Key( name, f );

	for ( int i = 0; i < HM_REMOTE; i++ ) {
		if ( !Q_stricmp( hmRemote[i].map, map ) ) {
			hmRemote[i].used = cls.realtime;
			return &hmRemote[i];
		}
		if ( hmRemote[i].used < oldest->used )
			oldest = &hmRemote[i];
	}
	if ( oldest == hmInfoFor )
		return NULL;
	oldest->slices.clear();
	Q_strncpyz( oldest->map, map, sizeof( oldest->map ) );
	Q_strncpyz( oldest->name, name, sizeof( oldest->name ) );
	oldest->frame = *f;
	oldest->state = 0;
	oldest->used = cls.realtime;
	return oldest;
}

// C1B3R's side of it, each frame: what it said, and the next thing to ask or send
static void HM_ChartFrame( void ) {
	if ( HTTP_Poll( &hmInfoHttp ) ) {
		hmRemote_t *r = hmInfoFor;
		const char *a = HTTP_Answer( &hmInfoHttp );

		hmInfoFor = NULL;
		if ( r ) {
			r->state = 3;
			r->askedAt = cls.realtime;
			if ( hmInfoHttp.status == 200 && a ) {
				float g[5];

				if ( sscanf( a, "ok\t1\t%f\t%f\t%f\t%f\t%f", &g[0], &g[1], &g[2], &g[3], &g[4] ) == 5 && g[2] > 0.0f ) {
					r->originX = g[0];
					r->originY = g[1];
					r->span = g[2];
					r->minZ = g[3];
					r->maxZ = g[4];
					r->slices.clear();
					for ( const char *line = strchr( a, '\n' ); line; line = strchr( line + 1, '\n' ) ) {
						if ( !strncmp( line + 1, "slice\t", 6 ) )
							r->slices.push_back( atoi( line + 7 ) );
					}
					r->state = r->slices.empty() ? 3 : 2;
				}
			}
		}
		HTTP_Release( &hmInfoHttp );
	}
	if ( HTTP_Poll( &hmGetHttp ) ) {
		const unsigned char *data = (const unsigned char *)HTTP_Answer( &hmGetHttp );
		const int len = hmGetHttp.answerLen;
		int w, h;

		unsigned char *rgba;

		if ( hmGetHttp.status == 200 && len > 4 && data[0] == 0xFF && data[1] == 0xD8
			&& ( rgba = HTML_FromStackedJpeg( data, len, &w, &h ) ) != NULL ) {
			// kept as this game's own charts are, see-through where the map has nothing
			HTML_PictureFromRgba( HM_SharedPath( hmGetMap, hmGetSlice, &hmGetFrame ), rgba, w, h );
			free( rgba );
		} else
			Com_DPrintf( "Holo Table: C1B3R gave no chart of %s at %i (%i)\n", hmGetMap, hmGetSlice, hmGetHttp.status );
		HTTP_Release( &hmGetHttp );
		hmGetMap[0] = '\0';
	}
	if ( HTTP_Poll( &hmPutHttp ) ) {
		if ( hmPutHttp.status != 200 )
			Com_DPrintf( "Holo Table: C1B3R kept no chart (%i): %s\n", hmPutHttp.status, HTTP_Answer( &hmPutHttp ) );
		HTTP_Release( &hmPutHttp );
	}
	// the next to send: its picture made a JPEG
	while ( !hmOffers.empty() && hmPutHttp.state != HTTP_BUSY && CL_Presence_Session() ) {
		const hmOffer_t o = hmOffers.front();
		std::vector<unsigned char> jpeg;
		void *buf = NULL;
		const int len = FS_ReadFile( va( "%s.tga", o.path ), &buf );
		bool made = false;

		hmOffers.erase( hmOffers.begin() );
		// its see-through parts kept: colours over alpha, one JPEG twice as tall
		if ( len > 0 && buf )
			made = HTML_ToStackedJpeg( (const unsigned char *)buf, len, HM_CHART_QUALITY, jpeg );
		if ( buf )
			FS_FreeFile( buf );
		if ( !made || jpeg.size() > HM_CHART_MAX * 3 / 4 )
			continue;
		HM_PostChart( &hmPutHttp, "put", HM_MapField( o.map ) + HM_FrameField( &o.frame ) + va( ",\"slice\":%i,\"originX\":%g,\"originY\":%g,\"span\":%g,\"minZ\":%g,\"maxZ\":%g",
			o.slice, o.originX, o.originY, o.span, o.minZ, o.maxZ ) + ",\"data\":\"" + HM_Base64( jpeg ) + "\"" );
		break;
	}
}

// a map this game hasn't: its chart from C1B3R, if a game with it sent one
static qboolean HM_RemoteWant( const char *map, float sliceZ, const hmFrame_t *f, holoMapView_t *out ) {
	hmRemote_t *r = HM_RemoteOf( map, f );
	int want, slice, w, h;
	qhandle_t shader;

	if ( !r ) {
		out->charting = qtrue;
		return qtrue;
	}
	// asked: at first, and again now and then while none's there (or not the slice wanted)
	if ( ( r->state == 0 || ( r->state != 1 && cls.realtime - r->askedAt > HM_REMOTE_AGAIN ) ) && !hmInfoFor
		&& HM_PostChart( &hmInfoHttp, "info", HM_MapField( map ) + HM_FrameField( f ) ) ) {
		r->state = r->state == 2 ? 2 : 1;
		r->askedAt = cls.realtime;
		hmInfoFor = r;
	}
	if ( r->state == 0 || r->state == 1 ) {
		out->charting = qtrue;
		return qtrue;
	}
	if ( r->state == 3 || r->slices.empty() )
		return qfalse;
	out->originX = r->originX;
	out->originY = r->originY;
	out->span = r->span;
	out->minZ = r->minZ;
	out->maxZ = r->maxZ;
	want = HM_SliceOf( Com_Clamp( r->minZ, r->maxZ + HM_SLICE_STEP, sliceZ ) );
	slice = r->slices[0];
	for ( int s : r->slices ) {
		if ( abs( s - want ) < abs( slice - want ) )
			slice = s;
	}
	out->slice = slice;
	( void )w;
	( void )h;
	shader = HTML_PictureFromRgba( HM_SharedPath( map, slice, f ), NULL, 0, 0 );
	if ( shader ) {
		out->picture = shader;
		return qtrue;
	}
	if ( !hmGetMap[0] ) {
		hmGetHttp.maxAnswer = HM_CHART_MAX;
		if ( HM_PostChart( &hmGetHttp, "get", HM_MapField( map ) + HM_FrameField( f ) + va( ",\"slice\":%i", slice ) ) ) {
			Q_strncpyz( hmGetMap, map, sizeof( hmGetMap ) );
			hmGetSlice = slice;
			hmGetFrame = *f;
		}
	}
	out->charting = qtrue;
	return qtrue;
}

static void HM_Forget( void ) {
	hm.map[0] = '\0';
	hm.info = NULL;
	std::vector<hmTri_t>().swap( hm.tris );
	std::vector<float>().swap( hm.heights );
	std::vector<unsigned char>().swap( hm.water );
	hm.next = -1;
}

void CL_HoloMap_Init( void ) {
	hm.next = -1;		// nothing being charted (a zeroed 0 would be the first triangle of none)
	hm.info = NULL;
	hm.map[0] = '\0';
}

// the renderer going: its pictures with it
void CL_HoloMap_Shutdown( void ) {
	HM_Forget();
	memset( hm.pictures, 0, sizeof( hm.pictures ) );
}

static qboolean HM_LumpOk( const dheader_t *h, int lump, int size, int len ) {
	const int ofs = LittleLong( h->lumps[lump].fileofs ), n = LittleLong( h->lumps[lump].filelen );

	return (qboolean)( ofs >= 0 && n >= 0 && ofs <= len - n && n % size == 0 );
}

static void HM_AddTri( const vec3_t a, const vec3_t b, const vec3_t c, qboolean water ) {
	vec3_t e1, e2, n;
	hmTri_t t;

	VectorSubtract( b, a, e1 );
	VectorSubtract( c, a, e2 );
	CrossProduct( e1, e2, n );
	if ( VectorNormalize( n ) <= 0.0f )
		return;
	// facing up, either way round (water's both ways)
	if ( fabsf( n[2] ) < HM_UP )
		return;
	VectorCopy( a, t.v[0] );
	VectorCopy( b, t.v[1] );
	VectorCopy( c, t.v[2] );
	t.water = water;
	hm.tris.push_back( t );
}

// the map's floors, out of its .bsp; its size and place into info
static qboolean HM_Read( const char *map, hmMap_t *info ) {
	const char *path = va( "maps/%s.bsp", map );
	byte *buf = NULL;
	const int len = FS_ReadFile( path, (void **)&buf );
	const dheader_t *h = (const dheader_t *)buf;
	vec3_t mins, maxs;

	HM_Forget();
	Q_strncpyz( hm.map, map, sizeof( hm.map ) );
	hm.info = info;
	Q_strncpyz( info->map, map, sizeof( info->map ) );
	info->fileLen = len;
	info->failed = qfalse;
	if ( len <= 0 || !buf || len < (int)sizeof( *h ) || LittleLong( h->ident ) != BSP_IDENT || LittleLong( h->version ) != BSP_VERSION
		|| !HM_LumpOk( h, LUMP_SHADERS, sizeof( dshader_t ), len ) || !HM_LumpOk( h, LUMP_MODELS, sizeof( dmodel_t ), len )
		|| !HM_LumpOk( h, LUMP_DRAWVERTS, sizeof( mapVert_t ), len ) || !HM_LumpOk( h, LUMP_DRAWINDEXES, sizeof( int ), len )
		|| !HM_LumpOk( h, LUMP_SURFACES, sizeof( dsurface_t ), len ) ) {
		if ( buf )
			FS_FreeFile( buf );
		info->failed = qtrue;
		return qfalse;
	}
	const dshader_t *shaders = (const dshader_t *)( buf + LittleLong( h->lumps[LUMP_SHADERS].fileofs ) );
	const dmodel_t *models = (const dmodel_t *)( buf + LittleLong( h->lumps[LUMP_MODELS].fileofs ) );
	const mapVert_t *verts = (const mapVert_t *)( buf + LittleLong( h->lumps[LUMP_DRAWVERTS].fileofs ) );
	const int *indexes = (const int *)( buf + LittleLong( h->lumps[LUMP_DRAWINDEXES].fileofs ) );
	const dsurface_t *surfs = (const dsurface_t *)( buf + LittleLong( h->lumps[LUMP_SURFACES].fileofs ) );
	const int numShaders = LittleLong( h->lumps[LUMP_SHADERS].filelen ) / sizeof( dshader_t );
	const int numModels = LittleLong( h->lumps[LUMP_MODELS].filelen ) / sizeof( dmodel_t );
	const int numVerts = LittleLong( h->lumps[LUMP_DRAWVERTS].filelen ) / sizeof( mapVert_t );
	const int numIndexes = LittleLong( h->lumps[LUMP_DRAWINDEXES].filelen ) / sizeof( int );
	const int numSurfs = LittleLong( h->lumps[LUMP_SURFACES].filelen ) / sizeof( dsurface_t );

	if ( numModels < 1 ) {
		FS_FreeFile( buf );
		info->failed = qtrue;
		return qfalse;
	}
	// the world only (model 0): doors, lifts and the rest move
	for ( int k = 0; k < 3; k++ ) {
		mins[k] = LittleFloat( models[0].mins[k] );
		maxs[k] = LittleFloat( models[0].maxs[k] );
	}
	{
		const int first = LittleLong( models[0].firstSurface ), count = LittleLong( models[0].numSurfaces );

		for ( int i = first; i < first + count && i >= 0 && i < numSurfs; i++ ) {
			const dsurface_t *in = &surfs[i];
			const int type = LittleLong( in->surfaceType ), shader = LittleLong( in->shaderNum );
			const int fv = LittleLong( in->firstVert ), nv = LittleLong( in->numVerts );
			int flags, contents;
			qboolean water;

			if ( shader < 0 || shader >= numShaders || fv < 0 || nv <= 0 || fv > numVerts - nv )
				continue;
			flags = LittleLong( shaders[shader].surfaceFlags );
			contents = LittleLong( shaders[shader].contentFlags );
			if ( flags & ( SURF_SKY | SURF_NODRAW ) )
				continue;
			water = (qboolean)( ( contents & ( CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ) ) != 0 );
			if ( type == MST_PLANAR || type == MST_TRIANGLE_SOUP ) {
				const int fi = LittleLong( in->firstIndex ), ni = LittleLong( in->numIndexes );

				if ( fi < 0 || ni < 3 || fi > numIndexes - ni )
					continue;
				for ( int t = 0; t + 2 < ni; t += 3 ) {
					const int a = LittleLong( indexes[fi + t] ), b = LittleLong( indexes[fi + t + 1] ), c = LittleLong( indexes[fi + t + 2] );
					vec3_t p[3];
					const int idx[3] = { a, b, c };

					if ( a < 0 || b < 0 || c < 0 || a >= nv || b >= nv || c >= nv )
						continue;
					for ( int q = 0; q < 3; q++ ) {
						for ( int k = 0; k < 3; k++ )
							p[q][k] = LittleFloat( verts[fv + idx[q]].xyz[k] );
					}
					HM_AddTri( p[0], p[1], p[2], water );
				}
			} else if ( type == MST_PATCH ) {
				const int w = LittleLong( in->patchWidth ), ht = LittleLong( in->patchHeight );

				if ( w < 3 || ht < 3 || w * ht != nv )
					continue;
				// each 3x3 bezier piece, sampled
				for ( int py = 0; py + 2 < ht; py += 2 ) {
					for ( int px = 0; px + 2 < w; px += 2 ) {
						vec3_t grid[HM_PATCH_STEPS + 1][HM_PATCH_STEPS + 1];

						for ( int j = 0; j <= HM_PATCH_STEPS; j++ ) {
							const float v = j / (float)HM_PATCH_STEPS, bv[3] = { ( 1 - v ) * ( 1 - v ), 2 * v * ( 1 - v ), v * v };

							for ( int i2 = 0; i2 <= HM_PATCH_STEPS; i2++ ) {
								const float u = i2 / (float)HM_PATCH_STEPS, bu[3] = { ( 1 - u ) * ( 1 - u ), 2 * u * ( 1 - u ), u * u };

								VectorClear( grid[j][i2] );
								for ( int b = 0; b < 3; b++ ) {
									for ( int a = 0; a < 3; a++ ) {
										vec3_t c;

										for ( int k = 0; k < 3; k++ )
											c[k] = LittleFloat( verts[fv + ( py + b ) * w + px + a].xyz[k] );
										VectorMA( grid[j][i2], bu[a] * bv[b], c, grid[j][i2] );
									}
								}
							}
						}
						for ( int j = 0; j < HM_PATCH_STEPS; j++ ) {
							for ( int i2 = 0; i2 < HM_PATCH_STEPS; i2++ ) {
								HM_AddTri( grid[j][i2], grid[j][i2 + 1], grid[j + 1][i2], water );
								HM_AddTri( grid[j][i2 + 1], grid[j + 1][i2 + 1], grid[j + 1][i2], water );
							}
						}
					}
				}
			}
		}
	}
	FS_FreeFile( buf );

	// the picture: a square round the world's middle
	{
		const float cx = ( mins[0] + maxs[0] ) * 0.5f, cy = ( mins[1] + maxs[1] ) * 0.5f;

		info->span = Q_max( maxs[0] - mins[0], maxs[1] - mins[1] ) + HM_MARGIN * 2;
		info->originX = cx - info->span * 0.5f;
		info->originY = cy + info->span * 0.5f;
		info->minZ = mins[2];
		info->maxZ = maxs[2];
	}
	Com_DPrintf( "Holo map: %s, %i floor triangles\n", map, (int)hm.tris.size() );
	return qtrue;
}

// slices in steps, rounded up: the floor under whoever stands at z is always in it (rounded down,
// standing at -72 cut at -128 and left out the floor at -96)
static int HM_SliceOf( float z ) {
	return (int)ceilf( z / HM_SLICE_STEP ) * HM_SLICE_STEP;
}

static const char *HM_Path( const hmMap_t *info, int slice, const hmFrame_t *f ) {
	char name[MAX_QPATH];

	Q_strncpyz( name, info->map, sizeof( name ) );
	for ( char *c = name; *c; c++ ) {
		if ( *c == '/' || *c == '\\' )
			*c = '_';
	}
	return va( "holotable/maps/%s_%i_%i%s", name, info->fileLen, slice, HM_FrameTail( f ) );
}

// a triangle's floor drawn in: its height where it's the highest at or under the slice
static void HM_Raster( const hmTri_t *t ) {
	const float scale = HM_SIZE / hm.span, top = hm.slice + HM_ABOVE;
	float px[3], py[3], minX, maxX, minY, maxY, area;
	int x0, x1, y0, y1;

	if ( t->v[0][2] > top && t->v[1][2] > top && t->v[2][2] > top )
		return;		// all of it over the slice: cut away
	for ( int i = 0; i < 3; i++ ) {
		px[i] = ( t->v[i][0] - hm.ox ) * scale;
		py[i] = ( hm.oy - t->v[i][1] ) * scale;
	}
	area = ( px[1] - px[0] ) * ( py[2] - py[0] ) - ( px[2] - px[0] ) * ( py[1] - py[0] );
	if ( fabsf( area ) < 1e-6f )
		return;
	minX = Q_min( px[0], Q_min( px[1], px[2] ) );
	maxX = Q_max( px[0], Q_max( px[1], px[2] ) );
	minY = Q_min( py[0], Q_min( py[1], py[2] ) );
	maxY = Q_max( py[0], Q_max( py[1], py[2] ) );
	x0 = Q_max( 0, (int)floorf( minX ) );
	x1 = Q_min( HM_SIZE - 1, (int)ceilf( maxX ) );
	y0 = Q_max( 0, (int)floorf( minY ) );
	y1 = Q_min( HM_SIZE - 1, (int)ceilf( maxY ) );
	for ( int y = y0; y <= y1; y++ ) {
		for ( int x = x0; x <= x1; x++ ) {
			const float sx = x + 0.5f, sy = y + 0.5f;
			const float w0 = ( ( px[1] - sx ) * ( py[2] - sy ) - ( px[2] - sx ) * ( py[1] - sy ) ) / area;
			const float w1 = ( ( px[2] - sx ) * ( py[0] - sy ) - ( px[0] - sx ) * ( py[2] - sy ) ) / area;
			const float w2 = 1.0f - w0 - w1;
			float z;

			if ( w0 < -0.001f || w1 < -0.001f || w2 < -0.001f )
				continue;
			z = w0 * t->v[0][2] + w1 * t->v[1][2] + w2 * t->v[2][2];
			if ( z > top )
				continue;
			{
				const int at = y * HM_SIZE + x;

				if ( z > hm.heights[at] ) {
					hm.heights[at] = z;
					hm.water[at] = (unsigned char)t->water;
				}
			}
		}
	}
}

static void HM_Keep( const char *map, int slice, qhandle_t picture );

// the heights coloured in, the edges found; the picture made
static void HM_Finish( void ) {
	std::vector<unsigned char> rgba( HM_SIZE * HM_SIZE * 4, 0 );
	const float none = -1.0e9f;

	for ( int y = 0; y < HM_SIZE; y++ ) {
		for ( int x = 0; x < HM_SIZE; x++ ) {
			const int at = y * HM_SIZE + x;
			const float z = hm.heights[at];
			unsigned char *p = &rgba[at * 4];
			qboolean edge = qfalse;
			float near;

			if ( z <= none )
				continue;
			// a neighbour with no floor, or one a step away: an edge
			for ( int d = 0; d < 4 && !edge; d++ ) {
				const int nx = x + ( d == 0 ) - ( d == 1 ), ny = y + ( d == 2 ) - ( d == 3 );
				float nz;

				if ( nx < 0 || ny < 0 || nx >= HM_SIZE || ny >= HM_SIZE ) {
					edge = qtrue;
					continue;
				}
				nz = hm.heights[ny * HM_SIZE + nx];
				if ( nz <= none || nz - z > HM_STEP )
					edge = qtrue;
			}
			near = 1.0f - Com_Clamp( 0.0f, 1.0f, ( hm.slice - z ) / HM_DEPTH );
			if ( edge ) {
				p[0] = (unsigned char)( 70 + 90 * near );
				p[1] = (unsigned char)( 150 + 80 * near );
				p[2] = (unsigned char)( 170 + 80 * near );
				p[3] = 255;
			} else if ( hm.water[at] ) {
				p[0] = (unsigned char)( 20 + 30 * near );
				p[1] = (unsigned char)( 50 + 50 * near );
				p[2] = (unsigned char)( 90 + 80 * near );
				p[3] = 235;
			} else {
				p[0] = (unsigned char)( 14 + 40 * near );
				p[1] = (unsigned char)( 42 + 70 * near );
				p[2] = (unsigned char)( 52 + 82 * near );
				p[3] = (unsigned char)( 150 + 90 * near );
			}
		}
	}
	HM_Keep( hm.key, hm.slice, HTML_PictureFromRgba( HM_Path( hm.info, hm.slice, &hm.frame ), rgba.data(), HM_SIZE, HM_SIZE ) );
	hm.next = -1;
	std::vector<float>().swap( hm.heights );
	std::vector<unsigned char>().swap( hm.water );
}

// a map's size and place: known, or read now (when nothing's being charted)
static const hmMap_t *HM_Info( const char *map ) {
	hmMap_t *oldest = &hm.maps[0];

	for ( int i = 0; i < HM_MAPS; i++ ) {
		if ( hm.maps[i].map[0] && !Q_stricmp( hm.maps[i].map, map ) ) {
			hm.maps[i].used = cls.realtime;
			return &hm.maps[i];
		}
		if ( hm.maps[i].used < oldest->used )
			oldest = &hm.maps[i];
	}
	if ( hm.next >= 0 )
		return NULL;		// another being charted: its triangles stay till it's done
	memset( oldest, 0, sizeof( *oldest ) );
	oldest->used = cls.realtime;
	HM_Read( map, oldest );
	return oldest;
}

static const hmPicture_t *HM_Kept( const char *map, int slice, qboolean nearest ) {
	const hmPicture_t *best = NULL;

	for ( int i = 0; i < HM_PICTURES; i++ ) {
		const hmPicture_t *p = &hm.pictures[i];

		if ( !p->picture || Q_stricmp( p->map, map ) )
			continue;
		if ( p->slice == slice )
			return p;
		if ( nearest && ( !best || abs( p->slice - slice ) < abs( best->slice - slice ) ) )
			best = p;
	}
	return best;
}

static void HM_Keep( const char *map, int slice, qhandle_t picture ) {
	hmPicture_t *oldest = &hm.pictures[0];

	if ( !picture )
		return;
	for ( int i = 1; i < HM_PICTURES; i++ ) {
		if ( hm.pictures[i].used < oldest->used )
			oldest = &hm.pictures[i];
	}
	Q_strncpyz( oldest->map, map, sizeof( oldest->map ) );
	oldest->slice = slice;
	oldest->picture = picture;
	oldest->used = cls.realtime;
}

qboolean CL_HoloMap_Want( const char *map, float sliceZ, const float *frame, holoMapView_t *out ) {
	const hmMap_t *info;
	const hmPicture_t *kept;
	const hmFrame_t f = HM_FrameOf( frame );
	char key[HM_KEY];
	int slice;

	memset( out, 0, sizeof( *out ) );
	if ( !map || !map[0] )
		return qfalse;
	info = HM_Info( map );
	if ( !info ) {
		out->charting = qtrue;		// waiting for another's chart to be done
		return qtrue;
	}
	if ( info->failed )
		return hmLocal ? qfalse : HM_RemoteWant( map, sliceZ, &f, out );
	Q_strncpyz( key, HM_Key( map, &f ), sizeof( key ) );
	out->originX = f.on ? f.x : info->originX;
	out->originY = f.on ? f.y : info->originY;
	out->span = f.on ? f.span : info->span;
	out->minZ = info->minZ;
	out->maxZ = info->maxZ;
	slice = HM_SliceOf( Com_Clamp( info->minZ, info->maxZ + HM_SLICE_STEP, sliceZ ) );

	// made this session, or before (on disk)
	if ( ( kept = HM_Kept( key, slice, qfalse ) ) != NULL ) {
		hm.pictures[kept - hm.pictures].used = cls.realtime;
		out->picture = kept->picture;
		out->slice = slice;
		HM_Offer( info, slice, &f, HM_Path( info, slice, &f ) );
		return qtrue;
	}
	{
		const qhandle_t cached = HTML_PictureFromRgba( HM_Path( info, slice, &f ), NULL, 0, 0 );

		if ( cached ) {
			HM_Offer( info, slice, &f, HM_Path( info, slice, &f ) );
			HM_Keep( key, slice, cached );
			out->picture = cached;
			out->slice = slice;
			return qtrue;
		}
	}
	// charted now: when nothing else is
	if ( hm.next < 0 ) {
		if ( Q_stricmp( hm.map, map ) && !HM_Read( map, (hmMap_t *)info ) )
			return qfalse;
		hm.info = info;
		hm.slice = slice;
		Q_strncpyz( hm.key, key, sizeof( hm.key ) );
		hm.frame = f;
		hm.ox = out->originX;
		hm.oy = out->originY;
		hm.span = out->span;
		hm.next = 0;
		hm.heights.assign( HM_SIZE * HM_SIZE, -2.0e9f );
		hm.water.assign( HM_SIZE * HM_SIZE, 0 );
	}
	// meanwhile another slice of it, if there's one
	if ( ( kept = HM_Kept( key, slice, qtrue ) ) != NULL ) {
		out->picture = kept->picture;
		out->slice = kept->slice;
	}
	out->charting = qtrue;
	out->progress = hm.info == info && !Q_stricmp( hm.key, key ) && !hm.tris.empty() && hm.next >= 0 ? hm.next / (float)hm.tris.size() : 0.0f;
	return qtrue;
}

// some of the charting, each frame; a map's triangles let go of a while after
void CL_HoloMap_Frame( void ) {
	int end;

	HM_ChartFrame();
	if ( hm.next < 0 || !hm.info ) {
		hm.next = -1;
		if ( hm.map[0] && cls.realtime - hm.idleSince > 30000 )
			HM_Forget();
		return;
	}
	hm.idleSince = cls.realtime;
	end = Q_min( (int)hm.tris.size(), hm.next + HM_TRIS_A_FRAME );
	for ( int i = hm.next; i < end; i++ )
		HM_Raster( &hm.tris[i] );
	hm.next = end;
	if ( hm.next >= (int)hm.tris.size() )
		HM_Finish();
}

// the maps installed, as "mp/ffa3" (without maps/ and .bsp)
int CL_HoloMap_List( char names[][MAX_QPATH], int max ) {
	int count = 0, n;
	char **list = FS_ListFiles( "maps", ".bsp", &n );

	for ( int i = 0; i < n && count < max; i++ ) {
		char name[MAX_QPATH];

		Q_strncpyz( name, list[i][0] == '/' ? list[i] + 1 : list[i], sizeof( name ) );
		COM_StripExtension( name, name, sizeof( name ) );
		if ( !name[0] )
			continue;
		Q_strncpyz( names[count++], name, MAX_QPATH );
	}
	FS_FreeFileList( list );
	return count;
}

qboolean CL_HoloMap_WantLocal( const char *map, float sliceZ, holoMapView_t *out ) {
	qboolean ok;

	hmLocal = qtrue;
	ok = CL_HoloMap_Want( map, sliceZ, NULL, out );
	hmLocal = qfalse;
	return ok;
}
