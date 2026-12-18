# MC Server Status (PS4, OpenOrbis) v1.3

Minecraft-style multiplayer menu showing live status (online/max, ping, MOTD, player names) of your servers.

- Build: push to GitHub, run the **build** workflow, download the `.pkg` artifact. Or `make` with the OpenOrbis toolchain.
- Servers: add / edit / remove them in the app (Triangle / Square / R1). They are saved to `/data/mcstatus/servers.txt` (`Name|host[:port]`). First run uses `assets/misc/servers.txt`.
- Controls: Up/Down select, X refresh, O cancel, Triangle add, Square edit, R1 remove, Options details, L1 music on/off. X or O skips the splash.
- Auto-refreshes every 45 seconds. Looks up SRV records when no port is given.
- Sounds are synthesised in code. Font: Monocraft (SIL OFL, github.com/IdreesInc/Monocraft), pre-rendered into `assets/images/font.bin`.
- `assets/images` textures were cut from Minecraft screenshots (Mojang assets). Keep the repo private.
- Music: `assets/audio/music.adpcm` is IMA ADPCM (stereo, 48 kHz, 1032-byte blocks) made from your own OGG; the app streams and decodes it.
- Text: full Minecraft formatting (colours, hex colours, bold, italic, underline, strikethrough, obfuscated), Unicode (Latin, Greek, Cyrillic, symbols) and scrolling for long MOTDs.
- Icons: the server's own icon is shown (PNG or JPEG, transparency supported). To override one, put `<Server Name>.png` / `.jpg` in `/data/mcstatus/icons/` on the PS4 (characters other than letters, digits, - and _ become `_`).
- Third-party: `third_party/stb_image.h` (public domain, nothings/stb) decodes PNG/JPEG.
