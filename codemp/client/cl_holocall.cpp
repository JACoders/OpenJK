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

// cl_holocall.cpp -- HoloCall: call another player, on any server, through C1B3R (c1b3r/holo.py); each
// shows to the other as a hologram, mirroring their moves, and what each says is read around it
//
// Calling: the datapad Chat's HoloCall in a conversation, or /holocall <name>. It rings the other's
// games (cmd:holo/ring); answered, each side sends its look and motion (/v2/holo/state: its model,
// its legs and torso animations by name, its turn), when they change and once a second, and C1B3R
// tells every game on the other's server (cmd:holo/state), so everyone there with the client draws
// the same hologram. Where it stands is the side it shows to's to say: in front of them to start,
// where they aim with /holocall here (/v2/holo/spot, told to every game on their server). What you
// say in chat in a call goes too (/v2/holo/say), read around the hologram as chat from it, by
// RPMod's chat range.
//
// A group call: a member adds others (/holocall add <account>, or Add to call in a conversation on the
// datapad's Chat), up to 6; each is a side, a letter. Members on our server are here in person: C1B3R
// sends us neither their holograms nor their words. The first member on a server places everyone
// else's holograms there, in an arc (Move it here). Leaving doesn't end it till one is left.
//
// Speaker (/holocall speaker, or the datapad's Speaker): what's said around you goes through too, so
// someone on another server can sit in on a class. C1B3R allows it only while the two are on
// different servers, so no server's chat comes back to it. Public chat your game hears from within
// cl_holocallSpeakerRange (a /me too; not yours, which goes already, nor comms, team chat or
// whispers) is sent on (/v2/holo/relay) and read around your hologram there as "<name> (through
// <you>)". Those lines come to the cgame as the client's own commands, never back through here.

#include "client.h"
#include "cl_datapad.h"
#include "cl_http.h"
#include "cl_presence.h"
#include "qcommon/cm_public.h"

#include <string>

#define HC_MAX_HOLOS		8		// a group call's 5, and others' calls on this server
#define HC_MAX_MEMBERS		6
#define HC_SHADER			"gfx/misc/blue_dmgshield"	// RPMod's hologram look (npc hologram normal); restyled by the JEDI hologram pack
#define HC_KEEPALIVE_MS		1000
#define HC_STATE_GAP_MS		200
#define HC_SPOT_AGAIN_MS	15000	// the spot told again, for those who came since
#define HC_GONE_MS			10000	// a hologram not heard from this long: gone
#define HC_RING_MS			30000
#define HC_AHEAD			80.0f	// a hologram this far in front of whom it shows to
#define HC_RELAY_QUEUE		8		// speaker lines waiting to go, one at a time

typedef struct {
	qboolean		used;
	int				call;
	char			side;					// whose: 'a' the caller, 'b' who was called
	char			model[MAX_QPATH];
	char			legs[48], torso[48];
	float			yaw, firstYaw;
	qboolean		haveYaw;
	vec3_t			spot;
	float			spotYaw;
	qboolean		haveSpot;
	int				heard;
	clLiveBody_t	body;
	qboolean		dropping;				// its call over: hidden, freed at the next frame's start
} hcHolo_t;

static struct {
	int			call;			// ours, 0 none
	char		side;			// ours in it
	qboolean	active, ringing, calling;
	int			since;			// the ring's or the call's start
	char		otherName[192], otherAccount[64];	// the other's (a group call's: the others' names)
	struct {
		char	side;
		char	name[64], account[64];
	}			members[HC_MAX_MEMBERS];
	int			numMembers;
	qboolean	knowsAll;		// told of ourselves: the members told before us were in it already
	qboolean	spotByHand;		// Move it here pressed: C1B3R's no said

	// ours, sent
	char		lastState[256];
	int			lastSent, spotSent;
	vec3_t		mySpot;			// where the other's hologram stands here
	float		mySpotYaw;
	qboolean	spotDue;

	char		message[160];
	int			messageTime;
	qhandle_t	font;

	// the speaker: ours and theirs on; what's heard near, waiting to go through
	qboolean	speaker, otherSpeaker, speakerWanted;
	char		relay[HC_RELAY_QUEUE][2][MAX_STRING_CHARS / 2];	// name, text
	int			relayHead, relayCount;
} hc;

static cvar_t *cl_holocallSpeakerRange;

static hcHolo_t hcHolos[HC_MAX_HOLOS];
static httpRequest_t hcActReq, hcStateReq, hcSpotReq, hcSayReq, hcSpeakerReq, hcRelayReq, hcAddReq;
static int hcActing;			// what hcActReq is: 1 call, 2 answer, 3 decline, 4 end

static void HC_Message( const char *text ) {
	Q_strncpyz( hc.message, text, sizeof( hc.message ) );
	hc.messageTime = cls.realtime;
	Com_Printf( "HoloCall: %s\n", text );
}

static void HC_Notice( const char *text, qboolean ring ) {
	char clean[MAX_STRING_CHARS];

	Q_strncpyz( clean, text, sizeof( clean ) );
	for ( char *c = clean; *c; c++ ) {
		if ( *c == '"' )
			*c = '\'';
	}
	if ( cls.state == CA_ACTIVE )
		CL_QueueCgameCommand( va( "info 6000 2 0 8 \":: %s" S_COLOR_WHITE " ::\"", clean ) );
	if ( ring && !Cvar_VariableIntegerValue( "cl_datapadSilent" ) ) {
		const char *tone = Cvar_VariableString( "cl_chatRingtone" );
		const sfxHandle_t sfx = tone[0] ? S_RegisterSound( tone ) : 0;

		if ( sfx )
			S_StartLocalSound( sfx, CHAN_LOCAL_SOUND );
	}
}

static qboolean HC_Post( httpRequest_t *req, const char *verb, const std::string &fields ) {
	const char *session = CL_Presence_Session();
	std::string body = "{\"session\":";

	if ( !session ) {
		HC_Message( "Not connected to C1B3R" );
		return qfalse;
	}
	if ( req->state == HTTP_BUSY )
		return qfalse;
	CL_Presence_Json( body, session );
	body += fields + "}";
	return CL_Presence_Post( req, va( "/v2/holo/%s", verb ), body );
}

static void HC_Reset( void ) {
	hc.call = 0;
	hc.active = hc.ringing = hc.calling = qfalse;
	hc.lastState[0] = '\0';
	hc.spotDue = qfalse;
	hc.speaker = hc.otherSpeaker = qfalse;
	hc.relayHead = hc.relayCount = 0;
	hc.numMembers = 0;
	hc.knowsAll = qfalse;
	hc.spotByHand = qfalse;
}

// a member's name by their side, NULL not known
static const char *HC_MemberName( char side ) {
	for ( int i = 0; i < hc.numMembers; i++ ) {
		if ( hc.members[i].side == side )
			return hc.members[i].name;
	}
	return NULL;
}

// who we're with, as shown: the others' names (kept as start said till members are known)
static void HC_OthersNamed( void ) {
	char names[sizeof( hc.otherName )] = "";

	for ( int i = 0; i < hc.numMembers; i++ ) {
		if ( hc.members[i].side == hc.side )
			continue;
		if ( names[0] )
			Q_strcat( names, sizeof( names ), S_COLOR_WHITE ", " );
		Q_strcat( names, sizeof( names ), hc.members[i].name );
	}
	if ( names[0] )
		Q_strncpyz( hc.otherName, names, sizeof( hc.otherName ) );
}

/*
===============================================================================

Holograms

===============================================================================
*/

static hcHolo_t *HC_Holo( int call, char side, qboolean make ) {
	hcHolo_t *free = NULL;

	for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
		if ( hcHolos[i].used && !hcHolos[i].dropping && hcHolos[i].call == call && hcHolos[i].side == side )
			return &hcHolos[i];
		if ( !hcHolos[i].used && !free )
			free = &hcHolos[i];
	}
	if ( !make || !free )
		return NULL;
	memset( free, 0, sizeof( *free ) );
	free->body.cfg = -1;
	free->used = qtrue;
	free->call = call;
	free->side = side;
	free->heard = cls.realtime;
	return free;
}

static void HC_FreeHolo( hcHolo_t *h ) {
	CL_Extras_FreeLiveBody( &h->body );
	memset( h, 0, sizeof( *h ) );
}

// the call's holograms gone: hidden now, let go of at the next frame's start (CL_HoloCall_Frame).
// Ended from the datapad's End, this is mid-frame: the renderer draws their bodies, already in this
// frame's scene, at its end, and freed then they crashed it
static void HC_FreeCall( int call ) {
	for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
		if ( hcHolos[i].used && hcHolos[i].call == call )
			hcHolos[i].dropping = qtrue;
	}
}

// in every main view: each hologram at its spot, turned as its player turns, in the hologram's look
void CL_HoloCall_AddToScene( const refdef_t *fd ) {
	const qhandle_t shader = re->RegisterShader( HC_SHADER );

	if ( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL | RDF_AUTOMAP ) || cls.state != CA_ACTIVE )
		return;
	for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
		hcHolo_t *h = &hcHolos[i];
		refEntity_t ent;
		vec3_t ang;

		if ( !h->used || h->dropping || !h->haveSpot || !h->model[0] )
			continue;
		if ( !CL_Extras_LiveBody( &h->body, h->model, h->legs[0] ? h->legs : "BOTH_STAND1", h->torso[0] ? h->torso : "BOTH_STAND1" ) )
			continue;
		VectorSet( ang, 0, AngleNormalize360( h->spotYaw + ( h->haveYaw ? h->yaw - h->firstYaw : 0.0f ) ), 0 );
		memset( &ent, 0, sizeof( ent ) );
		ent.reType = RT_MODEL;
		ent.ghoul2 = h->body.g2;
		VectorCopy( h->spot, ent.origin );
		VectorCopy( h->spot, ent.oldorigin );
		VectorCopy( h->spot, ent.lightingOrigin );
		VectorCopy( ang, ent.angles );
		AnglesToAxis( ang, ent.axis );
		ent.radius = 64.0f;
		ent.shaderRGBA[0] = ent.shaderRGBA[1] = ent.shaderRGBA[2] = ent.shaderRGBA[3] = 255;
		// as RPMod draws its holograms: the body as it is, the hologram's shell over it (the shell alone
		// in its place goes all white with the JEDI hologram pack)
		re->AddRefEntityToScene( &ent );
		if ( shader ) {
			ent.customShader = shader;
			re->AddRefEntityToScene( &ent );
		}
	}
}

/*
===============================================================================

What C1B3R tells: rings, starts, ends, states, spots and words

===============================================================================
*/

static float HC_MyYaw( void ) {
	return cl.snap.ps.viewangles[YAW];
}

// where the other side's hologram goes to start: a step in front of us, facing us
static void HC_PlaceInFront( void ) {
	vec3_t fwd, ang = { 0, HC_MyYaw(), 0 };

	AngleVectors( ang, fwd, NULL, NULL );
	VectorMA( cl.snap.ps.origin, HC_AHEAD, fwd, hc.mySpot );
	hc.mySpotYaw = AngleNormalize360( HC_MyYaw() + 180.0f );
	hc.spotDue = qtrue;
}

static void HC_Ring( int client, int call, const char *message ) {
	char text[MAX_STRING_CHARS], *bar;

	if ( client != cl.snap.ps.clientNum )
		return;
	Q_strncpyz( text, message, sizeof( text ) );
	bar = strchr( text, '|' );
	if ( bar )
		*bar = '\0';
	HC_Reset();
	hc.call = call;
	hc.side = 'b';
	hc.ringing = qtrue;
	hc.since = cls.realtime;
	Q_strncpyz( hc.otherName, text, sizeof( hc.otherName ) );
	Q_strncpyz( hc.otherAccount, bar ? bar + 1 : "", sizeof( hc.otherAccount ) );
	HC_Notice( va( "%s" S_COLOR_WHITE " is calling you (HoloCall): /holocall answer, or the datapad's Chat", hc.otherName ), qtrue );
}

void CL_HoloCall_Hook( char **argv, int argc, const char *message ) {
	const char *kind;
	int call;
	char side;
	hcHolo_t *h;

	if ( argc < 2 || CL_Presence_Replaying() )
		return;
	kind = argv[0];
	if ( !Q_stricmp( kind, "ring" ) ) {
		if ( argc >= 3 )
			HC_Ring( atoi( argv[1] ), atoi( argv[2] ), message );
		return;
	}
	call = atoi( argv[1] );
	side = argc >= 3 && argv[2][0] ? argv[2][0] : 0;
	if ( !Q_stricmp( kind, "start" ) ) {
		char text[MAX_STRING_CHARS], *bar;

		if ( call != hc.call )
			return;
		Q_strncpyz( text, message, sizeof( text ) );
		if ( ( bar = strchr( text, '|' ) ) != NULL )
			*bar = '\0';
		hc.active = qtrue;
		hc.ringing = hc.calling = qfalse;
		hc.since = cls.realtime;
		hc.side = side ? side : hc.side;
		Q_strncpyz( hc.otherName, text, sizeof( hc.otherName ) );
		hc.lastState[0] = '\0';
		HC_PlaceInFront();
		HC_Notice( va( "In a HoloCall with %s" S_COLOR_WHITE ": what you say in chat reaches them", hc.otherName ), qfalse );
		return;
	}
	if ( !Q_stricmp( kind, "end" ) ) {
		if ( call == hc.call ) {
			HC_Notice( va( "HoloCall with %s" S_COLOR_WHITE " over (%s)", hc.otherName[0] ? hc.otherName : "them", message[0] ? message : "ended" ), qfalse );
			HC_Reset();
		}
		HC_FreeCall( call );
		return;
	}
	if ( !Q_stricmp( kind, "declined" ) ) {
		char text[MAX_STRING_CHARS], *bar;

		if ( call != hc.call )
			return;
		Q_strncpyz( text, message, sizeof( text ) );
		if ( ( bar = strchr( text, '|' ) ) != NULL )
			*bar++ = '\0';
		HC_Notice( va( "%s" S_COLOR_WHITE " didn't join the HoloCall (%s)", text, bar && *bar ? bar : "no answer" ), qfalse );
		return;
	}
	if ( !side )
		return;
	if ( !Q_stricmp( kind, "member" ) ) {
		char text[MAX_STRING_CHARS], *bar;
		int i;

		if ( call != hc.call )
			return;
		Q_strncpyz( text, message, sizeof( text ) );
		if ( ( bar = strchr( text, '|' ) ) != NULL )
			*bar++ = '\0';
		for ( i = 0; i < hc.numMembers && hc.members[i].side != side; i++ )
			;
		if ( i == hc.numMembers ) {
			if ( hc.numMembers >= HC_MAX_MEMBERS )
				return;
			hc.numMembers++;
			// someone new: wherever we place the holograms, they're placed again, them among them
			if ( hc.active && side != hc.side ) {
				hc.spotDue = qtrue;
				if ( hc.knowsAll && hc.numMembers > 2 )
					HC_Notice( va( "%s" S_COLOR_WHITE " joined the HoloCall", text ), qfalse );
			}
		}
		if ( side == hc.side )
			hc.knowsAll = qtrue;		// C1B3R tells us of ourselves after those in it before us
		hc.members[i].side = side;
		Q_strncpyz( hc.members[i].name, text, sizeof( hc.members[i].name ) );
		Q_strncpyz( hc.members[i].account, bar ? bar : "", sizeof( hc.members[i].account ) );
		HC_OthersNamed();
		return;
	}
	if ( !Q_stricmp( kind, "left" ) ) {
		if ( call != hc.call )
			return;
		for ( int i = 0; i < hc.numMembers; i++ ) {
			if ( hc.members[i].side == side ) {
				hc.members[i] = hc.members[--hc.numMembers];
				break;
			}
		}
		// their hologram gone (let go of at the next frame's start)
		for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
			if ( hcHolos[i].used && hcHolos[i].call == call && hcHolos[i].side == side )
				hcHolos[i].dropping = qtrue;
		}
		HC_Notice( va( "%s" S_COLOR_WHITE " left the HoloCall", message[0] ? message : "Someone" ), qfalse );
		HC_OthersNamed();
		return;
	}
	if ( !Q_stricmp( kind, "speaker" ) ) {
		const qboolean on = (qboolean)( atoi( message ) != 0 );

		if ( call != hc.call || !hc.active )
			return;
		if ( side == hc.side ) {
			if ( on != hc.speaker )
				HC_Notice( on ? va( "Speaker on: what's said around you reaches %s", hc.otherName ) : "Speaker off", qfalse );
			hc.speaker = on;
			if ( !on )
				hc.relayCount = 0;
		} else {
			const char *who = HC_MemberName( side );

			HC_Notice( on ? va( "%s" S_COLOR_WHITE "'s speaker is on: what's said around them comes through", who ? who : hc.otherName )
				: va( "%s" S_COLOR_WHITE "'s speaker is off", who ? who : hc.otherName ), qfalse );
			hc.otherSpeaker = on;
		}
		return;
	}
	if ( !Q_stricmp( kind, "state" ) ) {
		char text[MAX_STRING_CHARS], *f[6];
		int n = 0;

		Q_strncpyz( text, message, sizeof( text ) );
		f[n++] = text;
		for ( char *p = text; *p && n < 6; p++ ) {
			if ( *p == '|' ) {
				*p = '\0';
				f[n++] = p + 1;
			}
		}
		if ( n < 6 || !( h = HC_Holo( call, side, qtrue ) ) )
			return;
		Q_strncpyz( h->model, f[0], sizeof( h->model ) );
		for ( char *p = h->model; *p; p++ ) {
			if ( *p == '!' )
				*p = '|';
		}
		Q_strncpyz( h->legs, f[1], sizeof( h->legs ) );
		Q_strncpyz( h->torso, f[2], sizeof( h->torso ) );
		h->yaw = (float)atof( f[5] );
		if ( !h->haveYaw ) {
			h->firstYaw = h->yaw;
			h->haveYaw = qtrue;
		}
		h->heard = cls.realtime;
		return;
	}
	if ( !Q_stricmp( kind, "spot" ) ) {
		if ( !( h = HC_Holo( call, side, qtrue ) ) )
			return;
		if ( sscanf( message, "%f %f %f %f", &h->spot[0], &h->spot[1], &h->spot[2], &h->spotYaw ) == 4 )
			h->haveSpot = qtrue;
		h->heard = cls.realtime;
		return;
	}
	if ( !Q_stricmp( kind, "say" ) ) {
		char text[MAX_STRING_CHARS], *bar, line[MAX_STRING_CHARS];
		float dist = 100000.0f;

		// our own words, back to us on a call within one server: said already
		if ( call == hc.call && side == hc.side )
			return;
		Q_strncpyz( text, message, sizeof( text ) );
		if ( !( bar = strchr( text, '|' ) ) )
			return;
		*bar = '\0';
		// our own call's: always heard, wherever its hologram is; another's on this server by how
		// far its hologram is, as any chat (the chat box's and the console's ranges)
		h = HC_Holo( call, side, qfalse );
		if ( call == hc.call )
			dist = 0.0f;
		else if ( h && h->haveSpot )
			dist = Distance( cl.snap.ps.origin, h->spot );
		else
			return;		// someone else's call, its hologram unknown here: not near
		Com_sprintf( line, sizeof( line ), S_COLOR_CYAN "[Holo] " S_COLOR_WHITE "%s" S_COLOR_WHITE "\x19: " S_COLOR_GREEN "%s", text, bar + 1 );
		for ( char *q = line; *q; q++ ) {
			if ( *q == '"' )
				*q = '\'';
		}
		if ( cls.state == CA_ACTIVE )
			CL_QueueCgameCommand( va( "chat \"%s\" %i", line, (int)dist ) );
	}
}

/*
===============================================================================

Calling, answering, ending

===============================================================================
*/

void CL_HoloCall_Start( const char *who ) {
	std::string fields = ",\"to\":";

	if ( hc.call ) {
		HC_Message( hc.active ? "You're in a HoloCall already: /holocall end" : "A HoloCall is ringing already" );
		return;
	}
	CL_Presence_Json( fields, who );
	if ( HC_Post( &hcActReq, "call", fields ) ) {
		hcActing = 1;
		Q_strncpyz( hc.otherAccount, who, sizeof( hc.otherAccount ) );
		HC_Message( va( "Calling %s...", who ) );
	}
}

static void HC_Answer( qboolean accept ) {
	if ( !hc.ringing ) {
		HC_Message( "No one is calling you" );
		return;
	}
	if ( HC_Post( &hcActReq, "answer", va( ",\"call\":%i,\"accept\":%s", hc.call, accept ? "true" : "false" ) ) ) {
		hcActing = accept ? 2 : 3;
		if ( !accept ) {
			HC_Reset();
			HC_Message( "Declined" );
		}
	}
}

static void HC_End( void ) {
	if ( !hc.call ) {
		HC_Message( "You're not in a HoloCall" );
		return;
	}
	HC_Post( &hcActReq, "end", va( ",\"call\":%i", hc.call ) );
	hcActing = 4;
	HC_FreeCall( hc.call );
	HC_Reset();
	HC_Message( "Hung up" );
}

// where we aim: the other's hologram stands there now (on the floor under it, or what we aim at)
static void HC_Here( void ) {
	vec3_t start, end, fwd, ang;
	trace_t tr;

	if ( !hc.active ) {
		HC_Message( "You're not in a HoloCall" );
		return;
	}
	VectorCopy( cl.snap.ps.origin, start );
	start[2] += cl.snap.ps.viewheight;
	VectorCopy( cl.snap.ps.viewangles, ang );
	AngleVectors( ang, fwd, NULL, NULL );
	VectorMA( start, 512.0f, fwd, end );
	CM_BoxTrace( &tr, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	// on the floor where it hit (a pedestal's top): stood there as a player stands, 24 up
	VectorCopy( tr.endpos, end );
	VectorCopy( tr.endpos, start );
	end[2] -= 256.0f;
	start[2] += 4.0f;
	CM_BoxTrace( &tr, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	VectorCopy( tr.endpos, hc.mySpot );
	hc.mySpot[2] += 24.0f;
	hc.mySpotYaw = AngleNormalize360( HC_MyYaw() + 180.0f );
	hc.spotDue = qtrue;
	hc.spotByHand = qtrue;
	HC_Message( hc.numMembers > 2 ? "The holograms moved where you aim" : va( "%s" S_COLOR_WHITE "'s hologram moved where you aim", hc.otherName ) );
}

// someone added to the call: they're rung, and join as they answer
void CL_HoloCall_Add( const char *who ) {
	std::string fields;

	if ( !hc.active ) {
		HC_Message( "You're not in a HoloCall: call one of them first" );
		return;
	}
	fields = va( ",\"call\":%i,\"to\":", hc.call );
	CL_Presence_Json( fields, who );
	if ( HC_Post( &hcAddReq, "add", fields ) )
		HC_Message( va( "Adding %s...", who ) );
	else
		HC_Message( "A moment: still adding the last one" );
}

qboolean CL_HoloCall_Active( void ) {
	return hc.active;
}

// that account in our call (or our call's other side, before members are known)
qboolean CL_HoloCall_Has( const char *account ) {
	if ( !hc.active )
		return qfalse;
	for ( int i = 0; i < hc.numMembers; i++ ) {
		if ( !Q_stricmp( hc.members[i].account, account ) )
			return qtrue;
	}
	return (qboolean)!Q_stricmp( hc.otherAccount, account );
}

// what we say in chat, in a call: to them too
void CL_HoloCall_Outgoing( const char *cmd ) {
	std::string fields = ",\"text\":";
	char text[MAX_STRING_CHARS];
	int len;

	if ( !hc.active || Q_stricmpn( cmd, "say ", 4 ) )
		return;
	Q_strncpyz( text, cmd + 4, sizeof( text ) );
	len = strlen( text );
	if ( len >= 2 && text[0] == '"' && text[len - 1] == '"' ) {
		text[len - 1] = '\0';
		memmove( text, text + 1, len - 1 );
	}
	if ( !text[0] )
		return;
	CL_Presence_Json( fields, text );
	if ( !HC_Post( &hcSayReq, "say", va( ",\"call\":%i%s", hc.call, fields.c_str() ) ) )
		HC_Message( "Not said to the call: a moment" );
}

// the speaker on or off: C1B3R says if it may be (only across servers), and tells both sides
static void HC_Speaker( qboolean on ) {
	if ( !hc.active ) {
		HC_Message( "You're not in a HoloCall" );
		return;
	}
	if ( HC_Post( &hcSpeakerReq, "speaker", va( ",\"call\":%i,\"on\":%s", hc.call, on ? "true" : "false" ) ) )
		hc.speakerWanted = on;
}

// a chat the server sends: with our speaker on, said near us in public, it goes through the call
void CL_HoloCall_ServerChat( void ) {
	const char *text, *num, *sep, *said;
	char name[MAX_STRING_CHARS / 2];
	float distance;
	int len;

	if ( !hc.active || !hc.speaker || strcmp( Cmd_Argv( 0 ), "chat" ) || Cmd_Argc() < 2 )
		return;
	text = Cmd_Argv( 1 );
	num = Cmd_Argc() >= 3 ? Cmd_Argv( 2 ) : "";
	if ( !( sep = strchr( text, '\x19' ) ) || CL_ChatIsMine( text ) )
		return;
	// RPMod's chat carries how far its sender is; a /me doesn't, so where they stand
	if ( isdigit( (unsigned char)num[0] ) )
		distance = (float)atoi( num );
	else if ( num[0] || !CL_ChatSenderDistance( text, &distance ) )
		return;
	if ( distance > cl_holocallSpeakerRange->value )
		return;
	// a whisper (^k) stays where it's whispered; a comm's over the radio, not in the room
	if ( Q_stristr( text, "^k" ) )
		return;
	len = (int)( sep - text );
	if ( len <= 0 || len >= (int)sizeof( name ) )
		return;
	Q_strncpyz( name, text, len + 1 );
	said = sep + 1;
	if ( *said == ':' )
		said++;
	while ( *said == ' ' )
		said++;
	if ( !*said || !Q_stricmpn( Q_CleanStr( va( "%s", text ) ), "comm-", 5 ) || !Q_stricmpn( Q_CleanStr( va( "%s", said ) ), "comm-", 5 ) )
		return;
	if ( hc.relayCount >= HC_RELAY_QUEUE )
		return;		// a flood: the rest of it doesn't go
	{
		const int at = ( hc.relayHead + hc.relayCount ) % HC_RELAY_QUEUE;

		Q_strncpyz( hc.relay[at][0], name, sizeof( hc.relay[at][0] ) );
		Q_strncpyz( hc.relay[at][1], said, sizeof( hc.relay[at][1] ) );
		hc.relayCount++;
	}
}

/*
===============================================================================

The frame

===============================================================================
*/

// our look and motion now: model|legs|torso|legs flip|torso flip|yaw
static void HC_State( char *out, int size ) {
	const int me = cl.snap.ps.clientNum;
	const int ofs = cl.gameState.stringOffsets[CS_PLAYERS + me];
	const char *legs = CL_EmotePreview_AnimName( cl.snap.ps.legsAnim ), *torso = CL_EmotePreview_AnimName( cl.snap.ps.torsoAnim );
	char model[MAX_QPATH];

	Q_strncpyz( model, ofs ? Info_ValueForKey( cl.gameState.stringData + ofs, "model" ) : "kyle", sizeof( model ) );
	// a model's skins by part ("model/head|torso|legs"): its | sent as !, the fields being |'s
	for ( char *p = model; *p; p++ ) {
		if ( *p == '|' )
			*p = '!';
	}
	Com_sprintf( out, size, "%s|%s|%s|%i|%i|%i", model, legs ? legs : "BOTH_STAND1", torso ? torso : "BOTH_STAND1",
		cl.snap.ps.legsFlip ? 1 : 0, cl.snap.ps.torsoFlip ? 1 : 0, ( (int)( HC_MyYaw() / 10.0f ) ) * 10 );
}

void CL_HoloCall_Frame( void ) {
	char why[160];

	// holograms of calls ended last frame: let go of now, before this frame's scene
	for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
		if ( hcHolos[i].used && hcHolos[i].dropping )
			HC_FreeHolo( &hcHolos[i] );
	}

	if ( HTTP_Poll( &hcActReq ) ) {
		const char *answer = HTTP_Answer( &hcActReq );

		if ( hcActReq.status == 200 && !strncmp( answer, "ok", 2 ) ) {
			if ( hcActing == 1 ) {
				const char *tab = strchr( answer, '\t' ), *tab2 = tab ? strchr( tab + 1, '\t' ) : NULL;

				hc.call = tab ? atoi( tab + 1 ) : 0;
				hc.side = 'a';
				hc.calling = (qboolean)( hc.call != 0 );
				hc.since = cls.realtime;
				if ( tab2 ) {
					Q_strncpyz( hc.otherName, tab2 + 1, sizeof( hc.otherName ) );
					for ( char *nl = strchr( hc.otherName, '\n' ); nl; nl = NULL )
						*nl = '\0';
				}
				HC_Message( va( "Ringing %s" S_COLOR_WHITE "...", hc.otherName ) );
			}
		} else {
			Q_strncpyz( why, hcActReq.status ? answer : "C1B3R didn't answer", sizeof( why ) );
			for ( char *nl = strchr( why, '\n' ); nl; nl = NULL )
				*nl = '\0';
			if ( hcActing == 1 || hcActing == 2 ) {
				HC_Reset();
				HC_Message( why );
			}
		}
		hcActing = 0;
	}
	HTTP_Poll( &hcStateReq );
	if ( HTTP_Poll( &hcSpotReq ) ) {
		// another member places the holograms on this server: said only when we asked by hand
		if ( hcSpotReq.status == 409 && hc.spotByHand )
			HC_Message( HTTP_Answer( &hcSpotReq ) );
		hc.spotByHand = qfalse;
	}
	if ( HTTP_Poll( &hcAddReq ) ) {
		const char *answer = HTTP_Answer( &hcAddReq );

		if ( hcAddReq.status == 200 && !strncmp( answer, "ok", 2 ) ) {
			const char *tab = strchr( answer, '\t' );
			char name[64];

			Q_strncpyz( name, tab ? tab + 1 : "them", sizeof( name ) );
			for ( char *nl = strchr( name, '\n' ); nl; nl = NULL )
				*nl = '\0';
			HC_Message( va( "Ringing %s" S_COLOR_WHITE "...", name ) );
		} else {
			HC_Message( hcAddReq.status ? answer : "C1B3R didn't answer" );
		}
	}
	if ( HTTP_Poll( &hcSayReq ) && hcSayReq.status != 200 ) {
		Q_strncpyz( why, hcSayReq.status ? HTTP_Answer( &hcSayReq ) : "C1B3R didn't answer", sizeof( why ) );
		HC_Message( why );
	}
	if ( HTTP_Poll( &hcSpeakerReq ) ) {
		if ( hcSpeakerReq.status == 200 )
			hc.speaker = hc.speakerWanted;		// as cmd:holo/speaker will say too
		else
			HC_Message( hcSpeakerReq.status ? HTTP_Answer( &hcSpeakerReq ) : "C1B3R didn't answer" );
	}
	if ( HTTP_Poll( &hcRelayReq ) && hcRelayReq.status == 409 ) {
		// the speaker turned off by C1B3R (come to one server): no more
		hc.speaker = qfalse;
		hc.relayCount = 0;
		HC_Message( HTTP_Answer( &hcRelayReq ) );
	}
	// what's heard near, through the call: one at a time
	if ( hc.active && hc.speaker && hc.relayCount && hcRelayReq.state != HTTP_BUSY ) {
		std::string fields = va( ",\"call\":%i,\"name\":", hc.call );

		CL_Presence_Json( fields, hc.relay[hc.relayHead][0] );
		fields += ",\"text\":";
		CL_Presence_Json( fields, hc.relay[hc.relayHead][1] );
		if ( HC_Post( &hcRelayReq, "relay", fields ) ) {
			hc.relayHead = ( hc.relayHead + 1 ) % HC_RELAY_QUEUE;
			hc.relayCount--;
		}
	}

	// a ring unanswered
	if ( ( hc.ringing || hc.calling ) && cls.realtime - hc.since > HC_RING_MS + 5000 ) {
		HC_Message( hc.ringing ? "Missed a HoloCall" : "No answer" );
		HC_Reset();
	}
	// ours sent: on a change, else now and then
	if ( hc.active && cls.state == CA_ACTIVE && cl.snap.valid ) {
		char state[256];

		HC_State( state, sizeof( state ) );
		if ( ( strcmp( state, hc.lastState ) && cls.realtime - hc.lastSent >= HC_STATE_GAP_MS ) || cls.realtime - hc.lastSent >= HC_KEEPALIVE_MS ) {
			std::string fields = va( ",\"call\":%i,\"data\":", hc.call );

			CL_Presence_Json( fields, state );
			if ( HC_Post( &hcStateReq, "state", fields ) ) {
				Q_strncpyz( hc.lastState, state, sizeof( hc.lastState ) );
				hc.lastSent = cls.realtime;
			}
		}
		if ( ( hc.spotDue || cls.realtime - hc.spotSent > HC_SPOT_AGAIN_MS )
			&& HC_Post( &hcSpotReq, "spot", va( ",\"call\":%i,\"spot\":\"%.1f %.1f %.1f %.1f\"", hc.call, hc.mySpot[0], hc.mySpot[1], hc.mySpot[2], hc.mySpotYaw ) ) ) {
			hc.spotDue = qfalse;
			hc.spotSent = cls.realtime;
		}
	}
	// holograms not heard from a while: gone
	for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
		if ( hcHolos[i].used && cls.realtime - hcHolos[i].heard > HC_GONE_MS )
			HC_FreeHolo( &hcHolos[i] );
	}
}

void CL_HoloCall_Disconnect( void ) {
	if ( hc.call && CL_Presence_Session() )
		HC_Post( &hcActReq, "end", va( ",\"call\":%i", hc.call ) );
	HC_Reset();
	for ( int i = 0; i < HC_MAX_HOLOS; i++ ) {
		if ( hcHolos[i].used )
			HC_FreeHolo( &hcHolos[i] );
	}
}

/*
===============================================================================

On screen: a line under the top right while in a call, and the datapad Chat's bar

===============================================================================
*/

// the call's line, right-aligned: its colour codes drawn as colours (RPMod's too), each run in its own
#define HC_LABEL_Y			300.0f		// under RPMod's own lines at the top right (class, XP, level, rank)

void CL_HoloCall_Draw( void ) {
	static const float color[4] = { 0.45f, 0.8f, 1.0f, 0.9f };
	char runs[16][128];
	float colors[16][4], total = 0.0f, x;
	int n = 0, len = 0, font;
	const char *text;

	if ( cls.state != CA_ACTIVE || !( hc.active || hc.ringing || hc.calling ) )
		return;
	if ( !hc.font )
		hc.font = re->RegisterFont( "arialnb" );
	font = hc.font ? hc.font : cls.menuFont;
	text = hc.active ? va( "HoloCall: %s^7", hc.otherName ) : hc.ringing ? va( "HoloCall from %s^7: /holocall answer", hc.otherName )
		: va( "Calling %s^7...", hc.otherName[0] ? hc.otherName : hc.otherAccount );
	memcpy( colors[0], color, sizeof( colors[0] ) );
	for ( const char *p = text; *p; p++ ) {
		const float *c = Con_TypedColor( p );

		if ( c ) {
			if ( len && n < 15 ) {
				runs[n][len] = '\0';
				n++;
				len = 0;
			}
			// ^7 back to the line's own colour, the others theirs
			if ( p[1] == '7' )
				memcpy( colors[n], color, sizeof( colors[n] ) );
			else {
				memcpy( colors[n], c, sizeof( float ) * 3 );
				colors[n][3] = color[3];
			}
			p++;
			continue;
		}
		if ( len < (int)sizeof( runs[0] ) - 1 )
			runs[n][len++] = *p;
	}
	runs[n][len] = '\0';
	n++;
	for ( int i = 0; i < n; i++ )
		total += re->Font_StrLenPixels( runs[i], font, 0.5f );
	x = SCREEN_WIDTH - 8 - total;
	for ( int i = 0; i < n; i++ ) {
		re->Font_DrawString( (int)x, (int)HC_LABEL_Y, runs[i], colors[i], font, -1, 0.5f );
		x += re->Font_StrLenPixels( runs[i], font, 0.5f );
	}
}

// on the datapad's Chat, over its page: a ring to answer, or the call going on; the height it took
float CL_HoloCall_DrawBar( float x, float y, float w ) {
	const float h = 34.0f;

	if ( !hc.ringing && !hc.active && !hc.calling )
		return 0.0f;
	DP_Fill( x, y, w, h, dpButtonHover );
	DP_Frame( x, y, w, h, dpWhite );
	DP_Text( x + 4, y + 3, w - 8, hc.active ? va( "In a HoloCall with %s%s", hc.otherName, hc.otherSpeaker ? S_COLOR_WHITE " (their speaker's on)" : "" ) : hc.ringing ? va( "%s is calling (HoloCall)", hc.otherName )
		: va( "Calling %s...", hc.otherName[0] ? hc.otherName : hc.otherAccount ), dpWhite, DP_Font(), 0.55f, qfalse );
	if ( hc.ringing ) {
		if ( DP_Button( x + 4, y + 16, w * 0.5f - 6, "Answer", qfalse ) )
			HC_Answer( qtrue );
		if ( DP_Button( x + w * 0.5f + 2, y + 16, w * 0.5f - 6, "Decline", qfalse ) )
			HC_Answer( qfalse );
	} else if ( hc.active ) {
		const float third = ( w - 16 ) / 3.0f;

		if ( DP_Button( x + 4, y + 16, third, "Move it here", qfalse ) )
			HC_Here();
		if ( DP_Button( x + 8 + third, y + 16, third, hc.speaker ? "Speaker: on" : "Speaker: off", hc.speaker ) )
			HC_Speaker( (qboolean)!hc.speaker );
		if ( DP_Button( x + 12 + third * 2, y + 16, third, "End", qfalse ) )
			HC_End();
	} else if ( DP_Button( x + 4, y + 16, w - 8, "Hang up", qfalse ) ) {
		HC_End();
	}
	return h + 4;
}

/*
===============================================================================

The command

===============================================================================
*/

static void HC_HoloCall_f( void ) {
	const char *arg = Cmd_Argv( 1 );

	if ( !Q_stricmp( arg, "answer" ) ) {
		HC_Answer( qtrue );
	} else if ( !Q_stricmp( arg, "decline" ) ) {
		HC_Answer( qfalse );
	} else if ( !Q_stricmp( arg, "end" ) || !Q_stricmp( arg, "hangup" ) ) {
		HC_End();
	} else if ( !Q_stricmp( arg, "here" ) ) {
		HC_Here();
	} else if ( !Q_stricmp( arg, "add" ) && Cmd_Argc() >= 3 ) {
		CL_HoloCall_Add( Cmd_ArgsFrom( 2 ) );
	} else if ( !Q_stricmp( arg, "speaker" ) ) {
		const char *how = Cmd_Argv( 2 );

		HC_Speaker( !Q_stricmp( how, "on" ) ? qtrue : !Q_stricmp( how, "off" ) ? qfalse : (qboolean)!hc.speaker );
	} else if ( !Q_stricmp( arg, "say" ) && Cmd_Argc() >= 3 ) {
		if ( !hc.active ) {
			HC_Message( "You're not in a HoloCall" );
			return;
		}
		{
			std::string fields = ",\"text\":";

			CL_Presence_Json( fields, Cmd_ArgsFrom( 2 ) );
			HC_Post( &hcSayReq, "say", va( ",\"call\":%i%s", hc.call, fields.c_str() ) );
		}
	} else if ( arg[0] ) {
		CL_HoloCall_Start( Cmd_ArgsFrom( 1 ) );
	} else {
		Com_Printf( "usage: holocall <account>          call that player (their RPMod account, as the datapad's Chat lists them)\n" );
		Com_Printf( "       holocall answer|decline     a call ringing\n" );
		Com_Printf( "       holocall add <account>      add someone to the call (6 at most)\n" );
		Com_Printf( "       holocall here               their hologram moved where you aim\n" );
		Com_Printf( "       holocall speaker [on|off]   what's said around you goes through too (only when you're on different servers)\n" );
		Com_Printf( "       holocall say <text>         said to the call only\n" );
		Com_Printf( "       holocall end                hang up\n" );
		if ( hc.call )
			Com_Printf( "%s\n", hc.active ? va( "In a HoloCall with %s", hc.otherName ) : hc.ringing ? va( "%s is calling", hc.otherName ) : "Calling..." );
	}
}

void CL_HoloCall_Init( void ) {
	memset( &hc, 0, sizeof( hc ) );
	cl_holocallSpeakerRange = Cvar_Get( "cl_holocallSpeakerRange", "512", CVAR_ARCHIVE_ND, "HoloCall's speaker: chat from up to this many units away goes through the call" );
	Cmd_AddCommand( "holocall", HC_HoloCall_f, "HoloCall: call another player, on any server, and see and talk to them as a hologram" );
}
