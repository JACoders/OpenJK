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

// cl_storyteller.cpp -- assemble a mission out of steps, then play it
//
// A story is a list of steps run one after the other: waits, a stop until the
// storyteller says go on, chat, console commands, and the RPMod commands the
// managers send (npc spawn/tele/kill/..., rpmodel add, rpeffect, rpshader remap and
// overlay, the shader manager's sky look).
// The panel has the actions to pick from, the story, and the selected step's
// settings. Commands go out paced by the server's flood protection, and a story
// keeps playing with the panel closed. Stories are saved in storyteller/*.story,
// one step a line: its action, 1 or 0 for whether it runs, and its settings.
//
// "When someone comes" waits for a player or NPC to come into a map trigger, or near a
// spot or an effect, or for a door to move. A story starting with it can be
// armed: a copy of it waits in the background and plays when that happens, once or
// every time, several at once. The server only sends this client who is near it, so the
// rest of the map is watched two more ways (see FAR AWAY): players with this client are
// told where the stories wait and say when they come or go, and the others' positions are
// asked of the server with rporigin, one a command. NPCs out of sight still can't be seen.
// It can also wait for someone to use a world thing (cl_worlditems.cpp) by its story name, or come
// into a walk-in world zone. A thing a story waits on later than the step it's at is too early:
// hidden from the players, or it shows them a message instead of being used (its step's Too early),
// until the story gets there.
//
// An If can ask who set off the When it's under, by name; a Play story step plays another saved
// story alongside. A Go back step plays again from an earlier step: the When before it, which
// waits again, the start, or a Mark by its name, so an Else can send a story back to wait.
// A When or an If can count only the players on one team, red or blue, as the server has them. Diagram shows the story as blocks: its Whens, its Ifs branching and joining,
// the stories it plays, which open in it when clicked. Its Panel shows the actions to drag into it,
// where the step goes marked as it's dragged, and the picked step's settings; blocks are dragged to
// move them, an If with all of it.
//
// Several stories can be open at once, each in a numbered tab, and steps copied between
// them: Ctrl+click and Shift+click pick several, Ctrl+C, Ctrl+X, Ctrl+V and Del act on
// them. The story playing keeps playing from its own tab whichever is shown.
//
// Where the stories armed wait, and the "when someone comes" of the one shown, are drawn
// in the world for the storyteller only: a ring round a spot or an effect, a box round a
// map trigger or a door, and the story's name over it (storyteller markers on|off).
//
// This lives in the engine rather than cgame so it works whatever cgame the
// server's mod ships (RPMod loads its own).

#include "client.h"
#include "qcommon/cm_public.h"
#include "cl_widgets.h"

#define ST_TOGGLE_CMD		"storyteller"
#define ST_SAVE_DIR			"storyteller"		// in the game folder
#define ST_SAVE_EXT			".story"

#define ST_MAX_STEPS		512
#define ST_MAX_FIELDS		12
#define ST_VALUE_LEN		192
#define ST_MAX_STORIES		512
#define ST_MESSAGE_MS		5000
#define ST_CONFIRM_MS		3000
#define ST_DOUBLECLICK_MS	400
#define ST_TRACE_DIST		8192.0f
#define ST_GROUND_HEIGHT	25.0f	// NPC origins sit this far above the floor
#define ST_MAX_JUMPS		16		// Go backs a story takes in a frame: one going round with nothing to wait on goes on next frame
#define ST_TEAM_RED			1		// a player's team, as the server's player info has it ("t")
#define ST_TEAM_BLUE		2

// layout, in 640x480
#define ST_ROW_H			13.0f
#define ST_CTRL_H			15.0f
#define ST_TEXT_SCALE		0.8f
#define ST_TOP_Y			46.0f
#define ST_ACTIONS_X		16.0f
#define ST_ACTIONS_W		150.0f
#define ST_ACTIONS_H		250.0f
#define ST_STEPS_X			176.0f
#define ST_STEPS_W			218.0f
#define ST_STEPS_H			330.0f
#define ST_EDIT_X			404.0f
#define ST_EDIT_W			220.0f
#define ST_EDIT_LABEL_W		64.0f
#define ST_BUTTON_Y			410.0f
#define ST_POPUP_X			170.0f
#define ST_POPUP_W			300.0f

typedef enum {
	ST_K_TEXT,
	ST_K_NUMBER,
	ST_K_CHOICE		// cycles through choices, '|' separated
} stKind_t;

typedef struct {
	const char	*label;
	stKind_t	kind;
	const char	*def;
	const char	*choices;
} stFieldDef_t;

typedef enum {
	ST_A_WAIT,
	ST_A_PAUSE,
	ST_A_TRIGGER,
	ST_A_IF,
	ST_A_ELSE,
	ST_A_ENDIF,
	ST_A_GOBACK,		// plays again from an earlier step
	ST_A_MARK,			// where a Go back can go, by its name
	ST_A_AND,			// right under an If (or And, Or): one more test, both must be true
	ST_A_OR,			// right under an If (or And, Or): one more test, either will do
	ST_A_SWITCH,		// plays the Case its value matches, else the Default
	ST_A_CASE,
	ST_A_DEFAULT,
	ST_A_ENDSWITCH,
	ST_A_SETVAR,		// a variable, shared by your stories, given a value
	ST_A_COMMAND,
	ST_A_SAY,
	ST_A_CENTER,
	ST_A_NOTIFY,
	ST_A_NPC_TALK,
	ST_A_OBJECTIVE,
	ST_A_GIVE,			// rpgive: health, armour, ammo, weapons or items
	ST_A_NPC_SPAWN,
	ST_A_NPC_TELE,
	ST_A_NPC_CMD,
	ST_A_NPC_WALK,
	ST_A_MODEL,
	ST_A_EFFECT,
	ST_A_SCREEN,
	ST_A_SHADER,
	ST_A_OVERLAY,
	ST_A_SKY,
	ST_A_LOCK,
	ST_A_SOUND,
	ST_A_MUSIC,
	ST_A_CINEMATIC,
	ST_A_CIN_START,
	ST_A_CAM_SHOT,
	ST_A_CAM_FOV,
	ST_A_CIN_BARS,
	ST_A_CIN_END,
	ST_A_PLAYSTORY,		// another saved story, played alongside
	ST_A_ASKROLL,		// a player asked for a Dice Master roll (cl_dice.cpp), waited for
	ST_NUM_ACTIONS
} stAction_t;

typedef struct {
	const char		*key;			// in story files
	const char		*name;
	const char		*category;
	const char		*desc;
	int				posField;		// first of X Y Z, -1 if it has no spot
	int				yawField;		// -1 if it has none
	int				numFields;
	stFieldDef_t	fields[ST_MAX_FIELDS];
} stActionDef_t;

#define ST_GIVE_WEAPONS		"stun_baton|melee|saber|blaster_pistol|concussion_rifle|bryar_pistol|blaster|disruptor|bowcaster|repeater|demp2|flechette|rocket_launcher|thermal|trip_mine|det_pack|all"
#define ST_GIVE_ITEMS		"seeker|shield|medpac|medpac_big|binoculars|sentry_gun|jetpack|healthdisp|ammodisp|eweb_holdable|cloak|all"
#define ST_NPC_COMMANDS		"kill|remove|freeze|unfreeze|emote|stop emote|follow me|stop following|dialog|no dialog|hologram|projector|no hologram"

// an If's fields, And's and Or's too: what it looks at (field 0) and how. A variable: its name in
// Which (1), how it compares in How many (8), with what in Name (3)
#define ST_IF_FIELDS \
		{ "Where", ST_K_CHOICE, "map trigger", "map trigger|world zone|someone says|someone uses|who set it off|the roll was|a variable" }, \
		{ "Which", ST_K_TEXT, "", NULL }, \
		{ "Who", ST_K_CHOICE, "any player", "any player|any NPC|anyone|me|named|red team|blue team" }, \
		{ "Name", ST_K_TEXT, "", NULL }, \
		{ "Radius", ST_K_NUMBER, "96", NULL }, \
		{ "X", ST_K_NUMBER, "", NULL }, \
		{ "Y", ST_K_NUMBER, "", NULL }, \
		{ "Z", ST_K_NUMBER, "", NULL }, \
		{ "How many", ST_K_CHOICE, "at least", "at least|at most|exactly|not|contains" }, \
		{ "Count", ST_K_NUMBER, "1", NULL }, \
		{ "Result", ST_K_CHOICE, "Success", "Critical failure|Failure|Success|Critical success" }

static const stActionDef_t stActions[ST_NUM_ACTIONS] = {
	{ "wait", "Wait", "Flow", "Waits this many seconds before the next step.", -1, -1, 1, {
		{ "Seconds", ST_K_NUMBER, "2", NULL } } },
	{ "pause", "Wait for me", "Flow", "Stops until you press Continue, or run /storyteller continue (bind it to a key). The note shows while it waits.", -1, -1, 1, {
		{ "Note", ST_K_TEXT, "", NULL } } },
	{ "trigger", "When someone comes", "Flow", "Waits until someone comes into a map trigger, a door moves, someone says one of the words (| between them), someone uses a world trigger (a world thing by its story name, from the world editor), comes into a walk-in world zone, or rolls an action of the Dice Master. Who can be a team's players only, red or blue. With For, they have to stay in that many seconds. A story starting with it can be armed. Players out of sight are found too: those with this client say where they are, the others are asked for with rporigin.", 5, -1, 12, {
		{ "Where", ST_K_CHOICE, "map trigger", "map trigger|world zone|door|someone says|someone uses|someone rolls" },
		{ "Which", ST_K_TEXT, "", NULL },
		{ "Who", ST_K_CHOICE, "any player", "any player|any NPC|anyone|me|named|red team|blue team" },
		{ "Name", ST_K_TEXT, "", NULL },
		{ "Radius", ST_K_NUMBER, "96", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL },
		{ "For (s)", ST_K_NUMBER, "0", NULL },
		{ "Too early", ST_K_CHOICE, "as ever", "as ever|hidden|a message" },
		{ "Message", ST_K_TEXT, "Maybe you should do something else first.", NULL },
		{ "Result", ST_K_CHOICE, "any", "any|a success or better|a critical success|a failure or worse|a critical failure" } } },
	{ "if", "If", "Flow", "Goes under a When step, and looks once, when the story gets to it: how many are in a map trigger or a walk-in world zone, or whether someone has said one of the words (| between them), or used the world thing by that story name, since the story began, or whether who set off the When above it has that name, or how the roll went (the roll its When or Ask for a roll waited for, else the last one by who set it off), or a variable's value. And and Or steps right under it add tests: (A and B) or C. True, the steps after it play; false, the ones after its Else, or after its End if.", 5, -1, 11, {
		ST_IF_FIELDS } },
	{ "else", "Else", "Flow", "The steps after it play when the If before it was false, up to its End if.", -1, -1, 0, { } },
	{ "endif", "End if", "Flow", "Where an If's steps end: the story goes on from here either way.", -1, -1, 0, { } },
	{ "goback", "Go back", "Flow", "Plays again from an earlier step: the When before it, which waits again, the start of the story, or a Mark by its name. Under an Else it sends a wrong answer back to wait: When someone uses the console, If who set it off is Rex, open the door, Else, Go back. Words said and triggers used count again from when it went back.", -1, -1, 2, {
		{ "To", ST_K_CHOICE, "the When before it", "the When before it|the start|a mark" },
		{ "Mark", ST_K_TEXT, "", NULL } } },
	{ "mark", "Mark", "Flow", "A place in the story a Go back can go back to, by this name.", -1, -1, 1, {
		{ "Name", ST_K_TEXT, "", NULL } } },
	{ "and", "And", "Flow", "Goes right under an If (or an And or Or under it): one more test, which must be true too. If A, And B, Or C is (A and B) or C.", 5, -1, 11, {
		ST_IF_FIELDS } },
	{ "or", "Or", "Flow", "Goes right under an If (or an And or Or under it): one more test; the If is true when either side is. If A, And B, Or C is (A and B) or C.", 5, -1, 11, {
		ST_IF_FIELDS } },
	{ "switch", "Switch", "Flow", "Plays the steps after the Case its value matches, else after its Default, up to its End switch: a variable's value, who set off the When above, how the roll went or its total, or the word said in chat.", -1, -1, 2, {
		{ "On", ST_K_CHOICE, "a variable", "a variable|who set it off|the roll's result|the roll's total|the word said" },
		{ "Variable", ST_K_TEXT, "", NULL } } },
	{ "case", "Case", "Flow", "Under a Switch: its steps play when the Switch's value is one of these (| between them). Numbers as numbers, words in any case, a name in part. The next Case ends them.", -1, -1, 1, {
		{ "Is", ST_K_TEXT, "", NULL } } },
	{ "default", "Default", "Flow", "Under a Switch, after its Cases: its steps play when no Case matched.", -1, -1, 0, { } },
	{ "endswitch", "End switch", "Flow", "Where a Switch's cases end: the story goes on from here whichever played.", -1, -1, 0, { } },
	{ "setvar", "Set a variable", "Flow", "Gives a variable a value: typed, plus or minus a number (a counter), who set off the When above, how the roll went or its total, the word said, or how many are in a map trigger or world zone now. Variables are shared by your stories until you leave the server; an If, And, Or or Switch looks at them. /storyteller vars lists them.", -1, -1, 10, {
		{ "From", ST_K_CHOICE, "a value", "a value|plus|minus|who set it off|the roll's result|the roll's total|the word said|how many in a map trigger|how many in a world zone|nothing (clear it)" },
		{ "Which", ST_K_TEXT, "", NULL },
		{ "Who", ST_K_CHOICE, "any player", "any player|any NPC|anyone|me|named|red team|blue team" },
		{ "Name", ST_K_TEXT, "", NULL },
		{ "Radius", ST_K_NUMBER, "96", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL },
		{ "Variable", ST_K_TEXT, "", NULL },
		{ "Value", ST_K_TEXT, "", NULL } } },
	{ "command", "Run a command", "Flow", "Runs it as if typed in the console, e.g. rpcinematic intro, or exec mission.cfg. Separate several with ;", -1, -1, 1, {
		{ "Command", ST_K_TEXT, "", NULL } } },
	{ "say", "Say", "Speech", "Says this in chat, as you, or as one of the players on the server: by their number or a part of their name, or who set it off. As a player it shows in chat as theirs for everyone with this client (sent through C1B3R).", -1, -1, 3, {
		{ "Text", ST_K_TEXT, "", NULL },
		{ "As", ST_K_CHOICE, "me", "me|a player|who set it off" },
		{ "Player", ST_K_TEXT, "", NULL } } },
	{ "center", "Center message", "Speech", "Shows the text in the middle of the screen with rpcentersay, for everyone (all), one player, or who set it off (the When before it). 0 seconds keeps each player's own setting. Place moves it down: to the bottom of the screen, or a number of lines. Typewriter shows it a letter at a time, each with the sound, this many ms apart.", -1, -1, 8, {
		{ "Who", ST_K_TEXT, "all", NULL },
		{ "Seconds", ST_K_NUMBER, "3", NULL },
		{ "Text", ST_K_TEXT, "", NULL },
		{ "Place", ST_K_CHOICE, "as it is", "as it is|bottom|lines down" },
		{ "Lines", ST_K_NUMBER, "8", NULL },
		{ "Typewriter", ST_K_CHOICE, "no", "no|yes" },
		{ "Letter ms", ST_K_NUMBER, "100", NULL },
		{ "Sound", ST_K_TEXT, "sound/interface/sub_select", NULL } } },
	{ "notify", "Notification", "Speech", "Shows the text in the top left corner with rpnotify, for everyone (all), one player, several (commas between them) or who set it off, this many seconds. A countdown is a live count of the seconds left (rpnotify's <timer>), on each player's screen; or type <timer> in the text where it goes. Do: clear them takes every notification off their screens instead.", -1, -1, 5, {
		{ "Who", ST_K_TEXT, "all", NULL },
		{ "Seconds", ST_K_NUMBER, "10", NULL },
		{ "Text", ST_K_TEXT, "", NULL },
		{ "Countdown", ST_K_CHOICE, "no", "no|after the text|before the text" },
		{ "Do", ST_K_CHOICE, "show it", "show it|clear them" } } },
	{ "npctalk", "NPC talk", "Speech", "The NPC says it in chat, as a player would, for everyone with this client (sent through C1B3R). The emote is played on the NPC with npc emote.", -1, -1, 5, {
		{ "NPC", ST_K_TEXT, "", NULL },
		{ "Name", ST_K_TEXT, "", NULL },
		{ "Name color", ST_K_TEXT, "^7", NULL },
		{ "Emote", ST_K_TEXT, "none", NULL },
		{ "Text", ST_K_TEXT, "", NULL } } },
	{ "objective", "Objective", "Speech", "Adds to the mission's objectives, listed on the left while Esc is up, for everyone with this client (sent through C1B3R). Done strikes one through; it and undone and remove take its number or its text. Clear takes them all, or with done only the struck ones.", -1, -1, 2, {
		{ "Do", ST_K_CHOICE, "add", "add|done|undone|remove|clear|title" },
		{ "Text", ST_K_TEXT, "", NULL } } },
	{ "give", "Give", "Players", "Gives a player, several (commas between them), or everyone (all), health, armour, ammo, weapons or items with rpgive, or takes a weapon or an item away (till they respawn). An amount for health, armour or ammo is what it's set to; none fills it up. Player who set it off gives it to whoever set off the When before it (or used the world trigger).", -1, -1, 5, {
		{ "Player", ST_K_TEXT, "all", NULL },
		{ "Give", ST_K_CHOICE, "weapon", "weapon|item|health|armor|ammo|all|take a weapon|take an item" },
		{ "Amount", ST_K_NUMBER, "", NULL },
		{ "Weapon", ST_K_CHOICE, "blaster", ST_GIVE_WEAPONS },
		{ "Item", ST_K_CHOICE, "medpac", ST_GIVE_ITEMS } } },
	{ "npcspawn", "Spawn NPC", "NPCs", "Spawns an NPC at the spot, as the NPC manager does. Give it a targetname to command it in later steps.", 6, 9, 10, {
		{ "Type", ST_K_TEXT, "", NULL },
		{ "Targetname", ST_K_TEXT, "", NULL },
		{ "Team", ST_K_CHOICE, "default", "default|player|enemy" },
		{ "Vehicle", ST_K_CHOICE, "no", "no|yes" },
		{ "Model", ST_K_TEXT, "", NULL },
		{ "Scale", ST_K_NUMBER, "", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL },
		{ "Yaw", ST_K_NUMBER, "0", NULL } } },
	{ "npctele", "Teleport NPC", "NPCs", "Teleports the NPCs with this targetname (or number, or all) to the spot.", 1, 4, 5, {
		{ "Target", ST_K_TEXT, "", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL },
		{ "Yaw", ST_K_NUMBER, "0", NULL } } },
	{ "npccmd", "NPC command", "NPCs", "Runs an npc command on the NPCs with this targetname (or number, or all). Emote and dialog take a value.", -1, -1, 3, {
		{ "Target", ST_K_TEXT, "", NULL },
		{ "Command", ST_K_CHOICE, "kill", ST_NPC_COMMANDS },
		{ "Value", ST_K_TEXT, "", NULL } } },
	{ "npcwalk", "Walk NPC", "NPCs", "Walks the NPCs with this targetname (or number, or several with commas between, keeping their places) along a route made in the NPC manager's Walk row, once or round and round. Everyone with this client sees them walk; the others see them hop from spot to spot.", -1, -1, 4, {
		{ "Target", ST_K_TEXT, "", NULL },
		{ "Route", ST_K_TEXT, "", NULL },
		{ "Pace", ST_K_CHOICE, "walk", "walk|run" },
		{ "Loop", ST_K_CHOICE, "no", "no|yes" } } },
	{ "model", "Place model", "World", "Places a model at the spot with rpmodel add, as the model manager does. Scale is in percent. A name is its targetname on the server, as Shift+Enter gives in the model manager: later steps, rpmodel remove <name> and modelmanager remove <name> find it by it.", 1, 5, 10, {
		{ "Model", ST_K_TEXT, "", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL },
		{ "Pitch", ST_K_NUMBER, "0", NULL },
		{ "Yaw", ST_K_NUMBER, "0", NULL },
		{ "Roll", ST_K_NUMBER, "0", NULL },
		{ "Scale", ST_K_NUMBER, "100", NULL },
		{ "Solid", ST_K_CHOICE, "yes", "yes|no" },
		{ "Name", ST_K_TEXT, "", NULL } } },
	{ "effect", "Play effect", "World", "Plays an effect at the spot with rpeffect, once or looping.", 2, 6, 8, {
		{ "Effect", ST_K_TEXT, "", NULL },
		{ "Play", ST_K_CHOICE, "once", "once|loop" },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL },
		{ "Pitch", ST_K_NUMBER, "0", NULL },
		{ "Yaw", ST_K_NUMBER, "0", NULL },
		{ "Roll", ST_K_NUMBER, "0", NULL } } },
	{ "screen", "Screen effect", "World", "RPMod's alarm, fade out and camera shake, for everyone. Intensity and duration are for the shake.", -1, -1, 3, {
		{ "Effect", ST_K_CHOICE, "fade out", "fade out|fade in|alarm|stop alarm|camera shake" },
		{ "Intensity", ST_K_NUMBER, "5", NULL },
		{ "Duration", ST_K_NUMBER, "2", NULL } } },
	{ "shader", "Remap shader", "World", "Swaps a shader for another with rpshader remap, as the shader manager does. With no shader to put instead, it puts the shader back as it was (rpshader unmap).", -1, -1, 3, {
		{ "From", ST_K_TEXT, "", NULL },
		{ "To", ST_K_TEXT, "", NULL },
		{ "Time offset", ST_K_NUMBER, "", NULL } } },
	{ "overlay", "Screen overlay", "World", "Draws a shader over everyone's screen with rpshader overlay, or takes it away (by its shader or its number in the list). X, Y, width and height are on a 640x480 screen; empty is the whole screen.", -1, -1, 7, {
		{ "Do", ST_K_CHOICE, "add", "add|remove|remove all" },
		{ "Shader", ST_K_TEXT, "", NULL },
		{ "Fade", ST_K_NUMBER, "", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Width", ST_K_NUMBER, "", NULL },
		{ "Height", ST_K_NUMBER, "", NULL } } },
	{ "sky", "Sky look", "World", "Tints the map's sky (red green blue, 255 as it is), spins it round (degrees a second) and turns it, as the shader manager's Sky tab does; a 3D skybox's view also moves. For everyone with this client, until the map changes (sent through C1B3R).", -1, -1, 7, {
		{ "Do", ST_K_CHOICE, "set", "set|reset" },
		{ "Colour", ST_K_TEXT, "255 255 255", NULL },
		{ "Spin", ST_K_NUMBER, "0", NULL },
		{ "Around", ST_K_NUMBER, "0", NULL },
		{ "Tilt", ST_K_NUMBER, "0", NULL },
		{ "Roll", ST_K_NUMBER, "0", NULL },
		{ "Move", ST_K_TEXT, "0 0 0", NULL } } },
	{ "lock", "Lock", "World", "Locks a door or a trigger_multiple with rplock, for that rank and up (-1 no one, 0 anyone with an account), or unlocks it. The target is its targetname or entity number; the map editor's Locks tab shows both. The name is shown to whoever it refuses.", -1, -1, 4, {
		{ "Do", ST_K_CHOICE, "lock", "lock|unlock|unlock all" },
		{ "Target", ST_K_TEXT, "", NULL },
		{ "Rank", ST_K_NUMBER, "0", NULL },
		{ "Name", ST_K_TEXT, "", NULL } } },
	{ "sound", "Play sound", "World", "Plays a sound with rpsound: once, looping (until removed) or local, to everyone, you, a player (or who set it off) or at a spot. Pick it in the sound manager to hear it first.", 4, -1, 7, {
		{ "Sound", ST_K_TEXT, "", NULL },
		{ "Play", ST_K_CHOICE, "once", "once|loop|local" },
		{ "To", ST_K_CHOICE, "everyone", "everyone|me|player|who set it off|spot" },
		{ "Player", ST_K_TEXT, "", NULL },
		{ "X", ST_K_NUMBER, "", NULL },
		{ "Y", ST_K_NUMBER, "", NULL },
		{ "Z", ST_K_NUMBER, "", NULL } } },
	{ "music", "Change music", "World", "Changes the music for everyone with rpmusic: a file from the music folder, the map's own again, or none. Pick it in the music manager to hear it first.", -1, -1, 2, {
		{ "Do", ST_K_CHOICE, "play", "play|map default|none" },
		{ "Music", ST_K_TEXT, "", NULL } } },
	{ "cinematic", "Play cinematic", "Cinematic", "Plays a cinematic made in the cinematic manager for everyone with this client, or for who set it off (the When before it) alone: its camera shots, and what the players and NPCs in it do. For one player, its camera, bars, texts and extras are theirs alone; what it does on the server (NPCs moved, words, emotes) everyone there still sees. Edit opens it there (or /cinematicmanager <name>). It goes out a part a second first, then plays; the story waits for it to end unless told not to.", -1, -1, 3, {
		{ "Cinematic", ST_K_TEXT, "", NULL },
		{ "Wait", ST_K_CHOICE, "until it ends", "until it ends|no" },
		{ "For", ST_K_CHOICE, "everyone", "everyone|who set it off" } } },
	{ "cinstart", "Start cinematic", "Cinematic", "Takes everyone with this client from their own view to the cinematic camera, starting where each of them looks from. Camera shots start one too. Players can leave it with /cincam stop.", -1, -1, 2, {
		{ "HUD", ST_K_CHOICE, "hide", "hide|show" },
		{ "Bars", ST_K_CHOICE, "on", "on|off" } } },
	{ "camshot", "Camera shot", "Cinematic", "Plays a shot made in the camera editor: Edit shot opens it there (or /cincam edit <name>). Fly where it should go, add spots, see the trail and preview it; its focus, fades and the NPCs walking in it are there too. Waits for the shot to end unless told not to.", -1, -1, 2, {
		{ "Shot", ST_K_TEXT, "", NULL },
		{ "Wait", ST_K_CHOICE, "until it ends", "until it ends|no" } } },
	{ "camfov", "Camera zoom", "Cinematic", "Zooms to the FOV (like cg_fov: smaller is closer) over the seconds; 0 seconds is at once.", -1, -1, 2, {
		{ "FOV", ST_K_NUMBER, "40", NULL },
		{ "Seconds", ST_K_NUMBER, "2", NULL } } },
	{ "cinbars", "Black bars", "Cinematic", "Slides the black bars in at the top and the bottom, or out. They work without the camera too.", -1, -1, 2, {
		{ "Bars", ST_K_CHOICE, "on", "on|off" },
		{ "Seconds", ST_K_NUMBER, "1", NULL } } },
	{ "cinend", "End cinematic", "Cinematic", "Everyone is back in their own view, and the bars slide out.", -1, -1, 0, {
		{ NULL, ST_K_TEXT, NULL, NULL } } },
	{ "playstory", "Play story", "Flow", "Plays another saved story, alongside this one, which goes on: from its start, and when it starts with a When, once that's set off. It shows in Armed until it's over. After a When someone uses a trigger, using the trigger plays it.", -1, -1, 1, {
		{ "Story", ST_K_TEXT, "", NULL } } },
	{ "askroll", "Ask for a roll", "Flow", "Asks a player for a roll of the Dice Master (the datapad's Dice): an action of a system, against its DC or this one. They're told, and roll on their datapad or with /dicemaster roll; C1B3R rolls the dice. The story waits for it, then an If the roll was ... goes on by how it went (Give up after: the If is then false). You have to run the system, and they need the client with a linked game and a character in it.", -1, -1, 7, {
		{ "System", ST_K_TEXT, "", NULL },
		{ "Action", ST_K_TEXT, "", NULL },
		{ "DC", ST_K_NUMBER, "", NULL },
		{ "Who", ST_K_CHOICE, "who set it off", "who set it off|named" },
		{ "Name", ST_K_TEXT, "", NULL },
		{ "Give up after (s)", ST_K_NUMBER, "120", NULL },
		{ "Label", ST_K_TEXT, "", NULL } } },
};

typedef struct {
	stAction_t	action;
	qboolean	enabled;
	char		values[ST_MAX_FIELDS][ST_VALUE_LEN];
} stStep_t;

typedef struct {
	int			sel, scroll;
	int			shownSel;		// the selection last brought into view
	int			lastClickTime, lastClickRow;
} stList_t;

typedef enum {
	ST_POPUP_NONE,
	ST_POPUP_SAVE,
	ST_POPUP_LOAD,
	ST_POPUP_ARMED,
	ST_POPUP_CHOOSE
} stPopup_t;

// what the choose popup lists
typedef enum {
	ST_CHOOSE_TRIGGER,
	ST_CHOOSE_DOOR,
	ST_CHOOSE_EFFECT,
	ST_CHOOSE_ROUTE
} stChoose_t;

#define ST_MAX_PEOPLE	128

// a story playing: the one being edited, or an armed one
typedef struct {
	qboolean	running;
	int			pc;				// the step being run
	int			stepStart;		// when a wait began, 0 = not yet
	qboolean	waiting;		// at a "wait for me"
	qboolean	goOn;			// told to go on past it
	int			sent;			// commands sent this run
	qboolean	extraDue;		// the step's own command is out, its second one isn't
	int			shotUntil;		// a camera shot plays until then

	// at a "when someone comes": who was in at the last look, so only someone new sets it off
	qboolean	watching;
	int			inside[ST_MAX_PEOPLE];
	int			numInside;
	int			moverTime, moverATime;	// the door's last move
	char		by[MAX_QPATH];			// who set it off
	int			since[ST_MAX_PEOPLE];	// when each one inside came in, to stay a while
	int			chatFrom;				// the chat heard since then counts
	int			started;				// cls.realtime the story began, for an If's chat
	int			rollDegree;				// how the roll waited for went (0 critical failure .. 3), -1 none
	int			rollTotal;				// and its total
	char		word[64];				// the word said that set off a When someone says, "" none
	int			askToken;				// Ask for a roll: cl_dice.cpp's token, 0 not asked yet

	// a typewriter centre message: the letters shown, whether the next one's sound is out, and
	// when the next one goes
	int			typed;
	qboolean	typeSounded;
	int			typeNext;
} stRun_t;

/*
===============================================================================

Variables: shared by every story this game runs (the one edited, the armed ones), until it leaves
the server. A value is text; a number is text that reads as one

===============================================================================
*/

#define ST_MAX_VARS		64
#define ST_VAR_NAME		32
#define ST_VAR_VALUE	128

static struct {
	char	name[ST_VAR_NAME];
	char	value[ST_VAR_VALUE];
} stVars[ST_MAX_VARS];
static int stNumVars;

// a variable's name: letters, digits and _, 1 to 31 of them
static qboolean ST_VarName( const char *name ) {
	int n = 0;

	for ( ; *name; name++, n++ ) {
		if ( !( ( *name >= 'a' && *name <= 'z' ) || ( *name >= 'A' && *name <= 'Z' ) || ( *name >= '0' && *name <= '9' ) || *name == '_' ) )
			return qfalse;
	}
	return (qboolean)( n > 0 && n < ST_VAR_NAME );
}

// text that reads as a number, all of it
static qboolean ST_ReadsAsNumber( const char *s ) {
	char *end;

	while ( *s == ' ' )
		s++;
	if ( !*s )
		return qfalse;
	strtod( s, &end );
	while ( *end == ' ' )
		end++;
	return (qboolean)( *end == '\0' );
}

// a number written as people do: 3, not 3.000000
static const char *ST_NumberText( double n ) {
	if ( n == (double)(long long)n && n > -1e15 && n < 1e15 )
		return va( "%lld", (long long)n );
	return va( "%g", n );
}

static int ST_VarFind( const char *name ) {
	for ( int i = 0; i < stNumVars; i++ ) {
		if ( !Q_stricmp( stVars[i].name, name ) )
			return i;
	}
	return -1;
}

// its value, "" when it has none
static const char *ST_VarGet( const char *name ) {
	const int i = ST_VarFind( name );

	return i >= 0 ? stVars[i].value : "";
}

// given a value; NULL clears it
static void ST_VarSet( const char *name, const char *value ) {
	int i = ST_VarFind( name );

	if ( !value ) {
		if ( i >= 0 )
			stVars[i] = stVars[--stNumVars];
		return;
	}
	if ( i < 0 ) {
		if ( stNumVars >= ST_MAX_VARS ) {
			Com_Printf( S_COLOR_YELLOW "Storyteller: %i variables at most; %s not kept\n", ST_MAX_VARS, name );
			return;
		}
		i = stNumVars++;
		Q_strncpyz( stVars[i].name, name, sizeof( stVars[i].name ) );
	}
	Q_strncpyz( stVars[i].value, value, sizeof( stVars[i].value ) );
}

// a value against another, as an If's How many says: at least, at most, exactly, not, contains.
// Numbers as numbers when both read as one, else words in any case
static qboolean ST_Compare( const char *have, const char *how, const char *want ) {
	const qboolean numbers = (qboolean)( ST_ReadsAsNumber( have ) && ST_ReadsAsNumber( want ) );

	if ( !Q_stricmp( how, "contains" ) )
		return (qboolean)( !want[0] || Q_stristr( have, want ) != NULL );
	if ( numbers ) {
		const double a = atof( have ), b = atof( want );

		if ( !Q_stricmp( how, "at least" ) )	return (qboolean)( a >= b );
		if ( !Q_stricmp( how, "at most" ) )		return (qboolean)( a <= b );
		if ( !Q_stricmp( how, "not" ) )			return (qboolean)( a != b );
		return (qboolean)( a == b );
	}
	if ( !Q_stricmp( how, "at least" ) )	return (qboolean)( Q_stricmp( have, want ) >= 0 );
	if ( !Q_stricmp( how, "at most" ) )		return (qboolean)( Q_stricmp( have, want ) <= 0 );
	if ( !Q_stricmp( how, "not" ) )			return (qboolean)( Q_stricmp( have, want ) != 0 );
	return (qboolean)( !Q_stricmp( have, want ) );
}

// the last match's word (ST_HasWords) and roll total (ST_RolledSince), for the run that asked
static char stMatchedWord[64];
static int stMatchedTotal;

static const char *stDegrees[4] = { "Critical failure", "Failure", "Success", "Critical success" };

// what a story knows of what happened, as text: who set it off (colours out), how the roll went or its
// total, the word said; "" when it doesn't know
static const char *ST_RunValue( const stRun_t *r, const char *what ) {
	static char text[MAX_QPATH];

	if ( !Q_stricmp( what, "who set it off" ) ) {
		Q_strncpyz( text, r->by, sizeof( text ) );
		Q_StripColor( text );
		return text;
	}
	if ( !Q_stricmp( what, "the roll's result" ) )
		return r->rollDegree >= 0 && r->rollDegree < 4 ? stDegrees[r->rollDegree] : "";
	if ( !Q_stricmp( what, "the roll's total" ) )
		return r->rollDegree >= 0 ? va( "%i", r->rollTotal ) : "";
	if ( !Q_stricmp( what, "the word said" ) )
		return r->word;
	return "";
}

// a new server: its stories' variables start again (a map change keeps them)
static char stVarsServer[MAX_OSPATH];

static void ST_VarsFrame( void ) {
	if ( cls.state != CA_ACTIVE || !Q_stricmp( stVarsServer, cls.servername ) )
		return;
	Q_strncpyz( stVarsServer, cls.servername, sizeof( stVarsServer ) );
	stNumVars = 0;
}

static void ST_Vars_f( qboolean clear ) {
	if ( clear ) {
		stNumVars = 0;
		Com_Printf( "Storyteller: variables cleared\n" );
		return;
	}
	if ( !stNumVars ) {
		Com_Printf( "Storyteller: no variables yet (a Set a variable step gives one)\n" );
		return;
	}
	Com_Printf( "Storyteller variables, shared by your stories:\n" );
	for ( int i = 0; i < stNumVars; i++ )
		Com_Printf( "  %s = %s\n", stVars[i].name, stVars[i].value[0] ? stVars[i].value : S_COLOR_GREY "(empty)" );
}

typedef enum {
	ST_PICK_NONE,
	ST_PICK_MODEL,
	ST_PICK_EFFECT,
	ST_PICK_SHADER,
	ST_PICK_OVERLAY,
	ST_PICK_SKY,
	ST_PICK_NPC_SPAWN,
	ST_PICK_NPC_MANAGE,
	ST_PICK_SOUND,
	ST_PICK_MUSIC,
	ST_PICK_LOCK,
	ST_PICK_TRIGGER,	// a map trigger or a door, clicked in the map editor
	ST_PICK_WORLD,		// a world zone made in the world editor, by its story name
	ST_PICK_CENTER_SOUND	// a typewriter centre message's sound
} stPick_t;

#define ST_MAX_PICKED	64

#define ST_F_NONE		-1
#define ST_F_SAVE_NAME	-2

// the actions list: a category's header, then its actions
typedef struct {
	const char	*header;		// NULL for an action
	stAction_t	action;
	int			kind;			// a "when": which of stWhenKinds, else -1
} stActionRow_t;

// the kinds of "when", each its own action in the list; its Where, in the story file
#define ST_WHEN_ARMED	" A story starting with it can be armed: it plays each time it's set off."
#define ST_WHEN_FAR		" Players out of sight are found too: those with this client say where they are, the others are asked for with rporigin."
// world: listed under World triggers; old: no longer in the list to add (comes near a spot or
// an effect, from before the world editor's zones), stories that have them still play them
static const struct {
	const char	*where;
	const char	*name;
	const char	*desc;
	qboolean	world;
	qboolean	old;
} stWhenKinds[] = {
	{ "map trigger", "When someone enters a map trigger", "Waits until someone comes into one of the map's own triggers: stand in it and press I stand in, or pick it from the list. With For, they have to stay in that many seconds." ST_WHEN_ARMED ST_WHEN_FAR, qfalse, qfalse },
	{ "near a spot", "When someone comes near a spot", "Waits until someone comes within the radius of a spot, where you stand when it's added. With For, they have to stay that many seconds." ST_WHEN_ARMED ST_WHEN_FAR, qfalse, qtrue },
	{ "near an effect", "When someone comes near an effect", "Waits until someone comes within the radius of an effect placed with the effect manager. With For, they have to stay that many seconds." ST_WHEN_ARMED ST_WHEN_FAR, qfalse, qtrue },
	{ "world zone", "When someone enters a world zone", "Waits until someone comes into a walk-in zone built with the world editor (/world), by its story name: stand in it, or pick it from the list. With For, they have to stay in that many seconds." ST_WHEN_ARMED ST_WHEN_FAR, qtrue, qfalse },
	{ "door", "When a door moves", "Waits until one of the map's doors opens or closes: aim at it, or pick it from the list. Your game only sees a door while it's near you." ST_WHEN_ARMED, qfalse, qfalse },
	{ "someone says", "When someone says", "Waits until someone says one of the words in chat, | between them." ST_WHEN_ARMED, qfalse, qfalse },
	{ "someone uses", "When someone uses a world trigger", "Waits until someone uses a world thing (an object, a zone or a body built with /world) by its story name: one with a search time only once it's been held that long. Too early: while the story is at an earlier step (or waits armed for its first), the thing is hidden from the players with this client, or shows them the message instead of being used; as ever, it's left as it is." ST_WHEN_ARMED, qtrue, qfalse },
	{ "someone rolls", "When someone rolls", "Waits until someone rolls an action of the Dice Master (the datapad's Dice), of any system: the action by its name, or any; and how it went, if it matters. An If the roll was ... under it looks at that roll. The players need the client." ST_WHEN_ARMED, qfalse, qfalse },
};

static int ST_WhenKind( const char *where ) {
	if ( !Q_stricmp( where, "door or button" ) )
		where = "door";
	for ( int i = 0; i < (int)ARRAY_LEN( stWhenKinds ); i++ ) {
		if ( !Q_stricmp( where, stWhenKinds[i].where ) )
			return i;
	}
	return 0;
}

static struct {
	qboolean	open;

	// the diagram: the story shown as blocks, or one it plays, opened from it
	qboolean	diagram;
	float		dgScrollX, dgScrollY;
	stStep_t	*dgSteps;			// a story it plays, read for the diagram; NULL the one shown
	int			dgNumSteps;
	char		dgName[MAX_QPATH];
	char		dgHover[MAX_STRING_CHARS];
	qboolean	dgPanel;			// the actions and the picked step's settings beside it
	int			dgDrag;				// what's held down on: 0 nothing, 1 an action, 2 blocks
	int			dgDragRow;			// the action's row, or the block's step
	float		dgPressX, dgPressY;
	qboolean	dgDragging;			// moved far enough to be a drag
	qboolean	dgClearOnUp;		// a plain click on one of several picked: just it, once let go
	int			font;

	// input; clicks and the wheel are handled where the control under them is drawn
	float		cursorX, cursorY;
	qboolean	click;
	float		clickX, clickY;
	int			wheel;
	int			focus;			// field of the selected step, or ST_F_*

	// the story
	stStep_t	steps[ST_MAX_STEPS];
	int			numSteps;
	char		name[MAX_QPATH];	// "" = not saved yet
	qboolean	dirty;
	stList_t	stepList;
	byte		marked[ST_MAX_STEPS];	// picked with Ctrl or Shift, with the selected one
	int			anchor;				// where a Shift+click picks from

	stActionRow_t	actionRows[ST_NUM_ACTIONS * 2 + 8];
	int				numActionRows;
	stList_t		actionList;

	// save and load
	stPopup_t	popup;
	char		saveName[MAX_QPATH];
	char		stories[ST_MAX_STORIES][MAX_QPATH];
	int			numStories;
	stList_t	storyList;
	qboolean	confirmNew;
	int			confirmTime;

	// playing
	stRun_t		run;
	int			runTab;			// the tab the story playing is in
	int			nextSend;		// for every story: the server's flood protection is per client
	int			confirmClose;	// cls.realtime a tab with changes was asked to close, 0 none

	// the armed stories, and the list a trigger step picks from
	stList_t	armedList;
	int			armTimes;			// the "Arm: N times" button's
	stChoose_t	chooseKind;
	stList_t	chooseList;

	// a manager opened from a step: what it sends comes back as steps
	stPick_t	pick;
	int			pickStep;		// the step it was opened from
	char		picked[ST_MAX_PICKED][MAX_STRING_CHARS];
	int			numPicked;
	char		pickedTrigger[ST_VALUE_LEN];	// what the map editor's click gave

	char		message[MAX_STRING_CHARS];
	int			messageTime;
} st;

static void ST_OpenArmed( void );
static void ST_OpenChoose( stChoose_t kind );
static qboolean ST_MarkersOn( void );

// the stories open, one in each tab; the one shown is in st, the others kept here
#define ST_MAX_TABS		8
typedef struct {
	stStep_t	*steps;			// while another tab is shown
	int			numSteps;
	char		name[MAX_QPATH];
	qboolean	dirty;
	stList_t	stepList;
	byte		marked[ST_MAX_STEPS];
} stTab_t;

static stTab_t	stTabs[ST_MAX_TABS];
static int		stNumTabs = 1, stActiveTab;

// steps copied, to paste in this story or another
static stStep_t	*stClip;
static int		stNumClip;

// the story playing is the one shown
static qboolean ST_RunHere( void ) {
	return (qboolean)( st.run.running && st.runTab == stActiveTab );
}

// the steps of the story playing, wherever its tab is
static stStep_t *ST_RunSteps( int *numSteps ) {
	if ( st.runTab == stActiveTab || st.runTab < 0 || st.runTab >= stNumTabs || !stTabs[st.runTab].steps ) {
		*numSteps = st.numSteps;
		return st.steps;
	}
	*numSteps = stTabs[st.runTab].numSteps;
	return stTabs[st.runTab].steps;
}

static vec4_t stWhite		= { 1.0f, 1.0f, 1.0f, 1.0f };
static vec4_t stPanel		= { 0.0f, 0.0f, 0.0f, 0.65f };
static vec4_t stPanelOpaque	= { 0.05f, 0.05f, 0.05f, 0.95f };
static vec4_t stPanelLight	= { 0.15f, 0.15f, 0.15f, 0.8f };
static vec4_t stPanelFocus	= { 0.1f, 0.2f, 0.3f, 0.9f };
static vec4_t stHighlight	= { 0.2f, 0.45f, 0.8f, 0.8f };
static vec4_t stHover		= { 1.0f, 1.0f, 1.0f, 0.12f };
static vec4_t stHoverBox	= { 0.25f, 0.25f, 0.25f, 0.9f };
static vec4_t stDanger		= { 0.6f, 0.15f, 0.15f, 0.9f };
static vec4_t stBorder		= { 0.5f, 0.5f, 0.5f, 0.8f };
static vec4_t stDim			= { 0.7f, 0.7f, 0.7f, 1.0f };
static vec4_t stAccent		= { 1.0f, 0.8f, 0.3f, 1.0f };
static vec4_t stRunning		= { 0.2f, 0.6f, 0.25f, 0.8f };
static vec4_t stMarked		= { 0.2f, 0.45f, 0.8f, 0.4f };

/*
===============================================================================

STEPS

===============================================================================
*/

static void ST_Message( const char *text ) {
	Q_strncpyz( st.message, text, sizeof( st.message ) );
	st.messageTime = cls.realtime;
}

static const stActionDef_t *ST_Def( const stStep_t *s ) {
	return &stActions[s->action];
}

static stStep_t *ST_SelectedStep( void ) {
	if ( st.stepList.sel < 0 || st.stepList.sel >= st.numSteps )
		return NULL;
	return &st.steps[st.stepList.sel];
}

// a choice field's choices, one at a time
static int ST_NumChoices( const char *choices ) {
	int n = 1;

	for ( ; *choices; choices++ ) {
		if ( *choices == '|' )
			n++;
	}
	return n;
}

static const char *ST_Choice( const char *choices, int index ) {
	static char buf[64];
	const char *end;

	while ( index-- > 0 ) {
		choices = strchr( choices, '|' );
		if ( !choices )
			return "";
		choices++;
	}
	end = strchr( choices, '|' );
	Q_strncpyz( buf, choices, end ? Q_min( (int)sizeof( buf ), (int)( end - choices ) + 1 ) : (int)sizeof( buf ) );
	return buf;
}

static int ST_ChoiceIndex( const char *choices, const char *value ) {
	const int n = ST_NumChoices( choices );

	for ( int i = 0; i < n; i++ ) {
		if ( !Q_stricmp( ST_Choice( choices, i ), value ) )
			return i;
	}
	return 0;
}

static float ST_Number( const stStep_t *s, int field ) {
	return (float)atof( s->values[field] );
}

static int ST_Round( float v ) {
	return (int)floorf( v + 0.5f );
}

static void ST_SetDefaults( stStep_t *s ) {
	const stActionDef_t *def = ST_Def( s );

	memset( s->values, 0, sizeof( s->values ) );
	for ( int i = 0; i < def->numFields; i++ )
		Q_strncpyz( s->values[i], def->fields[i].def, ST_VALUE_LEN );
}

// where the player stands, and the yaw they look along
static void ST_FillHere( stStep_t *s ) {
	const stActionDef_t *def = ST_Def( s );

	if ( def->posField < 0 || !cl.snap.valid )
		return;
	for ( int i = 0; i < 3; i++ )
		Com_sprintf( s->values[def->posField + i], ST_VALUE_LEN, "%i", ST_Round( cl.snap.ps.origin[i] ) );
	if ( def->yawField >= 0 )
		Com_sprintf( s->values[def->yawField], ST_VALUE_LEN, "%i", ST_Round( AngleNormalize360( cl.viewangles[YAW] ) ) );
}

// where the crosshair points, facing the player
static qboolean ST_FillAim( stStep_t *s ) {
	const stActionDef_t *def = ST_Def( s );
	vec3_t start, forward, end, pos;
	trace_t tr;

	if ( def->posField < 0 || !cl.snap.valid )
		return qfalse;
	VectorCopy( cl.snap.ps.origin, start );
	start[2] += cl.snap.ps.viewheight;
	AngleVectors( cl.viewangles, forward, NULL, NULL );
	VectorMA( start, ST_TRACE_DIST, forward, end );
	CM_BoxTrace( &tr, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID | CONTENTS_TERRAIN, qfalse );
	if ( tr.fraction >= 1.0f || tr.allsolid )
		return qfalse;

	VectorCopy( tr.endpos, pos );
	// an NPC stands on the floor, the rest sits on the surface
	if ( s->action == ST_A_NPC_SPAWN || s->action == ST_A_NPC_TELE ) {
		VectorMA( pos, 16.0f, tr.plane.normal, pos );
		if ( tr.plane.normal[2] > 0.7f )
			pos[2] = tr.endpos[2] + ST_GROUND_HEIGHT;
	}
	for ( int i = 0; i < 3; i++ )
		Com_sprintf( s->values[def->posField + i], ST_VALUE_LEN, "%i", ST_Round( pos[i] ) );
	if ( def->yawField >= 0 )
		Com_sprintf( s->values[def->yawField], ST_VALUE_LEN, "%i", ST_Round( AngleNormalize360( cl.viewangles[YAW] + 180.0f ) ) );
	return qtrue;
}

static qboolean ST_TriggerNear( const stStep_t *s ) {
	return (qboolean)!Q_stricmpn( s->values[0], "near", 4 );
}

static qboolean ST_TriggerEffect( const stStep_t *s ) {
	return (qboolean)!Q_stricmp( s->values[0], "near an effect" );
}

static qboolean ST_TriggerDoor( const stStep_t *s ) {
	return (qboolean)( !Q_stricmp( s->values[0], "door" ) || !Q_stricmp( s->values[0], "door or button" ) );
}

static qboolean ST_TriggerChat( const stStep_t *s ) {
	return (qboolean)!Q_stricmp( s->values[0], "someone says" );
}

// a world thing used, by its story name
static qboolean ST_TriggerUse( const stStep_t *s ) {
	return (qboolean)!Q_stricmp( s->values[0], "someone uses" );
}

// a Dice Master roll (cl_dice.cpp): a When's, or an If's "the roll was"
static qboolean ST_TriggerRoll( const stStep_t *s ) {
	return (qboolean)( !Q_stricmp( s->values[0], "someone rolls" ) || !Q_stricmp( s->values[0], "the roll was" ) );
}

// a walk-in world zone, by its story name: an area like a map trigger
static qboolean ST_TriggerZone( const stStep_t *s ) {
	return (qboolean)!Q_stricmp( s->values[0], "world zone" );
}

// an If, or an And or Or under it: one test each
static qboolean ST_IfLike( stAction_t action ) {
	return (qboolean)( action == ST_A_IF || action == ST_A_AND || action == ST_A_OR );
}

// an If asking who set off the When it's under: by the name in its Name
static qboolean ST_IfWho( const stStep_t *s ) {
	return (qboolean)( ST_IfLike( s->action ) && !Q_stricmp( s->values[0], "who set it off" ) );
}

// an If looking at a variable: its name in Which, how in How many, with what in Name
static qboolean ST_IfVar( const stStep_t *s ) {
	return (qboolean)( ST_IfLike( s->action ) && !Q_stricmp( s->values[0], "a variable" ) );
}

// an area people are in, not words, a use, a door, who it was or a variable
static qboolean ST_TriggerArea( const stStep_t *s ) {
	return (qboolean)( !ST_TriggerChat( s ) && !ST_TriggerUse( s ) && !ST_TriggerDoor( s ) && !ST_IfWho( s ) && !ST_TriggerRoll( s )
		&& !ST_IfVar( s ) );
}

// a "when someone comes" or an If: an area, or what's said
static qboolean ST_Watches( const stStep_t *s ) {
	return (qboolean)( s->action == ST_A_TRIGGER || ST_IfLike( s->action ) );
}

// a field's label: an area's Which is the words, for what's said
static const char *ST_FieldLabel( const stStep_t *s, int field, const char *label ) {
	if ( field == 1 && ST_Watches( s ) && ST_TriggerChat( s ) )
		return "Words";
	if ( field == 1 && ST_Watches( s ) && ST_TriggerUse( s ) )
		return "Story name";
	if ( field == 1 && ST_Watches( s ) && ST_TriggerZone( s ) )
		return "Zone";
	if ( field == 3 && ST_IfWho( s ) )
		return "It was";
	if ( ST_IfVar( s ) )
		return field == 1 ? "Variable" : field == 8 ? "It is" : field == 3 ? "Value" : label;
	if ( field == 1 && ST_Watches( s ) && ST_TriggerRoll( s ) )
		return "Action";
	if ( field == 8 && ST_TriggerRoll( s ) )
		return "It was";
	return label;
}

static qboolean ST_ChatSaid( const stStep_t *s, int since, char *by, int bySize );
static qboolean ST_RolledSince( const stStep_t *s, int since, const char *who, int ask, char *by, int bySize, int *degree );
static const char *ST_RollResult( const stStep_t *s );
static qboolean ST_UsedSince( const stStep_t *s, int since, char *by, int bySize );
static void ST_AddFar( struct stPerson_s *out, int *n, int max, const qboolean *seen );

// "*12" as the map's inline model 12, 0 if it isn't one
static int ST_ModelNum( const char *which ) {
	const int m = atoi( which[0] == '*' ? which + 1 : which );

	return ( m > 0 && m < CM_NumInlineModels() ) ? m : 0;
}

static qboolean ST_Typewriter( const stStep_t *s );

// a "when someone comes" step shows only what its kind of trigger uses
static qboolean ST_FieldShown( const stStep_t *s, int field ) {
	if ( s->action == ST_A_GIVE ) {
		switch ( field ) {
		case 2:		return (qboolean)( !Q_stricmp( s->values[1], "health" ) || !Q_stricmp( s->values[1], "armor" ) || !Q_stricmp( s->values[1], "ammo" ) );
		case 3:		return (qboolean)( !Q_stricmp( s->values[1], "weapon" ) || !Q_stricmp( s->values[1], "take a weapon" ) );
		case 4:		return (qboolean)( !Q_stricmp( s->values[1], "item" ) || !Q_stricmp( s->values[1], "take an item" ) );
		default:	return qtrue;
		}
	}
	// clearing the notifications: only who
	if ( s->action == ST_A_NOTIFY && field >= 1 && field <= 3 )
		return (qboolean)Q_stricmp( s->values[4], "clear them" );
	if ( s->action == ST_A_SOUND ) {
		if ( field == 3 )
			return (qboolean)!Q_stricmp( s->values[2], "player" );
		if ( field >= 4 )
			return (qboolean)!Q_stricmp( s->values[2], "spot" );
		return qtrue;
	}
	if ( s->action == ST_A_MUSIC )
		return (qboolean)( field != 1 || !Q_stricmp( s->values[0], "play" ) );
	if ( s->action == ST_A_GOBACK )
		return (qboolean)( field != 1 || !Q_stricmp( s->values[0], "a mark" ) );
	if ( s->action == ST_A_CENTER ) {
		if ( field == 4 )
			return (qboolean)!Q_stricmp( s->values[3], "lines down" );
		if ( field >= 6 )
			return ST_Typewriter( s );
		return qtrue;
	}
	if ( s->action == ST_A_SAY )
		return (qboolean)( field != 2 || !Q_stricmp( s->values[1], "a player" ) );
	if ( s->action == ST_A_OVERLAY )
		return (qboolean)( field == 0 || ( field == 1 && Q_stricmp( s->values[0], "remove all" ) ) || !Q_stricmp( s->values[0], "add" ) );
	if ( s->action == ST_A_SKY )
		return (qboolean)( field == 0 || Q_stricmp( s->values[0], "reset" ) );
	if ( s->action == ST_A_LOCK )
		return (qboolean)( field == 0 || ( field == 1 && Q_stricmp( s->values[0], "unlock all" ) ) || !Q_stricmp( s->values[0], "lock" ) );
	if ( s->action == ST_A_NOTIFY )
		return qtrue;
	if ( s->action == ST_A_ASKROLL )
		return (qboolean)( field != 4 || !Q_stricmp( s->values[3], "named" ) );
	if ( s->action == ST_A_SWITCH )
		return (qboolean)( field == 0 || !Q_stricmp( s->values[0], "a variable" ) );
	if ( s->action == ST_A_SETVAR ) {
		const qboolean count = (qboolean)!Q_stricmpn( s->values[0], "how many", 8 );

		if ( field == 0 || field == 8 )
			return qtrue;
		if ( field == 9 )
			return (qboolean)( !Q_stricmp( s->values[0], "a value" ) || !Q_stricmp( s->values[0], "plus" ) || !Q_stricmp( s->values[0], "minus" ) );
		if ( !count )
			return qfalse;
		if ( field == 1 || field == 2 )
			return qtrue;
		if ( field == 3 )
			return (qboolean)!Q_stricmp( s->values[2], "named" );
		return qfalse;		// counted in the trigger or zone by its name, as an If's
	}
	if ( !ST_Watches( s ) )
		return qtrue;
	if ( ST_IfWho( s ) )
		return (qboolean)( field == 0 || field == 3 );
	if ( ST_IfVar( s ) )
		return (qboolean)( field == 0 || field == 1 || field == 8 || field == 3 );
	if ( ST_TriggerRoll( s ) && ST_IfLike( s->action ) )
		return (qboolean)( field == 0 || field == 8 || field == 10 );
	if ( ST_TriggerRoll( s ) )
		return (qboolean)( field == 1 || field == 2 || ( field == 3 && !Q_stricmp( s->values[2], "named" ) ) || field == 11 );
	if ( s->action == ST_A_TRIGGER && field == 11 )
		return qfalse;
	if ( ST_IfLike( s->action ) && field == 10 )
		return qfalse;
	if ( s->action == ST_A_TRIGGER && field == 0 )
		return qfalse;
	// a use trigger's Too early, and its message
	if ( s->action == ST_A_TRIGGER && field >= 9 )
		return (qboolean)( ST_TriggerUse( s ) && ( field == 9 || !Q_stricmp( s->values[9], "a message" ) ) );
	if ( ST_TriggerChat( s ) || ST_TriggerUse( s ) )
		return (qboolean)( field <= 2 || ( field == 3 && !Q_stricmp( s->values[2], "named" ) ) );
	switch ( field ) {
	case 1:		return (qboolean)( !ST_TriggerNear( s ) || ST_TriggerEffect( s ) );
	case 2:		return (qboolean)!ST_TriggerDoor( s );
	case 3:		return (qboolean)( !ST_TriggerDoor( s ) && !Q_stricmp( s->values[2], "named" ) );
	case 4:
	case 5:
	case 6:
	case 7:		return ST_TriggerNear( s );
	case 8:		return (qboolean)( ST_IfLike( s->action ) || !ST_TriggerDoor( s ) );
	default:	return qtrue;
	}
}

static qboolean ST_HavePos( const stStep_t *s ) {
	const stActionDef_t *def = ST_Def( s );

	if ( ST_Watches( s ) && !ST_TriggerNear( s ) )
		return qtrue;
	if ( s->action == ST_A_SOUND && Q_stricmp( s->values[2], "spot" ) )
		return qtrue;

	if ( def->posField < 0 )
		return qtrue;
	for ( int i = 0; i < 3; i++ ) {
		if ( !s->values[def->posField + i][0] )
			return qfalse;
	}
	return qtrue;
}

static void ST_GetPos( const stStep_t *s, vec3_t pos ) {
	const stActionDef_t *def = ST_Def( s );

	for ( int i = 0; i < 3; i++ )
		pos[i] = ST_Number( s, def->posField + i );
}

static const char *ST_PosArgs( const stStep_t *s ) {
	vec3_t pos;

	ST_GetPos( s, pos );
	return va( "%i %i %i", ST_Round( pos[0] ), ST_Round( pos[1] ), ST_Round( pos[2] ) );
}

// a part of a hook's header: its separators would cut it up
// RPMod's server crashes on a centre print word longer than a line: the storyteller keeps them
// well under the client's own limit
#define ST_MAX_WORD		30

// the server breaks centre prints into lines and a line loses the colour before it, so each word
// gets the colour it's in: "^5this is ^7a test" goes as "^5this ^5is ^7a ^7test". Long words
// are broken up with spaces
static const char *ST_CenterText( const char *in ) {
	static char out[MAX_STRING_CHARS];
	char color[2] = { 0, 0 };
	int len = 0, run = 0;
	qboolean wordStart = qtrue;

	for ( ; *in && len < (int)sizeof( out ) - 5; in++ ) {
		if ( *in == ' ' ) {
			out[len++] = ' ';
			run = 0;
			wordStart = qtrue;
			continue;
		}
		if ( run >= ST_MAX_WORD ) {
			out[len++] = ' ';
			run = 0;
			wordStart = qtrue;
		}
		if ( wordStart && color[0] && !Q_IsColorString( in ) ) {
			out[len++] = color[0];
			out[len++] = color[1];
			run += 2;
		}
		wordStart = qfalse;
		if ( Q_IsColorString( in ) ) {
			color[0] = in[0];
			color[1] = in[1];
			out[len++] = *in++;
			run++;
		}
		out[len++] = *in;
		run++;
	}
	out[len] = '\0';
	return out;
}

#define ST_BOTTOM_LINES		15	// a centre message this many lines down is at the bottom of the screen
#define ST_LINES_A_WORD		15	// \n's in one word, the rest after a space

static qboolean ST_Typewriter( const stStep_t *s ) {
	return (qboolean)( s->action == ST_A_CENTER && !Q_stricmp( s->values[5], "yes" ) );
}

// how many lines down a centre message starts
static int ST_CenterLines( const stStep_t *s ) {
	if ( !Q_stricmp( s->values[3], "bottom" ) )
		return ST_BOTTOM_LINES;
	if ( !Q_stricmp( s->values[3], "lines down" ) )
		return Com_Clampi( 0, 40, ST_Round( ST_Number( s, 4 ) ) );
	return 0;
}

static const char *ST_Target( const char *value, const char *def, const char **error );

// the rpcentersay for a centre message showing text: its lines down first, as \n's
static const char *ST_CenterCommand( const stStep_t *s, const char *text ) {
	static char cmd[MAX_STRING_CHARS];
	char lines[160] = "";
	const int n = ST_CenterLines( s );

	for ( int i = 0; i < n; i++ ) {
		if ( i && !( i % ST_LINES_A_WORD ) )
			Q_strcat( lines, sizeof( lines ), " " );
		Q_strcat( lines, sizeof( lines ), "\\n" );
	}
	const char *error = NULL, *who = ST_Target( s->values[0], "all", &error );

	Com_sprintf( cmd, sizeof( cmd ), "rpcentersay %s %i %s%s%s", who ? who : "all", ST_Round( ST_Number( s, 1 ) ), lines,
		lines[0] ? " " : "", ST_CenterText( text ) );
	return cmd;
}

// the text up to its n-th letter, for a typewriter: colours and \n's go with the letter after
// them; *total how many letters it has, spaces left out
static const char *ST_TypedText( const char *in, int n, int *total ) {
	static char out[ST_VALUE_LEN * 2];
	int len = 0, count = 0;

	*total = 0;
	for ( const char *p = in; *p; ) {
		if ( Q_IsColorString( p ) || ( p[0] == '\\' && p[1] == 'n' ) ) {
			p += 2;
			continue;
		}
		if ( *p++ != ' ' )
			( *total )++;
	}
	for ( const char *p = in; *p && len < (int)sizeof( out ) - 3; ) {
		if ( Q_IsColorString( p ) || ( p[0] == '\\' && p[1] == 'n' ) ) {
			out[len++] = *p++;
			out[len++] = *p++;
			continue;
		}
		if ( *p != ' ' ) {
			if ( count == n )
				break;
			count++;
		}
		out[len++] = *p++;
	}
	out[len] = '\0';
	return out;
}

static qboolean ST_HasEmote( const stStep_t *s ) {
	return (qboolean)( s->values[3][0] && Q_stricmp( s->values[3], "none" ) );
}

// the camera steps from before the cinematic manager: stories that have them still play them,
// but they're no longer in the list to add
static qboolean ST_OldAction( int action ) {
	return (qboolean)( action == ST_A_CIN_START || action == ST_A_CAM_SHOT || action == ST_A_CAM_FOV
		|| action == ST_A_CIN_BARS || action == ST_A_CIN_END );
}

// an action from the list can go in the story
static qboolean ST_CanAdd( stAction_t action ) {
	return qtrue;
}

// the NPC manager's walk along a route, or why it can't; NULL either way when nothing walks
static const char *ST_WalkCommand( const char *target, const char *route, const char *pace, qboolean loop, const char **error ) {
	static char cmd[MAX_STRING_CHARS], why[MAX_STRING_CHARS];
	vec3_t pts[NW_MAX_ROUTE_POINTS];
	float speed;

	*error = NULL;
	if ( !target[0] ) {
		*error = "Type the NPC's targetname or number";
		return NULL;
	}
	if ( !route[0] ) {
		*error = "Pick the route it walks";
		return NULL;
	}
	if ( CL_NpcWalk_LoadRoute( route, pts, NW_MAX_ROUTE_POINTS, &speed ) <= 0 ) {
		Com_sprintf( why, sizeof( why ), "No route called %s: make it in the NPC manager's Walk row", route );
		*error = why;
		return NULL;
	}
	Com_sprintf( cmd, sizeof( cmd ), "npcmanager walk %s %s %s%s", target, route, pace, loop ? " loop" : "" );
	return cmd;
}

// what a step sends after its command, NULL if nothing; *local if it's a console command
static const char *ST_StepExtra( const stStep_t *s, qboolean *local ) {
	static char cmd[MAX_STRING_CHARS];

	*local = qfalse;
	if ( s->action != ST_A_NPC_TALK || !ST_HasEmote( s ) )
		return NULL;
	Com_sprintf( cmd, sizeof( cmd ), "npc emote %s %s", s->values[3], s->values[0] );
	return cmd;
}

// a connected player's name, colours and all
static const char *ST_PlayerName( int num ) {
	const char *info;

	if ( num < 0 || num >= MAX_CLIENTS )
		return "";
	info = cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + num];
	return info[0] ? Info_ValueForKey( info, "n" ) : "";
}

// a player by their number, or by their name or a part of it, colours left out; -1 if no one
static int ST_FindPlayer( const char *who ) {
	char want[MAX_STRING_CHARS], name[MAX_STRING_CHARS];
	int found = -1;

	if ( Q_isanumber( who ) && !strchr( who, '.' ) ) {
		const int num = atoi( who );

		return ST_PlayerName( num )[0] ? num : -1;
	}
	Q_strncpyz( want, who, sizeof( want ) );
	Q_StripColor( want );
	Q_strlwr( want );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		Q_strncpyz( name, ST_PlayerName( i ), sizeof( name ) );
		if ( !name[0] )
			continue;
		Q_StripColor( name );
		Q_strlwr( name );
		// the whole name first, else the first it's part of
		if ( !strcmp( name, want ) )
			return i;
		if ( found < 0 && strstr( name, want ) )
			found = i;
	}
	return found;
}

// who set off the story being played (its When, or the world trigger used), while a step of it is
// sent; NULL when a step is only looked at
static const char *stBy;

struct stByScope {
	const char *was;
	stByScope( const char *by ) : was( stBy ) { stBy = by; }
	~stByScope() { stBy = was; }
};

// a step's player field asking for whoever set it off
static qboolean ST_IsBy( const char *value ) {
	return (qboolean)( !Q_stricmp( value, "who set it off" ) );
}

// the step's typed field naming a player, -1 if it has none (Say and Play sound pick who set it
// off from their As and To)
static int ST_PlayerField( const stStep_t *s ) {
	switch ( s->action ) {
	case ST_A_CENTER:
	case ST_A_NOTIFY:
	case ST_A_GIVE:		return 0;
	default:			return -1;
	}
}

// the player on the server by that whole name, colours left out; -1 if none (an NPC, or gone)
static int ST_PlayerNamed( const char *who ) {
	char want[MAX_QPATH], name[MAX_QPATH];

	Q_strncpyz( want, who, sizeof( want ) );
	Q_StripColor( want );
	if ( !want[0] )
		return -1;
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		Q_strncpyz( name, ST_PlayerName( i ), sizeof( name ) );
		Q_StripColor( name );
		if ( name[0] && !Q_stricmp( name, want ) )
			return i;
	}
	return -1;
}

// one player of a step's player field: who set it off made their number. Only looked at, it
// stands as player 0, found when it's played; NULL and why if no player set it off
static const char *ST_OneTarget( const char *value, const char **error ) {
	static char num[16], why[MAX_STRING_CHARS];
	int n;

	if ( !ST_IsBy( value ) )
		return value;
	if ( !stBy ) {
		Q_strncpyz( num, "0", sizeof( num ) );
		return num;
	}
	if ( ( n = ST_PlayerNamed( stBy ) ) < 0 ) {
		if ( stBy[0] )
			Com_sprintf( why, sizeof( why ), "%s set it off, and isn't a player on the server", stBy );
		else
			Q_strncpyz( why, "Nobody set it off: who set it off goes after a When", sizeof( why ) );
		*error = why;
		return NULL;
	}
	Com_sprintf( num, sizeof( num ), "%i", n );
	return num;
}

// a step's players as the command takes them: one, all, or several with commas between them
// (RPMod 0.5.2: "Rex,who set it off,3"), each as ST_OneTarget makes it. Sent as one argument, no
// spaces after the commas, in quotes when a name has spaces
static const char *ST_Target( const char *value, const char *def, const char **error ) {
	static char out[MAX_STRING_CHARS];
	char list[MAX_STRING_CHARS], *entry, *next;
	int count = 0;

	if ( !value[0] )
		return def;
	Q_strncpyz( list, value, sizeof( list ) );
	out[0] = '\0';
	for ( entry = list; entry; entry = next ) {
		const char *one;
		int len;

		next = strchr( entry, ',' );
		if ( next )
			*next++ = '\0';
		while ( *entry == ' ' )
			entry++;
		for ( len = strlen( entry ); len > 0 && entry[len - 1] == ' '; len-- )
			entry[len - 1] = '\0';
		if ( !entry[0] )
			continue;
		if ( ( next || count ) && ( !Q_stricmp( entry, "all" ) || !strcmp( entry, "-1" ) ) ) {
			*error = "all can't be in a list of players";
			return NULL;
		}
		if ( !( one = ST_OneTarget( entry, error ) ) )
			return NULL;
		if ( count++ )
			Q_strcat( out, sizeof( out ), "," );
		Q_strcat( out, sizeof( out ), one );
	}
	if ( !count )
		return def;
	if ( strchr( out, ' ' ) ) {
		Q_strncpyz( list, out, sizeof( list ) );
		Com_sprintf( out, sizeof( out ), "\"%s\"", list );
	}
	return out;
}

// what a step sends: a server command, or with *local a console command; NULL and why if it can't
static const char *ST_StepCommand( const stStep_t *s, qboolean *local, const char **error ) {
	static char cmd[MAX_STRING_CHARS];
	const char ( *v )[ST_VALUE_LEN] = s->values;
	const char *value;
	vec3_t pos;

	*local = qfalse;
	*error = NULL;
	cmd[0] = '\0';

	if ( !ST_HavePos( s ) ) {
		*error = "Set the spot: X, Y and Z";
		return NULL;
	}

	switch ( s->action ) {
	case ST_A_WAIT:
	case ST_A_PAUSE:
		return NULL;

	case ST_A_ELSE:
	case ST_A_ENDIF:
	case ST_A_MARK:
	case ST_A_CASE:
	case ST_A_DEFAULT:
	case ST_A_ENDSWITCH:
		return NULL;

	case ST_A_GOBACK:
		if ( !Q_stricmp( v[0], "a mark" ) && !v[1][0] )
			*error = "Type the name of the Mark to go back to";
		return NULL;

	case ST_A_PLAYSTORY:
		if ( !v[0][0] )
			*error = "Type the name of the story to play";
		return NULL;

	case ST_A_ASKROLL:
		if ( !v[0][0] || !v[1][0] )
			*error = "Type the Dice Master system (its name or number) and the action to roll";
		else if ( !Q_stricmp( v[3], "named" ) && !v[4][0] )
			*error = "Type the player's name";
		return NULL;

	case ST_A_SETVAR:
		if ( !ST_VarName( v[8] ) )
			*error = "Type the variable's name: letters, digits and _";
		else if ( ( !Q_stricmp( v[0], "plus" ) || !Q_stricmp( v[0], "minus" ) ) && !ST_ReadsAsNumber( v[9] ) )
			*error = "Type the number to add or take away";
		else if ( !Q_stricmpn( v[0], "how many", 8 ) && !v[1][0] )
			*error = !Q_stricmp( v[0], "how many in a world zone" ) ? "Pick the walk-in zone: stand in it, or pick it from the list"
				: "Pick the trigger: stand in it, or pick it from the list";
		return NULL;

	case ST_A_SWITCH:
		if ( !Q_stricmp( v[0], "a variable" ) && !ST_VarName( v[1] ) )
			*error = "Type the variable's name: letters, digits and _";
		return NULL;

	case ST_A_IF:
	case ST_A_AND:
	case ST_A_OR:
	case ST_A_TRIGGER:
		if ( ST_IfVar( s ) ) {
			if ( !ST_VarName( v[1] ) )
				*error = "Type the variable's name: letters, digits and _";
			return NULL;
		}
		if ( ST_TriggerRoll( s ) ) {
			if ( s->action == ST_A_TRIGGER && !Q_stricmp( v[2], "named" ) && !v[3][0] )
				*error = "Type the player's name";
			return NULL;
		}
		if ( ST_IfWho( s ) ) {
			if ( !v[3][0] )
				*error = "Type who it was: their name, or part of it";
			return NULL;
		}
		if ( ST_TriggerChat( s ) ) {
			if ( !v[1][0] ) {
				*error = "Type the words to listen for, | between them";
				return NULL;
			}
		} else if ( ST_TriggerUse( s ) || ST_TriggerZone( s ) ) {
			if ( !v[1][0] ) {
				*error = ST_TriggerZone( s ) ? "Pick the walk-in zone: stand in it, or pick it from the list (the world editor gives it its story name)"
					: "Pick the world thing: look at it, or pick it from the list (the world editor gives it its story name)";
				return NULL;
			}
		} else if ( !ST_TriggerNear( s ) && !ST_ModelNum( v[1] ) ) {
			*error = ST_TriggerDoor( s ) ? "Pick the door: aim at it, or pick it from the list"
				: "Pick the trigger: stand in it, or pick it from the list";
			return NULL;
		}
		if ( !ST_TriggerDoor( s ) && !Q_stricmp( v[2], "named" ) && !v[3][0] ) {
			*error = "Type the player's or the NPC's name, or the NPC's number";
			return NULL;
		}
		return NULL;

	case ST_A_NOTIFY: {
		// rpnotify <player|all|-1> <seconds> <message>, <timer> counting down in it; or clear
		char text[ST_VALUE_LEN + 16];

		if ( !Q_stricmp( v[4], "clear them" ) ) {
			if ( !( value = ST_Target( v[0], "all", error ) ) )
				return NULL;
			Com_sprintf( cmd, sizeof( cmd ), "rpnotify %s clear", value );
			return cmd;
		}
		if ( ST_Number( s, 1 ) <= 0 ) {
			*error = "Give it some seconds";
			return NULL;
		}
		if ( !Q_stricmpn( v[2], "cmd:", 4 ) ) {
			*error = "Text starting with cmd: is a hook, not a notification";
			return NULL;
		}
		Q_strncpyz( text, v[2], sizeof( text ) );
		if ( Q_stricmp( v[3], "no" ) && !Q_stristr( text, "<timer>" ) ) {
			if ( !text[0] )
				Q_strncpyz( text, "<timer>", sizeof( text ) );
			else if ( !Q_stricmp( v[3], "before the text" ) )
				Com_sprintf( text, sizeof( text ), "<timer> %s", v[2] );
			else
				Q_strcat( text, sizeof( text ), " <timer>" );
		}
		if ( !text[0] ) {
			*error = "Type the text, or have it count down";
			return NULL;
		}
		if ( !( value = ST_Target( v[0], "all", error ) ) )
			return NULL;
		Com_sprintf( cmd, sizeof( cmd ), "rpnotify %s %g %s", value, ST_Number( s, 1 ), text );
		return cmd;
	}

	case ST_A_SAY:
		if ( !v[0][0] ) {
			*error = "Type what to say";
			return NULL;
		}
		if ( !Q_stricmp( v[1], "a player" ) || ST_IsBy( v[1] ) ) {
			static char why[MAX_STRING_CHARS];
			const char *player = ST_IsBy( v[1] ) ? v[1] : v[2];
			int num;

			// shown as their chat, which only this client's hook can do
			if ( !player[0] ) {
				*error = "Type the player's number or a part of their name";
				return NULL;
			}
			if ( ST_IsBy( player ) ) {
				if ( !( value = ST_Target( player, "", error ) ) )
					return NULL;
				num = atoi( value );
			} else if ( ( num = ST_FindPlayer( player ) ) < 0 ) {
				Com_sprintf( why, sizeof( why ), "No player %s on the server", player );
				*error = why;
				return NULL;
			}
			return CL_RpHooks_NpcTalkCommand( va( "%i", num ), ST_PlayerName( num ), "^7", "", v[0] );
		}
		Com_sprintf( cmd, sizeof( cmd ), "say %s", v[0] );
		return cmd;

	case ST_A_CENTER:
		if ( !v[2][0] ) {
			*error = "Type the text to show";
			return NULL;
		}
		if ( !ST_Target( v[0], "all", error ) )
			return NULL;
		return ST_CenterCommand( s, v[2] );

	case ST_A_NPC_TALK:
		if ( !v[0][0] ) {
			*error = "Type the NPC's targetname";
			return NULL;
		}
		if ( !v[4][0] ) {
			*error = "Type what the NPC says";
			return NULL;
		}
		return CL_RpHooks_NpcTalkCommand( v[0], v[1], v[2], ST_HasEmote( s ) ? v[3] : "", v[4] );

	case ST_A_GIVE: {
		// rpgive <player|all|-1> all | health|armor|ammo [amount] | weapon [remove] <name|all> | item [remove] <name|all>
		const char *who = ST_Target( v[0], "all", error );
		const qboolean take = (qboolean)!Q_stricmpn( v[1], "take ", 5 );
		const qboolean weapon = (qboolean)( !Q_stricmp( v[1], "weapon" ) || !Q_stricmp( v[1], "take a weapon" ) );

		if ( !who )
			return NULL;
		if ( weapon || !Q_stricmp( v[1], "item" ) || !Q_stricmp( v[1], "take an item" ) ) {
			const char *name = weapon ? v[3] : v[4];

			if ( !name[0] ) {
				*error = weapon ? "Pick the weapon" : "Pick the item";
				return NULL;
			}
			// taken till they respawn
			Com_sprintf( cmd, sizeof( cmd ), "rpgive %s %s %s%s", who, weapon ? "weapon" : "item", take ? "remove " : "", name );
		} else if ( Q_stricmp( v[1], "all" ) && v[2][0] ) {
			if ( ST_Number( s, 2 ) < 0 ) {
				*error = "The amount is 0 or more; none fills it up";
				return NULL;
			}
			Com_sprintf( cmd, sizeof( cmd ), "rpgive %s %s %i", who, v[1], ST_Round( ST_Number( s, 2 ) ) );
		} else {
			Com_sprintf( cmd, sizeof( cmd ), "rpgive %s %s", who, v[1] );
		}
		return cmd;
	}

	case ST_A_OBJECTIVE:
		if ( !v[1][0] && Q_stricmp( v[0], "clear" ) && Q_stricmp( v[0], "title" ) ) {
			*error = !Q_stricmp( v[0], "add" ) ? "Type the objective" : "Type the objective's number or text";
			return NULL;
		}
		if ( v[1][0] )
			Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:objective/%s: %s", v[0], v[1] );
		else
			Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:objective/%s", v[0] );
		return cmd;

	case ST_A_CINEMATIC: {
		static char why[MAX_STRING_CHARS];

		if ( !v[0][0] ) {
			*error = "Name the cinematic, then Edit to make it";
			return NULL;
		}
		if ( CL_Cinematic_PlayMs( v[0] ) < 0 ) {
			Com_sprintf( why, sizeof( why ), "No cinematic called %s yet: Edit makes it", v[0] );
			*error = why;
			return NULL;
		}
		// it sends itself, a part at a time: to everyone, or who set it off alone
		*local = qtrue;
		if ( ST_IsBy( v[2] ) ) {
			const char *who = ST_Target( v[2], "", error );

			if ( !who )
				return NULL;
			Com_sprintf( cmd, sizeof( cmd ), "cinematicmanager send %s to %s", v[0], who );
		} else {
			Com_sprintf( cmd, sizeof( cmd ), "cinematicmanager send %s", v[0] );
		}
		return cmd;
	}

	case ST_A_CIN_START:
		Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:cin/start%s%s", !Q_stricmp( v[0], "show" ) ? "/hud" : "",
			!Q_stricmp( v[1], "on" ) ? "/bars" : "" );
		return cmd;

	case ST_A_CAM_SHOT: {
		static char why[MAX_STRING_CHARS];
		char hook[MAX_STRING_CHARS];

		if ( !v[0][0] ) {
			*error = "Name the shot, then Edit shot to make it";
			return NULL;
		}

		if ( !CL_RpCinematic_ShotHook( v[0], hook, sizeof( hook ), NULL ) ) {
			Com_sprintf( why, sizeof( why ), "No shot called %s yet: Edit shot makes it", v[0] );
			*error = why;
			return NULL;
		}
		Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:%s", hook );
		return cmd;
	}

	case ST_A_CAM_FOV:
		if ( ST_Number( s, 0 ) <= 0 ) {
			*error = "Set the FOV, e.g. 40 to zoom in, 80 for the usual";
			return NULL;
		}
		Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:cin/fov/%g/%g", ST_Number( s, 0 ), ST_Number( s, 1 ) );
		return cmd;

	case ST_A_CIN_BARS:
		Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:cin/bars/%s/%g", !Q_stricmp( v[0], "off" ) ? "off" : "on", ST_Number( s, 1 ) );
		return cmd;

	case ST_A_CIN_END:
		return "c1b3rhook all cmd:cin/end";

	case ST_A_COMMAND:
		if ( !v[0][0] ) {
			*error = "Type the command";
			return NULL;
		}
		*local = qtrue;
		Q_strncpyz( cmd, v[0], sizeof( cmd ) );
		return cmd;

	case ST_A_NPC_SPAWN:
		if ( !v[0][0] ) {
			*error = "Type the NPC type, e.g. stormtrooper";
			return NULL;
		}
		ST_GetPos( s, pos );
		return CL_NpcManager_SpawnCommand( v[0], (qboolean)!Q_stricmp( v[3], "yes" ), v[1], v[2], v[4], v[5], pos,
			ST_Round( AngleNormalize360( ST_Number( s, 9 ) ) ) );

	case ST_A_NPC_TELE:
		if ( !v[0][0] ) {
			*error = "Type the target: a targetname, a number or all";
			return NULL;
		}
		Com_sprintf( cmd, sizeof( cmd ), "npc tele %s %i %s", ST_PosArgs( s ), ST_Round( AngleNormalize360( ST_Number( s, 4 ) ) ), v[0] );
		return cmd;

	case ST_A_NPC_WALK:
		value = ST_WalkCommand( v[0], v[1], v[2], (qboolean)!Q_stricmp( v[3], "yes" ), error );
		if ( !value )
			return NULL;
		*local = qtrue;
		Q_strncpyz( cmd, value, sizeof( cmd ) );
		return cmd;

	case ST_A_NPC_CMD:
		if ( !v[0][0] ) {
			*error = "Type the target: a targetname, a number or all";
			return NULL;
		}
		value = v[1];
		if ( ( !Q_stricmp( value, "emote" ) || !Q_stricmp( value, "dialog" ) ) && !v[2][0] ) {
			*error = !Q_stricmp( value, "emote" ) ? "Type the emote, e.g. emsit" : "Type the dialog";
			return NULL;
		}
		if ( !Q_stricmp( value, "kill" ) )					Com_sprintf( cmd, sizeof( cmd ), "npc kill %s", v[0] );
		else if ( !Q_stricmp( value, "remove" ) )			Com_sprintf( cmd, sizeof( cmd ), "npc remove %s", v[0] );	// no body
		else if ( !Q_stricmp( value, "freeze" ) )			Com_sprintf( cmd, sizeof( cmd ), "npc freeze %s 1", v[0] );
		else if ( !Q_stricmp( value, "unfreeze" ) )			Com_sprintf( cmd, sizeof( cmd ), "npc freeze %s 0", v[0] );
		else if ( !Q_stricmp( value, "emote" ) )			Com_sprintf( cmd, sizeof( cmd ), "npc emote %s %s", v[2], v[0] );
		else if ( !Q_stricmp( value, "stop emote" ) )		Com_sprintf( cmd, sizeof( cmd ), "npc emote none %s", v[0] );
		else if ( !Q_stricmp( value, "follow me" ) )		Com_sprintf( cmd, sizeof( cmd ), "npc follow %i %s", clc.clientNum, v[0] );
		else if ( !Q_stricmp( value, "stop following" ) )	Com_sprintf( cmd, sizeof( cmd ), "npc follow none %s", v[0] );
		else if ( !Q_stricmp( value, "dialog" ) )			Com_sprintf( cmd, sizeof( cmd ), "npc dialog %s %s", v[2], v[0] );
		else if ( !Q_stricmp( value, "no dialog" ) )		Com_sprintf( cmd, sizeof( cmd ), "npc dialog none %s", v[0] );
		else if ( !Q_stricmp( value, "hologram" ) )			Com_sprintf( cmd, sizeof( cmd ), "npc hologram normal %s", v[0] );
		else if ( !Q_stricmp( value, "projector" ) )		Com_sprintf( cmd, sizeof( cmd ), "npc hologram projector %s", v[0] );
		else												Com_sprintf( cmd, sizeof( cmd ), "npc hologram off %s", v[0] );
		return cmd;

	case ST_A_MODEL:
		if ( !v[0][0] ) {
			*error = "Type the model, e.g. models/map_objects/imperial/crate_banded.md3";
			return NULL;
		}
		// its name is its targetname (RPMod 0.5.2), right after the model
		if ( v[9][0] ) {
			const char *problem = CL_RpTargetnameProblem( v[9], qfalse );

			if ( problem ) {
				*error = problem;
				return NULL;
			}
		}
		Com_sprintf( cmd, sizeof( cmd ), "rpmodel add %s%s%s %s %i %i %i %i %i", v[0], v[9][0] ? " " : "", v[9], ST_PosArgs( s ),
			ST_Round( AngleNormalize360( ST_Number( s, 4 ) ) ), ST_Round( AngleNormalize360( ST_Number( s, 5 ) ) ),
			ST_Round( AngleNormalize360( ST_Number( s, 6 ) ) ), v[7][0] ? ST_Round( ST_Number( s, 7 ) ) : 100,
			Q_stricmp( v[8], "no" ) ? 1 : 0 );
		return cmd;

	case ST_A_EFFECT:
		if ( !v[0][0] ) {
			*error = "Type the effect, e.g. env/fire";
			return NULL;
		}
		Com_sprintf( cmd, sizeof( cmd ), "rpeffect %s %s %s %i %i %i", !Q_stricmp( v[1], "loop" ) ? "add" : "once", v[0], ST_PosArgs( s ),
			ST_Round( AngleNormalize360( ST_Number( s, 5 ) ) ), ST_Round( AngleNormalize360( ST_Number( s, 6 ) ) ),
			ST_Round( AngleNormalize360( ST_Number( s, 7 ) ) ) );
		return cmd;

	case ST_A_SCREEN:
		value = v[0];
		if ( !Q_stricmp( value, "fade out" ) )			Q_strncpyz( cmd, "rpeffect fadeout", sizeof( cmd ) );
		else if ( !Q_stricmp( value, "fade in" ) )		Q_strncpyz( cmd, "rpeffect remove fadeout", sizeof( cmd ) );
		else if ( !Q_stricmp( value, "alarm" ) )		Q_strncpyz( cmd, "rpeffect alarm", sizeof( cmd ) );
		else if ( !Q_stricmp( value, "stop alarm" ) )	Q_strncpyz( cmd, "rpeffect remove alarm", sizeof( cmd ) );
		else {
			if ( !v[1][0] || !v[2][0] ) {
				*error = "Set the shake's intensity and duration";
				return NULL;
			}
			Com_sprintf( cmd, sizeof( cmd ), "rpeffect camerashake %s %s", v[1], v[2] );
		}
		return cmd;

	case ST_A_SOUND: {
		const char *verb = !Q_stricmp( v[1], "loop" ) ? "add" : !Q_stricmp( v[1], "local" ) ? "local" : "once";
		const int len = strlen( v[0] );

		if ( !v[0][0] ) {
			*error = "Type the sound, e.g. ambience/thunder1.wav, or pick it in the sound manager";
			return NULL;
		}
		// the engine plays an mp3 sound once and no more, so a looping one would go quiet
		if ( !strcmp( verb, "add" ) && len > 4 && !Q_stricmp( v[0] + len - 4, ".mp3" ) ) {
			*error = "An mp3 only plays once in this engine: loop a .wav, or play this once";
			return NULL;
		}
		if ( !Q_stricmp( v[2], "player" ) || ST_IsBy( v[2] ) ) {
			if ( !Q_stricmp( v[2], "player" ) && !v[3][0] ) {
				*error = "Type the player's number";
				return NULL;
			}
			if ( !( value = ST_Target( ST_IsBy( v[2] ) ? v[2] : v[3], "", error ) ) )
				return NULL;
			Com_sprintf( cmd, sizeof( cmd ), "rpsound %s %s %s", verb, v[0], value );
		} else if ( !Q_stricmp( v[2], "spot" ) ) {
			if ( strcmp( verb, "add" ) ) {
				*error = "Only a looping sound plays at a spot";
				return NULL;
			}
			Com_sprintf( cmd, sizeof( cmd ), "rpsound add %s %s", v[0], ST_PosArgs( s ) );
		} else if ( !Q_stricmp( v[2], "me" ) ) {
			if ( !strcmp( verb, "add" ) ) {
				*error = "A looping sound goes to everyone, a player or a spot";
				return NULL;
			}
			Com_sprintf( cmd, sizeof( cmd ), "rpsound %s %s", verb, v[0] );
		} else {
			if ( !strcmp( verb, "local" ) ) {
				*error = "A local sound goes to you or a player";
				return NULL;
			}
			Com_sprintf( cmd, sizeof( cmd ), "rpsound %s %s all", verb, v[0] );
		}
		return cmd;
	}

	case ST_A_MUSIC:
		if ( !Q_stricmp( v[0], "map default" ) )
			return "rpmusic default";
		if ( !Q_stricmp( v[0], "none" ) )
			return "rpmusic none";
		if ( !v[1][0] ) {
			*error = "Type the music, e.g. kejim/impbaseb_explore.mp3, or pick it in the music manager";
			return NULL;
		}
		Com_sprintf( cmd, sizeof( cmd ), "rpmusic %s", v[1] );
		return cmd;

	case ST_A_SHADER:
		if ( !v[0][0] ) {
			*error = "Type the shader to swap, and the one to put instead (none puts it back)";
			return NULL;
		}
		// none, or itself: back to the map's own
		if ( !v[1][0] || !Q_stricmp( v[0], v[1] ) )
			Com_sprintf( cmd, sizeof( cmd ), "rpshader unmap %s", v[0] );
		else if ( v[2][0] )
			Com_sprintf( cmd, sizeof( cmd ), "rpshader remap %s %s %s", v[0], v[1], v[2] );
		else
			Com_sprintf( cmd, sizeof( cmd ), "rpshader remap %s %s", v[0], v[1] );
		return cmd;

	case ST_A_LOCK:
		// rplock add <target> <rank> [name], rplock remove <target|all>
		if ( !Q_stricmp( v[0], "unlock all" ) )
			return "rplock remove all";
		if ( !v[1][0] || strchr( v[1], ' ' ) ) {
			*error = "Type the door's or trigger's targetname or entity number, or pick it in the map editor";
			return NULL;
		}
		if ( !Q_stricmp( v[0], "unlock" ) ) {
			Com_sprintf( cmd, sizeof( cmd ), "rplock remove %s", v[1] );
			return cmd;
		}
		Com_sprintf( cmd, sizeof( cmd ), "rplock add %s %i%s%s", v[1], Com_Clampi( -1, 15, (int)ST_Number( s, 2 ) ), v[3][0] ? " " : "", v[3] );
		return cmd;

	case ST_A_OVERLAY: {
		// rpshader overlay add <shader> [fade] [x] [y] [width] [height], up to the last one given
		static const char *defaults[] = { "0", "0", "0", "640", "480" };
		int last = -1;

		if ( !Q_stricmp( v[0], "remove all" ) )
			return "rpshader overlay remove all";
		if ( !v[1][0] ) {
			*error = !Q_stricmp( v[0], "remove" ) ? "Type the overlay's shader, or its number in the list" : "Type the shader, or pick it in the shader manager";
			return NULL;
		}
		if ( !Q_stricmp( v[0], "remove" ) ) {
			Com_sprintf( cmd, sizeof( cmd ), "rpshader overlay remove %s", v[1] );
			return cmd;
		}
		for ( int i = 0; i < 5; i++ ) {
			if ( v[2 + i][0] )
				last = i;
		}
		Com_sprintf( cmd, sizeof( cmd ), "rpshader overlay add %s", v[1] );
		for ( int i = 0; i <= last; i++ )
			Q_strcat( cmd, sizeof( cmd ), va( " %s", v[2 + i][0] ? v[2 + i] : defaults[i] ) );
		return cmd;
	}

	case ST_A_SKY: {
		vec3_t tint = { 255, 255, 255 }, shift = { 0, 0, 0 };

		if ( !Q_stricmp( v[0], "reset" ) )
			return "c1b3rhook all cmd:sky/off";
		if ( v[1][0] && sscanf( v[1], "%f %f %f", &tint[0], &tint[1], &tint[2] ) != 3 ) {
			*error = "Type the colour as red green blue, 0 to 255, e.g. 255 180 120";
			return NULL;
		}
		if ( v[6][0] && sscanf( v[6], "%f %f %f", &shift[0], &shift[1], &shift[2] ) != 3 ) {
			*error = "Type the move as x y z, e.g. 0 0 128";
			return NULL;
		}
		Com_sprintf( cmd, sizeof( cmd ), "c1b3rhook all cmd:sky/%g %g %g/%g/%g %g %g/%g %g %g", Com_Clamp( 0, 255, tint[0] ),
			Com_Clamp( 0, 255, tint[1] ), Com_Clamp( 0, 255, tint[2] ), ST_Number( s, 2 ), ST_Number( s, 4 ), ST_Number( s, 3 ),
			ST_Number( s, 5 ), shift[0], shift[1], shift[2] );
		return cmd;
	}

	default:
		return NULL;
	}
}

/*
===============================================================================

When someone comes

===============================================================================
*/

#define ST_MAX_MAPENTS	1024
#define ST_MAX_ARMED	16
#define ST_MAX_ARM_TIMES	99

// the map's brush entities, read from its entity string: triggers, doors, buttons...
typedef struct {
	int			model;
	char		classname[48];
	char		targetname[48];
	qboolean	trigger;
	vec3_t		mins, maxs;
} stMapEnt_t;

static struct {
	char		map[MAX_QPATH];
	stMapEnt_t	ents[ST_MAX_MAPENTS];
	int			count;
} stMap;

// a story armed: a copy of it plays each time its first step is set off
typedef struct {
	char		name[MAX_QPATH];
	char		map[MAX_QPATH];		// it goes with the map
	stStep_t	*steps;
	int			numSteps;
	int			limit;				// times it plays, 0 = every time
	int			times;				// set off so far
	stRun_t		run;
} stArmed_t;

static stArmed_t	stArmed[ST_MAX_ARMED];
static int			stNumArmed;

// a player or an NPC the snapshot has, or a player out of sight we know of
typedef struct stPerson_s {
	int			num;
	qboolean	npc;
	vec3_t		org;
} stPerson_t;

static void ST_ScanMap( void ) {
	char classname[48], targetname[48], model[16], key[64];
	const char *p, *token;

	if ( !cl.mapname[0] || !Q_stricmp( stMap.map, cl.mapname ) )
		return;
	Q_strncpyz( stMap.map, cl.mapname, sizeof( stMap.map ) );
	stMap.count = 0;

	p = CM_EntityString();
	while ( p ) {
		token = COM_Parse( &p );
		if ( !token[0] )
			break;
		if ( strcmp( token, "{" ) )
			continue;
		classname[0] = targetname[0] = model[0] = '\0';
		for ( ;; ) {
			token = COM_Parse( &p );
			if ( !token[0] || !strcmp( token, "}" ) )
				break;
			Q_strncpyz( key, token, sizeof( key ) );
			token = COM_Parse( &p );
			if ( !Q_stricmp( key, "classname" ) )
				Q_strncpyz( classname, token, sizeof( classname ) );
			else if ( !Q_stricmp( key, "targetname" ) )
				Q_strncpyz( targetname, token, sizeof( targetname ) );
			else if ( !Q_stricmp( key, "model" ) )
				Q_strncpyz( model, token, sizeof( model ) );
		}
		if ( model[0] != '*' || !ST_ModelNum( model ) || stMap.count >= ST_MAX_MAPENTS )
			continue;

		stMapEnt_t *e = &stMap.ents[stMap.count++];
		e->model = ST_ModelNum( model );
		Q_strncpyz( e->classname, classname, sizeof( e->classname ) );
		Q_strncpyz( e->targetname, targetname, sizeof( e->targetname ) );
		e->trigger = (qboolean)!Q_stricmpn( classname, "trigger_", 8 );
		CM_ModelBounds( CM_InlineModel( e->model ), e->mins, e->maxs );
	}
}

static const stMapEnt_t *ST_FindEnt( int model ) {
	ST_ScanMap();
	for ( int i = 0; i < stMap.count; i++ ) {
		if ( stMap.ents[i].model == model )
			return &stMap.ents[i];
	}
	return NULL;
}

// "trigger_multiple door1 (*12)"
static const char *ST_EntLabel( const char *which ) {
	const int m = ST_ModelNum( which );
	const stMapEnt_t *e = m ? ST_FindEnt( m ) : NULL;

	if ( !e )
		return which[0] ? which : "?";
	return va( "%s%s%s (*%i)", e->classname, e->targetname[0] ? " " : "", e->targetname, e->model );
}

// the team a Who counts, -1 for none
static int ST_WhoTeam( const char *who ) {
	if ( !Q_stricmp( who, "red team" ) )
		return ST_TEAM_RED;
	if ( !Q_stricmp( who, "blue team" ) )
		return ST_TEAM_BLUE;
	return -1;
}

// a player's team as the server has it, -1 for no one there
static int ST_ClientTeam( int c ) {
	int ofs;

	if ( c < 0 || c >= MAX_CLIENTS || !( ofs = cl.gameState.stringOffsets[CS_PLAYERS + c] ) )
		return -1;
	return atoi( Info_ValueForKey( cl.gameState.stringData + ofs, "t" ) );
}

// the team of the player by that name (colours left out), -1 if there's none
static int ST_NameTeam( const char *name ) {
	for ( int c = 0; c < MAX_CLIENTS; c++ ) {
		const int ofs = cl.gameState.stringOffsets[CS_PLAYERS + c];
		char n[MAX_QPATH];

		if ( !ofs )
			continue;
		Q_strncpyz( n, Info_ValueForKey( cl.gameState.stringData + ofs, "n" ), sizeof( n ) );
		Q_StripColor( n );
		if ( n[0] && !Q_stricmp( n, name ) )
			return ST_ClientTeam( c );
	}
	return -1;
}

static const char *ST_WhoText( const stStep_t *s ) {
	const char *who = s->values[2];

	if ( ST_WhoTeam( who ) == ST_TEAM_RED )		return "a red team player";
	if ( ST_WhoTeam( who ) == ST_TEAM_BLUE )	return "a blue team player";

	if ( !Q_stricmp( who, "any NPC" ) )		return "an NPC";
	if ( !Q_stricmp( who, "anyone" ) )		return "anyone";
	if ( !Q_stricmp( who, "me" ) )			return "you";
	if ( !Q_stricmp( who, "named" ) )		return s->values[3][0] ? s->values[3] : "someone named";
	return "a player";
}

// more than one of who's counted
static const char *ST_WhoPlural( const stStep_t *s ) {
	const char *who = s->values[2];

	if ( ST_WhoTeam( who ) == ST_TEAM_RED )		return "red team players";
	if ( ST_WhoTeam( who ) == ST_TEAM_BLUE )	return "blue team players";

	if ( !Q_stricmp( who, "any NPC" ) )		return "NPCs";
	if ( !Q_stricmp( who, "anyone" ) )		return "people";
	if ( !Q_stricmp( who, "me" ) )			return "of you";
	if ( !Q_stricmp( who, "named" ) )		return va( "named %s", s->values[3][0] ? s->values[3] : "?" );
	return "players";
}

// where an area is, for a summary
static const char *ST_AreaText( const stStep_t *s ) {
	if ( ST_TriggerEffect( s ) )
		return va( "near %s", s->values[1][0] ? s->values[1] : "an effect" );
	if ( ST_TriggerNear( s ) )
		return va( "within %g of %s %s %s", ST_Number( s, 4 ) > 0 ? ST_Number( s, 4 ) : 96.0f, s->values[5], s->values[6], s->values[7] );
	if ( ST_TriggerZone( s ) )
		return va( "in world zone %s", s->values[1][0] ? s->values[1] : "?" );
	return va( "in %s", ST_EntLabel( s->values[1] ) );
}

static const char *ST_IfSummary( const stStep_t *s ) {
	const char *w = s->action == ST_A_AND ? "And" : s->action == ST_A_OR ? "Or" : "If";

	if ( ST_IfVar( s ) )
		return va( "%s %s %s %s", w, s->values[1][0] ? s->values[1] : "?", !Q_stricmp( s->values[8], "contains" ) ? "contains"
			: !Q_stricmp( s->values[8], "not" ) ? "is not" : va( "is %s", s->values[8][0] ? s->values[8] : "exactly" ), s->values[3][0] ? s->values[3] : "\"\"" );
	if ( ST_TriggerRoll( s ) )
		return va( "%s the roll was %s %s", w, s->values[8], s->values[10][0] ? s->values[10] : "Success" );
	if ( ST_IfWho( s ) )
		return va( "%s it was %s who set it off", w, s->values[3][0] ? s->values[3] : "?" );
	if ( ST_TriggerChat( s ) )
		return va( "%s %s said \"%s\"", w, ST_WhoText( s ), s->values[1] );
	if ( ST_TriggerUse( s ) )
		return va( "%s %s used %s", w, ST_WhoText( s ), s->values[1][0] ? s->values[1] : "a world thing" );
	return va( "%s %s %i %s %s", w, s->values[8], (int)ST_Number( s, 9 ), ST_WhoPlural( s ), ST_AreaText( s ) );
}

static const char *ST_TriggerSummary( const stStep_t *s ) {
	const float stay = ST_Number( s, 8 );

	if ( ST_TriggerDoor( s ) )
		return va( "When %s moves", ST_EntLabel( s->values[1] ) );
	if ( ST_TriggerRoll( s ) )
		return va( "When %s rolls %s%s%s", ST_WhoText( s ), s->values[1][0] ? s->values[1] : "anything",
			Q_stricmp( s->values[11], "any" ) && s->values[11][0] ? ", " : "", Q_stricmp( s->values[11], "any" ) ? s->values[11] : "" );
	if ( ST_TriggerChat( s ) )
		return va( "When %s says \"%s\"", ST_WhoText( s ), s->values[1] );
	if ( ST_TriggerUse( s ) )
		return va( "When %s uses %s%s", ST_WhoText( s ), s->values[1][0] ? s->values[1] : "a world thing",
			s->action != ST_A_TRIGGER ? "" : !Q_stricmp( s->values[9], "hidden" ) ? S_COLOR_GREY " (hidden before)"
			: !Q_stricmp( s->values[9], "a message" ) ? S_COLOR_GREY " (a message before)" : "" );
	if ( stay > 0 )
		return va( "When %s stays %s for %g s", ST_WhoText( s ), ST_AreaText( s ), stay );
	if ( ST_TriggerEffect( s ) )
		return va( "When %s comes near %s", ST_WhoText( s ), s->values[1][0] ? s->values[1] : "an effect" );
	if ( ST_TriggerNear( s ) )
		return va( "When %s comes within %g of %s %s %s", ST_WhoText( s ), ST_Number( s, 4 ) > 0 ? ST_Number( s, 4 ) : 96.0f,
			s->values[5], s->values[6], s->values[7] );
	return va( "When %s comes %s", ST_WhoText( s ), ST_AreaText( s ) );
}

// a player's box, near enough for an NPC's too
static const vec3_t stPersonMins = { -15, -15, -24 };
static const vec3_t stPersonMaxs = { 15, 15, 40 };

// a person's box touching a box (a walk-in world zone's)
static qboolean ST_InBox( const vec3_t mins, const vec3_t maxs, const vec3_t org ) {
	for ( int k = 0; k < 3; k++ ) {
		if ( org[k] + stPersonMaxs[k] < mins[k] || org[k] + stPersonMins[k] > maxs[k] )
			return qfalse;
	}
	return qtrue;
}

static qboolean ST_InTrigger( int model, const vec3_t org ) {
	trace_t tr;

	CM_BoxTrace( &tr, org, org, stPersonMins, stPersonMaxs, CM_InlineModel( model ), -1, qfalse );
	return (qboolean)( tr.startsolid || tr.allsolid );
}

// the smallest of the map's triggers the player stands in, 0 if none
static int ST_TriggerHere( void ) {
	float best = 0;
	int model = 0;

	ST_ScanMap();
	for ( int i = 0; i < stMap.count; i++ ) {
		const stMapEnt_t *e = &stMap.ents[i];
		vec3_t size;
		float volume;

		if ( !e->trigger || !ST_InTrigger( e->model, cl.snap.ps.origin ) )
			continue;
		VectorSubtract( e->maxs, e->mins, size );
		volume = size[0] * size[1] * size[2];
		if ( !model || volume < best ) {
			best = volume;
			model = e->model;
		}
	}
	return model;
}

static const entityState_t *ST_SnapEntity( int i ) {
	return &cl.parseEntities[( cl.snap.parseEntitiesNum + i ) & ( MAX_PARSE_ENTITIES - 1 )];
}

// the door, button or other brush entity the crosshair is on, 0 if none
static int ST_AimedMover( void ) {
	vec3_t start, end, forward;
	trace_t tr;
	float best;
	int model = 0;

	VectorCopy( cl.snap.ps.origin, start );
	start[2] += cl.snap.ps.viewheight;
	AngleVectors( cl.viewangles, forward, NULL, NULL );
	VectorMA( start, 8192, forward, end );
	CM_BoxTrace( &tr, start, end, vec3_origin, vec3_origin, 0, MASK_SOLID, qfalse );
	best = tr.fraction;

	ST_ScanMap();
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = ST_SnapEntity( i );
		const stMapEnt_t *e;

		if ( es->solid != SOLID_BMODEL || !ST_ModelNum( va( "%i", es->modelindex ) ) )
			continue;
		e = ST_FindEnt( es->modelindex );
		if ( e && e->trigger )
			continue;
		CM_TransformedBoxTrace( &tr, start, end, vec3_origin, vec3_origin, CM_InlineModel( es->modelindex ), -1,
			es->pos.trBase, es->apos.trBase, qfalse );
		if ( tr.fraction <= best && tr.fraction < 1.0f ) {
			best = tr.fraction;
			model = es->modelindex;
		}
	}
	return model;
}

// the players and NPCs this client can see, the player first, then the players out of sight
// whose place we've been told or asked for
static int ST_People( stPerson_t *out, int max ) {
	qboolean seen[MAX_CLIENTS] = { qfalse };
	int n = 0;

	if ( !cl.snap.valid )
		return 0;
	seen[cl.snap.ps.clientNum] = qtrue;
	if ( cl.snap.ps.pm_type != PM_SPECTATOR ) {
		out[n].num = cl.snap.ps.clientNum;
		out[n].npc = qfalse;
		VectorCopy( cl.snap.ps.origin, out[n].org );
		n++;
	}
	for ( int i = 0; i < cl.snap.numEntities && n < max; i++ ) {
		const entityState_t *es = ST_SnapEntity( i );

		if ( es->number == cl.snap.ps.clientNum )
			continue;
		if ( es->eType == ET_PLAYER && es->number < MAX_CLIENTS ) {
			out[n].npc = qfalse;
			seen[es->number] = qtrue;
		} else if ( es->eType == ET_NPC ) {
			out[n].npc = qtrue;
		} else {
			continue;
		}
		out[n].num = es->number;
		VectorCopy( es->pos.trBase, out[n].org );
		n++;
	}
	ST_AddFar( out, &n, max, seen );
	return n;
}

// a player's name, an NPC's targetname or type
static void ST_PersonName( const stPerson_t *p, char *out, int size ) {
	if ( !p->npc ) {
		const char *cs = cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + p->num];
		Q_strncpyz( out, Info_ValueForKey( cs, "n" ), size );
		return;
	}
	for ( int i = 0; i < CL_NpcManager_NumNpcs(); i++ ) {
		const char *type, *name;
		int num;

		if ( CL_NpcManager_GetNpc( i, &num, &type, &name ) && num == p->num ) {
			Q_strncpyz( out, name[0] ? name : type, size );
			return;
		}
	}
	Com_sprintf( out, size, "NPC %i", p->num );
}

// a name as typed: a number is an NPC's, a name is matched without colours, in part from 3 letters
static qboolean ST_NameIs( const stPerson_t *p, const char *want ) {
	char name[MAX_QPATH], typed[MAX_QPATH];

	if ( !want[0] )
		return qfalse;
	if ( Q_isanumber( want ) )
		return (qboolean)( p->npc && p->num == atoi( want ) );
	ST_PersonName( p, name, sizeof( name ) );
	Q_StripColor( name );
	Q_strncpyz( typed, want, sizeof( typed ) );
	Q_StripColor( typed );
	if ( !Q_stricmp( name, typed ) )
		return qtrue;
	return (qboolean)( strlen( typed ) >= 3 && Q_stristr( name, typed ) );
}

static qboolean ST_Counts( const stStep_t *s, const stPerson_t *p ) {
	const char *who = s->values[2];

	if ( !Q_stricmp( who, "any NPC" ) )		return p->npc;
	if ( !Q_stricmp( who, "anyone" ) )		return qtrue;
	if ( !Q_stricmp( who, "me" ) )			return (qboolean)( !p->npc && p->num == cl.snap.ps.clientNum );
	if ( !Q_stricmp( who, "named" ) )		return ST_NameIs( p, s->values[3] );
	if ( ST_WhoTeam( who ) >= 0 )			return (qboolean)( !p->npc && ST_ClientTeam( p->num ) == ST_WhoTeam( who ) );
	return (qboolean)!p->npc;
}

static qboolean ST_Inside( const stStep_t *s, const vec3_t org ) {
	if ( ST_TriggerNear( s ) ) {
		vec3_t pos;
		const float radius = ST_Number( s, 4 ) > 0 ? ST_Number( s, 4 ) : 96.0f;

		ST_GetPos( s, pos );
		return (qboolean)( Distance( org, pos ) <= radius );
	}
	if ( ST_TriggerZone( s ) ) {
		vec3_t mins, maxs;

		return (qboolean)( CL_WorldItems_ZoneBox( s->values[1], mins, maxs ) && ST_InBox( mins, maxs, org ) );
	}
	return ST_InTrigger( ST_ModelNum( s->values[1] ), org );
}

static const entityState_t *ST_FindMover( int model ) {
	for ( int i = 0; i < cl.snap.numEntities; i++ ) {
		const entityState_t *es = ST_SnapEntity( i );

		if ( es->solid == SOLID_BMODEL && es->modelindex == model )
			return es;
	}
	return NULL;
}

static int ST_CommandGap( void );

// a "when someone comes" step, looked at once a frame: qtrue when someone it counts has
// come in since the last look, or the door started a move. The first look only sees
// who is in already
static qboolean ST_TriggerFired( stRun_t *r, const stStep_t *s ) {
	stPerson_t people[ST_MAX_PEOPLE];
	int now[ST_MAX_PEOPLE], nowSince[ST_MAX_PEOPLE], numNow = 0, n, stay;
	qboolean fired = qfalse;

	if ( !cl.snap.valid )
		return qfalse;
	r->by[0] = '\0';

	// what's said from when it began listening
	if ( ST_TriggerChat( s ) ) {
		if ( !r->watching ) {
			r->watching = qtrue;
			r->chatFrom = cls.realtime;
			return qfalse;
		}
		return ST_ChatSaid( s, r->chatFrom, r->by, sizeof( r->by ) );
	}
	// a roll, from when it began listening
	if ( ST_TriggerRoll( s ) ) {
		if ( !r->watching ) {
			r->watching = qtrue;
			r->chatFrom = cls.realtime;
			return qfalse;
		}
		return ST_RolledSince( s, r->chatFrom, NULL, 0, r->by, sizeof( r->by ), &r->rollDegree );
	}
	// a use, from when it began listening
	if ( ST_TriggerUse( s ) ) {
		if ( !r->watching ) {
			r->watching = qtrue;
			r->chatFrom = cls.realtime;
			return qfalse;
		}
		return ST_UsedSince( s, r->chatFrom, r->by, sizeof( r->by ) );
	}

	if ( ST_TriggerDoor( s ) ) {
		const entityState_t *es = ST_FindMover( ST_ModelNum( s->values[1] ) );

		// out of sight: it's looked at afresh when it's back
		if ( !es ) {
			r->watching = qfalse;
			return qfalse;
		}
		fired = (qboolean)( r->watching && ( es->pos.trTime != r->moverTime || es->apos.trTime != r->moverATime )
			&& ( es->pos.trType != TR_STATIONARY || es->apos.trType != TR_STATIONARY ) );
		r->moverTime = es->pos.trTime;
		r->moverATime = es->apos.trTime;
		r->watching = qtrue;
		return fired;
	}

	// a named NPC is found in the NPC list, asked for once as it starts watching
	if ( !r->watching && !Q_stricmp( s->values[2], "named" ) && !Q_isanumber( s->values[3] ) ) {
		CL_NpcManager_RequestList();
		st.nextSend = Q_max( st.nextSend, cls.realtime + ST_CommandGap() );
	}

	// to stay in a while: from when they came, or from the first look for the ones in already
	stay = (int)( ST_Number( s, 8 ) * 1000.0f );
	n = ST_People( people, ST_MAX_PEOPLE );
	for ( int i = 0; i < n; i++ ) {
		qboolean was = qfalse;
		int since = cls.realtime;

		if ( !ST_Counts( s, &people[i] ) || !ST_Inside( s, people[i].org ) )
			continue;
		for ( int j = 0; j < r->numInside; j++ ) {
			if ( r->inside[j] == people[i].num ) {
				was = qtrue;
				since = r->since[j];
			}
		}
		nowSince[numNow] = since;
		now[numNow++] = people[i].num;
		if ( fired || !r->watching )
			continue;
		if ( stay > 0 ? cls.realtime - since >= stay : !was ) {
			fired = qtrue;
			ST_PersonName( &people[i], r->by, sizeof( r->by ) );
		}
	}
	memcpy( r->inside, now, numNow * sizeof( now[0] ) );
	memcpy( r->since, nowSince, numNow * sizeof( nowSince[0] ) );
	r->numInside = numNow;
	r->watching = qtrue;
	return fired;
}

// an If, looked at once: how many of who it counts are in the area, or whether they said it
// since the story began
// a name the storyteller typed is this one: the whole of it, or a part of it three letters or more,
// colours left out
static qboolean ST_NameIs( const char *name, const char *typed ) {
	char a[MAX_QPATH], b[MAX_QPATH];

	Q_strncpyz( a, name, sizeof( a ) );
	Q_StripColor( a );
	Q_strncpyz( b, typed, sizeof( b ) );
	Q_StripColor( b );
	if ( !a[0] || !b[0] )
		return qfalse;
	return (qboolean)( !Q_stricmp( a, b ) || ( strlen( b ) >= 3 && Q_stristr( a, b ) ) );
}

// how many are in an If's area (its Which, Who, Name and spot)
static int ST_CountIn( const stStep_t *s ) {
	stPerson_t people[ST_MAX_PEOPLE];
	int n, count = 0;

	n = ST_People( people, ST_MAX_PEOPLE );
	for ( int i = 0; i < n; i++ ) {
		if ( ST_Counts( s, &people[i] ) && ST_Inside( s, people[i].org ) )
			count++;
	}
	return count;
}

// a number against another, as How many says
static qboolean ST_CompareInt( int have, const char *how, int want ) {
	if ( !Q_stricmp( how, "at most" ) )
		return (qboolean)( have <= want );
	if ( !Q_stricmp( how, "exactly" ) )
		return (qboolean)( have == want );
	if ( !Q_stricmp( how, "not" ) )
		return (qboolean)( have != want );
	return (qboolean)( have >= want );
}

static qboolean ST_IfTrue( const stRun_t *r, const stStep_t *s ) {
	// a variable, against the value in Name
	if ( ST_IfVar( s ) )
		return ST_Compare( ST_VarGet( s->values[1] ), s->values[8][0] ? s->values[8] : "exactly", s->values[3] );
	// who set off the When above it
	if ( ST_IfWho( s ) )
		return ST_NameIs( r->by, s->values[3] );
	// how the roll went: the one waited for, else the last by who set it off since the story began
	if ( ST_TriggerRoll( s ) ) {
		static const char *degrees[] = { "Critical failure", "Failure", "Success", "Critical success" };
		int degree = r->rollDegree, wanted = 2;

		if ( degree < 0 && ( !r->by[0] || !ST_RolledSince( s, r->started, r->by, 0, NULL, 0, &degree ) ) )
			return qfalse;
		for ( int i = 0; i < 4; i++ ) {
			if ( !Q_stricmp( s->values[10], degrees[i] ) )
				wanted = i;
		}
		return ST_CompareInt( degree, s->values[8], wanted );
	}

	if ( ST_TriggerChat( s ) )
		return ST_ChatSaid( s, r->started, NULL, 0 );
	if ( ST_TriggerUse( s ) )
		return ST_UsedSince( s, r->started, NULL, 0 );
	return ST_CompareInt( ST_CountIn( s ), s->values[8], (int)ST_Number( s, 9 ) );
}

// where a Go back at pc goes: the When before it, the start, or the Mark by its name; -1 none
static int ST_GoBackTo( const stStep_t *steps, int numSteps, int pc ) {
	const stStep_t *s = &steps[pc];

	if ( !Q_stricmp( s->values[0], "the start" ) )
		return 0;
	if ( !Q_stricmp( s->values[0], "a mark" ) ) {
		for ( int i = 0; i < numSteps; i++ ) {
			if ( steps[i].enabled && steps[i].action == ST_A_MARK && s->values[1][0] && !Q_stricmp( steps[i].values[0], s->values[1] ) )
				return i;
		}
		return -1;
	}
	for ( int i = pc - 1; i >= 0; i-- ) {
		if ( steps[i].enabled && steps[i].action == ST_A_TRIGGER )
			return i;
	}
	return -1;
}

// from an If or an Else, the step after its Else (toElse) or its End if, Ifs inside it skipped
// whole; the end of the story when there's none
// a block's opening (an If, a Switch) and its end (End if, End switch): nested ones are stepped over
static qboolean ST_Opens( stAction_t a ) {
	return (qboolean)( a == ST_A_IF || a == ST_A_SWITCH );
}

static qboolean ST_Closes( stAction_t a ) {
	return (qboolean)( a == ST_A_ENDIF || a == ST_A_ENDSWITCH );
}

// a part of a block, drawn one level out: Else, Case, Default, and the ends
static qboolean ST_BlockPart( stAction_t a ) {
	return (qboolean)( a == ST_A_ELSE || a == ST_A_CASE || a == ST_A_DEFAULT || ST_Closes( a ) );
}

static int ST_SkipBranch( const stStep_t *steps, int numSteps, int pc, qboolean toElse ) {
	int depth = 0;

	for ( int i = pc + 1; i < numSteps; i++ ) {
		if ( !steps[i].enabled )
			continue;
		if ( ST_Opens( steps[i].action ) ) {
			depth++;
		} else if ( steps[i].action == ST_A_ENDIF && !depth ) {
			return i + 1;
		} else if ( ST_Closes( steps[i].action ) ) {
			if ( depth )
				depth--;
		} else if ( steps[i].action == ST_A_ELSE && !depth && toElse ) {
			return i + 1;
		}
	}
	return numSteps;
}

// a Switch's Case for a value (its | separated values: numbers as numbers, words in any case, who
// set it off by name or a part of it)
static qboolean ST_CaseMatches( const char *values, const char *value, qboolean who ) {
	char part[ST_VALUE_LEN];
	const char *p = values;

	while ( *p ) {
		const char *end = strchr( p, '|' );
		int len = end ? (int)( end - p ) : (int)strlen( p );

		while ( len > 0 && *p == ' ' )
			p++, len--;
		while ( len > 0 && p[len - 1] == ' ' )
			len--;
		Q_strncpyz( part, p, Q_min( len + 1, (int)sizeof( part ) ) );
		if ( part[0] && ( who ? ST_NameIs( value, part ) : ST_Compare( value, "exactly", part ) ) )
			return qtrue;
		if ( !end )
			break;
		p = end + 1;
	}
	return qfalse;
}

// where a Switch at pc goes for its value: after the Case it matches, else its Default, else past its
// End switch
static int ST_SwitchTo( const stStep_t *steps, int numSteps, int pc, const char *value, qboolean who, int *caseRow ) {
	int depth = 0, def = -1;

	*caseRow = -1;
	for ( int i = pc + 1; i < numSteps; i++ ) {
		if ( !steps[i].enabled )
			continue;
		if ( ST_Opens( steps[i].action ) ) {
			depth++;
		} else if ( steps[i].action == ST_A_ENDSWITCH && !depth ) {
			*caseRow = def;
			return def >= 0 ? def + 1 : i + 1;
		} else if ( ST_Closes( steps[i].action ) ) {
			if ( depth )
				depth--;
		} else if ( !depth && steps[i].action == ST_A_CASE && ST_CaseMatches( steps[i].values[0], value, who ) ) {
			*caseRow = i;
			return i + 1;
		} else if ( !depth && steps[i].action == ST_A_DEFAULT && def < 0 ) {
			def = i;
		}
	}
	*caseRow = def;
	return def >= 0 ? def + 1 : numSteps;
}

// a case over (the next Case or Default met): past its Switch's End switch
static int ST_SwitchEnd( const stStep_t *steps, int numSteps, int pc ) {
	int depth = 0;

	for ( int i = pc + 1; i < numSteps; i++ ) {
		if ( !steps[i].enabled )
			continue;
		if ( ST_Opens( steps[i].action ) ) {
			depth++;
		} else if ( steps[i].action == ST_A_ENDSWITCH && !depth ) {
			return i + 1;
		} else if ( ST_Closes( steps[i].action ) && depth ) {
			depth--;
		}
	}
	return numSteps;
}

// how deep in Ifs and Switches a step is, for the list
static int ST_Depth( const stStep_t *steps, int row ) {
	int depth = 0;

	for ( int i = 0; i < row; i++ ) {
		if ( !steps[i].enabled )
			continue;
		if ( ST_Opens( steps[i].action ) )
			depth++;
		else if ( ST_Closes( steps[i].action ) && depth )
			depth--;
	}
	if ( steps[row].enabled && ST_BlockPart( steps[row].action ) && depth )
		depth--;
	return depth;
}

// why a flow step stands wrong where it is (the list marks it red), NULL if it's fine: an Else or End
// if with no If open, a Case, Default or End switch with no Switch, an And or Or not under an If
static const char *ST_FlowProblem( const stStep_t *steps, int row ) {
	const stAction_t a = steps[row].action;
	stAction_t open[64];
	int depth = 0;

	if ( !steps[row].enabled )
		return NULL;
	if ( a == ST_A_AND || a == ST_A_OR ) {
		for ( int i = row - 1; i >= 0; i-- ) {
			if ( !steps[i].enabled )
				continue;
			return ST_IfLike( steps[i].action ) ? NULL : "goes right under an If, And or Or";
		}
		return "goes right under an If, And or Or";
	}
	if ( !ST_BlockPart( a ) )
		return NULL;
	for ( int i = 0; i < row; i++ ) {
		if ( !steps[i].enabled )
			continue;
		if ( ST_Opens( steps[i].action ) && depth < 64 )
			open[depth++] = steps[i].action;
		else if ( ST_Closes( steps[i].action ) && depth )
			depth--;
	}
	if ( a == ST_A_ELSE || a == ST_A_ENDIF )
		return depth && open[depth - 1] == ST_A_IF ? NULL : "no If open above it";
	return depth && open[depth - 1] == ST_A_SWITCH ? NULL : "no Switch open above it";
}

// one line about a step, for the story list
static const char *ST_StepSummary( const stStep_t *s ) {
	static char buf[MAX_STRING_CHARS];
	const stActionDef_t *def = ST_Def( s );

	switch ( s->action ) {
	case ST_A_WAIT:
		Com_sprintf( buf, sizeof( buf ), "Wait %s s", s->values[0][0] ? s->values[0] : "0" );
		break;
	case ST_A_PAUSE:
		Com_sprintf( buf, sizeof( buf ), "Wait for me%s%s", s->values[0][0] ? ": " : "", s->values[0] );
		break;
	case ST_A_TRIGGER:
		Q_strncpyz( buf, ST_TriggerSummary( s ), sizeof( buf ) );
		break;
	case ST_A_IF:
	case ST_A_AND:
	case ST_A_OR:
		Q_strncpyz( buf, ST_IfSummary( s ), sizeof( buf ) );
		break;
	case ST_A_ELSE:
		Q_strncpyz( buf, "Else", sizeof( buf ) );
		break;
	case ST_A_SWITCH:
		Com_sprintf( buf, sizeof( buf ), "Switch on %s", !Q_stricmp( s->values[0], "a variable" ) ? ( s->values[1][0] ? s->values[1] : "?" ) : s->values[0] );
		break;
	case ST_A_CASE:
		Com_sprintf( buf, sizeof( buf ), "Case %s", s->values[0][0] ? s->values[0] : "?" );
		break;
	case ST_A_DEFAULT:
		Q_strncpyz( buf, "Default", sizeof( buf ) );
		break;
	case ST_A_ENDSWITCH:
		Q_strncpyz( buf, "End switch", sizeof( buf ) );
		break;
	case ST_A_SETVAR: {
		const char *name = s->values[8][0] ? s->values[8] : "?";

		if ( !Q_stricmp( s->values[0], "a value" ) )
			Com_sprintf( buf, sizeof( buf ), "Set %s to \"%s\"", name, s->values[9] );
		else if ( !Q_stricmp( s->values[0], "plus" ) || !Q_stricmp( s->values[0], "minus" ) )
			Com_sprintf( buf, sizeof( buf ), "Set %s %s %s", name, !Q_stricmp( s->values[0], "plus" ) ? "+" : "-", s->values[9][0] ? s->values[9] : "?" );
		else if ( !Q_stricmp( s->values[0], "nothing (clear it)" ) )
			Com_sprintf( buf, sizeof( buf ), "Clear %s", name );
		else
			Com_sprintf( buf, sizeof( buf ), "Set %s to %s%s", name, s->values[0], !Q_stricmpn( s->values[0], "how many", 8 ) ? va( " %s", s->values[1] ) : "" );
		break;
	}
	case ST_A_PLAYSTORY:
		Com_sprintf( buf, sizeof( buf ), "Play story %s", s->values[0][0] ? s->values[0] : "?" );
		break;
	case ST_A_ASKROLL:
		Com_sprintf( buf, sizeof( buf ), "Ask %s to roll %s%s", !Q_stricmp( s->values[3], "named" ) ? ( s->values[4][0] ? s->values[4] : "?" ) : "who set it off",
			s->values[1][0] ? s->values[1] : "?", s->values[2][0] ? va( " against DC %s", s->values[2] ) : "" );
		break;
	case ST_A_ENDIF:
		Q_strncpyz( buf, "End if", sizeof( buf ) );
		break;
	case ST_A_GOBACK:
		Com_sprintf( buf, sizeof( buf ), "Go back to %s", !Q_stricmp( s->values[0], "a mark" ) ? va( "mark %s", s->values[1][0] ? s->values[1] : "?" )
			: !Q_stricmp( s->values[0], "the start" ) ? "the start" : "the When before" );
		break;
	case ST_A_MARK:
		Com_sprintf( buf, sizeof( buf ), "Mark %s", s->values[0][0] ? s->values[0] : "?" );
		break;
	case ST_A_NOTIFY:
		if ( !Q_stricmp( s->values[4], "clear them" ) ) {
			Com_sprintf( buf, sizeof( buf ), "Clear the notifications of %s", s->values[0][0] ? s->values[0] : "all" );
			break;
		}
		Com_sprintf( buf, sizeof( buf ), "Notify %s, %s s%s: %s", s->values[0][0] ? s->values[0] : "all", s->values[1],
			Q_stricmp( s->values[3], "no" ) || Q_stristr( s->values[2], "<timer>" ) ? ", counting down" : "", s->values[2] );
		break;
	case ST_A_SOUND:
		Com_sprintf( buf, sizeof( buf ), "Sound %s (%s, %s%s%s)", s->values[0][0] ? s->values[0] : "?", s->values[1], s->values[2],
			!Q_stricmp( s->values[2], "player" ) ? " " : "", !Q_stricmp( s->values[2], "player" ) ? s->values[3] : "" );
		break;
	case ST_A_MUSIC:
		Com_sprintf( buf, sizeof( buf ), "Music: %s", !Q_stricmp( s->values[0], "play" ) ? ( s->values[1][0] ? s->values[1] : "?" ) : s->values[0] );
		break;
	case ST_A_NPC_SPAWN:
		Com_sprintf( buf, sizeof( buf ), "Spawn %s%s%s", s->values[0][0] ? s->values[0] : "?",
			s->values[1][0] ? " as " : "", s->values[1] );
		break;
	case ST_A_NPC_CMD:
		Com_sprintf( buf, sizeof( buf ), "NPC %s %s%s%s", s->values[0][0] ? s->values[0] : "?", s->values[1],
			s->values[2][0] ? " " : "", s->values[2] );
		break;
	case ST_A_NPC_TELE:
		Com_sprintf( buf, sizeof( buf ), "Teleport %s", s->values[0][0] ? s->values[0] : "?" );
		break;
	case ST_A_NPC_TALK:
		Com_sprintf( buf, sizeof( buf ), "%s: %s", s->values[1][0] ? s->values[1] : s->values[0][0] ? s->values[0] : "?", s->values[4] );
		break;
	case ST_A_GIVE:
		if ( !Q_stricmpn( s->values[1], "take ", 5 ) ) {
			const qboolean weapon = (qboolean)!Q_stricmp( s->values[1], "take a weapon" );

			Com_sprintf( buf, sizeof( buf ), "Take %s from %s", weapon ? s->values[3] : s->values[4], s->values[0][0] ? s->values[0] : "all" );
			break;
		}
		Com_sprintf( buf, sizeof( buf ), "Give %s %s%s%s", s->values[0][0] ? s->values[0] : "all", s->values[1],
			!Q_stricmp( s->values[1], "weapon" ) || !Q_stricmp( s->values[1], "item" ) || s->values[2][0] ? " " : "",
			!Q_stricmp( s->values[1], "weapon" ) ? s->values[3] : !Q_stricmp( s->values[1], "item" ) ? s->values[4]
			: Q_stricmp( s->values[1], "all" ) ? s->values[2] : "" );
		break;
	case ST_A_OBJECTIVE:
		Com_sprintf( buf, sizeof( buf ), "Objective %s%s%s", s->values[0], s->values[1][0] ? ": " : "", s->values[1] );
		break;
	case ST_A_CINEMATIC:
		Com_sprintf( buf, sizeof( buf ), "Cinematic %s%s%s", s->values[0][0] ? s->values[0] : "?",
			ST_IsBy( s->values[2] ) ? " for who set it off" : "", !Q_stricmp( s->values[1], "no" ) ? " (goes on)" : "" );
		break;
	case ST_A_CIN_START:
		Com_sprintf( buf, sizeof( buf ), "Start cinematic (HUD %s, bars %s)", s->values[0], s->values[1] );
		break;
	case ST_A_CAM_SHOT:
		Com_sprintf( buf, sizeof( buf ), "Camera shot %s%s", s->values[0][0] ? s->values[0] : "?",
			!Q_stricmp( s->values[1], "no" ) ? " (goes on)" : "" );
		break;
	case ST_A_CAM_FOV:
		Com_sprintf( buf, sizeof( buf ), "Camera zoom to %s in %s s", s->values[0], s->values[1] );
		break;
	case ST_A_CIN_BARS:
		Com_sprintf( buf, sizeof( buf ), "Black bars %s", s->values[0] );
		break;
	case ST_A_CENTER:
		Com_sprintf( buf, sizeof( buf ), "Center%s%s: %s", ST_Typewriter( s ) ? ", typed" : "", ST_CenterLines( s ) == ST_BOTTOM_LINES ? ", bottom"
			: ST_CenterLines( s ) ? va( ", %i down", ST_CenterLines( s ) ) : "", s->values[2] );
		break;
	case ST_A_EFFECT:
		Com_sprintf( buf, sizeof( buf ), "Effect %s (%s)", s->values[0][0] ? s->values[0] : "?", s->values[1] );
		break;
	case ST_A_SCREEN:
		Com_sprintf( buf, sizeof( buf ), "Screen: %s", s->values[0] );
		break;
	case ST_A_SHADER:
		Com_sprintf( buf, sizeof( buf ), !s->values[1][0] || !Q_stricmp( s->values[0], s->values[1] ) ? "Put %s back" : "Remap %s", s->values[0][0] ? s->values[0] : "?" );
		break;
	case ST_A_SAY:
		if ( ST_IsBy( s->values[1] ) )
			Com_sprintf( buf, sizeof( buf ), "Say as who set it off: %s", s->values[0] );
		else if ( !Q_stricmp( s->values[1], "a player" ) )
			Com_sprintf( buf, sizeof( buf ), "Say as %s" S_COLOR_WHITE ": %s", s->values[2][0] ? s->values[2] : "?", s->values[0] );
		else
			Com_sprintf( buf, sizeof( buf ), "Say: %s", s->values[0] );
		break;
	case ST_A_LOCK:
		if ( !Q_stricmp( s->values[0], "unlock all" ) )
			Q_strncpyz( buf, "Unlock every lock", sizeof( buf ) );
		else if ( !Q_stricmp( s->values[0], "unlock" ) )
			Com_sprintf( buf, sizeof( buf ), "Unlock %s", s->values[1][0] ? s->values[1] : "?" );
		else
			Com_sprintf( buf, sizeof( buf ), "Lock %s: %s%s%s", s->values[1][0] ? s->values[1] : "?",
				atoi( s->values[2] ) < 0 ? "no one" : va( "rank %s", s->values[2][0] ? s->values[2] : "0" ), s->values[3][0] ? ", " : "", s->values[3] );
		break;
	case ST_A_OVERLAY:
		if ( !Q_stricmp( s->values[0], "remove all" ) )
			Q_strncpyz( buf, "Overlays: remove all", sizeof( buf ) );
		else
			Com_sprintf( buf, sizeof( buf ), "Overlay %s %s", s->values[0], s->values[1][0] ? s->values[1] : "?" );
		break;
	case ST_A_SKY:
		if ( !Q_stricmp( s->values[0], "reset" ) )
			Q_strncpyz( buf, "Sky look: as the map has it", sizeof( buf ) );
		else
			Com_sprintf( buf, sizeof( buf ), "Sky look: %s, spin %s", s->values[1], s->values[2][0] ? s->values[2] : "0" );
		break;
	default:
		Com_sprintf( buf, sizeof( buf ), "%s%s%s", def->name, s->values[0][0] ? ": " : "", s->values[0] );
		break;
	}
	return buf;
}

// an action's name, a "when" by its kind
static const char *ST_StepName( const stStep_t *s ) {
	if ( s->action == ST_A_TRIGGER )
		return stWhenKinds[ST_WhenKind( s->values[0] )].name;
	return ST_Def( s )->name;
}

static const char *ST_RowName( const stActionRow_t *r ) {
	return r->kind >= 0 ? stWhenKinds[r->kind].name : stActions[r->action].name;
}

static const char *ST_RowDesc( const stActionRow_t *r ) {
	return r->kind >= 0 ? stWhenKinds[r->kind].desc : stActions[r->action].desc;
}

// an If, an Else or an End if: they go under a "when", and look when it's set off
static qboolean ST_IsCondition( stAction_t action ) {
	return (qboolean)( action == ST_A_IF || action == ST_A_ELSE || action == ST_A_ENDIF || action == ST_A_AND || action == ST_A_OR );
}

static qboolean ST_UnderWhen( const stStep_t *steps, int row ) {
	for ( int i = 0; i < row; i++ ) {
		if ( steps[i].action == ST_A_TRIGGER || steps[i].action == ST_A_ASKROLL )
			return qtrue;
	}
	return qfalse;
}

static qboolean ST_StepUsable( const stStep_t *s ) {
	qboolean local;
	const char *error;

	if ( s->action == ST_A_WAIT || s->action == ST_A_PAUSE )
		return qtrue;
	ST_StepCommand( s, &local, &error );
	return (qboolean)!error;
}

static void ST_Changed( void ) {
	st.dirty = qtrue;
}

static void ST_SelectStep( int index ) {
	st.stepList.sel = index;
	st.focus = ST_F_NONE;
}

// where a new step goes: after the selected one
static int ST_InsertAt( void ) {
	return ( st.stepList.sel >= 0 && st.stepList.sel < st.numSteps ) ? st.stepList.sel + 1 : st.numSteps;
}

// a new step of this action, at that place in the story
static void ST_AddStepAt( stAction_t action, int at ) {
	stStep_t *s;

	if ( st.numSteps >= ST_MAX_STEPS ) {
		ST_Message( S_COLOR_RED "The story is full" );
		return;
	}
	at = Com_Clampi( 0, st.numSteps, at );
	if ( ST_IsCondition( action ) && !ST_UnderWhen( st.steps, at ) ) {
		ST_Message( S_COLOR_YELLOW "An If, Else or End if goes under a When step: add the When first, then select it" );
		return;
	}
	memmove( &st.steps[at + 1], &st.steps[at], ( st.numSteps - at ) * sizeof( st.steps[0] ) );
	st.numSteps++;
	if ( ST_RunHere() && st.run.pc >= at )
		st.run.pc++;

	s = &st.steps[at];
	s->action = action;
	s->enabled = qtrue;
	ST_SetDefaults( s );
	// most spots are near where the storyteller stands
	ST_FillHere( s );
	ST_SelectStep( at );
	ST_Changed();
}

// a new step of this action, after the selected one
static void ST_AddStep( stAction_t action ) {
	ST_AddStepAt( action, ST_InsertAt() );
}

// a row of the actions list put in the story at that place: a "when" of its kind
static void ST_AddRowAt( const stActionRow_t *r, int at ) {
	const int before = st.numSteps;

	ST_AddStepAt( r->action, at );
	if ( r->kind >= 0 && st.numSteps > before && st.stepList.sel >= 0 ) {
		Q_strncpyz( st.steps[st.stepList.sel].values[0], stWhenKinds[r->kind].where, ST_VALUE_LEN );
		ST_FillHere( &st.steps[st.stepList.sel] );
	}
}

static void ST_AddRow( const stActionRow_t *r ) {
	ST_AddRowAt( r, ST_InsertAt() );
}

// the steps picked, in order: the marked ones, or the selected one; how many
static int ST_Picked( int *rows ) {
	int count = 0;

	for ( int i = 0; i < st.numSteps; i++ ) {
		if ( st.marked[i] )
			rows[count++] = i;
	}
	if ( !count && st.stepList.sel >= 0 && st.stepList.sel < st.numSteps )
		rows[count++] = st.stepList.sel;
	return count;
}

static void ST_ClearMarks( void ) {
	memset( st.marked, 0, sizeof( st.marked ) );
}

static void ST_DeleteStep( void ) {
	int rows[ST_MAX_STEPS];
	const int count = ST_Picked( rows );

	if ( !count )
		return;
	// from the last up, so the ones before stay where they are
	for ( int i = count - 1; i >= 0; i-- ) {
		const int at = rows[i];

		memmove( &st.steps[at], &st.steps[at + 1], ( st.numSteps - at - 1 ) * sizeof( st.steps[0] ) );
		st.numSteps--;
		if ( ST_RunHere() && st.run.pc > at )
			st.run.pc--;
	}
	ST_ClearMarks();
	ST_SelectStep( rows[0] < st.numSteps ? rows[0] : st.numSteps - 1 );
	ST_Changed();
	if ( count > 1 )
		ST_Message( va( "Deleted %i steps", count ) );
}

// the picked steps to the clipboard
static void ST_CopySteps( qboolean cut ) {
	int rows[ST_MAX_STEPS];
	const int count = ST_Picked( rows );

	if ( !count )
		return;
	if ( !stClip )
		stClip = (stStep_t *)Z_Malloc( ST_MAX_STEPS * sizeof( stStep_t ), TAG_GENERAL, qfalse );
	for ( int i = 0; i < count; i++ )
		stClip[i] = st.steps[rows[i]];
	stNumClip = count;
	if ( cut )
		ST_DeleteStep();
	ST_Message( va( "%s %i step%s: Paste puts %s after the selected one, in any tab", cut ? "Cut" : "Copied", count, count == 1 ? "" : "s",
		count == 1 ? "it" : "them" ) );
}

// the clipboard after the selected step, picked once there
static void ST_PasteSteps( void ) {
	int at;

	if ( !stNumClip )
		return;
	if ( st.numSteps + stNumClip > ST_MAX_STEPS ) {
		ST_Message( S_COLOR_RED "The story would be too long" );
		return;
	}
	at = ( st.stepList.sel >= 0 && st.stepList.sel < st.numSteps ) ? st.stepList.sel + 1 : st.numSteps;
	memmove( &st.steps[at + stNumClip], &st.steps[at], ( st.numSteps - at ) * sizeof( st.steps[0] ) );
	memcpy( &st.steps[at], stClip, stNumClip * sizeof( st.steps[0] ) );
	st.numSteps += stNumClip;
	if ( ST_RunHere() && st.run.pc >= at )
		st.run.pc += stNumClip;
	ST_ClearMarks();
	for ( int i = 0; i < stNumClip; i++ )
		st.marked[at + i] = 1;
	ST_SelectStep( at + stNumClip - 1 );
	st.anchor = at;
	ST_Changed();
}

static void ST_DuplicateStep( void ) {
	const int at = st.stepList.sel;

	if ( at < 0 || at >= st.numSteps || st.numSteps >= ST_MAX_STEPS )
		return;
	memmove( &st.steps[at + 1], &st.steps[at], ( st.numSteps - at ) * sizeof( st.steps[0] ) );
	st.numSteps++;
	if ( ST_RunHere() && st.run.pc > at )
		st.run.pc++;
	ST_SelectStep( at + 1 );
	ST_Changed();
}

static void ST_MoveStep( int delta ) {
	const int at = st.stepList.sel, to = at + delta;
	stStep_t tmp;

	if ( at < 0 || at >= st.numSteps || to < 0 || to >= st.numSteps )
		return;
	tmp = st.steps[at];
	st.steps[at] = st.steps[to];
	st.steps[to] = tmp;
	{
		const byte mark = st.marked[at];

		st.marked[at] = st.marked[to];
		st.marked[to] = mark;
	}
	if ( ST_RunHere() ) {
		if ( st.run.pc == at )
			st.run.pc = to;
		else if ( st.run.pc == to )
			st.run.pc = at;
	}
	ST_SelectStep( to );
	ST_Changed();
}

static void ST_New( void ) {
	if ( ST_RunHere() )
		st.run.running = qfalse;
	ST_ClearMarks();
	st.numSteps = 0;
	st.name[0] = '\0';
	st.dirty = qfalse;
	memset( &st.stepList, 0, sizeof( st.stepList ) );
	st.stepList.sel = -1;
	st.focus = ST_F_NONE;
}

/*
===============================================================================

PLAYING

===============================================================================
*/

static int ST_CommandGap( void ) {
	const char *info = cl.gameState.stringData + cl.gameState.stringOffsets[CS_SERVERINFO];
	const char *flood = Info_ValueForKey( info, "sv_floodProtect" );
	int value;

	if ( !flood[0] )
		return 1100;	// not told, play safe
	value = atoi( flood );
	if ( value <= 0 )
		return 0;
	return ( value == 1 ? 1000 : value ) + 100;
}

static void ST_Stop( const char *why ) {
	if ( !st.run.running )
		return;
	st.run.running = qfalse;
	st.run.waiting = qfalse;
	if ( why ) {
		ST_Message( why );
		Com_Printf( "Storyteller: %s\n", why );
	}
}

static void ST_StartRun( stRun_t *r, int from ) {
	memset( r, 0, sizeof( *r ) );
	r->running = qtrue;
	r->pc = from;
	r->started = cls.realtime;
	r->rollDegree = -1;
}

static void ST_Run( int from ) {
	if ( cls.state != CA_ACTIVE ) {
		ST_Message( S_COLOR_RED "Join a server first" );
		return;
	}
	if ( from < 0 || from >= st.numSteps ) {
		ST_Message( S_COLOR_YELLOW "Nothing to play: add steps first" );
		return;
	}
	ST_StartRun( &st.run, from );
	st.runTab = stActiveTab;
	ST_Message( from ? va( S_COLOR_GREEN "Playing from step %i", from + 1 ) : S_COLOR_GREEN "Playing" );
}

static qboolean ST_AnyWaiting( void ) {
	if ( st.run.running && st.run.waiting )
		return qtrue;
	for ( int i = 0; i < stNumArmed; i++ ) {
		if ( stArmed[i].run.running && stArmed[i].run.waiting )
			return qtrue;
	}
	return qfalse;
}

// every story at a "wait for me" goes on
static void ST_Continue( void ) {
	if ( st.run.running && st.run.waiting )
		st.run.goOn = qtrue;
	for ( int i = 0; i < stNumArmed; i++ ) {
		if ( stArmed[i].run.running && stArmed[i].run.waiting )
			stArmed[i].run.goOn = qtrue;
	}
}

// a frame of a story playing; qtrue when it got to its end. An armed one is named in the console
static void ST_PlayStory( const char *name, const char *prefix );

static qboolean ST_Play( stRun_t *r, stStep_t *steps, int numSteps, const char *armed ) {
	const stByScope byScope( r->by );
	char prefix[MAX_QPATH + 32];
	const char *cmd, *error;
	qboolean local;
	stStep_t *s;
	int jumps = 0;

	if ( armed )
		Com_sprintf( prefix, sizeof( prefix ), "Storyteller (%s): ", armed );
	else
		Q_strncpyz( prefix, "Storyteller: ", sizeof( prefix ) );

	while ( r->running ) {
		// a shot plays out, though what goes with it still goes
		if ( cls.realtime < r->shotUntil && !r->extraDue )
			return qfalse;
		if ( r->pc >= numSteps )
			return qtrue;
		s = &steps[r->pc];
		if ( !s->enabled ) {
			r->pc++;
			continue;
		}
		if ( ST_IsCondition( s->action ) && !ST_UnderWhen( steps, r->pc ) ) {
			Com_Printf( S_COLOR_YELLOW "%sstep %i: an If, Else or End if goes under a When step; the story stops here\n", prefix, r->pc + 1 );
			r->pc = numSteps;
			return qtrue;
		}

		// a typewriter: a letter at a time, its sound first, then the text a letter longer
		if ( ST_Typewriter( s ) ) {
			int total;

			ST_StepCommand( s, &local, &error );
			if ( error ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: %s\n", prefix, r->pc + 1, error );
				r->pc++;
				continue;
			}
			if ( cls.realtime < r->typeNext || cls.realtime < st.nextSend || cls.realtime - CL_LastCommandTime() < ST_CommandGap() )
				return qfalse;
			ST_TypedText( s->values[2], 0, &total );
			if ( s->values[7][0] && !r->typeSounded && total ) {
				// heard by whoever the message is for, not everyone (C1B3R report #38)
				const char *who = ST_Target( s->values[0], "all", &error );

				CL_AddReliableCommand( va( "rpsound once %s %s", s->values[7], who && who[0] ? who : "all" ), qfalse );
				r->sent++;
				r->typeSounded = qtrue;
				st.nextSend = cls.realtime + ST_CommandGap();
				return qfalse;
			}
			cmd = ST_CenterCommand( s, ST_TypedText( s->values[2], ++r->typed, &total ) );
			if ( r->typed == 1 )
				Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "typing %s\n", prefix, s->values[2] );
			CL_AddReliableCommand( cmd, qfalse );
			r->sent++;
			st.nextSend = cls.realtime + ST_CommandGap();
			r->typeSounded = qfalse;
			r->typeNext = cls.realtime + Q_max( 0, ST_Round( ST_Number( s, 6 ) ) );
			if ( r->typed >= total ) {
				r->typed = 0;
				r->typeNext = 0;
				r->pc++;
			}
			return qfalse;
		}

		switch ( s->action ) {
		case ST_A_WAIT:
			if ( !r->stepStart )
				r->stepStart = cls.realtime;
			if ( cls.realtime - r->stepStart < (int)( ST_Number( s, 0 ) * 1000.0f ) )
				return qfalse;
			r->stepStart = 0;
			r->pc++;
			continue;

		case ST_A_PAUSE:
			r->waiting = qtrue;
			if ( !r->goOn )
				return qfalse;
			r->waiting = r->goOn = qfalse;
			r->pc++;
			continue;

		case ST_A_TRIGGER:
			ST_StepCommand( s, &local, &error );
			if ( error ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: %s\n", prefix, r->pc + 1, error );
				r->pc++;
				continue;
			}
			if ( !ST_TriggerFired( r, s ) )
				return qfalse;
			// what set it off, for a Set a variable or a Switch: the word said, the roll's total
			if ( ST_TriggerChat( s ) )
				Q_strncpyz( r->word, stMatchedWord, sizeof( r->word ) );
			if ( ST_TriggerRoll( s ) )
				r->rollTotal = stMatchedTotal;
			Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i set off%s%s\n", prefix, r->pc + 1, r->by[0] ? " by " : "", r->by );
			r->watching = qfalse;
			r->numInside = 0;
			r->pc++;
			continue;

		case ST_A_IF: {
			// it and the And and Or steps right under it: OR of AND groups, (A and B) or C
			qboolean result = qfalse, group = qtrue;
			int last = r->pc;

			for ( int i = r->pc; i < numSteps; i++ ) {
				const stStep_t *c = &steps[i];
				qboolean yes;

				if ( i != r->pc ) {
					if ( !c->enabled )
						continue;
					if ( c->action != ST_A_AND && c->action != ST_A_OR )
						break;
				}
				error = NULL;
				ST_StepCommand( c, &local, &error );
				if ( error )
					Com_Printf( S_COLOR_YELLOW "%sstep %i taken as false: %s\n", prefix, i + 1, error );
				yes = (qboolean)( !error && ST_IfTrue( r, c ) );
				Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: %s, %s\n", prefix, i + 1, ST_IfSummary( c ), yes ? "yes" : "no" );
				if ( c->action == ST_A_OR ) {
					result = (qboolean)( result || group );
					group = yes;
				} else {
					group = (qboolean)( group && yes );
				}
				last = i;
			}
			result = (qboolean)( result || group );
			if ( last != r->pc )
				Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "steps %i-%i: %s\n", prefix, r->pc + 1, last + 1, result ? "yes" : "no" );
			r->pc = result ? last + 1 : ST_SkipBranch( steps, numSteps, r->pc, qtrue );
			continue;
		}

		case ST_A_AND:
		case ST_A_OR:
			// not right under an If: nothing to add to
			Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: an %s goes right under an If, And or Or\n", prefix, r->pc + 1, ST_Def( s )->name );
			r->pc++;
			continue;

		case ST_A_SWITCH: {
			const qboolean who = (qboolean)!Q_stricmp( s->values[0], "who set it off" );
			const char *value = !Q_stricmp( s->values[0], "a variable" ) ? ST_VarGet( s->values[1] ) : who ? r->by : ST_RunValue( r, s->values[0] );
			int caseRow;

			char on[MAX_STRING_CHARS];
			const int at = r->pc;

			Q_strncpyz( on, ST_StepSummary( s ), sizeof( on ) );		// its own buffer: the case's summary takes the shared one
			r->pc = ST_SwitchTo( steps, numSteps, r->pc, value, who, &caseRow );
			Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: %s, \"%s\": %s\n", prefix, at + 1, on, value,
				caseRow < 0 ? "no case for it" : steps[caseRow].action == ST_A_DEFAULT ? va( "the Default (step %i)", caseRow + 1 )
				: va( "%s (step %i)", ST_StepSummary( &steps[caseRow] ), caseRow + 1 ) );
			continue;
		}

		case ST_A_CASE:
		case ST_A_DEFAULT:
			// the case played: past its End switch
			r->pc = ST_SwitchEnd( steps, numSteps, r->pc );
			continue;

		case ST_A_ENDSWITCH:
			r->pc++;
			continue;

		case ST_A_SETVAR: {
			const char *name = s->values[8], *from = s->values[0];
			char value[ST_VAR_VALUE];

			ST_StepCommand( s, &local, &error );
			if ( error ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: %s\n", prefix, r->pc + 1, error );
				r->pc++;
				continue;
			}
			if ( !Q_stricmp( from, "nothing (clear it)" ) ) {
				ST_VarSet( name, NULL );
				Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: %s cleared\n", prefix, r->pc + 1, name );
				r->pc++;
				continue;
			}
			if ( !Q_stricmp( from, "a value" ) ) {
				Q_strncpyz( value, s->values[9], sizeof( value ) );
			} else if ( !Q_stricmp( from, "plus" ) || !Q_stricmp( from, "minus" ) ) {
				const char *have = ST_VarGet( name );
				const double now = ST_ReadsAsNumber( have ) ? atof( have ) : 0.0, by = atof( s->values[9] );

				Q_strncpyz( value, ST_NumberText( !Q_stricmp( from, "plus" ) ? now + by : now - by ), sizeof( value ) );
			} else if ( !Q_stricmpn( from, "how many", 8 ) ) {
				stStep_t area = *s;

				area.action = ST_A_IF;
				Q_strncpyz( area.values[0], !Q_stricmp( from, "how many in a world zone" ) ? "world zone" : "map trigger", sizeof( area.values[0] ) );
				Q_strncpyz( value, va( "%i", ST_CountIn( &area ) ), sizeof( value ) );
			} else {
				Q_strncpyz( value, ST_RunValue( r, from ), sizeof( value ) );
			}
			ST_VarSet( name, value );
			Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: %s = %s\n", prefix, r->pc + 1, name, value[0] ? value : "(empty)" );
			r->pc++;
			continue;
		}

		case ST_A_PLAYSTORY:
			ST_PlayStory( s->values[0], prefix );
			r->pc++;
			continue;

		case ST_A_ASKROLL: {
			const char *why = NULL;
			int id;

			ST_StepCommand( s, &local, &error );
			if ( error ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: %s\n", prefix, r->pc + 1, error );
				r->rollDegree = -1;
				r->pc++;
				continue;
			}
			// asked once: whoever set it off, or the player named
			if ( !r->askToken ) {
				const int client = ST_PlayerNamed( !Q_stricmp( s->values[3], "named" ) ? s->values[4] : r->by );

				if ( client < 0 ) {
					Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: %s isn't a player on the server\n", prefix, r->pc + 1,
						!Q_stricmp( s->values[3], "named" ) ? s->values[4] : r->by[0] ? r->by : "nobody set it off, so who" );
					r->rollDegree = -1;
					r->pc++;
					continue;
				}
				r->askToken = CL_Dice_Ask( s->values[0], client, s->values[1], s->values[2], s->values[6] );
				if ( !r->askToken ) {
					Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: not connected to C1B3R\n", prefix, r->pc + 1 );
					r->rollDegree = -1;
					r->pc++;
					continue;
				}
				r->rollDegree = -1;
				r->stepStart = cls.realtime;
				r->chatFrom = cls.realtime;
				Q_strncpyz( r->by, ST_PlayerName( client ), sizeof( r->by ) );
				Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: asked %s" S_COLOR_WHITE " to roll %s\n", prefix, r->pc + 1, r->by, s->values[1] );
				return qfalse;
			}
			id = CL_Dice_AskState( r->askToken, &why );
			if ( id < 0 ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i: the roll couldn't be asked for: %s\n", prefix, r->pc + 1, why );
			} else if ( id > 0 && ST_RolledSince( s, r->chatFrom, NULL, id, r->by, sizeof( r->by ), &r->rollDegree ) ) {
				r->rollTotal = stMatchedTotal;
				Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: %s" S_COLOR_WHITE " rolled, %s\n", prefix, r->pc + 1, r->by, ST_RollResult( s ) );
			} else if ( ST_Number( s, 5 ) > 0 && cls.realtime - r->stepStart > (int)( ST_Number( s, 5 ) * 1000.0f ) ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i: no roll came; it goes on\n", prefix, r->pc + 1 );
			} else {
				return qfalse;
			}
			r->askToken = 0;
			r->stepStart = 0;
			r->pc++;
			continue;
		}

		case ST_A_ELSE:
			// the If's steps played: the Else's don't
			r->pc = ST_SkipBranch( steps, numSteps, r->pc, qfalse );
			continue;

		case ST_A_ENDIF:
		case ST_A_MARK:
			r->pc++;
			continue;

		case ST_A_GOBACK: {
			const int to = ST_GoBackTo( steps, numSteps, r->pc );

			if ( to < 0 ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i: %s to go back to; it goes on\n", prefix, r->pc + 1,
					!Q_stricmp( s->values[0], "a mark" ) ? va( "no Mark %s", s->values[1] ) : "no When before it" );
				r->pc++;
				continue;
			}
			// round and round with nothing to wait on: the rest of it next frame
			if ( ++jumps > ST_MAX_JUMPS )
				return qfalse;
			Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "step %i: back to step %i\n", prefix, r->pc + 1, to + 1 );
			// a When there waits again for someone new, and what's said or used counts from now
			r->pc = to;
			r->watching = qfalse;
			r->numInside = 0;
			r->stepStart = 0;
			r->by[0] = '\0';
			r->started = cls.realtime;
			r->rollDegree = -1;
			r->rollTotal = 0;
			r->word[0] = '\0';
			r->askToken = 0;
			continue;
		}

		default:
			// the server's flood protection: any command this client sent counts, an NPC
			// walk's or an impersonation's too
			if ( cls.realtime < st.nextSend || cls.realtime - CL_LastCommandTime() < ST_CommandGap() )
				return qfalse;
			if ( r->extraDue ) {
				r->extraDue = qfalse;
				cmd = ST_StepExtra( s, &local );
				if ( cmd ) {
					Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "%s\n", prefix, cmd );
					if ( local ) {
						Cbuf_AddText( cmd );
						Cbuf_AddText( "\n" );
					} else {
						CL_AddReliableCommand( cmd, qfalse );
					}
					r->sent++;
					st.nextSend = cls.realtime + ST_CommandGap();
				}
				r->pc++;
				return qfalse;
			}
			cmd = ST_StepCommand( s, &local, &error );
			if ( !cmd ) {
				Com_Printf( S_COLOR_YELLOW "%sstep %i skipped: %s\n", prefix, r->pc + 1, error ? error : "nothing to send" );
				r->pc++;
				continue;
			}
			Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "%s\n", prefix, cmd );
			if ( local ) {
				Cbuf_AddText( cmd );
				Cbuf_AddText( "\n" );
			} else {
				CL_AddReliableCommand( cmd, qfalse );
			}
			r->sent++;
			// a console command may well send one too
			st.nextSend = cls.realtime + ST_CommandGap();
			// a cinematic goes out and plays out
			if ( s->action == ST_A_CINEMATIC && Q_stricmp( s->values[1], "no" ) ) {
				const int ms = CL_Cinematic_PlayMs( s->values[0] );

				if ( ms > 0 )
					r->shotUntil = cls.realtime + ms;
			}
			if ( s->action == ST_A_CAM_SHOT ) {
				char hook[MAX_STRING_CHARS];
				int ms;

				// the NPCs walking in it set off, each when the shot says
				CL_RpCinematic_ShotWalks( s->values[0], qfalse );
				if ( Q_stricmp( s->values[1], "no" ) && CL_RpCinematic_ShotHook( s->values[0], hook, sizeof( hook ), &ms ) )
					r->shotUntil = cls.realtime + ms;
			}
			if ( ST_StepExtra( s, &local ) )
				r->extraDue = qtrue;
			else
				r->pc++;
			return qfalse;
		}
	}
	return qfalse;
}

// what keeps a story from being armed, NULL if nothing
static const char *ST_ArmProblem( const stStep_t *steps, int numSteps ) {
	const char *error;
	qboolean local;

	for ( int i = 0; i < numSteps; i++ ) {
		if ( !steps[i].enabled )
			continue;
		if ( steps[i].action != ST_A_TRIGGER )
			return "its first step has to be \"When someone comes\"";
		ST_StepCommand( &steps[i], &local, &error );
		return error;
	}
	return "it has no steps";
}

static void ST_Disarm( int index ) {
	Z_Free( stArmed[index].steps );
	stNumArmed--;
	memmove( &stArmed[index], &stArmed[index + 1], ( stNumArmed - index ) * sizeof( stArmed[0] ) );
}

static int ST_FindArmed( const char *name ) {
	for ( int i = 0; i < stNumArmed; i++ ) {
		if ( !Q_stricmp( stArmed[i].name, name ) )
			return i;
	}
	return -1;
}

// "once", "every time" or "3 times"
static const char *ST_ArmedHow( int limit ) {
	static char out[32];

	if ( !limit )
		return "every time";
	if ( limit == 1 )
		return "once";
	Com_sprintf( out, sizeof( out ), "%i times", limit );
	return out;
}

// an armed one, its plays and how many there were
static const char *ST_ArmedState( const stArmed_t *a ) {
	static char out[64];

	if ( a->limit > 1 )
		Com_sprintf( out, sizeof( out ), "%s, %i left", ST_ArmedHow( a->limit ), a->limit - a->times );
	else
		Com_sprintf( out, sizeof( out ), "%s, set off %i time%s", ST_ArmedHow( a->limit ), a->times, a->times == 1 ? "" : "s" );
	return out;
}

// a copy of the story waits for its first step, to play limit times (0 every time); one by that
// name already armed is replaced
static qboolean ST_Arm( const char *name, const stStep_t *steps, int numSteps, int limit, qboolean anyStart ) {
	const char *why = anyStart ? ( numSteps > 0 ? NULL : "it has no steps" ) : ST_ArmProblem( steps, numSteps );
	int i = ST_FindArmed( name );
	stArmed_t *a;

	if ( cls.state != CA_ACTIVE )
		why = "join a server first";
	if ( why ) {
		ST_Message( va( S_COLOR_YELLOW "Can't arm %s: %s", name, why ) );
		Com_Printf( S_COLOR_YELLOW "Storyteller: can't arm %s: %s\n", name, why );
		return qfalse;
	}
	if ( i >= 0 ) {
		Z_Free( stArmed[i].steps );
	} else {
		if ( stNumArmed >= ST_MAX_ARMED ) {
			ST_Message( va( S_COLOR_YELLOW "%i stories are armed already: disarm one first", ST_MAX_ARMED ) );
			Com_Printf( S_COLOR_YELLOW "Storyteller: %i stories are armed already\n", ST_MAX_ARMED );
			return qfalse;
		}
		i = stNumArmed++;
	}
	a = &stArmed[i];
	memset( a, 0, sizeof( *a ) );
	Q_strncpyz( a->name, name, sizeof( a->name ) );
	Q_strncpyz( a->map, cl.mapname, sizeof( a->map ) );
	a->steps = (stStep_t *)Z_Malloc( numSteps * sizeof( stStep_t ), TAG_GENERAL, qfalse );
	memcpy( a->steps, steps, numSteps * sizeof( stStep_t ) );
	a->numSteps = numSteps;
	a->limit = limit;
	ST_StartRun( &a->run, 0 );
	ST_Message( va( S_COLOR_GREEN "Armed %s: it plays %s", name, !limit ? "every time it's set off" : limit == 1 ? "the next time it's set off"
		: va( "the next %i times it's set off", limit ) ) );
	Com_Printf( S_COLOR_GREEN "Storyteller: " S_COLOR_WHITE "armed %s (%s)\n", name, ST_ArmedHow( limit ) );
	return qtrue;
}

static qboolean ST_AtTrigger( const stRun_t *r, const stStep_t *steps, int numSteps ) {
	return (qboolean)( r->pc < numSteps && steps[r->pc].action == ST_A_TRIGGER && cls.realtime >= r->shotUntil );
}

static void ST_RunArmed( void ) {
	for ( int i = 0; i < stNumArmed; i++ ) {
		stArmed_t *a = &stArmed[i];

		// the triggers are the map's
		if ( Q_stricmp( a->map, cl.mapname ) ) {
			Com_Printf( S_COLOR_YELLOW "Storyteller: %s disarmed: the map changed\n", a->name );
			ST_Disarm( i-- );
			continue;
		}
		if ( !a->run.running )
			ST_StartRun( &a->run, 0 );
		if ( !ST_Play( &a->run, a->steps, a->numSteps, a->name ) )
			continue;
		a->times++;
		if ( !a->limit ) {
			Com_Printf( S_COLOR_GREEN "Storyteller (%s): " S_COLOR_WHITE "played, armed again\n", a->name );
			ST_StartRun( &a->run, 0 );
		} else if ( a->times < a->limit ) {
			Com_Printf( S_COLOR_GREEN "Storyteller (%s): " S_COLOR_WHITE "played %i of %i times, armed again\n", a->name, a->times, a->limit );
			ST_StartRun( &a->run, 0 );
		} else {
			Com_Printf( S_COLOR_GREEN "Storyteller (%s): " S_COLOR_WHITE "played, disarmed\n", a->name );
			ST_Disarm( i-- );
		}
	}
}

// every frame in game, open or not
static void ST_RunFrame( void ) {
	int runNum;
	stStep_t *runSteps = ST_RunSteps( &runNum );

	if ( st.run.running && ST_Play( &st.run, runSteps, runNum, NULL ) )
		ST_Stop( va( S_COLOR_GREEN "The story is over (%i command%s sent)", st.run.sent, st.run.sent == 1 ? "" : "s" ) );
	ST_RunArmed();
}

/*
===============================================================================

FILES

===============================================================================
*/

static qboolean ST_NameChar( int ch ) {
	return (qboolean)( isalnum( ch ) || ch == '_' || ch == '-' );
}

static const char *ST_StoryPath( const char *name ) {
	return va( "%s/%s%s", ST_SAVE_DIR, name, ST_SAVE_EXT );
}

static void ST_WriteLine( fileHandle_t f, const char *text ) {
	FS_Write( text, strlen( text ), f );
}

static qboolean ST_Save( const char *name ) {
	fileHandle_t f;

	if ( !name[0] )
		return qfalse;
	f = FS_FOpenFileWrite( ST_StoryPath( name ) );
	if ( !f ) {
		ST_Message( va( S_COLOR_RED "Couldn't write %s", ST_StoryPath( name ) ) );
		return qfalse;
	}
	ST_WriteLine( f, "// Storyteller story: action, 1 if it runs, then its settings\n" );
	for ( int i = 0; i < st.numSteps; i++ ) {
		const stStep_t *s = &st.steps[i];
		const stActionDef_t *def = ST_Def( s );

		ST_WriteLine( f, va( "%s %i", def->key, s->enabled ? 1 : 0 ) );
		for ( int j = 0; j < def->numFields; j++ )
			ST_WriteLine( f, va( " \"%s\"", s->values[j] ) );
		ST_WriteLine( f, "\n" );
	}
	FS_FCloseFile( f );
	Q_strncpyz( st.name, name, sizeof( st.name ) );
	st.dirty = qfalse;
	ST_Message( va( S_COLOR_GREEN "Saved %s (%i step%s)", name, st.numSteps, st.numSteps == 1 ? "" : "s" ) );
	return qtrue;
}

// splits a line into words, "quoted" ones whole; the line is cut up in place
static int ST_SplitLine( char *line, char **argv, int max ) {
	int argc = 0;

	while ( *line && argc < max ) {
		while ( *line == ' ' || *line == '\t' )
			line++;
		if ( !*line )
			break;
		if ( *line == '"' ) {
			argv[argc++] = ++line;
			while ( *line && *line != '"' )
				line++;
		} else {
			argv[argc++] = line;
			while ( *line && *line != ' ' && *line != '\t' )
				line++;
		}
		if ( *line )
			*line++ = '\0';
	}
	return argc;
}

// a saved story's steps; how many, -1 if there is none
static int ST_ReadStory( const char *name, stStep_t *steps, int max, int *skipped ) {
	char *buf, *line, *next, *argv[ST_MAX_FIELDS + 2];
	int len, argc, count = 0;
	stStep_t *s;

	*skipped = 0;
	len = FS_ReadFile( ST_StoryPath( name ), (void **)&buf );
	if ( len < 0 || !buf )
		return -1;

	for ( line = buf; line && *line; line = next ) {
		next = strchr( line, '\n' );
		if ( next )
			*next++ = '\0';
		len = strlen( line );
		if ( len && line[len - 1] == '\r' )
			line[len - 1] = '\0';
		if ( !line[0] || ( line[0] == '/' && line[1] == '/' ) )
			continue;

		argc = ST_SplitLine( line, argv, ARRAY_LEN( argv ) );
		if ( argc < 2 )
			continue;
		int action = -1;
		for ( int i = 0; i < ST_NUM_ACTIONS; i++ ) {
			if ( !Q_stricmp( argv[0], stActions[i].key ) )
				action = i;
		}
		if ( action < 0 || count >= max ) {
			( *skipped )++;
			continue;
		}
		s = &steps[count++];
		memset( s, 0, sizeof( *s ) );
		s->action = (stAction_t)action;
		s->enabled = (qboolean)( atoi( argv[1] ) != 0 );
		ST_SetDefaults( s );
		for ( int i = 2; i < argc && i - 2 < ST_Def( s )->numFields; i++ )
			Q_strncpyz( s->values[i - 2], argv[i], ST_VALUE_LEN );
		// as older stories have it
		if ( s->action == ST_A_TRIGGER && !Q_stricmp( s->values[0], "door or button" ) )
			Q_strncpyz( s->values[0], "door", ST_VALUE_LEN );
	}
	FS_FreeFile( buf );
	return count;
}

static qboolean ST_Load( const char *name ) {
	int skipped;

	if ( FS_ReadFile( ST_StoryPath( name ), NULL ) < 0 ) {
		ST_Message( va( S_COLOR_RED "No story called %s", name ) );
		return qfalse;
	}
	ST_New();
	st.numSteps = Q_max( 0, ST_ReadStory( name, st.steps, ST_MAX_STEPS, &skipped ) );

	Q_strncpyz( st.name, name, sizeof( st.name ) );
	st.dirty = qfalse;
	st.stepList.sel = st.numSteps ? 0 : -1;
	if ( skipped )
		ST_Message( va( S_COLOR_YELLOW "Loaded %s; %i line%s not understood", name, skipped, skipped == 1 ? "" : "s" ) );
	else
		ST_Message( va( S_COLOR_GREEN "Loaded %s (%i step%s)", name, st.numSteps, st.numSteps == 1 ? "" : "s" ) );
	return qtrue;
}

static void ST_StoreTab( void );

// every story open, in its tab, armed: those starting with a When; how many
static int ST_ArmAllTabs( int limit ) {
	int armed = 0, skipped = 0;

	ST_StoreTab();
	for ( int i = 0; i < stNumTabs; i++ ) {
		const stTab_t *t = &stTabs[i];
		const char *name = t->name[0] ? t->name : va( "unsaved story %i", i + 1 );

		if ( !t->steps || !t->numSteps || ST_ArmProblem( t->steps, t->numSteps ) ) {
			skipped++;
			continue;
		}
		if ( ST_Arm( name, t->steps, t->numSteps, limit, qfalse ) )
			armed++;
	}
	ST_Message( va( "%s%i stor%s armed%s", armed ? S_COLOR_GREEN : S_COLOR_YELLOW, armed, armed == 1 ? "y" : "ies",
		skipped ? va( "; %i not (they don't start with a When)", skipped ) : "" ) );
	Com_Printf( "Storyteller: armed %i open stor%s%s\n", armed, armed == 1 ? "y" : "ies",
		skipped ? va( ", %i not: they don't start with a When", skipped ) : "" );
	return armed;
}

// a saved story armed, by the console
static void ST_ArmSaved( const char *name, int limit ) {
	stStep_t *steps = (stStep_t *)Z_Malloc( ST_MAX_STEPS * sizeof( stStep_t ), TAG_GENERAL, qfalse );
	int skipped;
	const int count = ST_ReadStory( name, steps, ST_MAX_STEPS, &skipped );

	if ( count < 0 )
		Com_Printf( "Storyteller: no story called %s\n", name );
	else
		ST_Arm( name, steps, count, limit, qfalse );
	Z_Free( steps );
}

// a Play story step's: the saved story played once alongside, as an armed one of its own (so one
// armed by that name stays), whatever its first step
static void ST_PlayStory( const char *name, const char *prefix ) {
	stStep_t *steps;
	int skipped, count;

	if ( !name[0] )
		return;
	steps = (stStep_t *)Z_Malloc( ST_MAX_STEPS * sizeof( stStep_t ), TAG_GENERAL, qfalse );
	count = ST_ReadStory( name, steps, ST_MAX_STEPS, &skipped );
	if ( count < 0 )
		Com_Printf( S_COLOR_YELLOW "%sno story called %s to play\n", prefix, name );
	else if ( ST_FindArmed( va( "%s (played)", name ) ) >= 0 )	// it may be the one playing this step
		Com_Printf( S_COLOR_YELLOW "%s%s is playing already\n", prefix, name );
	else if ( ST_Arm( va( "%s (played)", name ), steps, count, 1, qtrue ) )
		Com_Printf( S_COLOR_GREEN "%s" S_COLOR_WHITE "playing %s alongside\n", prefix, name );
	Z_Free( steps );
}
static int QDECL ST_CompareNames( const void *a, const void *b ) {
	return Q_stricmp( (const char *)a, (const char *)b );
}

/*
===============================================================================

TABS

===============================================================================
*/

// the story shown, kept in its tab
static void ST_StoreTab( void ) {
	stTab_t *t = &stTabs[stActiveTab];

	if ( !t->steps )
		t->steps = (stStep_t *)Z_Malloc( ST_MAX_STEPS * sizeof( stStep_t ), TAG_GENERAL, qfalse );
	memcpy( t->steps, st.steps, st.numSteps * sizeof( stStep_t ) );
	t->numSteps = st.numSteps;
	Q_strncpyz( t->name, st.name, sizeof( t->name ) );
	t->dirty = st.dirty;
	t->stepList = st.stepList;
	memcpy( t->marked, st.marked, sizeof( t->marked ) );
}

// a tab's story shown, the one shown before not kept
static void ST_FetchTab( int index ) {
	stTab_t *t = &stTabs[index];

	stActiveTab = index;
	st.numSteps = t->steps ? t->numSteps : 0;
	if ( st.numSteps )
		memcpy( st.steps, t->steps, st.numSteps * sizeof( stStep_t ) );
	Q_strncpyz( st.name, t->name, sizeof( st.name ) );
	st.dirty = t->dirty;
	st.stepList = t->stepList;
	memcpy( st.marked, t->marked, sizeof( st.marked ) );
	st.anchor = Q_max( 0, st.stepList.sel );
	st.focus = ST_F_NONE;
	st.confirmClose = 0;
}

static void ST_ShowTab( int index ) {
	if ( index == stActiveTab || index < 0 || index >= stNumTabs )
		return;
	ST_StoreTab();
	ST_FetchTab( index );
}

// a new, empty tab, shown; qfalse if there's no room for one
static qboolean ST_NewTab( void ) {
	if ( stNumTabs >= ST_MAX_TABS ) {
		ST_Message( va( S_COLOR_YELLOW "At most %i stories open at once: close one first", ST_MAX_TABS ) );
		return qfalse;
	}
	ST_StoreTab();
	memset( &stTabs[stNumTabs], 0, sizeof( stTabs[0] ) );
	stTabs[stNumTabs].stepList.sel = -1;
	ST_FetchTab( stNumTabs++ );
	return qtrue;
}

// the tab shown closed, its story with it; the one playing in it stops
static void ST_CloseTab( void ) {
	const int index = stActiveTab;

	if ( ST_RunHere() )
		ST_Stop( S_COLOR_YELLOW "Stopped: its tab was closed" );
	if ( stNumTabs == 1 ) {
		ST_New();
		return;
	}
	if ( stTabs[index].steps )
		Z_Free( stTabs[index].steps );
	stNumTabs--;
	memmove( &stTabs[index], &stTabs[index + 1], ( stNumTabs - index ) * sizeof( stTabs[0] ) );
	memset( &stTabs[stNumTabs], 0, sizeof( stTabs[0] ) );
	if ( st.runTab > index )
		st.runTab--;
	ST_FetchTab( index < stNumTabs ? index : stNumTabs - 1 );
}

static void ST_RefreshStories( void ) {
	char list[16384], *name;
	int count;

	st.numStories = 0;
	count = FS_GetFileList( ST_SAVE_DIR, ST_SAVE_EXT, list, sizeof( list ) );
	name = list;
	for ( int i = 0; i < count && st.numStories < ST_MAX_STORIES; i++ ) {
		const int len = strlen( name );
		char *ext;

		Q_strncpyz( st.stories[st.numStories], name, MAX_QPATH );
		ext = strstr( st.stories[st.numStories], ST_SAVE_EXT );
		if ( ext )
			*ext = '\0';
		if ( st.stories[st.numStories][0] )
			st.numStories++;
		name += len + 1;
	}
	qsort( st.stories, st.numStories, sizeof( st.stories[0] ), ST_CompareNames );
}

static void ST_OpenSave( void ) {
	st.popup = ST_POPUP_SAVE;
	Q_strncpyz( st.saveName, st.name, sizeof( st.saveName ) );
	st.focus = ST_F_SAVE_NAME;
}

// a saved story opened from the list: in a tab of its own, unless the one shown is empty,
// or the story is open already
static qboolean ST_LoadInTab( const char *name ) {
	if ( FS_ReadFile( ST_StoryPath( name ), NULL ) < 0 ) {
		ST_Message( va( S_COLOR_RED "No story called %s", name ) );
		return qfalse;
	}
	ST_StoreTab();
	for ( int i = 0; i < stNumTabs; i++ ) {
		if ( !Q_stricmp( stTabs[i].name, name ) ) {
			ST_ShowTab( i );
			ST_Message( va( "%s is open in tab %i", name, i + 1 ) );
			return qtrue;
		}
	}
	if ( ( st.numSteps || st.name[0] || st.dirty ) && !ST_NewTab() )
		return qfalse;
	return ST_Load( name );
}

static void ST_OpenLoad( void ) {
	ST_RefreshStories();
	st.popup = ST_POPUP_LOAD;
	memset( &st.storyList, 0, sizeof( st.storyList ) );
	st.storyList.lastClickRow = -1;
	st.focus = ST_F_NONE;
}

static void ST_DoSave( void ) {
	if ( !st.saveName[0] ) {
		ST_Message( S_COLOR_YELLOW "Type a name" );
		return;
	}
	if ( ST_Save( st.saveName ) ) {
		st.popup = ST_POPUP_NONE;
		st.focus = ST_F_NONE;
	}
}

/*
===============================================================================

OPEN / CLOSE

===============================================================================
*/

// a "when" of each kind in the list, those of the world editor or the others
static void ST_AddWhenRows( qboolean world ) {
	for ( int k = 0; k < (int)ARRAY_LEN( stWhenKinds ); k++ ) {
		if ( stWhenKinds[k].old || stWhenKinds[k].world != world )
			continue;
		st.actionRows[st.numActionRows].header = NULL;
		st.actionRows[st.numActionRows].action = ST_A_TRIGGER;
		st.actionRows[st.numActionRows].kind = k;
		st.numActionRows++;
	}
}

// World triggers: the "when"s on what the world editor builds, after the category of the others
static void ST_AddWorldTriggerRows( void ) {
	st.actionRows[st.numActionRows].header = "World triggers";
	st.numActionRows++;
	ST_AddWhenRows( qtrue );
}

static void ST_BuildActionRows( void ) {
	const char *category = NULL;
	qboolean world = qfalse;

	st.numActionRows = 0;
	for ( int i = 0; i < ST_NUM_ACTIONS; i++ ) {
		if ( ST_OldAction( i ) )
			continue;
		if ( !category || Q_stricmp( category, stActions[i].category ) ) {
			if ( world ) {
				ST_AddWorldTriggerRows();
				world = qfalse;
			}
			category = stActions[i].category;
			st.actionRows[st.numActionRows].header = category;
			st.numActionRows++;
		}
		if ( i == ST_A_TRIGGER ) {
			ST_AddWhenRows( qfalse );
			world = qtrue;
			continue;
		}
		st.actionRows[st.numActionRows].header = NULL;
		st.actionRows[st.numActionRows].action = (stAction_t)i;
		st.actionRows[st.numActionRows].kind = -1;
		st.numActionRows++;
	}
	if ( world )
		ST_AddWorldTriggerRows();
}

static qboolean ST_Open( void ) {
	if ( cls.state != CA_ACTIVE || !cls.cgameStarted ) {
		Com_Printf( "Storyteller: join a server first\n" );
		return qfalse;
	}
	// for RPMod's admins: whoever else can't run what it makes
	if ( !CL_RpAdmin_Allow( "Storyteller", "storyteller" ) )
		return qfalse;
	CL_ModelManager_Close();
	CL_NpcManager_Close();
	CL_ShaderManager_Close();
	CL_EffectManager_Close();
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
	CL_MapEditor_Close();

	st.font = re->RegisterFont( "arialnb" );
	if ( !st.font )
		st.font = cls.menuFont;
	if ( !st.numActionRows ) {
		ST_BuildActionRows();
		st.actionList.sel = 1;
		st.actionList.lastClickRow = -1;
	}

	st.open = qtrue;
	st.popup = ST_POPUP_NONE;
	st.focus = ST_F_NONE;
	st.cursorX = SCREEN_WIDTH * 0.5f;
	st.cursorY = SCREEN_HEIGHT * 0.5f;
	st.click = qfalse;
	st.wheel = 0;
	Key_SetCatcher( Key_GetCatcher() | KEYCATCH_STORYTELLER );
	return qtrue;
}

void CL_Storyteller_Close( void ) {
	if ( !st.open )
		return;
	WG_PopupClose();
	st.open = qfalse;
	st.popup = ST_POPUP_NONE;
	st.focus = ST_F_NONE;
	Key_SetCatcher( Key_GetCatcher() & ~KEYCATCH_STORYTELLER );
}

void CL_Storyteller_Open( void ) {
	if ( !st.open )
		ST_Open();
}

// the cinematic manager saved what it was opened on: the step takes the name it went under; an
// old Camera shot step plays it as a cinematic from now on, waiting for it or not as it did
void CL_Storyteller_ShotSaved( const char *name ) {
	stStep_t *s = ST_SelectedStep();

	if ( !s || ( s->action != ST_A_CINEMATIC && s->action != ST_A_CAM_SHOT ) )
		return;
	if ( s->action == ST_A_CAM_SHOT ) {
		s->action = ST_A_CINEMATIC;
		ST_Changed();
	}
	if ( Q_stricmp( s->values[0], name ) ) {
		Q_strncpyz( s->values[0], name, ST_VALUE_LEN );
		ST_Changed();
	}
}


/*
===============================================================================

Chat heard, for "someone says"

===============================================================================
*/

#define ST_MAX_CHAT		64

static struct {
	int		time;					// cls.realtime it came
	char	name[MAX_QPATH];		// without colours
	char	text[MAX_STRING_CHARS / 2];
	int		team;					// theirs when they said it, -1 not known
} stChat[ST_MAX_CHAT];
static int stChatNext;

static qboolean ST_FarMessage( const char *text );

// a chat command from the server, before a language turns it into gibberish: kept a while.
// "chat" "name\x19: message", "lchat" "name" "location" "colour" "message". qtrue for one of
// the hidden ones between storyteller and players, which never shows
qboolean CL_Storyteller_ChatLine( void ) {
	const char *cmd = Cmd_Argv( 0 );
	char name[MAX_STRING_CHARS], text[MAX_STRING_CHARS];

	if ( !strcmp( cmd, "chat" ) || !strcmp( cmd, "tchat" ) ) {
		const char *line = Cmd_Argv( 1 ), *sep = strstr( line, "\x19:" );

		if ( sep ) {
			Q_strncpyz( name, line, Q_min( (int)sizeof( name ), (int)( sep - line ) + 1 ) );
			line = sep + 2;
		} else {
			name[0] = '\0';
		}
		Q_strncpyz( text, line, sizeof( text ) );
	} else if ( !strcmp( cmd, "lchat" ) || !strcmp( cmd, "ltchat" ) ) {
		Q_strncpyz( name, Cmd_Argv( 1 ), sizeof( name ) );
		Q_strncpyz( text, Cmd_Argv( 4 ), sizeof( text ) );
	} else {
		return qfalse;
	}
	Q_StripColor( name );
	Q_StripColor( text );
	if ( ST_FarMessage( text ) )
		return qtrue;
	stChat[stChatNext].time = cls.realtime;
	Q_strncpyz( stChat[stChatNext].name, name, sizeof( stChat[0].name ) );
	Q_strncpyz( stChat[stChatNext].text, text, sizeof( stChat[0].text ) );
	stChat[stChatNext].team = ST_NameTeam( name );
	stChatNext = ( stChatNext + 1 ) % ST_MAX_CHAT;
	return qfalse;
}

// whether one of the words, | between them, is in the text
static qboolean ST_HasWords( const char *text, const char *words ) {
	char word[ST_VALUE_LEN];

	while ( *words ) {
		int len = 0;

		while ( *words == '|' || *words == ' ' )
			words++;
		while ( *words && *words != '|' && len < (int)sizeof( word ) - 1 )
			word[len++] = *words++;
		while ( len && word[len - 1] == ' ' )
			len--;
		word[len] = '\0';
		if ( len && Q_stristr( text, word ) ) {
			Q_strncpyz( stMatchedWord, word, sizeof( stMatchedWord ) );
			return qtrue;
		}
	}
	return qfalse;
}

// someone the step counts said its words since then; who, in by when it's given
static qboolean ST_ChatSaid( const stStep_t *s, int since, char *by, int bySize ) {
	const char *who = s->values[2];
	char mine[MAX_QPATH];

	Q_strncpyz( mine, Info_ValueForKey( cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + clc.clientNum], "n" ), sizeof( mine ) );
	Q_StripColor( mine );
	for ( int n = 0; n < ST_MAX_CHAT; n++ ) {
		const int i = ( stChatNext + n ) % ST_MAX_CHAT;

		if ( !stChat[i].time || stChat[i].time < since )
			continue;
		if ( !Q_stricmp( who, "me" ) && Q_stricmp( stChat[i].name, mine ) )
			continue;
		// the team they were on when they said it
		if ( ST_WhoTeam( who ) >= 0 && stChat[i].team != ST_WhoTeam( who ) )
			continue;
		if ( !Q_stricmp( who, "named" ) ) {
			char typed[MAX_QPATH];

			Q_strncpyz( typed, s->values[3], sizeof( typed ) );
			Q_StripColor( typed );
			if ( !typed[0] || ( Q_stricmp( stChat[i].name, typed ) && ( strlen( typed ) < 3 || !Q_stristr( stChat[i].name, typed ) ) ) )
				continue;
		}
		if ( !ST_HasWords( stChat[i].text, s->values[1] ) )
			continue;
		if ( by )
			Q_strncpyz( by, stChat[i].name, bySize );
		return qtrue;
	}
	return qfalse;
}

/*
===============================================================================

Rolls heard, for "someone rolls" and Ask for a roll (cl_dice.cpp)

===============================================================================
*/

#define ST_MAX_ROLLS	32

static struct {
	int		time;
	int		client;
	char	name[MAX_QPATH];		// the character's, without colours
	char	player[MAX_QPATH];		// the player's, without colours
	char	action[64];
	int		total, dc, degree, ask;
} stRolls[ST_MAX_ROLLS];
static int stRollNext;

void CL_Storyteller_Roll( int client, const char *name, const char *action, int total, int dc, int degree, int ask ) {
	const int i = stRollNext;
	const int ofs = client >= 0 && client < MAX_CLIENTS ? cl.gameState.stringOffsets[CS_PLAYERS + client] : 0;

	stRolls[i].time = cls.realtime;
	stRolls[i].client = client;
	Q_strncpyz( stRolls[i].name, name, sizeof( stRolls[i].name ) );
	Q_StripColor( stRolls[i].name );
	Q_strncpyz( stRolls[i].player, ofs ? Info_ValueForKey( cl.gameState.stringData + ofs, "n" ) : "", sizeof( stRolls[i].player ) );
	Q_StripColor( stRolls[i].player );
	Q_strncpyz( stRolls[i].action, action, sizeof( stRolls[i].action ) );
	stRolls[i].total = total;
	stRolls[i].dc = dc;
	stRolls[i].degree = degree;
	stRolls[i].ask = ask;
	stRollNext = ( stRollNext + 1 ) % ST_MAX_ROLLS;
}

// a roll's result as the step's Result asks for it
static qboolean ST_ResultIs( const char *want, int degree ) {
	if ( !Q_stricmp( want, "a success or better" ) )
		return (qboolean)( degree >= 2 );
	if ( !Q_stricmp( want, "a critical success" ) )
		return (qboolean)( degree == 3 );
	if ( !Q_stricmp( want, "a failure or worse" ) )
		return (qboolean)( degree <= 1 );
	if ( !Q_stricmp( want, "a critical failure" ) )
		return (qboolean)( degree == 0 );
	return qtrue;
}

static const char *ST_RollResult( const stStep_t *s ) {
	static const char *degrees[] = { "a critical failure", "a failure", "a success", "a critical success" };
	const int i = ( stRollNext + ST_MAX_ROLLS - 1 ) % ST_MAX_ROLLS;

	(void)s;
	return va( "%i against %i, %s", stRolls[i].total, stRolls[i].dc, degrees[Com_Clampi( 0, 3, stRolls[i].degree )] );
}

// a roll since then that the step counts, the latest: by who (a player's name; NULL as the step's
// Who says), of its action (a When's or an Ask's), its result (a When's); an Ask's, the answer to
// its ask. Who rolled in by, how it
// went in degree
static qboolean ST_RolledSince( const stStep_t *s, int since, const char *who, int ask, char *by, int bySize, int *degree ) {
	const char *action = s->action == ST_A_ASKROLL ? s->values[1] : s->action == ST_A_TRIGGER ? s->values[1] : "";

	for ( int n = 0; n < ST_MAX_ROLLS; n++ ) {
		const int i = ( stRollNext + ST_MAX_ROLLS - 1 - n ) % ST_MAX_ROLLS;

		if ( !stRolls[i].time || stRolls[i].time < since )
			continue;
		if ( action[0] && Q_stricmp( stRolls[i].action, action ) )
			continue;
		if ( who ) {
			if ( !ST_NameIs( stRolls[i].player, who ) && !ST_NameIs( stRolls[i].name, who ) )
				continue;
		} else if ( s->action == ST_A_TRIGGER ) {
			const char *w = s->values[2];

			if ( !Q_stricmp( w, "any NPC" ) )
				continue;
			if ( !Q_stricmp( w, "me" ) && stRolls[i].client != clc.clientNum )
				continue;
			if ( ST_WhoTeam( w ) >= 0 && ST_NameTeam( stRolls[i].player ) != ST_WhoTeam( w ) )
				continue;
			if ( !Q_stricmp( w, "named" ) && !ST_NameIs( stRolls[i].player, s->values[3] ) && !ST_NameIs( stRolls[i].name, s->values[3] ) )
				continue;
			if ( !ST_ResultIs( s->values[11], stRolls[i].degree ) )
				continue;
		} else if ( s->action == ST_A_ASKROLL && stRolls[i].ask != ask ) {
			continue;		// what it asked for, not one rolled on its own
		}
		if ( by )
			Q_strncpyz( by, stRolls[i].player, bySize );
		*degree = stRolls[i].degree;
		stMatchedTotal = stRolls[i].total;
		return qtrue;
	}
	return qfalse;
}

/*
===============================================================================

FAR AWAY: who's out of sight, and the use triggers used

The server sends this client only who is near it. A storyteller whose stories wait on
areas or use triggers (armed, or the one playing) tells everyone with this client where and
which, in a C1B3R hook, again every while for who joins later:
	cmd:story/watch/<its client number>: <map> | m <inline model> | s <x y z> <radius> | u <name> | ...
	cmd:story/unwatch/<its client number>
Their client says, in a tell hidden from both of them, where its player is each time they go
in or out of one, and every while they're in one; and that they used a named use trigger:
	tell <storyteller> ~st <client number> pos <x y z> | gone | use <name>
The players whose client doesn't say are asked of the server with rporigin, one a command,
when the storyteller's an admin that can. NPCs out of sight can't be found either way.

===============================================================================
*/

#define ST_FAR_MARKER		"~st "
#define ST_FAR_MS			90000	// someone out of sight is known this long after we're told
#define ST_WATCH_RESEND		30000	// the areas go out again this often
#define ST_WATCH_MS			75000	// a storyteller's areas last this long after they last came
#define ST_HEARTBEAT_MS		8000	// in an area, a player says so again this often
#define ST_POLL_REPLY_MS	3000
#define ST_MAX_AREAS		24
#define ST_MAX_WATCHERS		4
#define ST_MAX_USES			32

typedef struct {
	qboolean	sphere;				// near a spot; else a map trigger, or a box
	qboolean	box;				// a walk-in world zone: mins to maxs
	int			model;
	vec3_t		pos;
	float		radius;
	vec3_t		mins, maxs;
} stArea_t;

// a use trigger asked for too early: a story waits on it at a later step than the one it's at
typedef struct {
	char		name[48];
	char		mode;				// 'h' hidden, 'm' its message shown instead
	char		text[96];
} stLock_t;

// as a storyteller: the use triggers (world things' story names) our own stories have too early, for our own game too
static stLock_t	stOwnLocks[ST_MAX_AREAS];
static int		stNumOwnLocks;

// as a storyteller: the players out of sight, the areas sent, the server asked
static struct {
	vec3_t		org[MAX_CLIENTS];
	int			time[MAX_CLIENTS];		// 0 not known
	qboolean	reports[MAX_CLIENTS];	// their client says itself
	unsigned	sentSum;
	int			sentTime;
	qboolean	watchSent;
	int			pollNext, pollAsked, pollTime;
	qboolean	noPoll;					// rporigin isn't ours to use
} stFar = { { { 0 } }, { 0 }, { qfalse }, 0, 0, qfalse, 0, -1 };

// as a player: the storytellers watching, and their areas
static struct {
	qboolean	on;
	int			num;
	char		map[MAX_QPATH];
	stArea_t	areas[ST_MAX_AREAS];
	int			numAreas;
	stLock_t	locks[ST_MAX_AREAS];	// their use triggers too early
	int			numLocks;
	int			time;					// when they last came
	unsigned	inMask;
	qboolean	told;					// it's been told where we are since they came
	int			lastSend;
} stWatchers[ST_MAX_WATCHERS];

// use triggers used, here or told
static struct {
	int		time;
	char	name[48];
	char	by[MAX_QPATH];
	int		team;					// theirs when they used it, -1 not known
} stUses[ST_MAX_USES];
static int stUseNext;

static qboolean ST_Connected( int c ) {
	return (qboolean)( c >= 0 && c < MAX_CLIENTS && cl.gameState.stringOffsets[CS_PLAYERS + c]
		&& cl.gameState.stringData[cl.gameState.stringOffsets[CS_PLAYERS + c]] );
}

static qboolean ST_Spectating( int c ) {
	return (qboolean)( atoi( Info_ValueForKey( cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + c], "t" ) ) == TEAM_SPECTATOR );
}

// the players out of sight we know of, after the ones seen
static void ST_AddFar( stPerson_t *out, int *n, int max, const qboolean *seen ) {
	for ( int c = 0; c < MAX_CLIENTS && *n < max; c++ ) {
		if ( seen[c] || !stFar.time[c] || cls.realtime - stFar.time[c] > ST_FAR_MS || !ST_Connected( c ) || ST_Spectating( c ) )
			continue;
		out[*n].num = c;
		out[*n].npc = qfalse;
		VectorCopy( stFar.org[c], out[*n].org );
		( *n )++;
	}
}

// the areas a story's steps wait on
static void ST_StepAreas( const stStep_t *steps, int numSteps, stArea_t *out, int *n ) {
	for ( int i = 0; i < numSteps && *n < ST_MAX_AREAS; i++ ) {
		const stStep_t *s = &steps[i];
		stArea_t a;
		qboolean dup = qfalse;

		if ( !s->enabled || ( s->action != ST_A_TRIGGER && s->action != ST_A_IF ) || !ST_TriggerArea( s ) )
			continue;
		memset( &a, 0, sizeof( a ) );
		if ( ST_TriggerNear( s ) ) {
			if ( !ST_HavePos( s ) )
				continue;
			a.sphere = qtrue;
			ST_GetPos( s, a.pos );
			a.radius = ST_Number( s, 4 ) > 0 ? ST_Number( s, 4 ) : 96.0f;
		} else if ( ST_TriggerZone( s ) ) {
			if ( !CL_WorldItems_ZoneBox( s->values[1], a.mins, a.maxs ) )
				continue;
			a.box = qtrue;
		} else {
			a.model = ST_ModelNum( s->values[1] );
			if ( !a.model )
				continue;
		}
		for ( int k = 0; k < *n; k++ ) {
			if ( out[k].sphere == a.sphere && out[k].box == a.box && out[k].model == a.model && VectorCompare( out[k].pos, a.pos )
				&& out[k].radius == a.radius && VectorCompare( out[k].mins, a.mins ) && VectorCompare( out[k].maxs, a.maxs ) )
				dup = qtrue;
		}
		if ( !dup )
			out[( *n )++] = a;
	}
}

// the use triggers a story's steps wait on, by name
static void ST_StepUses( const stStep_t *steps, int numSteps, char ( *out )[48], int *n ) {
	for ( int i = 0; i < numSteps && *n < ST_MAX_AREAS; i++ ) {
		const stStep_t *s = &steps[i];
		qboolean dup = qfalse;

		if ( !s->enabled || ( s->action != ST_A_TRIGGER && s->action != ST_A_IF ) || !ST_TriggerUse( s ) || !s->values[1][0] )
			continue;
		for ( int k = 0; k < *n; k++ ) {
			if ( !Q_stricmp( out[k], s->values[1] ) )
				dup = qtrue;
		}
		if ( !dup )
			Q_strncpyz( out[( *n )++], s->values[1], sizeof( out[0] ) );
	}
}

static int ST_WatchedUses( char ( *out )[48] ) {
	int n = 0, runNum;

	for ( int i = 0; i < stNumArmed; i++ ) {
		if ( !Q_stricmp( stArmed[i].map, cl.mapname ) )
			ST_StepUses( stArmed[i].steps, stArmed[i].numSteps, out, &n );
	}
	if ( st.run.running )
		ST_StepUses( ST_RunSteps( &runNum ), runNum, out, &n );
	return n;
}

// a use trigger's step, and what it does used too early: 0 as ever, 'h' hidden, 'm' a message
static char ST_EarlyMode( const stStep_t *s ) {
	if ( !s->enabled || s->action != ST_A_TRIGGER || !ST_TriggerUse( s ) || !s->values[1][0] )
		return 0;
	if ( !Q_stricmp( s->values[9], "hidden" ) )
		return 'h';
	if ( !Q_stricmp( s->values[9], "a message" ) )
		return 'm';
	return 0;
}

// what goes out in the watch: no separators, quotes or command breaks
static void ST_LockText( char *out, int size, const char *text ) {
	int n = 0;

	for ( ; *text && n < size - 1; text++ )
		out[n++] = strchr( "|~`\";\n\r", *text ) ? ' ' : *text;
	out[n] = '\0';
}

// a story that's live: the use trigger the step it's at waits on is open, those its later steps
// wait on, asking for it, are too early
static void ST_StoryLocks( const stStep_t *steps, int numSteps, int pc, char ( *open )[48], int *numOpen, stLock_t *early, int *numEarly ) {
	for ( int i = 0; i < numSteps; i++ ) {
		const stStep_t *s = &steps[i];
		const char mode = ST_EarlyMode( s );
		qboolean dup = qfalse;

		if ( !s->enabled || s->action != ST_A_TRIGGER || !ST_TriggerUse( s ) || !s->values[1][0] )
			continue;
		if ( i == pc ) {
			if ( *numOpen < ST_MAX_AREAS )
				Q_strncpyz( open[( *numOpen )++], s->values[1], sizeof( open[0] ) );
			continue;
		}
		if ( i < pc || !mode || *numEarly >= ST_MAX_AREAS )
			continue;
		for ( int k = 0; k < *numEarly; k++ ) {
			if ( !Q_stricmp( early[k].name, s->values[1] ) )
				dup = qtrue;
		}
		if ( dup )
			continue;
		Q_strncpyz( early[*numEarly].name, s->values[1], sizeof( early[0].name ) );
		early[*numEarly].mode = mode;
		ST_LockText( early[*numEarly].text, sizeof( early[0].text ), s->values[10] );
		( *numEarly )++;
	}
}

// the use triggers too early now: in a story armed for this map or the one playing, and open in
// none of them
static int ST_UseLocks( stLock_t *out ) {
	char open[ST_MAX_AREAS][48];
	stLock_t early[ST_MAX_AREAS];
	int numOpen = 0, numEarly = 0, n = 0, runNum;

	for ( int i = 0; i < stNumArmed; i++ ) {
		const stArmed_t *a = &stArmed[i];

		if ( !Q_stricmp( a->map, cl.mapname ) )
			ST_StoryLocks( a->steps, a->numSteps, a->run.running ? a->run.pc : 0, open, &numOpen, early, &numEarly );
	}
	if ( st.run.running ) {
		const stStep_t *steps = ST_RunSteps( &runNum );

		ST_StoryLocks( steps, runNum, st.run.pc, open, &numOpen, early, &numEarly );
	}
	for ( int i = 0; i < numEarly; i++ ) {
		qboolean isOpen = qfalse;

		for ( int k = 0; k < numOpen; k++ ) {
			if ( !Q_stricmp( open[k], early[i].name ) )
				isOpen = qtrue;
		}
		if ( !isOpen )
			out[n++] = early[i];
	}
	return n;
}

// every area waited on now: the stories armed for this map, and the one playing
static int ST_WatchedAreas( stArea_t *out ) {
	int n = 0, runNum;
	stStep_t *runSteps;

	for ( int i = 0; i < stNumArmed; i++ ) {
		if ( !Q_stricmp( stArmed[i].map, cl.mapname ) )
			ST_StepAreas( stArmed[i].steps, stArmed[i].numSteps, out, &n );
	}
	if ( st.run.running ) {
		runSteps = ST_RunSteps( &runNum );
		ST_StepAreas( runSteps, runNum, out, &n );
	}
	return n;
}

static unsigned ST_AreasSum( const stArea_t *areas, int n ) {
	unsigned sum = (unsigned)n;

	for ( int i = 0; i < n; i++ ) {
		sum = sum * 31 + ( areas[i].sphere ? 1 : areas[i].box ? 3 : 2 ) + areas[i].model * 7;
		for ( int k = 0; k < 3; k++ )
			sum = sum * 31 + (unsigned)ST_Round( areas[i].pos[k] ) + (unsigned)ST_Round( areas[i].mins[k] ) * 7 + (unsigned)ST_Round( areas[i].maxs[k] ) * 13;
		sum = sum * 31 + (unsigned)ST_Round( areas[i].radius );
	}
	return sum;
}

// as a storyteller, each frame: the areas out to everyone, the server asked about the rest
static void ST_FarFrame( void ) {
	stArea_t areas[ST_MAX_AREAS];
	char uses[ST_MAX_AREAS][48];
	const int n = cls.state == CA_ACTIVE ? ST_WatchedAreas( areas ) : 0;
	const int nu = cls.state == CA_ACTIVE ? ST_WatchedUses( uses ) : 0;
	unsigned sum = ST_AreasSum( areas, n );

	for ( int i = 0; i < nu; i++ ) {
		for ( const char *c = uses[i]; *c; c++ )
			sum = sum * 31 + (unsigned)tolower( *c );
		sum = sum * 31 + 1;
	}
	// the use triggers too early: ours, and in the watch, sent again as soon as they change
	stNumOwnLocks = cls.state == CA_ACTIVE ? ST_UseLocks( stOwnLocks ) : 0;
	for ( int i = 0; i < stNumOwnLocks; i++ ) {
		for ( const char *c = stOwnLocks[i].name; *c; c++ )
			sum = sum * 31 + (unsigned)tolower( *c );
		sum = sum * 31 + (unsigned)stOwnLocks[i].mode;
		for ( const char *c = stOwnLocks[i].text; *c; c++ )
			sum = sum * 31 + (unsigned)*c;
	}

	if ( cls.state != CA_ACTIVE || cls.realtime < st.nextSend )
		return;

	// where to watch, to everyone with this client
	{
		if ( ( n || nu ) && ( !stFar.watchSent || sum != stFar.sentSum || cls.realtime - stFar.sentTime > ST_WATCH_RESEND ) ) {
			char text[MAX_STRING_CHARS];

			Com_sprintf( text, sizeof( text ), "c1b3rhook all cmd:story/watch/%i: %s", clc.clientNum, cl.mapname );
			for ( int i = 0; i < n; i++ ) {
				if ( areas[i].sphere )
					Q_strcat( text, sizeof( text ), va( " | s %i %i %i %i", ST_Round( areas[i].pos[0] ), ST_Round( areas[i].pos[1] ),
						ST_Round( areas[i].pos[2] ), ST_Round( areas[i].radius ) ) );
				else if ( areas[i].box )
					Q_strcat( text, sizeof( text ), va( " | b %i %i %i %i %i %i", ST_Round( areas[i].mins[0] ), ST_Round( areas[i].mins[1] ),
						ST_Round( areas[i].mins[2] ), ST_Round( areas[i].maxs[0] ), ST_Round( areas[i].maxs[1] ), ST_Round( areas[i].maxs[2] ) ) );
				else
					Q_strcat( text, sizeof( text ), va( " | m %i", areas[i].model ) );
			}
			for ( int i = 0; i < nu; i++ )
				Q_strcat( text, sizeof( text ), va( " | u %s", uses[i] ) );
			for ( int i = 0; i < stNumOwnLocks; i++ )
				Q_strcat( text, sizeof( text ), va( " | l %c %s%s%s", stOwnLocks[i].mode, stOwnLocks[i].name,
					stOwnLocks[i].mode == 'm' ? " " : "", stOwnLocks[i].mode == 'm' ? stOwnLocks[i].text : "" ) );
			CL_AddReliableCommand( text, qfalse );
			stFar.watchSent = qtrue;
			stFar.sentSum = sum;
			stFar.sentTime = cls.realtime;
			st.nextSend = cls.realtime + ST_CommandGap();
			return;
		}
		if ( !n && !nu && stFar.watchSent ) {
			CL_AddReliableCommand( va( "c1b3rhook all cmd:story/unwatch/%i", clc.clientNum ), qfalse );
			stFar.watchSent = qfalse;
			st.nextSend = cls.realtime + ST_CommandGap();
			return;
		}
	}

	// the players out of sight that don't say where they are, one at a time
	if ( !n || stFar.noPoll || ( stFar.pollAsked >= 0 && cls.realtime - stFar.pollTime < ST_POLL_REPLY_MS ) )
		return;
	stFar.pollAsked = -1;
	for ( int k = 0; k < MAX_CLIENTS; k++ ) {
		const int c = ( stFar.pollNext + k ) % MAX_CLIENTS;
		qboolean inSight = qfalse;

		if ( c == clc.clientNum || !ST_Connected( c ) || ST_Spectating( c ) || stFar.reports[c] )
			continue;
		for ( int i = 0; i < cl.snap.numEntities; i++ ) {
			if ( ST_SnapEntity( i )->number == c )
				inSight = qtrue;
		}
		if ( inSight )
			continue;
		CL_AddReliableCommand( va( "rporigin %i", c ), qfalse );
		stFar.pollAsked = c;
		stFar.pollTime = cls.realtime;
		stFar.pollNext = c + 1;
		st.nextSend = cls.realtime + ST_CommandGap();
		return;
	}
}

// rporigin's answer, "Name: (x y z, yaw)", for the player asked about: kept, and out of sight
qboolean CL_Storyteller_ServerPrint( const char *text ) {
	char name[MAX_STRING_CHARS], line[MAX_STRING_CHARS];
	const char *paren;
	float x, y, z, yaw;
	const int c = stFar.pollAsked;

	if ( c < 0 || cls.realtime - stFar.pollTime > ST_POLL_REPLY_MS )
		return qfalse;
	Q_strncpyz( line, text, sizeof( line ) );
	Q_StripColor( line );
	// no right to: no more asking this map
	if ( Q_stristr( line, "permission" ) || Q_stristr( line, "not allowed" ) || Q_stristr( line, "unknown command" ) ) {
		stFar.noPoll = qtrue;
		stFar.pollAsked = -1;
		Com_Printf( S_COLOR_YELLOW "Storyteller: players out of sight can't be asked for (rporigin isn't allowed)\n" );
		return qtrue;
	}
	paren = strrchr( line, '(' );
	if ( !paren || sscanf( paren, "(%f %f %f, %f)", &x, &y, &z, &yaw ) != 4 )
		return qfalse;
	Q_strncpyz( name, Info_ValueForKey( cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + c], "n" ), sizeof( name ) );
	Q_StripColor( name );
	if ( Q_stricmpn( line, name, strlen( name ) ) )
		return qfalse;
	VectorSet( stFar.org[c], x, y, z );
	stFar.time[c] = cls.realtime;
	stFar.pollAsked = -1;
	return qtrue;
}

// a use trigger used, here or told
static void ST_LogUse( const char *name, const char *by ) {
	stUses[stUseNext].time = cls.realtime;
	Q_strncpyz( stUses[stUseNext].name, name, sizeof( stUses[0].name ) );
	Q_strncpyz( stUses[stUseNext].by, by, sizeof( stUses[0].by ) );
	stUses[stUseNext].team = ST_NameTeam( by );
	stUseNext = ( stUseNext + 1 ) % ST_MAX_USES;
}

static const char *ST_ClientName( int c ) {
	static char name[MAX_QPATH];

	Q_strncpyz( name, Info_ValueForKey( cl.gameState.stringData + cl.gameState.stringOffsets[CS_PLAYERS + c], "n" ), sizeof( name ) );
	Q_StripColor( name );
	return name;
}

// someone the step counts used its trigger since then
static qboolean ST_UsedSince( const stStep_t *s, int since, char *by, int bySize ) {
	const char *who = s->values[2];

	for ( int n = 0; n < ST_MAX_USES; n++ ) {
		const int i = ( stUseNext + n ) % ST_MAX_USES;

		if ( !stUses[i].time || stUses[i].time < since || Q_stricmp( stUses[i].name, s->values[1] ) )
			continue;
		if ( !Q_stricmp( who, "any NPC" ) )
			continue;
		if ( !Q_stricmp( who, "me" ) && Q_stricmp( stUses[i].by, ST_ClientName( clc.clientNum ) ) )
			continue;
		if ( ST_WhoTeam( who ) >= 0 && stUses[i].team != ST_WhoTeam( who ) )
			continue;
		if ( !Q_stricmp( who, "named" ) ) {
			char typed[MAX_QPATH];

			Q_strncpyz( typed, s->values[3], sizeof( typed ) );
			Q_StripColor( typed );
			if ( !typed[0] || ( Q_stricmp( stUses[i].by, typed ) && ( strlen( typed ) < 3 || !Q_stristr( stUses[i].by, typed ) ) ) )
				continue;
		}
		if ( by )
			Q_strncpyz( by, stUses[i].by, bySize );
		return qtrue;
	}
	return qfalse;
}

// a hidden message, without its colours: "~st <client> pos x y z | gone | use <name>"; qtrue if
// it was one, which never shows (the sender gets it back too)
static qboolean ST_FarMessage( const char *text ) {
	const char *p = text;
	char word[16];
	int c, used = 0;

	while ( *p == ' ' )
		p++;
	if ( Q_stricmpn( p, ST_FAR_MARKER, strlen( ST_FAR_MARKER ) ) )
		return qfalse;
	p += strlen( ST_FAR_MARKER );
	if ( sscanf( p, "%i %15s %n", &c, word, &used ) < 2 || c < 0 || c >= MAX_CLIENTS || c == clc.clientNum )
		return qtrue;
	p += used;
	if ( !Q_stricmp( word, "pos" ) ) {
		vec3_t org;

		if ( sscanf( p, "%f %f %f", &org[0], &org[1], &org[2] ) == 3 ) {
			VectorCopy( org, stFar.org[c] );
			stFar.time[c] = cls.realtime;
			stFar.reports[c] = qtrue;
		}
	} else if ( !Q_stricmp( word, "gone" ) ) {
		stFar.time[c] = 0;
		stFar.reports[c] = qtrue;
	} else if ( !Q_stricmp( word, "use" ) && *p ) {
		ST_LogUse( p, ST_ClientName( c ) );
	}
	return qtrue;
}

// cmd:story/watch/<num>: <map> | m <model> | s <x y z> <radius> | u <use trigger> | l h <use trigger> |
// l m <use trigger> <message> | ...  and cmd:story/unwatch/<num>. The uses say only that it listens:
// every use is told. The l ones are too early: hidden, or their message shown instead
void CL_Storyteller_Hook( char **argv, int argc, const char *message ) {
	char copy[MAX_STRING_CHARS], *part, *next;
	int num, slot = -1;

	if ( argc < 2 )
		return;
	num = atoi( argv[1] );
	if ( num < 0 || num >= MAX_CLIENTS )
		return;
	for ( int i = 0; i < ST_MAX_WATCHERS; i++ ) {
		if ( stWatchers[i].on && stWatchers[i].num == num )
			slot = i;
	}
	if ( !Q_stricmp( argv[0], "unwatch" ) ) {
		if ( slot >= 0 )
			stWatchers[slot].on = qfalse;
		return;
	}
	if ( Q_stricmp( argv[0], "watch" ) )
		return;
	if ( slot < 0 ) {
		// a free one, or the oldest
		slot = 0;
		for ( int i = 0; i < ST_MAX_WATCHERS; i++ ) {
			if ( !stWatchers[i].on ) {
				slot = i;
				break;
			}
			if ( stWatchers[i].time < stWatchers[slot].time )
				slot = i;
		}
		memset( &stWatchers[slot], 0, sizeof( stWatchers[slot] ) );
	}
	stWatchers[slot].on = qtrue;
	stWatchers[slot].num = num;
	stWatchers[slot].time = cls.realtime;
	stWatchers[slot].numAreas = 0;
	stWatchers[slot].numLocks = 0;
	Q_strncpyz( copy, message, sizeof( copy ) );
	part = copy;
	next = strchr( part, '|' );
	if ( next )
		*next++ = '\0';
	while ( *part == ' ' )
		part++;
	for ( char *t = part + strlen( part ); t > part && t[-1] == ' '; )
		*--t = '\0';
	Q_strncpyz( stWatchers[slot].map, part, sizeof( stWatchers[slot].map ) );
	for ( part = next; part; part = next ) {
		stArea_t *a = &stWatchers[slot].areas[stWatchers[slot].numAreas];
		char kind = 0;

		next = strchr( part, '|' );
		if ( next )
			*next++ = '\0';
		while ( *part == ' ' )
			part++;
		// a use trigger too early: l <h|m> <name> [message]
		if ( part[0] == 'l' && part[1] == ' ' ) {
			stLock_t *l = &stWatchers[slot].locks[stWatchers[slot].numLocks];
			const char *p = part + 2;
			int len = 0;

			if ( stWatchers[slot].numLocks >= ST_MAX_AREAS || ( *p != 'h' && *p != 'm' ) || p[1] != ' ' )
				continue;
			memset( l, 0, sizeof( *l ) );
			l->mode = *p;
			for ( p += 2; *p == ' '; p++ )
				;
			while ( p[len] && p[len] != ' ' && len < (int)sizeof( l->name ) - 1 ) {
				l->name[len] = p[len];
				len++;
			}
			if ( !len )
				continue;
			for ( p += len; *p == ' '; p++ )
				;
			Q_strncpyz( l->text, p, sizeof( l->text ) );
			for ( char *t = l->text + strlen( l->text ); t > l->text && t[-1] == ' '; )
				*--t = '\0';
			stWatchers[slot].numLocks++;
			continue;
		}
		if ( stWatchers[slot].numAreas >= ST_MAX_AREAS )
			continue;
		memset( a, 0, sizeof( *a ) );
		if ( sscanf( part, " %c %f %f %f %f", &kind, &a->pos[0], &a->pos[1], &a->pos[2], &a->radius ) == 5 && kind == 's' ) {
			a->sphere = qtrue;
			stWatchers[slot].numAreas++;
		} else if ( kind == 'b' && sscanf( part, " %c %f %f %f %f %f %f", &kind, &a->mins[0], &a->mins[1], &a->mins[2],
			&a->maxs[0], &a->maxs[1], &a->maxs[2] ) == 7 ) {
			VectorClear( a->pos );
			a->radius = 0;
			a->box = qtrue;
			stWatchers[slot].numAreas++;
		} else if ( sscanf( part, " %c %i", &kind, &a->model ) == 2 && kind == 'm' && a->model > 0 && a->model < CM_NumInlineModels() ) {
			stWatchers[slot].numAreas++;
		}
	}
}

// the areas a player is in, a bit each
static unsigned ST_AreasHere( const stArea_t *areas, int n, const vec3_t org ) {
	unsigned mask = 0;

	for ( int i = 0; i < n; i++ ) {
		if ( areas[i].sphere ? Distance( org, areas[i].pos ) <= areas[i].radius
			: areas[i].box ? ST_InBox( areas[i].mins, areas[i].maxs, org ) : ST_InTrigger( areas[i].model, org ) )
			mask |= 1u << i;
	}
	return mask;
}

static void ST_TellWatcher( int num, const char *payload ) {
	CL_AddReliableCommand( va( "tell %i " ST_FAR_MARKER "%i %s", num, clc.clientNum, payload ), qfalse );
}

// as a player, each frame: where we are, to each storyteller watching, when we go in or out of
// one of their areas, and every while inside
static void ST_ReportFrame( void ) {
	const qboolean away = (qboolean)( !cl.snap.valid || cl.snap.ps.pm_type == PM_SPECTATOR || cl.snap.ps.stats[STAT_HEALTH] <= 0
		|| ( cl.snap.ps.pm_flags & PMF_FOLLOW ) );

	if ( cls.state != CA_ACTIVE )
		return;
	for ( int i = 0; i < ST_MAX_WATCHERS; i++ ) {
		qboolean sent = qfalse;
		unsigned mask;

		if ( !stWatchers[i].on )
			continue;
		if ( cls.realtime - stWatchers[i].time > ST_WATCH_MS || !ST_Connected( stWatchers[i].num ) ) {
			stWatchers[i].on = qfalse;
			continue;
		}
		if ( stWatchers[i].num == clc.clientNum || Q_stricmp( stWatchers[i].map, cl.mapname ) )
			continue;
		mask = away ? 0 : ST_AreasHere( stWatchers[i].areas, stWatchers[i].numAreas, cl.snap.ps.origin );
		if ( cls.realtime - stWatchers[i].lastSend < ST_CommandGap() )
			continue;
		if ( !stWatchers[i].told || mask != stWatchers[i].inMask || ( mask && cls.realtime - stWatchers[i].lastSend > ST_HEARTBEAT_MS ) ) {
			if ( away )
				ST_TellWatcher( stWatchers[i].num, "gone" );
			else
				ST_TellWatcher( stWatchers[i].num, va( "pos %i %i %i", ST_Round( cl.snap.ps.origin[0] ), ST_Round( cl.snap.ps.origin[1] ),
					ST_Round( cl.snap.ps.origin[2] ) ) );
			sent = qtrue;
		}
		if ( sent ) {
			stWatchers[i].told = qtrue;
			stWatchers[i].inMask = mask;
			stWatchers[i].lastSend = cls.realtime;
			// one a frame: the server's flood protection
			return;
		}
	}
}

// the world editor's: whether a thing's story name is asked for too early, by our own stories or a
// storyteller watching: 0 not, 1 hidden, 2 its message shown instead (in *text)
int CL_Storyteller_UseLock( const char *name, const char **text ) {
	if ( !name || !name[0] || cls.state != CA_ACTIVE )
		return 0;
	for ( int i = 0; i < stNumOwnLocks; i++ ) {
		if ( !Q_stricmp( stOwnLocks[i].name, name ) ) {
			if ( text )
				*text = stOwnLocks[i].text;
			return stOwnLocks[i].mode == 'h' ? 1 : 2;
		}
	}
	for ( int w = 0; w < ST_MAX_WATCHERS; w++ ) {
		if ( !stWatchers[w].on || stWatchers[w].num == clc.clientNum || cls.realtime - stWatchers[w].time > ST_WATCH_MS
			|| Q_stricmp( stWatchers[w].map, cl.mapname ) )
			continue;
		for ( int i = 0; i < stWatchers[w].numLocks; i++ ) {
			if ( !Q_stricmp( stWatchers[w].locks[i].name, name ) ) {
				if ( text )
					*text = stWatchers[w].locks[i].text;
				return stWatchers[w].locks[i].mode == 'h' ? 1 : 2;
			}
		}
	}
	return 0;
}

// the world thing by that story name was used here: heard by our own stories, and told to
// the storytellers watching
void CL_Storyteller_TriggerUsed( const char *name ) {
	if ( !name || !name[0] )
		return;
	ST_LogUse( name, ST_ClientName( clc.clientNum ) );
	for ( int i = 0; i < ST_MAX_WATCHERS; i++ ) {
		if ( stWatchers[i].on && stWatchers[i].num != clc.clientNum && cls.realtime - stWatchers[i].time <= ST_WATCH_MS )
			ST_TellWatcher( stWatchers[i].num, va( "use %s", name ) );
	}
}

/*
===============================================================================

Picking with the managers

===============================================================================
*/

// a step's manager, opened on the world; what it would send the server comes back here
static void ST_StartPick( stPick_t pick ) {
	st.pick = pick;
	st.pickStep = st.stepList.sel;
	st.numPicked = 0;
	if ( pick == ST_PICK_MODEL )
		CL_ModelManager_OpenForStory();
	else if ( pick == ST_PICK_EFFECT )
		CL_EffectManager_OpenForStory();
	else if ( pick == ST_PICK_SHADER || pick == ST_PICK_OVERLAY || pick == ST_PICK_SKY )
		CL_ShaderManager_OpenForStory( pick == ST_PICK_OVERLAY ? 2 : pick == ST_PICK_SKY ? 3 : 0 );
	else if ( pick == ST_PICK_SOUND || pick == ST_PICK_CENTER_SOUND )
		CL_SoundManager_OpenForStory();
	else if ( pick == ST_PICK_MUSIC )
		CL_MusicManager_OpenForStory();
	else if ( pick == ST_PICK_LOCK )
		CL_MapEditor_OpenForStory();
	else
		CL_NpcManager_OpenForStory( (qboolean)( pick == ST_PICK_NPC_MANAGE ) );
}

static qboolean ST_PickOpen( void ) {
	switch ( st.pick ) {
	case ST_PICK_MODEL:		return CL_ModelManager_Active();
	case ST_PICK_EFFECT:	return CL_EffectManager_Active();
	case ST_PICK_SHADER:
	case ST_PICK_OVERLAY:
	case ST_PICK_SKY:		return CL_ShaderManager_Active();
	case ST_PICK_NPC_SPAWN:
	case ST_PICK_NPC_MANAGE:	return CL_NpcManager_Active();
	case ST_PICK_SOUND:
	case ST_PICK_CENTER_SOUND:	return CL_SoundManager_Active();
	case ST_PICK_MUSIC:		return CL_MusicManager_Active();
	case ST_PICK_LOCK:
	case ST_PICK_TRIGGER:	return CL_MapEditor_Active();
	case ST_PICK_WORLD:		return CL_WorldItems_StoryPicking();
	default:				return qfalse;
	}
}

// the step's trigger, clicked in the map editor's free camera: 0 a map trigger, 1 a door or button
static void ST_StartTriggerPick( int kind ) {
	st.pick = ST_PICK_TRIGGER;
	st.pickStep = st.stepList.sel;
	st.numPicked = 0;
	st.pickedTrigger[0] = '\0';
	CL_MapEditor_PickForStory( kind );
}

// the map editor's click: "*12" for a map trigger or a door
void CL_Storyteller_TriggerPicked( const char *value ) {
	if ( st.pick != ST_PICK_TRIGGER )
		return;
	Q_strncpyz( st.pickedTrigger, value, sizeof( st.pickedTrigger ) );
	st.numPicked = 1;
}

// a manager opened from a step: what it sends goes in the story
qboolean CL_Storyteller_Picking( void ) {
	return (qboolean)( st.pick != ST_PICK_NONE && ST_PickOpen() );
}

// a manager about to send a command: qtrue keeps it for the story. Lists only read, they go
qboolean CL_Storyteller_Capture( const char *cmd ) {
	const char *last;

	if ( st.pick == ST_PICK_NONE || !ST_PickOpen() )
		return qfalse;
	last = strrchr( cmd, ' ' );
	if ( last && !Q_stricmp( last, " list" ) )
		return qfalse;
	if ( st.numPicked < ST_MAX_PICKED )
		Q_strncpyz( st.picked[st.numPicked++], cmd, sizeof( st.picked[0] ) );
	return qtrue;
}

static qboolean ST_IsNumber( const char *s ) {
	if ( *s == '-' || *s == '+' )
		s++;
	if ( !*s )
		return qfalse;
	for ( ; *s; s++ ) {
		if ( !isdigit( (unsigned char)*s ) && *s != '.' )
			return qfalse;
	}
	return qtrue;
}

static qboolean ST_AllNumbers( char **argv, int from, int to ) {
	for ( int i = from; i < to; i++ ) {
		if ( !ST_IsNumber( argv[i] ) )
			return qfalse;
	}
	return qtrue;
}

static void ST_Join( char **argv, int from, int to, char *out, int size ) {
	out[0] = '\0';
	for ( int i = from; i < to; i++ )
		Q_strcat( out, size, va( i > from ? " %s" : "%s", argv[i] ) );
}

// the NPC manager's commands: npc spawn, tele, and the ones the NPC command step runs
static qboolean ST_NpcStep( char **argv, int argc, stStep_t *s ) {
	const char *verb = argv[1], *target = argv[argc - 1], *command = NULL;
	char value[ST_VALUE_LEN] = "";

	// npc spawn [vehicle] <type> [<targetname> [<team> [<model> [<x y z yaw> [<scale>]]]]]
	if ( !Q_stricmp( verb, "spawn" ) ) {
		int at = 2;
		qboolean vehicle = qfalse;

		if ( !Q_stricmp( argv[at], "vehicle" ) && argc > 3 ) {
			vehicle = qtrue;
			at++;
		}
		if ( argc - at > 9 || ( argc - at >= 5 && !ST_AllNumbers( argv, at + 4, argc ) ) )
			return qfalse;
		s->action = ST_A_NPC_SPAWN;
		ST_SetDefaults( s );
		Q_strncpyz( s->values[0], argv[at], ST_VALUE_LEN );
		Q_strncpyz( s->values[3], vehicle ? "yes" : "no", ST_VALUE_LEN );
		if ( argc > at + 1 )
			Q_strncpyz( s->values[1], argv[at + 1], ST_VALUE_LEN );
		if ( argc > at + 2 )
			Q_strncpyz( s->values[2], !Q_stricmp( argv[at + 2], "player" ) || !Q_stricmp( argv[at + 2], "enemy" ) ? argv[at + 2] : "default", ST_VALUE_LEN );
		if ( argc > at + 3 )
			Q_strncpyz( s->values[4], argv[at + 3], ST_VALUE_LEN );
		if ( argc >= at + 8 ) {
			for ( int i = 0; i < 4; i++ )
				Q_strncpyz( s->values[6 + i], argv[at + 4 + i], ST_VALUE_LEN );
		} else {
			// in front of the player: where the storyteller stands now
			ST_FillHere( s );
		}
		if ( argc == at + 9 )
			Q_strncpyz( s->values[5], argv[at + 8], ST_VALUE_LEN );
		return qtrue;
	}

	// npc tele <x y z yaw> <target>
	if ( !Q_stricmp( verb, "tele" ) ) {
		if ( argc != 7 || !ST_AllNumbers( argv, 2, 6 ) )
			return qfalse;
		s->action = ST_A_NPC_TELE;
		Q_strncpyz( s->values[0], target, ST_VALUE_LEN );
		for ( int i = 0; i < 4; i++ )
			Q_strncpyz( s->values[1 + i], argv[2 + i], ST_VALUE_LEN );
		return qtrue;
	}

	if ( ( !Q_stricmp( verb, "kill" ) || !Q_stricmp( verb, "remove" ) ) && argc == 3 && Q_stricmp( target, "spawners" ) ) {
		command = !Q_stricmp( verb, "kill" ) ? "kill" : "remove";
	} else if ( !Q_stricmp( verb, "freeze" ) && argc == 4 && ( !strcmp( argv[3], "1" ) || !strcmp( argv[3], "0" ) ) ) {
		command = !strcmp( argv[3], "1" ) ? "freeze" : "unfreeze";
		target = argv[2];
	} else if ( ( !Q_stricmp( verb, "emote" ) || !Q_stricmp( verb, "dialog" ) ) && argc >= 4 ) {
		// the emote or dialog, then the target
		ST_Join( argv, 2, argc - 1, value, sizeof( value ) );
		if ( !Q_stricmp( value, "none" ) ) {
			command = !Q_stricmp( verb, "emote" ) ? "stop emote" : "no dialog";
			value[0] = '\0';
		} else {
			command = !Q_stricmp( verb, "emote" ) ? "emote" : "dialog";
		}
	} else if ( !Q_stricmp( verb, "follow" ) && argc == 4 ) {
		if ( !Q_stricmp( argv[2], "none" ) )
			command = "stop following";
		else if ( atoi( argv[2] ) == clc.clientNum && ST_IsNumber( argv[2] ) )
			command = "follow me";
	} else if ( !Q_stricmp( verb, "hologram" ) && argc == 4 ) {
		if ( !Q_stricmp( argv[2], "normal" ) )			command = "hologram";
		else if ( !Q_stricmp( argv[2], "projector" ) )	command = "projector";
		else if ( !Q_stricmp( argv[2], "off" ) )		command = "no hologram";
	}
	if ( !command )
		return qfalse;
	s->action = ST_A_NPC_CMD;
	Q_strncpyz( s->values[0], target, ST_VALUE_LEN );
	Q_strncpyz( s->values[1], command, ST_VALUE_LEN );
	Q_strncpyz( s->values[2], value, ST_VALUE_LEN );
	return qtrue;
}

// a hook written as before C1B3R (rpnotify -1 1 cmd:...), as it's written now (c1b3rhook all cmd:...)
static const char *ST_HookNow( const char *cmd ) {
	static char now[MAX_STRING_CHARS];

	if ( Q_stricmpn( cmd, "rpnotify -1 1 cmd:", 18 ) )
		return cmd;
	Com_sprintf( now, sizeof( now ), "c1b3rhook all %s", cmd + 14 );
	return now;
}

// c1b3rhook all cmd:npc/talk/<npc>/<name>/<colour>/<emote>: <text>, as NPC talk sends it
static qboolean ST_TalkStep( const char *cmd, stStep_t *s ) {
	static const char prefix[] = "c1b3rhook all cmd:npc/talk/";
	const char *p = cmd + strlen( prefix ), *colon;

	if ( Q_stricmpn( cmd, prefix, strlen( prefix ) ) || !( colon = strchr( p, ':' ) ) )
		return qfalse;
	s->action = ST_A_NPC_TALK;
	ST_SetDefaults( s );
	// NPC, name, colour and emote, then the text
	for ( int part = 0; part < 4 && p < colon; part++ ) {
		const char *end = p;

		while ( end < colon && *end != '/' )
			end++;
		Q_strncpyz( s->values[part], p, Q_min( ST_VALUE_LEN, (int)( end - p ) + 1 ) );
		CL_RpHooks_Unescape( s->values[part] );
		p = end < colon ? end + 1 : end;
	}
	for ( p = colon + 1; *p == ' '; p++ )
		;
	Q_strncpyz( s->values[4], p, ST_VALUE_LEN );
	return qtrue;
}

// a manager's command as a step of its own kind, or one that runs it as it is
static void ST_StepFromCommand( const char *cmd, stStep_t *s ) {
	char line[MAX_STRING_CHARS];
	char *argv[16];
	int argc;

	memset( s, 0, sizeof( *s ) );
	s->enabled = qtrue;
	cmd = ST_HookNow( cmd );

	// c1b3rhook all cmd:sky/<r g b>/<spin>/<pitch yaw roll>/<x y z>, or cmd:sky/off: the shader manager's
	// sky look; its parts have spaces in them
	if ( !Q_stricmpn( cmd, "c1b3rhook all cmd:sky/", 22 ) ) {
		vec3_t tint = { 255, 255, 255 }, angles = { 0, 0, 0 }, shift = { 0, 0, 0 };
		float spin = 0.0f;

		s->action = ST_A_SKY;
		ST_SetDefaults( s );
		if ( !Q_stricmpn( cmd + 22, "off", 3 ) || !Q_stricmpn( cmd + 22, "reset", 5 ) ) {
			Q_strncpyz( s->values[0], "reset", ST_VALUE_LEN );
			return;
		}
		sscanf( cmd + 22, "%f %f %f/%f/%f %f %f/%f %f %f", &tint[0], &tint[1], &tint[2], &spin, &angles[0], &angles[1], &angles[2],
			&shift[0], &shift[1], &shift[2] );
		Com_sprintf( s->values[1], ST_VALUE_LEN, "%g %g %g", tint[0], tint[1], tint[2] );
		Com_sprintf( s->values[2], ST_VALUE_LEN, "%g", spin );
		Com_sprintf( s->values[3], ST_VALUE_LEN, "%g", angles[YAW] );
		Com_sprintf( s->values[4], ST_VALUE_LEN, "%g", angles[PITCH] );
		Com_sprintf( s->values[5], ST_VALUE_LEN, "%g", angles[ROLL] );
		Com_sprintf( s->values[6], ST_VALUE_LEN, "%g %g %g", shift[0], shift[1], shift[2] );
		return;
	}

	Q_strncpyz( line, cmd, sizeof( line ) );
	argc = ST_SplitLine( line, argv, ARRAY_LEN( argv ) );

	// rpnotify <who> <seconds> <text>, not a hook
	// rpnotify <who> clear
	if ( argc == 3 && !Q_stricmp( argv[0], "rpnotify" ) && !Q_stricmp( argv[2], "clear" ) ) {
		s->action = ST_A_NOTIFY;
		ST_SetDefaults( s );
		Q_strncpyz( s->values[0], argv[1], ST_VALUE_LEN );
		Q_strncpyz( s->values[4], "clear them", ST_VALUE_LEN );
		return;
	}
	if ( argc >= 4 && !Q_stricmp( argv[0], "rpnotify" ) && ST_IsNumber( argv[2] ) && !Q_stristr( cmd, "cmd:" ) ) {
		s->action = ST_A_NOTIFY;
		ST_SetDefaults( s );
		Q_strncpyz( s->values[0], argv[1], ST_VALUE_LEN );
		Q_strncpyz( s->values[1], argv[2], ST_VALUE_LEN );
		s->values[2][0] = '\0';
		for ( int i = 3; i < argc; i++ ) {
			if ( i > 3 )
				Q_strcat( s->values[2], ST_VALUE_LEN, " " );
			Q_strcat( s->values[2], ST_VALUE_LEN, argv[i] );
		}
		return;
	}

	// rplock add <target> <rank> [name], rplock remove <target|all>
	if ( argc >= 3 && !Q_stricmp( argv[0], "rplock" ) && ( ( !Q_stricmp( argv[1], "add" ) && argc >= 4 ) || !Q_stricmp( argv[1], "remove" ) ) ) {
		s->action = ST_A_LOCK;
		ST_SetDefaults( s );
		if ( !Q_stricmp( argv[1], "remove" ) ) {
			Q_strncpyz( s->values[0], !Q_stricmp( argv[2], "all" ) ? "unlock all" : "unlock", ST_VALUE_LEN );
			if ( Q_stricmp( argv[2], "all" ) )
				Q_strncpyz( s->values[1], argv[2], ST_VALUE_LEN );
			return;
		}
		Q_strncpyz( s->values[0], "lock", ST_VALUE_LEN );
		Q_strncpyz( s->values[1], argv[2], ST_VALUE_LEN );
		Q_strncpyz( s->values[2], argv[3], ST_VALUE_LEN );
		for ( int i = 4; i < argc; i++ ) {
			if ( i > 4 )
				Q_strcat( s->values[3], ST_VALUE_LEN, " " );
			Q_strcat( s->values[3], ST_VALUE_LEN, argv[i] );
		}
		return;
	}

	// rpshader overlay add <shader> [fade x y width height], rpshader overlay remove <shader|number|all>
	if ( argc >= 4 && argc <= 9 && !Q_stricmp( argv[0], "rpshader" ) && !Q_stricmp( argv[1], "overlay" )
		&& ( !Q_stricmp( argv[2], "add" ) || !Q_stricmp( argv[2], "remove" ) ) ) {
		s->action = ST_A_OVERLAY;
		ST_SetDefaults( s );
		if ( !Q_stricmp( argv[2], "remove" ) && ( !Q_stricmp( argv[3], "all" ) || !strcmp( argv[3], "-1" ) ) ) {
			Q_strncpyz( s->values[0], "remove all", ST_VALUE_LEN );
			return;
		}
		Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
		for ( int i = 3; i < argc; i++ )
			Q_strncpyz( s->values[i - 2], argv[i], ST_VALUE_LEN );
		return;
	}

	// rpmodel add <model> [<targetname>] <x y z> <pitch yaw roll> <scale> [<solid>]
	if ( argc >= 10 && argc <= 12 && !Q_stricmp( argv[0], "rpmodel" ) && !Q_stricmp( argv[1], "add" ) ) {
		const int at = ST_IsNumber( argv[3] ) ? 3 : 4;	// the model's x
		const int numbers = argc - at;

		if ( ( numbers == 7 || numbers == 8 ) && ST_AllNumbers( argv, at, argc ) ) {
			s->action = ST_A_MODEL;
			Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
			for ( int i = 0; i < 7; i++ )
				Q_strncpyz( s->values[i + 1], argv[at + i], ST_VALUE_LEN );
			Q_strncpyz( s->values[8], numbers == 7 || atoi( argv[at + 7] ) ? "yes" : "no", ST_VALUE_LEN );
			if ( at == 4 )
				Q_strncpyz( s->values[9], argv[3], ST_VALUE_LEN );
			return;
		}
	}
	// rpeffect once|add <effect> [<x y z> [<pitch yaw roll>]]; one at the player, with no spot or
	// 0 0 0, is where the storyteller stands now
	if ( ( argc == 3 || argc == 6 || argc == 9 ) && !Q_stricmp( argv[0], "rpeffect" )
		&& ( !Q_stricmp( argv[1], "once" ) || !Q_stricmp( argv[1], "add" ) ) && ST_AllNumbers( argv, 3, argc ) ) {
		s->action = ST_A_EFFECT;
		Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
		Q_strncpyz( s->values[1], !Q_stricmp( argv[1], "add" ) ? "loop" : "once", ST_VALUE_LEN );
		for ( int i = 0; i < 6; i++ )
			Q_strncpyz( s->values[i + 2], i + 3 < argc ? argv[i + 3] : "0", ST_VALUE_LEN );
		if ( argc == 3 || ( !atof( argv[3] ) && !atof( argv[4] ) && !atof( argv[5] ) ) ) {
			char yaw[ST_VALUE_LEN];

			// its own angles, not the way the storyteller looks
			Q_strncpyz( yaw, s->values[6], sizeof( yaw ) );
			ST_FillHere( s );
			Q_strncpyz( s->values[6], yaw, ST_VALUE_LEN );
		}
		return;
	}
	// the effect manager's presets
	if ( argc >= 2 && !Q_stricmp( argv[0], "rpeffect" ) ) {
		const char *screen = NULL;

		if ( argc == 2 && !Q_stricmp( argv[1], "fadeout" ) )										screen = "fade out";
		else if ( argc == 3 && !Q_stricmp( argv[1], "remove" ) && !Q_stricmp( argv[2], "fadeout" ) )	screen = "fade in";
		else if ( argc == 2 && !Q_stricmp( argv[1], "alarm" ) )										screen = "alarm";
		else if ( argc == 3 && !Q_stricmp( argv[1], "remove" ) && !Q_stricmp( argv[2], "alarm" ) )	screen = "stop alarm";
		else if ( argc == 4 && !Q_stricmp( argv[1], "camerashake" ) )								screen = "camera shake";
		if ( screen ) {
			s->action = ST_A_SCREEN;
			ST_SetDefaults( s );
			Q_strncpyz( s->values[0], screen, ST_VALUE_LEN );
			if ( argc == 4 ) {
				Q_strncpyz( s->values[1], argv[2], ST_VALUE_LEN );
				Q_strncpyz( s->values[2], argv[3], ST_VALUE_LEN );
			}
			return;
		}
	}
	if ( argc >= 3 && !Q_stricmp( argv[0], "npc" ) && ST_NpcStep( argv, argc, s ) )
		return;
	// npcmanager walk <target> <route> [walk|run] [loop]
	if ( argc >= 4 && argc <= 6 && !Q_stricmp( argv[0], "npcmanager" ) && !Q_stricmp( argv[1], "walk" ) && Q_stricmp( argv[3], "stop" ) ) {
		s->action = ST_A_NPC_WALK;
		ST_SetDefaults( s );
		Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
		Q_strncpyz( s->values[1], argv[3], ST_VALUE_LEN );
		for ( int i = 4; i < argc; i++ ) {
			if ( !Q_stricmp( argv[i], "run" ) )
				Q_strncpyz( s->values[2], "run", ST_VALUE_LEN );
			else if ( !Q_stricmp( argv[i], "loop" ) )
				Q_strncpyz( s->values[3], "yes", ST_VALUE_LEN );
		}
		return;
	}
	if ( ST_TalkStep( cmd, s ) )
		return;
	// rpsound once|add|local <sound> [all | -1 | <player> | <x y z>]
	if ( argc >= 3 && !Q_stricmp( argv[0], "rpsound" )
		&& ( !Q_stricmp( argv[1], "once" ) || !Q_stricmp( argv[1], "add" ) || !Q_stricmp( argv[1], "local" ) )
		&& ( argc <= 4 || ( argc == 6 && ST_AllNumbers( argv, 3, 6 ) ) ) ) {
		s->action = ST_A_SOUND;
		ST_SetDefaults( s );
		Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
		Q_strncpyz( s->values[1], !Q_stricmp( argv[1], "add" ) ? "loop" : !Q_stricmp( argv[1], "local" ) ? "local" : "once", ST_VALUE_LEN );
		if ( argc == 3 ) {
			Q_strncpyz( s->values[2], !Q_stricmp( argv[1], "add" ) ? "everyone" : "me", ST_VALUE_LEN );
		} else if ( argc == 4 && ( !Q_stricmp( argv[3], "all" ) || !strcmp( argv[3], "-1" ) ) ) {
			Q_strncpyz( s->values[2], "everyone", ST_VALUE_LEN );
		} else if ( argc == 4 ) {
			Q_strncpyz( s->values[2], "player", ST_VALUE_LEN );
			Q_strncpyz( s->values[3], argv[3], ST_VALUE_LEN );
		} else {
			Q_strncpyz( s->values[2], "spot", ST_VALUE_LEN );
			for ( int i = 0; i < 3; i++ )
				Q_strncpyz( s->values[4 + i], argv[3 + i], ST_VALUE_LEN );
		}
		return;
	}
	// rpmusic <music> | default | reset | none
	if ( argc == 2 && !Q_stricmp( argv[0], "rpmusic" ) ) {
		s->action = ST_A_MUSIC;
		ST_SetDefaults( s );
		if ( !Q_stricmp( argv[1], "default" ) || !Q_stricmp( argv[1], "reset" ) ) {
			Q_strncpyz( s->values[0], "map default", ST_VALUE_LEN );
		} else if ( !Q_stricmp( argv[1], "none" ) ) {
			Q_strncpyz( s->values[0], "none", ST_VALUE_LEN );
		} else {
			Q_strncpyz( s->values[0], "play", ST_VALUE_LEN );
			Q_strncpyz( s->values[1], argv[1], ST_VALUE_LEN );
		}
		return;
	}
	// rpshader unmap <from>: the step with nothing to put instead
	if ( argc == 3 && !Q_stricmp( argv[0], "rpshader" ) && !Q_stricmp( argv[1], "unmap" ) && Q_stricmp( argv[2], "all" ) ) {
		s->action = ST_A_SHADER;
		Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
		s->values[1][0] = '\0';
		return;
	}
	// rpshader remap <from> <to> [<time offset>]
	if ( ( argc == 4 || argc == 5 ) && !Q_stricmp( argv[0], "rpshader" ) && !Q_stricmp( argv[1], "remap" ) ) {
		s->action = ST_A_SHADER;
		Q_strncpyz( s->values[0], argv[2], ST_VALUE_LEN );
		Q_strncpyz( s->values[1], argv[3], ST_VALUE_LEN );
		if ( argc == 5 )
			Q_strncpyz( s->values[2], argv[4], ST_VALUE_LEN );
		return;
	}
	s->action = ST_A_COMMAND;
	Q_strncpyz( s->values[0], cmd, ST_VALUE_LEN );
}

// what the manager sent, into the story: the first fills the step it was opened from if it's
// that kind, the rest go after it
static void ST_TakePicked( void ) {
	int from = st.pickStep;

	if ( from < 0 || from >= st.numSteps )
		from = st.numSteps - 1;
	ST_SelectStep( from );
	for ( int i = 0; i < st.numPicked; i++ ) {
		stStep_t step;

		ST_StepFromCommand( st.picked[i], &step );
		if ( i == 0 && from >= 0 && st.steps[from].action == step.action ) {
			step.enabled = st.steps[from].enabled;
			st.steps[from] = step;
			ST_Changed();
			continue;
		}
		if ( st.numSteps >= ST_MAX_STEPS ) {
			ST_Message( S_COLOR_RED "The story is full" );
			break;
		}
		ST_AddStep( step.action );
		st.steps[st.stepList.sel] = step;
	}
	ST_Message( va( S_COLOR_GREEN "%i step%s from the manager", st.numPicked, st.numPicked == 1 ? "" : "s" ) );
}

// every frame: once the manager has sent something, or was closed, back to the story
static void ST_PickFrame( void ) {
	if ( st.pick == ST_PICK_NONE )
		return;
	if ( ST_PickOpen() && !st.numPicked )
		return;
	CL_ModelManager_Close();
	CL_EffectManager_Close();
	CL_ShaderManager_Close();
	CL_NpcManager_Close();
	CL_SoundManager_Close();
	CL_AnimManager_Close();
	CL_Presets_Close();
	CL_SpecialMoves_Close();
	CL_ChatLog_Close();
	CL_Inventory_Close();
	CL_Inspect_Close();
	CL_Holster_Close();
	CL_Characters_Close();
	if ( st.pick == ST_PICK_LOCK || st.pick == ST_PICK_TRIGGER )
		CL_MapEditor_Close();
	// a world zone made: the step's, by its story name
	if ( st.pick == ST_PICK_WORLD ) {
		const char *name = CL_WorldItems_StoryPicked();

		st.pick = ST_PICK_NONE;
		if ( ST_Open() && st.pickStep >= 0 && st.pickStep < st.numSteps && ST_Watches( &st.steps[st.pickStep] ) ) {
			ST_SelectStep( st.pickStep );
			if ( name[0] ) {
				Q_strncpyz( st.steps[st.pickStep].values[1], name, ST_VALUE_LEN );
				ST_Changed();
				ST_Message( va( S_COLOR_GREEN "Picked %s", name ) );
			} else {
				ST_Message( S_COLOR_YELLOW "Nothing was saved in the world editor" );
			}
		}
		st.numPicked = 0;
		return;
	}
	// a trigger clicked: the step's
	if ( st.pick == ST_PICK_TRIGGER ) {
		st.pick = ST_PICK_NONE;
		if ( ST_Open() && st.numPicked && st.pickStep >= 0 && st.pickStep < st.numSteps && ST_Watches( &st.steps[st.pickStep] ) ) {
			ST_SelectStep( st.pickStep );
			Q_strncpyz( st.steps[st.pickStep].values[1], st.pickedTrigger, ST_VALUE_LEN );
			ST_Changed();
			ST_Message( va( S_COLOR_GREEN "Picked %s", st.pickedTrigger ) );
		}
		st.numPicked = 0;
		return;
	}
	// a typewriter's sound: only the sound, into the centre message
	if ( st.pick == ST_PICK_CENTER_SOUND ) {
		st.pick = ST_PICK_NONE;
		if ( ST_Open() && st.numPicked && st.pickStep >= 0 && st.pickStep < st.numSteps && st.steps[st.pickStep].action == ST_A_CENTER ) {
			stStep_t step;

			ST_StepFromCommand( st.picked[0], &step );
			ST_SelectStep( st.pickStep );
			if ( step.action == ST_A_SOUND ) {
				Q_strncpyz( st.steps[st.pickStep].values[7], step.values[0], ST_VALUE_LEN );
				ST_Changed();
				ST_Message( va( S_COLOR_GREEN "Typewriter sound: %s", step.values[0] ) );
			}
		}
		st.numPicked = 0;
		return;
	}
	st.pick = ST_PICK_NONE;
	// another tool opened from it stays
	if ( !( Key_GetCatcher() & KEYCATCH_ENGINETOOLS ) && ST_Open() && st.numPicked )
		ST_TakePicked();
	st.numPicked = 0;
}

void CL_Storyteller_Init( void ) {
	memset( &st, 0, sizeof( st ) );
	st.stepList.sel = -1;
	st.stepList.lastClickRow = -1;
	st.focus = ST_F_NONE;
}

// cgame is going away: map change, disconnect or vid_restart; the story stays, the play doesn't
void CL_Storyteller_Shutdown( void ) {
	CL_Storyteller_Close();
	ST_Stop( S_COLOR_YELLOW "Stopped: left the map" );
	// armed ones wait on their first step again, if the map is still theirs
	for ( int i = 0; i < stNumArmed; i++ )
		stArmed[i].run.running = qfalse;
	// who's where, and who watches, are the map's
	memset( &stFar, 0, sizeof( stFar ) );
	stFar.pollAsked = -1;
	memset( stWatchers, 0, sizeof( stWatchers ) );
	memset( stUses, 0, sizeof( stUses ) );
}

qboolean CL_Storyteller_Active( void ) {
	return st.open;
}

void CL_Storyteller_Frame( void ) {
	ST_VarsFrame();
	ST_PickFrame();
	ST_RunFrame();
	ST_FarFrame();
	ST_ReportFrame();
}

/*
===============================================================================

CONSOLE COMMAND

===============================================================================
*/

void CL_Storyteller_f( void ) {
	const char *arg = Cmd_Argv( 1 );

	if ( !arg[0] ) {
		if ( st.open )
			CL_Storyteller_Close();
		else
			ST_Open();
	} else if ( !Q_stricmp( arg, "close" ) ) {
		CL_Storyteller_Close();
	} else if ( !Q_stricmp( arg, "markers" ) ) {
		const char *to = Cmd_Argv( 2 );

		Cvar_SetValue( "cl_storyMarkers", !Q_stricmp( to, "on" ) ? 1 : !Q_stricmp( to, "off" ) ? 0 : !ST_MarkersOn() );
		Com_Printf( "Storyteller: markers %s\n", ST_MarkersOn() ? "on" : "off" );
	} else if ( !Q_stricmp( arg, "continue" ) ) {
		if ( !ST_AnyWaiting() )
			Com_Printf( "Storyteller: nothing is waiting for you\n" );
		ST_Continue();
	} else if ( !Q_stricmp( arg, "play" ) ) {
		if ( Cmd_Argc() >= 3 && !ST_Load( Cmd_Argv( 2 ) ) ) {
			Com_Printf( "Storyteller: no story called %s\n", Cmd_Argv( 2 ) );
			return;
		}
		ST_Run( 0 );
	} else if ( !Q_stricmp( arg, "stop" ) ) {
		if ( st.run.running )
			ST_Stop( S_COLOR_YELLOW "Stopped" );
	} else if ( !Q_stricmp( arg, "vars" ) ) {
		ST_Vars_f( (qboolean)!Q_stricmp( Cmd_Argv( 2 ), "clear" ) );
	} else if ( !Q_stricmp( arg, "load" ) && Cmd_Argc() >= 3 ) {
		if ( ST_Load( Cmd_Argv( 2 ) ) )
			Com_Printf( "Storyteller: loaded %s, %i steps\n", st.name, st.numSteps );
		else
			Com_Printf( "Storyteller: no story called %s\n", Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( arg, "save" ) && Cmd_Argc() >= 3 ) {
		const char *name = Cmd_Argv( 2 );
		for ( const char *c = name; *c; c++ ) {
			if ( !ST_NameChar( *c ) ) {
				Com_Printf( "Storyteller: names take letters, digits, _ and -\n" );
				return;
			}
		}
		if ( ST_Save( name ) )
			Com_Printf( "Storyteller: saved %s\n", name );
	} else if ( !Q_stricmp( arg, "open" ) && Cmd_Argc() >= 3 ) {
		// in a tab of its own, as the Load list does
		if ( !ST_LoadInTab( Cmd_Argv( 2 ) ) )
			Com_Printf( "Storyteller: couldn't open %s\n", Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( arg, "arm" ) && Cmd_Argc() >= 3 ) {
		const char *how = Cmd_Argv( 3 );
		// all: every story open in a tab
		const qboolean all = (qboolean)!Q_stricmp( Cmd_Argv( 2 ), "all" );

		// once, again for every time, or a number of times
		if ( !how[0] )
			all ? (void)ST_ArmAllTabs( 1 ) : ST_ArmSaved( Cmd_Argv( 2 ), 1 );
		else if ( !Q_stricmp( how, "again" ) )
			all ? (void)ST_ArmAllTabs( 0 ) : ST_ArmSaved( Cmd_Argv( 2 ), 0 );
		else if ( ST_IsNumber( how ) && atoi( how ) >= 1 )
			all ? (void)ST_ArmAllTabs( atoi( how ) ) : ST_ArmSaved( Cmd_Argv( 2 ), atoi( how ) );
		else
			Com_Printf( "Storyteller: arm it once, again (every time), or a number of times\n" );
	} else if ( !Q_stricmp( arg, "disarm" ) ) {
		const char *name = Cmd_Argv( 2 );
		const int i = ST_FindArmed( name );

		if ( !name[0] || !Q_stricmp( name, "all" ) ) {
			while ( stNumArmed )
				ST_Disarm( 0 );
			Com_Printf( "Storyteller: nothing is armed now\n" );
		} else if ( i < 0 ) {
			Com_Printf( "Storyteller: %s isn't armed\n", name );
		} else {
			ST_Disarm( i );
			Com_Printf( "Storyteller: %s disarmed\n", name );
		}
	} else if ( !Q_stricmp( arg, "armed" ) ) {
		Com_Printf( "Storyteller: %i armed\n", stNumArmed );
		for ( int i = 0; i < stNumArmed; i++ ) {
			const stArmed_t *a = &stArmed[i];
			Com_Printf( "  %s: %s, %s\n", a->name, ST_ArmedState( a ),
				ST_AtTrigger( &a->run, a->steps, a->numSteps ) ? "waiting" : "playing" );
		}
	} else if ( !Q_stricmp( arg, "list" ) ) {
		ST_RefreshStories();
		Com_Printf( "Storyteller: %i stor%s\n", st.numStories, st.numStories == 1 ? "y" : "ies" );
		for ( int i = 0; i < st.numStories; i++ )
			Com_Printf( "  %s\n", st.stories[i] );
	} else {
		Com_Printf( "usage: storyteller                  toggle the storyteller (bind a key to it)\n" );
		Com_Printf( "       storyteller play [name]      play the story, or load that one and play it\n" );
		Com_Printf( "       storyteller vars [clear]     the variables your stories have set (shared by them), or none\n" );
		Com_Printf( "       storyteller continue         go on past a \"wait for me\" step (bind a key to it)\n" );
		Com_Printf( "       storyteller stop             stop playing\n" );
		Com_Printf( "       storyteller load <name>      load a saved story\n" );
		Com_Printf( "       storyteller open <name>      open a saved story in a tab of its own\n" );
		Com_Printf( "       storyteller save <name>      save the story\n" );
		Com_Printf( "       storyteller list             list the saved stories\n" );
		Com_Printf( "       storyteller arm <name> [again|<times>]  arm a saved story: it plays when its first step\n" );
		Com_Printf( "                                    is set off, once, every time with again, or that many times\n" );
		Com_Printf( "       storyteller arm all [again|<times>]  arm every story open in a tab (those starting with a When)\n" );
		Com_Printf( "       storyteller disarm [name|all]  disarm one, or all\n" );
		Com_Printf( "       storyteller armed            list the armed stories\n" );
		Com_Printf( "       storyteller markers [on|off] where the armed stories wait, drawn on your screen\n" );
		Com_Printf( "       storyteller close            close the storyteller\n" );
	}
}

/*
===============================================================================

INPUT

===============================================================================
*/

static qboolean ST_InRect( float x, float y, float w, float h ) {
	if ( WG_PopupHover( st.cursorX, st.cursorY ) )
		return qfalse;
	return (qboolean)( st.cursorX >= x && st.cursorX < x + w && st.cursorY >= y && st.cursorY < y + h );
}

// binds don't run while the storyteller holds the keys, so honour the user's toggle bind here
static qboolean ST_IsToggleKey( int key ) {
	const char *binding;

	// a printable key belongs to the text box
	if ( st.focus != ST_F_NONE && key >= A_SPACE && key <= A_TILDE )
		return qfalse;
	binding = Key_GetBinding( key );
	return (qboolean)( VALIDSTRING( binding ) && !Q_stricmp( binding, ST_TOGGLE_CMD ) );
}

// the text being typed in, NULL if none
static char *ST_FocusText( int *size, stKind_t *kind ) {
	stStep_t *s;

	*kind = ST_K_TEXT;
	if ( st.focus == ST_F_SAVE_NAME ) {
		*size = sizeof( st.saveName );
		return st.saveName;
	}
	s = ST_SelectedStep();
	if ( st.focus < 0 || !s || st.focus >= ST_Def( s )->numFields || ST_Def( s )->fields[st.focus].kind == ST_K_CHOICE )
		return NULL;
	*size = ST_VALUE_LEN;
	*kind = ST_Def( s )->fields[st.focus].kind;
	return s->values[st.focus];
}

// the next text field of the step, or none past the last
static void ST_NextField( void ) {
	stStep_t *s = ST_SelectedStep();

	if ( !s || st.focus < 0 )
		return;
	for ( int i = st.focus + 1; i < ST_Def( s )->numFields; i++ ) {
		if ( ST_Def( s )->fields[i].kind != ST_K_CHOICE && ST_FieldShown( s, i ) ) {
			st.focus = i;
			return;
		}
	}
	st.focus = ST_F_NONE;
}

// a character the focused box takes
static qboolean ST_AllowChar( int ch ) {
	int size;
	stKind_t kind;

	if ( !ST_FocusText( &size, &kind ) || ch < ' ' || ch == '"' || ch > 126 )
		return qfalse;
	if ( st.focus == ST_F_SAVE_NAME )
		return ST_NameChar( ch );
	if ( kind == ST_K_NUMBER && !isdigit( ch ) && ch != '-' && ch != '.' )
		return qfalse;
	return qtrue;
}

static void ST_ListMove( stList_t *list, int count, int delta ) {
	if ( !count )
		return;
	list->sel = Com_Clampi( 0, count - 1, list->sel + delta );
}

void CL_Storyteller_KeyEvent( int key, qboolean down ) {
	int size;
	stKind_t kind;
	char *text;

	if ( !st.open || !down )
		return;

	if ( ST_IsToggleKey( key ) ) {
		CL_Storyteller_Close();
		return;
	}
	if ( WG_PopupKey( key ) )
		return;

	switch ( key ) {
	case A_MOUSE1:
		st.click = qtrue;
		st.clickX = st.cursorX;
		st.clickY = st.cursorY;
		return;
	case A_MWHEELUP:
		st.wheel -= 3;
		return;
	case A_MWHEELDOWN:
		st.wheel += 3;
		return;
	default:
		break;
	}

	text = ST_FocusText( &size, &kind );
	if ( text ) {
		const int edit = WG_EditKey( text, size, key, ST_AllowChar );

		if ( edit ) {
			if ( ( edit & WG_EDIT_CHANGED ) && st.focus != ST_F_SAVE_NAME )
				ST_Changed();
			return;
		}
		switch ( key ) {
		case A_ENTER:
		case A_KP_ENTER:
			if ( st.focus == ST_F_SAVE_NAME )
				ST_DoSave();
			else
				st.focus = ST_F_NONE;
			return;
		case A_TAB:
			if ( st.focus != ST_F_SAVE_NAME )
				ST_NextField();
			return;
		default:
			return;
		}
	}

	if ( st.popup == ST_POPUP_LOAD ) {
		switch ( key ) {
		case A_CURSOR_UP:
			ST_ListMove( &st.storyList, st.numStories, -1 );
			break;
		case A_CURSOR_DOWN:
			ST_ListMove( &st.storyList, st.numStories, 1 );
			break;
		case A_ENTER:
		case A_KP_ENTER:
			if ( st.storyList.sel >= 0 && st.storyList.sel < st.numStories && ST_LoadInTab( st.stories[st.storyList.sel] ) )
				st.popup = ST_POPUP_NONE;
			break;
		default:
			break;
		}
		return;
	}
	if ( st.popup != ST_POPUP_NONE )
		return;

	// the diagram scrolls with the arrows, as with the wheel; its steps are copied, cut, pasted
	// and deleted as the list's are, only the one shown
	if ( st.diagram ) {
		switch ( key ) {
		case A_CURSOR_UP:		st.dgScrollY -= 40.0f; return;
		case A_CURSOR_DOWN:		st.dgScrollY += 40.0f; return;
		case A_CURSOR_LEFT:		st.dgScrollX -= 60.0f; return;
		case A_CURSOR_RIGHT:	st.dgScrollX += 60.0f; return;
		case A_PAGE_UP:			st.dgScrollY -= 300.0f; return;
		case A_PAGE_DOWN:		st.dgScrollY += 300.0f; return;
		case A_HOME:			st.dgScrollX = st.dgScrollY = 0.0f; return;
		default:
			if ( st.dgSteps )
				return;
			break;
		}
	}

	switch ( key ) {
	case A_CURSOR_UP:
		if ( Key_IsDown( A_CTRL ) ) {
			ST_MoveStep( -1 );
		} else {
			ST_ClearMarks();
			ST_SelectStep( Com_Clampi( 0, st.numSteps - 1, st.stepList.sel - 1 ) );
		}
		break;
	case A_CURSOR_DOWN:
		if ( Key_IsDown( A_CTRL ) ) {
			ST_MoveStep( 1 );
		} else if ( st.numSteps ) {
			ST_ClearMarks();
			ST_SelectStep( Com_Clampi( 0, st.numSteps - 1, st.stepList.sel + 1 ) );
		}
		break;
	case A_DELETE:
		ST_DeleteStep();
		break;
	case A_LOW_C:
	case A_CAP_C:
		if ( Key_IsDown( A_CTRL ) )
			ST_CopySteps( qfalse );
		break;
	case A_LOW_X:
	case A_CAP_X:
		if ( Key_IsDown( A_CTRL ) )
			ST_CopySteps( qtrue );
		break;
	case A_LOW_V:
	case A_CAP_V:
		if ( Key_IsDown( A_CTRL ) )
			ST_PasteSteps();
		break;
	case A_LOW_A:
	case A_CAP_A:
		if ( Key_IsDown( A_CTRL ) ) {
			for ( int i = 0; i < st.numSteps; i++ )
				st.marked[i] = 1;
		}
		break;
	case A_ENTER:
	case A_KP_ENTER:
		if ( st.actionList.sel >= 0 && st.actionList.sel < st.numActionRows && !st.actionRows[st.actionList.sel].header
			&& ST_CanAdd( st.actionRows[st.actionList.sel].action ) )
			ST_AddRow( &st.actionRows[st.actionList.sel] );
		break;
	default:
		break;
	}
}

void CL_Storyteller_CharEvent( int ch ) {
	int size;
	stKind_t kind;
	char *text;

	if ( !st.open )
		return;
	if ( WG_PopupChar( ch ) )
		return;
	text = ST_FocusText( &size, &kind );
	if ( text && WG_EditChar( text, size, ch, ST_AllowChar ) && st.focus != ST_F_SAVE_NAME )
		ST_Changed();
}

void CL_Storyteller_MouseEvent( int dx, int dy ) {
	st.cursorX = Com_Clamp( 0, SCREEN_WIDTH, st.cursorX + dx );
	st.cursorY = Com_Clamp( 0, SCREEN_HEIGHT, st.cursorY + dy );
}

// escape backs out one level: a popup, a text box, then the storyteller
static void ST_DiagramBack( void );

void CL_Storyteller_Escape( void ) {
	if ( WG_PopupOpen() ) {
		WG_PopupClose();
		return;
	}
	if ( st.diagram && st.popup == ST_POPUP_NONE && st.focus != ST_F_NONE ) {
		st.focus = ST_F_NONE;
		return;
	}
	if ( st.diagram && st.popup == ST_POPUP_NONE ) {
		ST_DiagramBack();
		return;
	}
	if ( st.popup != ST_POPUP_NONE ) {
		st.popup = ST_POPUP_NONE;
		st.focus = ST_F_NONE;
	} else if ( st.focus != ST_F_NONE ) {
		st.focus = ST_F_NONE;
	} else {
		CL_Storyteller_Close();
	}
}

/*
===============================================================================

2D

===============================================================================
*/

static void ST_Fill( float x, float y, float w, float h, const float *color ) {
	re->SetColor( color );
	re->DrawStretchPic( x, y, w, h, 0, 0, 0, 0, cls.whiteShader );
	re->SetColor( NULL );
}

static void ST_Box( float x, float y, float w, float h, const float *fill ) {
	ST_Fill( x, y, w, h, fill );
	ST_Fill( x, y, w, 1, stBorder );
	ST_Fill( x, y + h - 1, w, 1, stBorder );
	ST_Fill( x, y, 1, h, stBorder );
	ST_Fill( x + w - 1, y, 1, h, stBorder );
}

static void ST_Text( float x, float y, const char *text, const float *color ) {
	re->Font_DrawString( (int)x, (int)y, text, color, st.font | STYLE_DROPSHADOW, -1, ST_TEXT_SCALE );
}

static float ST_TextWidth( const char *text ) {
	return (float)re->Font_StrLenPixels( text, st.font, ST_TEXT_SCALE );
}

static void ST_TextClipped( float x, float y, float w, const char *text, const float *color ) {
	char buf[MAX_STRING_CHARS];
	int len;

	Q_strncpyz( buf, text, sizeof( buf ) );
	len = strlen( buf );
	while ( len > 3 && ST_TextWidth( buf ) > w ) {
		len--;
		buf[len - 3] = '.';
		buf[len - 2] = '.';
		buf[len - 1] = '.';
		buf[len] = '\0';
	}
	ST_Text( x, y, buf, color );
}

// what was typed, colour codes shown rather than applied: each ^ is drawn on its own
static float ST_RawWidth( const char *text ) {
	char seg[MAX_STRING_CHARS];
	float w = 0;

	while ( *text ) {
		int len = 0;
		if ( *text == Q_COLOR_ESCAPE ) {
			w += ST_TextWidth( "^" );
			text++;
			continue;
		}
		while ( text[len] && text[len] != Q_COLOR_ESCAPE && len < (int)sizeof( seg ) - 1 ) {
			seg[len] = text[len];
			len++;
		}
		seg[len] = '\0';
		w += ST_TextWidth( seg );
		text += len;
	}
	return w;
}

static void ST_RawText( float x, float y, const char *text, const float *color ) {
	char seg[MAX_STRING_CHARS];

	while ( *text ) {
		int len = 0;
		if ( *text == Q_COLOR_ESCAPE ) {
			ST_Text( x, y, "^", color );
			x += ST_TextWidth( "^" );
			text++;
			continue;
		}
		while ( text[len] && text[len] != Q_COLOR_ESCAPE && len < (int)sizeof( seg ) - 1 ) {
			seg[len] = text[len];
			len++;
		}
		seg[len] = '\0';
		ST_Text( x, y, seg, color );
		x += ST_TextWidth( seg );
		text += len;
	}
}

// text broken into lines at spaces; returns how many lines it took. raw shows colour codes
static int ST_TextWrappedEx( float x, float y, float w, const char *text, const float *color, int maxLines, qboolean raw ) {
	char line[MAX_STRING_CHARS];
	int lines = 0;

	while ( *text && lines < maxLines ) {
		int len = 0, fit = 0;

		while ( text[len] && len < (int)sizeof( line ) - 1 ) {
			line[len] = text[len];
			line[len + 1] = '\0';
			if ( ( raw ? ST_RawWidth( line ) : ST_TextWidth( line ) ) > w )
				break;
			if ( text[len] == ' ' || !text[len + 1] )
				fit = len + 1;
			len++;
		}
		if ( !text[len] )
			fit = len;
		if ( !fit )
			fit = Q_max( len, 1 );
		Q_strncpyz( line, text, fit + 1 );
		if ( raw )
			ST_RawText( x, y + lines * ST_ROW_H, line, color );
		else
			ST_Text( x, y + lines * ST_ROW_H, line, color );
		lines++;
		text += fit;
		while ( *text == ' ' )
			text++;
	}
	return lines;
}

static int ST_TextWrapped( float x, float y, float w, const char *text, const float *color, int maxLines ) {
	return ST_TextWrappedEx( x, y, w, text, color, maxLines, qfalse );
}

// eats this frame's click if it landed in the rect
static qboolean ST_Clicked( float x, float y, float w, float h ) {
	if ( !st.click || st.clickX < x || st.clickX >= x + w || st.clickY < y || st.clickY >= y + h )
		return qfalse;
	st.click = qfalse;
	return qtrue;
}

static qboolean ST_Button( float x, float y, float w, const char *label, qboolean selected, qboolean enabled ) {
	const float *fill = selected ? stHighlight : ( enabled && ST_InRect( x, y, w, ST_CTRL_H ) ) ? stHoverBox : stPanelLight;

	ST_Box( x, y, w, ST_CTRL_H, fill );
	ST_Text( x + ( w - ST_TextWidth( label ) ) * 0.5f, y + 2, label, enabled ? stWhite : stDim );
	return (qboolean)( ST_Clicked( x, y, w, ST_CTRL_H ) && enabled );
}

static void ST_FieldStyle( wgStyle_t *style ) {
	style->font = st.font;
	style->scale = ST_TEXT_SCALE;
	style->lineH = ST_ROW_H;
	style->padX = 4.0f;
	style->padY = 2.0f;
	style->fill = stPanelFocus;
	style->border = stBorder;
	style->text = stWhite;
	style->dim = stDim;
}

// the shared - value + control, in the storyteller's look
static const wgStyle_t *ST_CtlStyle( void ) {
	static wgStyle_t style;

	ST_FieldStyle( &style );
	style.fill = stPanelLight;
	return &style;
}

// the mouse as the controls have it: the wheel's notches a step each (*wheel, the caller's)
static void ST_CtlMouse( wgMouse_t *m, int *wheel ) {
	const qboolean over = WG_PopupHover( st.cursorX, st.cursorY );

	*wheel = st.wheel > 0 ? 1 : st.wheel < 0 ? -1 : 0;
	m->cursorX = over ? -1.0f : st.cursorX;
	m->cursorY = over ? -1.0f : st.cursorY;
	m->click = &st.click;
	m->clickX = st.clickX;
	m->clickY = st.clickY;
	m->wheel = over ? NULL : wheel;
}

// a choice field's choices, by number
static const char *ST_ChoiceLabel( int i, void *ctx ) {
	return va( "%s", ST_Choice( (const char *)ctx, i ) );
}

// one of a field's '|' separated choices: - and + go round, the value opens the list
static qboolean ST_ChoiceCtl( float x, float y, float w, const char *choices, char *value ) {
	static char withOld[MAX_STRING_CHARS];
	int at, wheel;
	wgMouse_t m;

	// a value no longer offered (near a spot, in an older story) shows as it is, last
	if ( value[0] && Q_stricmp( ST_Choice( choices, ST_ChoiceIndex( choices, value ) ), value ) ) {
		Com_sprintf( withOld, sizeof( withOld ), "%s|%s", choices, value );
		choices = withOld;
	}
	at = ST_ChoiceIndex( choices, value );

	ST_CtlMouse( &m, &wheel );
	if ( !WG_Choice( ST_CtlStyle(), &m, x, y, w, ST_CTRL_H, &at, ST_NumChoices( choices ), ST_ChoiceLabel, (void *)choices, qtrue ) ) {
		if ( st.wheel && !wheel )
			st.wheel = 0;
		return qfalse;
	}
	if ( st.wheel && !wheel )
		st.wheel = 0;
	Q_strncpyz( value, ST_Choice( choices, at ), ST_VALUE_LEN );
	return qtrue;
}

// a whole number in min..max, stepped by one or typed
static qboolean ST_IntCtl( float x, float y, float w, int *n, int min, int max ) {
	float v = (float)*n;
	int wheel;
	wgMouse_t m;

	ST_CtlMouse( &m, &wheel );
	if ( !WG_NumberAt( n, ST_CtlStyle(), &m, x, y, w, ST_CTRL_H, &v, 1.0f, (float)min, (float)max, 1.0f, va( "%i", *n ) ) ) {
		if ( st.wheel && !wheel )
			st.wheel = 0;
		return qfalse;
	}
	if ( st.wheel && !wheel )
		st.wheel = 0;
	*n = Com_Clampi( min, max, (int)floorf( v + 0.5f ) );
	return qtrue;
}

// a text box; its height now, grown down while it's typed in and long
static float ST_TextBox( float x, float y, float w, char *text, qboolean focused, const char *placeholder ) {
	wgStyle_t style;

	ST_FieldStyle( &style );
	ST_Box( x, y, w, ST_CTRL_H, focused ? stPanelFocus : stPanelLight );
	WG_Field( &style, x, y, w, ST_CTRL_H, text, focused, placeholder, st.cursorX, st.cursorY );
	return WG_FieldHeight( &style, w, ST_CTRL_H, text, focused );
}

// a click in a text box: it's typed in, the cursor where it was clicked
static qboolean ST_TextBoxClicked( float x, float y, float w, float h, char *text ) {
	if ( !ST_Clicked( x, y, w, h ) )
		return qfalse;
	WG_FieldClick( text, st.clickX, st.clickY );
	return qtrue;
}

typedef void ( *stRowFunc_t )( int row, float x, float y, float w );

// returns the row double-clicked, -1 if none
static int ST_List( stList_t *list, int count, float x, float y, float w, float h, stRowFunc_t drawRow, const float *rowFill( int row ) ) {
	const int visible = (int)( h / ST_ROW_H );
	int row, picked = -1;

	if ( st.wheel && ST_InRect( x, y, w, h ) ) {
		list->scroll += st.wheel;
		st.wheel = 0;
	}
	// the selection brought into view when it moves, not again while the list is scrolled
	if ( list->sel != list->shownSel ) {
		list->shownSel = list->sel;
		if ( list->sel >= 0 && list->sel < list->scroll )
			list->scroll = list->sel;
		else if ( list->sel >= list->scroll + visible )
			list->scroll = list->sel - visible + 1;
	}
	list->scroll = Com_Clampi( 0, Q_max( 0, count - visible ), list->scroll );
	if ( count > visible ) {
		ST_Box( x, y, w, h, stPanelLight );
		WG_Scrollbar( x + w - WG_SCROLL_W - 1, y + 1, h - 2, count, visible, &list->scroll, st.cursorX, st.cursorY, &st.click, st.clickX, st.clickY );
		w -= WG_SCROLL_W + 1;
	}

	if ( ST_Clicked( x, y, w, h ) ) {
		row = list->scroll + (int)( ( st.clickY - y ) / ST_ROW_H );
		if ( row < count ) {
			if ( row == list->lastClickRow && cls.realtime - list->lastClickTime < ST_DOUBLECLICK_MS ) {
				list->lastClickTime = 0;
				picked = row;
			} else {
				list->lastClickRow = row;
				list->lastClickTime = cls.realtime;
			}
			list->sel = row;
		}
	}

	if ( count <= visible )
		ST_Box( x, y, w, h, stPanelLight );
	for ( int i = 0; i < visible; i++ ) {
		const float ry = y + i * ST_ROW_H;
		const float *fill;

		row = list->scroll + i;
		if ( row >= count )
			break;
		fill = rowFill ? rowFill( row ) : NULL;
		if ( row == list->sel )
			ST_Fill( x + 1, ry, w - 2, ST_ROW_H, stHighlight );
		else if ( fill )
			ST_Fill( x + 1, ry, w - 2, ST_ROW_H, fill );
		else if ( ST_InRect( x, ry, w, ST_ROW_H ) )
			ST_Fill( x + 1, ry, w - 2, ST_ROW_H, stHover );
		drawRow( row, x + 4, ry + 1, w - 8 );
	}
	return picked;
}

static void ST_DrawActionRow( int row, float x, float y, float w ) {
	const stActionRow_t *r = &st.actionRows[row];

	if ( r->header )
		ST_Text( x, y, va( S_COLOR_YELLOW "%s", r->header ), stWhite );
	else if ( ST_IsCondition( r->action ) && !ST_UnderWhen( st.steps, ST_InsertAt() ) )
		ST_TextClipped( x + 8, y, w - 8, va( S_COLOR_GREY "%s", ST_RowName( r ) ), stWhite );
	else
		ST_TextClipped( x + 8, y, w - 8, ST_RowName( r ), stWhite );
}

static void ST_DrawStepRow( int row, float x, float y, float w ) {
	const stStep_t *s = &st.steps[row];
	const float *color = !s->enabled ? stDim : ST_StepUsable( s ) ? stWhite : stAccent;
	char num[16];

	// not va(): building the step's command goes through it too
	Com_sprintf( num, sizeof( num ), "%i", row + 1 );
	const char *summary = ST_StepSummary( s );

	// inside an If, indented
	const float indent = 24.0f + Q_min( 6, ST_Depth( st.steps, row ) ) * 10.0f;

	ST_Text( x + 18 - ST_TextWidth( num ), y, num, stDim );
	if ( s->enabled && ST_IsCondition( s->action ) && !ST_UnderWhen( st.steps, row ) ) {
		ST_TextClipped( x + indent, y, w - indent, va( S_COLOR_RED "needs a When above: " S_COLOR_WHITE "%s", summary ), stWhite );
		return;
	}
	{
		const char *problem = ST_FlowProblem( st.steps, row );

		if ( problem ) {
			ST_TextClipped( x + indent, y, w - indent, va( S_COLOR_RED "%s: " S_COLOR_WHITE "%s", problem, summary ), stWhite );
			return;
		}
	}
	ST_TextClipped( x + indent, y, w - indent, s->enabled ? summary : va( "(off) %s", summary ),
		s->enabled && ( ST_IfLike( s->action ) || ST_BlockPart( s->action ) || ST_Opens( s->action ) || s->action == ST_A_GOBACK
		|| s->action == ST_A_MARK || s->action == ST_A_SETVAR ) && ST_StepUsable( s ) ? stAccent : color );
}

static const float *ST_StepFill( int row ) {
	if ( ST_RunHere() && row == st.run.pc )
		return stRunning;
	return st.marked[row] ? stMarked : NULL;
}

static void ST_DrawActions( void ) {
	const float listY = ST_TOP_Y + 14;
	const stActionRow_t *r;
	int picked;

	ST_Text( ST_ACTIONS_X, ST_TOP_Y, "Actions", stDim );
	picked = ST_List( &st.actionList, st.numActionRows, ST_ACTIONS_X, listY, ST_ACTIONS_W, ST_ACTIONS_H, ST_DrawActionRow, NULL );
	// headers aren't picked
	if ( st.actionList.sel >= 0 && st.actionList.sel < st.numActionRows && st.actionRows[st.actionList.sel].header
		&& st.actionList.sel + 1 < st.numActionRows )
		st.actionList.sel++;
	if ( picked >= 0 && !st.actionRows[picked].header && ST_CanAdd( st.actionRows[picked].action ) )
		ST_AddRow( &st.actionRows[picked] );

	if ( st.actionList.sel < 0 || st.actionList.sel >= st.numActionRows )
		return;
	r = &st.actionRows[st.actionList.sel];
	if ( r->header )
		return;
	const qboolean noWhen = (qboolean)( ST_IsCondition( r->action ) && !ST_UnderWhen( st.steps, ST_InsertAt() ) );

	if ( ST_Button( ST_ACTIONS_X, listY + ST_ACTIONS_H + 4, ST_ACTIONS_W, va( "Add \"%s\"", ST_RowName( r ) ), qfalse, (qboolean)!noWhen ) )
		ST_AddRow( r );
	ST_TextWrapped( ST_ACTIONS_X, listY + ST_ACTIONS_H + 24, ST_ACTIONS_W,
		noWhen ? va( S_COLOR_YELLOW "Goes under a When step: add one, then select it. " S_COLOR_GREY "%s", ST_RowDesc( r ) )
		: ST_RowDesc( r ), stDim, 7 );
}

static void ST_DrawSteps( void ) {
	const float listY = ST_TOP_Y + 14, by = listY + ST_STEPS_H + 4, bw = ( ST_STEPS_W - 20 ) / 6;
	stStep_t *s = ST_SelectedStep();
	int picked;

	ST_Text( ST_STEPS_X, ST_TOP_Y, va( "Story" S_COLOR_GREY "  %i step%s", st.numSteps, st.numSteps == 1 ? "" : "s" ), stWhite );
	if ( st.numSteps ) {
		const int before = st.stepList.sel;
		const qboolean ctrl = (qboolean)( Key_IsDown( A_CTRL ) != 0 ), shift = (qboolean)( Key_IsDown( A_SHIFT ) != 0 );
		int row = -1;

		// the row a click is on, before the list takes it
		if ( st.click && ST_InRect( ST_STEPS_X, listY, ST_STEPS_W - ( st.numSteps > (int)( ST_STEPS_H / ST_ROW_H ) ? WG_SCROLL_W + 1 : 0 ), ST_STEPS_H ) ) {
			row = st.stepList.scroll + (int)( ( st.clickY - listY ) / ST_ROW_H );
			if ( row >= st.numSteps )
				row = -1;
		}
		picked = ST_List( &st.stepList, st.numSteps, ST_STEPS_X, listY, ST_STEPS_W, ST_STEPS_H, ST_DrawStepRow, ST_StepFill );
		if ( st.stepList.sel != before )
			st.focus = ST_F_NONE;
		if ( row >= 0 && ctrl ) {
			// one more, or one less; the one selected before is one of them
			if ( before >= 0 && before < st.numSteps && before != row ) {
				qboolean any = qfalse;

				for ( int i = 0; i < st.numSteps && !any; i++ )
					any = (qboolean)( st.marked[i] != 0 );
				if ( !any )
					st.marked[before] = 1;
			}
			st.marked[row] = (byte)!st.marked[row];
			picked = -1;
		} else if ( row >= 0 && shift ) {
			// all of them from the last one clicked
			ST_ClearMarks();
			for ( int i = Q_min( st.anchor, row ); i <= Q_max( st.anchor, row ) && i < st.numSteps; i++ )
				st.marked[i] = 1;
			picked = -1;
		} else if ( row >= 0 ) {
			ST_ClearMarks();
			st.anchor = row;
		}
		// double-click plays from there
		if ( picked >= 0 )
			ST_Run( picked );
	} else {
		ST_Box( ST_STEPS_X, listY, ST_STEPS_W, ST_STEPS_H, stPanelLight );
		ST_TextWrapped( ST_STEPS_X + 8, listY + 8, ST_STEPS_W - 16,
			"A blank slate. Pick an action on the left and click Add, or double-click it: steps go after the selected one, and play from top to bottom.", stDim, 6 );
	}

	if ( ST_Button( ST_STEPS_X, by, bw, "Up", qfalse, (qboolean)( s && st.stepList.sel > 0 ) ) )
		ST_MoveStep( -1 );
	if ( ST_Button( ST_STEPS_X + bw + 4, by, bw, "Down", qfalse, (qboolean)( s && st.stepList.sel < st.numSteps - 1 ) ) )
		ST_MoveStep( 1 );
	if ( ST_Button( ST_STEPS_X + ( bw + 4 ) * 2, by, bw, "Copy", qfalse, (qboolean)( s != NULL ) ) )
		ST_CopySteps( qfalse );
	if ( ST_Button( ST_STEPS_X + ( bw + 4 ) * 3, by, bw, "Cut", qfalse, (qboolean)( s != NULL ) ) )
		ST_CopySteps( qtrue );
	if ( ST_Button( ST_STEPS_X + ( bw + 4 ) * 4, by, bw, stNumClip ? va( "Paste %i", stNumClip ) : "Paste", qfalse, (qboolean)( stNumClip > 0 ) ) )
		ST_PasteSteps();
	if ( ST_Button( ST_STEPS_X + ( bw + 4 ) * 5, by, bw, "Delete", qfalse, (qboolean)( s != NULL ) ) )
		ST_DeleteStep();
}

static void ST_DrawEdit( void ) {
	stStep_t *s = ST_SelectedStep();
	const stActionDef_t *def;
	const float fx = ST_EDIT_X + ST_EDIT_LABEL_W, fw = ST_EDIT_W - ST_EDIT_LABEL_W;
	float y = ST_TOP_Y + 14;
	const char *cmd, *error;
	qboolean local;

	if ( !s ) {
		ST_Text( ST_EDIT_X, ST_TOP_Y, "Step", stDim );
		return;
	}
	def = ST_Def( s );
	ST_Text( ST_EDIT_X, ST_TOP_Y, va( "Step %i" S_COLOR_GREY "  %s", st.stepList.sel + 1, ST_StepName( s ) ), stWhite );

	for ( int i = 0; i < def->numFields; y += ST_FieldShown( s, i ) ? ST_CTRL_H + 3 : 0, i++ ) {
		const stFieldDef_t *f = &def->fields[i];

		if ( !ST_FieldShown( s, i ) )
			continue;

		ST_Text( ST_EDIT_X, y + 2, ST_FieldLabel( s, i, f->label ), stDim );
		if ( f->kind == ST_K_CHOICE ) {
			// - and + for the one before and after, the value for the list of them all
			if ( ST_ChoiceCtl( fx, y, fw, f->choices, s->values[i] ) )
				ST_Changed();
			continue;
		}
		const float fh = ST_TextBox( fx, y, fw, s->values[i], (qboolean)( st.focus == i ), f->kind == ST_K_NUMBER ? "number" : "type here" );
		if ( ST_TextBoxClicked( fx, y, fw, fh, s->values[i] ) )
			st.focus = i;
	}

	// a player field: whoever set off the When before it, or used the world trigger
	{
		const int pf = ST_PlayerField( s );

		if ( pf >= 0 && ST_FieldShown( s, pf ) ) {
			const qboolean on = ST_IsBy( s->values[pf] );

			if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, on ? "To who set it off (the When before it)" : "To who set it off",
				on, qtrue ) && !on ) {
				Q_strncpyz( s->values[pf], "who set it off", ST_VALUE_LEN );
				ST_Changed();
			}
			y += ST_CTRL_H + 4;
		}
	}

	// a world thing used, or a walk-in zone: the one looked at or stood in, or from the map's story names
	if ( ST_Watches( s ) && ( ST_TriggerUse( s ) || ST_TriggerZone( s ) ) ) {
		const qboolean zone = ST_TriggerZone( s );
		const float bw = ( ST_EDIT_W - 8 ) / 3.0f;
		static char names[64][48];
		static char choices[64 * 48 + 16];
		static char picked[ST_VALUE_LEN];
		const int n = CL_WorldItems_Stories( names, 64, zone );

		if ( ST_Button( ST_EDIT_X, y, bw, zone ? "The one I stand in" : "The one I look at", qfalse, qtrue ) ) {
			const char *name = CL_WorldItems_AimedStory( zone );

			if ( name && name[0] ) {
				Q_strncpyz( s->values[1], name, ST_VALUE_LEN );
				ST_Changed();
			} else {
				ST_Message( name ? S_COLOR_YELLOW "It has no story name: give it one in the world editor (/world)"
					: zone ? S_COLOR_YELLOW "Stand in a walk-in world zone first (/world builds them)"
					: S_COLOR_YELLOW "Look at a world thing first, close enough to use it, or stand in its zone" );
			}
		}
		if ( n ) {
			Q_strncpyz( choices, "From the list", sizeof( choices ) );
			for ( int i = 0; i < n; i++ )
				Q_strcat( choices, sizeof( choices ), va( "|%s", names[i] ) );
			Q_strncpyz( picked, "From the list", sizeof( picked ) );
			if ( ST_ChoiceCtl( ST_EDIT_X + bw + 4, y, bw, choices, picked ) && Q_stricmp( picked, "From the list" ) ) {
				Q_strncpyz( s->values[1], picked, ST_VALUE_LEN );
				ST_Changed();
			}
		} else {
			ST_Button( ST_EDIT_X + bw + 4, y, bw, zone ? "No walk-in zones here" : "No story names here", qfalse, qfalse );
		}
		// a new one, made now in the world editor; back here once it's closed, picked
		static char newKind[32];
		qboolean make;

		// a world zone's is a walk-in zone; a thing used is picked: a zone, an object or a body
		if ( zone || !CL_WorldItems_Admin() ) {
			make = ST_Button( ST_EDIT_X + ( bw + 4 ) * 2, y, bw, "New in /world", qfalse, (qboolean)CL_WorldItems_Admin() );
			Q_strncpyz( newKind, zone ? "walk-in zone" : "zone", sizeof( newKind ) );
		} else {
			Q_strncpyz( newKind, "New in /world", sizeof( newKind ) );
			make = (qboolean)( ST_ChoiceCtl( ST_EDIT_X + ( bw + 4 ) * 2, y, bw, "New in /world|zone|object|container|body|body to search", newKind )
				&& Q_stricmp( newKind, "New in /world" ) );
		}
		if ( make ) {
			static char taken[128][48];
			char name[48];
			int k = 1, numTaken;
			qboolean used;

			// a free name: "zone" or "trigger" with a number no world thing here has
			numTaken = CL_WorldItems_Stories( taken, 64, qtrue );
			numTaken += CL_WorldItems_Stories( taken + numTaken, 64, qfalse );
			do {
				Com_sprintf( name, sizeof( name ), "%s%i", zone ? "zone" : "trigger", k++ );
				used = qfalse;
				for ( int i = 0; i < numTaken && !used; i++ )
					used = (qboolean)!Q_stricmp( taken[i], name );
			} while ( used );
			st.pick = ST_PICK_WORLD;
			st.pickStep = st.stepList.sel;
			st.numPicked = 0;
			CL_Storyteller_Close();
			CL_WorldItems_NewForStory( newKind, name );
			if ( !CL_WorldItems_StoryPicking() )
				st.pick = ST_PICK_NONE;
		}
		y += ST_CTRL_H + 4;
	}
	if ( ST_Watches( s ) && !ST_TriggerNear( s ) && !ST_TriggerChat( s ) && !ST_TriggerUse( s ) && !ST_TriggerZone( s ) ) {
		const qboolean door = ST_TriggerDoor( s );
		const float bw = ( ST_EDIT_W - 8 ) / 3.0f;

		if ( ST_Button( ST_EDIT_X + bw + 4, y, bw, "In the map", qfalse, qtrue ) )
			ST_StartTriggerPick( door ? 1 : 0 );
		if ( ST_Button( ST_EDIT_X, y, bw, door ? "I aim at" : "I stand in", qfalse, qtrue ) ) {
			const int m = door ? ST_AimedMover() : ST_TriggerHere();

			if ( m ) {
				Com_sprintf( s->values[1], ST_VALUE_LEN, "*%i", m );
				ST_Changed();
			} else {
				ST_Message( door ? S_COLOR_YELLOW "Aim at a door first" : S_COLOR_YELLOW "Stand in one of the map's triggers first" );
			}
		}
		if ( ST_Button( ST_EDIT_X + ( bw + 4 ) * 2, y, bw, "From a list", qfalse, qtrue ) )
			ST_OpenChoose( door ? ST_CHOOSE_DOOR : ST_CHOOSE_TRIGGER );
		y += ST_CTRL_H + 6;
	}
	if ( ST_Watches( s ) && ST_TriggerEffect( s ) ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, "Pick an effect in the map", qfalse, qtrue ) )
			ST_OpenChoose( ST_CHOOSE_EFFECT );
		y += ST_CTRL_H + 6;
	}

	if ( def->posField >= 0 && ST_FieldShown( s, def->posField ) ) {
		const float bw = ( ST_EDIT_W - 4 ) * 0.5f;
		if ( ST_Button( ST_EDIT_X, y, bw, "Where I stand", qfalse, qtrue ) ) {
			ST_FillHere( s );
			ST_Changed();
		}
		if ( ST_Button( ST_EDIT_X + bw + 4, y, bw, "Where I aim", qfalse, qtrue ) ) {
			if ( ST_FillAim( s ) )
				ST_Changed();
			else
				ST_Message( S_COLOR_YELLOW "Aim at a surface first" );
		}
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_MODEL || s->action == ST_A_EFFECT || s->action == ST_A_SCREEN || s->action == ST_A_SHADER ) {
		const char *label = s->action == ST_A_MODEL ? "Place it with the model manager"
			: s->action == ST_A_SHADER ? "Pick it with the shader manager" : "Pick it in the effect manager";

		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, label, qfalse, qtrue ) ) {
			ST_StartPick( s->action == ST_A_MODEL ? ST_PICK_MODEL : s->action == ST_A_SHADER ? ST_PICK_SHADER : ST_PICK_EFFECT );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_OVERLAY || s->action == ST_A_SKY ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, s->action == ST_A_OVERLAY ? "Pick it in the shader manager's Overlays" : "Set it in the shader manager's Sky tab", qfalse, qtrue ) ) {
			ST_StartPick( s->action == ST_A_OVERLAY ? ST_PICK_OVERLAY : ST_PICK_SKY );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_LOCK ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, "Pick it in the map editor's Locks tab", qfalse, qtrue ) ) {
			ST_StartPick( ST_PICK_LOCK );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( ST_Typewriter( s ) ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, "Pick its sound in the sound manager", qfalse, qtrue ) ) {
			ST_StartPick( ST_PICK_CENTER_SOUND );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_SOUND || s->action == ST_A_MUSIC ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, s->action == ST_A_SOUND ? "Pick it in the sound manager" : "Pick it in the music manager", qfalse, qtrue ) ) {
			ST_StartPick( s->action == ST_A_SOUND ? ST_PICK_SOUND : ST_PICK_MUSIC );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_NPC_WALK ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, "Pick the route", qfalse, qtrue ) )
			ST_OpenChoose( ST_CHOOSE_ROUTE );
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_NPC_SPAWN || s->action == ST_A_NPC_TELE || s->action == ST_A_NPC_CMD || s->action == ST_A_NPC_WALK ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, s->action == ST_A_NPC_SPAWN ? "Place it with the NPC manager" : "Pick it in the NPC manager", qfalse, qtrue ) ) {
			ST_StartPick( s->action == ST_A_NPC_SPAWN ? ST_PICK_NPC_SPAWN : ST_PICK_NPC_MANAGE );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( s->action == ST_A_CINEMATIC || s->action == ST_A_CAM_SHOT ) {
		if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, s->action == ST_A_CAM_SHOT ? "Open in the cinematic manager" : "Edit in the cinematic manager", qfalse, qtrue ) ) {
			// a new one gets a name of its own
			if ( !s->values[0][0] ) {
				Com_sprintf( s->values[0], ST_VALUE_LEN, "cinematic%i", st.stepList.sel + 1 );
				ST_Changed();
			}
			CL_RpCinematic_Edit( s->values[0], qtrue );
			return;
		}
		y += ST_CTRL_H + 6;
	}

	if ( ST_Button( ST_EDIT_X, y, ST_EDIT_W, s->enabled ? "Runs  (click to skip it)" : "Skipped  (click to run it)", (qboolean)!s->enabled, qtrue ) ) {
		s->enabled = (qboolean)!s->enabled;
		ST_Changed();
	}
	y += ST_CTRL_H + 8;

	// what it will do
	cmd = ST_StepCommand( s, &local, &error );
	if ( error ) {
		ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, va( S_COLOR_YELLOW "%s", error ), stWhite, 3 );
	} else if ( cmd ) {
		int lines;
		ST_Text( ST_EDIT_X, y, local ? "Runs:" : "Sends:", stDim );
		lines = ST_TextWrappedEx( ST_EDIT_X, y + ST_ROW_H, ST_EDIT_W, cmd, stWhite, 5, qtrue );
		cmd = ST_StepExtra( s, &local );
		if ( cmd ) {
			y += ST_ROW_H * ( lines + 1 ) + 4;
			ST_Text( ST_EDIT_X, y, "Then:", stDim );
			ST_TextWrappedEx( ST_EDIT_X, y + ST_ROW_H, ST_EDIT_W, cmd, stWhite, 2, qtrue );
		}
	} else if ( s->action == ST_A_TRIGGER ) {
		const int lines = ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, va( "%s, then goes on.", ST_TriggerSummary( s ) ), stDim, 3 );
		ST_TextWrapped( ST_EDIT_X, y + ( lines + 1 ) * ST_ROW_H, ST_EDIT_W, ST_TriggerDoor( s )
			? "Whoever opens it: your game can't see who used it."
			: ST_TriggerChat( s ) ? "Said in chat from when this step starts waiting, any of the words, | between them."
			: ST_TriggerUse( s ) ? "Used from when this step starts waiting: by you, or by anyone with this client. The world editor (/world) gives things their story names."
			: ST_Number( s, 8 ) > 0 ? "Someone in already counts from when the step starts. Players out of sight count too; NPCs only near you."
			: "Someone already in has to leave and come back. Players out of sight count too; NPCs only near you.", stDim, 3 );
	} else if ( s->action == ST_A_IF && ST_UnderWhen( st.steps, st.stepList.sel ) ) {
		const int lines = ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, va( "%s: the steps after it play, else the ones after its Else.", ST_IfSummary( s ) ), stDim, 3 );
		ST_TextWrapped( ST_EDIT_X, y + ( lines + 1 ) * ST_ROW_H, ST_EDIT_W, ST_IfWho( s )
			? "Who set off the When above it: a player's or an NPC's name, the whole of it or a part (three letters or more). End the If's steps with End if."
			: ST_TriggerChat( s )
			? "Said in chat since the story began playing. End the If's steps with End if."
			: ST_TriggerUse( s ) ? "Used since the story began playing. End the If's steps with End if."
			: "Looked at once, when the story gets to it; players out of sight count too, NPCs only near you. End the If's steps with End if.", stDim, 3 );
	} else if ( ST_IsCondition( s->action ) && !ST_UnderWhen( st.steps, st.stepList.sel ) ) {
		ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, S_COLOR_YELLOW "It goes under a When step: move it below one (Ctrl+Down), or add a When above it. Played as it is, the story stops here.", stWhite, 3 );
	} else if ( s->action == ST_A_ELSE || s->action == ST_A_ENDIF ) {
		ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, s->action == ST_A_ELSE ? "The steps from here to the End if play when the If was false."
			: "The If's steps end here; the story goes on either way.", stDim, 3 );
	} else if ( s->action == ST_A_WAIT ) {
		ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, va( "Waits %.1f seconds, then goes on.", ST_Number( s, 0 ) ), stDim, 2 );
	} else if ( s->action == ST_A_PAUSE ) {
		ST_TextWrapped( ST_EDIT_X, y, ST_EDIT_W, "Waits until you press Continue, or run /storyteller continue.", stDim, 3 );
	}
}

// the stories open: a tab each, the one shown with its close box, and one more
static void ST_DrawTabs( void ) {
	const float y = 29, w = 72;
	float x = ST_ACTIONS_X;

	for ( int i = 0; i < stNumTabs; i++ ) {
		const qboolean shown = (qboolean)( i == stActiveTab );
		const char *name = shown ? st.name : stTabs[i].name;
		const qboolean dirty = shown ? st.dirty : stTabs[i].dirty;
		const qboolean playing = (qboolean)( st.run.running && st.runTab == i );
		const char *label = va( "%s%i %s%s", playing ? S_COLOR_GREEN : "", i + 1, name[0] ? name : "new", dirty ? S_COLOR_YELLOW "*" : "" );

		if ( ST_Button( x, y, shown ? w - 14 : w, label, shown, qtrue ) && !shown ) {
			ST_ShowTab( i );
			return;
		}
		if ( shown ) {
			const qboolean asked = (qboolean)( st.confirmClose && cls.realtime - st.confirmClose < ST_CONFIRM_MS );

			if ( ST_Button( x + w - 12, y, 12, asked ? "?" : "x", asked, qtrue ) ) {
				if ( !st.dirty || asked ) {
					ST_CloseTab();
					return;
				}
				st.confirmClose = cls.realtime;
				ST_Message( S_COLOR_YELLOW "Not saved: click x again to close it anyway" );
			}
		}
		x += w + 4;
	}
	if ( stNumTabs < ST_MAX_TABS && ST_Button( x, y, 16, "+", qfalse, qtrue ) )
		ST_NewTab();
}

static void ST_DrawBar( void ) {
	const float y = ST_BUTTON_Y + 22;
	stStep_t *s = ST_SelectedStep();

	if ( ST_Button( ST_ACTIONS_X, y, 48, st.confirmNew && cls.realtime - st.confirmTime < ST_CONFIRM_MS ? "Sure?" : "New", qfalse, (qboolean)( st.numSteps > 0 ) ) ) {
		if ( !st.dirty || ( st.confirmNew && cls.realtime - st.confirmTime < ST_CONFIRM_MS ) ) {
			ST_New();
			st.confirmNew = qfalse;
			ST_Message( "New story" );
		} else {
			st.confirmNew = qtrue;
			st.confirmTime = cls.realtime;
			ST_Message( S_COLOR_YELLOW "Not saved: click again to start over anyway" );
		}
	}
	if ( ST_Button( ST_ACTIONS_X + 52, y, 48, "Save", qfalse, (qboolean)( st.numSteps > 0 ) ) )
		ST_OpenSave();
	if ( ST_Button( ST_ACTIONS_X + 104, y, 46, "Load", qfalse, qtrue ) )
		ST_OpenLoad();

	if ( !st.run.running ) {
		if ( ST_Button( ST_STEPS_X, y, 106, "Play", qfalse, (qboolean)( st.numSteps > 0 ) ) )
			ST_Run( 0 );
		if ( ST_Button( ST_STEPS_X + 112, y, 106, "Play from here", qfalse, (qboolean)( s != NULL ) ) )
			ST_Run( st.stepList.sel );
	} else {
		if ( ST_Button( ST_STEPS_X, y, 106, "Stop", qfalse, qtrue ) )
			ST_Stop( S_COLOR_YELLOW "Stopped" );
		if ( ST_Button( ST_STEPS_X + 112, y, 106, "Continue", (qboolean)st.run.waiting, (qboolean)st.run.waiting ) )
			ST_Continue();
	}
}

static void ST_DrawStoryRow( int row, float x, float y, float w ) {
	ST_TextClipped( x, y, w, st.stories[row], stWhite );
}

static void ST_OpenArmed( void ) {
	st.popup = ST_POPUP_ARMED;
	st.focus = ST_F_NONE;
	st.armedList.sel = stNumArmed ? 0 : -1;
	st.armedList.scroll = 0;
	st.armedList.lastClickRow = -1;
	if ( st.armTimes < 2 )
		st.armTimes = 2;
}

#define ST_MAX_ROUTES		256
static char stRoutes[ST_MAX_ROUTES][MAX_QPATH];
static int stNumRoutes;

static void ST_OpenChoose( stChoose_t kind ) {
	ST_ScanMap();
	st.chooseKind = kind;
	st.chooseList.sel = -1;
	st.chooseList.scroll = 0;
	st.chooseList.lastClickRow = -1;
	if ( kind == ST_CHOOSE_EFFECT ) {
		CL_EffectManager_RequestList();
		st.nextSend = Q_max( st.nextSend, cls.realtime + ST_CommandGap() );
	}
	// the routes saved, read once for the popup
	if ( kind == ST_CHOOSE_ROUTE ) {
		char **files;
		int count;

		files = FS_ListFiles( "npcmanager/routes", ".route", &count );
		stNumRoutes = 0;
		for ( int i = 0; i < count && stNumRoutes < ST_MAX_ROUTES; i++ )
			COM_StripExtension( files[i], stRoutes[stNumRoutes++], sizeof( stRoutes[0] ) );
		FS_FreeFileList( files );
	}
	st.popup = ST_POPUP_CHOOSE;
	st.focus = ST_F_NONE;
}

static int stChooseRows[ST_MAX_MAPENTS];

// what the choose popup lists now: indexes into the map's entities, or into RPMod's effect list
static int ST_ChooseRows( void ) {
	int count = 0;

	if ( st.chooseKind == ST_CHOOSE_EFFECT ) {
		for ( int i = 0; i < CL_EffectManager_NumActive() && count < ST_MAX_MAPENTS; i++ )
			stChooseRows[count++] = i;
		return count;
	}
	if ( st.chooseKind == ST_CHOOSE_ROUTE ) {
		for ( int i = 0; i < stNumRoutes && count < ST_MAX_MAPENTS; i++ )
			stChooseRows[count++] = i;
		return count;
	}
	for ( int i = 0; i < stMap.count; i++ ) {
		if ( stMap.ents[i].trigger == (qboolean)( st.chooseKind == ST_CHOOSE_TRIGGER ) )
			stChooseRows[count++] = i;
	}
	return count;
}

static void ST_DrawChooseRow( int row, float x, float y, float w ) {
	if ( st.chooseKind == ST_CHOOSE_ROUTE ) {
		ST_TextClipped( x, y, w, stRoutes[stChooseRows[row]], stWhite );
		return;
	}
	if ( st.chooseKind == ST_CHOOSE_EFFECT ) {
		const char *path;
		vec3_t org;
		int num;

		if ( CL_EffectManager_GetActive( stChooseRows[row], &num, &path, org ) )
			ST_TextClipped( x, y, w, va( "%i  %s" S_COLOR_GREY "  %i %i %i", num, path, ST_Round( org[0] ), ST_Round( org[1] ), ST_Round( org[2] ) ), stWhite );
		return;
	}
	const stMapEnt_t *e = &stMap.ents[stChooseRows[row]];
	vec3_t mid;

	VectorAdd( e->mins, e->maxs, mid );
	VectorScale( mid, 0.5f, mid );
	ST_TextClipped( x, y, w, va( "*%i  %s%s%s" S_COLOR_GREY "  at %i %i %i", e->model, e->classname, e->targetname[0] ? " " : "", e->targetname,
		ST_Round( mid[0] ), ST_Round( mid[1] ), ST_Round( mid[2] ) ), stWhite );
}

// the selected step takes the row picked
static void ST_ChooseApply( int row ) {
	stStep_t *s = ST_SelectedStep();

	// a route, for the walk
	if ( s && st.chooseKind == ST_CHOOSE_ROUTE ) {
		if ( s->action == ST_A_NPC_WALK ) {
			Q_strncpyz( s->values[1], stRoutes[stChooseRows[row]], ST_VALUE_LEN );
			ST_Changed();
		}
		return;
	}
	if ( !s || !ST_Watches( s ) )
		return;
	if ( st.chooseKind == ST_CHOOSE_EFFECT ) {
		const char *path;
		vec3_t org;
		int num;

		if ( !CL_EffectManager_GetActive( stChooseRows[row], &num, &path, org ) )
			return;
		Q_strncpyz( s->values[1], path, ST_VALUE_LEN );
		for ( int i = 0; i < 3; i++ )
			Com_sprintf( s->values[5 + i], ST_VALUE_LEN, "%i", ST_Round( org[i] ) );
	} else {
		Com_sprintf( s->values[1], ST_VALUE_LEN, "*%i", stMap.ents[stChooseRows[row]].model );
	}
	ST_Changed();
}

static void ST_DrawChoosePopup( void ) {
	static const char *titles[] = { "Pick a trigger", "Pick a door", "Pick an effect", "Pick a route" };
	const float x = ST_POPUP_X, y = 80, w = ST_POPUP_W, h = 320;
	const int count = ST_ChooseRows();
	int picked = -1;

	ST_Box( x, y, w, h, stPanelOpaque );
	ST_Text( x + 8, y + 8, va( "%s" S_COLOR_GREY "  %i", titles[st.chooseKind], count ), stWhite );
	if ( !count ) {
		ST_TextWrapped( x + 8, y + 30, w - 16, st.chooseKind == ST_CHOOSE_ROUTE
			? "No routes saved yet: make one in the NPC manager, Manage tab, Walk row, Route on map."
			: st.chooseKind == ST_CHOOSE_EFFECT
			? "Asking the server for the map's effects... If none come, put some there with the effect manager."
			: st.chooseKind == ST_CHOOSE_TRIGGER ? "This map has no triggers." : "This map has no doors.", stDim, 3 );
	} else {
		picked = ST_List( &st.chooseList, count, x + 8, y + 26, w - 16, h - 60, ST_DrawChooseRow, NULL );
	}
	if ( ST_Button( x + 8, y + h - 22, 80, "Pick", qfalse, (qboolean)( st.chooseList.sel >= 0 && st.chooseList.sel < count ) ) )
		picked = st.chooseList.sel;
	if ( ST_Button( x + w - 88, y + h - 22, 80, "Cancel", qfalse, qtrue ) )
		st.popup = ST_POPUP_NONE;
	if ( picked >= 0 && picked < count ) {
		ST_ChooseApply( picked );
		st.popup = ST_POPUP_NONE;
	}
}

static void ST_DrawArmedRow( int row, float x, float y, float w ) {
	const stArmed_t *a = &stArmed[row];

	ST_TextClipped( x, y, w, va( "%s" S_COLOR_GREY "  %s, %s", a->name, ST_ArmedState( a ), ST_AtTrigger( &a->run, a->steps, a->numSteps ) ? "waiting" : S_COLOR_GREEN "playing" ), stWhite );
}

static void ST_DrawArmedPopup( void ) {
	const float x = ST_POPUP_X, y = 80, w = ST_POPUP_W, h = 320;
	const char *why = ST_ArmProblem( st.steps, st.numSteps );
	const char *name = st.name[0] ? st.name : "unsaved story";
	const qboolean haveSel = (qboolean)( st.armedList.sel >= 0 && st.armedList.sel < stNumArmed );

	ST_Box( x, y, w, h, stPanelOpaque );
	ST_Text( x + 8, y + 8, va( "Armed stories" S_COLOR_GREY "  %i", stNumArmed ), stWhite );
	ST_TextWrapped( x + 8, y + 26, w - 16, va( "Arm %s: a copy of it plays by itself when its first step is set off.", name ), stDim, 2 );
	if ( why ) {
		ST_TextWrapped( x + 8, y + 54, w - 16, va( S_COLOR_YELLOW "Can't: %s", why ), stWhite, 2 );
	} else {
		const float bw = ( w - 20 ) * 0.5f;

		if ( ST_Button( x + 8, y + 54, bw, "Arm: once", qfalse, qtrue ) )
			ST_Arm( name, st.steps, st.numSteps, 1, qfalse );
		if ( ST_Button( x + 12 + bw, y + 54, bw, "Arm: every time", qfalse, qtrue ) )
			ST_Arm( name, st.steps, st.numSteps, 0, qfalse );
		// a number of times, set with - and + or typed
		ST_IntCtl( x + 8, y + 76, bw, &st.armTimes, 2, ST_MAX_ARM_TIMES );
		if ( ST_Button( x + 12 + bw, y + 76, bw, va( "Arm: %i times", st.armTimes ), qfalse, qtrue ) )
			ST_Arm( name, st.steps, st.numSteps, st.armTimes, qfalse );
	}
	// every story open in a tab, at once
	if ( stNumTabs > 1 ) {
		const float bw = ( w - 20 ) * 0.5f;

		if ( ST_Button( x + 8, y + h - 74, bw, va( "Arm all %i open: once", stNumTabs ), qfalse, qtrue ) )
			ST_ArmAllTabs( 1 );
		if ( ST_Button( x + 12 + bw, y + h - 74, bw, "Arm all open: every time", qfalse, qtrue ) )
			ST_ArmAllTabs( 0 );
	}

	if ( !stNumArmed )
		ST_Text( x + 8, y + 106, S_COLOR_GREY "Nothing armed yet", stWhite );
	else
		ST_List( &st.armedList, stNumArmed, x + 8, y + 104, w - 16, h - 162 - ( stNumTabs > 1 ? 24 : 0 ), ST_DrawArmedRow, NULL );
	ST_TextWrapped( x + 8, y + h - 52, w - 16, S_COLOR_GREY "A copy: arm it again after changing it. Disarmed when the map changes.", stWhite, 2 );

	if ( ST_Button( x + 8, y + h - 22, 80, "Disarm", qfalse, haveSel ) ) {
		ST_Message( va( "Disarmed %s", stArmed[st.armedList.sel].name ) );
		ST_Disarm( st.armedList.sel );
		if ( st.armedList.sel >= stNumArmed )
			st.armedList.sel = stNumArmed - 1;
	}
	if ( ST_Button( x + 92, y + h - 22, 80, "Disarm all", qfalse, (qboolean)( stNumArmed > 0 ) ) ) {
		while ( stNumArmed )
			ST_Disarm( 0 );
		st.armedList.sel = -1;
		ST_Message( "Nothing is armed now" );
	}
	if ( ST_Button( x + w - 88, y + h - 22, 80, "Close", qfalse, qtrue ) )
		st.popup = ST_POPUP_NONE;
}

static void ST_DrawPopup( void ) {
	const float x = ST_POPUP_X, w = ST_POPUP_W;

	if ( st.popup == ST_POPUP_ARMED ) {
		ST_DrawArmedPopup();
		return;
	}
	if ( st.popup == ST_POPUP_CHOOSE ) {
		ST_DrawChoosePopup();
		return;
	}

	if ( st.popup == ST_POPUP_SAVE ) {
		const float y = 180, h = 90;
		ST_Box( x, y, w, h, stPanelOpaque );
		ST_Text( x + 8, y + 8, "Save the story as", stWhite );
		const float fh = ST_TextBox( x + 8, y + 26, w - 16, st.saveName, (qboolean)( st.focus == ST_F_SAVE_NAME ), "name" );
		if ( ST_TextBoxClicked( x + 8, y + 26, w - 16, fh, st.saveName ) )
			st.focus = ST_F_SAVE_NAME;
		ST_Text( x + 8, y + 46, va( S_COLOR_GREY "In %s/, letters, digits, _ and -", ST_SAVE_DIR ), stWhite );
		if ( ST_Button( x + 8, y + h - 22, 80, "Save", qfalse, (qboolean)( st.saveName[0] != '\0' ) ) )
			ST_DoSave();
		if ( ST_Button( x + w - 88, y + h - 22, 80, "Cancel", qfalse, qtrue ) ) {
			st.popup = ST_POPUP_NONE;
			st.focus = ST_F_NONE;
		}
		return;
	}

	const float y = 80, h = 320;
	int picked;
	ST_Box( x, y, w, h, stPanelOpaque );
	ST_Text( x + 8, y + 8, va( "Load a story" S_COLOR_GREY "  %i saved", st.numStories ), stWhite );
	if ( !st.numStories ) {
		ST_TextWrapped( x + 8, y + 30, w - 16, va( "No stories saved yet: they go in %s/ in your game folder.", ST_SAVE_DIR ), stDim, 3 );
		picked = -1;
	} else {
		picked = ST_List( &st.storyList, st.numStories, x + 8, y + 26, w - 16, h - 60, ST_DrawStoryRow, NULL );
	}
	if ( st.dirty )
		ST_Text( x + 8, y + h - 44, S_COLOR_YELLOW "The story open now isn't saved", stWhite );
	if ( ST_Button( x + 8, y + h - 22, 80, "Load", qfalse, (qboolean)( st.storyList.sel >= 0 && st.storyList.sel < st.numStories ) ) )
		picked = st.storyList.sel;
	if ( ST_Button( x + w - 88, y + h - 22, 80, "Cancel", qfalse, qtrue ) )
		st.popup = ST_POPUP_NONE;
	if ( picked >= 0 && picked < st.numStories && ST_LoadInTab( st.stories[picked] ) )
		st.popup = ST_POPUP_NONE;
}

static const char *ST_RunStatus( const stRun_t *r, const stStep_t *steps, int numSteps ) {
	const stStep_t *s;

	if ( !r->running )
		return NULL;
	if ( cls.realtime < r->shotUntil )
		return va( S_COLOR_GREEN "Step %i/%i: the shot plays, %.1f s left", r->pc, numSteps, ( r->shotUntil - cls.realtime ) / 1000.0f );
	if ( r->pc >= numSteps )
		return S_COLOR_GREEN "Finishing";
	s = &steps[r->pc];
	if ( r->waiting )
		return va( S_COLOR_YELLOW "Waiting for you at step %i%s%s", r->pc + 1, s->values[0][0] ? ": " : "", s->values[0] );
	if ( s->action == ST_A_WAIT && r->stepStart ) {
		const float left = ST_Number( s, 0 ) - ( cls.realtime - r->stepStart ) / 1000.0f;
		return va( S_COLOR_GREEN "Step %i/%i: waiting %.1f s", r->pc + 1, numSteps, left > 0 ? left : 0.0f );
	}
	return va( S_COLOR_GREEN "Step %i/%i: %s", r->pc + 1, numSteps, ST_StepSummary( s ) );
}

static const char *ST_Status( void ) {
	int num;
	const stStep_t *steps = ST_RunSteps( &num );

	return ST_RunStatus( &st.run, steps, num );
}

/*
===============================================================================

MARKERS

Where the stories armed wait, and the shown story's "when someone comes": drawn in the
world on this screen only, with the story's name over each.

===============================================================================
*/

#define ST_MAX_MARKERS		48
#define ST_MAX_MARKER_LINES	800
#define ST_MARKER_HEIGHT	72.0f

static const byte stArmedColor[4]	= { 255, 170, 40, 255 };
static const byte stFiredColor[4]	= { 60, 230, 90, 255 };
static const byte stShownColor[4]	= { 70, 200, 255, 255 };

static struct {
	qboolean	haveView;
	vec3_t		viewOrg, viewAxis[3];
	float		fovX, fovY;
	int			numLines;
	int			count;
	vec3_t		top[ST_MAX_MARKERS];
	char		text[ST_MAX_MARKERS][MAX_QPATH * 2];
	byte		color[ST_MAX_MARKERS][4];
} stMark;

static qboolean ST_MarkersOn( void ) {
	static cvar_t *markers;

	if ( !markers )
		markers = Cvar_Get( "cl_storyMarkers", "1", CVAR_ARCHIVE_ND, "Draw where the stories armed wait, on the storyteller's screen" );
	return (qboolean)( markers->integer != 0 );
}

static void ST_Line( const vec3_t a, const vec3_t b, const byte *color ) {
	refEntity_t ent;
	vec3_t mid;

	if ( stMark.numLines >= ST_MAX_MARKER_LINES )
		return;
	stMark.numLines++;
	VectorAdd( a, b, mid );
	VectorScale( mid, 0.5f, mid );
	memset( &ent, 0, sizeof( ent ) );
	ent.reType = RT_LINE;
	VectorCopy( a, ent.origin );
	VectorCopy( b, ent.oldorigin );
	ent.radius = 0.5f + Distance( mid, stMark.viewOrg ) * 0.002f;
	ent.customShader = cls.whiteShader;
	memcpy( ent.shaderRGBA, color, sizeof( ent.shaderRGBA ) );
	ent.renderfx = RF_NOSHADOW;
	re->AddRefEntityToScene( &ent );
}

// the trigger of a step drawn, its name to go at *top; qfalse if it can't be told where
static qboolean ST_DrawTrigger( const stStep_t *s, const byte *color, vec3_t top ) {
	vec3_t mins, maxs;

	// what's said, or a use, is nowhere
	if ( ST_TriggerChat( s ) || ST_TriggerUse( s ) )
		return qfalse;

	if ( ST_TriggerNear( s ) ) {
		// a ring on the floor round the spot, and one over it, posts between
		const float radius = ST_Number( s, 4 ) > 0 ? ST_Number( s, 4 ) : 96.0f;
		vec3_t pos, prev[2];

		if ( !ST_HavePos( s ) || !s->values[5][0] )
			return qfalse;
		ST_GetPos( s, pos );
		pos[2] -= ST_GROUND_HEIGHT;
		for ( int i = 0; i <= 32; i++ ) {
			const float a = i * ( M_PI * 2.0f / 32.0f );
			vec3_t p[2];

			for ( int h = 0; h < 2; h++ ) {
				VectorSet( p[h], pos[0] + cosf( a ) * radius, pos[1] + sinf( a ) * radius, pos[2] + 2.0f + h * ST_MARKER_HEIGHT );
				if ( i )
					ST_Line( prev[h], p[h], color );
				VectorCopy( p[h], prev[h] );
			}
			if ( i % 8 == 0 )
				ST_Line( p[0], p[1], color );
		}
		VectorSet( top, pos[0], pos[1], pos[2] + ST_MARKER_HEIGHT + 8.0f );
		return qtrue;
	}

	// a box round the map's trigger, door or button, or a walk-in world zone
	if ( ST_TriggerZone( s ) ) {
		if ( !CL_WorldItems_ZoneBox( s->values[1], mins, maxs ) )
			return qfalse;
	} else {
		const int model = ST_ModelNum( s->values[1] );
		qboolean found = qfalse;

		for ( int i = 0; i < stMap.count && !found; i++ ) {
			if ( stMap.ents[i].model == model ) {
				VectorCopy( stMap.ents[i].mins, mins );
				VectorCopy( stMap.ents[i].maxs, maxs );
				found = qtrue;
			}
		}
		if ( !found )
			return qfalse;
	}
	{
		// its twelve edges, between its eight corners
		static const int edges[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 },
			{ 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
		vec3_t corners[8];

		for ( int i = 0; i < 8; i++ )
			VectorSet( corners[i], ( i & 1 ) ? maxs[0] : mins[0], ( i & 2 ) ? maxs[1] : mins[1], ( i & 4 ) ? maxs[2] : mins[2] );
		for ( int i = 0; i < 12; i++ )
			ST_Line( corners[edges[i][0]], corners[edges[i][1]], color );
	}
	VectorSet( top, ( mins[0] + maxs[0] ) * 0.5f, ( mins[1] + maxs[1] ) * 0.5f, maxs[2] + 8.0f );
	return qtrue;
}

static void ST_AddMarker( const stStep_t *s, const byte *color, const char *text ) {
	if ( stMark.count >= ST_MAX_MARKERS || !ST_DrawTrigger( s, color, stMark.top[stMark.count] ) )
		return;
	Q_strncpyz( stMark.text[stMark.count], text, sizeof( stMark.text[0] ) );
	memcpy( stMark.color[stMark.count], color, 4 );
	stMark.count++;
}

// the cgame's main view, about to be drawn: the markers go in it
void CL_Storyteller_AddToScene( const refdef_t *fd ) {
	if ( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) )
		return;
	stMark.haveView = qfalse;
	stMark.count = 0;
	stMark.numLines = 0;
	if ( !ST_MarkersOn() || cls.state != CA_ACTIVE || CL_RpCinematic_Active() )
		return;
	stMark.haveView = qtrue;
	VectorCopy( fd->vieworg, stMark.viewOrg );
	for ( int i = 0; i < 3; i++ )
		VectorCopy( fd->viewaxis[i], stMark.viewAxis[i] );
	stMark.fovX = fd->fov_x;
	stMark.fovY = fd->fov_y;
	ST_ScanMap();

	// the stories armed: where they wait, or have been set off
	for ( int i = 0; i < stNumArmed; i++ ) {
		const stArmed_t *a = &stArmed[i];
		const qboolean fired = (qboolean)( a->run.running && !ST_AtTrigger( &a->run, a->steps, a->numSteps ) );

		if ( Q_stricmp( a->map, cl.mapname ) )
			continue;
		for ( int j = 0; j < a->numSteps; j++ ) {
			if ( !a->steps[j].enabled )
				continue;
			if ( a->steps[j].action == ST_A_TRIGGER ) {
				ST_AddMarker( &a->steps[j], fired ? stFiredColor : stArmedColor, va( "%s%s" S_COLOR_GREY "  %s%s", fired ? S_COLOR_GREEN : S_COLOR_YELLOW,
					a->name, fired ? "playing" : "waiting", a->limit ? va( ", %i of %i played", a->times, a->limit ) : "" ) );
			}
			break;
		}
	}
	// the story shown, while it's being made or played
	if ( st.open || ST_RunHere() ) {
		for ( int i = 0; i < st.numSteps; i++ ) {
			if ( st.steps[i].enabled && ST_Watches( &st.steps[i] ) )
				ST_AddMarker( &st.steps[i], stShownColor, va( S_COLOR_CYAN "%s" S_COLOR_GREY "  step %i", st.name[0] ? st.name : "this story", i + 1 ) );
		}
	}
}

static qboolean ST_Project( const vec3_t point, float *x, float *y ) {
	vec3_t d;
	float forward;

	VectorSubtract( point, stMark.viewOrg, d );
	forward = DotProduct( d, stMark.viewAxis[0] );
	if ( forward < 4.0f )
		return qfalse;
	*x = SCREEN_WIDTH * 0.5f * ( 1.0f - DotProduct( d, stMark.viewAxis[1] ) / forward / tanf( DEG2RAD( stMark.fovX * 0.5f ) ) );
	*y = SCREEN_HEIGHT * 0.5f * ( 1.0f - DotProduct( d, stMark.viewAxis[2] ) / forward / tanf( DEG2RAD( stMark.fovY * 0.5f ) ) );
	return qtrue;
}

// the stories' names over their markers
static void ST_DrawMarkerLabels( void ) {
	if ( !stMark.haveView || ( Key_GetCatcher() & ( KEYCATCH_UI | KEYCATCH_CONSOLE ) ) )
		return;
	for ( int i = 0; i < stMark.count; i++ ) {
		float x, y, w;

		if ( !ST_Project( stMark.top[i], &x, &y ) || x < 0 || x > SCREEN_WIDTH || y < 0 || y > SCREEN_HEIGHT )
			continue;
		w = ST_TextWidth( stMark.text[i] );
		ST_Fill( x - w * 0.5f - 3, y - 7, w + 6, 14, stPanel );
		ST_Text( x - w * 0.5f, y - 6, stMark.text[i], stWhite );
	}
}

// while playing with the panel closed: where the story is, and how to go on
// a story's line at the top; how tall it was
static float ST_DrawRunLine( float y, const char *label, const char *status, qboolean waiting ) {
	ST_Fill( 160, y, 320, waiting ? 30 : 17, stPanel );
	ST_TextClipped( 166, y + 2, 308, va( "%s: %s", label, status ), stWhite );
	if ( waiting ) {
		const int key = Key_GetKey( ST_TOGGLE_CMD " continue" );
		ST_TextClipped( 166, y + 15, 308, key >= 0 ? va( S_COLOR_GREY "Press %s to go on", Key_KeynumToString( key ) )
			: S_COLOR_GREY "/storyteller continue goes on (bind a key to it)", stWhite );
	}
	return waiting ? 32.0f : 19.0f;
}

// while playing with the panel closed: where the stories are, and how to go on. Armed ones
// show once set off
static void ST_DrawPlaying( void ) {
	const char *status = ST_Status();
	float y = 4;

	if ( Key_GetCatcher() & ( KEYCATCH_UI | KEYCATCH_CONSOLE ) )
		return;
	if ( status )
		y += ST_DrawRunLine( y, "Storyteller", status, st.run.waiting );
	for ( int i = 0; i < stNumArmed; i++ ) {
		const stArmed_t *a = &stArmed[i];

		if ( !a->run.running || ST_AtTrigger( &a->run, a->steps, a->numSteps ) )
			continue;
		status = ST_RunStatus( &a->run, a->steps, a->numSteps );
		if ( status )
			y += ST_DrawRunLine( y, a->name, status, a->run.waiting );
	}
}

/*
===============================================================================

DIAGRAM

The story as blocks, top to bottom: a When as an event, an If splitting into its yes and its no
side by side and joining again at its End if, a Play story as a link to the story it plays.

===============================================================================
*/

static float stDgW = 150.0f;		// a block's width: narrower beside the panel, so an If's two sides fit between
#define ST_DG_W			stDgW
#define ST_DG_H			18.0f
#define ST_DG_GAP		10.0f		// the line between two
#define ST_DG_SIDE		16.0f		// between an If's two sides
#define ST_DG_TOP		64.0f		// what of the screen it has
#define ST_DG_BOTTOM	440.0f

static vec4_t stDgWhen		= { 0.16f, 0.46f, 0.26f, 0.95f };
static vec4_t stDgIf		= { 0.58f, 0.42f, 0.1f, 0.95f };
static vec4_t stDgPlay		= { 0.42f, 0.22f, 0.58f, 0.95f };
static vec4_t stDgWait		= { 0.26f, 0.26f, 0.26f, 0.95f };
static vec4_t stDgStep		= { 0.15f, 0.27f, 0.42f, 0.95f };
static vec4_t stDgOff		= { 0.12f, 0.12f, 0.12f, 0.85f };
static vec4_t stDgEnds		= { 0.08f, 0.08f, 0.08f, 0.95f };
static vec4_t stDgLine		= { 0.7f, 0.7f, 0.7f, 0.9f };
static vec4_t stDgYes		= { 0.45f, 0.9f, 0.5f, 1.0f };
static vec4_t stDgNo		= { 1.0f, 0.55f, 0.45f, 1.0f };

#define ST_DG_DRAG_PX	4.0f		// held down and moved this far, it's a drag
#define ST_DG_DROP_PX	36.0f		// a place to drop is found this near
#define ST_MAX_SLOTS	( ST_MAX_STEPS * 2 + 8 )

// the places a step can be dropped, between the blocks as they're drawn: where in the story, and
// for an If's empty no side, the Else it needs first (-1 none)
static struct {
	float	x, y;
	int		at, elseAt;
} stSlots[ST_MAX_SLOTS];
static int stNumSlots;

// the part of the screen the diagram shows in: between the panel's two sides when it's up
static float stDgLeft = 16.0f, stDgRight = SCREEN_WIDTH - 16.0f;

static void ST_DgSlot( float x, float y, int at, int elseAt ) {
	if ( stNumSlots >= ST_MAX_SLOTS )
		return;
	stSlots[stNumSlots].x = x;
	stSlots[stNumSlots].y = y;
	stSlots[stNumSlots].at = at;
	stSlots[stNumSlots++].elseAt = elseAt;
}

// a rect, cut to the diagram's part of the screen
static void ST_DgFill( float x, float y, float w, float h, const float *color ) {
	if ( y < ST_DG_TOP ) {
		h -= ST_DG_TOP - y;
		y = ST_DG_TOP;
	}
	if ( y + h > ST_DG_BOTTOM )
		h = ST_DG_BOTTOM - y;
	if ( h > 0.0f && w > 0.0f )
		ST_Fill( x, y, w, h, color );
}

static qboolean ST_DgShown( float y, float h ) {
	return (qboolean)( y >= ST_DG_TOP && y + h <= ST_DG_BOTTOM );
}

// an If's Else and End if at its depth: no Else -1, no End if the end of the range
static void ST_DgBranch( const stStep_t *steps, int to, int i, int *elseAt, int *endAt ) {
	int depth = 0;

	*elseAt = -1;
	*endAt = to;
	for ( int k = i + 1; k < to; k++ ) {
		if ( !steps[k].enabled )
			continue;
		if ( steps[k].action == ST_A_IF ) {
			depth++;
		} else if ( steps[k].action == ST_A_ENDIF ) {
			if ( !depth ) {
				*endAt = k;
				return;
			}
			depth--;
		} else if ( steps[k].action == ST_A_ELSE && !depth && *elseAt < 0 ) {
			*elseAt = k;
		}
	}
}

// the steps that are the shape, not blocks
static qboolean ST_DgJoint( const stStep_t *s ) {
	return (qboolean)( s->enabled && ( s->action == ST_A_ELSE || s->action == ST_A_ENDIF ) );
}

// how wide and tall from..to draws
static void ST_DgMeasure( const stStep_t *steps, int from, int to, float *w, float *h ) {
	*w = 0.0f;
	*h = 0.0f;
	for ( int i = from; i < to; i++ ) {
		if ( ST_DgJoint( &steps[i] ) )
			continue;
		if ( steps[i].enabled && steps[i].action == ST_A_IF ) {
			int elseAt, endAt;
			float wy, hy, wn, hn;

			ST_DgBranch( steps, to, i, &elseAt, &endAt );
			ST_DgMeasure( steps, i + 1, elseAt >= 0 ? elseAt : endAt, &wy, &hy );
			ST_DgMeasure( steps, elseAt >= 0 ? elseAt + 1 : endAt, endAt, &wn, &hn );
			wy = Q_max( wy, ST_DG_W );
			wn = Q_max( wn, ST_DG_W );
			*w = Q_max( *w, Q_max( ST_DG_W, wy + ST_DG_SIDE + wn ) );
			*h += ST_DG_H + ST_DG_GAP * 3 + Q_max( hy, hn );
			i = endAt;
			continue;
		}
		*w = Q_max( *w, ST_DG_W );
		*h += ST_DG_H + ST_DG_GAP;
	}
}

static const float *ST_DgColor( const stStep_t *s ) {
	if ( !s->enabled )
		return stDgOff;
	switch ( s->action ) {
	case ST_A_TRIGGER:		return stDgWhen;
	case ST_A_IF:			return stDgIf;
	case ST_A_PLAYSTORY:	return stDgPlay;
	case ST_A_ASKROLL:		return stDgWhen;
	case ST_A_WAIT:
	case ST_A_PAUSE:		return stDgWait;
	default:				return stDgStep;
	}
}

// a block: the step's line in it, picked or playing marked, clicked picks it or opens the story it plays
static void ST_DgBlock( const stStep_t *steps, int i, float cx, float y, qboolean own ) {
	const stStep_t *s = &steps[i];
	const float x = cx - ST_DG_W * 0.5f;
	const char *text = ST_StepSummary( s );
	const qboolean playing = (qboolean)( own && st.run.running && st.runTab == stActiveTab && st.run.pc == i );
	const qboolean picked = (qboolean)( own && st.stepList.sel == i );

	if ( !ST_DgShown( y, ST_DG_H ) ) {
		ST_DgFill( x, y, ST_DG_W, ST_DG_H, ST_DgColor( s ) );
		return;
	}
	ST_Fill( x, y, ST_DG_W, ST_DG_H, ST_DgColor( s ) );
	// a When's and an If's left edge marks what they are
	if ( s->enabled && ( s->action == ST_A_TRIGGER || s->action == ST_A_IF || s->action == ST_A_PLAYSTORY ) )
		ST_Fill( x, y, 3, ST_DG_H, stAccent );
	{
		const float *edge = playing ? stRunning : picked ? stHighlight : stBorder;
		const float t = playing || picked ? 2.0f : 1.0f;

		ST_Fill( x, y, ST_DG_W, t, edge );
		ST_Fill( x, y + ST_DG_H - t, ST_DG_W, t, edge );
		ST_Fill( x, y, t, ST_DG_H, edge );
		ST_Fill( x + ST_DG_W - t, y, t, ST_DG_H, edge );
	}
	ST_TextClipped( x + 6, y + 3, ST_DG_W - ( s->action == ST_A_PLAYSTORY ? 40 : 10 ), va( "%s%s", s->enabled ? "" : S_COLOR_GREY, text ), stWhite );
	if ( s->action == ST_A_PLAYSTORY )
		ST_Text( x + ST_DG_W - 30, y + 3, S_COLOR_YELLOW "open", stWhite );
	if ( ST_InRect( x, y, ST_DG_W, ST_DG_H ) && st.cursorX >= stDgLeft && st.cursorX <= stDgRight )
		Q_strncpyz( st.dgHover, va( "%i  %s", i + 1, text ), sizeof( st.dgHover ) );
	if ( own && st.marked[i] && !picked )
		ST_Fill( x + 2, y + 2, ST_DG_W - 4, ST_DG_H - 4, stMarked );
	if ( ST_Clicked( x, y, ST_DG_W, ST_DG_H ) ) {
		// a Play story's "open", or anywhere on one shown from it
		if ( s->action == ST_A_PLAYSTORY && s->values[0][0] && ( !own || st.clickX >= x + ST_DG_W - 34 ) ) {
			stStep_t *read = (stStep_t *)Z_Malloc( ST_MAX_STEPS * sizeof( stStep_t ), TAG_GENERAL, qfalse );
			int skipped;
			const int count = ST_ReadStory( s->values[0], read, ST_MAX_STEPS, &skipped );

			if ( count < 0 ) {
				Z_Free( read );
				ST_Message( va( S_COLOR_YELLOW "No story called %s", s->values[0] ) );
			} else {
				Q_strncpyz( st.dgName, s->values[0], sizeof( st.dgName ) );
				if ( st.dgSteps )
					Z_Free( st.dgSteps );
				st.dgSteps = read;
				st.dgNumSteps = count;
				st.dgScrollX = st.dgScrollY = 0.0f;
			}
		} else if ( own ) {
			// as in the list: Ctrl one more or one less, Shift all from the last one clicked; held
			// and moved, it's dragged
			const qboolean ctrl = (qboolean)( Key_IsDown( A_CTRL ) != 0 ), shift = (qboolean)( Key_IsDown( A_SHIFT ) != 0 );

			if ( ctrl ) {
				if ( st.stepList.sel >= 0 && st.stepList.sel < st.numSteps && st.stepList.sel != i ) {
					qboolean any = qfalse;

					for ( int k = 0; k < st.numSteps && !any; k++ )
						any = (qboolean)( st.marked[k] != 0 );
					if ( !any )
						st.marked[st.stepList.sel] = 1;
				}
				st.marked[i] = (byte)!st.marked[i];
			} else if ( shift ) {
				ST_ClearMarks();
				for ( int k = Q_min( st.anchor, i ); k <= Q_max( st.anchor, i ) && k < st.numSteps; k++ )
					st.marked[k] = 1;
			} else {
				st.dgClearOnUp = (qboolean)( st.marked[i] != 0 );
				if ( !st.marked[i] )
					ST_ClearMarks();
				st.anchor = i;
				st.dgDrag = 2;
				st.dgDragRow = i;
				st.dgPressX = st.clickX;
				st.dgPressY = st.clickY;
				st.dgDragging = qfalse;
			}
			ST_SelectStep( i );
		}
	}
}

// from..to drawn down from y, around cx; where it ends. An If's no side with no Else has elseAt,
// where the Else for it goes
static float ST_DgDraw( const stStep_t *steps, int from, int to, float cx, float y, qboolean own, int elseAt0 ) {
	if ( own )
		ST_DgSlot( cx, y - ST_DG_GAP * 0.5f, from, elseAt0 );
	for ( int i = from; i < to; i++ ) {
		if ( ST_DgJoint( &steps[i] ) )
			continue;
		if ( steps[i].enabled && steps[i].action == ST_A_IF ) {
			int elseAt, endAt;
			float wy, hy, wn, hn, total, lx, rx, top, yEnd, nEnd, merge;

			ST_DgBranch( steps, to, i, &elseAt, &endAt );
			ST_DgMeasure( steps, i + 1, elseAt >= 0 ? elseAt : endAt, &wy, &hy );
			ST_DgMeasure( steps, elseAt >= 0 ? elseAt + 1 : endAt, endAt, &wn, &hn );
			wy = Q_max( wy, ST_DG_W );
			wn = Q_max( wn, ST_DG_W );
			total = wy + ST_DG_SIDE + wn;
			lx = cx - total * 0.5f + wy * 0.5f;
			rx = cx + total * 0.5f - wn * 0.5f;

			ST_DgBlock( steps, i, cx, y, own );
			y += ST_DG_H;
			// down, across to both sides, and down to each
			ST_DgFill( cx, y, 1, ST_DG_GAP, stDgLine );
			ST_DgFill( lx, y + ST_DG_GAP, rx - lx + 1, 1, stDgLine );
			ST_DgFill( lx, y + ST_DG_GAP, 1, ST_DG_GAP, stDgLine );
			ST_DgFill( rx, y + ST_DG_GAP, 1, ST_DG_GAP, stDgLine );
			if ( ST_DgShown( y + ST_DG_GAP - 12, 12 ) ) {
				ST_Text( lx + 3, y + ST_DG_GAP - 1, "yes", stDgYes );
				ST_Text( rx + 3, y + ST_DG_GAP - 1, elseAt >= 0 ? "no" : "no: on", stDgNo );
			}
			top = y + ST_DG_GAP * 2;
			yEnd = ST_DgDraw( steps, i + 1, elseAt >= 0 ? elseAt : endAt, lx, top, own, -1 );
			nEnd = ST_DgDraw( steps, elseAt >= 0 ? elseAt + 1 : endAt, endAt, rx, top, own, elseAt >= 0 ? -1 : endAt );
			merge = top + Q_max( hy, hn );
			// each side down to where they join, and on
			ST_DgFill( lx, yEnd, 1, merge - yEnd + 1, stDgLine );
			ST_DgFill( rx, nEnd, 1, merge - nEnd + 1, stDgLine );
			ST_DgFill( lx, merge, rx - lx + 1, 1, stDgLine );
			ST_DgFill( cx, merge, 1, ST_DG_GAP, stDgLine );
			y = merge + ST_DG_GAP;
			if ( own )
				ST_DgSlot( cx, y - ST_DG_GAP * 0.5f, Q_min( endAt + 1, st.numSteps ), -1 );
			i = endAt;
			continue;
		}
		ST_DgBlock( steps, i, cx, y, own );
		ST_DgFill( cx, y + ST_DG_H, 1, ST_DG_GAP, stDgLine );
		y += ST_DG_H + ST_DG_GAP;
		if ( own )
			ST_DgSlot( cx, y - ST_DG_GAP * 0.5f, i + 1, -1 );
	}
	return y;
}

// the steps a block dragged takes: the picked ones when it's one of them, an If with all of it to
// its End if, else it alone; how many
static int ST_DgDragged( int i, int *rows ) {
	int count = 0;

	if ( st.marked[i] ) {
		for ( int k = 0; k < st.numSteps; k++ ) {
			if ( st.marked[k] )
				rows[count++] = k;
		}
		return count;
	}
	if ( st.steps[i].enabled && st.steps[i].action == ST_A_IF ) {
		int elseAt, endAt;

		ST_DgBranch( st.steps, st.numSteps, i, &elseAt, &endAt );
		endAt = Q_min( endAt, st.numSteps - 1 );
		for ( int k = i; k <= endAt; k++ )
			rows[count++] = k;
		return count;
	}
	rows[0] = i;
	return 1;
}

// steps moved to a place in the story, an Else put there first when it needs one
static void ST_DgMove( const int *rows, int count, int at, int elseAt ) {
	static stStep_t moved[ST_MAX_STEPS];	// too big for the stack
	qboolean inside = qtrue;

	if ( st.run.running && st.runTab == stActiveTab ) {
		ST_Message( S_COLOR_YELLOW "Stop the story to move its steps" );
		return;
	}
	// dropped by where they are: nothing to do
	for ( int k = 1; k < count; k++ ) {
		if ( rows[k] != rows[k - 1] + 1 )
			inside = qfalse;
	}
	if ( inside && at >= rows[0] && at <= rows[count - 1] + 1 && elseAt < 0 )
		return;
	if ( elseAt >= rows[0] && elseAt <= rows[count - 1] ) {
		ST_Message( S_COLOR_YELLOW "That's inside what's moved" );
		return;
	}
	for ( int k = 0; k < count; k++ )
		moved[k] = st.steps[rows[k]];
	for ( int k = count - 1; k >= 0; k-- ) {
		memmove( &st.steps[rows[k]], &st.steps[rows[k] + 1], ( st.numSteps - rows[k] - 1 ) * sizeof( st.steps[0] ) );
		st.numSteps--;
		if ( rows[k] < at )
			at--;
		if ( elseAt >= 0 && rows[k] < elseAt )
			elseAt--;
	}
	if ( elseAt >= 0 ) {
		memmove( &st.steps[elseAt + 1], &st.steps[elseAt], ( st.numSteps - elseAt ) * sizeof( st.steps[0] ) );
		memset( &st.steps[elseAt], 0, sizeof( st.steps[0] ) );
		st.steps[elseAt].action = ST_A_ELSE;
		st.steps[elseAt].enabled = qtrue;
		st.numSteps++;
		at = elseAt + 1;
	}
	at = Com_Clampi( 0, st.numSteps, at );
	memmove( &st.steps[at + count], &st.steps[at], ( st.numSteps - at ) * sizeof( st.steps[0] ) );
	memcpy( &st.steps[at], moved, count * sizeof( st.steps[0] ) );
	st.numSteps += count;
	ST_ClearMarks();
	if ( count > 1 ) {
		for ( int k = 0; k < count; k++ )
			st.marked[at + k] = 1;
	}
	ST_SelectStep( at + count - 1 );
	st.anchor = at;
	ST_Changed();
}

// the drop place nearest the mouse, -1 none near enough
static int ST_DgNearestSlot( void ) {
	float best = ST_DG_DROP_PX * ST_DG_DROP_PX;
	int found = -1;

	if ( st.cursorX < stDgLeft || st.cursorX > stDgRight || st.cursorY < ST_DG_TOP || st.cursorY > ST_DG_BOTTOM )
		return -1;
	for ( int k = 0; k < stNumSlots; k++ ) {
		const float dx = ( st.cursorX - stSlots[k].x ) * 0.5f, dy = st.cursorY - stSlots[k].y;

		if ( dx * dx + dy * dy < best ) {
			best = dx * dx + dy * dy;
			found = k;
		}
	}
	return found;
}

// what's held: moved far enough it's dragged, the place it would go marked; let go, it goes there
static void ST_DgDragFrame( void ) {
	int slot;

	if ( !st.dgDrag )
		return;
	if ( !st.dgDragging && ( fabsf( st.cursorX - st.dgPressX ) > ST_DG_DRAG_PX || fabsf( st.cursorY - st.dgPressY ) > ST_DG_DRAG_PX ) )
		st.dgDragging = qtrue;
	slot = st.dgDragging ? ST_DgNearestSlot() : -1;
	if ( Key_IsDown( A_MOUSE1 ) ) {
		if ( slot >= 0 ) {
			const float sx = stSlots[slot].x, sy = stSlots[slot].y;

			ST_Fill( sx - 50, sy - 1.5f, 100, 3, stAccent );
			if ( stSlots[slot].elseAt >= 0 )
				ST_Text( sx + 54, sy - 6, S_COLOR_YELLOW "the no side: an Else goes in", stWhite );
		}
		if ( st.dgDragging ) {
			const char *what = st.dgDrag == 1 ? ST_RowName( &st.actionRows[st.dgDragRow] ) : ST_StepSummary( &st.steps[st.dgDragRow] );

			ST_Box( st.cursorX + 10, st.cursorY + 6, 140, ST_DG_H, stDgStep );
			ST_TextClipped( st.cursorX + 14, st.cursorY + 9, 132, what, stWhite );
		}
		return;
	}
	// let go
	if ( st.dgDragging && slot >= 0 ) {
		if ( st.dgDrag == 1 && st.dgDragRow >= 0 && st.dgDragRow < st.numActionRows ) {
			int at = stSlots[slot].at;

			ST_ClearMarks();
			if ( stSlots[slot].elseAt >= 0 ) {
				ST_AddStepAt( ST_A_ELSE, stSlots[slot].elseAt );
				at = stSlots[slot].elseAt + 1;
			}
			ST_AddRowAt( &st.actionRows[st.dgDragRow], at );
		} else if ( st.dgDrag == 2 && st.dgDragRow >= 0 && st.dgDragRow < st.numSteps ) {
			int rows[ST_MAX_STEPS];
			const int count = ST_DgDragged( st.dgDragRow, rows );

			ST_DgMove( rows, count, stSlots[slot].at, stSlots[slot].elseAt );
		}
	} else if ( !st.dgDragging && st.dgDrag == 2 && st.dgClearOnUp ) {
		ST_ClearMarks();
	}
	st.dgDrag = 0;
	st.dgDragging = qfalse;
	st.dgClearOnUp = qfalse;
}

// beside the diagram: the actions to drag in, and the picked step's settings; their own clicks
static void ST_DrawDgPanel( void ) {
	const float listX = ST_ACTIONS_X, listY = ST_TOP_Y + 14;

	ST_Fill( 0, ST_DG_TOP - 24, stDgLeft - 4, ST_DG_BOTTOM - ST_DG_TOP + 26, stPanelOpaque );
	ST_Fill( stDgRight + 4, ST_DG_TOP - 24, SCREEN_WIDTH - stDgRight - 4, ST_DG_BOTTOM - ST_DG_TOP + 26, stPanelOpaque );
	// a press on an action: dragged into the diagram, or clicked as ever
	if ( st.click && ST_InRect( listX, listY, ST_ACTIONS_W - ( st.numActionRows > (int)( ST_ACTIONS_H / ST_ROW_H ) ? WG_SCROLL_W + 1 : 0 ), ST_ACTIONS_H ) ) {
		const int row = st.actionList.scroll + (int)( ( st.clickY - listY ) / ST_ROW_H );

		if ( row >= 0 && row < st.numActionRows && !st.actionRows[row].header && ST_CanAdd( st.actionRows[row].action ) ) {
			st.dgDrag = 1;
			st.dgDragRow = row;
			st.dgPressX = st.clickX;
			st.dgPressY = st.clickY;
			st.dgDragging = qfalse;
		}
	}
	ST_DrawActions();
	ST_DrawEdit();
}

static void ST_DiagramClose( void ) {
	if ( st.dgSteps )
		Z_Free( st.dgSteps );
	st.dgSteps = NULL;
	st.dgNumSteps = 0;
	st.dgName[0] = '\0';
	st.diagram = qfalse;
}

// from a story it plays back to the one shown, or out of the diagram
static void ST_DiagramBack( void ) {
	if ( st.dgSteps ) {
		Z_Free( st.dgSteps );
		st.dgSteps = NULL;
		st.dgNumSteps = 0;
		st.dgName[0] = '\0';
		st.dgScrollX = st.dgScrollY = 0.0f;
		return;
	}
	ST_DiagramClose();
}

static void ST_DrawDiagram( void ) {
	const qboolean own = (qboolean)( st.dgSteps == NULL );
	const qboolean panel = (qboolean)( own && st.dgPanel );
	const stStep_t *steps = own ? st.steps : st.dgSteps;
	const int numSteps = own ? st.numSteps : st.dgNumSteps;
	const float viewH = ST_DG_BOTTOM - ST_DG_TOP;
	const qboolean click = st.click;
	const int wheel = st.wheel;
	float w, h, cx, y, viewW;

	stDgLeft = panel ? ST_ACTIONS_X + ST_ACTIONS_W + 6 : 16.0f;
	stDgW = panel ? 104.0f : 150.0f;
	stDgRight = panel ? ST_EDIT_X - 6 : SCREEN_WIDTH - 16.0f;
	viewW = stDgRight - stDgLeft;
	stNumSlots = 0;
	// the panel's clicks and wheel are its own
	if ( panel && ( st.cursorX < stDgLeft || st.cursorX > stDgRight ) )
		st.wheel = 0;
	if ( panel && click && ( st.clickX < stDgLeft || st.clickX > stDgRight ) )
		st.click = qfalse;

	st.dgHover[0] = '\0';
	ST_Fill( 0, ST_DG_TOP - 24, SCREEN_WIDTH, ST_DG_BOTTOM - ST_DG_TOP + 26, stPanelOpaque );
	if ( panel ) {
		ST_TextClipped( stDgLeft, ST_DG_TOP - 20, viewW - 104, va( "Diagram of %s", st.name[0] ? st.name : "the story shown" ), stWhite );
		if ( ST_Button( stDgRight - 98, ST_DG_TOP - 22, 46, "Panel", qtrue, qtrue ) )
			st.dgPanel = qfalse;
		if ( ST_Button( stDgRight - 48, ST_DG_TOP - 22, 48, "Back", qfalse, qtrue ) ) {
			ST_DiagramBack();
			return;
		}
	} else {
		ST_TextClipped( ST_ACTIONS_X, ST_DG_TOP - 20, 200, own ? va( "Diagram of %s", st.name[0] ? st.name : "the story shown" )
			: va( "Diagram of %s" S_COLOR_GREY ", played by %s", st.dgName, st.name[0] ? st.name : "the story shown" ), stWhite );
		if ( own && ST_Button( SCREEN_WIDTH - 16 - 90 - 54, ST_DG_TOP - 22, 50, "Panel", qfalse, qtrue ) )
			st.dgPanel = qtrue;
		if ( ST_Button( SCREEN_WIDTH - 16 - 90, ST_DG_TOP - 22, 90, own ? "Back to steps" : "Back", qfalse, qtrue ) ) {
			ST_DiagramBack();
			return;
		}
	}

	ST_DgMeasure( steps, 0, numSteps, &w, &h );
	w = Q_max( w, ST_DG_W );
	h += ST_DG_H * 2 + ST_DG_GAP * 2;	// its start and end
	if ( st.wheel ) {
		st.dgScrollY += st.wheel * 12.0f;
		st.wheel = 0;
	}
	st.dgScrollX = Com_Clamp( 0.0f, Q_max( 0.0f, w - viewW ), st.dgScrollX );
	st.dgScrollY = Com_Clamp( 0.0f, Q_max( 0.0f, h - viewH + 20.0f ), st.dgScrollY );
	cx = w <= viewW ? ( stDgLeft + stDgRight ) * 0.5f : stDgLeft + w * 0.5f - st.dgScrollX;
	y = ST_DG_TOP + 6.0f - st.dgScrollY;

	// its start: how it begins, armed or played
	if ( ST_DgShown( y, ST_DG_H ) ) {
		ST_Box( cx - 60, y, 120, ST_DG_H, stDgEnds );
		ST_Text( cx - ST_TextWidth( "Start" ) * 0.5f, y + 3, "Start", stWhite );
	}
	ST_DgFill( cx, y + ST_DG_H, 1, ST_DG_GAP, stDgLine );
	y += ST_DG_H + ST_DG_GAP;
	if ( !numSteps && ST_DgShown( y, ST_DG_H ) )
		ST_Text( cx - 60, y + 3, S_COLOR_GREY "No steps yet", stWhite );
	y = ST_DgDraw( steps, 0, numSteps, cx, y, own, -1 );
	if ( ST_DgShown( y, ST_DG_H ) ) {
		ST_Box( cx - 60, y, 120, ST_DG_H, stDgEnds );
		ST_Text( cx - ST_TextWidth( "End" ) * 0.5f, y + 3, "End", stWhite );
	}

	// what's under the mouse, whole, and how to get about: on the title's row, or with the panel
	// up, under the diagram
	{
		const char *help = own ? S_COLOR_GREY "Wheel or arrows scroll. Click a step to pick it, Ctrl/Shift+click several, drag to move it (an If with all of it); "
			"Panel drags actions in. Ctrl+C/X/V, Del. Esc goes back." : S_COLOR_GREY "Wheel or arrows to scroll. Click a Play story to open its story. Esc goes back.";

		if ( panel )
			ST_TextClipped( stDgLeft, ST_DG_BOTTOM + 2, viewW, st.dgHover[0] ? st.dgHover : help, stWhite );
		else
			ST_TextClipped( ST_ACTIONS_X + 210, ST_DG_TOP - 20, SCREEN_WIDTH - 16 - 150 - ST_ACTIONS_X - 210, st.dgHover[0] ? st.dgHover : help, stWhite );
	}

	st.click = (qboolean)( click && st.click );
	if ( panel && click && ( st.clickX < stDgLeft || st.clickX > stDgRight ) )
		st.click = qtrue;
	if ( panel && wheel && ( st.cursorX < stDgLeft || st.cursorX > stDgRight ) )
		st.wheel = wheel;
	if ( panel )
		ST_DrawDgPanel();
	ST_DgDragFrame();
}

void CL_Storyteller_Draw( void ) {
	char buf[MAX_STRING_CHARS];
	const char *status;

	if ( !st.font ) {
		st.font = re->RegisterFont( "arialnb" );
		if ( !st.font )
			st.font = cls.menuFont;
	}
	ST_DrawMarkerLabels();
	if ( !st.open ) {
		ST_DrawPlaying();
		return;
	}

	// the shared controls' open list or number field: a click on it is its own, one elsewhere
	// closes it; a popup opening or closing closes it too
	{
		static int popupWas = ST_POPUP_NONE;
		wgMouse_t m;

		if ( st.popup != popupWas )
			WG_PopupClose();
		popupWas = st.popup;
		m.cursorX = st.cursorX;
		m.cursorY = st.cursorY;
		m.click = &st.click;
		m.clickX = st.clickX;
		m.clickY = st.clickY;
		m.wheel = &st.wheel;
		WG_PopupBegin( &m );
		if ( WG_PopupTyping() && st.focus != ST_F_NONE )
			st.focus = ST_F_NONE;
	}

	// the popup sits on top and gets the clicks first, but is drawn last
	const qboolean popupOpen = (qboolean)( st.popup != ST_POPUP_NONE );
	const qboolean click = st.click;
	const int wheel = st.wheel;
	if ( popupOpen )
		st.click = qfalse, st.wheel = 0;

	ST_Fill( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, stPanel );
	ST_Text( ST_ACTIONS_X, 14, "Storyteller", stWhite );
	ST_TextClipped( ST_ACTIONS_X + 80, 14, 200, st.name[0] ? va( "%s%s", st.name, st.dirty ? S_COLOR_YELLOW " *" : "" )
		: va( S_COLOR_GREY "unsaved story%s", st.dirty ? S_COLOR_YELLOW " *" : "" ), stWhite );
	status = ST_Status();
	if ( status )
		ST_TextClipped( ST_EDIT_X - 100, 14, ST_EDIT_W + 100 - 76 - 124 - 64 - 64, status, stWhite );
	if ( ST_Button( ST_EDIT_X + ST_EDIT_W - 74 - 124 - 60 - 64, 12, 60, "Diagram", st.diagram, qtrue ) ) {
		if ( st.diagram ) {
			ST_DiagramClose();
		} else {
			st.diagram = qtrue;
			st.dgScrollX = st.dgScrollY = 0.0f;
			st.focus = ST_F_NONE;
		}
	}
	if ( ST_Button( ST_EDIT_X + ST_EDIT_W - 74 - 64, 12, 60, "Markers", ST_MarkersOn(), qtrue ) ) {
		Cvar_SetValue( "cl_storyMarkers", ST_MarkersOn() ? 0 : 1 );
		ST_Message( ST_MarkersOn() ? "Markers on: where the stories wait shows on your screen" : "Markers off" );
	}
	if ( ST_Button( ST_EDIT_X + ST_EDIT_W - 70, 12, 70, va( "Armed (%i)", stNumArmed ), (qboolean)( stNumArmed > 0 ), qtrue ) )
		ST_OpenArmed();
	if ( st.message[0] && cls.realtime - st.messageTime < ST_MESSAGE_MS )
		ST_TextClipped( ST_ACTIONS_X, 454, ST_EDIT_X - ST_ACTIONS_X - 8, st.message, stWhite );

	ST_DrawTabs();
	if ( st.diagram ) {
		ST_DrawDiagram();
	} else {
		ST_DrawActions();
		ST_DrawSteps();
		ST_DrawEdit();
	}
	ST_DrawBar();

	ST_Text( ST_EDIT_X, 418, S_COLOR_GREY "Up/Down select   Ctrl+Up/Down move", stWhite );
	ST_Text( ST_EDIT_X, 430, S_COLOR_GREY "Ctrl/Shift+click several   Ctrl+A all", stWhite );
	ST_Text( ST_EDIT_X, 442, S_COLOR_GREY "Ctrl+C/X/V copy, cut, paste   Del delete", stWhite );
	Com_sprintf( buf, sizeof( buf ), S_COLOR_GREY "Tab next box   Esc back / close%s", Key_GetKey( ST_TOGGLE_CMD ) >= 0 ? "" : "   Bind a key to storyteller" );
	ST_Text( ST_EDIT_X, 454, buf, stWhite );

	if ( popupOpen && st.popup != ST_POPUP_NONE ) {
		st.click = click;
		st.wheel = wheel;
		ST_DrawPopup();
	}

	// a click on nothing leaves the text box
	if ( st.click && st.focus != ST_F_SAVE_NAME )
		st.focus = ST_F_NONE;
	st.click = qfalse;
	st.wheel = 0;

	WG_DrawOverlay();
	re->DrawStretchPic( st.cursorX, st.cursorY, 32, 32, 0, 0, 1, 1, cls.cursorShader );
}
