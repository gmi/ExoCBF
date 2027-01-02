# The advanced editor

With the advanced editor you can make levels that several people play together: races with your own rules, chess, quizzes, a drawing board. Such levels are stored on the CBF server, not on the official one, and only players with ExoCBF see them.

## Turn it on

Settings > Game > **Advanced editor**. On a phone: Settings > Advanced settings.

While it is on:

- **Uploads go to the CBF server.** The Upload button of the editor works as usual. Nothing is sent to the official servers. Turn the switch off to upload a normal level.
- **The list behind "Add action" has nine more entries.** They start with "Network:".
- **The window of a script has two more rows:** "Runs on server" and "Starts on".

To play advanced levels the switch does not have to be on. They are in the level browser under **Advanced**.

## The picture of your level

Take it in the editor as usual (Level settings, change the picture). It is uploaded with the level. The owner of the server can remove pictures.

## Actions

| Action | What it does |
|---|---|
| Send message | To everyone in the room (0), to one player (their number) or to the server (-1). A message has a name, a number, a text and a position. Use what you need |
| Join room | With an empty room code: joins someone who waits in this level, or opens a room and waits. With a code: joins that room. "New private room" opens one that can only be joined with its code. "Group" keeps players apart, for example one group for each difficulty |
| Leave room | |
| Share variable | Keeps a variable of the level the same for everyone in the room. Write the variable's name. With "Only the server changes it", players can read it but not change it |
| Save variable | Keeps its value for the next time, for this player or for everyone who plays the level |
| Load variable | Gets it back. The event "Variable loaded" tells you when it is there |
| Show players | Shows the other players in your level, live |
| Ask for text | Opens a window where the player can type something |
| Remove player | Only in server scripts |

## Events

Choose an event in the row **Starts on** of a script. The script becomes a function with the values of the event as its parameters, and runs each time the event happens.

| Event | Values |
|---|---|
| Connected | My number, players, room code |
| Disconnected | Reason |
| Player joined, Player left | Player, name |
| Message received | From (-1: the server), message, number, text, position |
| Shared variable changed | Variable, player |
| Variable loaded | Variable, found, player |
| Text typed | Player, name, text. Outside a room only your own text arrives, with player 0. That way a level can ask for a room code |
| Screen size | Player, phone or tablet, width, height |

## Fit every screen

**Screen size** arrives when the level starts, and again when a window changes its size or a phone is turned. Server scripts get it for each player when they join.

- *Width* and *height* are in pixels. What matters is their ratio: a PC is often 1920 x 1080, a phone 1080 x 2400.
- *Phone or tablet* is on for Android, whatever the shape of the screen is. Use it to make buttons bigger or to leave the lower edge free, where the game has its own buttons.
- "Camera zoom" sets half the height that is visible. To show something that is W wide and H high on every screen, use the larger one of `H / 2` and `W / 2 * height / width`.

Keep one layout where you can, and only move the parts that do not fit. The chess level does that: the board is the same everywhere, and what players write stands beside it on a PC and below it on a phone.

**The pointer.** In levels with network scripts that react to clicks, the mouse is free even if "Lock cursor" is on in the settings.

## Hide the timer

Use the game's own action **Set timer enabled** with "no", for example in a script that starts with the level. Use **Set input enabled** with "no" if the player should not run and jump.

## Scripts on the server

A script with **Runs on server** never runs in the players' games. It runs once for each room, on the server. Use it for everything players must not be able to cheat with: whose turn it is, what is a legal move, who has won.

- Server scripts have their own copy of all variables. Share a variable to show it to the players.
- Players who download the level do not get the contents of server scripts.
- A function without the switch can be used on both sides.
- There is no level on the server: no player, no objects, no camera. Actions for these do nothing there.
- A script that never ends is stopped, and the players are told.

## Try it out

Press Play in the editor. You are then alone in a room with the code TEST, and the server scripts run in your own game. To play with others, upload the level.

## Limits

| | |
|---|---|
| Players in a room | 16 |
| Size of a level | 4 MB |
| Uploads | 10 a day, 100 levels in total |
| Saved data | 64 KB for each player and level. What a level saves for everyone has no limit of its own. The owner of the server can change both for a level |
| Messages | about 40 a second for each player |
| Typed text | 120 characters |

## Good to know

- Levels with network scripts have a CBF leaderboard, but its runs are marked "not checked": the server can not replay what other players did. Advanced levels without network scripts are checked like all others.
- Typed text goes through a word filter. Type `/mute NAME` to hide what someone writes, and `/report NAME` to report them.
- The other players in a room see your name, your skin and where you are. The level's server scripts also get the size of your screen.
- The owner of the server can delete levels and block players.
