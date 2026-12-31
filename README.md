# AvatarExtender

A mod for Beat Saber 1.40.8 on Quest that works beside the CustomAvatars mod, which has to be installed. It also needs BSML, MultiplayerCore and Lapiz, which mod installers get on their own.

## What it does

- **Hand correction** (off at first): closes the avatar's hands around the saber handles the way HighSaber's replay viewer does. It measures the hollow of the fist on the avatar's own mesh, closes the fingers unless they are closed already, and moves shoulder, elbow and wrist as a person's would for where the saber is. The hand is always at the saber: an arm that is too short gets longer. HighSaber knows a whole replay in advance and evens out movements both ways. In the game only what was before is known, so the same smoothing follows the sabers instead. On avatars with bones that are scaled differently along their axes, hands can be a little off from HighSaber's.
- **Scale avatar to my body** (off at first): makes the avatar as tall as you, its waist as large around and its arms as long as yours, so sabers don't float out of the hands of a small avatar when your arms are fully extended. The length of the arms comes from your height, from shoulder to wrist, or from your arm span. The waist gets at most 1.6 times as large and at least 0.6 times. It works with and without hand correction.
- **Calibrate arm length:** measures your arms with the controllers. Press the button, stretch both arms straight out to the sides within three seconds, and hold them there for three more. It only fills in the settings for your arms, and the avatar follows them while it is scaled to your body.
- With both off, size, hands and fingers are left to CustomAvatars as it moves them. Both need a humanoid skeleton.
- **Replays:** Replay4Vivify moves the sabers to where the player's hands were and keep the player's head in the game's `PlayerTransforms`, but the CustomAvatars mod puts the avatar at the camera. AvatarExtender moves the avatar to where the player's head was, turned as it was. Replay4Vivify's own figure for the third-person camera is hidden while a custom avatar is worn. A head that CustomAvatars hid by shrinking it, for the view from the eyes, is shown again while the camera is somewhere else.
- **Multiplayer:** every player has their own head, hands and sabers in the game, so the mod picks your own: the head the camera is at, or nearest to it, and the sabers and controllers nearest to that head. Your avatar stays where you are, and its hands stay on your sabers, not on another player's. With **Share avatars in multiplayer** on, other players who have AvatarExtender too see your avatar in your place, and you see theirs: see below.
- **Dynamic Bone:** hair, skirts and tails swing as their makers set up with Dynamic Bone. The game doesn't have Dynamic Bone's scripts, so Unity drops them when an avatar is loaded. This mod reads their settings from the avatar's file and turns the bones itself. It contains no code of Dynamic Bone: `src/physics.cpp` is written from what the settings mean.
  - Supported: damping, elasticity, stiffness, inert, friction and radius with their curves, end length and offset, gravity, force, frozen axes, exclusions, blend weight, several roots in one script, and round, bar-shaped and plane colliders.
  - Not supported: switching off at a distance, and scripts that animations change while playing.
- **Jiggle:** bones for breasts and bottoms (names with breast, bust, boob, oppai, butt or glute in them) that the maker didn't give Dynamic Bone get springy settings of their own, so they lag behind, bounce and settle.

## Which avatars

Any avatar made for CustomAvatars works: `.avatar` bundles, and `.qavatar` files, which are zips around a bundle, as the CustomAvatars mod on Quest keeps them. The avatar is found where the CustomAvatars SDK puts it in the bundle (`Assets/_CustomAvatar.prefab`), in another folder, or as the bundle's topmost `_CustomAvatar` object. Avatars without a humanoid skeleton still stand where the player was in replays, by the `Head` object that CustomAvatars moves. Bones for jiggle are also found by Japanese names (おっぱい, 乳, 尻, but not 尻尾, a tail). VRM files aren't Unity bundles and are left alone.

## Avatars in multiplayer

On a server for modded multiplayer such as BeatTogether, players who all have AvatarExtender and MultiplayerCore see each other's CustomAvatars avatars instead of the game's figures, in the lobby and while playing.

- Each one says which avatar they wear. Whoever doesn't have that file gets it sent from the player who wears it, on its own: in pieces of 1 kB, about half a megabyte a second, so an avatar of 20 MB takes about 40 seconds. Until it is there, the game's figure is shown.
- A file that came this way is kept among your avatars in `ModData/com.beatgames.beatsaber/Mods/CustomAvatars/Avatars/`, under the name it had, so it comes at once the next time and you can wear it yourself. Avatars are found by what is in them, not by their names: `hashes.txt` in that folder remembers which is which.
- Each file is checked against the SHA-256 that its player gave before it is kept. Files of more than 96 MB aren't sent.
- The other player's avatar has its eyes at their head and its hands on their sabers, closed as with hand correction. It is as tall as they made it with "Scale avatar to my body", or as its maker made it. Hair and the like swing with Dynamic Bone. It needs a humanoid skeleton: avatars without one aren't shown, and the game's figure stays.
- None of the avatar's own scripts run in the copy for another player. This mod is the only one that moves it.
- Players without AvatarExtender see the game's figures as always, and are sent nothing but a few bytes every five seconds, which their MultiplayerCore passes over.
- To stop it, turn off **Share avatars in multiplayer** (`share=off`): nothing is sent then, and everyone is shown as the game shows them.

## Settings

In the game: Settings, Mod Settings, AvatarExtender. Changes there count at once. At the bottom, the page says how tall the avatar is now, or why nothing can be done to it.

They are kept in `settings.txt` in the mod's folder (`ModData/com.beatgames.beatsaber/Mods/avatarextender/`), which is written the first time the game starts with the mod. Changes in the file count once the avatar is put on again, or the game starts again.

| Line | In the game | What it does |
|---|---|---|
| `jiggle=1` | | How much the jiggle bones bounce: 0 for not at all, up to 2 |
| `replays=on` | | In replays, the avatar where the player was and the replay's own figure hidden |
| `share=on` | Share avatars in multiplayer | Your avatar sent to other players with this mod, and theirs shown |
| `handcorrection=off` | Hand correction | Hands closed around the saber handles |
| `fit=off` | Scale avatar to my body | The avatar as large as you, by the lines below |
| `height=170` | Height | Your height without shoes, in cm |
| `waistaround=80` | Waist | All around your waist, in cm |
| `arms=height` | Arm size | Where the length of your arms comes from: `height`, `length` or `span` |
| `arm=55` | Arm length | From shoulder to wrist, in cm. Counts with `arms=length` |
| `span=170` | Arm span | From fingertip to fingertip with both arms out, in cm. Counts with `arms=span` |

`hands=` and `longer=` lines from earlier versions are ignored. A `waist=` line from 1.3.1, which was from side to side, is taken as 2.75 times that around.

## Building and testing

`build.sh` builds `AvatarExtender-b<BUILD>.qmod`, where `BUILD` is the build's number. CI gives each build its run number, so its downloads are AvatarExtender-b1, -b2 and so on.

`test/run.sh some.avatar` tests the parts that don't need the game, such as the swinging, the jiggle, the hands and the sizes. It also says what is set up in an avatar. `test/highsaber.txt` holds poses that HighSaber's own code made, which the hands have to match; `test/highsaber.mjs` writes it. `src/main.cpp` runs in a stand-in for the game (`test/game/game.hpp`) with the avatar's bones, two sabers and a mod that poses the avatar first. That isn't CustomAvatars itself, and `src/menu.cpp` can't be tested without a headset.

## License

[LGPL 3.0](LICENSE.md).
