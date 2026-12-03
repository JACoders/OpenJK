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

// cl_telepathy.cpp -- telepathy: reach into another player's mind with the Force, on the same server,
// through C1B3R (c1b3r/telepathy.py). An idea from players
//
// /telepathy <player> reaches them, if they're within your Sense's reach (TP_Reach); they hear Sense's
// sound and accept or decline (/telepathy accept|decline). With a Mind Trick stronger than their Sense,
// /telepathy <player> force links you at once, with Mind Trick's sound; they can break it after a
// while. Then /telepathy say <text> thinks a line to them, read by them alone as [Mind] in the chat
// box, the console and the chat log, as clearly as the caller's Sense lets it through (C1B3R garbles
// it: a few words at 1, a short sentence at 2, all of it from 3). Either side's game ends the link
// when the other's out of reach a few seconds, so the reach holds both ways

#include "client.h"
#include "cl_http.h"
#include "cl_presence.h"
#include "cl_rpcinematic.h"

#include <string>

#define TP_RING_MS			30000			// as C1B3R's RING_SECONDS
#define TP_OUT_MS			5000			// the other out of reach this long: the link ends
#define TP_LABEL_Y			312.0f			// under HoloCall's line, at the top right
#define TP_RING_SOUND		"sound/weapons/force/see.mp3"
#define TP_FORCED_SOUND		"sound/weapons/force/distract.wav"
#define TP_END_SOUND		"sound/weapons/force/distractstop.wav"

static struct {
	int			link;				// 0 none
	qboolean	ringing;			// someone reaching us, to answer
	qboolean	reaching;			// we reached out, waiting
	qboolean	active;
	qboolean	forced;				// they forced their way in (or we did)
	int			other;				// their client number, -1 not known
	char		otherName[64];
	int			sense;				// the link's: the caller's Sense, its reach
	int			since;
	int			outSince;			// when they went out of reach, 0 in reach
	qhandle_t	font;
} tp;

static httpRequest_t tpActReq, tpSayReq;
static int tpActing;				// what tpActReq is: 1 reach, 2 answer, 3 end
static char tpSaid[512];			// the line on its way, shown once C1B3R took it

// how far a Sense reaches a mind, in map units; 0 the whole map
static float TP_Reach( int sense ) {
	static const float reach[] = { 0.0f, 600.0f, 1200.0f, 2500.0f, 5000.0f };

	return sense >= 5 ? 0.0f : reach[Com_Clampi( 1, 4, sense )];
}

static qboolean TP_InReach( int client, int sense ) {
	vec3_t at;
	const float reach = TP_Reach( sense );

	if ( client < 0 || !RC_EntityOrigin( client, at ) )
		return (qboolean)( reach == 0.0f );		// not seen: only the whole map's reach finds them
	return (qboolean)( reach == 0.0f || Distance( cl.snap.ps.origin, at ) <= reach );
}

static void TP_Line( const char *text ) {
	char line[MAX_STRING_CHARS];

	Q_strncpyz( line, text, sizeof( line ) );
	for ( char *q = line; *q; q++ ) {
		if ( *q == '"' )
			*q = '\'';
	}
	if ( cls.state == CA_ACTIVE )
		CL_QueueCgameCommand( va( "chat \"%s\" 0", line ) );
}

static void TP_Notice( const char *text, const char *sound ) {
	char clean[MAX_STRING_CHARS];

	Q_strncpyz( clean, text, sizeof( clean ) );
	for ( char *c = clean; *c; c++ ) {
		if ( *c == '"' )
			*c = '\'';
	}
	if ( cls.state == CA_ACTIVE )
		CL_QueueCgameCommand( va( "info 6000 2 0 8 \":: %s" S_COLOR_WHITE " ::\"", clean ) );
	Com_Printf( "Telepathy: %s\n", text );
	if ( sound ) {
		const sfxHandle_t sfx = S_RegisterSound( sound );

		if ( sfx )
			S_StartLocalSound( sfx, CHAN_LOCAL_SOUND );
	}
}

static void TP_Reset( void ) {
	tp.link = 0;
	tp.ringing = tp.reaching = tp.active = tp.forced = qfalse;
	tp.other = -1;
	tp.otherName[0] = '\0';
	tp.outSince = 0;
}

static qboolean TP_Post( httpRequest_t *req, const char *verb, const std::string &fields ) {
	const char *session = CL_Presence_Session();
	std::string body = "{\"session\":";

	if ( !session ) {
		Com_Printf( "Telepathy: not connected to C1B3R\n" );
		return qfalse;
	}
	if ( req->state == HTTP_BUSY )
		return qfalse;
	CL_Presence_Json( body, session );
	body += fields + "}";
	return CL_Presence_Post( req, va( "/v2/mind/%s", verb ), body );
}

// a player on this server by client number, or by their name (a part of it, colours aside, if only one has it)
static int TP_Find( const char *who ) {
	char want[MAX_NAME_LENGTH * 2], name[MAX_NAME_LENGTH * 2];
	int found = -1, count = 0;

	if ( !who[0] )
		return -1;
	if ( Q_isanumber( who ) ) {
		const int n = atoi( who );

		return n >= 0 && n < MAX_CLIENTS && cl.gameState.stringOffsets[CS_PLAYERS + n] ? n : -1;
	}
	Q_strncpyz( want, who, sizeof( want ) );
	Q_StripColor( want );
	Q_strlwr( want );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		const int ofs = cl.gameState.stringOffsets[CS_PLAYERS + i];

		if ( !ofs || i == cl.snap.ps.clientNum )
			continue;
		Q_strncpyz( name, Info_ValueForKey( cl.gameState.stringData + ofs, "n" ), sizeof( name ) );
		Q_StripColor( name );
		Q_strlwr( name );
		if ( !strcmp( name, want ) )
			return i;
		if ( strstr( name, want ) ) {
			found = i;
			count++;
		}
	}
	return count == 1 ? found : count > 1 ? -2 : -1;
}

static void TP_Reach_f( const char *who, qboolean force ) {
	const int sense = CL_Aura_SenseLevel();
	int n;

	if ( tp.link ) {
		Com_Printf( "Telepathy: your mind is already %s: /telepathy end first\n", tp.active ? "linked" : "reaching" );
		return;
	}
	n = TP_Find( who );
	if ( n == -2 ) {
		Com_Printf( "Telepathy: more than one player has \"%s\" in their name\n", who );
		return;
	}
	if ( n < 0 || n == cl.snap.ps.clientNum ) {
		Com_Printf( "Telepathy: no player \"%s\" here\n", who );
		return;
	}
	if ( sense < 1 ) {
		Com_Printf( "Telepathy: you need Force Sense to reach a mind\n" );
		return;
	}
	if ( !TP_InReach( n, sense ) ) {
		Com_Printf( "Telepathy: they're beyond your reach (Sense %i reaches %i units)\n", sense, (int)TP_Reach( sense ) );
		return;
	}
	if ( TP_Post( &tpActReq, "reach", va( ",\"to\":%i,\"force\":%s", n, force ? "true" : "false" ) ) ) {
		tpActing = 1;
		tp.other = n;
		tp.sense = sense;
		tp.forced = force;
	}
}

static void TP_Answer( qboolean accept ) {
	if ( !tp.ringing ) {
		Com_Printf( "Telepathy: no one is reaching your mind\n" );
		return;
	}
	if ( TP_Post( &tpActReq, "answer", va( ",\"link\":%i,\"accept\":%s", tp.link, accept ? "true" : "false" ) ) ) {
		tpActing = 2;
		if ( !accept ) {
			Com_Printf( "Telepathy: you closed your mind to %s\n", tp.otherName );
			TP_Reset();
		}
	}
}

static void TP_End( void ) {
	if ( !tp.link ) {
		Com_Printf( "Telepathy: your mind isn't linked\n" );
		return;
	}
	if ( TP_Post( &tpActReq, "end", va( ",\"link\":%i", tp.link ) ) )
		tpActing = 3;
}

static void TP_Say( const char *text ) {
	std::string fields;

	if ( !tp.active ) {
		Com_Printf( "Telepathy: your mind isn't linked to anyone\n" );
		return;
	}
	fields = va( ",\"link\":%i,\"text\":", tp.link );
	CL_Presence_Json( fields, text );
	if ( TP_Post( &tpSayReq, "say", fields ) )
		Q_strncpyz( tpSaid, text, sizeof( tpSaid ) );
}

// "name|sense" of a hook's message
static void TP_ReadWho( const char *message ) {
	const char *bar = strchr( message, '|' );

	Q_strncpyz( tp.otherName, message, bar ? Q_min( (int)sizeof( tp.otherName ), (int)( bar - message ) + 1 ) : (int)sizeof( tp.otherName ) );
	tp.sense = bar ? Com_Clampi( 1, 5, atoi( bar + 1 ) ) : 1;
}

void CL_Telepathy_Hook( char **argv, int argc, const char *message ) {
	const char *kind;
	int link;

	if ( argc < 2 || CL_Presence_Replaying() )
		return;
	kind = argv[0];
	link = atoi( argv[1] );
	if ( !Q_stricmp( kind, "ring" ) || !Q_stricmp( kind, "forced" ) ) {
		const qboolean forced = (qboolean)!Q_stricmp( kind, "forced" );

		if ( tp.link && tp.link != link )
			return;
		TP_Reset();
		tp.link = link;
		tp.other = argc >= 3 ? atoi( argv[2] ) : -1;
		tp.since = cls.realtime;
		TP_ReadWho( message );
		if ( forced ) {
			tp.active = tp.forced = qtrue;
			TP_Notice( va( "%s" S_COLOR_WHITE " forces their way into your mind (/telepathy end, once you can break free)", tp.otherName ), TP_FORCED_SOUND );
		} else if ( !TP_InReach( tp.other, tp.sense ) ) {
			// out of their reach, as this game sees them: closed
			tp.ringing = qtrue;
			TP_Answer( qfalse );
		} else {
			tp.ringing = qtrue;
			TP_Notice( va( "%s" S_COLOR_WHITE " reaches into your mind: /telepathy accept, or decline", tp.otherName ), TP_RING_SOUND );
		}
		return;
	}
	if ( link != tp.link )
		return;
	if ( !Q_stricmp( kind, "start" ) ) {
		tp.reaching = qfalse;
		tp.active = qtrue;
		tp.since = cls.realtime;
		if ( argc >= 3 )
			tp.other = atoi( argv[2] );
		TP_ReadWho( message );
		TP_Notice( va( "Your mind touches %s" S_COLOR_WHITE "'s: /telepathy say <text>", tp.otherName ), TP_RING_SOUND );
	} else if ( !Q_stricmp( kind, "declined" ) ) {
		TP_Notice( va( "%s" S_COLOR_WHITE " closed their mind to you", tp.otherName ), NULL );
		TP_Reset();
	} else if ( !Q_stricmp( kind, "end" ) ) {
		TP_Notice( va( "The link to %s" S_COLOR_WHITE "'s mind is gone (%s)", tp.otherName, message ), TP_END_SOUND );
		TP_Reset();
	} else if ( !Q_stricmp( kind, "say" ) ) {
		const char *bar = strchr( message, '|' );

		TP_Line( va( S_COLOR_MAGENTA "[Mind] " S_COLOR_WHITE "%s" S_COLOR_WHITE "\x19: " S_COLOR_CYAN "%s", tp.otherName, bar ? bar + 1 : message ) );
	}
}

void CL_Telepathy_Frame( void ) {
	if ( HTTP_Poll( &tpActReq ) ) {
		char *f[3] = { NULL };
		char buf[256];
		int n = 0;

		Q_strncpyz( buf, tpActReq.answer, sizeof( buf ) );
		for ( char *p = buf; p && n < 3; n++ ) {
			f[n] = p;
			p = strpbrk( p, "\t\n" );
			if ( p )
				*p++ = '\0';
		}
		if ( tpActReq.status != 200 ) {
			Com_Printf( "Telepathy: %s", tpActReq.answer[0] ? tpActReq.answer : "C1B3R didn't answer\n" );
			if ( tpActing == 1 )
				TP_Reset();
		} else if ( tpActing == 1 && n >= 3 ) {
			tp.link = atoi( f[1] );
			Q_strncpyz( tp.otherName, f[2], sizeof( tp.otherName ) );
			tp.since = cls.realtime;
			if ( tp.forced ) {
				tp.active = qtrue;
				TP_Notice( va( "You force your way into %s" S_COLOR_WHITE "'s mind: /telepathy say <text>", tp.otherName ), TP_FORCED_SOUND );
			} else {
				tp.reaching = qtrue;
				Com_Printf( "Telepathy: you reach for %s" S_COLOR_WHITE "'s mind...\n", tp.otherName );
			}
		} else if ( tpActing == 2 && tp.ringing ) {
			tp.ringing = qfalse;
			tp.active = qtrue;
			tp.since = cls.realtime;
			TP_Notice( va( "Your mind is open to %s" S_COLOR_WHITE ": /telepathy say <text>", tp.otherName ), NULL );
		}
		tpActing = 0;
	}
	if ( HTTP_Poll( &tpSayReq ) ) {
		if ( tpSayReq.status == 200 ) {
			char buf[1024], *got, *garbled;

			Q_strncpyz( buf, tpSayReq.answer, sizeof( buf ) );
			got = strchr( buf, '\t' );
			garbled = got ? strchr( got + 1, '\t' ) : NULL;
			if ( got )
				*got++ = '\0';
			if ( garbled )
				*garbled++ = '\0';
			TP_Line( va( S_COLOR_MAGENTA "[Mind] " S_COLOR_WHITE "You to %s" S_COLOR_WHITE "\x19: " S_COLOR_CYAN "%s", tp.otherName, tpSaid ) );
			if ( got && garbled && atoi( garbled ) )
				Com_Printf( S_COLOR_MAGENTA "[Mind] " S_COLOR_WHITE "they caught: %s\n", got );
		} else {
			Com_Printf( "Telepathy: %s", tpSayReq.answer[0] ? tpSayReq.answer : "C1B3R didn't answer\n" );
		}
	}
	if ( !tp.link || cls.state != CA_ACTIVE )
		return;
	// a ring unanswered, as C1B3R lets it go
	if ( ( tp.ringing || tp.reaching ) && cls.realtime - tp.since > TP_RING_MS + 2000 ) {
		Com_Printf( "Telepathy: no answer\n" );
		TP_Reset();
		return;
	}
	// out of reach a while: the link ends (a forced one can't be broken by who was forced, till C1B3R lets them)
	if ( tp.active ) {
		if ( TP_InReach( tp.other, tp.sense ) ) {
			tp.outSince = 0;
		} else if ( !tp.outSince ) {
			tp.outSince = cls.realtime;
		} else if ( cls.realtime - tp.outSince > TP_OUT_MS && tpActReq.state != HTTP_BUSY ) {
			tp.outSince = cls.realtime;
			Com_Printf( "Telepathy: %s is beyond the link's reach\n", tp.otherName );
			TP_End();
		}
	}
}

void CL_Telepathy_Draw( void ) {
	static const float color[4] = { 0.85f, 0.55f, 1.0f, 0.9f };
	char name[64];
	const char *text;
	int font;
	float w;

	if ( cls.state != CA_ACTIVE || !tp.link )
		return;
	if ( !tp.font )
		tp.font = re->RegisterFont( "arialnb" );
	font = tp.font ? tp.font : cls.menuFont;
	Q_strncpyz( name, tp.otherName, sizeof( name ) );
	Q_StripColor( name );
	text = tp.active ? va( "Mind linked: %s (/telepathy say)", name ) : tp.ringing ? va( "%s reaches your mind: /telepathy accept", name )
		: va( "Reaching for %s's mind...", name );
	w = re->Font_StrLenPixels( text, font, 0.5f );
	re->Font_DrawString( (int)( SCREEN_WIDTH - 8 - w ), (int)TP_LABEL_Y, text, color, font, -1, 0.5f );
}

void CL_Telepathy_Disconnect( void ) {
	TP_Reset();
}

static void TP_Telepathy_f( void ) {
	const char *arg = Cmd_Argv( 1 );

	if ( !Q_stricmp( arg, "accept" ) ) {
		TP_Answer( qtrue );
	} else if ( !Q_stricmp( arg, "decline" ) ) {
		TP_Answer( qfalse );
	} else if ( !Q_stricmp( arg, "end" ) ) {
		TP_End();
	} else if ( !Q_stricmp( arg, "say" ) && Cmd_Argc() >= 3 ) {
		TP_Say( Cmd_ArgsFrom( 2 ) );
	} else if ( arg[0] ) {
		const qboolean force = (qboolean)( Cmd_Argc() >= 3 && !Q_stricmp( Cmd_Argv( Cmd_Argc() - 1 ), "force" ) );
		char who[MAX_STRING_CHARS];

		Q_strncpyz( who, Cmd_ArgsFrom( 1 ), sizeof( who ) );
		if ( force )
			*strrchr( who, ' ' ) = '\0';
		TP_Reach_f( who, force );
	} else {
		const int sense = CL_Aura_SenseLevel();

		Com_Printf( "usage: telepathy <player> [force]   reach their mind (a name, part of one, or a client number); force: in at once,\n" );
		Com_Printf( "                                     if your Mind Trick is stronger than their Sense\n" );
		Com_Printf( "       telepathy accept|decline      someone reaching your mind\n" );
		Com_Printf( "       telepathy say <text>          a thought to them (as clear as the caller's Sense lets it)\n" );
		Com_Printf( "       telepathy end                 close the link\n" );
		Com_Printf( "Your Sense %i reaches %s.\n", sense, sense < 1 ? "no one" : sense >= 5 ? "the whole map" : va( "%i units", (int)TP_Reach( sense ) ) );
		if ( tp.link )
			Com_Printf( "%s %s\n", tp.active ? "Linked to" : tp.ringing ? "Reached by" : "Reaching", tp.otherName );
	}
}

void CL_Telepathy_Init( void ) {
	memset( &tp, 0, sizeof( tp ) );
	tp.other = -1;
	Cmd_AddCommand( "telepathy", TP_Telepathy_f, "Telepathy: reach another player's mind with Force Sense and think to them" );
}
