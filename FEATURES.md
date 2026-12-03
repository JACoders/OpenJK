# OpenJK-rpmod features

Everything this client adds on top of OpenJK. The commands and settings are in [COMMANDS.md](COMMANDS.md), the changes from version to version in [CHANGELOG.md](CHANGELOG.md).

Some features reach other players through C1B3R, so only those with this client see them; they are listed under [Shared through C1B3R](#shared-through-c1b3r).

- [Model Manager](#model-manager)
- [NPC Manager](#npc-manager)
- [Shader Manager](#shader-manager)
- [Effect Manager](#effect-manager)
- [Storyteller](#storyteller)
- [Cinematic Manager](#cinematic-manager)
- [Map Editor](#map-editor)
- [Sound and Music Managers](#sound-and-music-managers)
- [Languages](#languages)
- [HD Video Cinematics](#hd-video-cinematics)
- [Radial Menus](#radial-menus)
- [Saber Styles](#saber-styles)
- [Special Moves](#special-moves)
- [Instruments](#instruments)
- [Emote Preview](#emote-preview)
- [Animation Manager](#animation-manager)
- [Presets](#presets)
- [Skin Select](#skin-select)
- [Asset Manager](#asset-manager)
- [Discord Status](#discord-status)
- [In-game Menu and Camera Settings](#in-game-menu-and-camera-settings)
- [Widescreen Text](#widescreen-text)
- [Console Selection and Find](#console-selection-and-find)
- [Lists and Text Boxes](#lists-and-text-boxes)
- [Chat Log](#chat-log)
- [Chat Box](#chat-box)
- [Minimap](#minimap)
- [Datapad](#datapad)
- [Long Chat in Parts](#long-chat-in-parts)
- [Chat Capitals](#chat-capitals)
- [Console Key](#console-key)
- [Saber Light](#saber-light)
- [NPC Names](#npc-names)
- [RPMod Colors in the Console](#rpmod-colors-in-the-console)
- [Chat Range in the Console](#chat-range-in-the-console)
- [Whispers](#whispers)
- [Background Exec](#background-exec)
- [Load a pk3 while playing](#load-a-pk3-while-playing)
- [Fighter Takeoff Guard](#fighter-takeoff-guard)
- [Toggle Crouch](#toggle-crouch)
- [Wall Stick](#wall-stick)
- [Background Audio](#background-audio)
- [Console Settings](#console-settings)
- [Model Safeguards](#model-safeguards)
- [Update Check](#update-check)
- [Feedback](#feedback)
- [C1B3R: Everyone with the Client Connected](#c1b3r-everyone-with-the-client-connected)
- [Vulkan Renderer](#vulkan-renderer-experimental)
- [Shared through C1B3R](#shared-through-c1b3r)

## Model Manager

Place new models, and select, move, copy and delete the ones already in the map, all from a free camera.

### Model browser

![](https://i.ibb.co/bRL26Kxz/openjk-x86-2026-10-07-18-36-22-277.png)

- Lists every model your game can find, sorted into *Base* (the game's own files) and *Custom* > pk3 > folders
- Filter buttons to show everything, only Base or only Custom
- Type to search across all folders at once
- Preview the selected model before you place it
- Your saved constructs are listed here too
- Click the star by a model to make it a **favorite**; the Favorites row lists them all

### Placing and editing

![](https://i.ibb.co/YF9wQZ38/openjk-x86-2026-10-07-18-36-44-962.png)

- Fly a free camera around the map while a ghost of the model follows your crosshair and sits on whatever surface you aim at
- Or press P to keep it in front of you instead, so it doesn't jump far away when you look into the distance; Ctrl+Wheel brings it nearer or farther, and it still stops on a closer wall
- The map's own models are read from the server: click one to select it, Shift+click to select several
- Pick up the selection and carry it, turn it (pitch, yaw, roll), scale it from 1% to 1000%, nudge it with the arrow keys and Page Up/Down, and switch it between solid and non-solid
- Copy (V), delete (Del) and undo (U)
- Press J for move arrows: red X, green Y and blue Z over the selection, and the mouse becomes a cursor. Drag an arrow and the selection moves along that axis only, on the snap grid; hold the right mouse button to look around, J again to hide them
- Five snapping presets, from 1°/1 unit up to 90°/32 units, for neat alignment
- Send each change as you make it, or queue them all and send them with Enter (I switches between the two)
- Everything is sent as `rpmodel add` and `rpmodel remove` for you, so your usual RPMod permissions apply. RPMod can't move a model, so a moved model is removed and added again

### Outlines

- Selected models are outlined in color
- B turns the outlines off and on, for a clean look at the scene
- With outlines off, hold O or the middle mouse button to outline only the model you aim at

### Names and constructs

- Shift+Enter gives a name to what you place or send, e.g. "bridge", and `/modelmanager remove bridge` removes all of it later. The name is the models' RPMod targetname (`rpmodel add <model> bridge ...`), so the server keeps it, `rpdump` too; naming models already placed sends them again under it
- K saves the selection as a **construct**: a group of models you can place again anywhere, in any map

## NPC Manager

Spawn NPCs with a live preview, and run every `/npc` command on the NPCs in the map without typing a single targetname.

### Spawn tab

![](https://i.ibb.co/YTTW41BS/Screenshot-2026-10-09-134607.png)

![](https://i.ibb.co/Zzf0wDrs/Screenshot-2026-10-09-134659.png)

- Lists every NPC type your game can find (characters and vehicles), sorted into *Base* and *Custom* > pk3 > .npc file, with filter buttons and a search box
- Set a targetname, a team (default, player or enemy), a custom model or model/skin and a scale
- Browse every model and skin with a turning 3D preview
- Spawn it in front of you, or pick the spot with a free camera, anywhere on the map, and turn it with the mouse wheel
- Put down several NPCs, then spawn them all at once. They're sent one at a time so the server's flood protection doesn't drop them
- Preview the NPC before spawning it: its model, skin, scale, tint and the weapon or sabers it holds
- Save the form's settings as an NPC of your own, to spawn again later with one click
- Save NPCs you've put down as an **NPC construct**, to put the whole group down again anywhere
- Click and it's done: the manager sends the matching `npc spawn` command for you, so your usual RPMod permissions apply

### Manage tab

![](https://i.ibb.co/rG0mPTmt/Screenshot-2026-10-09-134731.png)

- Lists every NPC in the map with its number, type and targetname, and how far it is from you
- Select an NPC in the list, or click its label on the map
- Apply each command to that NPC, to every NPC sharing its targetname, or to all NPCs
- Kill or **Remove** (no death, no body; bodies go too), each with a confirm click, kill spawners, freeze/unfreeze, set or stop an emote, follow you or another player, set a dialog, hologram on/off, and show the kill score
- While you aim where to spawn or put down NPCs, a **see-through copy** stands at the crosshair, facing the way it will (the wheel turns it), in its model, skin, colour, size and weapons; a construct in hand shows all of its NPCs, and the ones already put down stay drawn where they'll spawn
- Teleport to a spot you click, in front of you, **in front of a player** you pick (`npc tele <player>`: the first NPC that matches), or to exact coordinates (X, Y, Z and yaw)
- All of RPMod's emotes in a searchable list
- **Talk**: make the selected NPC say a line in chat, as a player would, with the name and name color you choose and the emtalk emote if you want it
- The server's reply to each command shows right in the window

### Routes

- Draw a route on the map (Walk row, *Route on map...*) and the NPC walks it, at a walk or a run, once or round and round, its legs moving and turning at each spot
- Routes are saved by name, to walk again with `Again`, or from the Storyteller's Walk NPC step
- Mark several NPCs with Ctrl+click, in the list or on the map, and apply to `Marked`: they walk the route together, each keeping its place around the others, short of walls
- Players with this client see them walk; the others see them hop from spot to spot, as the real NPC is teleported along behind
- A route is unhooked from an NPC that dies or is gone from the map, and only NPCs can walk one

### Routes tab

- Every NPC in the map with the route it walks, or none; show all of them, only the ones walking, or the ones that aren't
- Give a saved route to one NPC, to those named alike, or to the marked ones (Ctrl+click) together; walk or run, once or round and round; stop one or all
- Make new routes, change a saved one's spots, or delete it
- The routes being walked now, and who walks them; a click selects the NPC
- **Routes on map...**: a free camera showing every route being walked, each in its own color, its spots numbered and its NPC named where it is. Hide the outlines (O), or show only the one you hover (F). Click an NPC or its route to select it

### Talking through an NPC

- `/npcmanager select <npc> [name]` and everything you say in chat is said by that NPC instead, as the name you give it (RPMod colors work, e.g. `^qDarth ^7Revan`)
- It lasts until `/npcmanager select off`, or until the map changes
- `/npcmanager talk <npc> <message>` says a single line through the NPC
- The NPC is its targetname or its number from the Manage tab; without a name it talks as its targetname
- Team chat and private messages stay your own

## Shader Manager

Click any surface, see what it's made of, and swap its texture for everyone on the server.

### Finding shaders

![](https://i.ibb.co/vxRPtwTq/Screenshot-2026-10-09-134757.png)

- Fly a free camera around the map and click any surface to list its shaders
- Works on everything you can see: map surfaces, curved patches, models baked into the map, doors and movers, md3 and Ghoul2 models (players and NPCs), and effects
- Optional crosshair readout that names the shader you're looking at, even while playing

### Remapping

![](https://i.ibb.co/sv4Zxn9q/Screenshot-2026-10-09-134823.png)

![](https://i.ibb.co/dsXwyZh5/Screenshot-2026-10-09-134831.png)

- Pick a replacement from every shader your game can find, with a search box and filters (textures, models, gfx)
- Click the star by a shader to make it a **favorite**; *Faves* shows only those, among the replacements (skies too) and among the shaders on what you clicked
- Or press `Path...` and type any shader or image path yourself, e.g. *effects/gfx/force2*; the manager tells you whether your game has it
- See it on the surface on your own screen first, before anyone else does
- Click and it's done: the manager sends the matching `rpshader remap` command for you, with an optional time offset
- A sky can only be swapped for another sky, so a remap can't break the map's sky
- A list of everything remapped in the map, and an undo for your own remaps. Reset and undo put a shader back with `rpshader unmap`, and **Reset all** (a second click to be sure) takes every `rpshader` remap away at once; the map's own remaps stay

### Overlays

- Search a shader and draw it over everyone's screen with `rpshader overlay add`: where it goes and how big on a 640x480 screen (empty for the whole screen), and its fade
- Preview it where it would go, on your screen only, before you add it
- Place it without typing: drag the preview to move it and its bottom right corner to size it, or step each number with its **-** and **+** (8 at a time, Shift 1; the fade 1, Shift 0.1) or the mouse wheel over it
- List the server's overlays, and remove one or all of them

### Sky

- Tint the map's sky with red, green and blue sliders
- Spin it slowly at the speed you choose, for a moving sky, in step on everyone's screen
- Turn it round, tilt and roll it, to put the planet or the sun's glow where you want them
- Zoom it, from 0.25x to 4x, to make the sky look nearer or farther; a 3D skybox or sky portal zooms its view
- On a map with a 3D skybox, the whole skybox turns, and can be moved too
- Shown on your screen as you change it; **Share with all** sends it to everyone with this client until the map changes, **Reset for all** puts the map's sky back
- Click a sky in the free camera and *Sky look...* takes you there. *Needs the release's renderer, OpenGL (rd-rpmod-vanilla_x86.dll) or Vulkan (rd-rpmod-vulkan_x86.dll).*
- **Sky portal**: the map seen from a spot in place of the sky, as a 3D skybox does, even on a map without one. Pick the map's own 3D skybox, or add the free camera's spot; the spots are kept per map. Turn and move it with the sliders above, and Share with all sends it too

### Player shaders (Mine tab)

- Change the shaders of your own force powers, sabers and shields, e.g. a white force lightning, from a list sorted into Force, Sabers and Shells
- Only yours change: someone else using the same power keeps the standard look on your screen. No command is sent
- Live shows the new one on your own as you pick it; they're kept for every map and server
- Click a player effect in the free camera and *Only mine...* takes you there
- **Shared**: everyone with this client sees yours on you, sent as you change them, as a map starts and when someone joins. It goes through C1B3R, so it needs a game linked in Discord and approved by staff (`/c1b3r link`)

## Effect Manager

Browse every effect, watch it play live, put it exactly where you want (or on someone's hand), move it later, and clean up afterwards.

### Effect browser

![](https://i.ibb.co/vxR7xLYh/Screenshot-2026-10-09-134933.png)

- Lists every effect your game can find, sorted into *Base* and *Custom* > pk3 > folders, with filter buttons
- Type to search across all folders at once
- Click the star by an effect to make it a **favorite**; the Favorites row lists them all
- The selected effect plays live in a window onto the world, on your screen only
- Choose once or loop, and where it plays: where you stand, at a position, or bolted to someone

### Placing

![](https://i.ibb.co/jkd1VjJg/Screenshot-2026-10-09-134953.png)

- Fly a free camera around the map while the effect plays where your crosshair points
- Lock it in place, then fine-tune it with the arrow keys and Page Up/Down, or press J for move arrows and drag the X, Y or Z one with the mouse
- **Size**: [ and ] (or - and +) make the effect bigger or smaller before you send it, from 0.1x to 8x, also next to Once/Loop in the manager. Everyone with this client sees it that size (sent through C1B3R, again a little after someone joins); others see it as made
- Rotate it (pitch, yaw, roll), or let it face away from the wall or floor you aim at
- Send each effect as you place it, or put down several and send them all together
- Click and it's done: the manager sends the matching `rpeffect once/add` command for you, so your usual RPMod permissions apply

### Bolting

![](https://i.ibb.co/F4XKG0C1/Screenshot-2026-10-09-135023.png)

![](https://i.ibb.co/wNXSMQHn/Screenshot-2026-10-09-135035.png)

![](https://i.ibb.co/S7XwcypF/Screenshot-2026-10-09-135048.png)

- Pick yourself, a player or a named NPC
- See their current model and skin, turning, with the bolt point marked on it
- Choose from that model's own tags (\*r_hand, \*back...) and bones
- Watch the effect on the real player or NPC before sending it
- Bolt several effects, then send them all together

### Moving effects

- Press V in the free camera to select effects, one or several, both the ones waiting to be sent and the ones already playing
- Carry, turn and nudge them, remove them, and undo
- J shows the move arrows over the selection here too; [ and ] change the selected ones' size
- Effects already playing are moved with `rpeffect remove` and `rpeffect add` for you

### Names and constructs

- Shift+Enter names a looping effect, or a selection, and `/effectmanager remove <name>` removes all of it later. The name is the effects' RPMod targetname, kept by the server; naming effects already playing sends them again under it
- K saves the selection, or what's waiting to be sent, as an **effect construct** to place again anywhere
- Constructs can hold bolted effects too: the player or NPC isn't saved, so you pick who wears them each time you use it

### Active effects and presets

![](https://i.ibb.co/mrq6LvXZ/Screenshot-2026-10-09-135113.png)

- Lists every effect playing in the map, with its number, position and distance from you
- Check effects in the list or by clicking their labels on the map, then remove the checked ones in one go
- Make the checked ones (or the one picked) bigger or smaller with Size, or back to x1
- Remove every effect, or everything bolted to you, a player or an NPC
- One-click presets: alarm, fade out / fade back in, and camera shake with intensity and duration
- **Sway** (ours, `/camshake`): the camera swayed at the speed you set, for everyone with the client or one player by name or number: 0.5 a slow drunken sway, 1 held by hand, 5 and up a quake. Strength 1 to 10, up to 600 seconds, fading in and out; Stop ends it. An RPMod admin's, sent through C1B3R
- Several commands in a row are spaced out automatically, so the server's flood protection doesn't drop them

### Your own effects as others (Effect Replacer, Mine tab)

- `/effectreplacer` (or the Mine tab in the manager) plays the effects of your own force powers, saber and weapons as any other effect you have, e.g. your Drain as a blue fire from a pk3
- An effect that isn't on anyone (a power from your hand, sparks where two sabers meet) is yours when it starts within reach of you: of the players that near it, the nearest who swapped it has theirs, so your swap applies whenever you're in it, even with someone a little closer
- **Force lightning** too: RPMod draws it as lightning shapes rather than an effect, so it's listed as `force/lightning`; swapped, the shapes are hidden and your effect plays from your hand toward where the lightning goes
- `/effectreplacer log` lists for 15 seconds the effects started near you and whose they're taken to be, to find an effect's name
- Only yours change: someone else using the same power keeps the standard effect. Anyone can use it, not only admins
- Use a power or your saber, and **Played as yours lately** lists the effects that just came from you: click one, pick the replacement on the left (it plays live in the window), and **Swap it**
- An effect is yours when it's bolted to you, or starts nearer you than anyone else, as force powers come out of your hand; an effect that lands on you (someone's drain hitting you) counts as yours too
- Kept in `effectmanager/mine.txt`, for every map and server, until removed
- **Shared**: everyone with this client sees yours on you, if they have the replacement in their own pk3s (if not, they see the standard one). Sent as you change them, as a map starts and when someone joins. It goes through C1B3R, so it needs a game linked in Discord and approved by staff (`/c1b3r link`)

## Storyteller

Assemble a mission out of steps, then play it: NPCs, models, effects, sounds, music, chat and cinematics, one after the other.

### Steps

![](https://i.ibb.co/cc1QJSmd/openjk-x86-2026-10-14-20-17-25-677.png)

- **Flow**: wait a number of seconds, "wait for me" until you press Continue (or `/storyteller continue`), a "when" for each kind of trigger (someone enters a map trigger, a door moves, someone says something; and under **World triggers**, someone enters a world zone or uses a world trigger), If / And / Or / Else / End if under a "when", **Switch** / **Case** / **Default** / **End switch**, **Set a variable**, **Go back** and **Mark**, play another saved story alongside (**Play story**), and run any console command
- **Speech**: say a line in chat, as you or as one of the players on the server, a center message for everyone or one player, a notification with a countdown, NPC talk and objectives
- **Players**: **Give** a player or everyone health, armour, ammo, weapons or items, or **take** a weapon or an item away till they respawn (`rpgive`)
- **NPCs**: spawn an NPC, teleport NPCs, walk them along a route, and any `npc` command on them
- **World**: place a model, play an effect, a screen effect (fade, shake...), remap a shader, a screen overlay, the sky's look, lock or unlock a door, play a sound, change the music
- **Cinematic**: play a cinematic made in the Cinematic Manager, and wait for it to end
- Fill most steps in by picking straight from the NPC, Model, Effect, Shader, Sound and Music Managers
- Turn steps on and off, reorder them with Ctrl+Up/Down
- Commands are spaced out so the server's flood protection doesn't drop them, and a story keeps playing with the window closed
- Save stories by name and load them again later

### Conditions and timers

- **If** goes under a "when" step and looks once, when the story gets to it: how many players, NPCs or people are in a map trigger or a world zone (at least, at most or exactly so many), whether someone has said one of the words you give since the story began, or **who set off** the "when" above it, by name (the whole of it, or a part of three letters or more). True, the steps after it play; false, the ones after its **Else**. **End if** closes it, and Ifs can sit inside Ifs. If, Else and End if are greyed out until there's a "when" above where they'd go; one left above every "when" shows in red, and the story stops there
- A "when" on an area can wait for them to **stay** in it a number of seconds; "When someone says" waits for one of the words you give (`|` between them)
- **Teams**: a "when" or an If's **Who** can be **red team** or **blue team**: only that team's players set it off or count, by the team the server has them on (when they said it or used it, for words and things used). Only one team can move the story on, siege style
- **And** and **Or**, each right under an If (or an And or Or under it), add tests to it: one more that must be true too, or one that will do instead. And binds tighter: "If A", "And B", "Or C" is (A and B) or C
- **Variables**: **Set a variable** gives one a value: typed, plus or minus a number (a counter), who set off the "when" above, how the roll went or its total, the word said that set it off, or how many are in a map trigger or world zone now; or clears it. They're shared by all the stories you run (one can set *alarm*, another read it), and last until you leave the server. An If, And or Or on **a variable** compares it with a value (at least, at most, exactly, not, or contains: numbers as numbers, words in any case). `/storyteller vars` lists them
- **Switch** plays the steps after the **Case** its value matches, else after its **Default**, up to its **End switch**: a variable, who set it off, the roll's result or total, or the word said. A Case can list several values, | between them ("Case 2 | 3"); the next Case ends it. Switches and Ifs sit inside each other; a Case, Default or End switch with no Switch open (an Else or End if with no If, an And or Or not under an If) shows in red: "When someone says *hello|hi*", "Set visits plus 1", "Switch on visits", "Case 1", "welcome", "Case 2 | 3", "back again?", "Default", "a regular", "End switch"
- **Go back** plays the story again from an earlier step: the "when" before it, which waits again for someone new, the start, or a **Mark** step by its name. Under an Else it makes a console reusable and only right for some: "When someone uses console", "If who set it off is Rex", open the door, "Else", "Go back". Words said and triggers used count again from when it went back
- "When someone uses a world trigger" waits for a world thing (an object, a zone or a body built with `/world`) by its story name, the one you look at or picked from the map's list (one with a search time once it's been held long enough); If can ask whether someone used it too. "When someone enters a world zone" waits for someone in one of the world editor's walk-in zones, as on a map trigger
- **New in /world** beside them makes one without leaving the story: the world editor opens on a new one where you aim: a walk-in zone for a world zone step; for a world trigger step, the zone, object, container, body or body to search you pick from it, already given a free story name (zone1, trigger1...). Place it, size it, Save, close the editor, and you're back in the story with that step on it. RPMod admins, as `/world` is
- A used zone has its own verb before its title when it's looked at (Hack, Open; none to start with), and either opens its panel or is **only a trigger**: using it (held, if it has a hold time) only tells the storyteller
- **Who set it off**: Give, Center message and Notification (a button under their player), Say (As) and Play sound (To) can go to whoever set off the When before them, or used the world trigger: only they get the weapon, the others in the room don't
- Its **Too early** keeps the story in order: while the story is at an earlier step (or waits armed for its first), the thing is hidden from the players, or shows them its message instead of being used, until the story gets there. Dinner after breakfast: one story, "When someone uses breakfast", then "When someone uses dinner" with Too early set. For players with this client, while the storyteller is on the map
- **Play story** plays a saved story alongside the one playing, which goes on: from its start, or once its own first "when" is set off. "When someone uses lever", then "Play story Story2", and the lever starts Story2
- **Diagram** shows the story as a flowchart: the "whens", each If splitting into a yes and a no side that join again at its End if, and the stories it plays; click a step to pick it, or a Play story's *open* to open that story's diagram. The wheel or the arrows scroll, Esc goes back
  - It's edited there too: drag a block to move it (an If with all of it, to its End if; several picked, all of them), Ctrl+click and Shift+click pick several, and Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+A and Del work as in the list
  - **Panel** brings up the actions on the left, to drag into the diagram where it shows the step would go (on an If's empty no side an Else goes in with it), and the picked step's settings on the right
- **Dice Master rolls** ([Dice](#datapad)): **When someone rolls** waits for a roll of an action (by its name, or any), by who you say, of a result if it matters (a success or better, a critical failure...). **Ask for a roll** asks a player (who set it off, or by name) to roll an action of a system you run, against its DC or yours, and waits for it (giving up after the seconds you set). **If the roll was** at least, at most or exactly Success (or a critical one, a failure) branches on it, and **Go back** lets them try again: "When someone says *push*", "Ask for a roll: Telekinesis, DC 15", "If the roll was at least Success", centre message "it moves", "Else", "it doesn't", "End if"
- **Center message** can start lower down: at the **bottom** of the screen, or a number of **lines down**. **Typewriter** shows it a letter at a time, with a sound before each (picked in the sound manager, *sound/interface/sub_select* to start with), this many ms apart; like every step, its commands are paced by the server's flood protection
- Map triggers and doors are picked where you stand or aim, in a free camera, or from a list
- The **Notification** step shows a line in the top left corner with `rpnotify`, for everyone or one player; give it a countdown and it shows the seconds left, live (`<timer>`). **Do: clear them** takes every notification off their screens instead (`rpnotify <who> clear`)
- **Several players**: the player of Give, Center message and Notification can be a list, commas between them: `Rex,who set it off,3`
- The **Lock** step locks a door or a trigger to a rank with `rplock`, or unlocks it, picked in the Map Editor's Locks tab

### Tabs and multiselect

- Open several stories at once, each in a numbered tab; the story playing keeps playing from its own tab whichever is shown
- Ctrl+click and Shift+click pick several steps; copy, cut, paste and delete them with the buttons or Ctrl+C, Ctrl+X, Ctrl+V and Del, Ctrl+A picks them all
- Copied steps can be pasted into another tab's story

### Arming

![](https://i.ibb.co/SD6KTCD8/openjk-x86-2026-10-14-20-17-31-527.png)

- A story that starts with a "when" can be **armed**: it waits in the background and plays by itself when a player or NPC walks into a map trigger or a world zone, a door moves, or someone says or uses what it waits for
- Have it fire once, every time, or a set number of times
- Several stories can be armed at once; they're disarmed when the map changes
- People too far away to be seen set it off too: those with this client say when they walk into a watched area, and an admin's client asks RPMod where the others are
- Where the armed stories wait is drawn in the world, on your screen only: a ring round a spot or an effect, a box round a map trigger or a door, with the story's name over it (orange armed, green set off)

### NPC talk and objectives

- NPC talk: an NPC says a line in chat as a player would, with its own name, name color and an optional emote. During a cinematic with the HUD hidden it shows as a subtitle
- Objectives: a list of mission objectives on the left while the Esc menu is up, or while playing with `/objectives` (on and off) or `+objectives` (held), for a bind or a radial menu. Add them, strike them through, take them off or clear them, from a step or with `/objective`

## Cinematic Manager

Make a whole cut scene on one timeline, the camera's shots and what the players and NPCs in it do, and play it for everyone: the camera taken over, black bars, the HUD hidden.

![](https://i.ibb.co/nMjWj9bW/openjk-x86-2026-10-14-20-17-56-214.png)

- `/cinematicmanager` (or `/cincam edit`) opens it: fly a free camera over the map, the panel on the right, the timeline under the view
- **Camera tab**: the cinematic's shots, one after the other. A shot is a path through spots (smooth or steady, optionally always looking at a point), one spot held still, or an orbit round a point with zoom. Add spots where the camera is with Enter, look through each one, watch the trail between them
- **Entities tab**: every player on the server, you included, and every NPC in the NPC list; pick one there or click them in the view, or type the targetname of an NPC that isn't here yet and press **+ To spawn**; then **+ Add action**:
  - **+ Extra**: someone only this client draws, for a cast the server doesn't have to spawn: any player model and skin (**Mine** puts yours), with no saber, a saber, a staff or two sabers in a colour, standing where you put them and facing the way you set. An extra takes every action a player or NPC does (moving, positions, animations, emotes, recordings, looks, lines said as subtitles, appearing with **Spawn** and going with **Remove**), and the camera can keep one in frame. Nothing about an extra is sent to the server; players with this client see them when the cinematic is played for everyone
  - **Move**: aim at the floor and press Enter for each spot they walk or run through; click a spot in the view to pick it, drag it to move it, Del takes it off. A move starts from wherever they are then, a group of NPCs with the same name keeping their shape
  - **Animation**: JKA's own, a range of frames, one held, or played backwards, once or looping, at any speed, picked from the model's own list and shown on it as you make it
  - **Say**: their mouth moves while they say it; a line, as the Storyteller's Say and NPC talk do: a player's shows in chat as theirs for everyone with this client, yours you say in chat, an NPC's with the name you give it
  - **Emote**: one of RPMod's emotes at that moment, once or looping, for as long as you drag it; an NPC's, or yours, is done for real too when it's played for everyone
  - **Position**: put them anywhere, turned any way, X Y Z, yaw, pitch and roll, in keys along the timeline, smooth or straight from one to the next; pitch and roll tip the whole body, so with an emote you can have someone thrown across the room by an explosion and land on their back. Drag the keys in the view
  - **Teleport**: they're somewhere else at once, a spot and the way they face: where you aim, or dragged in the view. An NPC is teleported for real (`npc tele`) when it's played for everyone; a player is only seen there, on screens with this client, until it ends
  - **NPC command**: freeze or unfreeze, follow you or stop, a dialog or none, a hologram, a projector or none, or kill, at that moment, sent when it's played for everyone
  - **Spawn**: the NPC appears at that moment, of the type and team you pick, where you aim, with the row's targetname, so its moves and lines can follow; sent when it's played for everyone (the NPC manager's spawn)
  - **Look**: how they look for as long as you drag it, their **face** (talking, smiling, frowning, alert, eyes closed), and what they hold: any model in the right or left hand (a blaster, a datapad, a cup), turned to sit right; **hidden**, their **size** from 25% to 400% (standing on the same floor, their saber still in hand), **drawn as** a hologram or cloaked, or with a shell over them (force glow, light side, dark side, electric, red or yellow glow, force protect), and their **saber**: off, another colour, its blades longer or shorter. Seen on screens with this client; a saber that's off can't be lit this way
  - **Force**: a force power at someone else in it, for as long as you drag it: lightning (one hand or both), drain, grip, push, pull, heal or rage. Its effect plays from their hands to the one it's at, again and again while it lasts, and both of them act it if you like: the lightning pose and the one hit covering their ears, a grip and a choke. Only seen, on screens with this client; no one is hurt
  - **Remove**: the NPC is taken out of the game at that moment (`npc remove`, no body left), and nothing after it moves it
  - **Record**: act it out yourself after a 3-2-1, moving, jumping, swinging your saber, using the force, and press *F10* (or `cl_cinRecordKey`) to stop: they do exactly that from where they are at that moment, up to 30 s. While you record someone else you see through their eyes, where they are and the way they face, wherever you stand and face yourself, moving as you move, and the rest of the cinematic plays along in time, other recordings included, so you can fight or talk with them; you still bump into the walls where you really are, so act it out in the open
- Blades that meet anywhere along them while a cinematic plays clash, sparks and a ring, fast swings too; a blade through someone else cuts them, sparks and a hiss
- A recording keeps what you are heard doing: saber swings, igniting it, jumps, rolls
- **Effects tab**: pick an effect in the effect manager, which opens on the world: where you put it down, turned and sized as you had it, it goes in the cinematic at the moment picked on the timeline instead of on the server. Then drag it over walls and floors in the view, or press J and drag its move arrows; set when it starts, whether it plays once or over and over for as long as you like, its size and which way it faces. Effects have their own row on the timeline, to drag them or their end
- **Sounds tab**: pick a sound in the Sound Manager, which says **Add to cinematic** instead of Send: it goes in the cinematic at the moment picked on the timeline instead of to the server. Set when it starts, whether it plays once or over and over for as long as you like, and whether it's heard **everywhere** alike or **from a spot**, louder nearer it: drag the spot over walls and floors in the view, press J for its move arrows, or put it at the crosshair. **Listen** hears it on your side. Sounds have their own row on the timeline too. A sound playing once still plays to its end if the cinematic is stopped early
- **Text tab**: words on the screen at any moment of the cinematic, for as long as you set: a line said on the **bottom bar**, with who says it before it (a player, an NPC or any name), a title on the **top bar** (*Mos Eisley, three days later*), a **center** message, or a **notification** in the top left. Every color works, RPMod's too; small, normal or large; **Typed out** shows it a letter at a time. Several at once go one under the other. They have their own row on the timeline, to drag them or their end, and show at the moment picked on the timeline as you write them. Seen by everyone with this client when it's played for everyone, over a fade to black too
- **Record a shot: fly the camera** on the Camera tab keeps the free camera as you fly it, up to a minute, then Stop (or Enter) makes it a shot after the one shown, as fast as you flew it
- **Bars** thin, normal or wide, for the shape of picture you want
- **World tab**: **Time** plays stretches of it in slow motion, or faster: the camera, everyone the cinematic moves, its extras, props, lights and words go at that speed; what the server moves goes at its own
- **Ctrl+click** bars on the timeline to pick several, outlined in cyan; dragging one moves them all together
- **+1 s / -1 s** on the timeline put a second more in at the moment picked, or take one out from it: the shot there gets longer or shorter where the moment is, and everything after it moves along
- **Loop**: Preview goes round and round between the marks either side of the moment picked (or the start and the end), to work on one beat
- **Picture** saves the moment picked as the players will see it, through the cinematic's camera with its bars, texts and filters and nothing of the manager's, in `screenshots/`
- **Marks**: **+ Mark** on the timeline marks the moment picked, a yellow line with its number; the moment, and every bar dragged, snaps to a mark when it comes near one. **Unmark** at a mark takes it away
- **Seen: only those in it** hides everyone else while it plays, players and NPCs, you too if you're not in it, so a crowded server doesn't walk through the scene (on screens with this client)
- **Music**: **+ Music** on the Sounds tab picks a track in the music manager; it plays at its moment in place of the map's music, for a while or on to the end, and the map's comes back after
- **World tab**: **Map** changes the map's look for a while, faded in and out: the light of the whole map, darker or brighter and in a colour, the sky's colour, and fog over everything, how far you see through it and its colour. One over another blends into it: night falling, an alarm's red, a dust haze. A look can also show one of the map's **Map edits** layouts while it lasts, made in the Map Editor: its props hidden or moved, its textures changed, at that moment of the cinematic; what was shown before comes back after (others see it if they have the layout too, or you've shared it). **Game sounds** turns the game's own sounds down, or off, while the cinematic plays, its music as loud as it was; put back after, a crash too. *The sky and fog need the release's renderers.*
- **World tab**: **Screen** puts something over the whole picture for a while: a flash dying away, a tint of any colour faded in and out (black at full strength: a fade out and back in), or the edges darkened
- **World tab**: **Props** are models in the scene for as long as you set: pick one from every model your game has, then give it keys at moments of it, where it is and how it's turned (drag a key over walls and floors, or press J for its move arrows), and it goes from one to the next, smoothly or straight, at any size: a ship setting down, a speeder going by, a crate falling. **Lights** come on at their moment, at a spot or on someone, in any colour and reach: steady, flickering, pulsing, a strobe or a flash dying away, faded in and out. Seen on screens with this client; props aren't solid
- **Timeline** under the view: a row for the camera, two for each one in it, and one each for the effects, the sounds, the text, the props and the lights. A shot made longer or shorter takes what's in it along, stretched with it, and what comes after it moves by as much; adding or taking out a shot moves what follows too. Click or drag to any moment and see it then, through the cinematic's camera or your free camera, everyone where they'd be and on their animation's frame. Drag the bars to change when things start, an animation's end to change how long it lasts, a spot or a shot's end to change when the camera gets there
- Preview it on your own screen, from the start or the moment picked
- **Video** records it from the start to `videos/<name>-001.avi` in the game folder, every frame at `cl_aviFrameRate` (25 unless you set it, 60 for smooth), whatever your frame rate, with nothing of the manager over it; or `/cinematicmanager video <name>`
- **Undo and redo**: Ctrl+Z goes back a step, Ctrl+Y forward again; a drag or a run of clicks on one control goes back in one. **Copy and paste**: Ctrl+C copies what's picked (a shot, an action, an effect, a sound, a text, a prop or a light) and Ctrl+V puts it in at the moment picked on the timeline. An action goes to whoever is picked, so a move or a recording can be given to someone else; with nobody's action picked, Ctrl+C copies everything that person does
- **Play for everyone** sends it whole (a part a second), then it plays on every screen with this client at the same time; **End for everyone** stops it. NPCs are brought on the server to where their moves end, so players without this client see them there too
- Cinematics are saved by name and played with the Storyteller's Play cinematic step, or `/cinematicmanager send <name>`. Play cinematic's **For** can be **who set it off**: the camera, bars, texts and extras are on their screen alone, while what it does on the server (NPCs, lines, emotes) everyone still sees. Camera shots made before open as a cinematic of one shot
- **Depth of field**: sharp at the distance you set, on whatever the camera looks at, or on a player or NPC as they move, or on a moving spot, blurred in front and behind; each shot keeps its own, and each spot can change it. A moving spot is a circle in the view as wide as what stays sharp: drag it onto what is to be in focus, then at another moment of the timeline drag it again for another key, and the focus goes from key to key; the wheel on it makes it deeper or shallower, and its keys drag along the timeline. *Needs the rd-rpmod-vanilla_x86.dll from the release, or the Vulkan renderer with `r_fbo 1`.*
- **Keep someone in frame** (the Camera tab's Track page): a player or NPC, typed or picked with **Aim**. A path keeps its spots and turns to them wherever they go; an orbit circles them as they move, and with **From yaw: the way they face** it stays where you put it round them, behind them (180), beside them (90) or in front (0), for a chase camera that turns with them. A camera circling someone keeps out of the walls round them, coming in nearer instead
- **Stops here** on a path's spot: the camera slows to a stop at it and sets off slowly from it, as a real camera would, instead of going through it
- **Dolly zoom** (Track page, on a path keeping someone in frame or looking at a point): the camera zooms as it moves so what it looks at stays the same size while everything behind stretches or closes in, the vertigo shot
- **Shake**: **Handheld** sways the shot as if the camera were held by hand, light, medium or heavy; **+ Jolt** shakes it at a moment of the shot, from 1 to 10, dying away over the time you set: an explosion, a ship setting down, a door slamming
- **Filters** for each shot: black and white, noir, sepia, old film, night vision, thermal, security camera, VHS tape, hologram, warm, cold, faded or negative. *Needs the rd-rpmod-vanilla_x86.dll from the release, or the Vulkan renderer with `r_fbo 1`.*
- **Transitions** in and out of each shot: a fade, or a wipe from the left, the right, the top or the bottom, in black or any color, as long as you like
- Players moved or animated, you too, are only seen that way by those with this client, and go back where they were when it ends
- With the HUD hidden, the chat box is hidden too, so chat shows as subtitles at the bottom of the screen: NPC talk, and the players' chat your `rpc_chatRange_*` settings would show, green like the chat box unless the line has its own colors
- Players can opt out with `rpc_cinematics 0`, and leave one with `/cincam stop`
- The server only sends what's near each player, so something far from them may be missing from a shot of somewhere else

## Map Editor

Edit the map on your own screen: move or hide any part of it, place models, lights and fog, change its lighting and textures, and share it all with the people on the map.

### Editing

![](https://i.ibb.co/SDpWyyRS/openjk-x86-2026-10-14-20-18-21-917.png)

- **Map**: every entity of the map, with all its keys; triggers boxed in orange and brush entities in blue
- **Brushes**: any brush of the map, not only its props, moved with the X, Y and Z arrows, or hidden on your screen
- **Models**: place models, carry them to the crosshair, turn and scale them. The map's own props can be lifted out too, to move or remove them; or swapped for another model: pick it in the list and **Swap for ...** hides the prop and stands the model where it was, as big as fits in its place, ready to turn and scale. It takes the light around it rather than the light baked into the map
  - Other maps too, whole: type *map* in the list, pick one and Add puts it at the crosshair, its middle there and its lowest point on what you're looking at; move, turn and scale it like a model to fuse the two maps; it turns and scales around that spot, and its sky and fog are left out. It's drawn only: no one can walk on it, as the server only knows its own map. Others see it shared if they have that map too
- **Brushes**: shapes of your own, built like the map's: a **Box**, a **Wedge**, a **Cylinder** (its sides) or **Stairs** (its steps), put at the crosshair with the texture it's on. Drag the yellow handles on its sides to size it, the arrows to move it, on a grid of 8, 16 or 32 units (Shift: by a unit); turn it with Yaw, Pitch and Roll. On the **Faces** page, click its faces (Shift adds more) and pick a texture for them, with its scale, shift and turn. A brush of the map's, clicked, can be **Made editable**: the map's is hidden and yours takes its place, its faces moved one by one with their handles and given other textures; Delete puts the map's back. They're lit by the map's light where they stand (its baked shadows aren't on them). *Needs the release's renderer, OpenGL or Vulkan.*
  - They're only drawn: no one bumps into them or stands on them, as the server knows nothing of them
- **Lights**: dynamic lights with a color and reach, that can follow a light style
- **Sounds**: speakers that play any music or sound, heard near them or everywhere, looping
- **Styles**: give the map's switchable lights a new pattern (flicker, pulse, strobe...) and color, change its existing light styles, or the lighting of the whole map
- **Fog**: the color and thickness of each of the map's fogs, `No fog` to take one away, or fog volumes of your own. *Needs the release's renderer, OpenGL (rd-rpmod-vanilla_x86.dll) or Vulkan (rd-rpmod-vulkan_x86.dll); with Vulkan's own fog (`r_drawfog 2`, its default) up to 16 fogs in all.*
- **Textures**: give the map's surfaces another texture, only where you want it, e.g. snow on the ground outside while the same stone inside stays as it is. Pointing at the map outlines in blue what a click would pick and names its texture: the surface, the ones of its texture joined to it (**Joined**), or every surface of its texture (**All of it**). Shift+click adds more or takes some off; what's picked is outlined in pink, over the grass and bushes a surface grows too. Search a texture: the one pointed at in the list, or the one chosen, shows on the picked surfaces straight away, and **Keep it on the picked** keeps it; **Put back** returns them to the map's. Tall grass, bushes and flowers grow from a shader, not an image: the ones marked **grows** in the list (e.g. *textures/yavin/ground_grasssprite*) grow them on what they're given to. To grow a sprite image of your choice, such as *gfx/sprites/y_grass_tall*, on any ground, pick it under **Grows on it**: it grows on the texture chosen under **Texture**, or with that left empty on each surface's own ground, as it looks now. **Width**, **Height** and **Apart** set the sprites' size and how far apart they grow. The new texture keeps the surface's own light and shadows. **Given** lists the textures given and how many surfaces each, a click picking them again. Saved in layouts and shared with the rest. *Needs the release's renderer, OpenGL (rd-rpmod-vanilla_x86.dll) or Vulkan (rd-rpmod-vulkan_x86.dll).*
- **Locks**: every door and trigger_multiple in the map with its lock. Lock one to a rank (*-1* for no one) with a name shown to whoever it refuses, change it or unlock it, or remove every lock, through RPMod's `rplock`; locked ones are drawn in red. These are the server's, so everyone is held by them
- A map always starts without edits: they show when you load one of its layouts, or when someone shares theirs, so no one's edits load against anyone else's (`rpc_mapEdits 0` only shows them in the editor)
- They're saved as entities a server could spawn, ready for when RPMod supports it

### Layouts and sharing

![](https://i.ibb.co/ynBqhHTB/openjk-x86-2026-10-14-20-18-38-976.png)

- Keep several sets of edits per map, by name, and load the one you want; Save keeps them in the one loaded. Edits saved before this show as the *old-saved-edits* layout
- `Clear` takes away the edits shown
- **Share** sends your edits to everyone on the map who uses this client; **Unshare** takes them back
- Shared edits show in place of the receiver's own without touching their files, until they're unshared or the map changes; `rpc_mapShare 0` opts out
- Only the look of the map changes for the server: hidden walls still block and moved props have no collision, since it knows nothing of them. Triggers are the world editor's now (`/world`: zones used or walked into, kept by C1B3R)
- Players who join later get what's shared too (C1B3R keeps it until the map changes)

## Sound and Music Managers

Find any sound or music track, hear it first, and play it for everyone.

### Sound Manager

![](https://i.ibb.co/ds9K6XN8/openjk-x86-2026-10-14-20-18-53-065.png)

- Lists every sound your game can find, sorted into *Base* and *Custom* > pk3 > folders, with filter buttons and a search box
- Hear it on your side first
- Send it with `rpsound`: once to everyone, to you or to another player, looping everywhere, on a player or at a spot, or local
- The Playing tab lists the looping sounds in the map, to remove one or all of them
- Opened from the Cinematic Manager's Sounds tab, **Add to cinematic** puts the sound in the cinematic instead of sending it

### Music Manager

![](https://i.ibb.co/NndPqCjX/openjk-x86-2026-10-14-20-19-18-215.png)

- Lists every music track the same way
- Preview it on your side; the map's music comes back when you stop
- Play it for everyone with `rpmusic`, or go back to the map's own music, or none

## Languages

Your characters speak the galaxy's languages, and only understand the ones they know.

- Make your characters and give each the languages it speaks, or only understands, in `/languages`
- Anything said as `^3::Huttese:: << text >>` in a language your character doesn't know shows as gibberish, in the chat box, the console and cinematic subtitles; the same words are always the same gibberish, each language its own, and the language's name still shows
- Pick a language to speak and what you say goes out in it on its own, or `/language say <language> <text>` for a single line
- RP emotes stay outside the `<< >>` and are never gibberish: *Hey ^7:: he bows :: ^2All good.* goes out as `::Huttese:: << Hey >> ^7:: he bows :: << All good. >>`
- Team chat, private messages and OOC `(( ))` are never changed
- Nothing changes until you make a character; they're kept in `languages.txt`

## HD Video Cinematics

`/rpcinematic` is no longer limited to RoQ files: it can play real videos, sound included, with OpenGL or Vulkan.

- Plays `video/<name>.mp4`, *.webm*, *.mkv* or *.mov* when one exists, and falls back to `<name>.roq` otherwise; the command doesn't change
- Any resolution up to 2048 pixels wide, 1920x1080 included
- H.264, H.265 and VP9 video, with AAC, Opus, Vorbis or MP3 sound kept in sync with the picture
- Loop, hold and stop work just like with RoQ
- Store the video uncompressed in your pk3 ("Store" in 7-Zip) so seeking and looping stay smooth
- Players on a stock client still get the RoQ, so keep a *.roq* with the same name if you want everyone to see something

## Radial Menus

Hold a key and a ring of commands opens around your crosshair: point and let go, or press a number.

![](https://i.ibb.co/R49pyz9m/openjk-x86-2026-10-14-20-19-33-636.png)

- Hold the key, point the mouse at an item and let go to run it, or press its number (1-9, 0)
- Tap the key and it stays open until you click, press a number, Esc or the key again
- You keep moving while it's open: only the mouse, the number keys and the mouse buttons go to it
- Make as many menus as you like in `/radialsettings`: up to ten items each, any console command, with a live preview and a button to bind a key
- An item can open another menu with `radial <menu>`
- Each menu has its own size and look, boxes or round icons, and its text a size and color; each item can have its own color, text size and color, and an image: one of your own from the `radialicons` folder, or any image the game has
- Comes with three: **tools** (every manager), **styles** (the saber styles) and **gestures** (taunt, bow, meditate, flourish, gloat)

## Saber Styles

Choose which styles your style key cycles through, or jump straight to one.

- `/saberstyles medium tavion strong` makes your saberAttackCycle key go through only those, in that order; `/saberstyles all` goes back to normal
- `/saberstyle tavion` switches straight to that style, and the **styles** radial menu does the same
- The server only knows "next style", so the client cycles for you until you're there; the styles in between show for a moment
- Dual sabers and the staff are left as they are

## Special Moves

Every special move the saber has, what it does and how it's done, and a key to play it for you. `/specialmoves` opens it, or **TOOLS** in the in-game menu.

- Moves in groups: **Katas**, **Forward**, **Back**, **Side**, **Kicks**, **Acrobatics**, **Automatic** (mirror attacks, saber throw, getting up, saber locks) and **.sab only**
- Each one says how it's done by hand, the styles it's for, the force points and Force Jump level it takes, and whether you can do it now with the saber, style and force points you have (the ones you can't are grey)
- **Bind a key** gives it a key; **Try it** plays it straight away. A bound key plays the move's keys for you for a moment (Attack and Alt Attack, the directions, jump and crouch), waiting for the swing before it to end, then gives the keys back; the mouse still turns you. The server sees an ordinary player doing the move
  - Katas: Attack a moment before Alt Attack (Alt alone throws the saber), standing still
  - Lunge (Fast), spin attack (Dual, Staff), death from above (Strong), flip-over slash (Medium), the staff's twirling leap, the dual double hop, stab down, back attacks, the staff's backflip attack, cartwheels and the staff's butterflies, the staff's kicks
  - Rolls (forward, back, left, right), roll stab, back flip, flips, wall runs, wall flips, running up a wall and grabbing one
- Moves that need someone there (back attack, stab down) or a wall (wall runs, flips and grabs) are played anyway: without them they're an ordinary swing or jump
- A roll backwards needs Force Speed or Rage on: running backwards is a quarter slower, too slow to roll
- **.sab only**: the moves a saber's `.sab` can put in place of the kata, the lunge or a jump attack (`kataMove`, `lungeAtkMove`, `jumpAtk...Move`), and those the game has but never starts in multiplayer. They're listed, not played: the server's copy of the `.sab` decides them
- The moves are base Jedi Academy's, which RPMod keeps

## Instruments

Play music in game, on an instrument's keyboard or from a MIDI file, heard by those near you (an idea from a player's report, #66).

- `/instrument` opens a keyboard at the bottom of the screen: pick the **Harp**, **Lute**, **Keys**, **Flute**, **Chimes**, **Marimba**, **Horn**, **Drums**, **Kazoo**, **Guitar**, **Banjo** or **Violin**, and play
- **Carried, to play:** you play an instrument only with one in your inventory: an item of the **instrument** kind, granted by RPMod's admins (the inventory's staff tools, or the web). Its **Instrument** field, shown when the kind is instrument, says which it plays, whatever it's called ("Grandfather's pride" can be a Horn); left at *(by its name)*, its name says ("Lute", "Old Kloo Horn"). **Play** on it in your inventory opens the keyboard on it The keyboard opens on one you carry; the others are dimmed, and a MIDI file's parts for them play on yours. Without one, `/instrument` says so
- **Keys:** `Z S X D C V G B H N J M` play an octave and `Q 2 W 3 E R 5 T 6 Y 7 U I` the one above it, as a piano's white and black keys; hold **Shift** for an octave up, **Ctrl** for one down, or set the **Octave**; the arrows change the instrument and the octave. Keys can be clicked with the mouse too. You stay put while it's open; **Esc** closes it
- **Drums:** a kit on the keys from C4: kick, rim, snare, clap, closed hat, low tom, open hat, mid tom, shaker, high tom, cowbell and crash, named on the keyboard
- **MIDI files:** put `.mid` files in a `midi` folder in your `rpmod` folder, pick one on the panel and **Play**. **The file's instruments** plays each part on the nearest instrument here (piano on Keys, guitar on Lute, strings on Harp, brass on Horn, the drum channel on Drums); **All on this instrument** plays every part on the one picked. Notes beyond the instruments' three octaves are moved by octaves into them. Twelve notes sound at once at most
- **Heard by others:** where you stand, fading with distance as any sound does, by everyone with the client near you. It goes through C1B3R, so it needs your game linked (`/c1b3r link`); without it only you hear it, and the panel says so. Others hear it a quarter of a second after you, so the rhythm holds whatever the network does
- **The look:** while someone plays, a music note bobs over their head for those with the client (in third person, over yours too), where the chat balloon would be; it isn't drawn through walls. `cl_instrumentNote` is whose you see: *1* everyone's (the default), *2* others' only, *0* none. `cl_instrumentEmote` is a command done as you start playing, an RPMod emote (`emsit`) or one of your custom emotes, seen as that emote is (none by default); `cl_instrumentEmoteRepeat` does it again every so many seconds while you play, for an emote that ends by itself (0, once). A model of the instrument is held too when one's in the game (`models/instruments/<harp|lute|keys|flute|chimes|marimba|horn|drums>.glm` or `.md3`, placed with `cl_instrumentHandPos`); none come with it yet
- The instruments are made by the game itself, no sound files: each note is worked out the first time it's played and kept
- `s_volumeInstruments` (0.8) is how loud instruments play, yours and others'; **Volume** on the panel

## Animation Manager

Every animation in the game, emotes made of emotes, and emotes of your own. `/animationmanager` opens it (bind it to a key).

- **Animations**: every animation of every skeleton loaded, the base game's and custom pk3s', with a search; each plays on your own model (other skeletons on theirs, or, with no model of their own, copied onto yours as **Copy this pose** would make it), drag it to turn it. The skeleton's button goes to the next one, a right click back one, its arrow lists them all to pick from. Pause it, step it a frame at a time, drag the bar through it, change its speed. **Play on me** plays it on your character, on your screen only, until you move
  - Each says where it comes from: the base game, or the pk3 that **added** it (green) or **changed** it (blue, with the base game's frames and speed beside), found by comparing the animation list in use with the base game's own copy. **All / Base / Custom** shows only those
- **Emote chains**: one command for several emotes: `/emgreet` does `/emsalute`, then `/emyes` once its animation is over. Pick the emotes from the list (or type any command), set a step's seconds or leave it to its animation's length, reorder them. They're the server's own emotes, so everyone sees them. Moving stops the chain
- **Custom emotes**: an animation, played whole or from one frame to another, at a speed, once or looping, ending with it or held until you move; then bones of it following another animation (the arm waving while the rest sits), turned (pitch, yaw, roll) or moved (X, Y, Z), picked from the skeleton's bones; tags move with their bones. The picked bone has rings and arrows on the model: drag a ring to turn it, an arrow to move it, or type the numbers. **Reset this bone** takes it back. An admin's show for everyone with this client; anyone else's on their own screen only. **Under it** plays an RPMod emote with it, so players without this client see something too
  - **Copy this pose to it** (on the Animations tab): the frame shown, of any skeleton's animation, a mod's .gla on the humanoid's bones too, copied into the custom emote as up to 32 bones turned and moved on its animation (Stand when it has none), held on that frame. Players with this client but without that .gla then see the pose. It's one pose, not the moving animation; bones the humanoid doesn't have are left out
  - **Keys**: **Add key** poses the bones again at a later time, up to 10 keys, and the emote goes smoothly from each key's pose to the next (eased in and out, turns the short way round). Click a key's number to pose it (the preview holds on it), type its time in seconds, **Remove** it; the preview's < and > step through the keys and the bar marks them. With keys, **Copy this pose to it** goes into the picked key: copy a frame into each key to play a mod's animation back for players without its .gla. A looping one goes back to the first key after the last. Shared emotes carry about 3,900 characters, so many keys on many bones can be too much: the last keys are left out and it says so. A client without keys shows the first key's pose
- Chains and custom emotes are commands of their own, named `em...` like the server's, saved in `emotes/`
- `cl_customEmotes 0` hides the custom emotes admins share

## Presets

Characters saved, and swapped to in one click: for missions, or anyone you play.

- **Presets** in the in-game menu's TOOLS panel, or `/presets`
- **Save who I am now** keeps your name, model and skin, its colours, and your sabers and their colours, with the date
- Each preset is a card: the name in its colours (RPMod's too), the character standing with its hilts in hand, the skin, the sabers and when it was saved
- Click a card to become that character at once; **Update** saves who you are now over it, **Delete** (twice) takes it out
- The **\*** in a card's corner makes it a **favorite**; **Favorites** shows only those
- **Search** finds them by name, model, skin or saber
- Up to 256, eight a page: **<<**, **<**, **>**, **>>**, the wheel, the arrows, Home and End go through the pages
- Kept in `presets.txt`

## Skin Select

Every skin of your model worn in one click.

- `/skinselect` shows the skins of the model you are: each `model_<skin>.skin` as a card, the character wearing it; click one to wear it. The one worn now is outlined
- A model made of parts (`head_`, `torso_` and `lower_` skins, as the base game's Jedi are) has a **Put together** card first: step through the heads, torsos and legs with **<** and **>**, see them together, click it to wear that combination
- The same window as the presets, with their **Presets** tab, its search and its pages; `/skinselect <model>` opens on that model's skins

## Asset Manager

What's been put on the map, where each comes from, and all of it packed into a pk3 of its own.

- `/assetmanager` asks the server what's on the map, a list after the other: the rpmodels, the rpeffects, the looping rpsounds, the overlays, and the shaders remapped
- Each shows the pk3 it's from: green from a custom pk3, grey the base game's, red not found here. **Custom only** hides the base game's
- **Build it** packs the custom ones checked into `assetpacks/<name>.pk3` in the game folder, with what they need that's custom too: a model's shaders and textures and its other LODs, a Ghoul2 model's skins and skeleton, an effect's models, sounds and shaders, a shader's `.shader` file and images. The game doesn't load what's in `assetpacks/`: move the pk3 into the game folder, or hand it to the server, for it to be used

## Discord Status

Your Discord profile shows what you're playing: "Playing ::JEDI::", the server ("On JEDI Temple"), "Playing as" your character, the players there, the time since you joined, the map's picture (Temple, Grounds, Region and Galaxy's maps; the logo on any other), and a **Join JEDI** button.

- Spoken straight to the Discord app on your computer: nothing to install, and nothing happens when Discord isn't running
- Off until you turn it on: **Setup > OpenJK-RPMOD > Discord Status**, or `cl_discord 1`; `cl_discordPrivate 1` leaves out the server and your character's name

## Esc Menu

A menu drawn by this client, with room for everything, in two looks: **Modern** or **KOTOR**. Esc still opens the game's own bar (below, **Classic**) until you pick one of them in **Setup > OpenJK-RPMOD > Esc Menu** (or `cl_escMenu`); `/escmenu` opens it anytime.

- **Modern:** the categories down the left (Game, Character, Abilities, Messages, Tools, Settings) and the picked one's entries as cards on the right, scrolled with the wheel or the bar. Type anywhere to search every entry; Esc clears the search. **Resume** and **Leave** stay at the bottom left
- **KOTOR:** as KOTOR's in-game screens: a framed panel with tabs along the top (Character, Equipment, Inventory, Abilities, Messages, Journal, Map, Options), the tab's entries on the left and the picked one told about on the right, with **Open**. A click picks an entry, a second click (or Enter) opens it. The Character tab shows you, turning, with your name and model
- **What's in it:** joining the game or spectating, JEDI's servers (their maps and players, **Connect**), Leave and Quit (each asks first), your Profile, Presets, Skin Select, Languages, the Effect Replacer, Special Moves, the Animation Manager, Radial Menus, the Chat Log, your datapad and its HoloNet, Comport and Pazaak, Feedback, every tool under Tools (Inventory in KOTOR), and Settings: Controls, Setup and the Renderer page (the game's own pages, opened straight there), the Camera (the same settings as the classic menu's camera panel, with **Back to defaults**), Console Settings and **Menu Style**
- Keys: Up and Down pick, Enter opens, Tab or Left and Right change category or tab, Backspace leaves a panel, Esc closes (a panel first)
- **Menu Style**, in its Settings or **Setup > OpenJK-RPMOD > Esc Menu**, picks Modern, KOTOR or Classic (`cl_escMenu` 1, 2, 0). `/escmenu` opens it whichever is picked, so Classic players can still reach it

## In-game Menu and Camera Settings

- The in-game menu (Esc) has no Vote, Call Vote or Add Bot, and a **CHARACTERS** button between Profile and Controls (your characters, `/characters`)
- **TOOLS** between Quick Connect and Exit opens a panel of every tool this client adds, in the menu's own look, five a page with **Back** and **Next**: the Model, NPC, Effect, Shader, Sound, Music, Animation and Asset managers, the Map Editor, the Storyteller, the Cinematic Manager, Presets, Skin Select, Languages, Radial Menus, Console Settings and [Feedback](#feedback). Each says what it does and its command; clicked, the menu closes and the tool opens. Esc puts the panel away
- **QUICK CONNECT** after Setup: JEDI Temple, Grounds, Region and Galaxy, each with its address and its map and players as the server says now (asked when it opens, or **Refresh**); click one, or its **Connect**, to go there
- **Admin flags** (`cl_adminFlags 1`, off by default): when noclip, nodraw, nonsolid or notarget is turned on for you, a small line at the bottom says which are on (green) and off (red), until they're all off. They're read from the commands' replies (noclip from the game too); it hides with the HUD (`cg_draw2D 0`, `cg_drawStatus 0`), `/adminflags` lists them, `/adminflags reset` takes them all as off
- **Setup > OpenJK-RPMOD > Camera Settings** on shows the third person camera's settings beside the in-game menu: third person on or off, distance, angle around you, height, side, tilt, how closely it follows your aim, see-through, field of view and the HUD, and **Defaults**. While it's on, the camera keeps right behind you (`cg_thirdPersonCameraDamp 1`), so it never swings round as you turn. They're the game's own settings (`cg_thirdPerson...`, `cg_fov`)
- **Camera presets**: type a name under the settings and **Save** them as it; **<** and **>** go through the saved ones, each loaded as it comes up; **Delete** takes the one named out. Kept in `camerapresets.txt`, also `/campreset`
- Nothing is shipped for it: the menus, RPMod's or the base game's, are changed as the game reads them

## Photo Mode

A free camera to take pictures: `/photomode`, or **Photo Mode** under the Esc menu's Tools.

- The view leaves you: hold the right mouse button to look around, **WASD** to fly (**Space** up, **C** down, **Shift** fast, **Ctrl** slow), **Q** and **E** to roll, the wheel to zoom. The HUD, chat and crosshair are hidden and your own character is in the picture; the game goes on round you. The camera stays within reach of you (the server only sends what's near)
- **Camera** page: zoom (field of view), roll, **Back to my view**; **Depth of field**: click the scene to focus on what's there (a person, before the wall behind them), with how much stays sharp and how blurred the rest is; a **Frame** to shoot in (Screen, 16:9, 21:9, 4:3, 1:1, 9:16), the rest darkened, with the rule of thirds' lines if wanted
- **Look** page: the cinematic camera's filters (Noir, Sepia, Old film, Night vision...) and their strength (the filter's alone); colour: saturation, contrast, brightness, warmth; lens: grain, vignette, colour fringes, scanlines; **Reset**
- **Snap** (or **Enter**) saves a PNG at your window's full size, cut to the frame, without the panel, in `screenshots/photo_<date>_<time>.png`. **H** hides the panel; **Esc** closes
- Depth of field and the Look need the Vulkan renderer; the camera, frame and Snap work with either
- An idea from a player's report

## Emote Preview

See an emote before you do it, right in the Help menu.

![](https://i.ibb.co/S4SWHNVH/openjk-x86-2026-10-14-20-20-00-737.png)

- Click an emote in Help > Emote Commands and your own character plays it next to the list, like the singleplayer datapad
- Every RPMod emote is built in; one added later is learned the first time you do it
- `/emotepreview` lists them

## Widescreen Text

An option to stop text looking stretched on widescreen monitors.

- HUD, scoreboard, chat, menus and the chat input line keep their proper shape, like TaystJK's `cl_ratioFix`
- Off by default; `/cl_ratioFix 1` turns it on

## Console Selection and Find

Select, copy and search the console with the mouse.

- Drag the mouse over the console to select its text; dragging past the top or bottom scrolls it. Double-click a word, Shift+click to stretch the selection
- Ctrl+C or right click copies it, without the color codes; right click with nothing selected pastes into the input line
- Click the input line to put the cursor there; with `con_modernInput 1` drag over it to select, double-click a word
- Ctrl+F with the mouse over the console opens a find box at the bottom right: everything matching is lit up and it jumps to the newest; Enter, Up and Down (or its arrows) go from one to the next, Esc closes it
- Full screen the console draws its own cursor; in a window your own is used

## Lists and Text Boxes

The same lists and text boxes in every window.

- Every list has a bar on its right side when it's longer than its box: drag it, or click beside it to jump there
- In a text box, click to put the cursor anywhere, Home/End and the arrows move it, Ctrl+arrows jump a word, Ctrl+Backspace deletes one
- Select with Shift or by dragging the mouse, double-click a word; Ctrl+A selects all, Ctrl+C, Ctrl+X and Ctrl+V copy, cut and paste
- A text too long for its box goes on to the lines below while you type it, so long lines (Say, NPC talk, center messages...) can be read and fixed whole

## Chat Log

The chat kept in files as you play: plain text, and a page that looks like the console. `/chatlog` opens its window, or **TOOLS** in the in-game menu.

- A day on a server is a pair of files in `chatlogs/` (in your `rpmod` folder): `2026-11-08 JEDI Temple.txt` and `.html`. Coming back the same day carries on in the same pair, with a line where you joined and left; a new day starts a new pair, at midnight too
- The `.txt` is the chat with the colours left out, each line with its time. The `.html` opens in a browser looking like the console: dark, a console font, every colour the console shows, RPMod's `^a`-`^z` and `^A`-`^Z` too. A bar at its top shows or hides each kind of chat. It's written as you play, so reloading it shows the latest lines
- **Start by itself**: recording begins on joining any server (`cl_chatLog 1`); otherwise **Start recording** does it for this server. Stopping keeps it off on this server until started again
- Normal chat always goes in; each of these has a setting: **Tells** (yours say who they went to), **Team chat**, **Whispers and comms**, **OOC** `(( ))`, **Emotes** `/me`, **Admin chat** (`<Admin>`)
- The chat is kept as it was shown: a language your character doesn't know as gibberish, NPC talk as chat. The storyteller's hidden messages and the tools' hooks never go in
- **Open page** opens today's page in your browser, **Open folder** the folder

## Chat Box

An MMO-style chat box in place of the game's chat lines. From a player's idea.

- `cl_chatBox 1` turns it on (or **Chat Box** on the Setup menu's OPENJK-RPMOD page); off by default, and off the game's chat is as it was
- **While you play:** no background, just its last lines at the bottom left, fading after `cl_chatBoxFade` seconds (15)
- **While you type** (your usual chat key: it opens in the box): a background, tabs, a scrollbar and the line you type at its bottom
  - **Tabs:** All, Local (what's said near and emotes), OOC, Whispers (and comms), Team, Admin, Tells; Tab and Shift+Tab go through them
  - **Sending:** Enter sends on the tab's channel: Team as team chat, OOC in `(( ))`, the rest as you'd say it; your capitals and long lines in parts apply as ever. Up and Down bring back what you sent
  - **Scrolling:** the mouse wheel, PgUp and PgDn, or the scrollbar; a line arriving while you're scrolled up says so
  - **Moving and sizing:** drag its tabs to move it (a click picks one), its bottom-right corner to size it; kept (`cl_chatBoxRect`)
- **Its gear** (right of the tabs) opens its settings: its colour (blue, red, green, purple, gold, grey, black), text size, background while typing and while not, which tabs it has (All always), and **Locked in place**, so it can't be moved or sized by accident
- **Your line** scrolls sideways when it gets long; Shift with the arrows, Ctrl+A or a drag of the mouse select in it (highlighted), Ctrl+C/X/V copy, cut and paste
- `cl_chatBoxTime 1` puts each line's time before it; `/chatboxclear` empties it
- The console still has every line, faded or left out by your chat range as before; the chat log keeps them too


## Minimap

A minimap in place of the game's radar, drawn on your own game from the map's file (nothing through C1B3R).

- `cl_drawMinimap 1` turns it on (or **Minimap** on the Setup menu's OPENJK-RPMOD page); off by default
- **The floor you're on:** the map from above, cut at your feet, as the Holo Table draws it. Climb stairs to another floor and it shows that one; go down and it shows the one below. A jump or a few steps don't change it
- **You** in the middle, an arrow where you look; **others** as dots: those you can see now (nothing in the way), and those your Force Sense finds (as their auras: through walls from Sense 2), dimmer. Players blue, NPCs yellow; a smaller dot is a floor above or below
- `cl_minimapRotate 1` turns it with you, round, ahead up; 0 keeps north up, square
- `cl_minimapSize` its side (120), `cl_minimapRange` how far it shows (1500 map units), `cl_minimapX` / `cl_minimapY` where (-1: at the right), `cl_minimapAlpha` its opacity
- A floor is charted the first time it's shown (a few seconds), then kept on disk with the Holo Table's
## Datapad

A datapad on your screen, used like a phone. `/datapad`, or **TOOLS** in the in-game menu.

- `/datapad` opens it: it rises in the bottom right corner, from above the force and ammo HUD down to the screen's edge, and the mouse works on it at once. **Esc**, `/datapad` again or **Close** puts it away; **Home** goes back to its apps. An app that needs the room has it bigger, on the right side of the screen
- On a wide screen with `cl_ratioFix 1` it keeps its shape, as the text does
- Its top bar shows JEDI's time: `474.08 ABY - 1345/49 GST` (the year up one each month, 474 in November 2026; the day of the month; then the hour and minute, and the seconds, in New York's time), and the server's name. Names on it show RPMod's colours, as the console does
- **Apps:** the home screen has the apps; one opens over it, and **< Back** or **Home** returns. The first is **Settings**:
  - **Colour:** what it's lit in: cyan, blue, green, amber, red, violet or white
  - **Do not disturb:** Chat's messages still come, counted as unread, but without a notice, a ringtone or a sound; DND shows in its top bar while it's on. `/datapad silent` turns it on or off, for a bind
  - **Keys:** click **Open it** or **Close it**, then press the key for it (Esc leaves it as it was). They work while you play and while it's open
  - **Your character holds a datapad while it's open:** your character plays RPMod's `/emlift` as you open it, and it ends (a moment's crouch, as C does) as you fold or close it
- **Games:** a folder on the home screen with Pazaak, WANGA, The Path, Battlecruiser, Dejarik and the Arcade. The first five are played against others on the same server, through C1B3R, which deals and checks every move. **< Games** goes back to the folder
- **Pazaak:** KOTOR's card game, against another player on the same server, through C1B3R. The datapad grows to the right side of the screen for it
  - **Play:** the server's tables, to **Join** one waiting for a player or **Watch** a match; or start one (a name, all cards or ± cards only, your deck) and wait for someone to sit down
  - **The table:** each player's 3x3 table, total, sets won and turn; your hand of 4 (the other one face down). Click a card, then **Play it** (+ or − for ± cards, 1 or 2 for the 1±2), then **End turn** or **Stand**. A turn lasts 90 s. Leaving or **Forfeit** gives the match to the other player
  - **Side decks:** build 10-card decks from every card, name them and **Save** them on C1B3R (they follow your game everywhere); **Play with it** picks the one you play with
  - **Rules** on the datapad. C1B3R deals and checks every move: nobody sees your hand or plays a card they don't have
  - The cards are the datapad's own; Jedi Academy's sounds. Art of your own in a pk3 is used instead: `pazaak/cards/main`, `plus`, `minus`, `either`, `special`, `back` (.png, .tga or .jpg) and `pazaak/sounds/click`, `deal`, `play`, `turn`, `stand`, `win`, `lose` (.wav)
- **WANGA:** a cantina card game of the backworlds, for 2 to 10 players at a table (UNO's rules). The syndicates are its colours: Crimson Dawn, the Pyke Syndicate, Black Sun and the Hutt Cartel
  - **Play:** the server's tables, to **Join** one or **Watch** it; or start one and wait for players. The host **Starts** it once there are two or more
  - **The table:** the players, their cards left and whose turn it is, the way play goes; the discards and the syndicate asked for; your hand, the cards you can play lit. Click one to play it (a wild asks for the syndicate), or **Draw** (a card you can play: play it or **Keep it**)
  - **The cards:** each syndicate has 0 to 9 and three actions: **Ambush** (the next player loses their turn), **Double-Cross** (play turns the other way), **Pay Up +2**; the wilds are **Smuggler's Run** (you name the syndicate) and **Bounty +4** (only when you hold nothing of the syndicate asked for)
  - **WANGA!:** press it as you play your second-to-last card; down to one without calling it, anyone can **Catch** you before the next player's move, and you draw two. The first with no cards wins; the host can **Play again**
  - A turn lasts 60 s, then you draw one and pass. Art of your own: `wanga/cards/crimson`, `pyke`, `blacksun`, `hutt`, `wild`, `back` (.png, .tga or .jpg)
- **The Path:** a JEDI original for two, from [JEDI's rules](https://www.jediholo.net/archives/documents-2/the-path/): a 5x5 board, each player's Master on their Force Nexus and four Padawans
  - Five of the sixteen Techniques (Jung, Jung Ma, Shun, Sai, Flowing Water, Dulon, Shii-Cho, Makashi, Soresu, Ataru, Shien, Djem So, Niman, Sokan, Jar'Kai, Trakata) are dealt: two each and one shared. The board is always drawn from your side
  - **A turn:** click one of your pawns, then a lit square (a solid one is your first Technique's, an outlined one your second's): it moves there and takes a pawn of the other's on it; the Technique used is swapped with the shared one. With no move at all, **Only swap** one
  - **Winning:** take the other's Master (Mastery of Body), or bring your Master onto their Nexus (Mastery of Spirit). A turn lasts 90 s, then a move is made for you
- **Battlecruiser:** two fleets on ten by ten waters, each hidden from the other (Battleship's rules), for two: `/datapad battlecruiser`, or `/battlecruiser` from the console
  - **The fleet:** a Star Destroyer (5 squares), a Mon Calamari Cruiser (4), a Nebulon-B Frigate (3), a CR90 Corvette (3) and a Gunship (2)
  - **Placing:** pick a ship from the list, then the square for its bow; right-click, R or **Turn** turns it across or down, and a ship placed is picked up again with a click. **Random** places the rest, **Ready** locks it in. After 2 minutes, what's left is placed for you
  - **Firing:** one shot a turn at their waters, hit or miss; a sunk ship is named and drawn, and both fleets' lists say what's afloat. Your own waters sit under theirs with their shots on them. Sink the whole fleet to win. A turn lasts 60 s, then a shot is fired for you
  - Watchers see both sides' shots, and the ships only as they sink. C1B3R keeps each fleet from the other till then
- **Dejarik:** the holochess of the films, for two, contributed by Vytorin: eight creatures dealt at random, four a side (Cyan and Amber), on a round holotable of a centre and two rings of twelve. `/datapad dejarik`, or `/dejarik` from the console
  - **Rules:** chosen as you start a table. **Kelly D6** (Mike Kelly's): a D6 for each point of attack against one for each point of defence. **DalsianDon D20**: a D20 and a second die plus the rating each side; holding the centre for three of your turns, unattacked, also wins
  - **A turn:** two actions. Click your creature, then a lit cell (it moves exactly its move rating, through empty cells) or an enemy next to it: an attack shows its exact odds first, then **Confirm attack**. The margin decides: 7 or more eliminates the defender, 1 to 6 pushes it (the attacker picks the cell, a free action), 0 to -6 pushes the attacker back (the defender picks), -7 or less eliminates the attacker. No hit points
  - **The end:** one creature a side, a final duel on their highest rating, rolled till one wins by 7; a side with nothing it can do passes, and two full turns of that is a draw. A turn lasts 90 s, then a move is made for you. Each roll is explained under the board
  - **The look:** each creature a token in its side's colour, walking cell by cell and shaking as blows land. A pk3 can give them animated bodies: `models/dejarik/<creature>/model.glm` with its `model.cfg` (rootBone), `animation.cfg` (DJ_IDLE, DJ_WALK, DJ_ATTACK, DJ_HIT, DJ_DEATH, DJ_VICTORY, DJ_DEATH_V_<killer>, DJ_FINISH) and skins, sounds in `sound/dejarik/<creature>/`; attacks then play as a close-up (Space skips). Creatures: savrip, monnok, ghhhk, houjix, strider, ngok, klorslug, molator
  - C1B3R deals it and rolls every attack, so no game can choose its dice; a move made on a table that's changed since (a second click) is turned down
- **Arcade:** four games for one, in the Games folder, with a high-score board for each that everyone with the client is on (an idea from a player's report)
  - **Sarlacc:** grow by eating, without biting your own tail or the walls; faster every 5 fruit (arrows or WASD)
  - **Droid Dash:** a Jedi runs; jump the droids rolling at you (Space or Up, held for higher) and duck the probes (Down); faster the longer you run, a metre a point
  - **Skyhopper:** lift a little ship (Space, Up or a click) through the pylons' gaps, which close as you go
  - **Bot Blaster:** waves of droids coming down; move left and right, fire with Space (the blaster heats: let it cool), three lives
  - **The board:** a game's page shows its top 10, and your place. A run that beats your best goes on it through C1B3R, under your main character's name; it needs your game linked (`/c1b3r link`), and your bests are kept on your machine either way. C1B3R turns down a score the game couldn't give in the run's time
  - **P** pauses, and so does putting the datapad away or opening another app; a key goes on. Enter after a run plays again
  - Pictures of your own replace a game's shapes: `gfx/arcade/<sarlacc|dash|sky|blaster>/<thing>` (png, tga or jpg)
- **Dice:** the Dice Master, on the home screen: rule systems for roleplay, your character's sheet in them, and rolls, through C1B3R (an idea from a player's report)
  - **Systems:** RPMod admins make them (**New system**): a die (1d20, 1d100, 2d6...), how far past the DC a roll goes to be critical (10 as in Pathfinder), whether rolling the most or a 1 moves it a degree, the XP a trait point costs (dearer each level, or not) and the most points in a trait. Then its **Traits** (Force Control, Agility...), **Classes** and **Actions**, each with a name and what it is
  - **A class:** its XP to start with, more by rank in the Order (Initiate, Padawan, Knight, Master, or any rank RPMod names), the points in traits it starts with, free, and the traits it raises (all, or the ticked ones)
  - **An action** ([Telekinesis]): the traits added to the roll, each times a number (Force Control x1, Lore x0.5), a bonus or a malus by class, and the DC unless one's given
  - **Your sheet:** open a system and **Join** it with a class; spend your XP with - and + on your traits and **Save points**. Your rank in the Order is RPMod's word for it, and XP a master grants adds to it. Each character has its own sheets, and you can change class (your points start again) until a master locks your sheet
  - **Rolling:** **Roll** by an action, against its DC or the one you set; or `/dicemaster roll <action> [dc]`. C1B3R rolls the dice, never your game: the dice, plus your traits' points times their numbers (rounded down), plus your class's bonus, against the DC. It's a **critical success** past the DC by the system's margin, a **success**, a **failure**, or a **critical failure** short of it by the margin
  - **Seen by:** a notice in the top left, as a whisper's, `:: Kenta rolls Telekinesis: 14 + 5 = 19 vs 15, Success ::`, for everyone with the client within RPMod's chat range of the roller (as your chat range settings have it), and in the console; the system's masters see every roll in it wherever they are. Your page lists the last rolls you saw
  - **Masters:** the system's owner and the RPMod accounts it names run it: **Edit** it, and on **Players** see the characters in it (here or not), **grant XP**, **Lock** a sheet, and **Ask a roll** of an action from a player here. Asked, a player gets a notice and a banner on the Dice app (**Roll** or **Not now**), or rolls it with `/dicemaster roll`. The owner alone names the masters and deletes it
  - It needs your game linked (`/c1b3r link`) and a character (`/characters`)
- **Chat as your characters:** Chat is the character you play's. Your main is reached by everyone, as ever; a secondary or extra character can be given a **handle** and chat as itself
  - **Its handle:** in `/characters`, pick it, then **Chat: Set one** (3 to 20 letters, digits, dots, dashes or underscores, unique; also on C1B3R's web pages). Without one it's out of Chat: playing it, Chat says so
  - **Reaching it:** others type its handle in the field at the top of Chat and **Add**; it's in their list from then on (an **x** forgets one nothing was said with). Its handle never says whose it is: nowhere in Chat is an account shown
  - **As it:** playing it, you write as it and see its conversations and groups; another character played, Chat is that one's. What's sent to one of your characters you aren't playing waits for it, without a notice, until you play it
  - **Groups** take characters by handle too. You can't message your own characters, nor your other accounts'
  - **HoloCall** goes as your main, so it's only offered while you play it, to someone's main
  - **Taking it:** **Cam** beside Send, or `/datapad chat camera`. A camera at your eyes: the mouse turns it, WASD, Space and C move it within reach of your head (never through a wall), so turned round it takes you. A click or Enter takes the square in its frame; Esc goes back without one
  - **Sending it:** Chat shows it to **Send**, **Retake** or **Cancel** (`/datapad chat camera send` sends it). It goes as a JPEG of 512x512 at most, through C1B3R, and shows in its bubble; a click shows it large
  - **Having it:** the others' games download it as they see it, into `rpmod/chatpictures/<id>.jpg`; yours is kept there too. C1B3R keeps it only until everyone it went to has had it, and 30 days at most: then its bubble says it expired
- **HoloCall:** call another player, on any server, and see and talk to each other as holograms (an idea from a player's report, #51)
  - **Calling:** **HoloCall** at the top of a conversation in Chat, or `/holocall <account>`. They're rung (a notice and the ringtone, none with Do not disturb): **Answer** or **Decline** on their datapad's Chat, or `/holocall answer`
  - **The hologram:** once answered, each of you appears to the other a step in front of them, in blue, turning as you turn and playing your emotes and moves. Everyone near it with the client sees it. **Move it here** (or `/holocall here`) puts it where you aim, on a holo pedestal say
  - **Talking:** what you say in chat during the call reaches them too, and shows around your hologram as chat from it (`[Holo] Name: ...`), read by those near as chat is, by RPMod's chat range. `/holocall say <text>` says it to the call only
  - **Group calls:** in a call, **Add to call** at the top of a conversation in Chat (or `/holocall add <account>`) rings them too; answering joins them, up to 6 in all. Anyone in the call can add. Everyone appears as a hologram to those on other servers, and what they say reaches them there; members on your own server are there in person, so the call shows you neither their hologram nor their words again. On each server the first member there places the others' holograms, in an arc in front of them, and **Move it here** moves the arc (only they can). **End** leaves: the call goes on till one is left. A call of two stays as before, a hologram each wherever they are
  - **Speaker:** **Speaker** on the datapad's Chat (or `/holocall speaker [on|off]`) lets what's said around you through too: public chat and /me's from within `cl_holocallSpeakerRange` units (512) reach the other side, read around your hologram there as `[Holo] Name (through You): ...`, so someone off-world can sit in on a class. Your own words go anyway; comms, team chat and whispers never do. Only while you're on different servers (one server's chat would come back to it): C1B3R turns it off if you come to the same one. Each side has its own, and the other sees when yours is on (an idea from a player's report)
  - **End** on the datapad, or `/holocall end`; a ring not answered in 30 seconds is missed. A line under the top right says who you're with while it lasts
  - It goes through C1B3R: both games linked (`/c1b3r link`), and a character set up
- **Visions:** how your character sees the world. The world's view changes, the HUD doesn't; with OpenGL, or Vulkan with `r_fbo 1`
  - **Your character's sight:** a trait. On `/inspect`, **Edit**, the **Traits** page, tick one: **Blind: Force Sight**, **Protanopia**, **Deuteranopia**, **Tritanopia** or **Achromatopsia** (or **None**), one at a time. Saved with the panel, your game shows you the world that way while you play that character; others see **Sight:** on your panel, unless you hide it with its eye
  - **A visor:** an item of the new **gear** kind, granted by RPMod's admins (the inventory's staff tools, the world editor, the web, or `/item` in Discord), its **Gear** a **Visor** and its **Technical** setting **Night** or **Thermal**. **Put on** in your inventory shows its vision over your character's own, **Take off** goes back; given away, it comes off
  - **force:** Force Sight, for a Miraluka or a blind Jedi: the world dark, only its edges drawn in faint blue-white, what's bright (lamps, the sky, a saber) as it is; living beings, you too, show their aura's outline as Force Sense 3 shows it, with a soft glow round it breathing slowly, in their alignment's or their own colour (a dark one brightened enough to be seen), whether your Sense is on or not; a droid, with none, shows nothing. Motion blur pauses while it's on, so turning the camera doesn't blink. Not through walls: that's Sense
  - **night:** a night visor: the dark amplified, in green, with grain
  - **thermal:** a thermal visor: the world cold in blues and violets, living beings hot
  - **protanopia**, **deuteranopia**, **tritanopia**, **achromatopsia:** colour blindness (no red, no green, no blue, no colour at all)
  - A storyteller cinematic's filter or photo mode's look shows over a vision while it lasts; the vision's back after
- **Force Sense's auras:** while your Sense is on, each being around you shows an aura in place of the game's shell, as in KOTOR (`cl_senseAura 0` keeps the shell)
  - **Its colour:** their character's alignment: **Light Side** blue, **Neutral** white, **Dark Side** red. A trait on `/inspect`, **Edit**, **Traits** (one of the three; not set is Neutral). Others see **Alignment:** on your panel unless you hide it with its eye; Sense shows it anyway
  - **Your own colour:** under Alignment, **Aura**: type `r g b` or pick a swatch, **Own colour** for the alignment's, or **Off (droid)** for no aura at all (no cloud, outline or light). It has to suit your alignment: the **Light Side** bright colours but red, **Neutral** white or very faint ones, the **Dark Side** dark ones, red or black. One that doesn't is said so, and your alignment's own shows. A dark colour darkens what's round you, a shade tinted its colour (rend2 shows it as a dim light). Also on C1B3R's web pages
  - **Sense 1-2:** in sight, the outline of their body, as Sense 3; behind a wall, a soft cloud of that colour drifting where they are. **Sense 3:** the outline of their body. **Sense 4-5:** the outline, and the Force's energy flowing through them in lines (brighter at 5)
  - **The light:** a glow around them and on the walls near them, as big as their RPMod level (worked out from their class and XP, as RPMod's class pages list it), whatever your Sense level
  - **Through walls** from Sense 2, as the shell was: behind a wall, an outline shows as a glowing silhouette
  - **Mind Trick hides them:** someone Mind Tricking you (RPMod's Cloak) is sensed only by a Sense at least as high as their Mind Trick: Sense 1 finds Mind Trick 1, 2 finds 2, up to 5. Below it they stay hidden, aura and all. Their Mind Trick level is RPMod's, through C1B3R; one it doesn't know keeps them hidden. `/aura` lists who's Mind Tricking you and whether your Sense finds them
  - **Your Sense level** is RPMod's own (the game itself can't tell 3, 4 and 5 apart); one dialled down in game goes by your `forcepowers`, which RPMod keeps as your Sense is. `/aura` says what each one says. Players C1B3R doesn't know and those without an alignment show Neutral at the smallest size. NPCs go by their team, as the crosshair colours them: enemies (red) the Dark Side, allies (green) the Light Side, those of no team (yellow) Neutral; R2 units, protocol droids and vehicles (speeders, fighters, walkers) have none; an animal ridden (`VH_ANIMAL`, a tauntaun) keeps one
  - `/aura self` shows your own aura on you (third person), as others sense it; `/aura off` hides it
  - Through C1B3R; the outline needs the release's OpenGL or Vulkan renderer (rend2 tints the old shell instead)
- **Telepathy:** reach into another player's mind with Force Sense, on the same server, and think to them; no one else reads it. An idea from players
  - **Reaching:** `/telepathy <player>` (a name, part of one, or a client number). You need Sense (RPMod's: your game linked in Discord), and them within its reach: Sense 1 600 units, 2 1200, 3 2500, 4 5000, 5 the whole map
  - **Being reached:** Sense's sound, a notice and a line at the top right: `/telepathy accept` or `decline`; unanswered, it goes after 30 s. Your game closes your mind on its own to someone out of their reach
  - **Forcing in:** `/telepathy <player> force`, when your Mind Trick (RPMod's) is stronger than their Sense: linked at once, with Mind Trick's sound. They can't break free for 10 s, then `/telepathy end`. C1B3R logs every forced link, never what's thought
  - **Thinking:** `/telepathy say <text>`: they read it as `[Mind] Name: ...` in the chat box, the console and the chat log, and you see what you sent. It comes through as clearly as the caller's Sense, both ways: at 1 a few words of each line, the rest lost (`...`), at 2 its first six words, from 3 all of it. You're told what they caught when it was less
  - **Ending:** `/telepathy end` from either side; also when one leaves, after 5 s out of reach, or after 10 minutes without a thought. One link at a time
  - Through C1B3R; both need the client, the one reached needn't be linked
- **Holo Table:** a map to plan on together, any map, seen from above (**Holo Table** on the datapad's home screen, `/holotable`, or using a display in the world)
  - **The lobby:** the server's tables (4 at most, 8 people each), **Join** one, **New table** (charted on the map where you stand) or **Load saved**. Whoever starts a table owns it: only they change it, unless they turn **Everyone edits** on
  - **The map:** drawn on your machine from the map's own file, any installed map (**Map** picks another: "not your map"), its floors seen from above, cut at a height (the slider at the right of the board, ^ and v): floors at it bright, those below dimmer, walls and steps outlined. Grid with map coordinates, N, a scale bar; drag to move it, the wheel zooms where you point, **Me** centres on you, **Fit** shows it all. You're on it as YOU on your own map. Charting a map takes a moment the first time; it's kept after
  - **Tools:** select (drag a thing to move it), draw (freehand), marker (numbered 1, 2, 3...), arrow, label (type its text, then click as often as you like; click the tool again to retype it), ping (a flash everyone at the table sees, with your name), ruler (only you see it), erase; the width of lines, five colours, undo (your last)
  - **The panel:** the table's name and owner, who's at it (**Share my position** shows where you stand to the others, as an arrow with your name), everything on the table in its colour, each with its x; **Save** to one of 4 slots on your account, **Rename**, **Display**, **Clear**, **Leave the table**. While you're at a table, a line at the top right says which (`cl_holotableHud 0` hides it)
  - **Framing (the owner):** zoom and pan to the part that matters and press **Frame**: that part is charted again at full sharpness, and everyone at the table, and its display, sees it framed so; **Whole** brings back the whole map. For maps whose play area is small within their bounds (`/holotable frame [whole]`)
  - **Maps you haven't got:** each game draws the map from its own copy, so a game that has the map sends its chart (each slice once) through C1B3R; a game without it draws that picture, with the markers and drawings on it, the nearest slice charted to the height asked. Until someone with the map has opened it on a table, the board says no one has shared its chart yet
  - **Displays:** screens placed in the world by staff with the world editor (**New display**: Small 128x72, Medium 256x144, Large 512x288 or Square 256x256; a black screen or a holo one, light only; one side or both). Used, one opens the Holo Table; a table's owner puts their table on the display they stand by (**Display**), and everyone near sees it there: its name, the map with what's on it, an "on the board" list and its owner. With nothing on it, it says NO SIGNAL
  - Through C1B3R: starting a table, saving and loading need your game linked (`/c1b3r link`); joining a table only needs C1B3R
- **HoloNet:** JEDI's news from jediholo.net, read by your game straight from the site: the latest articles listed (title, date, author, category), one opened whole with its pictures, scrolled with the wheel, and **Open on the web**. Read again every 10 minutes, or with **Refresh**
- **Comport:** JEDI's forum, as datapad pages: the forums by category, a forum's topics (pinned ones first, with their replies and views, page by page), a topic's posts with their quotes and pictures, and **On the web**
  - **Log in** with your Comport name and password to read what needs an account, and to **Reply** to a topic (Enter starts a new paragraph; BBCode as on the site). The forum's own messages show if something's refused (posting too soon, too short...)
  - Your password goes to the Comport alone, over HTTPS, and is never kept. **Stay logged in** keeps only the forum's cookies, in `datapad/comport.cookies` in your game folder (keep that file to yourself); **Log out** removes them. Without logging in, **Read as a guest** shows what the forum shows visitors
- Pictures (HoloNet, Comport) are kept in `datapad/cache/`, emptied by itself past 64 MB. JPEG and PNG show; WebP pictures show as a placeholder
- `/datapad open`, `/datapad close`, `/datapad settings`, `/datapad pazaak`, `/datapad holonet` and `/datapad comport` go straight there
- `/datapad pos <x> <y>` opens it elsewhere, on the 640x480 screen; `/datapad pos` puts it back above the HUD

## Long Chat in Parts

Say more than the server keeps in one message.

- `cl_chatSplit 1` (off at first, or Long chat in `/consolesettings`): a chat too long is sent in parts, "--" at the end of one and the start of the next, its colour carried on
- The parts go a second apart, as the server ignores commands closer together (`cl_chatSplitDelay`, 1100 ms)
- `cl_chatSplitLength` is how much the server keeps of one message (149 in the base game); a spoken language's tag is counted in
- `cl_chatSplitCommands` lists the chat commands split (`say say_team tell:1 me`); *:1* keeps one word, as tell's player, in front of each part. `cl_chatSplitMark` is the mark (*--*)
- A long `/me` is split too, each part its own emote line, and so is what you type in the chat box

## Chat Capitals

Your chat starts its sentences with a capital, even when you don't.

- `cl_chatCapital 1` (off at first, or Capitals in `/consolesettings`): a message, and each sentence in it, starts with a capital: *hi. how are you? fine* goes out as *Hi. How are you? Fine*
- A sentence ends at a . ! or ? and a space; *...* is a pause and leaves the next word as it is, and *3.5* or a web address are left alone
- `cl_chatCapitalEmotes 1`: each emote's first letter too, `::waves::` as `::Waves::`; a message starting with an emote gets its capital after it
- `cl_chatCapitalCommands` lists the commands it works in (`say say_team me`); private messages are left as typed

## Console Key

Open the console with a key of your own, and free the key under Esc.

- `/con_keybind <key>` makes that key open and close the console, `/con_keybind none` takes it away; also **Its key** in `/consolesettings`, Typing and keys
- It works over menus and the managers too, unless it's a key that types something
- `cl_consoleTildeKey 0` (**Key under Esc**) makes the key under Esc an ordinary key, to type \` and ~ or bind it to something else; the settings window only turns it off once the console has a key of its own
- Shift+Esc always opens the console

## Saber Light

Lightsabers light up what's around them in their own color, pulsing as they hum.

- `cg_saberlight 1` every blade lights the walls, the floor and the people near it; *2* only your own; *0* off (the default)
- In the blade's own color, RGB blades too, pulsing gently and following the blade along its length, so a long blade lights along all of it
- **Pulse styles** (`cg_saberlightPulse`): **base** the slow pulse (the default), or as the films' blades flickered: **ep1** steady with a subtle flicker, **ep2** a flicker barely seen, **ep3** steady, no flicker, **ep4** a fast, hard flicker, **ep5** a fast flicker, **ep6** subtle but quicker than base. Each blade flickers on its own. From a player's idea
- It takes the place of the game's own steady saber light
- On your screen only, nothing is sent: you see everyone's blades light up, whatever client they use
- Needs dynamic lights on (`r_dynamiclight 1`)

## NPC Names

Put the crosshair on an NPC and its name shows, as a player's does, in the same place and lettering.

- `cl_npcNames 1` shows the targetname of the NPC under the crosshair (the default); NPCs without one show nothing; *0* off
- Only RPMod's `npc list` says who's who, and it's for admins, so nothing shows until an admin with this client runs `/npcnames`: it reads the list quietly and sends the names as they are then to everyone with this client, the admin included. Names not made for roleplay stay out of the way until an admin wants them
- NPCs spawned and players who joined after that need another `/npcnames`. `/npcnames clear` takes them back from everyone

## RPMod Colors in the Console

All of RPMod's extra colors now show properly in the console, instead of being stripped out.

![](https://i.ibb.co/MHmNM5n/Screenshot-2026-10-09-135207.png)

- Draws all 62 RPMod color codes (^0-^9, ^a-^z, ^A-^Z) in the console and the chat lines at the top of the screen, with RPMod's exact colors
- Only on RPMod: other servers look the same as before
- Set `rpc_removeExtraColorsInConsole 0` to use it
- `/colorcodes` prints your name with every code visible and drawn in its own color, handy while editing your name
- `/colorcodes <text>` does the same for any text
- What you type in the console and the chat box shows in its colors as you type it, RPMod's too, the codes still showing

## Chat Range in the Console

RPMod's chat ranges, now for the console too: chat from far away can fade out or stay out of your console.

- Works like RPMod's `rpc_chatRange_*` settings for the chat box, with its own settings for the console, so you can set them differently
- `rpc_chatRangeConsole_mode`: 0 shows all chat as normal (default), 1 fades chat by distance, 2 also leaves out chat from beyond the max range, 3 only shows chat from closer than the min range
- Comms (`Comm-<name>: ...`) are never faded or left out: they come over the comm, however far their sender is
- `rpc_chatRangeConsole_min` (128): chat from closer than this is fully visible
- `rpc_chatRangeConsole_max` (1024): chat from this far or farther is at the minimum alpha, or left out in mode 2
- `rpc_chatRangeConsole_alpha` (25): how visible the farthest chat stays, in percent
- /me lines too, by how far the player is from you; someone out of sight counts as beyond the max range
- Your chat box and chat sounds don't change

## Whispers

Characters whisper in ^k. With `/cl_whisper 1`, only those close by read it.

- Up to `cl_whisperHear` (128) units away, the whisper shows as it is
- Up to `cl_whisperNotice` (384), it's left out of the chat and RPMod's notification says *:: You hear <name> whispering... ::*, the name in its colors
- Farther, it's only left out
- Only the ^k parts go: the rest of the line, in other colors, shows as ever, and a line that was all whisper doesn't show at all
- Works for say and /me, in the chat box, the console and cinematic subtitles; your own whispers always show

## Background Exec

Run long *.cfg* scripts without being stuck until they finish.

- `/exec` keeps running a script's *wait*s in the background, so you can move, type and run other commands while it plays out
- Run several scripts at the same time
- `/execlist` lists the scripts still running
- `/execstop` stops all of them, `/execstop <file>` only that one

## Load a pk3 while playing

Put a new pk3 in the game's folder and use it at once, without a vid_restart.

- `/loadpk3` loads every pk3 added to the game's folders since the game started; `/loadpk3 <name>` only that one
- Models, skins, shaders and sounds the game couldn't find before are looked for again, and the new pk3's .shader files are read
- Players using a model from the new pk3, who showed as Kyle, change to it straight away; the map's models and sounds in it load again too
- A pk3 that changes files the game already loaded, or a map, still needs a vid_restart or the next map
- Not on a pure server: it only lets you use the pk3s it lists
## Fighter Takeoff Guard

Hold jump to take off in a fighter without being launched into a boost the moment you leave the ground.

Your game now tracks when the takeoff is about to end and stops sending jump until you let go of the key, so the ship lifts off and stays put

### Separate boost key

- `+vehboost` fires a fighter's boost on its own key, e.g. `/bind shift +vehboost`

### Commands

- `/cl_fighterTakeoffGuard 0` turns the guard off and brings back the old behaviour (*1* by default)

## Looking Around

Players look with their whole body, and you can look with your head alone.

- **Leaning with the look**: looking up, a player leans back; looking down, forward over the waist, not only with the head (as MBII's do). `cl_lookLean` sets how much: 2 by default, 1 as the game does it, 0 to 4. Everyone you see leans so, on your screen
- **Head only** (`+headlook`, e.g. `/bind alt +headlook`): held, the mouse (or the arrow keys) turns your head, up to 75° to either side and 50° up or down, and your body stays as it faces; let go and it turns back. Your view turns with it in first person; in third person the camera stays and you watch your character look round (`cl_headLookView`: 0 never, 1 in first person, 2 always)
- Others with the client see your head turn, sent through C1B3R a few times a second while it's turned

## Toggle Crouch

Stay crouched without holding the key.

- `/cl_crouch 1` keeps you crouched while on foot, e.g. `/bind c "toggle cl_crouch"`
- Jumping still works, and it has no effect in vehicles, in water, while flying or spectating

## Wall Stick

Stay on a wall you grabbed while you chat.

- `/cl_wallstick` turns it on or off; grab a wall holding jump as usual and you stay on it
- Chatting, typing in the console or opening a menu no longer drops you; press jump again to push off

## Background Audio

Keep hearing the game with it minimized or another window in front.

- JKA turns its sound off while its window isn't the one in front, until you come back to it
- **Background Audio** in Setup > Sound, under EAX, or `/s_backgroundAudio 1`, keeps it playing (off by default; the row hides while EAX is on)
- While a cinematic with sound plays (`/rpcinematic`, a RoQ or an HD video), the sound always keeps playing, the setting on or off: paused, it fell behind the picture and beeped once you came back

## Console Settings

Make the console look the way you like.

- `/consolesettings` opens a window over the console, which stays down so every change shows as you make it
- How see-through it is, how big its letters are and how far down the screen it comes
- The picture behind it: the standard one, an image of yours (put .jpg, .png or .tga files in a `consolebg` folder in your RPMod folder), or any image or shader typed in
- Easier to read: a font of your choice (the console's own, Arial, Ergo, OCR or A New Hope), a shadow or an outline behind the letters, more room between the lines, margins at either side, the picture behind it darker
- Colours: plain text in white, soft white, light grey, light yellow, amber, light green or light blue; dark colours lit up, or every line in the one colour; red-green or blue-yellow colour-blind colours; nothing faded, far chat neither
- Timestamps shown or hidden
- The lines over the game get their own letter size, and stay as long as you like; long ones go on to the next row instead of off the screen
- **Typing** *(both off at first)*: **Console line** (`con_modernInput`) lets a long line in the console go on to more rows, with Ctrl+arrows to jump a word, Shift or the mouse to select (double-click a word, right-click copies) and Ctrl+A, C, X and V, in the chat box too. **Long chat** (`cl_chatSplit`) sends a message too long for the server in parts a second apart, "--" between them
- **Typing and keys** tab: the console line and long chat, **Capitals** (disabled, each sentence, each emote's, or sentences and emotes), and **Opening the console**: its own key (click, then press the key), **None**, and whether the key under Esc opens it
- "Everything as it was" puts it all back. The settings are `con_opacity`, `con_scale`, `con_height`, `con_background`, `con_font`, `con_textShadow`, `con_lineSpacing`, `con_margin`, `con_bgDarken`, `con_textColor`, `con_contrast`, `con_colorblind`, `con_noFade`, `con_timestamps`, `con_notifyScale`, `con_notifytime`, `con_modernInput`, `cl_chatSplit`, `cl_chatCapital`, `cl_chatCapitalEmotes` and `cl_consoleTildeKey`

## Model Safeguards

Don't get disconnected by a model the game can't draw.

- A model with more than 999 verts on a surface disconnects you as it loads
- `/cl_safeModels 1` shows such a map object as a missing model instead, with a warning in the console
- `/cl_safePlayerModels 1` shows such a player or NPC model as Kyle instead, with a warning in the console
- They protect the models loaded after you turn them on

## Update Check

Know when there's a newer OpenJK-rpmod.

- Each time the game starts, it asks GitHub for the newest release, without holding the game up
- When yours is older, the console says so and the main menu shows it at the bottom
- `/version` shows your version and the newest, with the link to download a newer one; `/version check` asks again now
- `/cl_updateCheck 0` never asks
- A build made between releases is named after the next one (`v0.7.4-dev-g5cc1ce8`), and is out of date once that one is out
- On Linux and macOS it needs libcurl, which macOS always has and most Linux systems do; without it the game runs as ever, only without the check

## Feedback

Send a bug or an idea for the OpenJK-RPMod project, and read the answers, without leaving the game. Not every idea will be in RPMod itself.

- **Feedback** in the in-game menu's **TOOLS** (Esc), or `/feedback`, opens the window; `/feedback` works from the main menu too
- **New report**: a bug or an idea, a title, and what happened (what you did, what happened and what you expected) or what the idea is. The game's version, renderer, map and server go with it, shown under the text before you send
- A report goes with your RPMod account, read from `rpinfo` without showing it in the console: you send it from an RPMod server, logged in. Logged out, or from the main menu, the window says so and nothing is sent
- It's answered on the project's Discord, and marked planned or fixed, or closed
- **My reports** lists what you've sent, with its status: open, planned, fixed or closed. Pick one to read what you wrote and its answers, and answer them; a closed one can't be answered any more. My reports works from the main menu too
- The game asks for news when it starts and every few minutes after (every 30 seconds while My reports is open). A report with news has a yellow mark, the tab says how many, and the console says what's new: an answer, a new status, or both. `/feedback` then opens on it
- Reading the answers needs no login: your game makes a private key the first time you send a report, kept in `feedback.key` in your game's home folder, and only that key sees your reports. Another computer, or the file deleted, doesn't see them
- One bug or idea a report, please: each is answered on its own. A few reports an hour at most
- On Linux and macOS it needs libcurl, as the update check does

## C1B3R: Everyone with the Client Connected

The tools share what they do with everyone with this client ("hooks": NPC walks and talk, cinematics, objectives, map edits, the sky, emotes, shared shaders and effects...). They go through C1B3R, the project's service (the feedback bot made bigger), and never through the server: players without the client see nothing of them.

- Once loaded into a server, your game opens a session with C1B3R and keeps a line open: what the others send reaches you as soon as it's sent. Everyone with the client is connected and receives, logged in or not
- **Sending is for admins, and staff say who:** a hook you send goes to C1B3R once, and on to everyone with the client at the same moment, so a long cinematic or map edit reaches 20 players as fast as one. To send, link your game once:
  1. In game, logged in to your RPMod account: `/c1b3r link`. Your browser opens C1B3R's page for it, showing your game and account
  2. Press **Continue with Discord** and authorize on Discord's own page (it only tells C1B3R who you are). Staff are asked to approve it, with Approve and Deny buttons
     - Or, without a browser, type `/link <code>` in Discord with the code the console shows (good for 10 minutes), in the project's server or in a DM with C1B3R; `/c1b3r discord` adds C1B3R to your Discord account for that if you're not in the server
  3. Your game keeps a token from then on (`cl_c1b3rToken`, in your `.cfg`: keep it to yourself) and connects with it on every server. Once staff approve, it sends, while you're logged in to the RPMod account you linked; the console says when
- A player's own things (their music, player shaders, effect swaps, custom emotes, head turns) go for any approved link. The tools' (cinematics, stories, NPCs, the sky, objectives, map edits, NPC names) need an RPMod admin rank, by RPMod's own word: on JEDI Temple Department Head, Council or God
- Not linked, waiting for approval, or logged in to another account, your hooks show on your screen only, and the console says why. Staff can revoke a link with the button under it; `/unlink` in Discord or `/c1b3r unlink` in game ends it too. C1B3R keeps only the token's fingerprint, and the token works only with your game's own private key; it never shows your account to other players
- Hooks don't go through `rpnotify` any more: a client from before, still using it, neither reaches this one nor hears from it
- `/c1b3r` shows your link (connected, linked, approved, the RPMod account you're on); `/clientusers` shows who on the server has the client: linked, and who sends
- `cl_c1b3rUrl` is C1B3R's address (it was cl_presenceUrl and cl_feedbackUrl); empty, nothing is shared and hooks show on your screen only. On a server of your own (`/devmap`) hooks show on your screen only

## Vulkan Renderer *(experimental)*

[TaystJK](https://github.com/taysta/TaystJK)'s Vulkan renderer comes with the game, next to the usual OpenGL one, which stays the default.

- Setup's RENDERER page (under DEFAULTS, in the main menu and in game) picks it and sets what's below; Apply restarts the video with them. The rows for Vulkan's own settings show once Vulkan is picked; the effects that need **Post Effects** (`r_fbo`) show under it once it's on, and *More Settings >* at the bottom goes through three more pages of them; the last has bloom's look: its strength, its threshold, what counts as bright and its colour (`r_bloom_intensity`, `r_bloom_threshold`, `r_bloom_threshold_mode`, `r_bloom_modulate`)
- Or by hand: `/cl_renderer rd-vulkan` then `/vid_restart` switches to it, without leaving the server; `/cl_renderer rd-vanilla` and `/vid_restart` switch back
- Anti-aliasing (`r_ext_multisample 2`, 4 or 8), bloom (`r_bloom 1`), HDR (`r_hdr`), dithering (`r_dither 1`) and a render resolution of its own (`r_renderScale`, `r_renderWidth`, `r_renderHeight`); most of them need `r_fbo 1`
- `r_vbo 1` and `r_vbo_models 1` keep the map's and the models' surfaces on the graphics card, for more frames per second
- `r_device` picks the graphics card when there's more than one
- **Grass and bushes in dynamic light**: a map's surface sprites (its grass, bushes and flowers) are lit by a saber, a fire or a shot near them as the ground under them is, by the view's 8 nearest dynamic lights; `r_spriteLights` how much (0.7; 0 not at all)
- **Surface relief** (`r_relief 1`, then `vid_restart`; doesn't need `r_fbo`): dynamic lights and lit sabers (`cg_saberlight`) pick out the relief of stone, metal and cloth, worked out from each texture's own shading, with a little shine. `r_reliefStrength` is how deep it looks (8), `r_reliefSpecular` how much lit surfaces shine (0.35). It shows where per-pixel dynamic lights reach (`r_dlightMode 2`, the default): the map, doors and lifts, and simple models, not player and NPC models. On the RENDERER page as **Surface Relief**
- **Supersampling** (`r_ext_supersample 1`, needs `r_fbo 1`): the picture drawn at twice the width and height and scaled down to the window, smoothing every edge, for about four times the drawing. Screenshots come out at the larger size
- Effects of its own, each off until turned on, all needing `r_fbo 1`; all but colour grading are on the RENDERER page too:
  - **Ambient occlusion** (`r_ssao 1`): corners, creases and the ground under things darkened. `r_ssaoRadius` is how far it reaches (48 units), `r_ssaoIntensity` how dark (0.6); the RENDERER page's **AO Strength** under it sets that: Low (0.3), Medium (0.6, the default) or Strong (1)
  - **Soft particles** (`r_softParticles 1`): smoke, fire, sprites and other effects fade where they meet walls and floors instead of cutting into them with a hard line; `r_softParticlesDepth` is how far in front of a wall they start to fade (24). In fog too; not on the map's own surfaces
  - **FXAA** (`r_fxaa 1`): smooths edges over the finished picture, the edges of grass and fences too, which anti-aliasing misses
  - **SMAA** (`r_smaa 1`): smooths edges over the finished picture as FXAA does but sharper, without its blur, and far cheaper than anti-aliasing at high resolutions; in FXAA's place when both are on
  - **FSR upscaling** (`r_fsr` 1 Ultra Quality, 2 Quality, 3 Balanced, 4 Performance; then `vid_restart`): the picture is drawn at 77%, 67%, 59% or 50% of the window and scaled up by AMD's FidelityFX Super Resolution 1, edges kept sharp, for more frames a second; only the 3D view: the HUD, the console and the menus are drawn on it at the window's own size, sharp (not with MSAA, where they're scaled up with it); screenshots are the upscaled picture. Not with supersampling, which wins when both are on
  - **Water** (`r_water 1`): the map's water (by its material or for being water) ripples, bends and darkens what's under it the deeper it is, and mirrors the view along its rippled surface, more at a glancing look; water that slopes or falls (a slide, a waterfall) flows instead, what's seen through it wavering downhill with streaks of light running down it. The map's own water only, not decals or effects. `r_waterStrength` (1, 0 to 2), `r_waterRipples` the ripples' size (64 units)
  - **Wet surfaces** (`r_wetSurfaces 1`): under the map editor's rain (a rain weather box), the ground darkens as it soaks for about 20 seconds, shines, and gathers puddles that mirror the view with rings from the drops; after the rain it dries over a minute and a half. `r_wetStrength` (1, 0 to 2). The whole box gets wet, its indoor parts too
  - **Clouds** (`r_clouds`, on or off, on): the clouds an admin composed (the sky composer sets their cover; none without it), a layer over the world, drifting with the weather's wind, lit by the sun (bright edges toward it, pink at dusk), heavier and grey while it rains, lit from inside by the composer's lightning. **Cloud shadows** (`r_cloudShadows`, 0 to 1, 0.5) drift softly over the ground with them under open sky, never under a roof (the map traced from the sun), cast by the composer's sun
  - **Aerial haze** (`r_aerialHaze`, 0 to 4; `r_aerialHazeStart`, 768 units): far things fade into the sky's colour that way, less high up
  - **Sky sharpening** (`r_skySharpen`, 0 to 1): the map's skybox, often a small picture blown up, crisper
  - **The sky composer** (`/skycomposer`, or Sky Composer under the Esc menu's Tools): a window that sets the sky for everyone: **Classic** (the map's skybox) or **Composed** (a sky worked out from the hour in its place: blue by day, red and orange low at dusk, deep blue at night with twinkling stars), the hour, the clouds and lightning, and objects in the sky, each added where you look: planets (land, seas and a glow of air), gas giants (banded, ringed or not), moons (grey, cratered), a second sun, a battle station (plates, a trench, a dish), nebulae, a fleet of ships with lit engines, a rainbow (an arc rising where you look, red outside and violet in, with a fainter second bow outside it, its rings; its size the arc's, 42° as in nature; fading into the horizon and at night; its colour tints it and dims it), and a model of your choice (a ship, a construct: far out in the sky, behind the map's own things, lit by the sky's sun (dark at night), facing a heading or turning); each moved, sized, coloured and ringed with sliders, lit by the sun as it moves round them. Hold the right mouse button to look around. **Share** (RPMod admins) shows it to everyone, kept by C1B3R for who joins later; a shared sky shows in place of your own, except while the window is open. Its Sun object (else its hour's sun) is the sun for the sun shafts and real shadows; at night its Moon object takes over, wherever it's placed: a dim, cool moonlight, fainter shafts, lighter shadows and cloud shadows, cast from the moon's side
  - **Heat haze** (`r_heatHaze 1`): the air shimmers over fire, flames, explosions, thrusters and lava (effects found by their name), what's behind them wavering, more above them; `r_heatHazeStrength` how far, in pixels on a 480 high screen (3)
  - **Sharpening** (`r_sharpen`, 0 to 1): crisper detail, against the softness of FXAA or a lower `r_renderScale`
  - **Sun shafts** (`r_sunShafts 1`): beams of light from the sun through gaps, on maps whose sky has a sun; `r_sunShaftsIntensity` how bright (1)
  - **Volumetric light** (`r_volumetric 1`): sabers, blaster bolts, torches, force effects and every other dynamic light glow in the air around them, the glow gathered round the light and fading out to its radius; with `cg_saberlight`, lit sabers too. `r_volumetricIntensity` is how thick the air is (0.5; the RENDERER page's **Volumetric Strength**: Low 0.25, Medium 0.5, High 1), `r_volumetricFog` how many times more it glows on a map with fog all over (2). The 12 lights that glow most in view take part
  - **Reflections** (`r_ssr 1`): shiny floors mirror what's on screen: walls, players, sabers and lights, more at a glancing look. Which floors are shiny comes from the material the map gives each surface: marble, tiles, metal, glass, ice, plastic and water mirror, as does anything the map gives a chrome-like environment map; grass, dirt, sand, rock, carpet, wood and surfaces without a material never do. Only what's on screen can be reflected, so reflections fade toward the screen's edges. `r_ssrStrength` how strongly (0.8; the RENDERER page's **Reflection Strength**: Low 0.4, Medium 0.8, High 1.5)
  - **Real shadows** (`r_shadowMaps 1`): players, NPCs and models cast soft shadows on the map and on each other (and themselves), in place of the blob under them: the blob (`cg_shadows 1`) is turned off while they're on and back on after. `r_shadowSun 0` casts them nearly straight down, which suits indoors; `r_shadowSun 1` from the map's sun (the RENDERER page's **Shadow Direction**). `r_shadowDistance` how far from you they're drawn (768; nearer is sharper), `r_shadowStrength` how dark (0.5), `r_shadowSoftness` how soft their edges are (2). Only what's in view casts them
  - **Tone mapping**: bright light rolls off instead of clipping to white. `r_tonemap 1` (**Soft**) leaves the rest of the picture as it is; `r_tonemap 2` (**Film**, ACES) is a film-like curve that also darkens the shadows, which on dim maps looks darker all over
  - **Colour grading**: `r_exposure` (1), `r_saturation` (1), `r_contrast` (1), `r_warmth` (-1 cold to 1 warm). A map can bring its own look in `maps/<map>.grade`, lines like `saturation 0.9` or `warmth 0.3` (and `exposure`, `contrast`, `tonemap 1` or `2`), used in place of yours while it's loaded unless `r_mapGrades 0`
  - **Motion blur** (`r_motionBlur`, 0 to 1): the picture smears when the camera moves or turns, as long a smear whatever the frame rate; cuts and teleports don't blur
- Every tool works with it; the cinematic camera's depth of field and filters need `r_fbo 1`. Its depth of field blurs bright points into round discs (bokeh, `r_dofBokeh`, 0 to 1; 0 is OpenGL's look)
- On macOS it needs MoltenVK, which macOS doesn't come with

## Shared through C1B3R

Some features reach other players through C1B3R, so only those with this client, up to date, see them. C1B3R decides who may send them, and logs each one: a game linked in Discord and approved by staff (`/c1b3r link`), and for the tools (cinematics, stories, NPCs, the sky, objectives, map edits, NPC names, custom emotes) an RPMod admin, on JEDI Temple Department Head, Council or God.

- Client required: reaches other players through C1B3R
- Not required (everyone): works for anyone, with or without this client

- **Cinematic Manager**
  - Client required: **Play for everyone**, **End for everyone**, `/cinematicmanager send`, `/cinematicmanager stop all`, the Storyteller's Play cinematic step
  - Not required (everyone): making, saving and opening cinematics, recording, the preview, `/cinematicmanager play` on your own screen
- **Cinematic camera (`/cincam`)**
  - Client required: sending a shot, the bars or the HUD to others
  - Not required (everyone): playing it `local`, on your own screen
- **NPC Manager**
  - Client required: NPC talk (**Talk**, `/npcmanager talk`), talking through an NPC (`/npcmanager select`), routes walked for everyone (the Routes tab, `/npcmanager walk`)
  - Not required (everyone): spawning, managing and the other NPC commands, a route walked with `local` on your own screen
- **Storyteller**
  - Client required: the steps Say as a player, NPC talk, Walk a route, Objective, Sky look and Play cinematic; seeing players out of sight walk into a watched area
  - Not required (everyone): every other step, condition and timer
- **NPC Names**
  - Client required: an admin sharing the names; seeing them needs this client
- **Animation Manager**
  - Client required: a custom emote shared by an admin; seeing it needs this client
  - Not required (everyone): previewing animations, emote chains, a custom emote on your own screen
- **Objectives**
  - Client required: changing them for everyone with `/objective`
  - Not required (everyone): `/objective list`
- **Shader Manager**
  - Client required: **Share with all** and **Reset for all** in the Sky tab, **Shared** in the Mine tab
  - Not required (everyone): finding and remapping shaders, overlays, the sky and your player shaders on your own screen
- **Effect Manager**
  - Client required: sharing an effect's **Size**, **Shared** in the Mine tab (Effect Replacer)
  - Not required (everyone): placing, bolting, moving and removing effects, sent with RPMod's own `rpeffect`; your own effects swapped on your screen
- **Map Editor**
  - Client required: **Share** and **Unshare** (`/mapedit share`, `/mapedit unshare`)
  - Not required (everyone): editing and layouts on your own screen
