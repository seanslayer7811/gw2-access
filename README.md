   - **Shift+Home**: turn to the nearest objective you can act on (a character, enemy or object; a place only when there is nothing else), said with its task and how far along it is, and whether that changed since you last asked: "Turning to Orchard Spider, 12 meters, 2 o'clock. Squish spiders, 3 of 5. For ... Updated: now 3 of 5, was 2 of 5" (hearts have no counts in the game, only their percent). It becomes the scanner's pick, so Ctrl+Home walks there.
   - **Enter** on a reward panel in the world (a story chapter's "Completed! Reward ... Accept"): the panel is read when it appears, ending "Enter presses Accept", and Enter presses it. Enter goes to chat as usual whenever no such button is showing.
   - **Talking to NPCs** (F): the conversation panel is read when it opens and whenever the NPC says something new ("Farmhand Rebecca: Jeb and his wife are great to work for. 1 answer; Up and Down, Enter answers. That's nice, 2 of 2"). The NPC's name and what they say come first, then your answers; Up and Down go through them, Enter gives the answer you are on; Escape or walking away ends it ("Conversation closed"). The panel is the game's own conversation panel, known by its kind, so it is found however the conversation starts.
   - **Interact prompts**: when the game offers an action (its "Talk [F]", "Open [F]", "Entertain [F]" prompt), it is said with who or what it is for: "Farmer Diah: Talk, F", "Brown Cow: Entertain, F", "Moa Farm Gate: Open, F" (the nearest thing within 5 m that fits the action, things in front first). Said again when the action or the target changes; quiet during auto walk.
# GW2 Access

Speaks the menus of Guild Wars 2 through NVDA (the Windows voice when NVDA is not running) and makes them usable from the keyboard. It reads the game's own interface from inside the game: the text the game lays out for each part of the screen, the tree of interface frames, where each one is and whether it is shown. Nothing is guessed from pictures.

It covers character select, the windows and menus in the world (Options, Hero, Inventory, the Escape menu and the others opened from the menu bar), a scanner for the characters, objects and places around you with turning and walking to them, and the objective tracker.

## Keys

### Menus and windows

On character select, and in the world whenever a window or menu is open (and you are not typing in a text box):

- **Down / Up**, **Tab / Shift+Tab**: next or previous item (wraps). **Home / End**: first or last.
- **Enter** (or **Space** in a window): press the item. Buttons and check boxes are pressed through the game's own button message (no mouse, so nothing can be in the way); anything else is clicked where the game drew it, after scrolling it into view.
- **Shift+Enter**: on a key binding, set its second key.
- **Left / Right** on a slider: 5 percent down or up; with **Shift**, one step.
- **Page Up / Page Down**, or **Ctrl+Tab / Ctrl+Shift+Tab**: previous or next tab of the window.
- **Windows with tabs read in levels** (Hero and others): the window opens on its tabs only ("Hero, Equipment. Tabs; Enter opens one, Backspace goes back. Equipment, tab, selected, 1 of 8"). **Enter** on a tab opens it and lists only its page; when the page has categories (Hero, Equipment: Equipment, Fishing, Novelties, Jade Bot, Miniatures, Finishers, Mail Carriers) only those, and **Enter** on a category lists only what is in it. **Backspace** goes back up a level (from a category, through the game's own back button too). Locked tabs and categories say so and why ("Fishing, locked, category. This feature will unlock at level 6").
- **Hero, Equipment**: the equipment slots read their item, from the game's tooltip, name first ("Leather Vest, Defense: 22, Medium. Chest Armor, Soulbound, slot"), or the slot and "empty" ("Headgear, empty, slot"); attributes with their names ("Power: 51", "Critical Chance: 5.00%"); templates ("Template 1").
- **F2**: read everything. **F3**: say where you are again.
- **Escape** is the game's own: it closes the window, menu or list.

Each item says its label, its kind and state ("Vertical Sync, check box, not checked", "Music Volume: 75 percent, slider", "Resolution: Full Screen - 3840 x 2160, dropdown", "Build, tab", "Training, tab, locked, Required Level: 6", "Move Forward: W or Up Arrow, key binding") and "3 of 30". Moving to an item puts the mouse on it so the game shows its tooltip; an item without a name of its own waits for its tooltip and takes it as its name ("Hero [H], button").

- **Dropdowns**: Enter opens the list ("List. English, 1 of 4"), Enter picks, Escape closes; you come back to the dropdown with its new value.
- **Text boxes** (search boxes): Enter puts the cursor in it; then every key goes to the game, each typed letter is spoken ("deleted s" for Backspace), and Enter or Escape finishes.
- **Key bindings** (Options, Control Options): Enter, then press the new key; the row is read again with it.

### In the world (no window open, not typing)

- **F10**: the menu bar as a list (Game Menu, Contacts and LFG, Hero, Inventory, Mail, Guild, Wizard's Vault, Black Lion Trading Company); Enter opens one, F10 or Escape closes the list.
- **F9** (also inside windows): what to do next, from the objective tracker, quest by quest: "Help Delilah keep the farmer's fields safe, level 2, 30 percent done. Kill termites, uproot termite larvae, and feed prickly fruit to hungry moas." Counts read as "3 of 4"; finished tasks say "done".
- **Quest changes are said as they happen** (checked every 0.4 seconds): "New: Help Delilah keep the farmer's fields safe, 18 percent. Kill termites, ...", "Defeat the hounds, done", "Next: Speak with Caithe's spirit", "Fighting the Nightmare complete", a heart's progress as it rises ("40 percent", at most every 4 seconds), "Left Help Delilah keep the farmer's fields safe, 40 percent done" when you walk out of a heart. With the scanner on Quest objectives, the new count follows ("Objectives: 3"), and a picked objective that is no longer one is dropped.
- **Story Journal** (F10, Hero, then Page Down to its tab): opens with a summary: "Story Journal. Current story: My Story, 1. Following the Dream, 1325 AE. Current step: ...", then the lines of the page: the current step's panel, and the story seasons.
- **Scanner**:
  - **Ctrl+Page Up / Ctrl+Page Down**: category, with how many: "Enemies, 5".
    - The tracker's suggestions are said as suggestions: "Suggested: Help Danador manage his kennel. Renown heart the game suggests next. It starts when you get there; there is nothing to accept". A finished story chapter ("Fighting the Nightmare, Complete!") is not an objective; F9 still reads it.
    - **Quest givers**: renown hearts still to do (every heart the scouts revealed, not started or started; the one the tracker suggests says so) ("Warden Delilah, renown heart. Renown heart: Help Delilah keep the farmer's fields safe"), scouts ("Warden Arondele, scout. Scout: reveals the renown hearts of this area") and characters with a quest mark, other than the current objectives. A heart's title shows only in the tracker while you are in it, so the mod remembers it (in `%LOCALAPPDATA%\GW2 Access\hearts.txt`) and names the heart from then on; before that it is "Renown heart".
    - **Quest objectives**: everyone and everything the tracker asks for (an object or creature counts when it shares a word with the task, plurals included: "uproot termite larvae, and feed prickly fruit" brings in Larva Tail and Prickly Tree; bare kinds like "tree" or "door" alone do not), each followed by the quest it is for and how far along: "Termite Larva, 28 meters, 8 o'clock. For Help Delilah keep the farmer's fields safe, 30 percent done. Kill termites, uproot termite larvae, ...". Only quests you are on: the story step, the events you are in and the renown heart you are in; not hearts the tracker only suggests, scouts' hints, or finished and left quests. Characters it names ("Speak with Caithe's spirit" gives Caithe), enemies a task says to kill, objects it names, and the game's objective markers at places that belong to one of those quests (things on another heart's ground or with no quest you are on are left out). Which tracker titles are renown hearts and which are events, and where each one's ground is, come from the quest database (`data\questdb.txt`, made by `tools\questdb.ps1` from the official Guild Wars 2 API: every heart's outline and every event's area; `install.ps1` puts it next to the mod), so things are only listed for a heart or event when they are on its ground. A task that asks several things is split into its parts and each thing says its part first ("Wurm Mound, object. Stomping wurm mounds. For Help Diah tend her farm, 24 percent done"; "Brown Cow. Entertaining cattle. ..."; enemies on a heart's ground count for its part to defeat, "Defending the fields"), with the tracker's count when it shows one ("Defeat centaurs, 3 of 5"; hearts have no counts in the game, only their percent). A heart's part that names nothing to look for ("clean up the trading post") lists the things you can use on the heart's ground as maybe for it ("Supply Crate, object, maybe. Maybe for: clean up the trading post"; not ore, plants or places to travel). Things a task names count up to 120 m beyond a heart's outline (its tasks go along roads and rivers); enemies on the heart's ground count for its fight part, the general one ("eliminate threats along the trade route") when the task does not name them. The heart you are in is listed as its area ("Help Diah tend her farm, heart area") to walk to, and an event you are in as its event area; a quest that asks you to defeat enemies with none close enough to list yet has its place called "Kill area: ...", "Enemies to defeat are around here".
    - **Friendly** (other players are under Players; neutral creatures say "neutral") and **Enemies** (an enemy you are meant to kill says "objective" and its quest).
    - **Merchants and services**: characters with a service icon on the map: "Leigh, merchant", "Warden Arondele, scout", others "service".
    - **Players**: other players around you.
    - **Objects and items**: everything the game names that is not a character: things to pick up or use ("Larva Tail"), gathering spots ("Prickly Tree"), portals, doors. One the tracker names says "objective" and its quest.
    - **Locations**: waypoints by name ("Astorea Waypoint") and points of interest within 2 km (none inside an instance).
  - **Page Down / Page Up**: next or previous result, nearest first: "Nightmare Hound, 53 meters, 10 o'clock, 1 of 5". Directions are clock positions from where the camera faces (12 is straight ahead); "13 meters up" or "down" when it is above or below you.
  - **End**: the picked result again, with its distance and direction now.
  - **Home**: turn the camera to face it ("Facing Beqzeyi"), with the game's own mouse look.
  - **Ctrl+Home**: walk to it; Ctrl+Home again stops. It plans the best route on the map's walking map (see below), then runs it at full speed with W held, steering with the camera and keeping W down through turns; "Arrived at Lionguard" when you are there: a place within half a meter, a character or object within a meter (you cannot stand in it), and at its height (a character's feet within 1.2 m, so a floor above or below never counts; a marker's within 1.8 m). The last 3 meters are walked in short steps, only while facing the spot, so it stops on it rather than running past. Every route carries the walking map's height for each meter of it, so the walk knows how high it should be all along: beside its route but 3 m or more above or below it (fallen off a bridge, gone under it), it says "Below the way. Finding the way up" and plans again; right under or over the target (on a bridge, a balcony, in a cave under it) it goes on up or down the way the route leads, and says "Arrived below or above ..., 6 meters up; no way to its level is known" only when there is none. Where the walk was stopped is kept with its height too, so a block under a bridge does not shut the bridge.
    - **The walking maps**: made from the game's own map files in Gw2.dat by `buildmaps.ps1` (once, about half an hour; again after a game update changes maps): the terrain and the physics collision of every building, rock, tree, bridge and wall, the invisible walls, and the water, in 1 meter steps. Where a character can stand (room overhead, not too steep), which steps it can take (up no more than 0.9 m, down no more than 2.5 m), where it has to swim, and where the ground ends at a cliff. All 288 map files are built; the mod finds which one you are on by where you have stood (kept in `navmaps\ids.txt`). `install.ps1` copies them next to the mod, into `GW2 Access\navmaps` in the game folder, which is where the mod looks first; the log says which walking map it loaded, or why none could be read.
    - **The route**: the shortest safe way. It never climbs over a fence, rail or low wall (a narrow raised strip with lower ground on both sides: more than 0.3 m up onto it is not a way, though the game's map data lets it look like a step), it keeps a meter or two off buildings, fences, walls and cliff edges wherever there is room, and the walk keeps to the route's line and turns only at its corners, so it does not catch on a building's corner. It takes a bridge or a path round the water rather than swimming: going into the water counts as much as 150 m of walking and every meter swum as 5, so a bridge a few hundred meters off wins over swimming a river, and it swims only when there is no dry way near (an island). It takes a ramp rather than dropping off a ledge or walking along a cliff edge, unless the safe way is much longer; never steps off a drop deeper than 2.5 m or up anything a character cannot climb; and climbs out of water only at banks low enough. "The long way round, 140 meters" when the route goes well out of the straight line; "swimming part of the way" when it has to swim; "No way all the way there is known; going as near as it gets, 12 meters short" when the place cannot be reached on foot (on a roof, behind a locked gate), and then "As near as the ways go" where it stops.
    - **Something in the way** the map does not have (a creature, a closed door, a cart): "Going around". The way is marked shut (in `%LOCALAPPDATA%\GW2 Access\ground\`) and the route planned again round it; meanwhile it heads off at an angle to one side. Creeping (sliding along a wall, a slope too steep) counts as blocked too. Doors, gates, portcullises and hatches (and the levers or switches that work them) are opened on the way: one right ahead is opened before the walk reaches it, and one the walk is stopped at is opened then ("Gate, opening"), but only when the game's prompt is to open it: with someone nearer (the prompt says Talk) F is not pressed, and the walk steps round them and tries the door again ("Someone is by the gate. Stepping round them"); the walk waits a moment with W up while it swings open, plans the route again and goes on. One that stays shut after two tries (locked) is gone round ("Gate does not open. Going around").
    - **Without a walking map** (not built yet, or a map it cannot match), it plans over the ground the mod learns from every character in sight (where people, NPCs and monsters walk, swim and climb out of the water), kept per map in `%LOCALAPPDATA%\GW2 Access\ground\`.
    - It stops when you move yourself (W, A, S, D, Q, E, arrows, Space) or press Escape, and gives up after 45 seconds without getting closer along the route.
  - **Ctrl+End** in the water: out of it, to the nearest bank you can climb out on (from the walking map; without one, where characters have been seen climbing out, else back where you went in).
  - **Alt+Home**: how far is left: "23 meters left to Warden Delilah, 1 o'clock".
  - These take Page Up / Page Down (the game's zoom) and Home / End while no window is open.

Every other key goes to the game untouched.

## What is read

- **Character select**: "Character select", the selected character (name, level, race and profession, map completion, story step, map), then Play, Delete, Create, Log Out, Region Selection, Game Menu, Contacts, the character's panel, the character slots ("Ffdsazv, level 1", "Empty slot, create a character", "Locked slot" with the game's explanation), the window buttons (Minimize, Maximize, Close game), the slots count, Upgrade Your Account, and the account panel (Mastery, PvP and WvW ranks, achievement points, account name).
- **Character creation** (Create on character select): each step is said as it comes ("Select Gender, step 2 of 10. Female, selected"), and you land on the chosen option. Back, Next and Skip To End are buttons.
  - **Race**: Asura, Charr, Human, Norn, Sylvari, the chosen one "selected"; the race's description follows. **Gender**: Male, Female. **Profession**: the nine professions (Revenant "locked" without the expansion), with the chosen one's description.
  - **Appearance**: the wheel's parts (Body Features, Head Options, Face Details, Armor Dyes, and the features under each, named from their tooltips: Height, Physique, Fur...). Enter on one edits it: "Editing: Head Options, Hair Styles & Color". Sliders say their feature ("Height 7 of 15"; Left / Right change it); styles read "Style 3 of 9" (Enter picks it; More styles shows the next page); a color palette is one item ("Hair Color, palette"): **Left / Right** pick the previous or next color and say its name ("Color 2 of 21. Stone").
  - **Background** questions: the question, its answers (named from their tooltips), and the chosen answer with its story.
  - **Name**: the cursor is in the name box at once; letters go to it (each one said), while Up, Down, Tab, F2, F3 and Enter stay with the mod. Each rule says whether the name meets it ("This name must use a minimum of 3 characters. Not met yet."), and leaving the box says what is still not met. Enter in the box never sends it: **Next, creates the character** is the button that makes the character.
- **Deleting a character** (Delete on character select, for the selected character): "Delete character. Name to confirm, edit". The game puts the cursor in the box: type the character's name (each letter is said); Up and Down move to the warning, **Delete** and **Cancel**. Delete says "unavailable" until the name is typed exactly, then "Delete is now available". Enter in the box never confirms: the character is deleted only with Enter on Delete. Escape or Cancel closes it ("Delete character closed").
- Buttons the game has greyed out say "unavailable".
- **The game menu** (Game Menu button): "Menu. Return to Game, 1 of 6", Options, Edit Account, Support, Log Out, Exit to Desktop. Closing it says "Menu closed" and returns to where you were.
- After pressing something, text on the screen that changed because of it is read (a newly selected character's details).

## Installing

Close the game, then in PowerShell:

```
.\build.cmd
.\install.ps1
```

`install.ps1` puts `version.dll` (the mod) and `nvdaControllerClient.dll` next to `Gw2-64.exe` (it finds the Steam or standalone install). Start the game as usual; you hear "GW2 Access loaded". `.\install.ps1 -Uninstall` removes both files.

It does not conflict with ArcDPS or the Nexus loader, which load as `d3d11.dll`.

## How it works

- The game imports `version.dll`, and Windows looks in the game folder first, so the mod loads with the game. Every version.dll function is passed on to the system's copy.
- The game's interface is the "Frame" system (`Gw2\Engine\Frame` in the game's own source paths). Frames live in a table by id; each frame has a parent link, a state (0x200 = hidden), a rectangle in interface units (1365 x 768, origin bottom left) and a class handler that says what it is (button, text, menu line, character slot, pop-up).
- The two functions that lay out a frame's text are hooked, so the mod knows the exact text of every frame as the game sets it.
- A timer on the game's window thread (the interface thread) watches for screen changes, menus opening and closing, and tooltips. Keys come through a low-level keyboard hook that only takes the mod's keys, only on menu screens, only while the game is in front.

## Game updates

The addresses the mod uses belong to one build of the game (Gw2-64.exe timestamp 6af62567). Before using them the mod checks the game's code bytes there; after an update that moved them it says "GW2 Access loaded, but this game version is not supported yet" and stays out of the way (no hooks, no keys). Finding the addresses again by pattern is the next step.

## Development

- `tools\dev.ps1 "<command>"` talks to the running mod through `\\.\pipe\gw2access`. Commands run on the game's interface thread:
  - `items`: the list as the navigator reads it. `key <n>`: press a navigator key (0 next, 1 previous, 2 first, 3 last, 4 Enter, 5 read all, 6 repeat).
  - `tree`: every frame with its class handler, state, rectangle and text. `frame <id>`, `frames [max]`, `focus`.
  - `texts`: all recorded frame texts. `recent <ms>`: texts that changed in the last ms.
  - `click <id>`, `hover <id>`: click or put the mouse on a frame. `peek <addr|+offset> [hexlen]`: memory. `say <text>`.
- `tools\gwdis.py <exe> fn|at|xs|callers ...`: disassembly of Gw2-64.exe with string notes; `xs` finds the functions that use a string. `tools\pe.py`, `tools\exestrings.py`: imports, references, strings.
- Log: `%LOCALAPPDATA%\GW2 Access\game.log` is the current session; every session is also kept in `%LOCALAPPDATA%\GW2 Access\logs\<date> <time>.log` (all of them, no size limit). It holds everything, all the time:
  - everything the mod says (`SAY`); every text the game writes on the screen as it changes (`SCREEN`: chat, messages, dialogs, the tracker, numbers); every tooltip (`TOOLTIP`); the mod's list whenever it changes (`LIST`); every scanner list read (`SCAN`);
  - every key press, release and held repeat (`KEY`, "sent by the mod" for keys it presses itself while walking), mouse buttons, wheel and movement (`MOUSE`), only while the game is in front (nothing typed in other programs);
  - a `STATE` line every second: map, position, height, facing, in the water, walking and where to, the screen, the open window, the scanner;
  - each window's contents when it opens, quest changes, the walk second by second (`walk tick`), markers and hearts learned;
  - the game window closing, being switched away from, Windows shutting down, the process ending, and crashes with where they happened (`CRASH`).
  - **Ctrl+Shift+F12** marks a problem: "Marked in the log", with everything the mod knows at that moment (state, tracker, the list it is on).

## How the scanner works

- Characters come from the game's character context (`CharClient::CContext::m_characterArray`, from the per-thread context collection +0x98); each character's agent holds its position (+0x120, inches). Friend or foe is the game's own `GetAttitudeToward` (0 friendly, 1 hostile, 2 and 3 neutral).
- Objects come from the game's table of agent views (every agent the client has: characters, gadgets, attack targets), found through the AgentView function; a gadget's position is in its transform (agent +0xb0, then +0x70).
- Names are the game's own, the ones nameplates show: the agent view's name (vtable +0xa0). Things the game gives no name are left out.
- Markers come from the marker context (collection +0x1b8): per character at +0xd8, places at +0xf8. Each marker has a category (+0x64: 29 map service icon, 10 the scout's mark, 27 point of interest, 28 decoration, others quest marks) and a definition id (3530 scout; 1151, 1394, 2306 merchants). The log records each new category and definition with the character it was on.
- Quests come from the objective tracker, group by group: the header (title and level), tasks (done or not), description, and a heart's progress bar (value and maximum).
- Your position and the camera's direction come from MumbleLink (the shared memory the game fills for Mumble); the mod creates it at start so the game always fills it.

## Known gaps

- The walking maps take the physics collision in its resting state: a door or gate that opens in play counts as closed (the route goes round, or says it cannot get there), and moving platforms, carts and creatures are not on them. Jumping is not used (the walk only presses W), so gaps a character must jump are not crossed; nor are mounts, gliding, Swiftness or movement skills, so the walk runs at your normal out-of-combat speed.
- Points of interest (landmarks) are named "Point of interest"; their own names are not read yet. Waypoints have their names.
- Service icons other than scouts and merchants (trainers, bankers, crafting stations) say "service".
- Renown hearts are named only after you have been in them once (their titles are not in the client's map data the mod has found).
- Names are asked for every 2 seconds so they are ready; something that appeared less than that ago can be missing from a scan until the next one.
- Character creation, NPC conversations, vendors and the Black Lion Trading Company (a web page inside the game) are not checked yet.
- Enter on a character slot selects it (one click). Play enters the world.
- The mod moves the mouse onto the item you are on (for tooltips).
