/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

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

#pragma once

// client.h -- primary header for client

#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "rd-common/tr_public.h"
#include "keys.h"
#include "snd_public.h"
#include "game/bg_public.h"
#include "cgame/cg_public.h"
#include "ui/ui_public.h"

#define	RETRANSMIT_TIMEOUT	3000	// time between connection packet retransmits

// file full of random crap that gets used to create ja_guid
#define QKEY_FILE "jakey"
#define QKEY_SIZE 2048

// Wind
extern vec3_t cl_windVec;

// snapshots are a view of the server at a given time
typedef struct clSnapshot_s {
	qboolean		valid;			// cleared if delta parsing was invalid
	int				snapFlags;		// rate delayed and dropped commands

	int				serverTime;		// server time the message is valid for (in msec)

	int				messageNum;		// copied from netchan->incoming_sequence
	int				deltaNum;		// messageNum the delta is from
	int				ping;			// time from when cmdNum-1 was sent to time packet was reeceived
	byte			areamask[MAX_MAP_AREA_BYTES];		// portalarea visibility bits

	int				cmdNum;			// the next cmdNum the server is expecting
	playerState_t	ps;						// complete information about the current player at this time
	playerState_t	vps; //vehicle I'm riding's playerstate (if applicable) -rww

	int				numEntities;			// all of the entities that need to be presented
	int				parseEntitiesNum;		// at the time of this snapshot

	int				serverCommandNum;		// execute all commands up to this before
											// making the snapshot current
} clSnapshot_t;



/*
=============================================================================

the clientActive_t structure is wiped completely at every
new gamestate_t, potentially several times during an established connection

=============================================================================
*/

typedef struct outPacket_s {
	int		p_cmdNumber;		// cl.cmdNumber when packet was sent
	int		p_serverTime;		// usercmd->serverTime when packet was sent
	int		p_realtime;			// cls.realtime when packet was sent
} outPacket_t;

// the parseEntities array must be large enough to hold PACKET_BACKUP frames of
// entities, so that when a delta compressed message arives from the server
// it can be un-deltad from the original
#define	MAX_PARSE_ENTITIES	( PACKET_BACKUP * MAX_SNAPSHOT_ENTITIES )

extern int g_console_field_width;

typedef struct clientActive_s {
	int			timeoutcount;		// it requres several frames in a timeout condition
									// to disconnect, preventing debugging breaks from
									// causing immediate disconnects on continue
	clSnapshot_t	snap;			// latest received from server

	int			serverTime;			// may be paused during play
	int			oldServerTime;		// to prevent time from flowing bakcwards
	int			oldFrameServerTime;	// to check tournament restarts
	int			serverTimeDelta;	// cl.serverTime = cls.realtime + cl.serverTimeDelta
									// this value changes as net lag varies
	qboolean	extrapolatedSnapshot;	// set if any cgame frame has been forced to extrapolate
									// cleared when CL_AdjustTimeDelta looks at it
	qboolean	newSnapshots;		// set on parse of any valid packet

	gameState_t	gameState;			// configstrings
	char		mapname[MAX_QPATH];	// extracted from CS_SERVERINFO

	int			parseEntitiesNum;	// index (not anded off) into cl_parse_entities[]

	int			mouseDx[2], mouseDy[2];	// added to by mouse events
	int			mouseIndex;
	int			joystickAxis[MAX_JOYSTICK_AXIS];	// set by joystick events

	// cgame communicates a few values to the client system
	int			cgameUserCmdValue;	// current weapon to add to usercmd_t
	vec3_t		cgameViewAngleForce;
	int			cgameViewAngleForceTime;
	float		cgameSensitivity;

	int			cgameForceSelection;
	int			cgameInvenSelection;

	qboolean	gcmdSendValue;
	qboolean	gcmdSentValue;
	byte		gcmdValue;

	// cmds[cmdNumber] is the predicted command, [cmdNumber-1] is the last
	// properly generated command
	usercmd_t	cmds[CMD_BACKUP];	// each mesage will send several old cmds
	int			cmdNumber;			// incremented each frame, because multiple
									// frames may need to be packed into a single packet

	outPacket_t	outPackets[PACKET_BACKUP];	// information about each packet we have sent out

	// the client maintains its own idea of view angles, which are
	// sent to the server each frame.  It is cleared to 0 upon entering each level.
	// the server sends a delta each frame which is added to the locally
	// tracked view angles to account for standing on rotating objects,
	// and teleport direction changes
	vec3_t		viewangles;

	int			serverId;			// included in each client message so the server
												// can tell if it is for a prior map_restart
	// big stuff at end of structure so most offsets are 15 bits or less
	clSnapshot_t	snapshots[PACKET_BACKUP];

	entityState_t	entityBaselines[MAX_GENTITIES];	// for delta compression when not in previous frame

	entityState_t	parseEntities[MAX_PARSE_ENTITIES];

	char			*mSharedMemory;
} clientActive_t;

extern	clientActive_t		cl;

#define MAX_HEIGHTMAP_SIZE	16000

typedef struct
{
	int			mType;
	int			mSide;
	vec3_t		mOrigin;

} rmAutomapSymbol_t;

#define	MAX_AUTOMAP_SYMBOLS	512

/*
=============================================================================

the clientConnection_t structure is wiped when disconnecting from a server,
either to go to a full screen console, play a demo, or connect to a different server

A connection can be to either a server through the network layer or a
demo through a file.

=============================================================================
*/


typedef struct clientConnection_s {

	int			clientNum;
	int			lastPacketSentTime;			// for retransmits during connection
	int			lastPacketTime;				// for timeouts

	netadr_t	serverAddress;
	int			connectTime;				// for connection retransmits
	int			connectPacketCount;			// for display on connection dialog
	char		serverMessage[MAX_STRING_TOKENS];	// for display on connection dialog

	int			challenge;					// from the server to use for connecting
	int			checksumFeed;				// from the server for checksum calculations

	// these are our reliable messages that go to the server
	int			reliableSequence;
	int			reliableAcknowledge;		// the last one the server has executed
	char		reliableCommands[MAX_RELIABLE_COMMANDS][MAX_STRING_CHARS];

	// server message (unreliable) and command (reliable) sequence
	// numbers are NOT cleared at level changes, but continue to
	// increase as long as the connection is valid

	// message sequence is used by both the network layer and the
	// delta compression layer
	int			serverMessageSequence;

	// reliable messages received from server
	int			serverCommandSequence;
	int			lastExecutedServerCommand;		// last server command grabbed or executed with CL_GetServerCommand
	char		serverCommands[MAX_RELIABLE_COMMANDS][MAX_STRING_CHARS];

	// file transfer from server
	fileHandle_t download;
	char		downloadTempName[MAX_OSPATH];
	char		downloadName[MAX_OSPATH];
	int			downloadNumber;
	int			downloadBlock;	// block we are waiting for
	int			downloadCount;	// how many bytes we got
	int			downloadSize;	// how many bytes we got
	char		downloadList[MAX_INFO_STRING]; // list of paks we need to download
	qboolean	downloadRestart;	// if true, we need to do another FS_Restart because we downloaded a pak
	qboolean	downloadMenuActive;
	qboolean	downloadWaitingOnUser;
	qboolean	downloadFinished;
	int			downloadTime;

	// demo information
	char		demoName[MAX_QPATH];
	qboolean	spDemoRecording;
	qboolean	demorecording;
	qboolean	demoplaying;
	qboolean	demowaiting;	// don't record until a non-delta message is received
	qboolean	firstDemoFrameSkipped;
	fileHandle_t	demofile;

	int			timeDemoFrames;		// counter of rendered frames
	int			timeDemoStart;		// cls.realtime before first frame
	int			timeDemoBaseTime;	// each frame will be at this time + frameNum * 50

	float		aviVideoFrameRemainder;
	float		aviSoundFrameRemainder;

	// big stuff at end of structure so most offsets are 15 bits or less
	netchan_t	netchan;
} clientConnection_t;

extern	clientConnection_t clc;

/*
==================================================================

the clientStatic_t structure is never wiped, and is used even when
no client connection is active at all

==================================================================
*/

typedef struct ping_s {
	netadr_t	adr;
	int			start;
	int			time;
	char		info[MAX_INFO_STRING];
} ping_t;

typedef struct serverInfo_s {
	netadr_t	adr;
	char	  	hostName[MAX_NAME_LENGTH];
	char	  	mapName[MAX_NAME_LENGTH];
	char	  	game[MAX_NAME_LENGTH];
	int			netType;
	int			gameType;
	int		  	clients;
	int		  	maxClients;
	int			minPing;
	int			maxPing;
	int			ping;
	qboolean	visible;
	qboolean	needPassword;
	int			trueJedi;
	int			weaponDisable;
	int			forceDisable;
	int			humans, bots;
} serverInfo_t;

typedef struct clientStatic_s {
	connstate_t	state;				// connection status

	char		servername[MAX_OSPATH];		// name of server from original connect (used by reconnect)

	// when the server clears the hunk, all of these must be restarted
	qboolean	rendererStarted;
	qboolean	soundStarted;
	qboolean	soundRegistered;
	qboolean	uiStarted;
	qboolean	cgameStarted;

	int			framecount;
	int			frametime;			// msec since last frame

	int			realtime;			// ignores pause
	int			realFrametime;		// ignoring pause, so console always works

	int			numlocalservers;
	serverInfo_t	localServers[MAX_OTHER_SERVERS];

	int			numglobalservers;
	serverInfo_t  globalServers[MAX_GLOBAL_SERVERS];
	// additional global servers
	int			numGlobalServerAddresses;
	netadr_t		globalServerAddresses[MAX_GLOBAL_SERVERS];

	int			numfavoriteservers;
	serverInfo_t	favoriteServers[MAX_OTHER_SERVERS];

	int pingUpdateSource;		// source currently pinging or updating

	// update server info
	netadr_t	updateServer;
	char		updateChallenge[MAX_TOKEN_CHARS];
	char		updateInfoString[MAX_INFO_STRING];

	netadr_t	authorizeServer;

	// rendering info
	glconfig_t	glconfig;
	qhandle_t	charSetShader;
	qhandle_t	whiteShader;
	qhandle_t	consoleShader;
	int			consoleFont;

	// Cursor
	qboolean	cursorActive;
	qhandle_t	cursorShader;
	int			cursorX;
	int			cursorY;

	// Engine menu
	int			menuFont;

	// cl_ratioFix: how much narrower than 640 wide the screen's 640x480 is, 1 if not at all
	float		widthRatioCoef;
} clientStatic_t;

#define	CON_TEXTSIZE	0x30000 //was 32768
#define	NUM_CON_TIMES	4

typedef union {
	struct {
		unsigned char	color;
		char			character;
		unsigned char	fade;		// 0 drawn solid, up to 255 see-through (chat from far away)
		unsigned char	unused;
	} f;
	unsigned int	compare;
} conChar_t;

typedef struct {
	qboolean	initialized;

	conChar_t	text[CON_TEXTSIZE];
	int		current;		// line where next message will be printed
	int		x;				// offset in current line for next print
	int		display;		// bottom of console displays this line

	int 	linewidth;		// characters across screen
	int		rowwidth;		// timestamp, text and line wrap character
	int		totallines;		// total lines in console scrollback

	int		charWidth;		// Scaled console character width
	int		charHeight;		// Scaled console character height

	float	xadjust;		// for wide aspect screens
	float	yadjust;		// for wide aspect screens

	float	displayFrac;	// aproaches finalFrac at scr_conspeed
	float	finalFrac;		// 0.0 to 1.0 lines of console to display

	int		vislines;		// in scanlines

	int		times[NUM_CON_TIMES];	// cls.realtime time the line was generated
								// for transparent notify lines
	vec4_t	color;

	unsigned char	fade;	// what CL_ConsolePrint fades the text with, set by Con_SetPrintFade
} console_t;

extern	clientStatic_t		cls;

extern	cvar_t	*cl_ratioFix;

extern	refexport_t		*re;		// interface to refresh .dll

//
// cvars
//
extern	cvar_t	*cl_nodelta;
extern	cvar_t	*cl_debugMove;
extern	cvar_t	*cl_noprint;
extern	cvar_t	*cl_timegraph;
extern	cvar_t	*cl_maxpackets;
extern	cvar_t	*cl_packetdup;
extern	cvar_t	*cl_shownet;
extern	cvar_t	*cl_showSend;
extern	cvar_t	*cl_timeNudge;
extern	cvar_t	*cl_showTimeDelta;
extern	cvar_t	*cl_freezeDemo;

extern	cvar_t	*cl_yawspeed;
extern	cvar_t	*cl_pitchspeed;
extern	cvar_t	*cl_run;
extern	cvar_t	*cl_crouch;
extern	cvar_t	*cl_anglespeedkey;

extern	cvar_t	*cl_sensitivity;
extern	cvar_t	*cl_freelook;

extern	cvar_t	*cl_mouseAccel;
extern	cvar_t	*cl_mouseAccelOffset;
extern	cvar_t	*cl_mouseAccelStyle;
extern	cvar_t	*cl_showMouseRate;

extern	cvar_t	*m_pitchVeh;
extern	cvar_t	*m_pitch;
extern	cvar_t	*m_yaw;
extern	cvar_t	*m_forward;
extern	cvar_t	*m_side;
extern	cvar_t	*m_filter;

extern	cvar_t	*cl_timedemo;
extern	cvar_t	*cl_aviFrameRate;
extern	cvar_t	*cl_aviMotionJpeg;
extern	cvar_t	*cl_avi2GBLimit;

extern	cvar_t	*cl_forceavidemo;

extern	cvar_t	*cl_activeAction;

extern	cvar_t	*cl_allowDownload;
extern	cvar_t	*cl_allowAltEnter;
extern	cvar_t	*cl_conXOffset;
extern	cvar_t	*cl_inGameVideo;

extern	cvar_t	*cl_consoleKeys;
extern	cvar_t	*cl_consoleUseScanCode;
extern	cvar_t	*cl_consoleTildeKey;
extern	cvar_t	*cl_consoleShiftRequirement;

extern  cvar_t  *cl_lanForcePackets;

extern	cvar_t	*cl_drawRecording;

extern	cvar_t	*cl_reconnectArgs;

//=================================================

//
// cl_main
//

void CL_Init (void);
void CL_FlushMemory(void);
void CL_ShutdownAll( qboolean shutdownRef );
void CL_AddReliableCommand( const char *cmd, qboolean isDisconnectCmd );

void CL_StartHunkUsers( void );

qboolean CL_GetSnapshot( int snapshotNumber, snapshot_t *snapshot );
qboolean CL_GetDefaultState( int index, entityState_t *state );
qboolean CL_GetServerCommand( int serverCommandNumber );
qboolean CL_GetUserCmd( int cmdNumber, usercmd_t *ucmd );
void CL_SetUserCmdValue( int userCmdValue, float sensitivityScale, float mPitchOverride, float mYawOverride, float mSensitivityOverride, int fpSel, int invenSel );

void CL_Disconnect_f (void);
void CL_GetChallengePacket (void);
void CL_Vid_Restart_f( void );
void CL_Snd_Restart_f (void);
void CL_StartDemoLoop( void );
void CL_NextDemo( void );
void CL_ReadDemoMessage( void );

void CL_InitDownloads(void);
void CL_NextDownload(void);

void CL_GetPing( int n, char *buf, int buflen, int *pingtime );
void CL_GetPingInfo( int n, char *buf, int buflen );
void CL_ClearPing( int n );
int CL_GetPingQueueCount( void );

void CL_InitRef( void );

int CL_ServerStatus( const char *serverAddress, char *serverStatusString, int maxLen );

qboolean CL_CheckPaused(void);

void CL_DrawEngineMenus( void );
void CL_UpdateCursorPosition( int dx, int dy );
void CL_CursorButton( int key );

//
// cl_input
//
typedef struct kbutton_s {
	int			down[2];		// key nums holding it down
	unsigned	downtime;		// msec timestamp
	unsigned	msec;			// msec down this frame if both a down and up happened
	qboolean	active;			// current state
	qboolean	wasPressed;		// set when down, not cleared when up
} kbutton_t;

void CL_InitInput (void);
void CL_ShutdownInput(void);
void CL_SendCmd (void);
void CL_ClearState (void);

void CL_WritePacket( void );

float CL_KeyState (kbutton_t *key);
const char *Key_KeynumToString( int keynum/*, qboolean bTranslate */ ); //note: translate is only called for menu display not configs

//
// cl_parse.c
//
extern int cl_connectedToPureServer;
extern int cl_connectedToCheatServer;

void CL_SystemInfoChanged( void );
void CL_ParseServerMessage( msg_t *msg );

//====================================================================

void	CL_ServerInfoPacket( const netadr_t *from, msg_t *msg );
void	CL_LocalServers_f( void );
void	CL_GlobalServers_f( void );
void	CL_FavoriteServers_f( void );
void	CL_Ping_f( void );
qboolean CL_UpdateVisiblePings_f( int source );


//
// console
//

void Con_CheckResize (void);
void Con_Init (void);
void Con_Shutdown(void);
void Con_Clear_f (void);
void Con_ToggleConsole_f (void);
void Con_DrawNotify (void);
void Con_ClearNotify (void);
void Con_SetPrintFade( int fade );
void Con_RunConsole (void);
void Con_DrawConsole (void);
void Con_FontsLost( void );
const char *Con_FontName( int index );
int Con_NumFonts( void );
void Con_PageUp( void );
void Con_PageDown( void );
void Con_Top( void );
void Con_Bottom( void );
void Con_Close( void );
qboolean Con_MouseMove( int dx, int dy );
qboolean Con_MouseKey( int key, qboolean down, qboolean shift );
qboolean Con_KeyEvent( int key, int lower, qboolean ctrl, qboolean shift );
qboolean Con_CharEvent( int ch );
qboolean Con_FindEscape( void );
void Con_MouseReset( void );


//
// cl_scrn.c
//
void	SCR_Init (void);
void	SCR_UpdateScreen (void);

void	SCR_DebugGraph (float value, int color);

int		SCR_GetBigStringWidth( const char *str );	// returns in virtual 640x480 coordinates

void	SCR_FillRect( float x, float y, float width, float height,
					 const float *color );
void	SCR_DrawPic( float x, float y, float width, float height, qhandle_t hShader );
void	SCR_DrawNamedPic( float x, float y, float width, float height, const char *picname );

void	SCR_DrawBigString( int x, int y, const char *s, float alpha, qboolean noColorEscape );			// draws a string with embedded color control characters with fade
void	SCR_DrawBigStringColor( int x, int y, const char *s, vec4_t color, qboolean noColorEscape );	// ignores embedded color control characters
void	SCR_DrawSmallStringExt( int x, int y, const char *string, float *setColor, qboolean forceColor, qboolean noColorEscape );
const float *Con_TypedColor( const char *p );
void	SCR_DrawChar( int x, int y, float size, int ch );
void	SCR_DrawSmallChar( int x, int y, int ch );


//
// cl_cin.c
//

void CL_PlayCinematic_f( void );
void SCR_DrawCinematic (void);
void SCR_RunCinematic (void);
void SCR_StopCinematic (void);
int CIN_PlayCinematic( const char *arg0, int xpos, int ypos, int width, int height, int bits);
e_status CIN_StopCinematic(int handle);

// cl_cin_video.cpp
typedef struct cinVideo_s cinVideo_t;
cinVideo_t *CIN_VideoOpen( const char *name );
void CIN_VideoClose( cinVideo_t *v );
int CIN_VideoWidth( const cinVideo_t *v );
int CIN_VideoHeight( const cinVideo_t *v );
byte *CIN_VideoBuffer( const cinVideo_t *v );
qboolean CIN_VideoUpdate( cinVideo_t *v, double time, qboolean silent, qboolean *newFrame );
void CIN_VideoRewind( cinVideo_t *v );
qboolean CIN_DecodeImage( const byte *data, int len, byte **rgba, int *width, int *height );	// a WebP picture, by FFmpeg

e_status CIN_RunCinematic (int handle);
void CIN_DrawCinematic (int handle);
void CIN_SetExtents (int handle, int x, int y, int w, int h);
void CIN_SetLooping (int handle, qboolean loop);
void CIN_UploadCinematic(int handle);
void CIN_CloseAllVideos(void);
qboolean CIN_PlayingWithSound( void );

//
// cl_cgame.c
//
void CL_InitCGame( void );
void CL_ShutdownCGame( void );
qboolean CL_GameCommand( void );
void CL_CGameRendering( stereoFrame_t stereo );
void CL_SetCGameTime( void );
void CL_FirstSnapshot( void );
void CL_ShaderStateChanged(void);

//
// cl_ui.c
//
void CL_InitUI( void );
void CL_ShutdownUI( void );
int Key_GetCatcher( void );
void Key_SetCatcher( int catcher );
void LAN_LoadCachedServers();
void LAN_SaveServersToCache();


//
// cl_net_chan.c
//
void CL_Netchan_Transmit( netchan_t *chan, msg_t* msg);	//int length, const byte *data );
void CL_Netchan_TransmitNextFragment( netchan_t *chan );
qboolean CL_Netchan_Process( netchan_t *chan, msg_t *msg );

//
// cl_modelmanager.cpp
//
#define KEYCATCH_MODELMANAGER	0x0010	// engine only, the model manager owns keyboard and mouse

void CL_ModelManager_Init( void );
void CL_ModelManager_Shutdown( void );
void CL_ModelManager_f( void );
qboolean CL_ModelManager_Active( void );
void CL_ModelManager_Close( void );
void CL_ModelManager_OpenForStory( void );
qboolean CL_ModelManager_Pick( void ( *done )( const char *path, void *ctx ), void *ctx );	// the browser alone: a model chosen for another tool
void CL_ModelManager_KeyEvent( int key, qboolean down );
void CL_ModelManager_CharEvent( int ch );
void CL_ModelManager_MouseEvent( int dx, int dy );
void CL_ModelManager_Escape( void );
void CL_ModelManager_Frame( void );
qboolean CL_ModelManager_FilterEntity( const refEntity_t *ent );
void CL_ModelManager_RenderScene( const refdef_t *fd );
qboolean CL_ModelManager_Camera( vec3_t origin, vec3_t angles );
qboolean CL_ModelManager_ServerPrint( const char *text );
// RPMod 0.5.2 lists: "targetname: X" and "[state]" cut off a list line, the targetname kept
void CL_RpListSuffix( char *line, char *targetname, int size );
// why a name can't be an rpmodel or rpeffect targetname, NULL when it can
const char *CL_RpTargetnameProblem( const char *name, qboolean effect );
void CL_ModelManager_Draw( void );

//
// cl_npcmanager.cpp
//
#define KEYCATCH_NPCMANAGER		0x0020	// engine only, the NPC manager owns keyboard and mouse
#define KEYCATCH_SHADERMANAGER	0x0040	// engine only, the shader manager owns keyboard and mouse
#define KEYCATCH_EFFECTMANAGER	0x0080	// engine only, the effect manager owns keyboard and mouse
#define KEYCATCH_STORYTELLER	0x0100	// engine only, the storyteller owns keyboard and mouse
#define KEYCATCH_CINEDITOR		0x0200	// engine only, the camera editor owns keyboard and mouse
#define KEYCATCH_MAPEDITOR		0x0400	// engine only, the map editor owns keyboard and mouse
#define KEYCATCH_SOUNDMANAGER	0x0800	// engine only, the sound or the music manager owns keyboard and mouse
#define KEYCATCH_RADIALMENU		0x1000	// engine only, the radial menus' settings own keyboard and mouse
#define KEYCATCH_LANGUAGES		0x2000	// engine only, the languages window owns keyboard and mouse
#define KEYCATCH_CONSETTINGS	0x4000	// engine only, the console settings window owns keyboard and mouse
#define KEYCATCH_ANIMMANAGER	0x8000	// engine only, the animation manager owns keyboard and mouse
#define KEYCATCH_PRESETS		0x10000	// engine only, the presets own keyboard and mouse
#define KEYCATCH_FEEDBACK		0x20000	// engine only, the feedback window owns keyboard and mouse
#define KEYCATCH_ASSETMANAGER	0x40000	// engine only, the asset manager owns keyboard and mouse
#define KEYCATCH_SPECIALMOVES	0x80000	// engine only, the special moves menu owns keyboard and mouse
#define KEYCATCH_CHATLOG		0x100000	// engine only, the chat log window owns keyboard and mouse
#define KEYCATCH_DATAPAD		0x200000	// engine only, the datapad, open, owns keyboard and mouse
#define KEYCATCH_ESCMENU		0x400000	// engine only, the Esc menu (Modern or KOTOR) owns keyboard and mouse
#define KEYCATCH_INVENTORY		0x800000	// engine only, the inventory window owns keyboard and mouse
#define KEYCATCH_INSPECT		0x1000000	// engine only, the inspect window owns keyboard and mouse
#define KEYCATCH_HOLSTER		0x2000000	// engine only, the holster editor owns keyboard and mouse
#define KEYCATCH_CHARACTERS		0x4000000	// engine only, the characters window owns keyboard and mouse
#define KEYCATCH_WORLD			0x8000000	// engine only, the world's reader or editor owns keyboard and mouse
#define KEYCATCH_SKYCOMPOSER	0x20000000	// engine only, the sky composer owns keyboard and mouse
#define KEYCATCH_PHOTOMODE		0x10000000	// engine only, photo mode owns keyboard and mouse
#define KEYCATCH_INSTRUMENT		0x40000000	// engine only, an instrument's keyboard owns keyboard and mouse
#define KEYCATCH_HOLOTABLE		( (int)0x80000000 )	// engine only, the Holo Table's window owns keyboard and mouse
#define KEYCATCH_ENGINETOOLS	( KEYCATCH_MODELMANAGER | KEYCATCH_NPCMANAGER | KEYCATCH_SHADERMANAGER | KEYCATCH_EFFECTMANAGER | KEYCATCH_MAPEDITOR | KEYCATCH_STORYTELLER | KEYCATCH_CINEDITOR | KEYCATCH_SOUNDMANAGER | KEYCATCH_RADIALMENU | KEYCATCH_LANGUAGES | KEYCATCH_CONSETTINGS | KEYCATCH_ANIMMANAGER | KEYCATCH_PRESETS | KEYCATCH_FEEDBACK | KEYCATCH_ASSETMANAGER | KEYCATCH_SPECIALMOVES | KEYCATCH_CHATLOG | KEYCATCH_DATAPAD | KEYCATCH_ESCMENU | KEYCATCH_INVENTORY | KEYCATCH_INSPECT | KEYCATCH_HOLSTER | KEYCATCH_CHARACTERS | KEYCATCH_WORLD | KEYCATCH_SKYCOMPOSER | KEYCATCH_PHOTOMODE | KEYCATCH_INSTRUMENT | KEYCATCH_HOLOTABLE )	// mods never see or clear these

void CL_NpcManager_Init( void );
void CL_NpcManager_Shutdown( void );
void CL_NpcManager_f( void );
const char *CL_NpcManager_OutgoingChat( const char *cmd );
int CL_NpcManager_ListTime( void );

// cl_npcwalk.cpp
#define NW_MAX_ROUTE_POINTS	32
qboolean CL_NpcWalk_Entity( entityState_t *es, int serverTime );
void CL_NpcWalk_Frame( void );
void CL_NpcWalk_Reset( void );
void CL_NpcWalk_Hook( char **argv, int argc );
void CL_NpcWalk_GroupHook( char **argv, int argc );
int CL_LastCommandTime( void );
qboolean CL_NpcWalk_CanSend( void );
void CL_Storyteller_AddToScene( const refdef_t *fd );
int CL_NpcWalk_Target( const char *target );
void CL_RpCinematic_ShotWalks( const char *name, qboolean local );
void CL_NpcWalk_GroupSpot( const vec3_t spot, const vec3_t offset, vec3_t out );
void CL_NpcWalk_GroupMiddle( const vec3_t *starts, int count, vec3_t middle );
void CL_NpcWalk_Command( void );
typedef struct {
	int				num;		// the NPC's entity number
	const char		*route;		// the saved route's name, "" when not told
	qboolean		loop, driver;
	float			speed;
	const vec3_t	*pts;		// where it set off, then the route's spots
	int				numPts;
	vec3_t			pos;		// where it is now
} npcWalkInfo_t;
int CL_NpcWalk_NumWalks( void );
qboolean CL_NpcWalk_GetWalk( int index, npcWalkInfo_t *out );
const char *CL_NpcWalk_RouteOf( int num );
void CL_NpcWalk_ListRead( int listTime );
qboolean CL_NpcWalk_SaveRoute( const char *name, const vec3_t *pts, int numPts, float speed );
int CL_NpcWalk_LoadRoute( const char *name, vec3_t *pts, int maxPts, float *speed );
qboolean CL_NpcWalk_NpcOrigin( int num, vec3_t out );
int CL_NpcWalk_Targets( const char *target, int *nums, int max );
float CL_NpcWalk_PaceSpeed( qboolean run );
int CL_NpcWalk_RouteMs( const vec3_t *pts, int numPts, float speed );
qboolean CL_NpcWalk_RouteAt( const vec3_t *pts, int numPts, float speed, int t, vec3_t pos, float *yaw );
void CL_NpcWalk_Pose( int num, const vec3_t pos, float yaw, int pace );
void CL_NpcWalk_ClearPoses( void );
qboolean CL_NpcWalk_PoseOf( int num, vec3_t out );
qboolean CL_NpcWalk_PoseYaw( int num, float *yaw );
void CL_NpcWalk_PosePlayer( playerState_t *ps );
// what a cinematic's recording has someone doing, beyond where they are
typedef struct {
	int			legsAnim, torsoAnim;
	qboolean	legsFlip, torsoFlip;
	int			forcePowersActive;
	int			saberHolstered;
	int			saberMove;
} npcPoseState_t;
void CL_NpcWalk_PoseEvent( int num, int event, int parm );
void CL_NpcWalk_PoseEx( int num, const vec3_t pos, const vec3_t angles, int pace, qboolean free, const npcPoseState_t *st, qboolean tilt );

// cl_extras.cpp: people only this client draws, for a cinematic, by entity numbers past any real one
#define CL_MAX_EXTRAS			12
#define CL_EXTRA_NUM_BASE		4096
#define CL_EXTRA_NUM_COLORS		6
typedef enum {
	CL_EXTRA_SABER_NONE,
	CL_EXTRA_SABER_SINGLE,
	CL_EXTRA_SABER_STAFF,
	CL_EXTRA_SABER_TWO
} clExtraSaber_t;
qboolean CL_Extras_IsNum( int num );
void CL_Extras_Clear( void );
void CL_Extras_Shutdown( void );
void CL_Extras_Define( int slot, const char *name, const char *model, int saber, int color, const vec3_t home, float yaw, qboolean shown );
void CL_Extras_Keep( const qboolean *keep );
int CL_Extras_Find( const char *name );
void CL_Extras_ResetPoses( void );
void CL_Extras_Pose( int num, const vec3_t pos, const vec3_t angles, int pace, const npcPoseState_t *st );
void CL_Extras_Show( int num, qboolean shown );
qboolean CL_Extras_Origin( int num, vec3_t out );
qboolean CL_Extras_Yaw( int num, float *yaw );
int CL_Extras_Bodies( int *nums, vec3_t *orgs, int max );
void CL_Extras_AddToScene( const refdef_t *fd );
// a body only this client draws, posed and held on a pose's last frame (the world's bodies)
typedef struct {
	void		*g2;					// its ghoul2 model, NULL none
	char		key[MAX_QPATH];			// the model it was made for
	char		anim[48];				// the pose set
	int			cfg;					// its animation.cfg, -1 none
} clPosedBody_t;
qboolean CL_Extras_PoseBody( clPosedBody_t *b, const char *model, const char *anim );
// a body played live, legs and torso animations by name (a HoloCall's hologram)
typedef struct {
	void		*g2;
	char		key[MAX_QPATH];
	int			cfg;
	char		legs[48], torso[48];
	int			legsStart, torsoStart;
} clLiveBody_t;
qboolean CL_Extras_LiveBody( clLiveBody_t *b, const char *model, const char *legs, const char *torso );
void CL_Extras_FreeLiveBody( clLiveBody_t *b );
// cl_holocall.cpp: HoloCall, players calling each other on any server, seen as holograms
void CL_HoloCall_Init( void );
void CL_HoloCall_Frame( void );
void CL_HoloCall_Draw( void );
void CL_HoloCall_Disconnect( void );
void CL_HoloCall_AddToScene( const refdef_t *fd );
void CL_HoloCall_Hook( char **argv, int argc, const char *message );	// cmd:holo/...
void CL_HoloCall_Outgoing( const char *cmd );	// what you say, to the call too
void CL_HoloCall_Start( const char *who );
void CL_HoloCall_Add( const char *who );		// someone added to the call going on
qboolean CL_HoloCall_Active( void );
qboolean CL_HoloCall_Has( const char *account );	// in our call
float CL_HoloCall_DrawBar( float x, float y, float w );	// on the datapad's Chat
void CL_HoloCall_ServerChat( void );
void CL_ChatBox_Init( void );
void CL_Minimap_Init( void );					// cl_minimap.cpp: cl_drawMinimap
void CL_Minimap_Draw( void );
void CL_ChatBox_Shutdown( void );
void CL_ChatBox_Draw( void );
void CL_ChatBox_ServerCommand( void );					// a chat line: kept in the box, taken from the cgame
qboolean CL_ChatBox_On( void );						// cl_chatBox, in game
qboolean CL_ChatBox_Key( int key );					// typing in it: qtrue taken
void CL_ChatBox_MouseEvent( int dx, int dy );
qboolean CL_ChatLog_Classify( char *line, int size, int *kind );	// a chat line as the console shows it, its kind
int CL_ChatRange_Take( qboolean *hide );			// chat range's word on the line: left out, or how faded
void CL_Telepathy_Init( void );
void CL_Telepathy_Frame( void );
void CL_Telepathy_Draw( void );
void CL_Telepathy_Disconnect( void );
void CL_Telepathy_Hook( char **argv, int argc, const char *message );	// cmd:mind/...

// cl_vision.cpp: visions (Force Sight, night, thermal, colour blindness), and the screen filter's owners
enum { SF_VISION, SF_CINEMATIC, SF_PHOTO, SF_NUM_OWNERS };		// lowest to highest: the highest with one is drawn
void CL_ScreenFilter_Set( int owner, const struct screenFilter_s *f );	// NULL: that owner's let go of
void CL_Vision_Init( void );
void CL_Vision_Frame( void );
void CL_Vision_Entity( const refEntity_t *ent );	// a being drawn: its glow, in Force Sight and thermal
void CL_Vision_RendererRestart( void );
const char *CL_Vision_Current( void );
void CL_Vision_SetTrait( const char *sight );		// the character's sight ("" none): force, a colour blindness
const char *CL_Vision_TraitTitle( const char *sight );	// "Blind: Force Sight"...; "" none
void CL_Vision_SetGear( int item, const char *tech );	// a visor worn (night, thermal); tech NULL: taken off
int CL_Vision_GearItem( void );					// the visor worn, -1 none
void CL_Aura_Init( void );
void CL_Aura_Frame( void );						// before the cgame draws: C1B3R asked, no aura drawn yet
const refEntity_t *CL_Aura_Entity( const refEntity_t *ent );	// a model drawn: a body's aura, Sense's shell and yellow undone; NULL dropped
void CL_Aura_CharHook( char **argv, int argc );	// cmd:char: a character changed
void CL_Aura_RendererRestart( void );
void CL_Aura_View( const refdef_t *fd );			// the main view rendered: where it's seen from
qboolean CL_Aura_Fits( const char *alignment, int r, int g, int b );	// an aura's colour suits the alignment
void CL_Aura_OwnColor( const char *alignment, float rgb[3] );		// the alignment's own aura colour
qboolean CL_Aura_BodyColor( const refEntity_t *ent, float rgb[3], qboolean *dark );	// a body's aura colour (Force Sight's glow); qfalse none
qboolean CL_Aura_FlatNormals( const refEntity_t *body );
qboolean CL_Aura_SightEntity( const refEntity_t *ent );	// Force Sight: a being's aura on it (Sense 3's look)
int CL_Aura_SenseLevel( void );					// your Force Sense level (RPMod's), on or not	// a model without normals: a push along them does nothing

// cl_holotable.cpp: the Holo Table, a map to plan on together, and displays in the world
void CL_HoloTable_Init( void );
void CL_HoloTable_Shutdown( void );
void CL_HoloTable_Frame( void );
void CL_HoloTable_Draw( void );			// the window
void CL_HoloTable_DrawHud( void );		// at a table, the window closed: a line saying which
void CL_HoloTable_DrawWorldText( void );	// the displays' words, projected
void CL_HoloTable_Open( void );
void CL_HoloTable_Close( void );
void CL_HoloTable_Escape( void );
void CL_HoloTable_KeyEvent( int key, qboolean down );
void CL_HoloTable_CharEvent( int ch );
void CL_HoloTable_MouseEvent( int dx, int dy );
void CL_HoloTable_AddDisplay( const refdef_t *fd, int id, const vec3_t pos, const vec3_t angles, float w, float h, qboolean holo, qboolean both );
void CL_HoloTable_UseDisplay( int id );	// a server chat command: heard near, through the call with the speaker on
void CL_Extras_FreeBody( clPosedBody_t *b );
void CL_Cinematic_AddToScene( const refdef_t *fd );
int CL_Cinematic_LightStyle( int style, int color );
qboolean CL_Cinematic_SkyTint( vec3_t tint );
qboolean CL_Cinematic_Fog( vec3_t color, float *depth );
const char *CL_EmotePreview_AnimName( int anim );
int CL_NpcWalk_Tilts( vec3_t *pos, vec3_t *angles, int max );
int CL_EmotePreview_Count( void );
const char *CL_EmotePreview_Name( int index );
const char *CL_EmotePreview_Anim( const char *emote );
const char *CL_EmotePreview_Legs( const char *emote );
qboolean CL_Cinematic_RecordKey( int key );
qboolean CL_NpcManager_Active( void );
void CL_NpcManager_Frame( void );
void CL_NpcManager_Close( void );
void CL_NpcManager_OpenForStory( qboolean manage );
void CL_NpcManager_KeyEvent( int key, qboolean down );
void CL_NpcManager_CharEvent( int ch );
void CL_NpcManager_MouseEvent( int dx, int dy );
void CL_NpcManager_Escape( void );
qboolean CL_NpcManager_ServerPrint( const char *text );
void CL_NpcManager_RequestList( void );
qboolean CL_NpcManager_Waiting( void );
int CL_NpcManager_NumNpcs( void );
qboolean CL_NpcManager_GetNpc( int index, int *num, const char **type, const char **name );
qboolean CL_NpcManager_NpcOrigin( int num, vec3_t out );
const char *CL_NpcManager_SpawnCommand( const char *type, qboolean vehicle, const char *targetname, const char *team,
	const char *model, const char *scale, const vec3_t pos, int yaw );
qboolean CL_NpcManager_RenderScene( const refdef_t *fd );
qboolean CL_NpcManager_Camera( vec3_t origin, vec3_t angles );
qboolean CL_NpcManager_FilterEntity( const refEntity_t *ent );
void CL_NpcManager_Draw( void );

//
// cl_favorites.cpp: the managers' favorites, by list ("models", "effects", "shaders")
//
qboolean CL_Fav_Has( const char *list, const char *name );
qboolean CL_Fav_Toggle( const char *list, const char *name );
int CL_Fav_Count( const char *list );
const char *CL_Fav_Star( qboolean on );

//
// cl_shadermanager.cpp
//
void CL_ShaderManager_Init( void );
void CL_ShaderManager_Shutdown( void );
void CL_ShaderManager_f( void );
qhandle_t CL_ShaderManager_RegisterModel( const char *name );
qhandle_t CL_ShaderManager_RegisterSkin( const char *name );
void CL_ShaderManager_RemapShader( const char *oldShader, const char *newShader, const char *timeOffset );
void CL_ShaderManager_AddEntity( const refEntity_t *ent );
qboolean CL_ShaderManager_RenderScene( const refdef_t *fd );
qboolean CL_ShaderManager_FilterEntity( const refEntity_t *ent );
qboolean CL_ShaderManager_Active( void );
void CL_ShaderManager_Close( void );
void CL_ShaderManager_OpenForStory( int tab );
void CL_ShaderManager_KeyEvent( int key, qboolean down );
void CL_ShaderManager_CharEvent( int ch );
void CL_ShaderManager_MouseEvent( int dx, int dy );
void CL_ShaderManager_Escape( void );
void CL_ShaderManager_Frame( void );
void CL_ShaderManager_ServerPrint( const char *text );
void CL_ShaderManager_SkyLook( void );
void CL_ShaderManager_SkyHook( char **argv, int argc );
void CL_ShaderManager_Draw( void );
const char *CL_ShaderManager_SkinName( qhandle_t h );
qboolean CL_ShaderManager_Camera( vec3_t origin, vec3_t angles );
void CL_ShaderManager_AddEffect( qhandle_t shader, const vec3_t mins, const vec3_t maxs, float radius );
// the Mine tab's player shaders, this player's and those others shared, each on their own
// effects, sabers and shells only
int CL_ShaderManager_Owner( const vec3_t org, int entNum );
qhandle_t CL_ShaderManager_OwnerShader( int owner, qhandle_t shader );
qhandle_t CL_ShaderManager_MineFor( qhandle_t shader, const vec3_t org, int entNum );
const refEntity_t *CL_ShaderManager_MineEntity( const refEntity_t *ent, refEntity_t *copy );
int CL_ShaderManager_ShaderCount( void );
const char *CL_ShaderManager_ShaderName( int i );
qboolean CL_ShaderManager_IsSky( const char *name );
qboolean CL_ShaderManager_Grows( const char *name );
void CL_ShaderManager_RequestOverlays( void );
int CL_ShaderManager_NumOverlays( void );
const char *CL_ShaderManager_OverlayShader( int i );
int CL_ShaderManager_NumRemaps( void );
const char *CL_ShaderManager_RemapFrom( int i );
const char *CL_ShaderManager_RemapTo( int i );
void CL_ModelManager_RequestList( void );
int CL_ModelManager_NumPlaced( void );
const char *CL_ModelManager_PlacedName( int i );
void CL_SoundManager_RequestList( void );
int CL_SoundManager_NumLoops( void );
const char *CL_SoundManager_LoopPath( int i );
void CL_AssetManager_Init( void );
void CL_AssetManager_Shutdown( void );
void CL_AssetManager_Close( void );
void CL_AssetManager_Frame( void );
void CL_AssetManager_KeyEvent( int key, qboolean down );
void CL_AssetManager_CharEvent( int ch );
void CL_AssetManager_MouseEvent( int dx, int dy );
void CL_AssetManager_Escape( void );
void CL_AssetManager_Draw( void );
void CL_ShaderManager_MineHook( char **argv, int argc, const char *message );

//
// cl_effectmanager.cpp
//
void CL_EffectManager_Init( void );
void CL_EffectManager_Shutdown( void );
void CL_EffectManager_f( void );
void CL_EffectReplacer_f( void );
qboolean CL_CamShake_View( const refdef_t *fd, refdef_t *out );	// the camera sway (camshake): the view swayed, while it lasts
void CL_CamShake_Hook( char **argv, int argc );
void CL_CamShake_Disconnect( void );
// cl_headlook.cpp: +headlook, the head turned without the body, seen by others with the client
qboolean CL_HeadLook_Held( void );
void CL_HeadLook_Turn( float yaw, float pitch );
void CL_HeadLook_Frame( void );
void CL_HeadLook_Hook( char **argv, int argc );
qboolean CL_HeadLook_View( const refdef_t *fd, refdef_t *out );
void CL_HeadLook_Entity( const refEntity_t *ent, void *bodyGhoul2 );
qboolean CL_HeadLook_Bone( void *g2, const char *bone, const vec3_t in, vec3_t out );
void CL_HeadLook_Disconnect( void );
void CL_HeadLook_Init( void );
qboolean CL_EffectManager_Active( void );
void CL_EffectManager_Close( void );
void CL_EffectManager_OpenForStory( void );
void CL_EffectManager_RequestList( void );
int CL_EffectManager_NumActive( void );
qboolean CL_EffectManager_GetActive( int index, int *num, const char **path, vec3_t origin );
void CL_EffectManager_KeyEvent( int key, qboolean down );
void CL_EffectManager_CharEvent( int ch );
void CL_EffectManager_MouseEvent( int dx, int dy );
void CL_EffectManager_Escape( void );
void CL_EffectManager_Frame( void );
void CL_EffectManager_AddEntity( const refEntity_t *ent );
qboolean CL_EffectManager_FilterEntity( const refEntity_t *ent );
qboolean CL_EffectManager_RenderScene( const refdef_t *fd );
qboolean CL_EffectManager_Camera( vec3_t origin, vec3_t angles );
qboolean CL_EffectManager_ServerPrint( const char *text );
void CL_EffectManager_Draw( void );
float CL_EffectManager_FxScale( const char *effect, const vec3_t org );
void CL_EffectManager_OpenForCinematic( void );
qboolean CL_Cinematic_CaptureEffect( const char *cmd, float scale );
qboolean CL_Cinematic_CaptureSound( const char *cmd );
void CL_MusicManager_OpenForCinematic( void );
void CL_SoundManager_RestoreMusic( void );
void CL_SoundManager_OpenForCinematic( void );
qboolean CL_Cinematic_PickingEffect( void );
void CL_EffectManager_ScaleHook( char **argv, int argc, const char *message );

// cl_mapeditor.cpp
void CL_MapEditor_Init( void );
void CL_MapEditor_Shutdown( void );
void CL_MapEditor_f( void );
void CL_MapEditor_Open( void );
void CL_MapEditor_Close( void );
qboolean CL_MapEditor_Active( void );
void CL_MapEditor_OpenForStory( void );
qboolean CL_Storyteller_ChatLine( void );
qboolean CL_Storyteller_ServerPrint( const char *text );
void CL_Storyteller_Hook( char **argv, int argc, const char *message );
void CL_Storyteller_TriggerUsed( const char *name );
int CL_Storyteller_UseLock( const char *name, const char **text );
void CL_MapEditor_PickForStory( int kind );
void CL_Storyteller_TriggerPicked( const char *value );
void CL_RpCinematic_AnimHook( char **argv, int argc );
void CL_RpCinematic_SnapEntity( entityState_t *es );
void CL_RpCinematic_SnapPlayer( playerState_t *ps );
qboolean CL_MapEditor_ServerPrint( const char *text );
void CL_MapEditor_KeyEvent( int key, qboolean down );
void CL_MapEditor_CharEvent( int ch );
void CL_MapEditor_MouseEvent( int dx, int dy );
void CL_MapEditor_Escape( void );
void CL_MapEditor_Frame( void );
void CL_Dismember_Init( void );
void CL_Dismember_Shutdown( void );
void CL_Dismember_Clear( void );						// every body whole, the limbs gone
void CL_Dismember_RendererRestarted( void );
void CL_Dismember_Entity( const refEntity_t *ent );		// a model on its way to the renderer: cut as it's cut
void CL_Dismember_AddToScene( const refdef_t *fd );		// the limbs lying about
void CL_Dismember_Hook( char **argv, int argc );		// cmd:dismember/...
void CL_MapEditor_MapWeather( const char *command );	// a weather command of the cgame's (the map's own)
void CL_MapEditor_WeatherRestarted( void );				// the renderer started again: our weather given again
void CL_MapEditor_Draw( void );
void CL_MapEditor_Sounds( const vec3_t ear );
void CL_MapEditor_AddToScene( const refdef_t *fd );
void CL_MapEditor_CineLayout( const char *name );
int CL_MapEditor_Layouts( char ( *out )[MAX_QPATH], int max );
qboolean CL_MapEditor_RenderScene( const refdef_t *fd );
qboolean CL_MapEditor_Camera( vec3_t origin, vec3_t angles );
qboolean CL_MapEditor_FilterEntity( const refEntity_t *ent );
qboolean CL_MapEditor_Hide2D( float x, float y, float w, float h );
int CL_MapEditor_LightStyle( int style, int color );

// cl_rphooks.cpp
qboolean CL_RpHooks_ServerCommand( qboolean *replaced );
void CL_RpHooks_Deliver( const char *text );
int CL_Feedback_Account( const char **name, int *answerTime );	// 1 in, 0 logged out, -2 asking, -3 no answer, -1 not asked
void CL_Feedback_AskAccount( void );
const char *CL_RpAdmin_Rank( void );		// "" none, NULL not known yet
const char *CL_Feedback_Key( void );
qboolean CL_RpHooks_AllowCommand( const char *cmd );
int CL_RpHooks_LongestWord( const char *text );
void CL_RpHooks_Init( void );
void CL_RpHooks_Shutdown( void );
void CL_RpHooks_Disconnect( void );
void CL_RpHooks_Draw( void );
void CL_RpHooks_DrawSubtitles( void );
int CL_RpHooks_Font( void );
int CL_RpHooks_TextWidth( const char *text, int font, float scale );
void CL_RpHooks_DrawText( float x, float y, const char *text, const float *color, int font, float scale );
void CL_RpHooks_ChatSubtitle( void );
void CL_MapEditor_Hook( char **argv, int argc, const char *message );
void CL_RpHooks_Unescape( char *s );
const char *CL_RpHooks_NpcTalkCommand( const char *npc, const char *name, const char *color, const char *emote, const char *text );

// cl_rpcinematic.cpp
void CL_RpCinematic_Init( void );
void CL_RpCinematic_Shutdown( void );
void CL_RpCinematic_Reset( void );
void CL_RpCinematic_Stop( void );
void CL_RpCinematic_Hook( char **argv, int argc );
qboolean CL_RpCinematic_Active( void );
qboolean CL_RpCinematic_Subtitles( void );
qboolean CL_RpCinematic_Hide2D( float x, float y, float w, float h );
qboolean CL_RpCinematic_RenderScene( const refdef_t *fd );
qboolean CL_RpCinematic_Camera( vec3_t origin, vec3_t angles );
const refEntity_t *CL_RpCinematic_Entity( const refEntity_t *ent, refEntity_t *copy );
void CL_RpCinematic_RestartAnim( int num );

// cl_animmanager.cpp
void CL_AnimManager_Init( void );
void CL_AnimManager_Shutdown( void );
void CL_AnimManager_f( void );
qboolean CL_AnimManager_Active( void );
void CL_AnimManager_Close( void );
void CL_AnimManager_KeyEvent( int key, qboolean down );
void CL_AnimManager_CharEvent( int ch );
void CL_AnimManager_MouseEvent( int dx, int dy );
void CL_AnimManager_Escape( void );
void CL_AnimManager_Frame( void );
void CL_AnimManager_Draw( void );
const refEntity_t *CL_AnimManager_Entity( const refEntity_t *ent, refEntity_t *copy );
void *CL_AnimManager_BoltG2( void *ghoul2 );	// a body's bolts asked: its emote copy's, if it plays one
void CL_AnimManager_Hook( char **argv, int argc, const char *message );

// cl_rendermenu.cpp: the camera follows right behind with the camera settings on
void CL_CameraSettings_Frame( void );
// and the RENDERER page's effects show as Vulkan and Post Effects are picked on it
void CL_RenderMenu_Frame( void );

// cl_adminflags.cpp
void CL_AdminFlags_Init( void );
void CL_AdminFlags_Reset( void );
void CL_AdminFlags_Command( void );
void CL_AdminFlags_ServerPrint( const char *text );
void CL_AdminFlags_Draw( void );

// cl_discord.cpp
void CL_StripAllColors( char *text );
void CL_Discord_Init( void );
void CL_Discord_Frame( void );
void CL_Discord_Shutdown( void );

// cl_quickconnect.cpp
void CL_QuickConnect_Init( void );
void CL_QuickConnect_Frame( void );
qboolean CL_QuickConnect_Escape( void );
qboolean CL_QuickConnect_InfoResponse( const netadr_t *from, const char *info );

// cl_presets.cpp
void CL_Presets_Init( void );
void CL_Presets_Shutdown( void );
void CL_Presets_Close( void );
void CL_Presets_KeyEvent( int key, qboolean down );
void CL_Presets_MouseEvent( int dx, int dy );
void CL_Presets_CharEvent( int ch );
void CL_Presets_Escape( void );
void CL_Presets_Draw( void );

// cl_specialmoves.cpp
// cl_effectswap.cpp: a player's own effects played as others, the effect manager's Mine tab
void CL_EffectSwap_Init( void );
void CL_EffectSwap_Frame( void );
void CL_EffectSwap_Reset( void );
int CL_EffectSwap_Play( int owner, int id, const char *name, const vec3_t byPlace );
// /effectreplacer log: for a while, the effects started near you said in the console, with whose they're
// taken to be; and lightning drawn as a shape (not an effect), which can't be swapped
void CL_EffectSwap_StartLog( int ms );
void CL_EffectSwap_LogEffect( const char *name, int owner, const vec3_t org );
void CL_EffectSwap_LogShape( const char *what, int owner, const vec3_t org );
// lightning drawn as a shape, starting nearest owner: qtrue when it's swapped (played as the
// replacement, the shape not drawn)
qboolean CL_EffectSwap_Shape( int owner, const vec3_t start, const vec3_t end );
void CL_EffectSwap_Hook( char **argv, int argc, const char *message );
int CL_EffectSwap_Count( void );
qboolean CL_EffectSwap_Get( int i, const char **from, const char **to );
int CL_EffectSwap_Find( const char *from );
qboolean CL_EffectSwap_Set( const char *from, const char *to );
void CL_EffectSwap_Remove( int i );
void CL_EffectSwap_Clear( void );
int CL_EffectSwap_NumRecent( void );
const char *CL_EffectSwap_Recent( int i, int *count, int *msAgo );
qboolean CL_EffectSwap_Shared( void );
void CL_EffectSwap_SetShared( qboolean on );

void CL_SpecialMoves_Init( void );
void CL_SpecialMoves_Shutdown( void );
void CL_SpecialMoves_Close( void );
void CL_SpecialMoves_KeyEvent( int key, qboolean down );
void CL_SpecialMoves_MouseEvent( int dx, int dy );
void CL_SpecialMoves_Escape( void );
void CL_SpecialMoves_Draw( void );
void CL_SpecialMoves_FilterCmd( usercmd_t *cmd );

// cl_burstfire.cpp: the E-11's alt fire in bursts (cl_burstFire)
void CL_BurstFire_Init( void );
void CL_BurstFire_FilterCmd( usercmd_t *cmd );
void CL_BurstFire_Draw( void );
void CL_BurstFire_Entity( const refEntity_t *ent );		// the gun as it's drawn, for the charge's glow
void CL_BurstFire_AddToScene( const refdef_t *fd );

// cl_chatlog.cpp
// cl_datapad.cpp: the datapad, folded in the corner or open on the right
void CL_Datapad_Init( void );
void CL_Datapad_Close( void );
void CL_Datapad_Disconnect( void );
void CL_Datapad_KeyEvent( int key, qboolean down );
void CL_Datapad_MouseEvent( int dx, int dy );
void CL_Datapad_CharEvent( int ch );
void CL_Pazaak_Frame( void );		// cl_pazaak.cpp
void CL_Games_Frame( void );		// cl_games.cpp: WANGA, The Path
void CL_Arcade_Frame( void );		// cl_arcade.cpp: the datapad Arcade's boards
void CL_Dice_Frame( void );			// cl_dice.cpp: the Dice Master, through C1B3R
// cl_instruments.cpp: instruments played from the keyboard or a MIDI file, heard by those near
void CL_Instruments_Init( void );
void CL_Instruments_Frame( void );
void CL_Instruments_Draw( void );
void CL_Instruments_Close( void );
void CL_Instruments_Disconnect( void );
void CL_Instruments_KeyEvent( int key, qboolean down );
void CL_Instruments_MouseEvent( int dx, int dy );
void CL_Instruments_Escape( void );
void CL_Instruments_Hook( char **argv, int argc, const char *message );	// cmd:music/...
int CL_Instruments_Playing( int client );	// the instrument that player plays now, -1 none
const char *CL_Instruments_Model( int instrument );	// the model held playing it, "" none
void CL_Instruments_View( const refdef_t *fd );	// the view the world is drawn from, for the notes over heads
void CL_Instruments_DrawNotes( void );			// a note over the head of whoever plays
const char *CL_Whisper_InfoNotice( const char *text, int ms );	// RPMod's top-left info notice and its sound, as a cgame command
void CL_Dice_Hook( char **argv, int argc, const char *message );	// cmd:dice/roll|ask/...
// the Storyteller asking a player for a roll: a token, 0 if it can't now; its state C1B3R's number for
// the ask (0 still waiting, -1 refused, error why)
int CL_Dice_Ask( const char *system, int client, const char *action, const char *dc, const char *label );
int CL_Dice_AskState( int token, const char **error );
// a roll C1B3R made, told to the Storyteller (degree 0 critical failure .. 3 critical success; ask its number, 0 none)
void CL_Storyteller_Roll( int client, const char *name, const char *action, int total, int dc, int degree, int ask );
void CL_Datapad_OpenItem( int item, const char *name, int world );	// a datapad item's (or a placed one's) Notes
void CL_Notes_Frame( void );		// cl_notes.cpp
void CL_RealShadows_Frame( void );	// cl_rendermenu.cpp: Vulkan's real shadows in place of the blob
void CL_Chat_Init( void );			// cl_chat.cpp: the datapad's Chat
void CL_Chat_Frame( void );
void CL_Chat_Disconnect( void );
void CL_Chat_Hook( char **argv, int argc, const char *message );	// cmd:chat/...
void CL_PhotoMode_Init( void );			// cl_photomode.cpp: a free camera to take pictures
void CL_PhotoMode_Shutdown( void );
void CL_PhotoMode_Close( void );
qboolean CL_PhotoMode_Active( void );
void CL_PhotoMode_Frame( void );
void CL_PhotoMode_Draw( void );
qboolean CL_PhotoMode_RenderScene( const refdef_t *fd );
qboolean CL_PhotoMode_Camera( vec3_t origin, vec3_t angles );
qboolean CL_PhotoMode_Hide2D( void );
void CL_PhotoMode_KeyEvent( int key, qboolean down );
void CL_PhotoMode_MouseEvent( int dx, int dy );
void CL_PhotoMode_Escape( void );
qboolean CL_PhotoMode_OpenForChat( void );	// Chat's camera: a picture for a message (CL_Chat_CameraDone)
void CL_SkyComposer_Init( void );		// cl_skycomposer.cpp: the sky composer (Vulkan's sky)
void CL_SkyComposer_Shutdown( void );
void CL_SkyComposer_Disconnect( void );
void CL_SkyComposer_Draw( void );
void CL_SkyComposer_Close( void );
void CL_SkyComposer_Escape( void );
void CL_SkyComposer_CharEvent( int ch );
void CL_SkyComposer_AddToScene( const refdef_t *fd );
void CL_SkyComposer_KeyEvent( int key, qboolean down );
void CL_SkyComposer_MouseEvent( int dx, int dy );
void CL_SkyComposer_Hook( char **argv, int argc, const char *message );	// cmd:skyc...
void CL_Chat_OpenWith( const char *account );	// the conversation with an account's main character
void CL_Chat_StateHook( char **argv, int argc, const char *message );	// cmd:chatstate/...
void CL_Chat_OpenGroup( int group );			// datapad chat group <id>
void CL_Chat_GroupHook( char **argv, int argc, const char *message );	// cmd:chatgroup/...
void CL_Chat_GroupStateHook( char **argv, int argc, const char *message );	// cmd:chatgroupstate/...
void CL_Chat_TypingHook( char **argv, int argc, const char *message );	// cmd:chattyping/...
qboolean CL_Chat_CaptureSound( const char *cmd );	// the sound manager's Send, while Chat picks a sound
int CL_Chat_Unread( void );
void CL_Chat_Camera( void );			// datapad chat camera: a picture for the conversation open
void CL_Chat_CameraDone( const char *path );	// photo mode's: the shot (its PNG), NULL none
void CL_Chat_SendShot( void );			// datapad chat camera send: the picture taken, sent
void CL_SoundManager_OpenForChat( void );
void CL_Notes_Disconnect( void );
void CL_Notes_PickedUp( int item );	// the placed datapad shown is yours now: this item
void CL_Notes_Message( const char *text, qboolean bad );
// cl_worlditems.cpp: datapads placed in the world, kept by C1B3R per map
void CL_WorldItems_Frame( void );
void CL_WorldItems_Draw( void );
void CL_WorldItems_AddToScene( const refdef_t *fd );
void CL_WorldItems_Disconnect( void );
void CL_WorldItems_Hook( char **argv, int argc );	// cmd:world/<version>
void CL_WorldItems_Command( const char *what, const char *args );	// datapad place|remove|drop: the old names
void CL_WorldItems_Drop( int item, const char *name );	// an item of yours put down where you aim
void CL_WorldItems_PickUp( int world );
void CL_RpHooks_NewLoad( void );		// a new load of the map: the objectives go
void CL_RpHooks_DrawPlaying( void );	// the objectives while playing, when held or turned on
void CL_MapEditor_NewLoad( void );		// a new load of the map: the shared edits go
void CL_WorldItems_DumpCommand( void );		// rpdump save|load|delete on its way: the world things go with it
qboolean CL_WorldItems_Admin( void );
const char *CL_WorldItems_AimedStory( qboolean walk );	// the story name of the thing looked at (walk: the walk-in zone stood in): "" none, NULL nothing there
qboolean CL_WorldItems_ZoneBox( const char *story, vec3_t mins, vec3_t maxs );	// a walk-in zone, by its story name
int CL_WorldItems_Stories( char names[][48], int max, qboolean walkOnly );	// the map's story names, each once
// the storyteller's "New in /world": the editor opened on a new zone, named; Picking while it's open,
// then the story name it was saved under ("" none)
void CL_WorldItems_NewForStory( const char *kind, const char *name );	// kind: walk-in zone, zone, object, container, body, body to search
qboolean CL_WorldItems_StoryPicking( void );
const char *CL_WorldItems_StoryPicked( void );
void CL_WorldItems_Init( void );
void CL_WorldItems_Shutdown( void );
void CL_WorldItems_RendererRestarted( void );
qboolean CL_WorldItems_RenderScene( const refdef_t *fd );	// the editor: the view kept for the gizmo, or the free camera's
void CL_WorldItems_KeyEvent( int key, qboolean down );
void CL_WorldItems_CharEvent( int ch );
void CL_WorldItems_MouseEvent( int dx, int dy );
void CL_WorldItems_Escape( void );
// cl_inventory.cpp: /inventory, its window
void CL_Inventory_Init( void );
void CL_Inventory_Shutdown( void );
void CL_Inventory_Frame( void );
void CL_Inventory_Draw( void );
void CL_Inventory_Close( void );
void CL_Inventory_Escape( void );
void CL_Inventory_KeyEvent( int key, qboolean down );
void CL_Inventory_CharEvent( int ch );
void CL_Inventory_MouseEvent( int dx, int dy );
void CL_Inventory_Disconnect( void );
int CL_Inventory_Picked( char *name, int size );	// the item picked in the window: its id, 0 none
int CL_Inventory_Carries( const char *kind, const char *word );	// 1 yes, 0 no, -1 not known yet (asked)
void CL_Inventory_RendererRestarted( void );
void CL_Inventory_CharHook( char **argv, int argc );

// cl_inspect.cpp: /inspect, a player's character
void CL_Inspect_Init( void );
void CL_Inspect_Shutdown( void );
void CL_Inspect_Frame( void );
void CL_Inspect_Draw( void );
void CL_Inspect_DrawHint( void );
void CL_Inspect_Close( void );
void CL_Inspect_Escape( void );
void CL_Inspect_KeyEvent( int key, qboolean down );
void CL_Inspect_CharEvent( int ch );
void CL_Inspect_MouseEvent( int dx, int dy );
void CL_Inspect_Disconnect( void );
void CL_Inspect_CharHook( char **argv, int argc );

// cl_characters.cpp: /characters, the characters of your RPMod account
void CL_Characters_Init( void );
void CL_Characters_Shutdown( void );
void CL_Characters_Frame( void );
void CL_Characters_Draw( void );
void CL_Characters_Close( void );
void CL_Characters_Escape( void );
void CL_Characters_KeyEvent( int key, qboolean down );
void CL_Characters_CharEvent( int ch );
void CL_Characters_MouseEvent( int dx, int dy );
void CL_Characters_Disconnect( void );
int CL_Characters_Held( void );		// the character this game plays on its account now, 0 none
void CL_Characters_CharHook( char **argv, int argc );
void CL_Characters_OfferHook( char **argv, int argc );	// cmd:charoffer/<client>/<offer>
int CL_Characters_ActiveId( void );		// the character played (C1B3R's id), 0 none known
qboolean CL_Characters_NeedSetup( const char *tool );	// linked with no character yet: said, and the setup opened
const char *CL_Characters_ActiveName( void );	// its name, "" none known
qboolean CL_Characters_ActiveIsMain( void );		// the character played is your main (or not known)
int CL_Presets_Keys( const char ***keys );
int CL_Presets_Count( void );
const char *CL_Presets_Get( int i, int key, const char **date, qboolean *favorite, int *character );
void CL_Presets_Import( int character, const char *date, const char **values, qboolean favorite, const char *id, const char *label );
const char *CL_Presets_Label( int i );					// a preset's own name, given by its player, "" none
const char *CL_Presets_Title( int i );					// what tells it apart: its own name, else the name it gives
const char *CL_Presets_Id( int i );					// a preset's own id (8 hex), "" none
const char *CL_Presets_WornId( int character );		// the character's preset the look is now, "" none
void CL_Presets_AddCurrent( int character );			// what you wear now, a preset of the character
void CL_Presets_SetAppearance( const char **values );
void CL_EffectSwap_Replace( const char **from, const char **to, int num );
int CL_ShaderManager_MineCount( void );
qboolean CL_ShaderManager_MineGet( int i, const char **from, const char **to );
void CL_ShaderManager_MineReplace( const char **from, const char **to, int num );
const char *CL_Languages_Character( void );

// cl_holster.cpp: /holster, models worn on characters
void CL_Holster_Init( void );
void CL_Holster_Shutdown( void );
void CL_Holster_Frame( void );		// before the cgame draws: bodies paired with players
void CL_Holster_PollFrame( void );
void CL_Holster_Draw( void );
void CL_Holster_Close( void );
void CL_Holster_Escape( void );
void CL_Holster_KeyEvent( int key, qboolean down );
void CL_Holster_CharEvent( int ch );
void CL_Holster_MouseEvent( int dx, int dy );
void CL_Holster_Disconnect( void );
void CL_Holster_RendererRestarted( void );
void CL_Holster_CharHook( char **argv, int argc );
void CL_Holster_Entity( const refEntity_t *ent, void *bodyGhoul2 );
void CL_Holster_DrawOn( void *ctx, void *ghoul2, const refEntity_t *body );
const char *CL_Holster_Missing( int client );
qboolean CL_Holster_RenderScene( const refdef_t *fd );	// live: the view kept for the gizmo, or the free camera's
const char *CL_Holster_DatapadModel( void );		// a datapad model this game has, "" none
qboolean CL_Holster_ModelEntity( const char *path, refEntity_t *ent );
qboolean CL_Holster_FilterEntity( const refEntity_t *ent );	// RPMod's holstered hilt of one whose holster places it	// its model set on ent, loaded once
void CL_DatapadWeb_Frame( void );	// cl_holonet.cpp: the HoloNet, the Comport and their pictures
void CL_Datapad_Escape( void );
void CL_Datapad_Draw( void );
void CL_TapCrouch( int ms );		// cl_input.cpp

void CL_ChatLog_Init( void );
void CL_ChatLog_Close( void );
void CL_ChatLog_KeyEvent( int key, qboolean down );
void CL_ChatLog_MouseEvent( int dx, int dy );
void CL_ChatLog_Escape( void );
void CL_ChatLog_Draw( void );
void CL_ChatLog_Frame( void );
void CL_ChatLog_Disconnect( void );
void CL_ChatLog_ServerCommand( void );
void CL_ChatLog_OutgoingCommand( const char *cmd );
void CL_RpCinematic_Draw( void );
void CL_RpCinematic_Frame( void );
qboolean CL_RpCinematic_ShotHook( const char *name, char *hook, int size, int *ms );
void CL_RpCinematic_Edit( const char *name, qboolean fromStoryteller );
void CL_RpCinematic_EditorClose( void );
qboolean CL_RpCinematic_EditorActive( void );
void CL_RpCinematic_EditorKeyEvent( int key, qboolean down );
void CL_RpCinematic_EditorCharEvent( int ch );
void CL_RpCinematic_EditorMouseEvent( int dx, int dy );
void CL_RpCinematic_EditorEscape( void );
void CL_Cinematic_Hook( char **argv, int argc, const char *message );
int CL_Cinematic_PlayMs( const char *name );

// cl_storyteller.cpp
// cl_soundmanager.cpp
void CL_SoundManager_Init( void );
void CL_SoundManager_Shutdown( void );
void CL_SoundManager_f( void );
void CL_MusicManager_f( void );
qboolean CL_SoundManager_Active( void );
qboolean CL_MusicManager_Active( void );
void CL_SoundManager_Close( void );
void CL_SoundManager_OpenForStory( void );
void CL_MusicManager_OpenForStory( void );
void CL_SoundManager_KeyEvent( int key, qboolean down );
void CL_SoundManager_CharEvent( int ch );
void CL_SoundManager_MouseEvent( int dx, int dy );
void CL_SoundManager_Escape( void );
void CL_SoundManager_Frame( void );
qboolean CL_SoundManager_ServerPrint( const char *text );
void CL_SoundManager_Draw( void );

// cl_radialmenu.cpp
void CL_RadialMenu_Init( void );
void CL_RadialMenu_Shutdown( void );
qboolean CL_RadialMenu_Active( void );
qboolean CL_RadialMenu_MouseEvent( int dx, int dy );
qboolean CL_RadialMenu_KeyDown( int key );
qboolean CL_RadialMenu_Escape( void );
void CL_RadialMenu_Frame( void );
void CL_RadialMenu_Draw( void );
void CL_RadialMenu_CloseSettings( void );
void CL_RadialMenu_KeyEvent( int key, qboolean down );
void CL_RadialMenu_CharEvent( int ch );
void CL_RadialMenu_SettingsMouseEvent( int dx, int dy );
void CL_RadialMenu_SettingsEscape( void );
void CL_RadialMenu_DrawSettings( void );

// cl_consettings.cpp
void CL_ConSettings_Init( void );
void CL_ConSettings_Shutdown( void );
qboolean CL_ConSettings_Active( void );
void CL_ConSettings_Close( void );
void CL_ConSettings_Draw( void );
void CL_ConSettings_KeyEvent( int key, qboolean down );
void CL_ConSettings_CharEvent( int ch );
void CL_ConSettings_MouseEvent( int dx, int dy );
void CL_ConSettings_Escape( void );
qhandle_t CL_ConSettings_Background( void );
void CL_ConSettings_RendererRestarted( void );

// cl_feedback.cpp
void CL_Feedback_Init( void );
void CL_Feedback_Shutdown( void );
void CL_Feedback_Frame( void );
// cl_presence.cpp: the tools' hooks only to the players with this client
void CL_Presence_Init( void );
void CL_Presence_Shutdown( void );
void CL_Presence_Frame( void );
void CL_Presence_Disconnect( void );
qboolean CL_Presence_Outgoing( const char *cmd );
qboolean CL_Feedback_Active( void );
void CL_Feedback_Close( void );
void CL_Feedback_Draw( void );
void CL_Feedback_KeyEvent( int key, qboolean down );
void CL_Feedback_CharEvent( int ch );
void CL_Feedback_MouseEvent( int dx, int dy );
void CL_Feedback_Escape( void );
void CL_Feedback_RendererRestarted( void );
qboolean CL_Feedback_ServerPrint( const char *text );
void CL_Feedback_Disconnect( void );

// cl_languages.cpp
void CL_Languages_Init( void );
void CL_Languages_Shutdown( void );
qboolean CL_Languages_Active( void );
void CL_Languages_Close( void );
void CL_Languages_Frame( void );
void CL_Languages_Draw( void );
void CL_Languages_KeyEvent( int key, qboolean down );
void CL_Languages_CharEvent( int ch );
void CL_Languages_MouseEvent( int dx, int dy );
void CL_Languages_Escape( void );
const char *CL_Languages_OutgoingChat( const char *cmd );

//
// cl_chatsplit.cpp
//
void CL_ChatSplit_Init( void );
int Con_ModernInput( void );	// cl_console.cpp: con_modernInput
void CL_ChatSplit_Frame( void );
qboolean CL_ChatSplit_Forward( void );
void CL_ChatCaps_Text( const char *cmd, char *text );
qboolean CL_ChatCaps_Forward( char *out, int size );

//
// cl_saberlight.cpp
//
void CL_NpcNames_Init( void );
void CL_NpcNames_Disconnect( void );
void CL_NpcNames_Frame( void );
void CL_NpcNames_Draw( void );
void CL_NpcNames_View( const refdef_t *fd );
void CL_NpcNames_Hook( char **argv, int argc, const char *message );

void CL_SaberLight_Init( void );
void CL_SaberLight_Shutdown( void );
void CL_SaberLight_RendererRestarted( void );
void CL_SaberLight_Entity( const refEntity_t *ent );
qboolean CL_SaberLight_GameLight( const vec3_t org, float radius, float r, float g, float b );
void CL_SaberLight_ClearScene( void );
void CL_SaberLight_RenderScene( void );
int CL_ShaderManager_NearestPlayer( const vec3_t org );	// cl_shadermanager.cpp
void CL_Languages_ServerCommand( void );
const char *CL_Languages_Filter( const char *text );

// cl_saberstyle.cpp
void CL_SaberStyle_Init( void );
qboolean CL_SaberStyle_Cycle( void );
void CL_SaberStyle_Frame( void );

// cl_emotepreview.cpp
void CL_EmotePreview_Init( void );
void CL_EmotePreview_Shutdown( void );
void CL_EmotePreview_Command( const char *cmd );
void CL_EmotePreview_Frame( void );
void CL_EmotePreview_Draw( void );
const char *CL_GlmBounds( const char *path, vec3_t mins, vec3_t maxs );
int CL_GlmTags( const char *path, char tags[][MAX_QPATH], int max );	// cl_npcmanager.cpp: its *tags

// cl_aim.cpp: what the crosshair is on
void CL_Aim_View( const refdef_t *fd );
void CL_Aim_Disconnect( void );
float CL_Aim_RayBox( const vec3_t org, const vec3_t dir, const vec3_t mins, const vec3_t maxs, float range );
int CL_Aim_Pick( qboolean ( *want )( const entityState_t *es, vec3_t org ), float range );
int CL_AimedPlayer( float range );			// another player's client number, -1 none
const char *CL_PlayerSlotName( int client );
const char *CL_PlayerInfo( int client, const char *key );	// "" for an empty slot

// cl_sabers.cpp: a saber's .sab block
typedef struct {
	char	id[MAX_QPATH];		// as the game names it (saber1)
	char	name[64];			// as shown
	char	model[MAX_QPATH];	// its hilt
	char	type[32];			// SABER_SINGLE, SABER_STAFF...
	float	length;				// its blades', 0 when it doesn't say (the game's 40)
} clSaber_t;
qboolean CL_Saber_Find( const char *saber, clSaber_t *out );

// cl_rpadmin.cpp
void CL_RpAdmin_Init( void );
void CL_RpAdmin_Disconnect( void );
qboolean CL_RpAdmin_Allow( const char *tool, const char *command );
qboolean CL_RpAdmin_ServerPrint( const char *text );
qboolean CL_RpAdmin_IsAdmin( void );
void CL_RpAdmin_AskQuietly( void );
qboolean CL_RpAdmin_RankKnown( void );	// the server has answered whether you're an admin
void CL_RpAdmin_Frame( void );
qboolean CL_RpAdmin_OnTemple( void );

// cl_update.cpp
void CL_Update_Init( void );
void CL_Update_Shutdown( void );
// cl_rendermenu.cpp: the RENDERER page in the Setup menu
void CL_RenderMenu_Init( void );
qboolean CL_RenderMenu_Route( const char *page );	// controls, setup or renderer: that page of JKA's own menus
// the camera panel's rows, i from 0: the cvar (NULL past the last), its label, default and range, or an on/off
const char *CL_RenderMenu_CameraRow( int i, const char **label, float *def, float *min, float *max, qboolean *toggle );
const char *CL_RenderMenu_RendererRow( int i, const char **label, const char **desc, const char **list, int *show );
void CL_RenderMenu_RendererSync( void );
qboolean CL_RenderMenu_RendererChanged( void );

// cl_escmenu.cpp: the menu Esc opens in game, Modern or KOTOR
void CL_EscMenu_Init( void );
qboolean CL_EscMenu_OpenFromEscape( void );	// Esc in game: qfalse when Classic is picked (JKA's own then)
void CL_EscMenu_Close( void );
void CL_EscMenu_Draw( void );
void CL_EscMenu_KeyEvent( int key, qboolean down );
void CL_EscMenu_CharEvent( int ch );
void CL_EscMenu_MouseEvent( int dx, int dy );
void CL_EscMenu_Escape( void );
int CL_QuickConnect_Count( void );			// cl_quickconnect.cpp: JEDI's servers
const char *CL_QuickConnect_Name( int i );
void CL_Holster_DrawForPreset( void *ctx, void *ghoul2, const refEntity_t *body );	// a preset card's: ctx its id
int CL_Holster_CountForPreset( const char *id );		// what the holster wears with this preset of the character played
void CL_Presets_DrawPortrait( float x, float y, float w, float h, float yaw );	// cl_presets.cpp: you, as you are
typedef void ( *clBodyExtra_t )( void *ctx, void *ghoul2, const refEntity_t *body );	// more drawn on a body (holster)
void CL_Presets_DrawCharacter( const char *model, const char *saber1, const char *saber2, const char *torso, const char *legs,
	const float *blade, float x, float y, float w, float h, float yaw, clBodyExtra_t extra, void *ctx );
const char *CL_Presets_CharacterError( void );
void CL_Presets_FreeCharacter( void );
void CL_Presets_Frame( void );
void CL_Presets_RendererRestarted( void );
void CL_RenderMenu_Shutdown( void );
void CL_Update_Frame( void );
void CL_Update_Draw( void );

void CL_Storyteller_Init( void );
void CL_Storyteller_Shutdown( void );
void CL_Storyteller_f( void );
qboolean CL_Storyteller_Active( void );
void CL_Storyteller_Close( void );
void CL_Storyteller_KeyEvent( int key, qboolean down );
void CL_Storyteller_CharEvent( int ch );
void CL_Storyteller_MouseEvent( int dx, int dy );
void CL_Storyteller_Escape( void );
void CL_Storyteller_Frame( void );
void CL_Storyteller_Draw( void );
void CL_Storyteller_Open( void );
void CL_Storyteller_ShotSaved( const char *name );
qboolean CL_Storyteller_Capture( const char *cmd );
qboolean CL_Storyteller_Picking( void );

//
// cl_fighterassist.cpp
//
void CL_FighterAssist_Init( void );
void CL_FighterAssist_Shutdown( void );
const char *CL_VehicleType( const char *vehName );	// a vehicle's .veh type (VH_ANIMAL...), "" not found
void CL_FighterAssist_FilterCmd( usercmd_t *cmd, qboolean boost );

//
// cl_chatrange.cpp
//
void CL_ChatRange_Init( void );
void CL_ChatRange_Shutdown( void );
void CL_ChatRange_ServerCommand( void );
void CL_ChatRange_OutgoingCommand( const char *cmd );
qboolean CL_ChatSenderDistance( const char *line, float *distance );
qboolean CL_ChatIsMine( const char *line );		// the chat line ("name\x19...") is ours

//
// cl_whisper.cpp
//
void CL_Whisper_Init( void );
void CL_Whisper_ServerCommand( void );

//
// cl_cgame.cpp: the client's own commands for the cgame
//
int CL_QueueCgameCommand( const char *text );
int CL_LastCgameCommand( void );
void CL_ResetCgameCommands( void );

//
// cl_loadpk3.cpp
//
void CL_LoadPk3_Init( void );
void CL_LoadPk3_Frame( void );
void CL_LoadPk3_Attached( void *ghoul2, int entityNum );
void CL_EmotePreview_PlayerAnims( void *ghoul2, int legsAnim, int torsoAnim );
int S_ForgetMissing( void );
void CL_ChatRange_CgamePrint( const char *text );

//
// cl_avi.c
//
qboolean CL_OpenAVIForWriting( const char *filename );
void CL_TakeVideoFrame( void );
void CL_WriteAVIVideoFrame( const byte *imageBuffer, int size );
void CL_WriteAVIAudioFrame( const byte *pcmBuffer, int size );
qboolean CL_CloseAVI( void );
void CL_CloseAVILater( void );
qboolean CL_CloseAVIDue( void );
qboolean CL_VideoRecording( void );
