# MC Server Status (PS4, OpenOrbis) v1.1

Minecraft-style multiplayer menu showing live status (online/max, ping, MOTD, player names) of your servers.

- Build: push to GitHub, run the **build** workflow, download the `.pkg` artifact. Or `make` with the OpenOrbis toolchain.
- Servers: add / edit / remove them in the app (Triangle / Square / R1). They are saved to `/data/mcstatus/servers.txt` (`Name|host[:port]`). First run uses `assets/misc/servers.txt`.
- Controls: Up/Down select, X refresh, O cancel, Triangle add, Square edit, R1 remove, Options details.
- Auto-refreshes every 45 seconds. Looks up SRV records when no port is given.
- Sounds are synthesised in code. Font: Monocraft (SIL OFL, github.com/IdreesInc/Monocraft), pre-rendered into `assets/images/font.bin`.
- `assets/images` textures were cut from Minecraft screenshots (Mojang assets). Keep the repo private.
