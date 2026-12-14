# Project Arena 0.3.31

## New
- **THE EFFORT CARD**: after you pick a room, SIMPLE SETUP is one card. Three pictures switch KNUCKLE GUARDS or NO
  KNUCKLE GUARDS, SHIELDS or NO SHIELDS, and a TIMER or ROUNDS. Under them, **EFFORT** sets the ball's feel in one
  press:
  - **LESSER**: the standard as it was up to 0.3.29 (the walls take more of the ball's speed);
  - **STANDARD**: the new standard: LIVELY WALLS with WALL GRIP, BANK ASSIST and CURVE ASSIST, NATURAL THROWS and
    PUNCH returns, AIM ASSIST LOW and BALL GROWTH QUARTER;
  - **HARDER**: FIRM THROWS, MAX EFFORT punches, CLASSIC walls with CURVE ASSIST, FAST STRIKES, less ball growth and
    AIM ASSIST LOW.

  A level never changes the knuckle guards, the shields or the timer, and every option can still be changed in
  CUSTOM SETTINGS. **ALL STANDARD** puts every option back as the rules have it (in the SQUARE and the DIAMOND:
  knuckle guards, shields and a 3 minute timer; FOUR CORNERS keeps its teams). MY SAVES and OTHER ROOM are on the
  card too.
- **A new STANDARD**: the side walls take less of the ball's speed and send it off spinning (LIVELY WALLS with WALL
  GRIP); a bank's last leg is nudged toward the other player and a curved throw bends more their way (BANK ASSIST,
  CURVE ASSIST); a light throw goes slow (NATURAL THROWS) and your punch sets a punched ball's speed (PUNCH returns);
  with less aim assist (LOW, 1.5 degrees), and a ball that grows a quarter as much with each strike. If your match
  settings were the standard ones, they move to the new STANDARD once when you update; settings you changed yourself,
  and MY SAVES, stay as they are. TRAINING's lessons keep the rules they were made on, so the leaderboards stay fair
  (MY OPTIONS lessons play your own settings).
- **APPLY NOW & START NEW MATCH** (hosting): CHANGE ROOM opens the card. **APPLY TO NEXT MATCH** lets this match
  play on and starts the next on the new rules; **APPLY NOW & START NEW MATCH** ends this one with no result, counted
  for nobody, and starts a new match on the new rules. The other players are told THE HOST CHANGED THE RULES.
- **SEND MY SETTINGS**: in a room, send one of your MY SAVES (MY SAVES > SEND), or the settings as they are, to
  someone in the room; as a guest, SEND MY SETTINGS is on the room page. Their game asks them first: SAVE AS 1, 2 or
  3, or NO THANKS. Both players need 0.3.30 or later.
- **VOICE CHAT, the first time**: the first time you are in a room with someone on PUSH TO TALK, a panel shows how to
  talk, naming TALK's button, and that button glows gold on your controller. It goes once you talk, or press NO
  THANKS. On bare hands it says POINT ONE FINGER.
- **Statistics by effort**: online statistics are kept for LESSER, STANDARD and HARDER as well. Your standard matches
  so far were played at LESSER's settings, so they count as LESSER's; STANDARD's start with 0.3.31. A match with a
  player on an older version counts by the rules it really played.
- **EFFORT by level**: MY STATS > EFFORT > BY LEVEL shows your all-time effort at each level. Effort from before
  0.3.31 stays in ALL TIME.
- **Two options to try, off to start**:
  - **BUZZ BY BALL SIZE** (SETTINGS > CONTROLLERS): the grab, catch and throw buzz grow stronger and longer as your
    ball grows, with a softer settle after a grab or catch.
  - **BALL SOUND BY SIZE** (SETTINGS > VOICE AND MUTES): a growing ball sounds deeper, softer at the top and with more
    of the arena's echo, and swells as it grows; WEIGHT: HEAVY makes it deeper still.

## Better
- **Steadier frames, the same look**: the arena now takes far less work for the headset to draw. Its surfaces use
  lighter shaders, the court floor is drawn in one pass, and the live board and the teams' colour accents take a
  handful of draws instead of dozens.
- **SMOOTH EDGES after the headset's menu**: opening the headset's own menu in a match, or putting the controllers
  down, no longer makes the game step SMOOTH EDGES down to 2X for the rest of the match.
- **A hand the headset loses** now hangs at the player's side with its glove on, instead of a stiff arm held out with
  an empty sleeve. It stays where it was last seen for a moment, then eases down; a hand holding the ball stays with
  the ball.
- **Gauntlet cuffs follow the wrist**: when a wrist bends, the gauntlet's cuff turns with the forearm instead of
  swinging off it.
- **Changing courts**: your hands no longer pause at the old court for a moment after the move.
- **HOPLITE PTERUGES**: the HOPLITE set's leather strips (LOWER BODY) now go by their name; they were the HOPLITE
  SKIRT. Looks you saved keep them.

## Fixed
- **The practice bots and WALL GRIP**: with WALL GRIP on, a bot could step into its own ball coming home off the far
  wall while it blocked yours, or fail to get out of its way. It keeps track of both balls now.
- **FASTEST HAND and STRONGEST THROW** (MY STATS > EFFORT) could count a jump in the headset's tracking (about 20 m/s,
  45 mph) as your hand. Only a speed your hand really held counts now. The records from before are cleared once; the
  other totals are kept.

## Your data
- SEND MY SETTINGS sends only on your press: the match settings you chose, through the room's host to the other
  players in your room (never to spectators). Nothing is kept unless they save them; the community server only passes
  them on.
- Online statistics are now also kept by effort level (LESSER, STANDARD, HARDER).
- EFFORT, by level too, stays on your headset (or PC) and is never sent.
- A bug report you send now includes your GRAPHICS settings, to help find drawing problems.
- The details are in the privacy policy (docs/PRIVACY.md).

0.3.20 to 0.3.31 play together online.
