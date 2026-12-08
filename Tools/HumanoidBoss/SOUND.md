# Humanoid Boss ability audio

Assign sounds on the Humanoid Boss monster audio profile's **Tag Sounds** map. Add a row using a registered tag below, choose its sound, and set the row's layer and playback options. The abilities send these tags from the server; the audio director finds the boss profile through the ability owner. A missing row or empty sound stays silent.

| Ability moment | Gameplay tag |
|---|---|
| Melee windup voice / swing / impact | `MonsterAudio.BossHumanoid.Melee.WindupVoice` / `MonsterAudio.BossHumanoid.Melee.Swing` / `MonsterAudio.BossHumanoid.Melee.Impact` |
| Combo windup voice / swing / impact / movement | `MonsterAudio.BossHumanoid.Combo.WindupVoice` / `MonsterAudio.BossHumanoid.Combo.Swing` / `MonsterAudio.BossHumanoid.Combo.Impact` / `MonsterAudio.BossHumanoid.Combo.Move` |
| Guard start / hit / break | `MonsterAudio.BossHumanoid.Guard.Start` / `MonsterAudio.BossHumanoid.Guard.Hit` / `MonsterAudio.BossHumanoid.Guard.Break` |
| Guard jump launch / landing | `MonsterAudio.BossHumanoid.Jump.Launch` / `MonsterAudio.BossHumanoid.Jump.Land` |
| Leap windup voice / launch / landing | `MonsterAudio.BossHumanoid.Leap.WindupVoice` / `MonsterAudio.BossHumanoid.Leap.Launch` / `MonsterAudio.BossHumanoid.Leap.Land` |
| Charge windup voice / launch / stop / wall / contact | `MonsterAudio.BossHumanoid.Charge.WindupVoice` / `MonsterAudio.BossHumanoid.Charge.Launch` / `MonsterAudio.BossHumanoid.Charge.Stop` / `MonsterAudio.BossHumanoid.Charge.Wall` / `MonsterAudio.BossHumanoid.Charge.Contact` |
| Uppercut swing / impact | `MonsterAudio.BossHumanoid.Uppercut.Swing` / `MonsterAudio.BossHumanoid.Uppercut.Impact` |

`Melee.Swing` and `Uppercut.Swing` include the remaining time to their impact in Magnitude. `Leap.Land` includes the charged radius. The sound profile row controls the selected audio layer and sound settings.
