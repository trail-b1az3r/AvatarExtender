# Changes

The section of a version becomes the text of its release.

## Unreleased

### Fixed
- **Multiplayer:** the avatar could jump to another player's head, and with hand correction its hands could go to another player's sabers, because the mod took the first player and the last sabers it found. It now takes your own: the head the camera is at, and the sabers and controllers nearest to it. They are looked for again twice a second, as players join and leave.

## 1.3.3

- For Beat Saber 1.47.0. Use 1.3.2 on 1.40.8. It needs CustomAvatars for 1.47.0.
- This version hasn't been tried in a headset yet.

## 1.3.2

### New
- **Calibrate arm length:** turn on "Scale avatar to my body" in Settings → Mod Settings → AvatarExtender and press the button. Stretch both arms straight out to the sides within three seconds and hold them there for three more. The result is an estimate, and you can change it by hand.
- **Waist** is now measured all the way around instead of side to side. A waist saved in 1.3.1 is converted with a rough estimate, so check it.
- The settings page says how tall the avatar is now, or why it can't be changed.

### Fixed
- Scaling and hand correction did nothing when the game's copy of an avatar wasn't marked as a humanoid.
- Avatars with extra bones between shoulder and wrist didn't get the arm length you entered.

### Good to know
- This version hasn't been confirmed in a headset yet. If something looks wrong, turn off "Hand correction" and "Scale avatar to my body", and CustomAvatars handles size and hands again.
- The waist gets at most 1.6 times as large as the avatar's own.

## 1.3.1

### New
Both options are off at first. Turn them on in Settings → Mod Settings → AvatarExtender.

- **Hand correction:** closes the avatar's hands around the saber handles the way HighSaber's replay viewer does. The arms follow, and the hand stays on the saber.
- **Scale avatar to my body:** fits the avatar to your height, waist width and arms, so sabers don't float out of a small avatar's hands when your arms are fully extended. Arm size can come from your height, your arm length or your arm span.

### Good to know
- These two options haven't been tried in a headset yet. If something looks wrong, turning both off leaves size and hands to CustomAvatars again.
- The mod now needs BSML, which mod managers should install with it.
- Both options need an avatar with a humanoid skeleton. The waist gets at most 1.6 times as wide as the avatar's own.
