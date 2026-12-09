---
name: animation-handoff
description: Diagnose and tune authored animation transitions into live GASP locomotion in CharacterLab PIE, or bring another stance set or visible rig through the same review.
---

Work from the checkout that owns the running CharacterLab editor. The lead runs editor tools. Read
`docs/a10/animation-handoffs.md` there for the capture commands, animation-set interface and dagger case study.

1. Turn the player's observation into a motion to reproduce. Write down the action, gait, visible chain, contact or handoff, and what already passes. “Angles are good, too sudden into the stride” calls for testing the time the arm stays authored. Preserve the approved poses and contact cues.
2. Keep a reversible baseline. Take the real gameplay path at normal speed with the visible character. Capture the approach, each contact, montage removal and the settled destination. For jogging, repeat at another stride phase. A retarget preview is useful for isolated pose edits.
3. Identify which layer owns the failing transform at that time. Compare the live locomotion input and composed source on the same evaluated frame, then inspect the visible retarget and grip. For a drifting wrist or foot, check the movement inherited from its parents. Use the hand-relative socket gap at contact when judging attachment.
4. Make one prediction that would distinguish competing causes. State the expected change on the named bone and a nearby approved chain. If an extreme setting moves its timer while the reported motion looks identical, trace the downstream mask, retarget, grip and fade. Retire the ineffective change before trying another control.
5. Change the owning layer. Keep clip choices, contact times and moving-draw follow-through on the stance data. Keep target-specific corrections on the visible character. Use native runtime code and Unreal animation assets for playback. Use editor tools to author or measure them.
6. Repeat the baseline inputs. Report the visible difference, what the measurements actually cover, and any reach, foot-plant or cadence regression. Treat the operator's normal-speed PIE judgment as the artistic acceptance. Restore the last accepted setup if a numerical improvement makes the motion worse.

For attack contacts, combo joins and defender recoil, follow `docs/a10/melee-movesets.md`.
