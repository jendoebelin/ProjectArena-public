# Project Arena 0.3.29

## New
- **BARE HANDS** (Quest): put the controllers down and play with your hands. In a match or a lesson, close your hand
  on the ball to grab it and open it to throw; a fist is the fist bump. Your gauntlet, knuckle guard and shield sit on
  your hand, and nobody sees a controller in a bare hand, in replays either. In the menus, the lobby and while
  watching, a bare hand points and pinches as before, and the left palm's pinch opens the menu. Where the game asks
  for A (PLAY AGAIN, READY, a lesson's START, NEXT LESSON, TRY AGAIN), a button appears in front of you: point and
  pinch it, or push your hand into it.
- **HAND SETTINGS** (SETTINGS > CONTROLLERS):
  - **IN A MATCH**: GRAB (standard), PINCH (pinch the ball to grab, let go to throw), or OFF (hands only point in the
    menus; a match asks for the controllers).
  - **HAND + CONTROLLER**: AUTO (standard) turns on once one controller has stopped for 4 seconds (a flat battery,
    or put down) while the other is still in your hand, so that hand can play bare. A controller you are using stays
    in your hand even when the headset briefly takes that hand for a bare one. Or ON, or OFF. Quest 2 (v68 or later),
    Quest Pro, Quest 3 and 3S.
  - **RELEASE**: FINGERS (standard) lets go as your fingers open; SWING lets go as your fingers start to open in a
    fast forward swing, or as the swing starts to slow.
  - **HAND TRACKING**: STANDARD, or FAST (the headset tracks your hands more often for fast moves; it can shake a
    little, needs good light, and does nothing while HAND + CONTROLLER is on).
- **POINT TO TALK**: on PUSH TO TALK, with your talk hand bare, hold one finger out (any way it points) and your mic
  opens; it also opens with the little finger out, like holding a phone. POINT ONE FINGER TO TALK shows by your hand.
- **Bare hands online**: when everyone in the match is on 0.3.29, a player on bare hands gets the hands rules,
  made for how the headset tracks a bare hand (a slightly larger reach, and throws measured from the moments the hand
  was seen). Older versions see a bare hand as a tracked hand.
- **EFFORT** (MY STATS > EFFORT): estimates from how you move of what your body did, for LAST MATCH, TODAY or ALL TIME:
  calories and active calories, time played, intensity, each arm's swing, your fastest hand, throws, your strongest
  throw, ducks, dodges and distance moved, and a body map, front and back, showing which parts worked hardest. It
  counts only while you play. Worked out on your headset from its movement and the height it reads; it never asks
  your weight. ERASE MY EFFORT clears it. MY STATS' online statistics are on its CAREER tab.
- **UNITS** (MY STATS, on both tabs; on the PC spectator, its controls' Screens): METRIC or STANDARD (MPH, feet and
  inches) for every speed, distance and height the game shows: throw speeds, the score card, EFFORT, THE GUTTER's
  sizes, the foul line's steps and HAND POSITION.
  It starts on STANDARD where your headset's (or PC's) region is the US, METRIC elsewhere.
- **The arena's new ceiling**: a halo ring over the court with a cove of soft white light under it, and a closed
  screen pod with the live board in full view on all four sides, in place of the truss, its spotlights and the cube
  screen. Each end's colour now runs through the galleries, the pit's top beams, the stands' fifth tier and the aisle
  stairs, and takes a country's colours, SIDE COLOR and The Crowd's cheers as the court's end lights do.
- **The floor's reflection of the arena** (a community contribution) is now baked into the glossy court floor: a
  sharper, steadier reflection that costs the headset less. The players' reflections are still live.

## Better
- **Taking your ball off the spawner**: your ball comes to your hand once your palm is within 20 cm of it (25 cm on
  bare hands), instead of being pulled in from up to about 55 cm in front of your hand. A ball coming back to you is
  caught as far out as ever, so slap shots work as before. With a player on an older version in the match, the old way.
- **The arena's lines hold still**: the neon, the centre marks, the new ceiling's lights, the stair edges and the
  light line round the outside of the arena are soft lines now, as wide and as bright from anywhere, so they no longer
  flicker or shimmer as you move your head. Your own pad's SHOT CLOCK ring is one soft band.
- **The energy pulses along the neon are gone**: with the new soft lines they showed as streamers running down the
  lines.
- **SMOOTH EDGES stays on**: when frames drop in a match, the game now turns BLOOM off, then FLOOR REFLECTIONS, then
  steps SMOOTH EDGES down to 2X, and never turns smoothing off.
- **Sharp menus**: FOVEATION is off while the menu, the avatar builder or the tuning page is open, so their text is
  sharp to the edges; your FOVEATION level applies everywhere else.
- **The plate gauntlets' knuckles**: the knuckle band is one smooth curve across the hand, and the knuckle and back
  plates are centred on the top of the hand and sit naturally on it. ARC CLAW's pistons stop short of the band, and
  STRIKER's flutes are broad, low ridges.
- **GRAPPLER, ARC CLAW and REGALIA**: their plasma tether shows only while that hand holds its ball, no longer
  whenever the trigger is pulled.
- **The end zones' hex lines** are smooth instead of stepped.
- **The TENNIS SKIRT** (a community contribution, rebuilt) is far lighter for the headset, with the same look and
  swing, in plain cloth like the other clothes.

## Fixed
- **The buzz as you take or catch your ball** is back on every controller: with the ball's HEAVY weight, the hum of a
  ball swung in your hand cut it short whenever your hand was moving as it took the ball (thanks to a community
  report).
- **The arena jumped round at the start**: a second or two after the game opened, the headset settles its view, and
  the arena swung round with it if you weren't facing the way you last recentred. It now holds still.
- **A bright line in the team's colour between the lips**, and in the face's other folds, on every face.
- **Specks on the masculine TENNIS SKIRT and KILT**, where the skirt's back had cracked open.
- **Under the TUXEDO**, bits of the TENNIS SKIRT and the KILT showed through the coat's hem.
- **Blinking dots** along the outside edge of the rooms (the stadium's light line).
- **AIR GUITAR**: the bot's waiting ball was drawn in its hand while its guitar was out.
- **A held ball flew off at full speed** when HAND + CONTROLLER switched over: a controller's reading that jumps is
  now held as it was.
- **The PC game's log** never started a fresh file on Windows and grew without limit; it now says how the game closed.

## Your data
- Playing with your bare hands (Quest): the headset's hand tracking is turned, on the headset, into what a controller
  would give (where your palm is, which way it faces, how closed your hand is), and only that is sent and kept, the
  same way a controller's is. Your fingers' joints are used on the headset only, to draw your hands and for POINT TO
  TALK: never stored, kept in replays or clips, or sent.
- EFFORT is worked out and kept on your headset (or PC) only, and never sent: not to our server, not in replays,
  clips, score cards or bug reports. Its numbers are estimates, not medical measurements.
- The details are in the privacy policy (docs/PRIVACY.md).

0.3.20 to 0.3.29 play together online.
