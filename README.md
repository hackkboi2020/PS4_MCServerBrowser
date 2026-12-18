# MC Server Status (PS4, OpenOrbis) v1.0

Minecraft-style multiplayer menu that shows live status (online/max, ping, MOTD) of your servers.

- Build: push to GitHub, run the **build** workflow, download the `.pkg` artifact. Or `make` with the OpenOrbis toolchain.
- Servers: edit `assets/misc/servers.txt` (`Name|host[:port]`), or put a copy at `/data/mcstatus/servers.txt` on the PS4 to change it without rebuilding.
- Controls: Up/Down select, X refresh, O cancel.
- Sounds are synthesised in code. Font: Monocraft (SIL OFL, github.com/IdreesInc/Monocraft), pre-rendered into `assets/images/font.bin`.
- `assets/images` textures were cut from Minecraft screenshots (Mojang assets). Keep the repo private.
