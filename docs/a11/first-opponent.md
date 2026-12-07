# Greybox melee practice opponent

The armed mannequin in `L_Greybox` stands still for hit and recovery practice. The placed actor has **Engage Players** off and **Prevent Defeat** on. Draw with **Q**, lock on with **F**, and try a single light and the three-light combo from the front, flank and rear. Check the initial reaction, slide direction and final facing. Hold a lateral direction through a single light to check the player’s return to strafe.

Open `/Game/AME/Enemy/BP_A11MeleeOpponent` to edit the directional hit reactions, response-specific overrides and **Light Combo**. Each enemy combo step has its own animation, contact and outgoing join. To exercise the enemy attack path, enable **Engage Players** on a test instance. The placed greybox actor and the Blueprint class defaults can be configured independently.

The opponent uses the installed WMAnimation pack, the project StateTree at `/Game/AME/Enemy/ST_A11MeleeOpponent`, and the shared melee response data. The placed actor lives in `/Game/__ExternalActors__/AME/Test/L_Greybox/2/NV/IWBJ5Y030XKO35QGCO1ZGC`. See [melee movesets](../a10/melee-movesets.md) for the contact and recoil settings.
