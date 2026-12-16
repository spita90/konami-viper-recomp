# Konami Viper: static recompilation

Goal: native executables for macOS, Windows and Linux (x86-64 and arm64) that run Konami Viper
games without emulating the CPU. The PowerPC code is translated to C at build time. The board
hardware (Voodoo3, EPIC, CF, audio, I/O) is reimplemented by a runtime shared by every game.

The reference game is Thrill Drive 2 **ver EBB**: most of this document was reverse engineered
on it. Other games and versions run on the same board with the same BIOS and have profiles in
`games/`:
- **Other Thrill Drive 2 versions:** `thrild2j` (ver JAA) and `thrild2a` (ver AAA) share the
  CF card `a41a02`; both boot and race (see section 6). Ver EAA (`thrild2c`) is not supported:
  MAME marks its only CF dump bad.
- **GTI Club 2**, also known as *GTI Club: Corso Italiano* and *Driving Party: Racing in
  Italy*: MAME sets `gticlub2` (ver JAB) and `gticlub2ea` (ver EAA). Both boot and race (see
  section 6).

## 1. Input assets (verified against MAME)

The repository contains none of these files and nothing derived from them. `roms/` (except its
README and placeholders), `work/`, `generated/`, `build/`, the executables and the
`*_nvram.bin` files are all in `.gitignore`. Users put their files in `roms/<MAME set>/`, as
described in the [README](../README.md). The full SHA1s are listed in the
[guide](GUIDE.md#required-files-and-their-sha1).

| File | Role | Notes |
|---|---|---|
| `roms/thrild2/a41b02.chd` | 32 MB CF card | SHA1 `0426f4bb…9aa3` = MAME `thrild2` (ver EBB) |
| `roms/kviper/941b01.u25` | BIOS (29F002, 256 KB) | mapped at `0xFFF00000`; shared by every game |
| `roms/kviper/ds2430.u3` | DS2430A 1-Wire (40 B) | generic dump (same SHA1 in `kviper`, `thrild2`, `gticlub2`); TD2 is not protected |
| `roms/thrild2/a41ebb_nvram.u39` | M48T58 timekeeper (8 KB) | identical in every copy checked |

### Game profiles (`games/<id>/game.json`)

Everything game-specific lives in one JSON file per MAME set.
- **Inheritance:** `"inherits": "<id>"` deep-merges the profile over another one. Objects
  merge key by key, anything else replaces the inherited value, and `null` removes it. The TD2
  versions inherit `thrild2`, and `gticlub2ea` inherits `gticlub2`.

The profile fields:
- **Metadata:** title, other names, version, year and status.
- **`files`:** name, `roms/` subfolder and SHA1 of each required file.
  - `tools/game.py check` verifies them; for a CHD it compares the internal SHA1 (the one
    `chdman info` shows), read by `tools/chdextract.c` on libchdr.
  - `dir` can be a list of subfolders, for a card shared by two sets.
  - `optional: true` marks a file with no known dump. A missing NVRAM starts empty, as the
    erased region does in MAME.
  - `tools/game.py roms-readme` writes a `README.txt` into each `roms/` subfolder, listing the
    files expected there.
- **`modules`:** the `prog.zin` files to recompile, with symbol prefix and header layout
  (`app`/`lib`). The load address comes from the game file's directory, so a module needs a
  `base` entry only if the directory's address has to be overridden.
- **`hints`:** extra entry points and `local_indirect` dispatchers per module (section 4).
- **`kernel`:** the resident kernel's `entry` (where the BIOS jumps, default `0x10`) and the
  offset of its `header` (default `0x14`): base, text end, data start, data offset, data length,
  bss length, TOC. Only Xtrial Racing needs it (below).
- **`inputs`:** `defaults` (IN0–IN7, including DIP switches), `analog_rest` (AN0–AN3 at rest)
  and `handbrake`.
- **`calibration`:** the scripted first-run calibration (`RT_INPUT` syntax) and its length in
  emulated seconds, or `null`. `nvram_set` (`{"0xADDR": "0xVALUE"}`) lists NVRAM bytes written
  after it, for settings TEST MODE cannot change (TD2 JAA's currency; English instead of Japanese
  in TD2 JAA and Xtrial JAB, both modes) or defaults of the port
  (GTI Club 2's promotion mode, TD2 EBB's and AAA's and Xtrial's attract sound); the option block
  checksum is then fixed. A value can also be `["0xVALUE", "0xMASK"]`, which writes only the
  mask's bits: Xtrial's attract sound shares its byte with the music volume. In the generated
  config, a mask of 0 (a config made before masks existed) means the whole byte.
- **`nvram_options`:** the TEST MODE option block of the NVRAM, `start` and `checksum` (section
  5a), used by `calibration.nvram_set` and by the enhanced mode.
- **`enhanced`:** data for the enhanced mode (section 5a), or `null` where it is not
  available (every current profile has it):
  - `free_play`: the TEST MODE FREE PLAY option in the NVRAM (`addr`, `mask`), set at every
    boot of the enhanced mode;
  - `cabinet`: the deluxe cabinet, declared at every boot of the enhanced mode (section 5a):
    the NVRAM `header` block (`start`, `checksum`), the bytes of its `motor` and `handbrake`
    flags, and the `handbrake_calibration` bytes written where the handbrake flag was 0;
  - `blank_strings`: game strings to empty in RAM (`addr`, `text`);
  - `hooks`: `{module: {"0xADDR": name}}`. The recompiler inserts `rt_hook(c, addr)` before the
    instruction at each address; `GAME_ENH_HOOK_<NAME>` gives the runtime the address of a name
    used once, `GAME_ENH_HAS_HOOK_<NAME>` says the game has that hook at all (Code One Dispatch
    has two `attract` hooks, so no `GAME_ENH_HOOK_ATTRACT`: `enh_turbo` tests the latter);
  - `menu_grace_frames`: how long the menu stays up without the attract hook (300 by default);
  - `font`: the game font for the menus. `file` is in `work/<id>/fs/`. `pages` lists the offsets
    of A8 textures in that file (`width` × `page_height`), stacked vertically into one atlas.
    `sizes.large|medium|small` each give a `cell` grid, a `scale` and `rows` as
    `[y, characters]`, where a space marks an unused cell; `flip: true` for textures stored
    bottom row first (Xtrial Racing's), turned upright once when the font is loaded;
  - `menu_side`: `right` puts the attract menu at the lower right instead of the lower left
    (Xtrial: the demo's timer is on the left), `upper_left` or `upper_right` at the top (Jurassic
    Park III: its attract's legal notice, title logo and ESCAPE tutorial have their text at the
    bottom);
  - `name_entry`: the rankings' name entry (section 5a). `chars` are the characters of the
    game's wheel from index 0, followed by DEL and END; `index_reg` is the register holding the
    wheel index at the `name_index` hook, `index_field` (optional) a 16-bit copy of it at
    `offset` from register `reg`, and `confirm_reg` the result of the confirmation check at the
    `name_confirm` hook; `steer` (Code One Dispatch, issue #39): a steering wheel's axis steps the
    characters too, turned past a quarter one step and then one every 150 ms while held (the
    steering the game gets stays centred during the entry, as for the other games);
  - `text_fixes`: typos in the game's text textures, fixed in VRAM (section 5a). Each fix
    names a band of rows `y` of an A8 texture at `addr` (`stride` bytes per row), the CRC-32
    of the original band, the `spans` of its own columns that rebuild it (`[x0, x1]`, or
    `{"rot180": [x0, x1, y0, y1]}` for a rectangle turned upside down) and optionally `fit`,
    the columns the game draws (a wider line is squeezed into them);
  - `wheel_select`: the screens that take a choice from the wheel position (section 5a), keyed
    by the name of the hook that runs on each (`course_select`, `transmission_select`).
    `positions` are wheel positions (-1 full left … 1 full right), one inside each choice's
    steering zone, from left to right.

- `network` (top level): link play (section 5e).
  - `id_addr`: the NVRAM byte of the TEST MODE NETWORK ID (bits 6–7, ID − 1): `0x9C` in GTI
    Club 2, `0xA0` in Thrill Drive 2. It is set at every boot, in both modes, to 1 (a single
    cabinet) or to `--net-id`, only when the option block's checksum is valid (it is then
    recomputed). The GTI Club 2 JAB and Thrill Drive 2 EBB dumps come from cabinet 2 of a
    linked set, so the race HUD said PLAYER 2 (and GTI Club 2's rank list 2P).
  - `hot`: the game's own live NETWORK ID change: `set_id`, the routine that TEST MODE calls
    (argument ID − 1), and `options_ram`, the address of the game's RAM copy of the NVRAM
    option block (RAM = `options_ram` + NVRAM offset). The hook `net_set_id` (in
    `enhanced.hooks`) sits at the entry of the per-frame packet send.
  - `ghost`: what to do with a node whose packets stopped: `keep` (a frozen ghost until the
    attract mode) or not, the flags word and its mode / substate fields, the bits that make a
    ghost leave the race the way the game allows (`race_over`, `solo`), and `error_mode`, the
    mode of a game stopped on NETWORK ERROR.

`recomp.py` turns the profile into `generated/<id>/game_config.h` (`GAME_*` macros). The runtime
is compiled once per game against it; there is no runtime game switch. The other TD2 versions
inherit TD2's module list, hints and enhanced mode. The differences MAME documents (K-type 8-bit wheel
centred at 0x80, handbrake on AN3, DIP SW:3 on for EAA) are already in the profiles.

What GTI Club 2 turned out to need:
- **Shared modules:** JAB and EAA have identical kernel, `gl`, `grphinit` and `sound`; `game`
  and `fpga` differ.
- **`gl` hints:** the same hand-written command-list dispatcher as TD2, moved: entry `0x210A8`,
  slots from `0x20720`, continuation `0x21080` (section 4). TD2's hints do not apply. The hints
  are in `gticlub2`, and `gticlub2ea` inherits them.
- **Inputs:** the game reads the same ADC channels as TD2 (`0x10`/`0x14` steering,
  `0x15`/`0x16`/`0x17` accelerator, brake, handbrake), so the differential model in section 5
  applies unchanged; MAME's 8-bit "K-type" description is not needed.
- **Calibration:** the TEST MODE menu and the CALIBRATION flow are the same as TD2, so the
  profile reuses TD2's script.
- **Handbrake:** the game knows which controls the cabinet has from a table of 7 cabinet
  configurations at `0xBADDC` (7 bytes each: type, steering, accelerator, brake, handbrake, …).
  The entry is chosen by the version code at the start of the NVRAM (`GK941 EAA`, `GK941 EBA`,
  `GM941 JAA`, `GE941 JAA`, `GM941 AAA`, `GE941 AAA`, `GK941 UAA`), and the flags are copied to
  NVRAM `0x74` and to RAM `0x7F6341`. Only the two `GE941` entries have a handbrake. The EAA
  NVRAM is `GK941 EAA`, so this version has no handbrake: no HAND BRAKE item in CALIBRATION or
  I/O CHECK, the same as in MAME. The game still polls ADC channel `0x17`. The JAB NVRAM is
  `GE941 JAB` (flags `01 01 01 01 01`): handbrake present, and type byte 1 = MOTOR TYPE
  K-TYPE (0 = NOT INSTALLED).
- **K-type force-feedback motor** (JAB): see the motor entry in section 5. With the motor
  declared, the steering calibration becomes centre / left / right followed by a motor test
  ("DO NOT TOUCH THE STEERING WHEEL WHEN THE MACHINE IS BEING INITIALIZED", about 50 s).
- **JAB calibration script:** TD2's script, with every step after the steering centre moved
  50 s later (the motor test), plus HAND BRAKE (rest, pulled fully, released) before SAVE AND
  EXIT. Timing note: the Voodoo produces about 57.5 frames per emulated second, so frame
  numbers from `--frames` are not seconds × 60.

What Xtrial Racing (ver JAB) needs (playable in both modes, played by hand; no frames in between):
- **Everything in the RAM mirror:** the kernel and the modules are linked at `0x01000000` and up
  (16 MB of RAM mirrored there), not at 0. The kernel's header is at `0x1010`, its entry at
  `0x2000`; it starts with the MMU off, maps the RAM with BATs and identity TLB entries
  (`tlbld`), turns translation on and calls `0x0100A060`. The runtime ignores translation (an
  identity mapping), so the profile's `kernel` field and one fallback are enough: `rt_lookup`
  tries the other RAM alias on a miss (the entry and the exception vectors are taken at their low
  addresses).
- **`gl`:** Thrill Drive 2's command-list dispatcher at `+0x01000000` (entry `0x010211C8`, slots
  from `0x01020760`, continuation `0x010211A0`).
- **Compiler:** the game code uses `lswi` (load string immediate) inside functions with switch
  tables; the slicer now counts only the registers it writes (rD up to NB/4 registers), which
  resolves the last jump table (`0x0105C3F0`). TD2 and GTI2's generated code is unchanged.
- **Names:** 112 of the 138 files have no known name yet (`_unk/`); 18 came from the game's
  strings.
- **Idle:** the kernel's idle task is a `b .` (about 75% of the CPU in the attract mode, found
  with `RT_PROFILE`); the recompiler spends the rest of the slice at once there (section 5b,
  idle loop skipping). Thrill Drive 2's and GTI Club 2's polling loop is not in this game.
- **NVRAM:** the header block (`0x10`-`0x80`, `GEB4X-JA`, cabinet flags at `0x74` as in GTI
  Club 2 JAB: K-type motor, handbrake) and the TEST MODE option block (`0x88` to the checksum
  word `0x128`, Thrill Drive 2's layout). The map of each item is in the profile's
  `nvram_options` note. The dump is NETWORK ID 2 (the game said P2): set to 1 at boot.
  LANGUAGE DISPLAY (`0x88` bits 6-7) has ENGLISH and ITALIAN, but ver JAB's TEST MODE does not
  change it; written into the NVRAM, ENGLISH works (attract texts, INSERT COIN(S)).
- **Calibration:** the TEST MODE flow of GTI Club 2 JAB (steering centre / left / right, the
  K-type motor test, accelerator, brake, handbrake), scripted in the profile (141 s).
- **Enhanced mode:** the attract hook is the free-play branch of the credit display
  (`0x10B4680`, Thrill Drive 2's code); FREE PLAY (`0x10CA508`) and PRESS START (`0x10D3610`)
  are blanked (the blanking masks the RAM mirror). The menus use the race HUD's A8 font
  (`_unk/97092ff9.bin` at `0x380B0`, VRAM `0x84000`: ASCII on a 16x32 grid, stored bottom row
  first), found with `RT_VOODOO_TEXLOG`/`RT_VOODOO_VRAMDUMP` and a contact sheet of every texture
  used. The `gl` hooks (projection, viewport) are Thrill Drive 2's, found by
  matching the code around each hook, and the gl state is at the same low addresses. The game has
  ENGLISH and ITALIAN: the first-run calibration sets English (`calibration.nvram_set`, both modes,
  as Thrill Drive 2 JAA), OPTIONS > GAME switches (JAPANESE too). It also sets SOUND IN ATTRACT
  MODE to ALWAYS (`0x98` bits 5-6 = 0; the dump has ONE IN FOUR), keeping the music volume in the
  same byte (checked with `--calibrate`: `0x98` 0xB2 → 0x92). Checked headless: menu, OPTIONS pages, START GAME, pause, MAIN MENU (TEST MODE item
  12), 16:9 at 2X.
- **Repeatable runs:** the attract mode's choices depend on the RTC (the host's clock); with
  `RT_RTC_TIME=<Unix seconds>` two runs give the same frames.

What Code One Dispatch (Ver 1.21 UAD, `code1d`; Ver 1.16 UAB, `code1db`) needs (playable in both
modes, played by hand: missions, the wheel, the enhanced menus, widescreen in a window, frames in
between):
- **Layout:** Thrill Drive 2's (kernel at 0, the same modules and load addresses); ver UAB
  inherits ver UAD's profile and has its own files, among them the game's own DS2430 (MAME:
  BAD_DUMP), so only the BIOS comes from `kviper/`.
- **IN2 0x46** (MAME's ports): DIP SW:4 On (bit 0 clear; off, the game stays on a blue screen),
  SW:2 calibrate the controls on boot, SW:1 memory card check off, bit 6 set.
- **`gl`:** Thrill Drive 2's command-list dispatcher at other addresses (entry `0x210A8`,
  32-byte handlers from `0x20720`, continuation `0x21080`); without the hint the first command
  missed (`0x20EE0`).
- **Game:** a computed jump (`0x77BA0` in UAD, `0x77864` in UAB) into nine 32-byte blocks the
  jump-table slicer does not resolve (the table's base and the index come from two objects);
  the attract's first demo stopped there. The index is the current stage (byte `+0x58` of the
  object at `0x284(r2)`), and the ninth block (`0x77D38`, UAB `0x779FC`) serves only stage 8,
  the SPECIAL (the secret shuttle mission, the ninth stage of every route of
  `0x13F738`): the hint's `slots` end is exclusive, so it is `lo + 9 * 32`.
- **DEVICE CHECK at every boot** (profile `inputs.motor_check`, hw.c): the game ramps the K-type
  motor's torque every 0.5 s left to the end stop, right to the end stop, back towards the
  centre, and switches it off (about 4.5-24.5 s); a wheel that does not move ends in DEVICE
  ERROR / STEERING WHEEL, with SW:2 on or off. Until the motor is first switched off after
  running, the runtime turns the virtual wheel with it (as `RT_FFB_WHEEL`, section 5) and does
  not pass the motor to the player's wheel; then the steering goes back where it was. The check
  takes the steering's ends at the frontend's range (±200) and the pedals' rest, so there is no
  TEST MODE calibration of the controls. TEST MODE's own motor test (ACTIVE STEERING WHEEL TEST)
  is not covered. The cabinet's ACTION button is IN4 bit 0 (SHIFT UP's bit in the other games).
  While the check runs (`hw_boot_check_active`, at most a minute of game time) `enh_turbo` is
  true in both modes: the boot runs unpaced and muted, and the classic mode shows black (the
  enhanced mode's LOADING needs the game's font), so the game opens on its attract mode after
  about 3 s, as the others do.
- **NVRAM options:** the TEST MODE option block runs from `0xDC` to the checksum word `0x12E`,
  and the game keeps a copy of it at `+0x1000` (profile `nvram_options.copy`:
  `hw_nvram_options_fix` writes the block there too). SOUND OPTIONS are all in `0x110`; the
  port's defaults (volume 18, attract sound ALL THE TIME, the sirens and the BGM on) are `0x91`,
  the byte TEST MODE saved (UAD's dump has `0x0C`, UAB's `0x34`). The GAME OPTIONS stay the
  dumps' (UAB's has no VIOLENT MODE and its GAME CONTINUE PERIOD 21 and COURSE RECORD SAVING ON
  are not the factory's).
- **First run:** a profile `calibration` may have no script, only `nvram_set`: the starting NVRAM
  is copied and written (`run_first_time_calibration`), with no TEST MODE pass (UAD). UAB's
  dump has no book-keeping clock, so its boot stopped at PLEASE SET THE TIME FOR THE BOOK
  KEEPING: its script sets it (TEST, BOOK KEEPING, CLOCK SETUP, SAVE AND EXIT, GAME MODE, 50 s).
- **Enhanced mode:** the attract hook is the return of the credit display's message with PRESS
  START BUTTON (`0x5E180`, UAB `0x5DE3C`; the string block at TOC+`0x30C`, FREE PLAY first),
  taken in free play (the credits are -1 there), so only while no game is in progress, and the
  join after the free-play branch of the corner credit display (`0x5E468`, UAB `0x5E1CC`): the
  rankings show no message, only the corner, and the menu went away there; FREE
  PLAY (`0x118` bit 7) at every boot; FREE PLAY and PRESS START BUTTON blanked (UAD `0xAEBF8`,
  `0xAEC68`; UAB `0xAE7D8`, `0xAE848`). gl hooks: Thrill Drive 2's library at other addresses
  (matched by the code around each of its hooks), the viewport at `0x2940`, the projection slot
  at `0x3452`; interp's list and FIFO words are at Thrill Drive 2's addresses. MAIN MENU from the
  pause goes through TEST MODE (GAME MODE is item 11; ACTION is IN4 bit 0, as SHIFT UP there):
  leaving TEST MODE the game does not run the DEVICE CHECK again. The warning and KONAMI screens
  of the attract loop run about 7.2 s without the attract hook: `menu_grace_frames` 540. SCENE
  SELECT (`0x88958`, UAB `0x88644`) is a wheel select: the scene is trunc(steering × 0.99 × 9),
  the steering 0..1 from `0x4531c(0)`: 0.5 + ADC / 320, full at ±160 of the port's ±200
  (measured), so the positions are the zones' centres on that scale (on ±200 the outer ones fell
  on the next zone's edge, and a key stepped two scenes); up to 16 positions per screen now, 8
  before; hook `scene_select` at the wheel read's return (`0x88988`, UAB `0x88674`). OPTIONS: CODE ONE and NORMAL
  MODE difficulty, VIOLENCE (UAD), SPEEDOMETER, and the sound options, each found by changing it
  in TEST MODE and saving (the map is in the profile's `game_options_note`; UAB has no VIOLENT
  MODE and its SPEED METER is bit 5). Name entry on the keyboard: `0x9D940` takes the
  character from the steering into r30, written to the state's `+0x25` after `0x9DA14`
  (name_index, UAB `0x9D678`); r31 at `0x9D798` is the confirmation (name_confirm, UAB
  `0x9D3FC`: a button, or the accelerator pressed after a release); the wheel is
  `A`-`Z`, `0`-`9`, `.`, `-`, then `<` DEL and `>` END (no space). Not checked headless (a ranking
  is hard to reach by script). No link play yet, so the main menu has no MULTIPLAYER
  (shown only where the profile has `network.hot`; Xtrial loses it too).
- **Menu font from the VRAM** (profile `font.vram`, `font_from_vram`): the game's font is an AI44
  texture (alpha in the high nibble) at `0xC900`, 256×128, cells of 24×24, found with
  `RT_VOODOO_TEXLOG` and `RT_VOODOO_VRAMDUMP` in the attract mode; it is in no file the port can
  read as it is, so it is copied from the VRAM (the alpha nibble × 17 as A8) once the texture's
  CRC-32 matches, checked every 16 frames until then (the menu appears with the attract mode,
  after the boot, when it is long loaded).

What Jurassic Park III (ver EBC `jpark3`, ver UBC `jpark3u`) needs (playable in both modes,
played by hand with the mouse; checked headless: boot, attract, coins, a stage with shots and
reloads, TEST MODE, GUN CHECK, the first-run calibration of both versions, the enhanced menus,
OPTIONS, START GAME and MAIN MENU from the pause; the touch controls are not tried on a phone yet):
- **Layout:** Xtrial Racing's modules at the low addresses (game `0x38040`, fpga `0x40000`, gl
  `0x20000`, sound `0x940000`); the kernel at 0 with Thrill Drive 2's header. The `gl`
  dispatcher is Thrill Drive 2's at the same address (`0x211C8`). IN2 `0x4F` (MAME's defaults).
  Ver UBC (`jpark3u`) inherits the profile and has its own NVRAM (0x1FF8 bytes, as in MAME); it
  boots (RTC OK), and its CONTINUE costs 2 coins.
- **Light guns** (profile `inputs.lightgun`, `GAME_LIGHTGUN`): the game reads `0xFFEA0000`-`7` at
  `0x42918`, four big-endian 16-bit positions (P1 X, P1 Y, P2 X, P2 Y; X taken as 12 bits, Y as
  10), and writes 0 to `0xFFEA0000` after each read. MAME's ranges, X `0x0E0`-`0x510` and Y
  `0x020`-`0x1AF`, cover the whole screen (checked in GUN CHECK); the default is the centre
  (`0x2F8`, `0xE7`). A position outside them is off-screen: a shot there reloads. The triggers are
  IN4 bit 6 (P1) and bit 7 (P2); MAME has the ESCAPE buttons on IN5 bits 6 (right) and 7 (left).
  Each pull flashes the screen for one frame (the optical gun's flash). In TEST MODE 1P START moves
  up, 2P START (IN3 bit 5) down, the trigger executes.
- **The shot's flash:** after the frame's triangles the game fast-fills the whole picture with the
  RGB write on, in the colour of its clears (`0xbfbfff` in area 1); its own clear at the start of
  a frame writes the depth only. With SHOT FLASH off (enhanced, `voodoo_set_shot_flash`) the
  device skips a fast fill of the whole picture with the RGB write on once a triangle has been
  drawn since the last swap (`m_drawn`; the frames in between keep and restore it, and start
  each run from false). No colour is matched, as the clears' colour may change with the stage.
  Checked headless (GPU capture, 1X): the flash frame shows the scene instead, every other frame
  and the game's state stay the same, and with the flash on the frames are byte-identical.
- **First run:** SCREEN CALIBRATE with both guns at the centre of the frontend's range (profile
  `calibration`, 40 s, the same for both versions): TEST, 2P START to GUN CHECK, the trigger, TEST =
  CALIBRATION, the P1 then the P2 trigger (SHOT THE SCREEN CENTER), NOW SAVING, 1P START held with
  the trigger to leave, 1P START to GAME MODE, the trigger. The calibration lands at `0x634` and
  near `0xC67` (and their copies). `calibration.nvram_set` writes SOUND OPTIONS' factory setting
  (`0x88` = `0x28`: attract sound ALL THE TIME, volume 20); the dumps have COMPLETE OFF and 4.
- **NVRAM options:** the block runs from `0x7C` to the checksum word `0xA0`, with a copy `0xFFC`
  higher (`0x1078`): GAME OPTIONS `0x7C`-`0x83` (difficulty, continuation, continue period 5-30 s,
  bullets 4/6/8, violence, record saving), SOUND OPTIONS `0x88` (attract sound bits 6-7, volume
  bits 1-5, 0-30), FREE PLAY `0x8C` bit 7. A GAME OPTIONS save is written a few seconds after
  NOW SAVING appears.
- **Enhanced mode:** the attract hook is the free-play branch of the credit display (`0xB9760`,
  which draws FREE PLAY at the bottom; in a game the corner says PRESS START BUTTON TO PLAY, from
  another routine). PRESS 1P/2P START BUTTON (`0xCA14C`) and FREE PLAY (`0xCA2BC`) are blanked.
  The menus use the game's stencil font (A8, `_unk/e164f356.bin` at `0x431C`, VRAM `0x78100`,
  ASCII on a 16x32 grid). LANGUAGE is `0x80` (not in ver EBC's TEST MODE): 0 Japanese (HOW TO
  PLAY, the subtitles, the HUD's texts), 1 English; the game also names HANGUL to ITALIAN, but any
  other value shows English. Widescreen: Thrill Drive 2's `gl` library and state, its hooks
  matched by the code around them (section 5c); the guns below. Frames in between: TD2's
  `interp_flush` and `interp_swap` (`0x20714`, `0x2A3EC`) and its naming (`call_op` `0x3B`);
  checked headless (`RT_INTERP=120`, `RT_INTERP_CHECK=1`, 70 s of attract, the intro and a stage
  with shots, 4:3 and 16:9): the RAM, the VRAM and the device identical, none stopped, 99.2% of
  the objects paired in the intro and 99.6-99.8% in play. A dinosaur is a skin plus rigid parts
  (claws, teeth, eyes: `05` + `3B` each): the skin is strips (`18 05 nnnn`, 8 words a vertex: s,
  t, normal, position) the CPU moves each frame, in world space, after a `05` with the camera's
  matrix, with texture (`29`) and material commands between them up to the next matrix. Only the
  matrices were interpolated, so the parts moved halfway and the skin stayed where the game frame
  puts it: the parts came off it, and dark or blue-sky cracks opened at the joints (60 and 120 FPS).
  With `interp.skin` (`GAME_ENH_INTERP_SKIN`) a skin is paired by its vertices (all of them share
  the camera's matrix): the same first strip, size and first texture coordinates, the nearest
  first vertex; then each vertex's normal and position are interpolated, strip by strip while
  both frames' strips are the same. 100 s of attract with `RT_INTERP_CHECK=1`: identical, none
  stopped. The attract menu is at the upper left
  (`menu_side`): at the lower left it covered the legal notice and the title logo; at the top it
  covers the start of the ESCAPE tutorial's banner, the rankings' first places and the dinosaurs'
  names on their presentation screens. CONTROLS shows
  only STICK RESPONSE and INPUT MAPPING (no wheel, pedals, force feedback or rumble: the game's
  writes to `0xFFE20000` are a constant `0x07`, the motor off), and INPUT MAPPING lists the gun's
  actions over the same bindings: TRIGGER (the accelerator's), RELOAD (the brake's), ESCAPE LEFT
  and RIGHT (the steering's), START, PAUSE, MENU OK, MENU BACK.
- **Controls** (`gun_inputs` in `frontend_sdl.c`, P1 only for now): the mouse aims (the pointer
  becomes a crosshair). Its position in the game's 4:3 area, as tall as the picture and centred,
  is scaled to the ranges above; outside it, the gun is off the screen. In widescreen the whole
  wider picture is the gun's range: the direct gun's conversion (`0x446F8`) takes the position as
  (X − calibrated centre) × 0.4725 pixels and keeps it only between −252 and +252 (else off
  screen, a reload); the profile's `widescreen.scale_x` multiplies those three floats
  (`0xCFE6C`, `0xCFE70`, `0xCFE78`, read by no other code) by k. The centre stays where it was,
  the 4:3 edges too, and a shot in the margins passes the check; its ray uses the game's own 4:3
  frustum (the camera record copied at `0x3F77C`), which the widening does not touch, so it hits
  what is drawn there. Checked headless at 16:9: a shot in the left margin spends a bullet, one
  off the picture reloads. Left button = trigger,
  right button = a shot off the screen (a reload). A reload is a new pull off the screen: with
  the left button held (firing) the right one only moved the sight off, the trigger stayed down
  and the game kept firing (issue #35). How the game takes a pull (`0x446f8`, once a game
  frame, 30 a second): it reads the trigger's level (`0x82C`/`0x82E`) into `+0x14C`, moves it to
  `+0x14B` the next frame and only then flags the pull (`+0x5C` bits 8/0x10), with the sight's
  position read in that later frame (`0x42620` → `0x42918`): off the screen (0, or outside the
  limits) gives bits 2/4, both together 0x20/0x40, a reload. So the sight must stay where it was
  at the pull for two game frames. The first fix brought it back 50 ms after a reload's pull and
  a quick right click, now and then, was a shot (issue #35, on 0.24.3). The trigger and sight the
  game gets come from `gun_trigger` (`controller_math.h`): every pull and every release lasts at
  least 50 ms (`GUN_TRIGGER_MIN`); after every pull the sight stays as it was, on or off the
  screen, for 120 ms (`GUN_SIGHT_HOLD`); a new pull (a press, a reload) waits for a release that
  long and for the sight to be where it wants it; back on the screen with the trigger still held
  from a reload, a new pull there; a press with the right button held is a pull off the screen.
  Checked headless on the game: three shots (7 → 5 bullets shown), then what a 10 ms right click
  gives: the sight back after 50 ms, one bullet less (a shot); after 120 ms, the magazine full.
  `tests/test_controller_math.c` plays the sequences (a click under a frame, a reload right
  after a shot and the reverse, a reload while firing, fast alternations) against a model of the
  game at every phase of its frame. The sight (`crosshair_apply`): the system's crosshair pointer, or, with CONTROLS →
  CROSSHAIR (enhanced, desktop; `crosshair`, `crosshair_size` in the settings), one drawn into
  an ARGB surface (25, 37 or 53 pixels: a ring, a cross broken in the middle, a dot, each in the
  colour with a 1-pixel black edge) and made an `SDL_CreateColorCursor`, hot spot at the centre;
  or none (OFF, `crosshair = 7`, appended so the saved values keep their meaning): the pointer
  hidden (`SDL_ShowCursor`), for a real light gun that moves the mouse (issue #35).
  Made only when the option changes; the system draws the pointer (issue #35: the system's was
  hard to see in the night stage). Classic mode has no menu to choose it: `enh_init` sets the
  white one, medium (asked in issue #35 too; the picture is the game's, only the pointer changes). The driving bindings keep working: the
  accelerator's (↑/W, R2, A) is the trigger, the brake's (↓/S, L2, X) the reload, the steering's
  (←/→, A/D, D-pad) the ESCAPE buttons. A gamepad's left stick moves the mouse pointer (full tilt
  crosses the game in 0.6 s, with the STICK RESPONSE curve), so both share one sight. In the
  phone apps (`touch.c`, layout `L_GUN`) a finger on the picture aims there and holds the
  trigger, one off it (the bars at the sides) reloads, ESCAPE left and right are at the bottom
  corners, START and pause (classic: COIN) at the top; the mouse SDL makes from the touches is
  ignored.
- **The ending's jumps** (`hints.game.local_indirect`, both versions, the same addresses): after
  the last stage the game closed with a dispatch miss at `0xBB344` (issue #35). The ending's
  state machine `0xBB0C8` jumps through the table at `*(r2+0x950) + 0x790` from `0xBB184`, which
  the recompiler finds, and from `0xBB158` into the same table at a fixed index (9, `0xBB344`),
  which it did not: that `bctr` went to the dispatcher, where `0xBB344` is no function. The hint
  lists the table's 13 targets, so both jumps are a `switch`. `0xC6B28` had the same shape (the
  table at `*(r2+0xA50) + 0x448`, index 0-8, found at `0xC6E64`, not at `0xC6D2C`, the same
  index after a wait) and has the same hint. Found by listing the functions with both a resolved
  `bctr` and a bare one in the generated code; none other in the game module.
- **Starting at another area** (debugging, both versions, both modes): `RT_START_AREA=n` (1-3)
  and `RT_START_STAGE=m` (1-3, default 1) start each new game there. The game keeps its area and
  stage as halfwords from 0 at `+0x14` and `+0x18` of its state `*(TOC+0xCC)` = `0x34F270`; 3
  areas of 3 stages (`stage1`…`stage9`), whose record `0x3F9AC` finds at `0xDA698 + area*0x798 +
  stage*0x144`. A new game sets both to 0 in `0x84F80` (through `0x84FF0`); the hook
  `start_stage` (`0x84FB4`, just after) writes the ones asked for (profile `enhanced.start_stage`:
  `area`, `stage`). The attract's demo also goes through `0x84F80` but then writes its own
  (`0x84F24`, from a table of 5), so it is not affected. Area 3 is the pteranodons' (BIRD CAGE).
- **Serial gun board, not needed:** `0x39280` picks the gun by the region in the NVRAM header (a
  table of nine `G?B41` codes at `0xC9E94`): the `GN` versions (JAC, AAC, JRC, XAC) use an external
  gun board on UART channel 1 when DIP SW:3 is off (19200 8N1, interrupt-driven, packets `0x80`
  with two 12-bit coordinates in 6-bit characters, parser `0x42B50`); the `GK` versions (UBC,
  EBC, KBC) and `GQ` (JBC, XBC) read the registers above. Both dumps are `GK`.

## 2. Boot chain (reverse engineering)

1. **BIOS stage 1** (`0xFFF00100`):
   - initialises SDRAM, BATs and PCI (MPC8240);
   - decompresses stage 2 from `0xFFF01804` to `0x00FE0000`, using the LZSS routine at
     `0xFFF01708`.
2. **BIOS stage 2** (`0xFE0000`): ATA/PCMCIA driver plus FAT16. The CF card has an MBR with a
   FAT16 partition at LBA 32. It holds **a single file**, `GMA41B02.BIN` (30 MB).
3. **Boot block** (sector 0 of the file):
   - a 9-word signature, followed by LCG/LFSR padding;
   - at `+0x100`, the descriptor `{?, ?, sector, length, byte sum, load|0x80000000
     (=compressed), entry, halfword sum}`;
   - the payload (sector `0x10`, 0x7248 bytes of LZSS) is the **resident kernel**. It is
     loaded into RAM at 0 and started at `0x10`.
4. **Kernel** (78 KB including BSS, `0x0`–`0x16CF4`): a Konami mini-RTOS.
   - It provides tasks, syscalls (`sc`, through stubs of the form `li r5,N; sc`), IRQs through
     the EPIC, a CF/FAT driver and the internal filesystem.
   - At runtime it builds export stubs in RAM (`mflr/…/bl F/…/blr`) for the loaded modules.
5. **Modules**, loaded by the kernel in this order:
   - `fpga/prog.zin`, which configures the FPGA;
   - `game/prog.zin`, which in turn loads the others;
   - `grphinit/prog.zin` and `gl/prog.zin`, overlays at the **same address, 0x20000**;
   - `sound/prog.zin`.

## 3. Internal filesystem of GMA41B02.BIN

- The directory starts at `0x200`. Each entry is 6 BE words `{hash, sector, size, load,
  bytesum, unpacked_size}`, and entries are sorted by hash. An unpacked size of 0 means the file
  is not compressed.
- Name hash: CRC-32 (poly `0x04C11DB7`) fed 6 bits per character, LSB first (kernel `0xE9B8`).
- `.zin` files use **Konami LZSS**:
  - flag bytes are read LSB first; 1 = literal;
  - 0 = pair `b0 b1`, with `len=(b0&15)+3` and `dist=((b0&0xF0)<<4)|b1`;
  - `dist=0` ends the stream.
- There are 140 entries, and 139 pass their checksum (the 140th is the empty `@@@@@@@@` entry).
- Every file of the five versions has its name (`tools/names.txt`, 316 paths), so nothing is
  left in `_unk/`. The kernel looks files up by hash, and many names are built at run time
  (section and model names plus `_mdl.zin`/`_tex.zin`), so they were recovered by hashing
  candidates: directories of the known names × words from the game module and from the name
  lists (`game/gldata/secname.zin`, `mdlname.zin`, `texname.zin`; GTI Club 2's
  `game/mdldata/header.zin`) × the usual suffixes. A small C brute forcer does the ~10 million
  hashes in under a second. See section 5d for what the names revealed.

### Executable modules

| Module | Load | Size | TOC | Functions |
|---|---|---|---|---|
| kernel | `0x000000` | 78 KB | `0x1323C` | 228 |
| game/prog | `0x038040` | 680 KB | `0xDD690` | ~2040 |
| gl/prog | `0x020000` | 52 KB | `0x2CC44` | ~216 |
| grphinit/prog | `0x020000` | 6 KB | `0x218E0` | ~26 |
| sound/prog | `0x9A0000` | 63 KB | `0x9AF798` | ~144 |
| fpga/prog | `0x040000` | 13 KB | `0x432D0` | 6 |

The modules use the PowerOpen/AIX ABI: function pointers are descriptors `{code, TOC, env}`, and
`r2` holds the TOC. There are two header formats:
- "app" (game, fpga): `{descriptor(3), text_start, text_end, data_start, text_len, data_len,
  bss, toc}`;
- "lib" (gl, grphinit, sound): a descriptor followed by glue code.

## 4. Recompiler (`recomp/`)

- `ppc.py`: decoder for the 603e subset (user and supervisor).
- `analyze.py`: finds functions by recursive descent.
  - Entry points come from:
    - PowerOpen descriptors and pointers to prologues;
    - the **`0x8000xxxx` trailer word** the compiler emits after every function;
    - prologues that follow an unconditional branch;
    - **glue stubs** (`mflr r0; stw r2,12(r1); stw r0,16(r1)`), which are the entry points the
      libraries export;
    - `bl` targets, exception vectors and the profile's `hints`.
  - Jump tables (`bctr` **and** `mtlr rX; blr`) are resolved by path-sensitive symbolic
    slicing over the CFG. Calls clobber the volatile registers, and the index is any `rlwinm`
    whose mask ends at bit 29.
  - Code may be duplicated across several functions; this is always correct.
- `emit.py`: emits one C function per PPC function.
  - Local branches become `goto`, `bl` becomes a direct call, and indirect calls go through
    `rt_call()`.
  - If the body includes code below the entry point, the function starts with a `goto` to the
    entry.
- `hints` (in the game profile): covers hand-written assembly.
  - For now the only case is the command-list dispatcher in `gl/prog` (`0x211C8`). It uses a
    table of 32-byte slots at `0x20760`, and uses LR as a "continue" back into the loop at
    `0x211A0`.
  - The `local_indirect` hint turns the slots into local labels. Every `bctr`/`blr` and every
    return from a tail call then continues with a `switch` on CTR/LR. `slots` is
    `[lo, hi, step]` with `hi` excluded (Python's `range`), so `hi` is the address after the last
    slot.
- **CPU state**: everything lives in `PPCContext`.
  - RAM is big-endian, and the accessors byteswap.
  - CR has 8 fields, and XER is kept as separate fields.
  - The FPU uses `double`, with `fma()` for the fused instructions.
- **Virtual time**:
  - Every basic block subtracts its instruction count from the budget. One instruction is
    about one cycle at 203.2 MHz.
  - `CHK()` checkpoints at function entries and on back-edges check whether the budget has run
    out, and deliver interrupts.
  - An earlier version charged back-edges with the address span of the loop instead. On large
    loops containing a `switch` this overestimated the cost many times over, and in-game the
    frame rate dropped to 7–8 virtual fps. It now runs at 30 fps, like the hardware.
- `coverage.py`: reports coverage gaps and unresolved `bctr`s. It applies the profile's
  hints like `recomp.py` does (`apply_hints()`), and does not count the `bctr`s of a
  `local_indirect` function, which become a `switch`.
- Debug probes: `RECOMP_PROBES=addr,…` inserts trace/breakpoint points before specific
  instructions (use with `RT_BP`).

## 5. Runtime (`runtime/`)

- **Tasks and `rfi`** (`cpu.c`):
  - Every guest task runs on a host fiber. Fibers are threads that pass a baton, so only one
    runs at a time.
  - Every exception taken at a checkpoint records the key `(srr0, r1)`. An `sc` also records
    `(LR, r1)`, because the kernel returns to the stub's LR.
  - What an `rfi` does depends on its target key:
    - a key of the current fiber: unwind the host frames back to that checkpoint;
    - a key of another fiber: hand control to that fiber;
    - an unknown key: start a fiber (or recycle a free one).
  - The host main thread stays free for the frontend.
- **Dispatch**: a hash map from address to function. `grphinit` and `gl` are overlays at
  `0x20000` with identical entry stubs. When two modules share an address, the one whose
  **signature** (the first 8 words of its image) is present in RAM wins.
- **Kernel runtime stubs**: recognised by pattern and executed in C.
- **BIOS**:
  - The 941B01's uncompressed exception vectors are recompiled as the `bios` module. For
    example, a decrementer interrupt with no handler ends up in the BIOS `rfi`.
  - The CPU state at kernel entry replicates what the BIOS leaves behind (verified against
    MAME): GPR/LR/CR/SPRG = `0xDEADBEEF`, FPR = `0x7FF5BEEF4AFC0721`, MSR = `0x2070`,
    **r31 = `0x63FFFFFF`**.
  - r31 is a boot-parameter word that the kernel saves at `0xFC`. The game derives the state of
    the boot-time switches from it; with a wrong value it believes TEST is held and
    reinitialises the NVRAM.
  - Its top byte is the IN2 byte (DIP switches, DS2430 line) as the BIOS read it:
    `0x63ffffff` for thrild2 (IN2 `0x43`), `0x61ffffff` for gticlub2ea (IN2 `0x41`), checked
    against MAME. The runtime builds it from the profile's IN2 (`hw_boot_param()`).
  - gticlub2ea copies it to the halfword at `0x826`. If bit `0x2000` (DIP SW:3) is clear, the
    check at `0x54628` can fall through to the "GAME MODE LOCKED! PLEASE SET THE PASSWORD"
    screen (see "Game mode lock" below). With a hard-coded TD2 value the game always showed the
    lock screen.
- **Devices** (`hw.c`, behaviour taken from MAME `viper.cpp`):
  - EPIC (IRQs + 4 global timers);
  - I2C with an **ADC0838 in differential mode** for steering and pedals:
    - The address byte the game sends is the ADC mux word (bit3 SGL/DIF, bit2 ODD/SIGN,
      bits1-0 SELECT). `0x10+k` returns max(0, V⁺−V⁻) and `0x14+k` returns max(0, V⁻−V⁺).
    - The game rebuilds `0x100 ± d` and scales it to 16 bits as `(v<<7)|(v>>2)`.
    - MAME treats the ODD bit as a byte select. That is why the steering reads as turned right
      in MAME, and calibration fails there.
    - Inputs are signed positions in −255..+255 (`g_analog`). Steering spans −200 to +200,
      centred on 0. The pedals span −200 (released) to +200.
    - The supply voltage channel (`0x1C`) reads `0x80` (5.0 V);
  - PCI config (MPC8240 + Voodoo3 on dev 12);
  - CF/ATA PIO on the raw image, already in IDE mode as the BIOS leaves it;
  - **M48T58** (a port of `timekpr.cpp`: counters from the host clock, one tick per second,
    R/W bits);
  - I/O ports at `0xFFE10000`;
  - DS2430A 1-Wire (ported from the MAME device; TD2 does not use it);
  - K-type force-feedback motor at `0xFFE20000` (MAME ignores it). A byte write sets bit 7 =
    motor on, bit 4 = direction (1 = right), bits 3-0 = torque.
    - The motor test ramps the torque by one step per second: right `0x91`→`0x9F`, left
      `0x81`→`0x8F`, right again, then it centres the wheel (`0x88`→`0x80`). It reads the
      steering ADC throughout, and a wheel that never moves ends in "STEERING WHEEL : ERROR".
      A real cabinet without the motor fails the same way unless the wheel is turned by hand.
    - With `RT_FFB_WHEEL=1`, which the first-run calibration sets, the virtual wheel follows the
      motor. Above a breakaway torque of 3 it turns at 60 units/s per extra step, up to the end
      stops at ±200. Without it the motor does not move the wheel, and the frontend alone
      positions it;
    - In play the motor becomes gamepad rumble (`frontend_set_motor()`, an atomic byte read by
      the host thread; `controller_rumble.h`). Measured in scripted races, the games send torque
      5–7 (GTI Club 2) or 7–9 (TD2) most of the time and little above 11, plus `0xA0` (bit 5,
      no torque) in both: proportionally that is 17–30% and feels constant, so torque 3..11 is
      stretched over 25–100% (1 and 2: 10%, 20%). The side the wheel pulls to (bit 4) leads on
      the pad's motor of that side (left: low frequency, right: high frequency), the other at
      35%. Changes are sent at most every 50 ms (a Switch Pro controller over Bluetooth
      disconnects otherwise), stops at once. Off in the menus, the pause, out of focus;
    - On a steering wheel (Windows, `wheel.c`) the same byte is a DirectInput constant force
      on the wheel's motor, linear this time: torque / 15 × the strength option, the sign from
      bit 4 (DirectInput's sign is where the force comes from, so a pull to the right is
      negative; an option inverts it, and a detection pushes the wheel and watches the steering
      axis). The effect is on one axis, the one the device flags as its actuator, else the
      steering binding's axis; the device is taken exclusively in the background for it, and
      every 500 ms the effect's status is checked and the device taken back if it was lost. A
      base that is several DirectInput devices of one product name (Fanatec) keeps them all;
      the motor is tried on the steering device and then on its namesakes, those that report a
      motor first, and the one on which the effect starts is used;
    - On macOS and Linux (`wheel.c`, SDL backend) the same force is an SDL haptic constant
      force (the steering axis direction, autocentre off, gain 100), through the system's force
      feedback: Linux's kernel drivers (hid-logitech-hidpp, hid-lg4ff, hid-tmff2, hid-fanatec...).
      - The cabinet's centring spring, on every backend: a force toward the centre in proportion
        to the game's steering (`FFB_SPRING`, 0.4 of the motor's full torque at full lock, times
        the strength), added to the motor's and always there, as the spring of the cabinet. With
        the motor off (the car in the air, in both games) the wheel stayed where it was left. In
        steps of 1/256, so a wheel at rest sends no new force.
      macOS has none for the wheels (no maker ships the ForceFeedback plugin: a G920 is a
      joystick there, `SDL_JoystickIsHaptic` 0), so a wheel without one is driven directly over
      HID (`SDL_hid`, the protocols of the Linux drivers):
      - Logitech HID++ 2.0 (G920, G923 Xbox): report 0x11 (20 bytes, device 0xFF, feature,
        function | software id 1); the answers come as 0x11 or 0x12 (very long, 64 bytes) and
        the joystick's input reports in between are skipped. The root feature (index 0,
        function 0) gives the force feedback feature 0x8123's index (11 on a G920: 64 effects,
        aperture 900 degrees); `RESET_ALL` (0x11) at the start (no spring); the force is a
        `DOWNLOAD_EFFECT` (0x21): slot (0 = a new one, the answer gives it), constant | autostart
        (0x80), length 0, delay 0, the force s16 big-endian, no envelope; sent again with the
        slot for each new level, without waiting for the answer (read and dropped each frame);
        `DESTROY_EFFECT` (0x41) at the end. Any Logitech wheel that answers the root feature is
        taken this way, without a list of models. Checked on a G920 on macOS.
      - Logitech classic (hid-lg4ff: Driving Force, DF Pro, DFGT, G25, G27, G29, MOMO, by product
        id): 7-byte output reports, autocentre off `F5 00…`, slot 1 constant force
        `11 08 xx 80 00 00 00` (0x80 = no force), `13 00…` to stop. Not checked on a wheel.
      - The direction detection pushes one way and then the other and reads both movements, so
        a wheel already at one end still tells, and it ends about where it started.
      Linux takes the same path when the kernel's driver gives no force feedback (kernel 7.3:
      hid-logitech-hidpp's initialization times out on the G920 and the G923 Xbox, errno -110).
      `SDL_hid` opens the wheel's `/dev/hidraw` node, root's on most distributions:
      `dist/70-viper-wheels.rules` (in the Linux package) tags the Logitech wheels' nodes
      `uaccess`, and without it `hid_begin` reports NO HID PERMISSION (an `access()` check on
      the failed open only) and logs the rule's name once.
  - **K056230 LANC** (registers and 8 KB of RAM, needed by the boot self-test);
  - 16552 UART (output goes to the log);
  - serial port at `0xFF300000`;
  - audio IRQ3 every 256 samples at 44.1 kHz (RAM buffers at `0xFFF000`/`0xFFF800`).
- **Multithreaded rendering**: the `poly.h` work queue runs on a thread pool. The default is
  one worker per hardware thread minus one (the guest thread helps while it waits), between 1
  and 4, and `RT_RENDER_THREADS` overrides it. With more than 4 threads, lock contention makes
  performance worse. TD2 headless, 90 s of attract on an M4 Pro: 0 workers 23.9 s, 1 13.8 s,
  2 10.9 s, 3 9.5 s, 4 9.1 s. On a 4-core Windows i5, 0 is far too slow, 2 almost holds 30 fps,
  4 is slightly better and 6 is worse.
- **Rasterizers specialised for these games** (`s_predef_raster_table` in `voodoo_render.cpp`).
  - Every pixel goes through a template whose parameters are the mode registers (colour path,
    alpha, fog, fbzMode, the two texture modes). MAME instantiates it with constants for the
    common combinations of a few games; any other combination takes a generic instance that
    decodes the registers at every pixel. Nothing was listed for the Viper games, so all of
    their pixels took the generic one (about 80% of the host time).
  - The table now lists the 150 combinations that cover 99% of the pixels of TD2 and GTI Club 2,
    weighting equally 400 s of attract mode and one race on each course (TD2 Japan, Europe,
    U.S.A.; GTI Club 2 Town, Coast, Mountain). The attract mode alone was not enough: its
    combinations covered only 38% of the pixels of a race in Europe. Each session stays
    covered at 98.5% or more.
  - FILTERING DISABLED (enhanced mode) clears bit 2 of the texture modes in use, which makes
    different combinations. `RASTERIZER_AND_UNFILTERED` lists each entry that has the bit set
    together with its variant without it (136 more instances, about 320 KB of code), so DISABLED
    keeps the specialised rasterizers.
  - Same arithmetic, so the frames are bit-identical (checked on both games, normal and
    enhanced mode, 1X and 2X). One thread, 90 s of attract on an M4 Pro: TD2 25.1 → 16.9 s,
    GTI Club 2 21.3 → 14.3 s (1.49×). With 4 workers the M4 Pro is bound elsewhere
    (9.6 → 8.5 s and 9.4 → 9.3 s); a slower CPU gains more.
  - Xtrial Racing shares none of those combinations, so it has its own 71 entries, 70 of them
    with their unfiltered variant (about 300 KB of code in every binary). They were measured the
    same way: 400 s of attract mode and one race each on Oriental, Continental and No.65536,
    first scripted (full throttle, no steering), then played by hand with `xtrial_stats` (`make
    EXTRA=-DRT_RASTER_STATS`, the software renderer, the log on stderr). The scripted table
    covered the races played by hand at 98.1% (Oriental), 96.5% (Continental) and 90.0%
    (No.65536, a different course at every play). Fourteen more entries bring every session to
    98.5% or more, 99.00% on average: attract 99.10, Oriental 98.97, Continental 98.59,
    No.65536 99.35. In
    RACE SELECT the course follows the wheel position (left, centre, right), so the scripted
    input holds the wheel to one side until START. Released earlier, the choice goes back to
    the centre.
    With one thread, 90 s of attract mode went from 38.5 to 19.2 s (2.0×). The frames are
    bit-identical: classic 4:3 1X, and enhanced 16:9 with FILTERING DISABLED.
  - `make EXTRA=-DRT_RASTER_STATS` logs, every 1000 swaps, the pixels drawn by each
    combination, sorted, in the table's own format. In normal builds the per-scanline counter
    is not updated, so the render threads no longer write to a shared cache line.
- **Inline bilinear filter** (`video/rgbutil_inline.h`). MAME's `rgbutil.cpp` became a header
  included by `rgbutil.h`, so `bilinear_filter_rgbaint` is inlined into the rasterizers instead
  of being a call per texel (13% of the host time in a profile). One thread, 90 s of attract:
  TD2 16.9 → 14.4 s, GTI Club 2 14.3 → 12.7 s; with the table above, 1.7× in all against the
  generic rasterizer. Frames bit-identical.
- **Voodoo3** (`runtime/voodoo/`): the **MAME core**, almost unchanged (`voodoo.cpp`,
  `voodoo_2.cpp`, `voodoo_banshee.cpp`, `voodoo_render.cpp`, `poly.h`, `rgbutil`; BSD-3).
  - **Fix: multibase texture addresses** (`rasterizer_texture::recompute`).
    - With `tmultibaseaddr` set, LOD 1, LOD 2 and LODs 3-8 each take their base from their
      own register. The hardware still adds the LOD's offset within the mipmap chain (the sizes
      of the owned LODs before it); Glide's `_grTexCalcBaseAddress` subtracts that offset when
      it computes the registers. MAME used the registers as absolute addresses.
    - The Viper games use multibase for every texture. They clamp the LOD to a single level
      (`lodmin = lodmax = N`), put the real address in level N's register, and set the
      registers of the other levels (the TMUs run in even/odd split mode) so that, once the
      hardware adds the offset, they point to address 0. That is why their base addresses look
      negative, e.g. `0xFF0000` = −64 KB, the size of LOD 0 of a 256×256 8-bit texture.
    - Without the offset, those levels were read from unrelated VRAM. This is the "noise"
      texture corruption that MAME also shows, on walls, headlights, fog and lens flares. MAME's
      TODO in the same function noted that Viper "seems to expect relative offsets".
  - **Fix: trilinear across the two TMUs** (`rasterizer_texture::combine_texture`, the
    shader's `combine_texture`).
    - A mipmap split by LOD parity (`tLOD` `lod_tsplit`, TMU0 the even levels, TMU1 the odd
      ones) is blended by TMU0 with the LOD fraction (`tc_mselect`/`tca_mselect` 5). TMU0 takes
      the even level at or above the LOD and TMU1 the odd one, so where the integer LOD is odd
      TMU0 holds the coarser level and the fraction must go the other way. `textureMode` bit 30
      (`trilinear`, "not implemented" in MAME) does that: with it set, both reverse-blend bits
      are inverted where the integer LOD is odd.
    - Without it, at LOD 1.3 the picture was 70% LOD 2 and 30% LOD 1 instead of the reverse.
      Jurassic Park III's cage netting (area 3) is an ARGB4444 diamond net whose lines are
      opaque at LOD 1 and nearly transparent at LOD 2: they fell below the alpha test and only
      the knots were drawn, in both renderers (issue #35). Inferred from the game's data (the
      textures and the drawing modes in a capture), and matching the Voodoo2 specification's
      texture combine diagram (`LODB[0]`, `trilinear_enable` and `tc/tca_reverse_blend` feed
      the reverse; "For trilinear: 0: odd TREX, 1: even TREX").
  - **Fix: the LOD from the pixel's texel footprint** (`footprint_lod` in `voodoo_render.cpp`,
    the shader's `footprint_lod`).
    - A perspective-textured pixel samples s = S'/W' (S' = S/W, W' = 1/W, iterated), so
      ds/dx = (dS'/dx − s·dW'/dx) / W', and the same for t and down the screen; the LOD is log2
      of the longer footprint (MAME's metric). MAME took log2 of the triangle's |dS'/dx| and
      subtracted log2(W') at the pixel, dropping the s·dW'/dx term. With texture coordinates
      far from the texture's origin (a texture repeated across a large surface) the two terms
      nearly cancel and the LOD came out levels too coarse.
    - Jurassic Park III's cage (area 3): the net (a mipmapped ARGB4444 texture whose lines fade
      with each level, drawn with an alpha test at 0x7F) was drawn at LOD 2.5–4.5 where the
      footage shows it sharp, so it was gone at mid distance, and the walkway's grating was a
      blur. Both are now as in the footage. Textures with a single level (`lodmin = lodmax`,
      most of the Viper games' textures) are not affected.
    - The same finding and fix as 86Box (86Box/86Box#7966, Unreal's floors up to 6 levels too
      coarse). The 3dfx specifications do not give the hardware's equation ("the mipmap
      equation"); this is the mathematically correct level, not a proven bit-exact match.
    - Textures without perspective keep MAME's per-triangle LOD (their W' is constant).
    - Cost: the software renderer takes it without a division, as half the log of the longer
      footprint's square, (dS'/dx·W' − S'·dW'/dx)² + (…t…)², less the log of W'⁴ (two
      `fast_log2`); its cost is then the old formula's (measured). The shader keeps the division
      (float32: W'⁴ would overflow).
  - Debug: `RT_VOODOO_TEXLOG=1` prints each new texture setup (format, LOD range, split and
    multibase flags, base registers).
  - The `emu.h` shim underneath provides:
    - `attotime` on virtual time;
    - `emu_timer` on the runtime scheduler;
    - a virtual screen whose timing comes from the CRTC/PLL registers;
    - `delegate`, `devcb`, and the `poly.h` work queue.
  - `voodoo_bridge.cpp` exposes the BAR0/BAR1/IO spaces to C (word offsets, LE values, byte
    masks). The vblank generated by the core publishes a frame (512×384) and raises EPIC IRQ0.
  - The Voodoo3 is a Banshee with a second TMU and higher clocks; in MAME, `voodoo_3_device`
    derives from `voodoo_banshee_device`.
  - All graphics go through the **Command FIFO** in VRAM, which the game writes through the
    linear framebuffer (BAR1).

- **Bindings** (`wheel.c`): each action (steering axis, steer left/right, accelerator, brake,
  handbrake, shifter, START, COIN, TEST, SERVICE, pause, the menus' moves) has up to four
  bindings: keys (SDL scancodes) and buttons, hats and axes of every game device attached: on
  Windows every DirectInput game device except Xbox pads and vJoy; on macOS and Linux every SDL
  joystick except the gamepads SDL knows by their layout (Xbox, PlayStation, Switch...), which
  the gamepad code keeps, with rumble. The phone apps have keys only. A device is remembered as "VID:PID product
  name" (with its shape, `[A8 B108]`, when several share the name) and found again by that id,
  else by its name, else by its product with what is bound present. The frontend reads the
  actions once per loop as held state; the keys of a menu or of the name entry, and the buttons
  and hat directions of a menu, stay released for the game until let go (A confirming START GAME
  is not also the game's START). A bound steering axis positions the wheel directly, without the
  ramp of the keys and the stick. `<binary>_controls.ini` holds them for both modes. INPUT
  MAPPING (`k_bind_act` in `enhanced.c`) lists the driving actions, START (issue #32: the view
  in a race, on a wheel's button), the pause and the menus' OK and BACK (issue #37: only a
  G920/G923 had them on a button by default, any other wheel needed the keyboard to confirm):
  COIN, TEST, SERVICE and the menus' moves (a wheel's D-pad by default) keep their defaults and
  the file's lines, and are not shown.
  - **A wheel plugged in is bound by itself** (the devices SDL calls wheels on macOS and Linux,
    DirectInput's DI8DEVTYPE_DRIVING on Windows; a G920 is one there only with Logitech G HUB,
    which takes it out of Xbox mode), each
    action only while it has nothing but keys, and saved: the steering is its first axis, full
    lock at 30% (`WHEEL_DEFAULT_RANGE`: about 270 degrees in all on a 900 degree wheel; at 100%
    a G920 needed half a turn and more each way, and the selections much turning); the pedals
    are the first axes after it that rest at one end, half a second after the scan (before,
    SDL may not have read them): accelerator, brake, and the clutch as the handbrake, pressed
    away from where they rest (the brake, any binding, is full at 80% of its travel:
    `BRAKE_GAIN`; the G920's stiff brake needed too hard a press); the D-pad (the first hat) moves through the menus and the
    selections and steers; a Logitech wheel's paddles shift (buttons 5 and 6: right up, left
    down); on a Logitech wheel with the Xbox buttons (G920, G923 for Xbox) A is START and the
    menus' OK, B the menus' back, the menu button the pause (A 0, B 1, X 2, Y 3, menu 6, view 7,
    Xbox 10, counting from 0). Measured on a G920 on macOS: axes steering, accelerator, brake, clutch, resting at
    +32767; paddles 4 and 5; the H shifter's gears 1-6 buttons 12-17, reverse 11.
  - **PEDAL CALIBRATION** (CONTROLS page) opens a screen of its own (enhanced.c, `draw_pcal`):
    "feet off the pedals, then OK"; that OK takes where the pedal axes rest (the
    bindings of accelerator, brake and handbrake) and `pcal_track` keeps, while it runs only,
    the value farthest from rest of each. The screen then asks for each pedal pressed once as
    far as in the hardest braking and shows a bar per pedal (its first axis binding: where it is,
    a mark where it went farthest, its name green once taken). OK saves, BACK or Esc cancels.
    A pedal moved at least 0.3 of the axis (`PCAL_MIN_TRAVEL`) gets `cal rest full` on its binding line, and
    `axis_value` maps rest..full to 0..1 in place of the whole axis (the same small dead zone
    at rest, then `BRAKE_GAIN`); one not pressed keeps what it had. For a pedal that does not
    reach the end of its axis. A binding made again starts uncalibrated.
  - **An axis not reported yet** (`Dev.idle`): SDL and DirectInput give 0, the middle, for an
    axis until the device sends a report, and many pedals send one only once pressed: a pedal
    bound there read half pressed, calibrated or not (Xtrial Racing, accelerator over a quarter at
    the start: the cars covered with a sheet, issue #33). Each axis is idle from the device's
    opening until it reads anything but 0, and an idle axis reads at rest (`bind_value`).
  - The wheel selects (course, transmission, Xtrial's colour, Code One Dispatch's scene): a bound
    steering wheel picks by its position, as on the cabinet (GTI Club 2's MOUNTAIN is full lock
    left: about 120 degrees at 30%); the keys and the pads step through the choices. Stepping with the wheel (a step each
    time it passed a share of its lock) needed turning, coming back and turning again.
  - **H shifter** (GEAR 1-6, `gear_shifter` in `frontend_sdl.c`): the cabinets have a sequential
    lever, so SHIFT UP or SHIFT DOWN is pressed (80 ms, then 80 ms released, one press at a
    time) until the gear the game has asked for is the one selected, or the game's last. The
    game's gear is read from the player's car in a race (`modes_player_gear`: the profile's
    `modes.player_gear`, a byte of the player object, and `modes.gears`): GTI Club 2 `+0x8C`,
    Thrill Drive 2 `+0x93` (the low byte of the word `+0x90`), 1-5 in both, no reverse (SHIFT
    DOWN in first does nothing). Found in a race with the manual gearbox, shifting up and down
    and comparing the object at each press (`RT_DUMP_RAM_EVERY`, `RT_DUMP_RAM_RANGE`); the
    other copies (GTI Club 2 `+0x8D`, `+0x4AB`, `+0x4AC`; TD2 `+0x97`, `+0x743`, `+0x744`)
    follow a few frames later, the last being the gear engaged. The versions that inherit the
    profile have the same object layout. Neutral, out of a race or a game without the field
    (Xtrial, whose lever leans the truck) press nothing; three presses the game does not take
    (the automatic gearbox) and it waits for another gear. Thrill Drive 2 takes MT when the
    lever is held up as the car is confirmed. The Logitech shifter on a Logitech wheel is bound
    by itself: gears 1-6 are buttons 13-18 (reverse 12 is not used).
- **SDL2 frontend** (`frontend_sdl.c`):
  - The main thread handles the window, events and vsync presentation. The window is 512×384,
    scaled 2× by default and resizable; F11 toggles fullscreen.
  - The guest thread syncs to real time at every Voodoo vblank (`rt_pace_vblank`).
  - Audio:
    - At every IRQ3, a 0x800-byte block in RAM holds 256 stereo frames of
      `[L int32 BE][R int32 BE]` at 44.1 kHz, as in MAME's `dmadac`.
    - The level depends on the TEST MODE volumes, about 1.6 dB a step (0–30). The dumps come
      from cabinets set from 1 to 20 (TD2 EBB 3/3, AAA 10/10, JAA 20/20; GTI Club 2 JAB 1/2,
      EAA 6/8); while both are still the dump's, every boot sets music and effects to 18, 60%
      (`nvram_options.volume`, `nvram_boot_options`). At 18 the attract peaks at 81% of full scale
      in TD2 and 57% in GTI Club 2, so the gain is ×1 (`--volume`; it was ×16, for EBB's 3/3: AAA,
      JAA and EAA clipped).
  - Persistent NVRAM in `<executable>_nvram.bin` (`td2_nvram.bin` for TD2); the original dump is never modified.
  - Default paths (`work/<id>`, `roms/…`, the saved NVRAM) are resolved against the
    executable's directory (`_NSGetExecutablePath` on macOS, `/proc/self/exe` on Linux), so a
    launch from Finder, where the current directory is `~`, works. Command-line paths stay
    relative to the current directory.
  - **First-run calibration**, which replaces the calibration done on a cabinet when it is
    first switched on:
    - If that file is missing and the profile has a `calibration` script, the executable re-launches itself headless.
    - It drives TEST MODE → CALIBRATION on its own with scripted inputs (about 6 s), in the
      classic mode (`--classic`) whatever the mode of the launch: the cabinet as it is, with no
      enhanced settings (render scale, free play) in the way. The saved NVRAM is the same.
    - It then saves the NVRAM with steering and pedals calibrated to the same values the
      frontend produces.
    - Its output goes to `<binary>_first_run.log` next to the executable, deleted when the pass
      succeeds; when it fails, the console says so and names that file.
    - At "RELEASE THE STEERING WHEEL" the game waits for the wheel to come back to the centre,
      as the force-feedback motor does on a deluxe cabinet. On a real cabinet without the motor
      this step fails unless the wheel is brought back by hand; the script sets the steering to
      0 at that point, so it passes ("MOTOR TYPE: NOT INSTALLED" is shown either way).
  - FPU rounding: `FPSCR[RN]` is applied to the host FPU (`fesetround`), including across fiber
    switches. The generated code is compiled with `-frounding-math`.

### Controls

| Action | Keyboard | Gamepad |
|---|---|---|
| Steer | ← → or A D | left stick or D-pad |
| Accelerator / brake | ↑ / ↓ or W / S | R2 / L2 (or A / X) |
| Handbrake | Space | B |
| Shift up / down | E / Q | R1 / L1 |
| Coin / Start | 5 / 1 | Back / Start (enhanced: Back pauses) |
| Test / Service | F2 / 9 | — |
| Fullscreen / Quit | F11 / Esc | — |

In the enhanced mode the rankings name is typed on the keyboard, and in the course select (and
GTI Club 2's transmission select) ← → (A D, the D-pad or the stick) step from one choice to the
next (section 5a).

### Memory map (from MAME)

```
00000000-00FFFFFF  RAM 16 MB (mirrored at 01000000)
80000000-800FFFFF  MPC8240 EUMB: I2C 0x3000, EPIC 0x40000-0x7FFFF (LE registers)
82000000-83FFFFFF  Voodoo3 BAR0: io/cmd(0x80000)/2D(0x100000)/3D(0x200000)/tex/3D LFB
84000000-85FFFFFF  Voodoo3 BAR1: linear framebuffer (16 MB VRAM)
FE800000-FE8000FF  Voodoo3 I/O
FEC00000 / FEE00000  PCI CONFIG_ADDR / CONFIG_DATA
FF000000 / FF200000  CF: data / task-file registers (16-bit lane at +4 every 8 bytes)
FF300000           unknown serial device
FFE00000 UART, FFE10000 I/O, FFE30000 NVRAM, FFE70000 DS2430, FFE98000 LANC
FFF00000-FFF3FFFF  BIOS
```

### Game mode lock ("GAME MODE LOCKED! PLEASE SET THE PASSWORD")

Reverse-engineered from gticlub2ea. The addresses below are for that version. gticlub2, thrild2,
thrild2j and thrild2a contain the same two fixed codes, right before the "GAME MODE LOCKED!"
string. Real cabinets can show this screen too: the game does not start until a password is
entered.

- **Current date:** the kernel time routine (`0x3be6c`) reads the M48T58 clock registers
  (NVRAM `0x1FF9`–`0x1FFF`). The year is always taken as 2000 + the two BCD digits
  (`tm_year` = yy + 100).
- **Decision at boot** (`0x54628`, called from the state machine at `0x468a8`). It loads the
  NVRAM option block and looks at the word at offset `0x60`:
  1. Bit `0x40000000` set: never lock.
  2. DIP SW:3 on (bit `0x2000` of the halfword at `0x826`): no lock.
  3. Bit `0x80000000` set: locked.
  4. The timezone setting is disabled: no lock.
  5. RTC year ≥ 2001: the game sets bit `0x40000000`, saves, and never checks again.
  6. Otherwise (year 2000): the configured timezone hour is checked against a per-region
     `{min, max, default}` table at `0xc1530`, indexed by the region byte `0x3ce50()`. If the
     hour is out of range, the game sets `0x80000000`, saves, and shows the lock screen
     (`0x5475c`).

  So with a working clock the lock never triggers. A cabinet that locks again some time after
  its NVRAM was reflashed most likely has a dead M48T58 battery: the clock falls back to year
  `00` and the settings get corrupted.
- **Unlock** (password editor at `0x51f4c`, check at `0x5208c`). The code is 4 bytes, entered as
  8 hex digits. The check accepts:
  - a code computed from the RTC date, valid from yesterday to two days ahead;
  - the fixed code `09091999`;
  - the fixed code `49120331`.

  All three codes are 4-byte strings stored at `0xc18e8`/`0xc18ec`. On SAVE AND EXIT (`0x51de8`)
  the game clears the top three bits of the word at `0x60`. That removes the lock but not the
  cause: if the clock still reads 2000, the game can lock again.
- **Not the same password:** the TEST MODE "PASSWORD" menu, the one that shows a SID and an
  "EXPIRY DATE", belongs to the KONAMI INTERNET CHALLENGE.
  - The SID is 6 bytes that the game derives from the DS2430 serial number. It does not show
    the raw serial.
  - The entered 8 bytes are decrypted with two-key 3DES (`0x51054`). The two keys are derived
    from the SID. The decrypted block must contain the SID, a 10-bit tag and the expiry date
    (days since 1970).
  - Once that password expires, ranking codes stop being shown (`0x6be00`).
  - It plays no part in the game mode lock.

These findings come from reading the code only. They have not been tested in the runtime or on
a real cabinet.

### DIP switches (4-position bank on the board, IN2 bits 0–3)

The BIOS reads IN2–IN5 into the boot word (`r31`, saved at `0xFC`). The game inverts it and
shuffles the bits (`0x38388` → `0x38424`, the same in all five versions): the halfword at `0x826`
holds SW:1–SW:4 in bits `0x8000`/`0x4000`/`0x2000`/`0x1000`, 1 = ON. Every game-side read takes
`(h >> 12) & 0xf` into CR7. Bits 12–15 of the halfword at `0x824` come from IN4 (buttons held at
boot), not from the DIPs.

| Switch | IN2 bit | GTI Club 2 (JAB, EAA) | Thrill Drive 2 (EBB, JAA, AAA) |
|---|---|---|---|
| SW:1 | `0x08` | not read by the game | OFF: boot state 4 runs a kernel check (call `0x9d90`) and polls it before going on (`0x4c3b8`). ON: skipped. MAME: "Memory Card Check On Boot"; its board notes say SW:1 skips the CF check |
| SW:2 | `0x04` | OFF: boot state `0x21` runs the per-device init/calibration of the four analog inputs (`0x46930`). ON: skipped (state `0x23`) | same (`0x4cf6c`, state `0x2f` → `0x31`). MAME: "Calibrate Controls On Boot", crashes in MAME when on |
| SW:3 | `0x02` | bypass of the game mode lock (`0x54628`, see above), and two more checks on the same lock byte (`0x54970`, `0xb8a14`) | not read |
| SW:4 | `0x01` | selects the Voodoo3 video timing table in `grphinit` (passed to its entry at `0x2000c`) | same |

SW:4 tables (identical in both games, `grphinit` TOC+4, 68 bytes per entry in GTI Club 2, 88
in TD2). Both give 512×384 and differ only in PLL and CRTC (refresh estimated with MAME's
Banshee formula, `htotal = (CR00+5)*8`):

| SW:4 | pllCtrl0 | Pixel clock | htotal × vtotal | Line / frame |
|---|---|---|---|---|
| OFF (default) | `0x963e` | 32.005 MHz | 1288 × 428 | 24.85 kHz / 58.06 Hz |
| ON | `0xc927` | 33.029 MHz | 1352 × 424 | 24.43 kHz / 57.62 Hz |

The profiles use IN2 `0x43` (SW:1 and SW:2 ON, as in MAME) and `0x41` for gticlub2ea (SW:3 ON
too). The other IN2 bits are not switches: `0x20` is the DS2430 line, and per MAME `0x40` low
loads the `copydisk` card duplicator (the kernel's second-card check at `0xd724`).

## 5a. Enhanced mode (default, `runtime/enhanced.c`)

A layer on top of the faithful port, and the default mode: `--classic` runs the
classic mode, the cabinet as it was (`--enhanced` is still accepted, and does nothing). A profile
without an `enhanced` section starts in classic mode. Everything is gated on `g_enhanced`, so the
classic mode is unchanged. Headless runs follow the same default: tests of the classic mode
(bit-identical frames, linked test nodes) pass `--classic`.
- **NVRAM:** the mode keeps its own NVRAM, `<binary>_enhanced_nvram.bin`.
- **First launch:** when that file is missing, the calibration pass runs, as in the classic mode.
- **Free play:** set at every boot, in the NVRAM loaded at start (`nvram_boot_options()` in
  `hw.c`, with the NETWORK ID), on an option block whose checksum is valid. The profile gives
  its place, `enhanced.free_play` (`addr`, `mask`). It is TEST MODE → COIN OPTIONS → FREE PLAY:
  bit 7 of the option block's byte `start + 0x10`, so `0x98` in Thrill Drive 2 and `0x94` in GTI
  Club 2, in every version (found by comparing an NVRAM before and after the option was set in
  TEST MODE).
  - Without free play there is no menu: the attract hook is on the free-play branch (see
    Attract detection), and the mode ignores COIN.
  - Up to 0.14.0 a scripted TEST MODE pass set it on first launch, after the calibration. When
    that pass failed (it happened on a Windows PC), the game stayed without free play and so
    without a menu, for good: the file was then written by the game, and the pass never ran
    again. Forcing it at boot also repairs those NVRAMs.
- **Deluxe cabinet:** also at every boot (`nvram_boot_cabinet()`), the enhanced mode declares
  the cabinet of TD2 JAA/AAA and GTI Club 2 JAB, with the K-type force-feedback motor and a
  handbrake, in every version (`enhanced.cabinet`).
  - The cabinet flags are in a header block of the NVRAM: the big-endian 16-bit words from
    `0x10` to the checksum word `0x80`, included, sum to `0xFFFF` (both games). `0x74` is MOTOR
    TYPE (0 not installed, 1 K-TYPE) and `0x78` the handbrake: `00 01 01 01 00 02 01` in TD2 EBB
    and GTI Club 2 EAA, `01 01 01 01 01 02 01` in the deluxe versions. The version code just
    before (`GKA41-EB`, `GEA41-JA`; `GK941`, `GE941`) does not override them: the game keeps
    the flags it finds.
  - A handbrake needs its calibration, which the first-run calibration (the cabinet as it is)
    does not make on the plain versions: where the handbrake flag was 0, the values the deluxe
    versions get are written into the option block (TD2 `0xD0`, `0xD6`, `0xDA`; GTI Club 2 four
    bytes earlier), and the option checksum is fixed. With the flags the calibration area is
    byte for byte the deluxe versions'.
  - Checked headless, in races driven by `RT_INPUT`: TD2 EBB and GTI Club 2 EAA write the motor
    (517 and 27–58 changes, none without the flags; TD2 JAA 532, AAA 507, GTI Club 2 JAB 1132),
    and a handbrake pulled at 50 s makes the race differ from 50 s on, while with the plain
    cabinet the two runs stay identical.
  - The motor is still unused in play (no wheel or rumble output yet). The classic mode keeps
    each version's own cabinet, and TEST MODE (locked in the enhanced mode) never runs the
    motor test there.
- **Hidden captions:** `enh_on_frame()` runs at every published frame, on the guest thread. For
  each `blank_strings` entry, if the RAM still holds the original text, it writes a NUL at the
  first byte, so the game draws an empty string. The check repeats every frame, which also
  covers a reload of the module.
  - Thrill Drive 2: `0xB8EE8` "FREE PLAY".
  - GTI Club 2 JAB: `0xBAEA0` "FREE PLAY", `0xC1B30` " PRESS START BUTTON".
  - GTI Club 2 EAA: `0xBAEC0` "FREE PLAY", `0xC1B50` " PRESS START BUTTON".
  - Only these exact strings are blanked. The TEST MODE strings ("PRESS START BUTTON =
    CONTINUE", the FREE PLAY option name) and "PRESS START BUTTON TO DECIDE" are separate.
  - `RT_ENH_BLANK="addr:text,…"` blanks extra strings at run time, to find new ones.
- **TEST MODE locked:** the frontend does not pass Test, Service and Coin to the game. Scripted inputs
  (`RT_INPUT`) still reach every port, so the scripted passes and the tests keep working.
- **Attract detection:** the hook `attract` sits on the free-play branch of the credit display.
  That routine is shared by the games (TD2 `0x7DD40`, GTI Club 2 JAB `0x61B4C`, EAA `0x61B70`),
  and the game calls it only while no game is in progress. It does not run during the Konami
  logo (about 4 s), so the menu allows a 300-frame gap. A RAM diff between attract and play gave
  no clean mode variable, which is why the hook is used instead.
- **Attract menu** (Thrill Drive 2, GTI Club 2): START GAME, EXTRA, MULTIPLAYER, OPTIONS (GAME,
  SOUND, DISPLAY, CONTROLS), SUPPORT, QUIT, in a compact panel at the lower left. SUPPORT (it was
  CREDITS) shows the CREDITS page, ending with SUPPORT and BACK; SUPPORT there: the menu, on the main thread, leaves the
  URL (`SUPPORT_URL`, the GitHub Sponsors page) for the frontend, which opens it with
  `SDL_OpenURL` (`enh_take_url`).
  - The frontend draws it over the frame (`enh_draw_overlay`) with the game's own font, and
    sends the actions (`enh_menu_action`). While the menu is on screen the game gets no input.
  - START GAME holds START for 12 frames. This is done on the guest thread (`menu_tick`), so it
    also works headless. The menu stays hidden until the game has started; if START is ignored,
    it comes back after 4 s.
  - The font is the A8 texture of the attract captions ("PRESS START BUTTON"). It sits in VRAM at
    `0x6E400` and comes from `game/mdldata/COMMON_tex.zin` at `0x6A0C0` (identical in JAB and EAA). It has
    three sizes on fixed grids (24×40, 16×32, 12×24) with proportional glyphs, and holds only
    uppercase letters and punctuation. `enh_init` measures the ink width of each glyph.
  - Thrill Drive 2 uses its stencil font: two A8 textures (VRAM `0x6C000` and `0x7C000`), from
    `game/gldata/VRAM_tex.zin` at `0x14` and `0x10024`. It is one size on a 32×48 grid, with digits,
    A–Z, a few symbols and kanji, drawn at scales 0.85, 0.6 and 0.45 with bilinear sampling.
  - Found by logging the textures used on the WARNING screen (`RT_VOODOO_TEXLOG=1`, which now
    prints timestamps) and dumping the VRAM (`RT_VOODOO_VRAMDUMP=path:frame`).
  - GTI Club 2's letters texture has no digits. The digits in the same style (the SELECT A CAR
    countdown) are a second texture of the same file (VRAM `0x5E400`, file offset `0x5A0B4`), with
    rows matching the three letter sizes; the profile loads it as a second page.
- **Port settings:** `<binary>_enhanced_settings.ini` next to the executable (`--settings FILE`
  to override), with `fullscreen` and `show_fps`, and the window position and size
  (`window_x`, `window_y`, `window_width`, `window_height`). The classic mode has its own
  `<binary>_settings.ini`, with the window only, as each mode has its own NVRAM.
  `filtering = 1` (FILTERING DISABLED) clears the magnification filter bit (bit 2) of textureMode
  in `rasterizer_params::compute`, once per primitive, so the per-texel code is MAME's and
  ORIGINAL is bit-identical; the GPU renderer takes the texture modes from the same parameters.
  It also scales the picture to the window with nearest sampling (`SDL_ScaleModeNearest`, or
  `GL_NEAREST` on the render target in `gpu_gl_frame`). The option was removed in 0.20.0 and came
  back on request (issue #27) as FILTERING, ORIGINAL / DISABLED.
  These are options of the port, not of the game; the game's settings stay
  in its NVRAM. The OPTIONS page edits them (left and right, or OK), and the frontend applies
  the display mode. F11 also updates the setting.
- **Game settings (NVRAM):** the TEST MODE options are a block of the NVRAM with a checksum.
  The big-endian 16-bit words from `nvram_options.start` up to the checksum word, included, sum
  to `0xFFFF`. The block is TD2 `0x88`–`0x125` and GTI Club 2 `0x84`–`0x121` (JAB and EAA); the
  rule also holds on the dumped NVRAMs.
  - The fields were found by changing one TEST MODE item at a time and diffing the saved NVRAM.
    START steps a value; START held with SHIFT UP or SHIFT DOWN changes a volume.
  - TD2 fields: difficulty `0x8F`/`0x90`/`0x91` (0–7); `0x88` bits 7–6 language (1 English,
    2 Italian: JAPANESE is not offered by EBB), bit 5 speedometer, bit 2 record saving;
    `0x89` currency (0 Japanese yen, 1 U.S. dollar, 2 U.K. pound, 3 euro, 4 lire, 5 H.K. dollar;
    6 and 7 break the boot); `0x94` bits 6–5 attract sound (0 all the time, 1 once every 4 cycles,
    2 complete off; the EBB and AAA starting NVRAMs have complete off, `0xC3` and `0xCA`, and the
    port sets all the time after the first-run calibration; JAA's has all the time, `0x94`) and
    bits 4–0 music volume (0–30); `0x95` bits 7–3 effects volume;
    `0x97` bit 6 music in game, bit 5 scream, bit 4 siren.
  - TD2's scream (issue #37: far louder than the other sounds): sound command `0x00170000`,
    sent through `0x4B448` (= `0x9A0040`, the sound module's queue of 64 words, `0x9A0208`). The
    attract sends it at `0x5F538` only while `0x97` bit 5 is set (SCREAM IN ATTRACT MODE, read by
    `0x7392C`); a race at `0xAA8E8` and `0xAA908`, always. OPTIONS → SOUND → SCREAM is that bit,
    and in the enhanced mode the hook `sound_cmd` (`0x9A0228`, the command stored at r4 + r5 and
    the next index in r0, not yet stored) leaves the index where it was while the bit is clear,
    so the queue never reads it (profile `enhanced.sound_mute`: `cmd`, `nvram`, `bit`). Only
    sound commands pass there, a few dozen a second. Found by logging the queue's commands
    (`RT_BP=9a0040` in an `RT_TRACE` build) with the bit set and clear.
  - GTI Club 2 fields: difficulty `0x8A`–`0x8D` (TOWN, COAST, MOUNTAIN, PROMOTION); `0x84` bit 5
    speedometer, bits 4–3 motor power, bit 2 record saving; `0x85` bit 7 promotion mode (on by
    default in both modes: set after the first-run calibration; ver EAA's starting NVRAM already
    has it), bit 6 Internet ranking, bits 5–4 bonus credit; `0x90` bits 6–5 attract sound and bits 4–0 music
    volume; `0x91` bits 7–3 effects volume; word `0x92` bits 8–7 voice language (1 English,
    2 Italian); `0x93` bit 6 music in game.
  - The profile's `game_options` lists what the OPTIONS pages show: `page` (game or sound),
    English and Italian `label`, `addr`, `size` (1 byte or 2 for a big-endian word), `shift`,
    `bits`, `min`, `max`, `step` (default 1: Jurassic Park III's continue time runs 5-30 by 5,
    its bullets 4-8 by 2; numbers only), English|Italian `values` (or a named set, or none for
    numbers), and `language` on the field the menus follow.
- **Applying:** the game reads its settings only at boot. Changing them live does nothing: a
  language poked into the NVRAM during the attract mode shows no effect, and neither does
  leaving TEST MODE through GAME MODE. So on leaving OPTIONS with changes, the guest thread
  writes the staged fields, fixes the checksum, saves the NVRAM file and asks for a restart. The
  frontend then leaves its loop, and `main` re-executes the program with the same arguments.
  macOS does not reactivate the re-executed program, so `main` sets `RT_RESTARTED` and the
  frontend raises the new window (`SDL_RaiseWindow`, with the `SDL_FORCE_RAISEWINDOW` hint that
  SDL3, under sdl2-compat, needs to activate the app).
  Headless runs stop instead (`RT_NVRAM_POKE="seconds:addr=value"` pokes bytes for tests).
- **Fast boot:** until the attract hook first runs (60 emulated seconds at most) and while
  applying settings, `enh_turbo()` makes the frontend skip real-time pacing and drop the audio,
  and the overlay covers the screen with LOADING or APPLYING SETTINGS. The boot to the attract
  mode takes 2–3 s instead of 10–20.
- **Pause** (Esc, or the gamepad's Guide button, during a game; `enh_escape()`):
  `rt_pace_vblank` holds the guest thread at the next vblank while paused, so virtual time,
  timers and the RTC stop with it. The audio callback outputs silence. The frontend redraws the
  overlay every loop over the last game frame, so the pause menu responds while the game is
  frozen.
  - RESUME continues. MAIN MENU returns to the attract mode the way a cabinet does. TEST opens
    TEST MODE; after 12 s the script moves to GAME MODE (profile `test_menu_game_mode`: TD2 EBB
    and GTI Club 2 EAA 13; GTI Club 2 JAB and TD2 JAA and AAA 12) and presses START; it ends when the attract hook runs again.
    The buttons are SHIFT UP (one item) and START (select) unless the profile's `test_menu_keys`
    says otherwise (`step` and `select`, each `[port, mask]` of IN3 or IN4): Jurassic Park III
    moves up with 1P START (from I/O CHECK one press wraps to GAME MODE) and selects with the P1
    trigger.
  - The whole return runs fast-forwarded behind the loading screen: about 25–30 emulated
    seconds, a few real ones. While it runs, the enhanced layer owns IN3 and IN4
    (`enh_inputs_owned()`), and the frontend does not overwrite them.
  - If the attract mode is not back within 60 s, the program restarts instead.
- **Rankings name entry:** on a cabinet the steering wheel picks each initial and a pedal
  confirms it. In the enhanced mode the keyboard types it (`SDL_TEXTINPUT`, so the keyboard
  layout is followed; SDL's text input is on only during the entry, since on macOS it opens the
  accent picker on a held letter key, e.g. WASD while driving); Backspace is DEL, Enter is END, Left/Right step through the wheel, and the
  game's own confirmation (a pedal) still takes the letter shown, which keeps a gamepad usable.
  - Two hooks per game. `name_index` sits where the game has turned the wheel position into an
    index on its wheel of characters; the hook replaces it with the chosen index (on the first
    call of an entry it adopts the game's, so the entry starts on the same letter).
    `name_confirm` sits on the result of the confirmation check (a pedal past 75%, or a button
    bit at `0x82C`), and the hook makes it succeed once per typed key. The game then does what
    it does on a cabinet: stores the letter and moves on, DEL steps back, END fills the rest
    with spaces, and the third letter ends the entry.
  - The frontend queues the keys (`enh_name_type`, `enh_name_step`), and the guest thread takes
    one typed key per call. The entry counts as active while `name_index` ran in the last 10
    frames; meanwhile printable keys, Left/Right, Backspace and Enter do not reach the game
    (WASD, E/Q, Space and 1 would otherwise steer, shift, brake or press START), and the steering is held at
    the centre.
  - Thrill Drive 2 (EBB, JAA, AAA: same addresses): wheel `A–Z 0–9 . space DEL END` (40
    entries, clamped). `0xB5874` maps the steering to the index, which leaves it in r4 at its
    exit `0xB59C4` and keeps it at `r31+0x34`, where the wheel on screen is drawn from (the hook
    writes both). The confirmation is r3 at `0xB510C`, after the pedal check `0xB59E4`. The entry
    (`0xB4FC8`) runs after the RESULT when the score ranks in the top 25.
  - GTI Club 2: wheel `A–Z 0–9 . & ? ! space DEL END` (43 entries; the index wraps around). The
    routine is `0x8388C` (EAA `+0x24`): the index is in r24 at `0x839B4` (EAA `0x839D8`), the
    confirmation in r3 at `0x839F8` (EAA `0x83A1C`), after the pedal check `0x84350`. It is part
    of the ranking screen (`0x832CC`, mode 0), and asks for a name when the race result flag
    (`+0x18` of the structure at TOC `0x6EC`) is set.
  - Tested headless on Thrill Drive 2 EBB (a forced ranking, `RT_ENH_MENU` `name=` actions);
    GTI Club 2 needs a finished race, which scripted inputs cannot drive.
- **Italian typos (Thrill Drive 2):** the Italian texts are A8 textures (`VRAM_I_tex.zin`,
  eight 256-wide pages, loaded at boot to VRAM `0x295300` + 0x10000 per page), and four have
  typos: "per Tasmissone Maniale" (car select), "Ostruzione a veicolo di emargenza", "Costo
  totale Dei danni" and "ORA ANALIZZIAMO LA TUA TECNICA ." (results). In the enhanced mode
  `text_fixes` rebuilds those rows in VRAM from letters of the same texture: the r of "per"
  and the i of "Tasmissone", a u from the n of "Maniale" turned by 180 degrees (the lines
  above have u, in a larger size), the second e of "emargenza", the d of "danni" (as wide as
  the D), the full stop moved left. "per Trasmissione Manuale" is two letters longer and the
  game draws columns 0–206 only, so its spaces are 2 pixels narrower and the line is squeezed
  by about 4%.
  - Every 16 frames the band's CRC-32 is compared with the original's; on a match the band is
    rebuilt (with the renderer idle). The game's pixels never leave the game: the profile holds
    only coordinates and CRCs. The other Italian texts read correctly; the accents are
    apostrophes ("velocita'"), as the font has none. The classic mode keeps the originals.
- **Wheel selects (course, transmission, colour, scene):** these screens take the choice from the
  position of the wheel, in zones of the steering range, so with a key the choice springs back to
  the centre one as soon as the key is released. In the enhanced mode the selection steps instead:
  ← → (A D, the D-pad, or the stick pushed to one side) move one choice left or right, and the
  frontend holds the wheel at that choice's position from the profile (`wheel_select`), ramping
  there as the keyboard steering does (when the screen starts, at once: a key held before the
  game reads the wheel, as Code One Dispatch's SCENE SELECT comes in, had steered to full lock,
  and the ramp back swept the choice to the end and back). The game still does the choosing, with its own sounds
  and animations; no game state is written.
  - Each screen has a hook that runs every frame of it; the screen counts as active while its
    hook ran in the last 10 frames, and each new one starts at the position nearest the centre
    (the wheel at rest). The hook names are resolved once, so `rt_hook()` only compares
    addresses.
  - Thrill Drive 2 (EBB, JAA, AAA: the same code at the same addresses): `0x828C4`, index at
    `r27+0x28`. Below −0x3E80 JAPAN, above +0x3E80 USA, EUROPE in between, with a hysteresis
    back to ±0x2710 (full lock ±0x7F80): positions −1, 0, +1.
  - GTI Club 2: the steering read at `0x8CAC8` (EAA `+0x24`), hook after it. Above −0x2000
    TOWN, down to −0x7000 COAST, below that MOUNTAIN; the centre and the whole right side are
    TOWN, so the positions are −1 (MOUNTAIN), −0.5625 (COAST), 0 (TOWN). A course not yet
    available falls back as on the cabinet.
  - GTI Club 2, transmission (`0x8C010`, steering read at `0x8C024`, EAA `+0x24`): at or below
    −0x2AAA MANUAL, otherwise AUTOMATIC (the default at rest): positions −1 (MT), 0 (AT).
    Thrill Drive 2 takes the transmission with the shift lever, so it needs nothing.
  - Xtrial Racing: every selection reads the wheel through `0x10B9D18`. It scales the steering
    (±0x7F80) to −1…1 and keeps the value until it moves by 1/128.
    - RACE SELECT (`0x10BD770`, hook `0x10BD7AC` after the read): below −2/3 CONTINENTAL,
      above +2/3 No.65536, ORIENTAL in between. Positions −1, 0, +1.
    - COLOR SELECT (`0x10BC95C`, hook `0x10BC9A0`): colour `int((x + 1) · 5 · 0.5)`, five zones
      0.4 wide. Positions −0.8, −0.4, 0, 0.4, 0.8.
    - CAR SELECT already steps, with its own auto-repeat (`0x10B9C00` left, `0x10B9DD0` right:
      every 14 to 29 frames, faster as the wheel turns further), so it needs nothing.
    - The music select takes the shift lever, a digital input, so it needs nothing either.
    - The profile's `wheel_select` may also hold a `note` key.
  - Checked headless: fixed wheel values give the expected choice on every screen, and each hook
    fires only on its screen. The key handling needs the SDL frontend. In Xtrial (enhanced mode,
    frontend range ±200): −200 picks CONTINENTAL and the first colour, +160 No.65536 and the
    last, +80 the fourth.
- **Texts:** English and Italian (`k_text`), chosen by the profile's `language` field. The menus
  switch as soon as the option changes. The fonts have no accented letters, so the Italian texts
  avoid them. A value too wide for its row falls back to the small font.
- **Fps counter:** the frames the game drew per real second, counted from the Voodoo buffer
  swaps (`voodoo_swap_count()`) over the wall clock. At full speed it reads 28–29 (the ~57.5 Hz
  display halved); on a host too slow for the game it reads less (per emulated second it would
  always read 29, since emulated time slows down too). A second without frames (pause) restarts
  the count. Counting distinct pictures would undercount static screens and fades. It is drawn with the small game font, on
  top of everything, also in play.
  - Frames dumped with `--frames` in enhanced mode include the overlay.
    `RT_ENH_MENU="seconds:up|down|ok|back,…"` drives the menu in headless tests (`name=TEXT`
    types in the name entry, `<` for DEL and `>` for END), and
    `RT_ENH_LOG=1` logs the attract/game transitions.

## 5b. Research: frame rate and rendering resolution

**Frame rate.**
- **The game paces itself.** It sends `swapbufferCMD` with vsync off and interval 0, about every
  34 ms, so its own main loop sets the 30 fps: one frame every two vblanks of the ~57.5 Hz
  display. The idle part of that loop takes about 64% of the CPU in a race (`0x45E1C` in GTI
  Club 2 JAB, found with `RT_PROFILE`).
- **Idle loop skipping.** That loop is the idle task's: the same routine in both games
  (`0x4C144`–`0x4C204` in Thrill Drive 2, all three versions; `0x45E1C`–`0x45EDC` in GTI Club 2 JAB;
  `0x45E40`–`0x45F00` in EAA). Each pass
  compares 6 state bytes with their previous values and calls the kernel for those that changed;
  the bytes are written by interrupts and other tasks, which run only at a time checkpoint. The
  profile's `"idle"` hint marks the end of a pass and the "work" addresses (a byte changed); the
  recompiler emits `rt_idle()` at the end of each pass (runtime/cpu.c). When the pass that just
  ended reached no work address and no checkpoint happened during it, the budget it took is the
  cost of a pass, and whole passes are charged at once, always leaving more than one to run: the
  slice then ends at the same instruction, cycle and register state as without skipping. Checked
  over scripted races of all five versions: final registers and every compared frame identical
  with `RT_IDLE=0` and without; about 40% less CPU time for the game code (enhanced mode, GPU renderer
  at 2X: Thrill Drive 2 7.1 s -> 4.0 s of CPU for 120 s of game). The hint carries the CRC-32 of the
  loop's code: a version whose code differs (or moved) ignores it, with a message from the recompiler.
- **`b .`:** a branch to itself (Xtrial Racing's kernel idle task waits for an interrupt that
  way) costs one cycle per pass and checks the budget after each, so the passes always end with
  the budget at exactly 0: the recompiler sets it to 0 at once, the same state and cycle as
  running them (checked on Xtrial's attract mode: frames and final registers identical).
- **The logic steps per frame.** A build with a CPU three times slower (`RECOMP_CYCLE_SCALE=3`)
  runs at 14–19 fps, and the race slows down with it: the lap time advanced 5.3 s in 10 emulated
  seconds. Only the countdown follows real time, because it counts vblanks.
- **So 60 fps is not realistic.** Running the frame loop every vblank would run the whole game at
  double speed, unless every per-frame constant of the physics were found and halved. Frame
  interpolation would need a geometry-level (GPU) backend.

**Research: frames in between, by interpolation** (GTI Club 2 JAB, 2026-11-19, 60 race frames).
- **The gl command list.** The game fills a list in RAM from `*0x2320` to the write pointer
  `*0x2328` (buffer up to `*0x2324`); `0x206E0` ends it with `0x49000000` and runs the dispatcher
  `0x210A8` on it (4 flushes a frame, ~25,000 words). A command word is an opcode byte and a
  24-bit argument; opcode n runs the 32-byte slot at `0x20720 + 32·n`. The dispatcher writes the
  Voodoo's command FIFO directly through BAR1 (`*0x2358`, an MMIO address).
- **Objects.** The 3D scene is pairs of `05` (load a 3×4 matrix: translation, then the 3×3
  rotation, 12 floats, modelview) and `38` (call display list N, the argument; the lists are in
  RAM at `0x190000`–`0x4C0000`). The player's car is several of them (the wheels have their own
  matrices). Between two frames every list number of the first reappears, but in another order
  and with repeats (trees, cars of the same model), so instances must be paired by position, not
  by order. `05` + `18` is inline geometry (vertices in the list) with a matrix; `0F` (colour)
  and `13` runs are the 2D layer.
- **Cost of drawing a frame again.** The dispatcher takes 1.1–1.6 M cycles a frame (~20% of the
  emulated CPU) and ~2 ms of host time with the GPU renderer recording (M4 Pro): each frame in
  between, made by running it again on frame N's list with interpolated matrices, costs about
  that on the guest thread.
- **What it writes** (RAM compared around the flushes): the gl state at `0x23DC`–`0x3460`, the
  FIFO pointer, bytes of the list it runs, its stack, `0xFFF000`–`0xFFFFFF`, and scattered bytes
  that are likely interrupts and other tasks run at the checkpoints inside it.

**Implemented: frames in between** (enhanced mode, GPU renderer, DISPLAY → FRAME RATE:
ORIGINAL, 60 or 120 FPS, 120 only with a screen that fast; `frame_rate` in the settings file,
0 / fps; the rates above 120 and MAX (the screen's refresh) were dropped, `RT_INTERP=1` or
`RT_INTERP=fps` still gives them; GTI Club 2 JAB and EAA, Thrill Drive 2
EBB, AAA and JAA, `runtime/interp.c`). The game keeps its 29
fps and its state; the display gets a picture for each vsync (or at most the rate chosen), each
the game's scene with every object moved to where it is at that moment, between two frames.
- **Thrill Drive 2** has a later gl library (225 functions against 196; the same in EBB, AAA
  and JAA, byte for byte). The flush is the same code (`0x20714`; its list ends with `0x50`
  instead of `0x49`), the swap the same logic over three buffers instead of two (`0x2A34C`),
  found by matching the instructions with the immediates masked; the state addresses the hooks
  read (`0x2320`, `0x2328`, `0x2350`–`0x2364`, all below `0x3500`) are the same.
  - **Names.** After a `05` matrix TD2 sets the material (`1d` vectors, `1e`, `32`, `30`, `47`,
    `2e`, `46`) and only then calls the model, `3b` + list number, 10 to 38 words on: the word
    after the matrix is nearly always `1d000008`, so every object had the same name and the
    pairing mixed road pieces, shadows and wheels (pieces flying, the near road missing, cars
    spinning). An object is now named by the first `3b` call with a small list number before the
    next matrix (`enhanced.interp.call_op` in the profile, `GAME_ENH_INTERP_CALL_OP`; GTI Club
    2 has none: the word after the matrix). 98.8% paired in a race.
  - **Code One Dispatch** (the profile's `interp`): its road pieces and other objects all call
    one list, `38000002`, after their matrix; the `26` command before the matrix tells them
    apart (`2600005f`, `26000060`…: a piece of road each two matrices), so such an object is
    named by the last `26` before it (`generic_call`, `name_op`; `GAME_ENH_INTERP_GENERIC`,
    `GAME_ENH_INTERP_NAME_OP`). With one name for all, neighbouring pieces were paired with
    each other, and gaps opened across the road showing the clear colour. Its units are about
    a tenth of Thrill Drive 2's (the pieces 99 apart), so `pair_dist` is 100
    (`GAME_ENH_INTERP_PAIR_DIST`, 12 by default): with 12 the traffic and the street lamps were
    left unpaired in fast turns and jerked. The traffic still left was far (2600 to 17000
    units), where the anchors carry an object 100 to 170 off: `pair_rel` 0.1 adds a tenth of
    the object's distance to the limit (`GAME_ENH_INTERP_PAIR_REL`, 0 by default, as the
    anchors' own 0.3). 81% paired with 12, 91% with the names and 100 (a Mac at 120 FPS,
    `RT_INTERP_LOG=4`, which lists each frame's leftovers with the nearest of their name, raw
    and carried by the anchors; `RT_INTERP_PAIR` overrides the distance, for tuning).
  - **Same name, same place.** Two of a name at one place (both faces of a sign) differ only
    by how they turn: the pairing cost adds how much the 3×3 turned (after the anchor's motion,
    over the model's scale, up to 8 for a half turn, weight 1 unit²), which breaks those ties
    without overriding the distance.
  - **The picture shown.** In the sandbox every target is a shadow one, and the one shown was
    the last drawn: TD2 draws into a texture after its picture, so the frames in between were
    black but for a corner of clouds (Europe). The one shown is now the one drawn over the
    largest area in that frame in between (`run_targets`, `gpu_sandbox_show`). When the game starts loading (a new thread at 35 s of attract) a
  list run again called display lists the loader had already replaced: the library met an
  unknown command and called the kernel to abort, and the kernel switched threads inside the
  sandbox. Now anything in a sandbox that would leave it (a system call, an exception, a jump to
  no known code, the budget spent; `sandbox_stop` in `runtime/cpu.c`, budget 2^31 cycles)
  unwinds the generated code back to `run_frames`, which drops that game frame's frames in
  between (`stopped` in the `RT_INTERP_LOG` line): 3 in 90 s of TD2 attract, none in GTI Club 2.
  Replaced lists can also run on the CPU without a fault and send the Voodoo packets no list of
  the game makes: Jurassic Park III closed after the pterodactyl stage (frame rate 120) on MAME's
  `fatalerror` "aux buffer stride (2406) differs from color buffer stride (1)". In the sandbox
  (`emu_shim::g_fault_throws`, set by `voodoo_sandbox`) `fatalerror` throws `emu_shim::fault`
  instead of aborting; the bridge's entry points (`SANDBOX_GUARD`: register, LFB and I/O
  accesses, `voodoo_load_state`, `voodoo_show_between`) catch it and call `rt_sandbox_fault`,
  which stops the sandbox as above (its next call or budget check unwinds); the drain when the
  sandbox ends catches it too, then `restore` puts the device back. The log says `voodoo, frame
  in between not drawn:` and the message (5 at most). A `try` costs nothing while nothing is
  thrown; outside the sandbox `fatalerror` still aborts.
  With `RT_INTERP_CHECK=1` 60 s of TD2 attract (and of GTI Club 2) and a scripted TD2 race
  (`RT_ENH_MENU`, `RT_INPUT`: START presses, full throttle, swerves) keep the RAM and the VRAM
  identical before and after; 98% of the race's objects paired.
- **Kept at each flush** (hook `interp_flush`, `0x206E0`): the list words and the gl state
  `0x2000`–`0x3500`; at the frame's first flush also the Voodoo's state (`gpu_keep`: the items
  MAME saves in a save state, kept as memory ranges by `device_t::save_item`, 11,875 bytes).
- **Pairing** (at the swap, hook `interp_swap`, `0x28890`, before the swap registers are written):
  each `05` matrix of the frame, named by the command after it (`38` and its display list, `18`
  and its header), is paired with one of the same name in the previous frame. Positions are in
  view space, so a turning camera moves everything (the car select's carousel turns 7.5° a game
  frame: far objects move 10–30 units), and objects of the same name a unit or two apart (the
  four wheels of a car, a row of posts) swap places with the nearest one; the list's order does
  not hold either (the game sorts it, the wheels change places in it). So the previous position
  is carried forward by the motion of a rigid neighbour, an **anchor**: an object whose name
  occurs once in each frame (its pair is certain, ~40–50% of them) and whose own matrices give
  its motion, A_now · A_before⁻¹ (the 3×3 is stored by columns): the camera's for the scenery,
  the camera's and the car's for a car's wheels. Each candidate is scored by its distance after
  being carried by either of the object's two nearest anchors, or as it is (whichever is
  closest), within 12 units; the closest pairs of each name go first. Groups of the same name
  come from sorting both frames by name (`qsort`), so the cost is tens of µs a frame. On the car
  select's frames the pairs match a rigid fit of the camera's motion exactly; the old nearest
  pairing left a third of the scene unpaired while the carousel turned and swapped wheels even
  with the camera still (the "wheels moving strangely"). Between two matrices the 3×3, as the
  linear map L it is (stored by columns), is split as L = R·S, a rotation after a stretch (polar
  decomposition: the models carry a scale), the rotation taken along the shorter arc and S
  linearly, so each model axis keeps a length between its two; mirrored ones (the wheels of one
  side) have a column negated first. The first version split the transposed matrix: the same for
  a rotation times a uniform scale (all of GTI Club 2's cars), but a model squashed along one axis
  (Thrill Drive 2's shadows on the road, `1d000008`, thousands a race) swelled and sheared
  halfway when its car turned or rolled over: dark spikes around crashed cars. A matrix that
  flattens (`flat`: its determinant under 1/1000 of the product of its columns' lengths, which
  bounds it) is blended linearly instead: Jurassic Park III squashes the dinosaurs' models onto
  the ground along the light for their shadows, and two such flattenings along slightly
  different directions (the camera moved between the frames) gave a stretch that was no longer
  flat, so in the frames in between the shadow stood up in black spikes over the crates and the
  scenery (the exact test, a determinant of 0, never met them). Found on the attract's T-rex
  (frame 13215 of a GPU capture): the frames in between drew 24 triangles of the shadow texture
  above the horizon, none with the skins' vertices left as they were, none at t = 1. A `05` word is a
  matrix only if its 12 words are 0 or floats between 1e-19 and 1e12 (`matrix_like`): TD2's 2D
  pictures in the lists have `05` bytes. With less than half of the objects paired (a cut, a new
  screen), the frame is shown as it is.
  - **Renamed objects** (`pair_renamed`): a model can change its name between two frames, as
    GTI Club 2's traffic changes its level of detail coming closer (at frame 336 of a logged
    race a car's four wheels `380005ad` became `380005aa`, and its part `380005ac` five parts
    `38000597`–`3800059a`, `380005ab` sharing its matrix). Unpaired, they stayed where the game
    frame puts them while the rest of the car moved on: a jump of a frame's motion, about a metre
    for a car coming the other way (the user saw the traffic "glitch by a few centimetres", gone
    with FRAME RATE ORIGINAL). The leftovers of f are now paired with the leftovers of p of the
    same command byte, by position (within 2 units) and orientation (`turn2` under 0.1), each
    carried by the motion of its three nearest paired objects (the rest of the car), the closest
    pairs first; one still left takes an object of p at its very matrix (within 0.05: a split
    part). Only the leftovers are scanned, a few a frame. Not across a cut.
- **When** (`schedule`): the moment shown runs behind the game by D, the game's frame interval
  (smoothed) plus one vsync plus 4 ms, so both ends of a stretch are known before it is shown and
  the pictures are drawn before their time. The vsync: the frontend takes the lists once a vsync,
  when a swap returns, so with 4 ms alone a frame due at the vsync after its game frame reached it
  too late and was never shown. At 60 Hz (Windows reports from a ROG Ally and a 60 Hz desktop, and
  on Linux with a swap repeated three times on a 180 Hz screen) 36 frames a second of 60 were
  shown, 1 or 2 vsyncs apart; now 60, all 1 vsync apart, and 120 FPS at 180 Hz all 2 apart. At swap N the frames of the stretch N−1 → N are drawn, one for
  each display time in [S(N−1) + D, S(N) + D) (S = the swap's emulated time), at t = (time − D −
  S(N−1)) / (S(N) − S(N−1)). Display times are the vsyncs the frontend measures (`vsync_tick`: the
  time each buffer swap returns and the median of the last 31 intervals, converted to emulated
  time with the pacing's clock, `interp_set_display`), or a grid at the chosen rate if lower.
  Measured, not taken from the display mode, they follow the screen the system syncs the window
  to (the one holding most of it); `SDL_WINDOWEVENT_DISPLAY_CHANGED` starts the measure again.
- **Drawing them** (`run_frames`), outside the emulated time: `rt_sandbox_enter` grows the slice
  and the budget by the same amount, so `rt_now()` stands still and no checkpoint comes (no
  interrupt, no device event); the guest runs on the RAM write-protected, one guard per swap for
  all the frames (the RAM's guard, below: the pages the gl library writes are put back afterwards;
  where it cannot be had, a copy that `g_ram` points at instead). For each frame the device goes back to the state of the first flush with its
  command FIFO empty where the library writes next (`command_fifo::restart`), then each flush runs
  from its own gl state, except the FIFO words `0x2350`–`0x2363`, which carry on. The device is
  never busy in the sandbox (`m_sandbox_eager`): every packet runs as it arrives (with the time
  standing still, a busy device let the library go round the FIFO over packets not run yet). The
  draws go to a shadow render target (the buffer offset with bit 31 and the slot in bits 24–28;
  twice the frames of a game frame, one depth buffer for all), `CMD_SHOW` names it with its
  display time, and the list goes to the frontend at once (`gpu_handover`). The device's PCI
  interrupt is kept from the guest; the device, the FIFO's VRAM, the CPU context and `g_ram` are
  put back at the end.
- **Showing them** (`gpu_gl_frame`): the lists this vsync's picture needs run before it
  (`run_due`: up to the last one holding a frame due by then; without frames in between, all of
  them), the rest after the swap, up to the first frame for a later vsync (`run_ahead`). Queued
  before the swap, that frame drawn ahead made the swap wait for it too. The GPU runs the
  commands in order, so a frame ahead queued after one swap still weighs on the next: the
  vsync where a game frame arrives carries the game's lists and the next frame in between (at 6X
  on a Radeon RX 9070 XT 2.5 ms and 4.8 ms of GPU time, against 5.5 ms for a vsync at 180 Hz),
  and 6X at 120 FPS on a 180 Hz screen still misses a vsync in four or five; 5X misses none
  (it missed 3–6 a second before). Drawing it one vsync later would need a vsync more of
  latency. The frame shown: at each vsync the latest frame due by then, the line being
  halfway to the vsync after (`vsync_tick` returns the next vsync plus half a period): the
  frames' times fall on the measured vsyncs, and with the line on the vsync itself a swap
  returning a little late or early moved a frame to the next vsync (one shown twice, the next
  skipped). The lists taken from the device wait in a backlog and run in order until one
  holds a frame for a later vsync: the frames of a game frame arrive all at once, and run
  together (five pictures in one vsync at 4X) they missed the next vsyncs (MAX gave ~120 at 4X
  on a 144 Hz screen, 144 at 2X). With no frame for a tenth of a second
  (switched off, paused) the displayed buffer again. The real
  buffers are never shown then: the game draws over them.
- **Cadence** (`schedule`): a rate below the screen's runs on every k-th vsync, k whole (the
  smallest with refresh / k at most the rate, 5% of slack): 120 on a 144 Hz screen gives 72, 60
  gives 48. Each game frame's frames continue the cadence from the last one (its vsync, rounded
  on the vsyncs measured). Before, the frames were 1/rate apart from the latest vsync: on 144 Hz,
  120 fell 1 or 2 vsyncs apart and 60 from 1 to 4, in a pattern that drifted with the game's
  frame against the screen, smooth for a second and uneven the next (a simulation of the
  scheduling: 504 gaps of 1 and 175 of 2 in 6 s at "120", all 2 after). `RT_FPS_STATS=1` logs
  each second the vsyncs, the frames shown and how many vsyncs apart.
- **Checking headless:** the frames in between need the GPU path, which a headless run has only
  with `RT_GPU_CAPTURE` (a capture past the end of the run, `file:999999:1`, records nothing).
  While capturing the software rasterizer draws too, but not in the sandbox (`gpu_soft_too`), as
  without the capture: it drew the frames in between into the real colour buffers there, and
  `RT_INTERP_CHECK` reported VRAM differences a window never has (Jurassic Park III's intro).
- **Checked** (`RT_INTERP_CHECK=1`, 60 s of attract and race at 60, 120 and 240 fps, up to 5,771
  frames in between): the RAM, the VRAM outside the FIFO and the device's state identical before
  and after. With the original matrices a frame in between is the real one, pixel for pixel.
  Captured at 120 fps (`tools/gpu_replay.cpp` writes the shown frames as `show_<µs>.ppm`): one
  every 8.333 ms, none missing.
- **Cost** (M4 Pro, `RT_INTERP_LOG=1`): ~1.6 ms of host time on the guest thread per frame in
  between (the gl library's work and the recording), so 2.5 ms per game frame at 60 fps, 4.5 at
  120, 5.4 at 144, 8.7 at 240; the GPU draws the scene once per frame in between.
  - **Where it goes** (issue #31: a Steam Deck at 60 FPS showed 6–10 frames a second twice, the
    guest thread spending 400–500 ms a second on frames in between in a race; the swaps were on
    every vsync and `RT_GL_FINISH` changed nothing). A Voodoo has no geometry engine: the
    transforms are the gl library's, on the CPU, so a frame in between is CPU work up to the
    recorded list. Profiled on an M4 Pro (`sample`, headless with `RT_GPU_CAPTURE` past the end,
    `RT_INTERP=60`): in a TD2 race 2.3 ms a frame in between, of which the gl library ~17%, the
    device's FIFO, triangle setup and recording ~58%, the bus ~8%, the RAM copy ~6%. Three
    things in that were waste, and are gone (the captured lists and the frames byte for byte
    the same in TD2, GTI Club 2, Code One Dispatch, Jurassic Park III and Xtrial, classic too):
    - the fog table (~23% in TD2, GTI Club 2 and Jurassic Park III; Code One Dispatch has none):
      `gpu_triangle` built the 256 words at every fogged triangle, hashed them and compared
      them with the row found. The row is now kept with a copy of the 64 + 64 bytes it was made
      from, and reused while they compare equal and the row was not reused since (`lut_row::gen`);
    - `gpu_resolve` from each textured triangle (~10% in TD2): with any target dirty, and the one
      being drawn always is, it went through all the targets twice. A TMU now skips it when the
      last one over the same range found nothing and `resolve_gen` has not moved: it moves when
      the target drawn changes (the others' state only changes then), when a resolve copies one,
      and at `gpu_forget` (the shadow slot). One that found something runs again the next time,
      as before (in a frame in between each finds the latest target left);
    - the MMIO log check (~5%): a call reading the clock at every MMIO access with the log off;
      now one test of `g_mmio_log` first.
    Measured, `RT_INTERP_LOG=1`, two runs each: TD2 race 2.27 → 1.54 ms (−32%), GTI Club 2
    attract 1.68 → 1.16 (−31%), Jurassic Park III 0.96 → 0.69 (−28%), Code One Dispatch 0.73 →
    0.69 (−6%). The real frames go through the same code.
  - **The RAM's guard** (after 0.24.4; the Deck then showed ~310 ms a second on frames in
    between in a race, ~3 frames a second twice): the 16 MB copy of the RAM at every game frame
    was the biggest single item, 16% of a frame in between in a TD2 race (`sample`, `RT_GPU_BENCH`,
    `RT_INTERP=60`). A sandbox writes ~20 pages of 4 KB of it (the lists ~11, the gl state, the
    stack; measured over a TD2 attract). Now `run_frames` write-protects the RAM (`mprotect`,
    `VirtualProtect`); the first write to a page faults, the handler (`SIGSEGV`/`SIGBUS` with
    `SA_SIGINFO`, a vectored handler on Windows) keeps the page as it was in `g_saved` (16 MB
    allocated, only the pages written are touched), opens it and lets the write through;
    afterwards the RAM is writable again and those pages are put back. Every fault in the RAM
    while the guard is on is the sandbox's: only the guest thread writes the RAM (the frontend
    files requests that the guest thread carries out) and nothing else runs in it meanwhile; a
    fault elsewhere goes to the handler there was before, or faults again unhandled. `g_ram` is
    allocated page-aligned for it (`mmap`, `VirtualAlloc`, zeroed like the `calloc` before).
    `RT_INTERP_COPY=1`, or no aligned RAM, or `mprotect` refused: the copy as before (a debugger
    stops at every fault: lldb's `EXC_BAD_ACCESS`). On the M4 Pro the copy's 16% becomes ~8%
    (`mprotect` of the 16 MB twice a game frame, the faults: a Mach exception turned into a
    signal is slow, and the copy is fast with this memory), 4–12% less per frame in between in
    TD2's attract (noisy, against `RT_INTERP_COPY=1` in the same binary); the Deck copies 16 MB
    slower and takes a fault faster. `RT_INTERP_CHECK=1`: the RAM and the VRAM the same after
    each sandbox. Against 0.24.4, the GPU captures (`RT_GPU_CAPTURE`, 40 frames) and the pictures
    `gpu_replay` draws from them, game frames and frames in between, byte for byte the same in
    TD2, GTI Club 2, Code One Dispatch and Jurassic Park III (the spinosaurus scene, with the
    shadows); Xtrial has no frames in between, and its headless runs differ from one to the next
    with the same binary (a counter at `0x1094`).
  - **The command FIFO, word by word** (then ~30% of a frame in between in TD2): the gl library
    writes each word through BAR1, and each paid the whole way. Now, all equivalent:
    `rt_mmio_w32` takes an aligned 32-bit write to BAR1 straight to `voodoo_lfb_write` (with the
    MMIO log off; what `hw_write` did there, a byte swap); `write_lfb` calls `prepare_for_write`
    only when it has something to do (`write_needs_prepare`: a stall, an operation pending);
    `gpu_mark` checks the page's bit inline (`m_gpu_dirty`) and calls `gpu_mark_pages` only for
    a page not yet written since its upload; `command_fifo::write` keeps what the last try found
    the packet at the head needs (`m_need`, valid while the head's index and word are the same),
    so a word that cannot complete it does not try again (most words are in the middle of a
    packet); `viper_voodoo` is `final`, so the bridge calls the device directly.
  - **The textures' lookup tables**: a texture switch asked `gpu_lut` for the row of its lookup
    (a palette, an NCC table, a format's fixed table), hashing its 1 KB and looking it up each
    time. `gpu_lut_texture` keeps the last 8 (pointer, row, the row's generation) and takes the
    row back while the pointer, the row's generation and the 1 KB (`memcmp`) are the same: the
    row `gpu_lut` would give (barring a 64-bit hash collision).
  - Measured (M4 Pro, TD2 attract, `RT_INTERP_LOG=1`, two runs each): 0.24.4 781 µs a frame in
    between, the guard 666, the FIFO 600, the lookups 556 (−29% in all; the guard's share is
    larger on the Deck). The captures and the pictures replayed, game frames and frames in
    between, byte for byte as 0.24.4's in TD2, GTI Club 2, Code One Dispatch and Jurassic Park III
    (the raptors at 44 s).
- **Not yet:** Thrill Drive 2 (its gl module is at other addresses, and its off-screen targets
  would need shadows too).
- **Effects built from the picture** (Xtrial's soft focus, TD2's motion blur) in a frame in
  between. Target keys carry the shadow bit and slot, and only their low 24 bits are the buffer
  offset (`TARGET_OFFSET`; the copy shader masks the key too):
  - A 2D blit takes as its source the target nearest below the address, the shadow one of the
    current slot first. Before, the first match in the hash table won, and that was the real
    target: the veil showed the game frame's picture, another scene over the frame in between.
    A target spans 512 rows of the VRAM and uses 384, so the first rows of the next buffer are in
    the previous buffer's span too. In the table's order, Xtrial copied pieces of the other buffer,
    in game frames too: a band of shrunk copies of the scene at the top, only with frames in
    between on, because the shadow targets changed the table's order.
  - A texture of a target drawn in an earlier picture is copied from the latest shadow target
    of that range, of any slot (`gpu_resolve`, `target_info::seq`). The game draws the veil from
    the target the previous picture built, so the veil of a frame in between is the one before
    it, as in the game, not the game frame's (wheels doubled where they were then).
  - The "other triangle of the quad" checks of the soft focus margins and of TD2's blur quads
    compare `gpu_frame_id()`, the swap count and the run in the sandbox. Before, every frame in
    between had the swap count of its game frame, so the margins and the blur were skipped.
  - Checked with `RT_GPU_CAPTURE` at 120 fps through Xtrial's attract mode and INSTRUCTION
    screen, `tools/gpu_replay.cpp` writing the frames shown: no band, the veil steady. The first
    pictures of a capture are darker at the margins, because the replay starts without the
    previous picture's snapshot. Without frames in between, the attract frame is identical.
  - Xtrial then lost its frames in between all the same (its profile leaves out the
    `interp_flush` / `interp_swap` hooks, so FRAME RATE is not offered). A truck's wheels,
    suspension arms and axles share the body's matrix and add local transforms: `09` an offset,
    `06` a 3×4 matrix, `0a` a scale. The game changes them every frame and `interp.c` does not
    interpolate them, so the wheels jerked around the trucks. Interpolating them for every object
    broke the track: the scenery uses `09` too, with world positions.
- **Pitfalls met:** reading the FIFO read pointer through MMIO in the hook changed the device's
  state (the game crashed later); the PCI interrupt raised by a run reached the guest when the
  flag was cleared before the last packets ran; matrices with a scale interpolated element by
  element collapse when they turn fast (the wheels lost their white walls); one copy of the
  displayed buffer per vblank skipped or doubled pictures (57.5 Hz against the screen's 60).

**Draw distance** (GTI Club 2, enhanced mode, fixed at 2X: `DRAW_DISTANCE` in
`runtime/enhanced.c`; `enhanced.draw_distance.table` in the profile: JAB `0x8C7718`, EAA
`0x8C7738`). It was a DISPLAY option (ORIGINAL, 1.5X, 2X, 3X); the user fixed it at 2X and
dropped the option (beyond 2X there is little more to see).
- **Where the levels of detail are.** A probe on the routine that emits a `38` (call a display
  list, `0x3FF24`), logging the list, its caller and the view distance of the matrix before it,
  showed on the course select's approach to the roundabout pairs of lists swapping to the number
  one lower as the camera came close (`0x773`→`0x772`, `0x7E4`→`0x7E3`...), each at its own
  distance (81, 91, 101, 140, 166 units). The models are 16-byte records (flags, radius, list
  number); an object's draw item (`+0x74`) points to the record of its current level.
- **The course's scenery** (in RAM after loading, `*table`): a header (size, block count, block
  pointers). A block: centre x, z, radius, the distance it is drawn to, a 16-bit group count and
  the groups' offsets (halfwords from block + 16). A group: the distance it is drawn to, centre x,
  z, radius, per level of detail the distance up to which it is used, then its objects (7 words:
  position, two angles, a pointer to the model record). The distances are round floats whose low
  16 bits carry counts (levels per group, objects per level). Blocks with distance 0 are another
  kind (23 in each course; left alone). The course select has 30 blocks, the town race 81, with
  detail distances 40–350 and drawn distances 110–450.
- **Scaling them.** The game reads these distances at every frame, so `draw_distance_tick`
  multiplies them in place once a course's data is valid (the header's block pointers inside its
  size), keeping the low 16 bits: with only 4 kept, 1.5X and 3X changed the counts and the game
  walked the data askew (a dispatch miss at the course select; 2X and 4X change only the
  exponent). A word it scaled marks the data: a new course, or the same loaded again, is scaled
  again. Nothing is done per frame otherwise.
- **Checked** headless (attract over three courses, the course select and a race, JAB and EAA):
  no fault, the same frames per second; with 2X the roundabout keeps its detailed lists for the
  whole approach. The frames differ only in the distance (a few hundred pixels at 1X), the
  objects drawn grow by 5% at 2X and 7% at 4X (fog and the other blocks limit the rest). The cars'
  level of detail is elsewhere (`0x64BE4`): unchanged.

**Rendering resolution** (`RT_VOODOO_FBSTATS=1`, 90 s of attract and race).
- **No read-back.** Framebuffer reads are only the boot-time VRAM test. The writes through BAR1
  are the command FIFO (VRAM 0x6xxxxx) and texture uploads.
- **GTI Club 2** draws only into two colour buffers (`0x6DE000`, `0x73E000`, double buffering)
  and uses no 2D engine.
- **Thrill Drive 2** also draws into three off-screen colour buffers (`0x4000`, `0x8000`,
  `0x15B000`), probably textures it renders itself (the rear-view mirror). It uses the 2D engine:
  about 80,000 screen-to-screen blits, which MAME's core leaves unimplemented (`TODO`; now
  implemented here, see "Motion blur" below), and about 3 million host-to-screen blits.
- **Triangle setup.** Most triangles come through the setup engine (CMDFIFO packet type 3), which
  derives the gradients from the vertices. Scaling the vertex coordinates by N therefore renders
  the same scene at N× resolution.
- **Approach.** Render the main colour and depth buffers into larger shadow buffers, with scaled
  vertices, clip rectangles and fast fills, and scan out the shadow buffer. TD2's off-screen
  targets and blits need care.
- **Cost.** About N² in the rasteriser, which takes ~80% of the host time. At 2× that is roughly
  2× real time on Apple Silicon; 3× is borderline.

**Implemented: scaled render targets** (enhanced mode, DISPLAY → RESOLUTION, N × 512×384;
`resolution` in the settings file: 0 = AUTO, 1–6). The Voodoo
core supports N = 1–6; the software renderer offers up to 2X (the rasterizer's cost grows as
N²), the GPU renderer up to 6X. 0.20.0 stopped at 4X, as 5X and 6X were too heavy on the GPUs
tried; on a fast one they cost little (Thrill Drive 2 attract at 21:9 on a Radeon RX 9070 XT, GPU
work per vblank: 2X 0.29 ms, 3X 0.53, 4X 0.61, 5X 0.79, 6X 1.08; the CPU time does not change),
so they are back for 4K screens (issue #22), AUTO still stopping at 3X.
- **AUTO** (the default; `enh_set_display`): the frontend reports the picture's height on screen
  in pixels (the drawable, letterboxed to the frame's aspect ratio) after the window is created,
  0.5 s after it last moved or resized (fullscreen included), and when the aspect ratio changes.
  N is the smallest scale whose 384·N lines cover that height, 16 lines of slack (1080 → 3X),
  at most 3X (`MAX_AUTO_SCALE`; 4X to 6X only when chosen) and the renderer's largest. The software
  renderer reports no height, so AUTO is 1X there. The largest GPU scale is 6, lower if `GL_MAX_TEXTURE_SIZE` cannot
  hold a 21:9 target ((512 + 2·199)·N wide).
- Settings written before AUTO had `render_scale`, always saved, 1 by default: 2 is kept as 2X,
  1 becomes AUTO.
- **Overlay.** With the GPU renderer the overlay layer is at most 768 lines high (as at 2X) and
  stretched over the picture: the game's fonts are low-resolution anyway, and a layer at 4X 21:9
  would be a 22 MB upload each frame while the fps counter is on.
- **Which buffers.** A colour buffer that has been displayed (`update_common` records the front
  buffer) gets a render target N× wider and taller in host memory, with its own depth buffer.
  TD2's off-screen targets, which it uses as textures (the rear-view mirror), are never displayed
  and stay in VRAM at the native resolution; they keep working.
- **Drawing.** Each draw call carries one state record, in uniforms; the vertex shader reads the
triangle record and hands it to the fragment shader as flat varyings (reading both per pixel cost
a quarter of the GPU time). The W iterator and the depth value are computed only where the draw's
modes use them. Triangles and fast fills aimed at a scaled target (`hires_scale_poly`) get their
  vertices, start position (`ax`, `ay`, now 32-bit) and clip rectangle scaled by N, and every
  per-pixel gradient (colour, Z, W, S, T) divided by N.
  - The start values move by −(N−1)/2N native pixel, so the N sub-pixels are centred on the
    native sample. Without it, the right edge of HUD sprites sampled past their last texel and
    wrapped to the other side of the texture (a one-pixel line next to TD2's rev counter).
  - The rasterizer measures every parameter from the whole pixel holding vertex A (`ax >> 4`).
    Scaled, that pixel is `floor(N·ax)`, which lies fx = `floor(N·ax) − N·floor(ax)` scaled
    pixels past the native one, a different amount for each triangle. The start values also
    move by fx/N (and fy/N) of a gradient, so every scaled pixel gets exactly the native value
    at its position. Without it, coplanar decals (zebra crossings, GTI Club 2's start line) got
    a slightly different depth from the road and flickered as the depth test flipped.
  - `poly_data` now carries the stride, the Y origin and the buffer size per polygon. Scaled
    polygons get a clip rectangle equal to their buffer.
- **Timing.** The triangle and fast-fill costs returned to the emulated pipeline are divided
  by N², so the emulated timing is that of the native picture. The first version did not, and
  GTI Club 2 crashed in the race when the Voodoo looked four times slower.
- **Display.** The display converts the scaled front buffer (`hires_frame`), and the bridge
  publishes that picture instead of the native one.
- **Overlay.** The enhanced-mode overlay is laid out in logical 512×384 units and drawn at the
  frame's scale (`g_ui`).
- **Scale changes** take effect at the next buffer swap; the scaled buffers are dropped.
- **Checked.**
  - The default mode is bit-identical to the previous build: 91 TD2 and 90 GTI Club 2 frames
    compared over attract and race.
  - Speed: 70 emulated seconds take 15.7 s at 2× on GTI Club 2 and 20.6 s on TD2, against
    about 7 s at 1×.
  - TD2's 2D host-to-screen blits act on VRAM only. Its screen-to-screen blits read a displayed
    colour buffer from its scaled render target (see "Motion blur" below).

**Motion blur** (Thrill Drive 2, `screen_to_screen_blit` in `voodoo_banshee.cpp`). In the attract
mode and on the CRASHED replay the picture used to fill with multicoloured noise; on a cabinet
those moments show a motion blur.
- After each frame the game copies the finished picture (the tiled colour buffer `0x6DE000` or
  `0x73E000`, 512×384) into four 256-wide textures, one line per screen-to-screen blit (ROP
  `0xCC`, `INC_Y_START`, the source row in the launch data, bottom row first): rows 383–128 of
  the left and right halves into `0x00C000` and `0x02C000` (256×256), rows 127–0 into `0x04C000`
  and `0x05C000` (256×128). It then draws them over the next frame as four quads (RGB565,
  texture × iterated colour 255, alpha blending with an iterated alpha ramping from 0 to 127,
  4×4 dither).
- MAME's core leaves screen-to-screen blits as a `TODO`, so the textures held stale VRAM, which
  the blending showed as noise.
- The implementation reads a tiled surface linearly with its stride in 128-byte tiles (the
  layout the 3D side writes), applies the ROP (pattern taken as 0), clips the destination and
  advances `dstXY` for `INC_X_START`/`INC_Y_START`.
- It works a row at a time with no temporary buffer: the destination is clipped once, then each
  row is a `memmove` for `0xCC` (any other ROP goes byte by byte, from four masks). Rows go in
  the direction the command gives, as on the hardware, so overlapping rectangles copy right. A
  blur frame (768 one-row blits) costs about 11 µs, against about 1 ms for a per-pixel copy
  through a buffer, which was the first version.
- **Widescreen** (`blur_quad` in `voodoo.cpp`). The textures hold the native 4:3 picture, so
  drawn as they are the blur would stop at the 4:3 edges.
  While copying, the blits also keep the source at full resolution, margins included
  (`m_blur_frame`, from the scaled render target), and record which source row each texture row
  holds. When the game draws one of those quads, and it maps the copy back one texel per pixel
  onto the same place (rows, columns, texture gradients checked), the quad is drawn there
  instead of being rasterized: the same arithmetic as the rasterizer (texture colour × iterated
  colour, source alpha / one minus source alpha with the iterated alpha, the same dither) at
  every scaled pixel, from the full-resolution copy, with a quad that reaches a 4:3 edge
  extended to the margin. So there is one blur, the game's, over the whole picture. It runs
  after waiting for the renderer, in drawing order (scene before, HUD after); the first triangle
  of a quad draws all of it and the second is skipped. Only the widescreen formats use it: at
  4:3, 1X or 2X, the rasterizer draws the quads from the textures, as on the hardware.

**Soft focus** (Xtrial Racing, `soft_tile` / `soft_quad` / `soft_margins` in `voodoo.cpp`,
`gpu_soft_margins` in `voodoo_gpu.cpp`, `TF_SOFT` in `gpu_gl.cpp`).
- After each frame the game copies the picture (`0x73E000`) in 128×64 pieces into one texture
  (`0x22CA00`) with screen-to-screen blits, and after each piece draws it, shrunk, as a tile of
  an off-screen target (`0x20CA00`): 64×32 tiles making 256×192, then 21.3×10.7 tiles making
  85×64 in the rows below. It then draws that target back over the whole 4:3 picture as two
  quads with alpha blending: 256×192 at about 62% (start alpha 158), 85×64 at about 13% (33).
  The frame, blurred, over itself.
- Every step samples bilinearly with its own offsets (the tiles map 1.992 frame pixels per target
  pixel from 0.746 on; the quads 0.497 target pixels per screen pixel from 0.248 on), so the blur
  is shifted by about 1.2 pixels and scaled by 0.99 against the frame.
- In widescreen the off-screen target holds only the 4:3 picture, so the quads stop at the 4:3
  edges. Margins blurred by a plain average of the frame left a visible step at the edges (the
  shift above), so the margins replay the game's chain instead:
  - `soft_tile` records each tile (a triangle into an off-screen target, textured with a frame
    copy of this frame): target pixel → frame column and row, through the piece the blits put in
    its texture (their column offset and source rows).
  - `soft_quad` takes a quad as one of those when its texture is a target built from tiles in
    this frame, after the frame was copied; affine; over the whole 4:3 picture; blending source
    alpha / one minus source alpha; no depth writes (it tests the depth at the near plane). Its
    texture coordinates give the target position of every screen pixel; the edge tile on each
    side gives the frame column of a target pixel (extended past the 4:3 edge), a fit over the
    tiles the frame row.
  - The game still draws the quad over the 4:3 picture, unchanged. `soft_margins` draws the
    margins: the target's pixels as bilinear samples of the full-resolution copy of the frame
    (`m_blur_frame`, read as the blits read it), sampled bilinearly at the quad's coordinates,
    times the iterated colour, blended with the iterated alpha, dithered. The target pixels it
    needs are computed once per quad on a small grid. It runs after the game's triangle is
    queued: waiting for the renderer before would release the texture state that triangle was
    set up with.
  - The GPU renderer does the same per pixel (16 reads of the snapshot of the frame, the one TD2's
    blur uses), with the depth test off.
- Checked headless (software, 16:9 1X): every frame identical in the 4:3 centre to the build
  without it; the left edge's step between columns gone (the jump between the last margin and
  the first 4:3 column is as large as between neighbouring columns).

## 5c. Widescreen (enhanced mode, DISPLAY → ASPECT RATIO)

4:3, 16:10, 16:9 or 21:9 (`aspect` 0–3 in the settings file), at 1X and 2X. The picture is
`512 + 2M` native pixels wide at 384 lines: M = 51, 85 or 199.

**The gl library's state.** Konami's `gl` module (the same code in both games, at different
addresses) keeps its projection and viewport at fixed low-memory addresses, found by searching
a RAM dump for 256.0/192.0 and following the code that reads them:
- two **projection slots** (current one: byte `0x3452` in GTI Club 2, `0x3460` in TD2). Slot 0
  is the 3D perspective (frustum ±0.14 × ±0.105 at near 0.2 in GTI Club 2), slot 1 the 2D
  orthographic projection (±256 × ±192). Each has six matrix terms at `0x26DC + 24·slot`, row 0
  first (e.g. 2n/(r−l)), and the frustum they come from, left, right, bottom, top, near and far,
  at `0x270C + 24·slot`;
- the **viewport**: x scale, x centre, y scale, y centre (256, 256, 192, 192) at `0x2940`
  (TD2 `0x2944`). Screen x = centre + scale · x_clip / w;
- the screen size as integers at `0x274C` (512, 384), which the library writes to the Voodoo's
  `clipLeftRight`/`clipLowYHighY`;
- the bounding-sphere culling (GTI Club 2 `0x281AC`) builds its six planes from the frustum.

**Widening (Hor+).** For a factor k = (512 + 2M) / 512, row 0 of each projection is divided by
k and the viewport x scale multiplied by k. The two cancel on screen, so every pixel stays where
it was, but the clip volume is k times wider; the frustum's left and right are widened k times
around their centre, so the culling matches. The game then draws the same picture plus what
lies to its left and right, at x from −M to 512 + M. The 2D layer, drawn through the same
transform, keeps its 4:3 layout in the centre.
- **Hooks** (`enhanced.hooks.gl`): `projection` after each write of a slot (identity, the two
  frustum commands of the command-list dispatcher, the library's init), `viewport` after the
  viewport API and the init. GTI Club 2 (JAB and EAA share the module): `0x213F4`, `0x21718`,
  `0x2178C`, `0x28C1C`, and `0x212E4`, `0x28E60`. TD2 (EBB, JAA and AAA): `0x217BC`, `0x21AE0`,
  `0x21B54`, `0x2A888`, and `0x215F4`, `0x2AAC8`.
- Each hook widens the values just written, once. A change of the option rescales what is
  already there by k_new / k_applied (`wide_tick`, every frame), so it takes effect at once.
- The emulated timing does not change: the frame rate stays at 29 fps in races. The attract
  demos drift slightly from the 4:3 run (more objects pass the culling, so the CPU does more
  work), but the game logic still steps per frame.

**Voodoo side** (`set_wide_margin`). The displayed colour buffers get render targets
(512 + 2M)·N wide, the same mechanism as the 2X resolution, also at N = 1.
- Native x maps to (x + M)·N. A clip rectangle that spans the whole picture (left 0, right ≥
  512) is widened to the margins; any other is moved by M.
- So a fast fill of the whole picture (a clear) fills the margins too. The game's clear colour
  then shows there wherever nothing else is drawn. Xtrial fills the screen yellow behind the
  doors before a game; the doors cover the whole 4:3 picture, so it never shows in 4:3. The
  profile's `enhanced.widescreen.black_fills` lists such colours (RGB, at most 4): in
  widescreen a whole-picture fast fill of one of them fills black (`add_black_fill`). Checked:
  the 4:3 centre is identical in every frame, and the margins are black instead of yellow.
- An untextured triangle spanning exactly x = 0…512 (the fades to a colour) is stretched about
  the centre to the full width, with its x gradients divided by k. The textured full-screen
  effects stay 4:3, except TD2's motion blur and Xtrial's soft focus, drawn over the whole
  picture (section 5b).
- The emulated cost of a draw is scaled back to the native 4:3 area (`hires_native_pixels`).
- A front buffer without a scaled target (no triangles since the option changed, or only 2D
  blits) is published enlarged and centred, so the frame size never changes from frame to
  frame; the frontend resizes the window only when the aspect ratio changes.
- The overlay is laid out 384 logical lines high, so the menus use the whole width.

**Speed** (Apple Silicon, GTI Club 2, 125 emulated seconds of attract and race): 1X 4:3 12.6 s,
16:9 14.6 s, 21:9 16.7 s; 2X 4:3 30.6 s, 16:9 37.3 s, 21:9 46.1 s.

**Floats scaled by k** (profile `widescreen.scale_x`, `GAME_ENH_WIDE_SCALE_X`): addresses of
game constants multiplied by k, with their values read from the module file when the config is
generated; `wide_tick` writes one only where it finds that value or the one it wrote, so not
before the module is loaded, and again after a reload. Jurassic Park III uses it for its light
guns (section 1).

**Known limits.** Elements that the original kept just off screen can show at the sides (TD2's
crash captions scrolling in). The in-car start camera of TD2 shows the edge of its cockpit
model. 21:9 has not been checked for missing scenery at the far edges, beyond the attract demos.

## 5d. Hidden and unused content

What the file names (section 3), a log of the files each run loads (`RT_CF_LOG=1`, after the
boot-time checksum pass that reads the whole image) and the code show. Attract mode and races
were run headless; the findings come from those runs and from reading the code.

**Both games**
- `system/prog.zin` is the kernel itself (identical to the boot block payload, `kernel.bin`).
- `copydisk/prog.zin` is a factory card duplicator. The kernel runs it instead of `fpga` and
  `game` when `0xd724` sees a second card (status nibble at `0xffe10002`); it copies the game
  card to the destination card ("too small destination card", "destination overwrite trigger
  timeout").
- The TEST MODE main menu has no hidden items. The SECURITY KEY / PCB / KEY / ORG / PRODUCTION
  MODE / DISTRIBUTION / RTC TIME SETTING screen (TD2 `0x5cf40`) belongs to the boot state
  machine's security key and conversion path ("PLEASE INSERT KEY", "CONVERSION SUCCEED");
  a normal boot shows only DEVICE CHECK (U57, U13), RTC OK and AWAKENING.

**Thrill Drive 2** (EBB; JAA and AAA have the same files)
- `game/comcar/cc_test.zin`: a test set of computer-car paths (2 paths; the real ones have 12).
  It is the fourth entry of the path table at `0xcf358` (Japan, USA, Europe, test), loaded by
  `0x62fcc` with the course index, but the road table at `0xcf318` has only three courses, so it
  cannot be reached.
- Car 53 was cut: `PCAR53_mdl` and `ECAR53_mdl` are identical 124-byte placeholders and
  `ACAR53_tex` is empty, and the game's car lists (`0xd1250`) stop at 12 cars (02, 03, 11, 12,
  13, 21, 22, 42, 43, 50, 51, 52; 50–52 are the secret ones of the car select).
- `game/gldata/EXAMPLE_mdl.zin` holds a single model, `dbg_cube`, with a 64×32 texture.
- `game/vram/include/f08x08-font.zin`: an 8×8 ASCII font, 8 bits per pixel, that nothing loads
  (only the 8×16 font is named in the code).
- `TITLE_I_tex` is empty (no separate title for Italian). The `PCAR*` models load on demand,
  not in a single-player game: the attract/game preload (`0x7f630`) lists only `ACAR`/`ECAR`
  and SELECT. They are probably the other cabinets' cars in link play (an untested guess; the
  HUD shows the cabinet's PLAYER number).

**GTI Club 2** (JAB; EAA has the same files)
- Unused title logos: `tHOTRUNNERS_tex` ("HOT RUNNERS – Racing in Italy") and
  `tITALIANO500_tex` ("ITALIANO 500"), next to `titleEA` (GTI CLUB 2), `titleUA` (DRIVING
  PARTY – Racing in Italy) and `titleJA` (Corso Italiano). Each is two 256×256 ARGB4444
  textures. Probably working titles.
- Orphan strings of a replay manager: "1P SHT1 & SHT2 .. SELECT DATA IMPORT", "2P SHT2 & SHT3 ..
  REPLAY DATA CLEAR", "ALL(FROM HERE) DATA OUTPUT", "Replay %2u", "-- Replay data is Vacant --"
  and `repdata000`–`003.brp`. No code references them (a scan of every TOC-based reference
  finds none), so the feature was removed and its texts left behind.
- The initials blacklist at `0x100c28` (KKK, IRA, GOD, …) is used by the name entry (`0x83c6c`).
- Roads: `CA` is the plaza where car and course are chosen (models in `CAB`, no rival paths),
  `CB` COAST, `CC` MOUNTAIN, `CD` TOWN (also the attract course). All eight cars are selectable
  (shift up for the tuned `T*` versions), so no car is hidden.
- Empty placeholders: `CA_mdl/tex`, `SKY2`, `SKY3`, `YST`, `TEST_tex`; `TEST_mdl` only points to
  the DEMO and KONAMI images.

Not covered: input combinations that could open a debug screen were not searched for in the
input code. The DIP switches are listed under "DIP switches" above; none opens one.

## 5e. Link play (multiplayer, `runtime/net.c`, `runtime/portmap.c`)

Both games link up to four cabinets for a race together (on a cabinet: a cable between the
boards' network jacks). The emulation carries that link over UDP, so up to four instances of the
port race together over the Internet. In the enhanced mode it is the MULTIPLAYER menu; it needs
no server and no setting on the joining side.

**The hardware and the games' protocol** (found statically; GTI Club 2 addresses, Thrill Drive 2
uses the same Konami link library).
- **K056230 "LANC"** at `0xFFE98000` (registers) and `0xFFE9A000` (8 KB RAM), IRQ through the
  EPIC. The RAM holds four slots of 0x400 bytes, slot n for NETWORK ID n + 1. Each completed ring
  cycle hands the CPU all four slots, its own included.
  - Registers: reg0 the node's own slot mask (written before each re-arm); reg1 the control
    (`0x00` ack, `0x6E`/`0x6F` the kick that starts a cycle, `0x6A` the re-arm); reg2 the status
    (bit 4: cycle done / IRQ pending, cleared by reg1 = 0); reg3 a mask of the slots received
    badly; reg5 = 1 the IRQ enable.
  - The driver is task 7 (`0x3DB54`). It is not lockstep: the game never waits for the network.
- **The packet** is the game's state struct (`0x7F5EB8`), sent every frame (`0x40A74`) and read
  every frame (`0x40BB4`): `"NWK"` and an 8-bit sequence (+3); a flags word (+4: bit 31 active,
  bits 27–30 the mode, 4 = game, 7 = error; bits 23–26 the substate; bits 18–21 the nodes it
  receives; bits 14–17 E, the race membership); the region byte (+0x12); the car's state
  (+0x14–0x87).
  - Validation checks only the magic, the region and the sequence: the same sequence for up to 4
    frames, then rejected; a jump of 1–4 accepted. A constant latency is therefore harmless.
  - A node counts as linked only if each of the two receives the other, held 29 frames.
- **NETWORK ERROR** (GTI Club 2 only; Thrill Drive 2 has no link-loss error): in the race setup
  and the race (mode-4 substates 8–11, check `0x8D968`) every member of E must send valid in-game
  packets; after 58 frames (setup) or 290 frames (race) of failures the game stops with error
  code 3, mode 7, sticky, "CALL ATTENDANT". Nothing drops a member during a race.
- **The NETWORK ID** is a TEST MODE option, read through a getter (`0x3DAF0`) by about 90 call
  sites; the driver takes its mask and slot at boot (`0x3DA34`). The TEST MODE item applies a new
  ID at once through `0x3E4FC` (Thrill Drive 2 `0x402B0`): it updates the game's copy and has the
  link task recompute mask, slot and watchdog.

**The emulation.**
- **A ring cycle** (`hw.c`: a kick, reg1 bit 0) calls `net_cycle()`, two per game frame: the
  node's own slot goes out, the peers' newest slots come in, the IRQ follows. reg3 always reads 0.
- **A star.** The host is NETWORK ID 1 and hands out IDs 2–4; the others talk to the host only,
  and the host relays each packet to its other members. Only the host needs a reachable port.
- **One frame per game frame.** The own slot goes out only when the game has changed it, so once
  per game frame and not at both cycles of it (the second copy was identical), plus once every 8
  cycles when it stays the same, to say the node is alive.
- **Datagrams:** data `"VPL2"`, then frames, each: sender ID, flags (bit 0: in the lobby, ready
  for a START), length, 32-bit sequence (one per frame; a frame sent again keeps it), then the
  slot with zero runs coded as 0x00 count (a race packet is a few hundred bytes). What goes to one
  node in one cycle travels in one datagram, up to 1200 bytes (no IP fragments; a frame longer
  than that goes alone). Control `"VPLC"`, type, ID, protocol version (2), 32-bit token, the
  game's set (`GAME_ID`, 16 bytes, zero-padded).
  - **Another version** of the port does not link (version 1 sent a datagram per cycle and per
    frame relayed): the host ignores its `JOIN` and logs it; a node whose host answers with
    another version leaves with "THE HOST HAS ANOTHER VERSION".
  - **Another game or version of the game** (Thrill Drive 2 EBB and JAA, or GTI Club 2): the
    games check the region byte of each packet, so each would ignore the other's and race alone,
    while the port's link (which does not read the packets) showed LINKED in the lobby (issue
    #19). The host answers a `JOIN` naming another set with `GAME`, and the node leaves with
    "THE HOST PLAYS ANOTHER GAME VERSION". A `JOIN` without the set (a port older than 0.15.1) is
    let in as before.
  - **Marked** as interactive voice: DSCP EF (`IP_TOS`), and on macOS the service type
    `NET_SERVICE_TYPE_VO`, which also picks the Wi-Fi voice queue (WMM). The Internet mostly
    ignores the mark; the Wi-Fi of a home router uses it. Windows ignores `IP_TOS` without a QoS
    policy.
  - **Traffic from the host**, at the ~28.75 frames per second of a race, with N players: N − 1
    frames of its own and (N − 1)(N − 2) relayed frames per game frame, in at most one datagram per
    member and cycle. Version 1 sent twice the frames, each in a datagram of its own: 9 streams
    of 57.5 datagrams per second with 4 players.
- **A playout queue** per peer smooths the jitter. It holds game frames and gives the game the
  next one at each new game frame of the node's own (the sequence byte of its own packet changes;
  after 4 cycles without a change, or for a slot that is no game packet every 2 cycles, anyway):
  one of theirs per one of ours.
  - It starts once it holds the playout buffer (`--net-buffer`, game frames, default 1).
  - **In order of sequence:** a datagram overtaken by a later one still takes its place, unless a
    later frame has gone to the game already. Version 1 dropped it: with jitter larger than the
    gap between frames (two hops for a relayed frame) that was most of the holds.
  - **A missing frame** (a gap of 1–2 in the sequence, so lost) is held in its place: the car
    stands still for that frame, and the queue keeps its depth instead of paying with a hold later.
  - **Adaptive:** a frame not there in time (the queue empty) is held, as by the concealment
    below, and the buffer grows by one frame, up to 4 (~140 ms; once per such hold, not at every
    frame of an outage). After 300 frames (~10 s) with no such hold and at least one frame left in
    the queue after every frame taken, it shrinks by one (shrinking without that spare frame made
    it swing between 1 and 2). Each change is logged ("playout buffer n frames").
  - Frames beyond the buffer plus one are dropped, the oldest first (the queue caught up after a
    burst, or the sender's clock runs faster). Each drop skips a frame of that car.
  - A frame the game was still writing when a cycle sent it is followed by the finished one with
    the same sequence byte: it replaces the one in the queue instead of taking a frame of its own.
- **Polled** on the guest thread at each cycle, non-blocking, and at each video frame for the
  timers and the control traffic (the game may stop its cycles).

**Sessions** (control datagrams).
- `JOIN` (token 0) asks the host for a free ID: `WELCOME` (ID, token) or `FULL`. The node then
  takes the ID live (below) and sends `JOIN` with its token; the host takes its data from then
  on. A reserved ID waits 60 s for its node.
- `FIND` (broadcast on the local network, with the public address of the code) / `HERE` (the
  host's answer, with its public address if it knows it): a node in the host's own home cannot
  always reach it through the public address (routers without hairpin NAT), so while it asks to
  join it also looks for the host next to it, and talks to its local address if it answers.
  - `FIND` goes to the limited broadcast and to each up interface's own broadcast address
    (listed once, at join: `getifaddrs`, or `GetAdaptersAddresses` on Windows, which sends the
    limited broadcast out of one interface only).
  - The host listens at its local port, which is not the code's port when the router gave
    another one outside (two hosts in one home: the second gets external 24701 but may listen
    at 24700 locally). So `FIND` goes to the code's port and to 24700–24703.
  - The host logs the first `FIND` of each node ("a node on the local network looks for this
    host").
  - Found on 2026-10-07 with a Windows PC behind the same router as the Mac host (a modem with
    no hairpin NAT): joins in both directions failed until these two changes.
- `START` (host to the members that were ready when it started): the members' games press START,
  so they join the race the host starts. Repeated every 0.5 s for 10 s to each member whose data
  still says it is in the lobby; a member keeps one pending for 10 s of wall clock.
- `LEAVE` frees the ID; `CLOSE` (host to all, also when its window closes or the process is
  interrupted) ends the session. A member silent for 30 s loses its ID; a host silent for 30 s
  ends the session.
- **Live NETWORK ID change** (profile `network.hot`, `enhanced.c`): in the attract mode, from the
  `net_set_id` hook, the ID bits change in the NVRAM and in the game's RAM copy of the option
  block, both checksums fixed (GTI Club 2 compares them in the attract mode: HARDWARE ERROR on a
  mismatch); then the game's set-ID routine is called, with the registers kept. Joining and
  leaving restart nothing; a member out of its session takes ID 1 back the same way, once it is
  in the attract mode, and the menu goes back to the main menu.
- **Drops.** A peer's frames that stop are concealed: the game is given its last packet again,
  with the sequence byte (which `net.c` rewrites for every peer) advanced every 2 game frames, so
  it looks alive and its car stands still; when its packets come back, the sequence goes on.
  After 2.5 s the peer is lost:
  - GTI Club 2 keeps it as a frozen ghost until the attract mode, since its absence would stop
    the race with NETWORK ERROR. In the race, after 10 s, its flags get "race over" (0x80) and
    "ready at the end" (0x20), so the others do not wait for it at the goal; in the setup
    substates 9–10 its solo bit (+0x10 bit 31) makes the others drop it from the race.
  - Thrill Drive 2 drops it: its car leaves the race.
  - If its packets come back within 30 s it is linked again; the race goes on linked.
- **NETWORK ERROR anyway** (the game's own packet in `error_mode`, or no LANC cycle for 5 s): the
  enhanced mode closes the session and restarts the game, with ID 1. It is the one restart left
  in link play (with the concealment it did not happen in any test), besides the one for new
  game options.

**The host's port** (`portmap.c`).
- The UDP port is opened on the home router with NAT-PMP or, failing that, UPnP IGD (miniupnpc
  2.3.3 and libnatpmp, in `third_party/`, compiled into the executable). The router also tells
  the public address. It all runs on a thread of its own (discovery takes up to a few seconds),
  so the game never stalls.
- The mapping has a 120 s lease, renewed every 60 s, so it expires by itself if the process dies;
  it is removed when the session closes and at exit (waiting at most 1.5 s). A router whose UPnP
  takes only permanent mappings gets one, removed at exit; one left by a crashed run is taken
  over.
- Ports: the default is 24700, in the IANA-unassigned block 24681–24726. A host takes the first
  free local port of the block; on the router UPnP tries the next public ports if another device
  holds one, and NAT-PMP takes the port the router gives.
- A public address that is itself private (another router in between, or the provider's CGNAT)
  is reported in the lobby: the others will not reach the host.

**The session code** carries the host's public IPv4 address and port, with a check against
typing errors, in Crockford's base32 (no I, L, O, U): 7 characters for the default port (32 bits
of address, 3 of check), 10 for another one (48 bits, 2 of check), shown as `XXX XXXX`. Reading
folds lowercase, O to 0, I and L to 1, and skips spaces and dashes. A single-character typo is
rejected 7 times in 8; one that slips through ends in "no answer from the host".

**The lobby** (enhanced mode, MULTIPLAYER, `enhanced.c`).
- HOST A GAME shows the code, the four players (YOU, LINKED, JOINING, LOST, FREE) and START GAME,
  enabled once at least one player is linked and ready (its game in the attract mode), and CLOSE
  THE SESSION.
- JOIN A GAME takes the code from the keyboard (Cmd+V or Ctrl+V pastes it); then IN THE SESSION AS
  PLAYER n and LEAVE THE SESSION.
- While a session is open the lobby replaces the main menu; leaving it (Esc too) closes or leaves
  the session. There is no pause in link play, and no way to leave a race other than closing the
  window.
- The menu runs on the frontend thread and only files requests (`net_request_*`), which the guest
  thread carries out; it reads a snapshot (`net_status`).

**Command line** (tests, or without the menu): `--net-host`, `--net-join CODE|host:port`
(enhanced mode), `--net-id N --net-peer host:port` (a node with a fixed ID), `--net-port P`,
`--net-buffer N` (game frames), and `--realtime` (headless at the speed of the clock, for a linked node with no
window).

**Tests** (all on one machine, headless nodes at real time).
- `RT_NET_DELAY="ms,jitter_ms,loss%"` delays, reorders and drops the outgoing datagrams;
  `RT_NET_OUTAGE="t,s,…"` cuts the network for s seconds from emulated time t;
  `RT_NET_NOCONCEAL=1` turns the concealment off; `RT_NET_NOPORTMAP=1` leaves the router alone;
  `RT_NET_WATCH=addr` logs the changes of two guest words (GTI Club 2: `0x859070`, the link hold
  counters; `0x861E60` + 3, the race's player count); `RT_INPUT_FIFO=path` drives a node's inputs
  live from a named pipe.
- Results, protocol version 2 (2026-10-13, counters added for the test only):
  - One frame sent per game frame, in both games, attract and race (the slot changes once per
    frame: no half-written frames seen). A race frame is ~520 bytes in GTI Club 2 and ~410 in
    Thrill Drive 2 with the IP and UDP headers, so ~120 kbit/s per stream.
  - 30 ms + 0–15 ms and 0.3% loss, 2 players, a whole race (lobby START, selections, race) in
    both games: no NETWORK ERROR; per direction ~1 hold, ~1 drop and the lost frames held in place
    in 2 minutes; the buffer settles at 2 frames.
  - 100 ms + 0–50 ms and 1% loss, 3 players (relayed frames: two hops), attract: holds ~0.3% and
    drops ~0.3% of the frames, plus the lost ones; the buffer moves between 2 and 4. Before the
    in-order queue: ~8% holds at 4 frames.
- Results (protocol version 1, before frames, aggregation and the adaptive buffer): 2, 3 and 4
  linked players in both games (the CPU cars fill the rest: Thrill Drive 2
  races 4 cars, GTI Club 2 6). No link lost with 100 ms ± 50 ms and 1% loss. A node killed, the
  host killed, 2 s and 10 s outages, a frozen process: no NETWORK ERROR, the races go on.
- The host runs the race (the clock, the traffic): a member that gets no data from it for ~5 s
  (`HOST_GONE_CYCLES`) while its own link runs ends the session, and the enhanced mode takes its
  game out of the race back to the attract mode (the MAIN MENU route of the pause) instead of
  leaving it frozen; a shorter drop is concealed as for any node. Back in the attract mode, the
  menu shows why for about 5 s (THE HOST CLOSED THE SESSION, or NO ANSWER FROM THE HOST); before,
  the reason was only on the MULTIPLAYER page. 16 lobby
  sessions with random join times, start times and 40 ± 30 ms with 3% loss: every race started
  with exactly the players that were ready.
- A real test at home: NAT-PMP opened the port in 0.2 s; the joining node found the host on the
  local network; on closing, the mapping was removed.

## 5f. GPU renderer (enhanced mode, DISPLAY → RENDERER)

In the enhanced mode the Voodoo can be drawn by the GPU instead of the software rasterizer:
`runtime/voodoo/voodoo_gpu.cpp` (recording, guest thread) and `runtime/gpu_gl.cpp` (OpenGL 3.3
core, host main thread). Status: tested on GTI Club 2 and Thrill Drive 2 (attract, races, Foggy
Europe, the rear-view mirror).

**When.** Only in the enhanced mode, and there by default: `renderer = 0` in the settings file
(DISPLAY → RENDERER: HARDWARE). `renderer = 1` (SOFTWARE) keeps the software rasterizer, whose
frames stay bit-identical. The classic mode always uses the software rasterizer. If the window
cannot get an OpenGL 3.3 context, or the shaders do not build, the frontend switches the device
back to software (`voodoo_set_gpu(0)`) and carries on. The log says which at startup:
`renderer: hardware, <GL_RENDERER> (OpenGL <version>)` or `renderer: software (CPU)`. Changing the option restarts the game
(the window is of another kind). On Windows the executable exports `NvOptimusEnablement` and
`AmdPowerXpressRequestHighPerformance`, so laptops with two GPUs run it on the dedicated one.

**Why OpenGL 3.3.** One API for macOS (4.1 core, on Metal), Windows, Linux and, later, the Nintendo
Switch (Mesa); Vulkan would need MoltenVK on macOS and has no Switch homebrew driver. The functions
are loaded through `SDL_GL_GetProcAddress`, so nothing new is linked.

**Recording** (`gpu_triangle`, `gpu_fastfill`, `gpu_frame`).
- `triangle()` and `reg_fastfill_w` record instead of queuing to the rasterizer. A triangle record
  holds what the rasterizer starts from: vertex A, the start values and gradients of R, G, B, A, Z,
  W (64-bit) and of each TMU's S, T, W, and the LOD base. A state record (shared by consecutive
  triangles) holds the mode registers, colours, clip rectangle, Y origin and each TMU's texture
  setup (masks, LOD range, the nine LOD offsets, the lookup table row).
- The emulated timing still gets the native pixel count: `count_pixels` repeats `poly.h`'s
  scanline extents without rasterizing.
- Textures are read on the GPU from a copy of the VRAM (8 MB, 1024 words per row). Every CPU write
  into the VRAM (BAR1, texture port, command FIFO packet 5, 2D blits) marks its 4 KB page; before a
  triangle reads a texture, the marked pages it spans are copied into the list. The command FIFO's
  own pages are marked too but never read as textures, so they are never uploaded.
- 256-entry tables (texel lookups, NCC and palettes as the TMU last computed them, the fog table,
  the display CLUT) go to rows of a lookup texture, shared and deduplicated by content.
- At each vblank `gpu_frame` adds the displayed buffer and hands the list to the frontend; the
  guest waits while 2 lists are pending, so a GPU slower than the game slows it down evenly (and
  the fps counter, which counts the game's buffer swaps, shows it) instead of showing frames in
  bursts; during a fast boot (many vblanks per window frame) up to 128 MB may be pending.
  The rasterizer's object pools, normally reset when its queue drains, are reset there.

**Drawing.**
- Each colour buffer the game draws into is a render target `(row pixels + 2M) × N` wide and
  `512 × N` high (RGBA8), with its aux buffer as a 32-bit float depth texture. Vertices are placed
  as on the software scaled targets: native x + M, rows following the Y origin, times N.
- A target the textures read is copied into the VRAM copy lazily, at the first texture use of
  its range (`gpu_resolve`). A CPU write is newer than whatever was drawn before it, so when a
  VRAM page first becomes dirty, the targets drawn over it and not yet copied are copied first
  (`gpu_mark_pages`). Otherwise the texture use uploads the CPU's page and then copies the old
  picture over it. In Xtrial the attract mode's soft focus target (`0x20CA00`) was copied over
  the truck textures loaded at the start of a game: the camouflage truck showed a shrunk scene,
  in the race and in RACE RESULT, on the GPU renderer only. A log of the case showed it at the
  START GAME (and at two other targets later). The check runs only when a page becomes dirty
  and some target is pending.
  - The copy goes over the pages the CPU wrote in the target's rows, uploaded first: only the
    target's rectangle is the GPU's. It used to mark those pages clean instead, which was right
    when a copy came only at a texture use (its own pages just uploaded), but a CPU write next to
    a target then dropped the texture written before it beside the target: Thrill Drive 2's
    street lights had black round halos on the GPU renderer. A 2D blit into the VRAM copy does
    the same (it marked its whole rows clean): the halos still came and went on a few lights.
- A depth texture belongs to an aux buffer and is shared by the targets using it, so a clear
  through one reaches the others. It is as wide as the widest of them: when a wider target
  binds it, it is made again at that size and cleared, and the others attach the new one. OpenGL
  draws only where all of a framebuffer's attachments are, so a depth texture made for a
  narrower target clipped the wider one's draws. In Xtrial the aux buffer `0x79FA00` serves
  the reflections (128 pixels a row) and then the soft focus target (256). With the texture
  made at the first width, the soft focus target lost its right side (from native column
  `128 + M`). This showed as a dark band at the right of the 4:3 picture.
- The fragment shader is MAME's pixel pipeline: iterators at the pixel from the start values
  (exact integer arithmetic at 1X; at N > 1 the native position the pixel stands for, as the
  scaled targets), W float and depth (with bias), clipping and stipple (pattern mode), texture
  fetch for every format (LOD, point or bilinear, clamp/wrap, lookups) and combine, colour
  combine, chroma key, alpha mask and test, fog (table, iterated A/Z/W), and the 5-6-5 dithering.
  The depth test and alpha blending are the GPU's: depth values are exact (16-bit integers in a
  float buffer); blending mixes 8-bit colours (dual-source for the colour-before-fog factor), so
  translucent pixels are not dithered between passes as on the Voodoo.
- The display draws the front buffer's picture through the CLUT, letterboxed in the window, then
  the enhanced-mode overlay. The overlay is drawn on a transparent layer of its own (premultiplied
  alpha, the same `blend()` as the software path) and uploaded only while something is on it.

**Checking it against the software rasterizer.** `RT_GPU_CAPTURE=file:first:count` (any mode, also
headless; first ≥ 2) makes the device record and rasterize: the lists of those frames go to the
file after the VRAM and lookup rows they start from. `tools/gpu_replay.cpp` (build line in the file)
draws them in a hidden window and writes `gpu_NNNNNN.ppm`; `tools/gpu_compare.py` compares them with
the software frames of the same run (`--frames DIR`) and writes software | GPU | difference images
(`tools/ppm2png.py` converts them). The replay also times the GPU work of each list (timer
queries), and `RT_GPU_DEFINES="DBG_NOTEX DBG_FLAT"` compiles profiling variants of the shader:
TD2 at 2X 16:9 on an M4 Pro, about 2 ms per list, of which textures 0.65 ms and the rest of the
pixel pipeline 0.9 ms. For a driver that draws something wrong (issue #35: Jurassic Park III's
barge cabin missing on a Radeon Vega's Windows driver only), the same variable takes switches that
turn one stage of the pixel shader off or simplify it, to be tried one at a time where the picture
is wrong: `DBG_NOTEX` (no textures, grey), `DIAG_SHOWTEX` (the textures as they are, opaque),
`DIAG_POINT` (no bilinear filter), `DIAG_NOALPHATEST`, `DIAG_NOFOG`, `DIAG_NODISCARD` (no clip,
stipple, chroma key or alpha mask), `DIAG_WFLOAT` (the W depth, also the fog's, from floats
instead of the 64-bit integer arithmetic: the same picture but for 0.05% of its pixels, by
rounding). `DIAG_ZBUF` and `DIAG_DEPTH0` (0.24.9) went: with the depth from Z or every pixel
nearest, little more than the river's reflection was left to look at. Without the variable the shader is the same (checked: a Jurassic Park III capture,
45 pictures, byte for byte). `RT_GPU_BENCH` prints the GPU time per vblank at exit. GTI Club 2's attract at 1X: 4.6% of the pixels differ, by at most
24 and only on translucent ones (shadows, the filtered edges of sprites); opaque pixels are exact.
- A TMU whose combine equation is the identity has its equation bits cleared in the normalized mode
  and a flag in `rasterizer_params::generic()` (`GENERIC_TEX0/1_IDENTITY`); the state carries those
  flags (`S_GENERIC`), otherwise the shader computes "pass the other TMU" and gets 0.

**Render targets read back** (Thrill Drive 2: the rear-view mirror, the reflections on the car
windows, the fog, the motion blur).
- The recorder keeps, for each colour buffer the GPU drew into, the native rectangle drawn since
  the VRAM copy last got it. Before a triangle reads a texture over such a rectangle, a
  `CMD_COPY` has the GPU write it into the VRAM copy: a pass drawn into the R32UI texture (each
  fragment one word, two 5-6-5 pixels, read at the centre of the scaled pixels), rounded to whole
  words. Those pages are then the GPU's: CPU uploads never go over them.
- A 16-bit screen-to-screen blit (ROP copy) whose source is a GPU render target is a `CMD_COPY`
  too, from that target to the destination surface; consecutive one-row blits (the motion blur
  copies 768 per frame, the source rows going up) merge into one. While capturing, the
  rasterizer's own copy still runs but does not mark the pages, so the replay shows the GPU's.
- Widescreen motion blur, as `blur_quad`: at the first blit from a target drawn since, a
  `CMD_SNAPSHOT` keeps its picture (margins included) in a texture; the blits record which source
  row each blur texture row holds. A quad that maps such a texture one texel per pixel back over
  the same place (the same checks as `blur_quad`) becomes one `TF_BLUR` quad: the snapshot at
  each pixel times the start colour, blended with the start alpha, its 4:3 edges out to the
  margins. Checked in TD2's attract at 2X 16:9: the blur reaches the margins as in software.

**Not handled yet** (logged once when a game does it): LFB pixel writes into a colour buffer, depth
source compare, reads of the pixel counters (`fbiPixelsIn`…), the rotating stipple.

## 5g. EXTRA modes (enhanced mode, `runtime/modes.c`)

Alternative rules on top of a normal race, chosen in the main menu's EXTRA page (where the
profile has a `modes` section: all five versions; GTI Club 2 JAB and Thrill Drive 2 EBB were
mapped by hand, the others from them). A mode applies to the game it starts and
ends in the attract mode. Without a mode `modes_tick` returns at its first test, and nothing of
the game is touched.

**What the modes read and write** (profile `enhanced.modes`, `GAME_MODE_*` in `game_config.h`):
- `state`: the TOC slot of the game's own state struct, the one the link sends as its packet
  (section 5e), filled every frame also without a link. Its flags word (+4) gives the mode
  (bits 27–30, 4 in a game) and the substate (bits 23–26): `race_substate` is the race, from the
  countdown to the goal (GTI Club 2 11, then 14 at the TIME OVER; Thrill Drive 2 6, then 7).
- `player`: the TOC slot of the player's car object; `player_speed` the offset of its speed in
  m/s (km/h = × 3.6). GTI Club 2 `0x8c1d28`: x +0x174, z +0x178, height +0x17c, speed +0xcc,
  heading +0xc4. Thrill Drive 2 `0x70f018`: x +0x1ac, z +0x1b0, height +0x1b4, heading +0x1c4,
  speed +0xc0.
- The race clock, written to 0 to end the race as a TIME OVER (the game then runs its results
  and GAME OVER as always). Thrill Drive 2: `time_left`, a 32-bit word at `0x77e4a0` in 1/57.5 s.
  GTI Club 2: `time_state`, bits 6–19 of the state struct's word +0xc, also in 1/57.5 s (set at
  `0x6ec5c`, extended at the checkpoints by `0xaa6f4`); the word at `0x1172e0` is only the HUD's
  copy in seconds, and writing it changes nothing. The clock's first change marks the start
  (GO) of the race.
- `hud_y`, `hud_big_y`: where the modes write, clear of the game's HUD (Thrill Drive 2: below
  the rear-view mirror).

**GRAVITY** (GTI Club 2). `gravity` lists constants scaled by one factor, each with its value
(checked before writing, restored at the end):
- `0xf9e84`, the per-frame acceleration of an airborne car. The car object keeps the vertical
  displacement per frame (+0x1f8) and an "airborne" flag (+0x37e); every frame `0x700c0` loads
  this constant (`*(TOC+0x570) + 0xa4`, 0.0233056 m/frame², about 2.1 g at 30 frames per
  second) into +0x1f4, times factors for some surfaces, and the airborne branch (`0x70454`)
  subtracts it from +0x1f8 and adds that to the height.
- `0x102334`, 9.80665, read at `0x9465c` (`f = a·b / (c·g)`, clamped): the grip on the road.
  Scaled with the first one it makes the gravity felt on the ground too: measured at full
  throttle over 60 s of race, the mean speed is 44 km/h at 0.2, 72 at 1, 91 at 5 (low, the car
  slides and barely accelerates; high, it sticks and flips over when it hits something). It
  also sets how sharply the car steers, which at full scale was too much (sluggish when light,
  twitchy when heavy), so it follows the factor on a flatter curve, factor^0.35 from 0.1 up (the
  game divides by it): 0.1 gives 0.45, 4 gives 1.62. Mean speeds with that curve: 68 km/h at
  0.1, 78 at 1, 84 at 4.

Every 10 s of race clock a new factor, light (0.1, 0.2, 0.3, 0.5) and heavy (2, 2.5, 3, 4) in
turn; one change in three starts with 5 s at "zero G", and the new factor then holds 10 s. At
zero G the flight is −0.04, just below zero, and the cars are made to leave the road, since a
negative value alone does not lift a car on the ground (a whole race at −0.05: 6 airborne
frames, the height never above the start's):
- the player's car: lifting it does nothing by itself (the road takes it back, even 2 m up);
  with its airborne flag (+0x37e, byte) set, the frame counter (+0x37c) at 1 and an upward
  displacement of 0.01 m per frame (+0x1f8, and +0x1f0, which the game copies into it on the
  first airborne frame) the game flies it, with no lift at all: it leaves the road gently and
  rises faster and faster, about 11 m in the 5 s (a first version lifted it 0.3 m at once with
  0.035 m per frame: too sudden), then the next factor brings it down. In the air the game tips
  the nose down a little more every frame (a constant added to the pitch +0x1dc up to a limit,
  `0x7048c`; +0x1e8 and +0x184 follow it): about 0.6 rad in 1.5 s. During the zero G the
  pitch fields (`player_pitch`) are held at 0, so the car rises level;
- a CPU car: 1 m up (position and next position) with the same upward velocity (+0x48); the game
  flies most of them, puts some back on the road (a slope, or a car standing still), so one not
  in the air is lifted again every 0.5 s, at most 3 times (more only made a stuck car hop). The
first version (0.2 to 2, at least 0.4 apart, the airborne constant only) changed little: on the
ground the car follows the road, so only the jumps showed it. Airborne frames over a whole race
at full throttle with the first constant alone: 12 out of 2346 at 1 G, 8 at 2 G, 1143 at 0 G
(the car climbs to the rooftops); 5 and 8 G leave the car on the road (no sinking).
The CPU cars have a flight of their own: in the air their vertical velocity per game frame
(+0x48 of their entry, `car_vy`) loses 0.035 every frame (`cpu_gravity`; measured by lifting
one by 5 m: it fell back by exactly that). At each game frame of a CPU car (its position
changed), one whose vertical velocity fell by that much since the last one is in the air and gets
(1 − factor) of it back, so it flies by the same factor as the player (their grip is not
touched). Measured over a whole race at a fixed zero G: CPU cars climb up to 160 m (at 1 G at
most 38 m, the course's own heights); with the real schedule they rise to 18–27 m in the light
and zero-G phases and land again.

The race clock is 1.2 times longer in this mode, and in PASS THE BOMB (`k_time_scale`): the clock is multiplied at
the start of the race, and every extension the game adds at a checkpoint (an increase of more
than 30/57.5 s) gets a fifth of it again. Measured with 1.5: 99 s at the start instead of 66.

`RT_MODES_GRAVITY=f` fixes the factor, for tests. The car object's word +0x350 is a NaN at
times also at 1 G: the game's own.

**SPEED** (both games). The bomb arms itself the first time the speed reaches 50 km/h; then 2 s
below it end the race (the clock to 0), with BOOM on the screen (in GTI Club 2 the player's car
also catches fire, the bomb's explosion below). The limit and its texts follow
the game's speedometer (`speed_unit`: the TEST MODE option, NVRAM GTI Club 2 `0x84` / Thrill
Drive 2 `0x88`, bit 5, 1 = mph; both games then show mph on the race HUD): 50 KMH or 30 MPH
(the fonts have no slash). The option is also on the OPTIONS GAME page (SPEEDOMETER).
In Thrill Drive 2 the SPEED car is the bus (and the POLICE car the police car: `bus`,
`police_car`), chosen for the player. SELECT A CAR is the
state machine at `0x80600` (struct `*(TOC+0x618)` = `0x77c778`, in r31): +0x64 the screen's
state (0 set up, 1 coming in, 2 choosing, 3 chosen), +0x34 the car on the carousel (the
steering adds or takes one, `0x807cc`/`0x80804`), +0x5c the TIME countdown in frames; at 0 the
choice (`0x80b14`) takes the car from the table at +0x180 (row +0x4c × 48 + index × 4) into the
state struct (word +8, bits 28–31). The hook `car_select`, at that confirmation and at the end
of every frame of the screen (`0x80c94`), puts the mode's car (bus 6, police car 7; 9 compact,
8 truck, 5 van: the carousel shows a change a step late, so the indices are read off a still
screen) on the carousel and, once the screen is choosing, cuts the countdown to 72 game frames (2.5 s,
the TIME shows 3, 2, 1): time to pick the automatic or manual transmission with the shift
lever, then the game takes that car (`car_select` in the profile). Meanwhile the steering is held
at the centre and the brake released (`g_mode_steer_hold`, at the ADC read in hw.c, released a
few frames after the screen's last hook), so the carousel does not turn nor switch to the special
cars' row (the brake does that, +0x4c); tested by turning the wheel all along.

**The race's cars** (`cars`, `car_stride`, `car_count`, `car_pos`, `car_prev`, `car_vel`): an
array with one entry per car, the player's first, then the CPU cars. In GTI Club 2 a CPU car's
position lives only there (the render lists copy it each frame), and the game moves it by its
velocity, so writing the position, the previous one and a zero velocity every frame holds it
where it is; released, it goes on from there (its controller sets the velocity again). In
Thrill Drive 2 that does not stop it: there the array follows the car's path record (below).
- GTI Club 2: 6 entries of 0x134 bytes at `0x8d4620` (`*(TOC+0x590)` + 0x18): position (x,
  height, z) +8, the frame before +0x14, velocity per game frame +0x38 (the previous +0x44).
  +0xec points to the car's progress, whose first byte ranks the cars (`0x98430`).
- Thrill Drive 2: 4 entries of 0x114 bytes at `0x741570`: position +0xc, a copy +0xac, velocity
  +0xb8, heading +0xc4. Also there: a position table at `0x77a46c` (x, z, stride 0x4c), the CPU
  cars in the state struct (+0xa0, stride 0x6c: in link play the host sends them) and the replay
  ring buffer (`0x5a0000`–`0x700000`, the 4 cars every frame). A CPU car runs along its path:
  its path record (`cpu_path`: CPU car k at `0x77d7f0` + (k − 1) × 0x20c) keeps the distance
  along the path in three copies (+0x0, +0x30, +0x104, `cpu_path_s`) and the speed per game frame
  (+0x144, +0x148, `cpu_path_speed`), and the car array, the state struct and the position table
  only follow it. Writing them did not stop the car (an arrested car went on for the whole race,
  as the player saw); holding the distance and zeroing the speed does: an arrested car stayed at
  the same metre from 57 s to the end of the race at 130 s. Found as the RAM words that track
  the car's displacement per frame (speed) and grow by it every frame (distance), with
  `RT_DUMP_RAM_EVERY=120,2` (a second dump 2 frames after each).
- Both games tell the direction of travel by the position minus the previous one.

**PASS THE BOMB** (GTI Club 2). 3 s after the start a random car gets the bomb, with a 25 s fuse.
It passes to a car within 4 m along the direction of travel of the car with the bomb and 1.9 m
across (cars side by side in a lane are further apart), at most every 1.5 s and not straight
back before 5 s (without that rule two CPU cars driving side by side passed it to each other
every 1.5 s). At 0 the car stands still for 4 s: the player through `g_mode_hold`, a CPU car by
the hold above (measured: it stays at the same position to the hundredth for 4 s, then drives
on from there). 3 s later another car gets a new bomb.

The cars are named by the labels the game draws over them (TOP, 2nd, ... for the CPU cars, 1P–4P
for linked players): the hook `car_marker` sits at the entry of the routine that draws one
(`0x65bbc`, called per car at `0x64d08`), where r3 is the marker's byte (bits 3–5 the player, 4
for a CPU car; bits 0–2 the place, 0 = TOP), f1 the distance from the camera, and the caller's
r18 the car's draw record (x +0x64, z +0x68: the nearest entry of the car array within 3 m is
that car; `marker_pos`). The hook records each car's label and place (the routine is called
also for cars hundreds of metres away, so they are known), and for the car with the bomb it
puts f1 out of the routine's range every other 0.2 s, so its marker blinks (the routine's range
check `0x65f10` then draws nothing). The texts say BOMB PASSED TO 3RD (the label at the moment
of the pass) and BOMB: 3RD AHEAD 40 M; ahead or behind comes from the places (the player's is
the one no CPU car has), since by the direction of travel a car far along a winding course
showed as behind.
The explosion is the game's own fire and smoke, the effect a car shows when hit hard (BOOM is
also written on the screen, and the player's explosion flashes it white):
- the routine that draws a CPU car (`0x64be4`, draw record in r18) reads the record's flag word
  +0xa8 at `0x65a90`, starts the effect (`0x68114(on, slot, record)`) while bit 0x2000 is set
  and stops it when the bit is clear, and updates it from the record (`0x68cd0`: x +0x64,
  height +0x78, z +0x68, an offset along the car of k·sin/k·cos of the heading +0xb4, a drift
  from the velocity). The hook `car_effect` sits at that read and sets the bit for the CPU car
  that exploded (its record: the word +0x124 of its car array entry, `car_record`) for 2 s;
- the player's car has no such record (its entry's +0x124 is 0). Its effect slot (slot 0 of
  `*(TOC+0x4ac)` = `0x8c58c8`, 0x28 bytes each, byte 0 active) is started by calling
  `0x68114(1, 0, record)` from the hook with the CPU record at hand, and then, every frame, the
  slot gets the player's position (x, height, z at +4), the offset from the player's heading
  (+0x10, +0x18; k at `*(TOC+0x480)+0x70c`) and no drift (+0x1c..+0x24): without those the fire
  burned beside the car, with the CPU car's heading;
- `0x4a6` of the player's car object (sent in the link packet) is not an explosion: it is the
  exhaust backfire (`EFFECTS_eff_aexpll` flames, `0x696a8`, per car model at `0x116ce0`).

`RT_MODES_BOMB_FUSE=s` shortens the fuse, for tests.

**ELIMINATION** (GTI Club 2). Every 45 s of race the last of the cars still in it is out: a CPU
car is held for the rest of the race; the player stops (`g_mode_hold`) and the race ends 4 s
later. The places are the markers' (TOP, 2ND, ...; the player's is the one no CPU car has); a car
far away whose marker is not drawn now keeps its last place, and an elimination waits until every
car's place has been seen once (requiring all of them fresh delayed the first one by 10 s).

The goal is a checkpoint while two cars are left. A course is one lap of a loop (TOWN: 5321 m),
which the game counts as laps all the same:
- each car's progress record (word +0xec of its car array entry, `progress`) keeps its place
  (byte 0, 1 = first), lap (byte 1), sector (byte 2), the distance of the laps done (+0xc, lap ×
  lap length `*(TOC+0x400)+0x2c`), the distance in the lap (+0x10) and the totals (+8, which the
  places compare, and +0x14); `0x8f74c` steps the lap at the line, `0x8f720` back when reversing;
- at the sectors (`0xaa540`, only while its copy of the lap is not past the laps already)
  `0xaa71c` copies the player's lap and sector into the race record `*(TOC+0x554)` (+0x11,
  +0x12) and calls the goal (`0xaa8fc`: status 2, FINISH!) once the lap is past the race's laps
  (+0x10, TOWN 1). Found with `RT_WATCH` on the state word: the finish sets its flags 0x40, 0x80,
  0x20 from `0xb4324`, which reads the status from `0xb44c8`;
- the mode sets the race's laps to 99 (`race_laps`) while two cars are left: the player crosses
  the line and races on (tested: put past the line, the race went on to the clock's end). An
  earlier attempt that put the cars one lap back at the line failed: the race ended anyway;
- the last one left wins: the race's laps are set to the player's lap and the player is put one
  lap on (lap, +0xc, +0x14), as at the line; at the next sector the game finishes the race, first,
  shows NOW CHALLENGE ANOTHER COURSE and starts its next course (tested: FINISH 3.5 s after the
  last elimination, then COAST), where the elimination starts again with all the cars (the mode's
  state is reset at every race start). The race's own laps are put back when the race ends.

The clock is the game's own (no factor), and the time the game gives at the line, now a
checkpoint, is cut to a third: a rise of the clock within 2 s of a change of the player's lap
(either first) is taken back by two thirds.

`RT_MODES_ELIM_SPARE=1` never picks the player, `RT_MODES_ELIM_INTERVAL=s` changes the interval,
for tests. `RT_WATCH=addr` (RT_TRACE builds) logs every change of a word with the blocks before it.

**POLICE** (Thrill Drive 2). The CPU cars are the suspects. After a 6 s head start (the grid is
closer than the arrest distance), a meter per suspect fills while the player is within 7 m (between
the centres, the cars are about 4.5 m long: some 2.5 m between the bumpers) and drops to zero as
soon as the player is further away (at first it emptied at the rate it filled, and 2 s made it
too easy; 5 m between the centres could not be reached from behind at speed, where the two cars'
positions can also be a frame apart); at 3 s in one go the suspect is arrested and held for the rest
of the race. When all are arrested, ALL ARRESTED and the race ends 4 s later.
`RT_MODES_POLICE_DIST=m` changes the distance, for tests.

The course has a police car of its own: the car array's fifth entry (index 4) and CPU path
record 4, parked by the road from the start (EUROPE: 2756, −339) until the player comes by, then
chasing with a POLICE marker (`c_police0a/1a`; marker byte 0x62, the CPU cars 0x2n). In this mode
the player is the police, so it does not show up: the routine that draws one car (`0x6a54c`,
record in r31) skips the car and its marker when the record's byte +4 is not zero, and the hook
`car_draw`, where that byte is in r4 (`0x6a5a8`), sets r4 to 1 for the record whose marker byte
has the high nibble 6 (`hide_police`); nothing is written to the record. The car is also held
parked by its path record (`police_car_index`), so it does not chase unseen. Checked: no POLICE
marker drawn over a whole race (before: 692 frames from 124 s on), the car stays at its parking
place. `RT_MARKER_LOG=1` logs every marker drawn (byte, record, position).

**The other versions.** GTI Club 2 EAA and Thrill Drive 2 JAA and AAA (one game module for the
two) override only the addresses in their `modes` and hooks. They were mapped from JAB and EBB:
code by its instructions with the branch and TOC offsets masked (EAA +0x24, JAA/AAA unchanged),
constants by their surrounding bytes (EAA +0x20), RAM addresses through the TOC slot pointing
next to them (EAA +0x20, JAA/AAA +0x30), and each one checked in a race: the Thrill Drive 2 car
array is the exception, at −0x420 in JAA/AAA (`0x741150`; the TOC route gave +0x30, which read
the course's police car as entry 0: two suspects instead of three), found from the player's
position at +0xc of entry 0. Tested headless: EAA gravity (zero G lifts) and the bomb (passes,
explosions); JAA SPEED with the bus and POLICE (arrests); AAA shares JAA's module and addresses.
The speedometer option (NVRAM `0x88` bit 5) is the same in JAA and AAA (checked: mph on JAA's
race HUD), so their GAME page has it too.

**Log.** The modes log their events (mode start and end, zero G, bomb passes and explosions,
arrests) only with `RT_ENH_LOG=1`, as the rest of the enhanced mode.

**HUD.** The tick (guest thread) fills one of two buffers and flips them; `modes_draw`, called
from `enh_draw_overlay` (frontend), draws the last full one with the game font, under the pause
and not over the menus. `g_mode_hold` (hw.c, at the ADC read) can hold the car: accelerator
released, brake pressed.

**Finding the addresses** (`RT_DUMP_RAM_EVERY=N[,K]` with `--dump-ram FILE` dumps the RAM every N
frames to `FILE.<frame>`, and K frames after each; with `RT_DUMP_RAM_RANGE=lo-hi` only that range, appended to
`FILE.range` as records {frame, length, bytes}). Dump the RAM and the frames in the same run:
two headless runs with the same inputs do not reach the same frame at the same moment. The speed
came from matching the speedometer read on the frames with the RAM words (GTI Club 2: a float of
m/s, three copies in the link buffers and the one in the state struct); the packet writer
(`0xaf8b0` GTI Club 2, `0x87f30` Thrill Drive 2) then names the car object it copies from.

## 5h. Phone apps (iOS and Android: `ios/`, `android/`)

The same runtime and recompiled game, in the enhanced mode, as an iPhone/iPad app and an Android
app, with on-screen touch controls. Both are built on the player's computer from their own dumps,
as the desktop port: the game is compiled into the app's code, so there is no ready-made app
(iOS only runs code signed into the app; an Android app could load a library built elsewhere,
but building it needs the computer's compiler and the recompiler anyway).

**Building** (`tools/mobile.py`, shared). `stage()` runs `make extract` / `make recomp` if needed,
builds the desktop executable and runs `--calibrate FILE`: the first-run calibration alone (a phone
cannot start the game a second time, headless), whose NVRAM the app copies to its saved NVRAM at
its first launch (`seed_nvram`, `MOBILE_CALIBRATED_NVRAM` in `main.c`). It then copies the files
the executable reads beside itself (kernel, CF image, NVRAM, DS2430, BIOS, menu font) at the same
relative paths. The icon is `docs/images/icon-<game>.png` (a version of a game takes its game's),
the name under it the title or the first `aka` of 14 characters at most ("GTI Club 2").
- `ios/prepare.py`: CMake generates an Xcode project (`ios/CMakeLists.txt`, SDL2 from its release
  sources); `--build sim|device|ipa`. The runtime's source list comes from `tools/buildspec.py`.
  With CMake 4 the iOS SDK must be named (`CMAKE_SYSTEM_NAME=iOS`, `CMAKE_OSX_SYSROOT=iphoneos`):
  otherwise SDL's targets have no `SDKROOT` and are built for macOS, or for the SDK's own iOS
  version instead of 15.0. The app lands in `Release-iphoneos/` (or `Release/`).
- `android/prepare.py`: the Gradle project is SDL's `android-project` (from the same SDL release)
  with `android/app.gradle`, `AndroidManifest.xml`, `java/` and `CMakeLists.txt` over it; the
  game's files are the APK's assets, listed in `viper_files.txt` with a stamp per build. Release
  build signed with the computer's debug key, arm64 only, JDK 17 (Gradle 8.1).

**Defines.** `VIPER_MOBILE` is what both phones share (touch controls, paths, the app's life, menus
without QUIT or window options, 16:9 and AUTO up to 2X by default); `VIPER_IOS` and `VIPER_ANDROID`
what is theirs; `VIPER_GLES` the renderer on OpenGL ES 3.0; `VIPER_P2P` the iOS link to the phones
nearby (also `make P2P=1` on macOS, to test it). None is defined for the desktop builds, whose
preprocessed sources were compared with the previous release: only equivalent wrappers,
always-zero stubs (`enh_link_menu_active`, `frontend_tilt_available`), `--calibrate` and a renamed
function (`link_program`: Android's `unistd.h` has a global `link()`).

**Platform layer** (`runtime/platform_mobile.h`).
- iOS (`platform_ios.m`): Documents for the saves (visible in the Files app), the safe area, tilt
  from CoreMotion's gravity, a haptic tap; and, iOS only (`platform_ios.h`), a display link on the
  main run loop that paces the frame loop (the swap does not wait for the vsync there; waiting in
  the run loop also lets UIKit deliver the touches).
- Android (`platform_android.c`): the assets copied to the internal storage at the first launch of
  a build (`mobile_game_dir`, which `find_executable` takes as the executable's folder), the saves
  there, tilt from the accelerometer (SDL's sensors; gravity is the opposite of the reading), the
  display cutout and the haptic tap through JNI (`ViperActivity.safeInsets`, `hapticTap`), and
  stderr into logcat (tag `viper`: a pipe read by a thread, set up as the library loads). The
  swap waits for the vsync, as on the desktop.
- The app's life (`frontend_sdl.c`): before the background the frame loop stops drawing (OpenGL in
  the background ends an iOS app), the sound pauses and the NVRAM is saved; back in a race, the
  game is paused, except in a linked race. Settings that restart the game save and close the app
  (an app cannot start itself again). A guard file around the GPU renderer's start: found at the
  next launch, the app died in between, and the software renderer is chosen.

**Touch controls** (`runtime/touch.c`). Three layouts follow the screen: driving (a stick where the
thumb lands, BRAKE and GAS a thumb can slide between, shifting, VIEW, pause or ✕ in a linked race),
menus (BACK; a tap on an item: the overlay records where it drew each item and the cursor that
selects it, `hit_item` in `enhanced.c`, and `enh_menu_tap` moves the cursor and presses OK), and
the rankings' name entry. The sprites are drawn once into an atlas at the screen's pixel size, and
drawn as quads over everything (`gpu_gl_ui`, or the SDL renderer). The JOIN screen is a list of
rows to tap on the phones (`JOIN_LIST`): the code (a tap brings up the keyboard, through
`enh_join_request` to the frontend's thread), PASTE, JOIN, on iOS the games nearby, BACK.

**The GPU renderer on OpenGL ES 3.0** (`es_source` in `gpu_gl.cpp`: the same shaders with the ES
version line and precisions; the ARGB layers uploaded as bytes and swizzled, `TEXEL_BGRA`).
- Neither the A15 (iPhone SE 3) nor the Mali-G710 (OnePlus) has `GL_EXT_blend_func_extended`: the
  "colour before fog" blend factor falls back to the colour after fog. Replaying 300 attract
  frames of each game both ways (`tools/gpu_replay.cpp`, `RT_GPU_CAPTURE`), the factor was never
  used and no frame differed.
- **Motion blur at widescreen** (`CMD_SNAPSHOT`): `glCopyTexSubImage2D` from the render target
  holds Apple's OpenGL ES (on Metal) up for most of a frame, and the blur takes a snapshot at every
  frame: Thrill Drive 2 fell to about 10 fps there (4:3, without snapshots, was fine). With GLES
  it is a `glBlitFramebuffer` into the snapshot's framebuffer: 47–61 vsyncs a second through the
  blur. On the desktop both cost the same (1364×1024: 0.30 against 0.29 ms on an M-series Mac,
  identical frames), so the desktop keeps the copy.
- On iOS the screen is UIKit's framebuffer (`s_screen_fbo`), not 0. The iOS Simulator's OpenGL ES
  runs on the CPU: there the software renderer is used.
- **FRAME RATE on a phone** (iPhone SE 3, 2X, `RT_FPS_STATS=1` through `devicectl`): the original
  rate holds 60 vsyncs a second; 60 FPS shows 47–56 frames of 60, the game's thread waiting for the
  lists. Kept in the menu, for faster phones.

**Link play.** Android has the desktop's link (sockets, UPnP / NAT-PMP, session codes). The iOS app
has it too, and `VIPER_P2P` adds a second transport (`net_p2p.m`, Network.framework with
peer-to-peer, Bonjour `_viperlink._udp`): the host opens its socket and also advertises its game
as "<tag> <game> <protocol>"; a member joins by the code (the socket) or by the tag (a connection,
no socket). Each connection stands as an address of its own (`fd00::`, `p2p_owns`), so `link_send`
and `receive` pick the transport by the address and the host's members can be on either. The iOS
SDK has no `<net/route.h>` for libnatpmp's gateway lookup: `ios/compat/net/route.h` declares the
few routing-message definitions it reads (checked against the macOS SDK's values and layout; on an
iPhone SE it found the router). UPnP's discovery is multicast, which iOS does not let an app send
without Apple's multicast entitlement, so an iOS host opens its port with NAT-PMP only (and FIND,
broadcast, does not find a host on the same network from iOS).
With `VIPER_P2P` a linked race also has the LEAVE / CLOSE panel (it never pauses) and the PLAYER N
DISCONNECTED notice.


## 6. Current status (2026-09-29)

Thrill Drive 2 is working:
- full extraction from the CHD and recompilation of every module;
- boot matches MAME (the boot state sequence was checked against it);
- attract mode, coin-up, car/course selection, and a **playable race** at 30 fps with correct
  audio;
- the game's test menus (I/O CHECK, CALIBRATION, SOUND OPTIONS, …);
- automatic steering/pedal calibration on first launch;
- the SDL frontend at real-time speed.

Performance (Apple Silicon, M-series): 100 s of gameplay run in about 14.5 s of real time (about
7× real time) with 4 render threads. About 80 % of host time goes to the Voodoo rasteriser and
about 10 % to the recompiled code.

GTI Club: Corso Italiano **ver JAB** (`gticlub2`), tested headless with scripted inputs: boot,
attract mode, coin-up, selection (including the MT/AT choice), races, and the automatic
calibration including the motor test and the handbrake.

Driving Party / GTI Club 2 **ver EAA** (`gticlub2ea`), tested headless with scripted inputs:
- boot, attract mode (demo races, title, TOP 10), coin-up, car/course selection and races;
- TEST MODE and the automatic calibration;
- audio (music in attract mode).
90 s of emulated time run in about 10 s.

Thrill Drive 2 **ver JAA** (`thrild2j`) and **ver AAA** (`thrild2a`), tested headless with
scripted inputs: boot, attract mode, coin-up, car/course selection and races, and the automatic
calibration.
- The game code is the same as EBB's: same modules, function count and unresolved `gl`
  `bctr`s, with the `game` module's text 0x20 bytes longer.
- The cabinet is the GTI Club 2 JAB one: TEST MODE shows MOTOR TYPE K-TYPE and a HAND BRAKE
  item, and the steering calibration ends with the motor test. The profiles therefore use GTI
  Club 2 JAB's calibration script and handbrake input (AN3 at rest at -200).
- JAA needs 2 coins per credit and AAA 4, with the starting NVRAMs.
- **Region locks:** TEST MODE shows LANGUAGE DISPLAY and CURRENCY DISPLAY but cannot change
  them on JAA (Japanese, U.S. dollar) and AAA (English, H.K. dollar); EBB offers English and
  Italian, and euro, lire and pound. The game honours whatever the NVRAM holds: every language
  (0 Japanese, 1 English, 2 Italian) and currency works on every version. JAA's calibration
  therefore writes yen (`0x89` = 0), and its enhanced OPTIONS page offers all three languages.
- **Enhanced mode:** EBB's profile data applies unchanged (the attract hook `0x7DD40`, the
  FREE PLAY string `0xB8EE8`, the font file and the NVRAM fields are at the same addresses).
  The one difference: the TEST MODE main menu has no KONAMI INTERNET CHALLENGE item (EBB has it
  after BOOKKEEPING), so GAME MODE is item 12. Tested headless: first-launch setup, attract
  menu, OPTIONS (language applied and restarted), pause and the return to the attract mode.

Open:
- **TD2 JAA and AAA**: interactive play;
- **GTI Club 2**: interactive play (steering feel, handbrake); optional force feedback on a
  gamepad (rumble); the unmapped accesses at
  `0xFFE50000`/`0xFFE58000`/`0xFFE80000`/`0xFFE90000` during boot;
- **graphics**: the multibase texture fix removed the texture noise in the attract mode of TD2
  (street lights, trees, embankments) and GTI Club 2. Next, catalogue whatever glitches are
  left in play;
- cabinet settings stored in the starting NVRAM: "SOUND IN ATTRACT MODE: COMPLETE OFF" (TD2
  EBB and AAA: set to ALL THE TIME after the first-run calibration; JAA has it already), and
  BGM/SE volume at 3 (EBB; AAA 10, JAA 20): now set to 18 at boot, with the gain at ×1;
- Windows: the release package builds the games on Windows itself (below).

### Windows

- The release package's `viper-setup.exe` builds the games with zig (target
  `x86_64-windows-gnu`, MinGW) and SDL2's MinGW package: SDL2main provides `main()` and calls
  the runtime's (`-Dmain=SDL_main`), and `SDL2.dll` goes next to the executables. The rest of the
  executable needs only system DLLs (the Universal CRT, Winsock, IP Helper: Windows 10 or later);
  pthreads and the C++ library are linked in. It is a console program: the log shows in the
  console and can be redirected.
- `viper-setup` on Windows: the antivirus holds each file just made for a moment, so zig's
  renames in its cache, the removal of an old build folder or the copy of `SDL2.dll` failed now
  and then with access denied, each run on another file. `run()` tries a zig command again (up to
  3 times, 0.5 s and 1 s apart) when its output says access denied, permission denied or "unable
  to rename temporary"; `retry()` does the same for the Python steps that raise `PermissionError`
  (staging the files, removing `work/`, `generated/` and `build/`, extract, recomp, the DLL's
  copy). Any other failure stops at once, so the retries cost nothing when the build works. The
  errors are printed before the double-click window's "Press Enter" (they used to come after it,
  from Python's exit).
- A `make WIN=1` cross-build from macOS with mingw-w64 came first (0.10.0, tested in link play
  on one Windows PC); the package replaced it.
- Code changes, all under `#ifdef _WIN32`:
  - `net.c`, `portmap.c`: Winsock (started before the first name lookup), `ioctlsocket` for
    non-blocking sockets, `SIO_UDP_CONNRESET` off (otherwise an ICMP "port unreachable" makes the
    next `recvfrom` fail);
  - `main.c`: executable path from `GetModuleFileNameA`, the first-run scripted passes pass their
    variables through the inherited environment (`cmd.exe` has no `VAR=value cmd`), no
    `RT_INPUT_FIFO`; the options-apply restart quotes its arguments, since the C runtime's
    `_execv` joins them with spaces (a path with spaces would split); the console's QuickEdit mode
    is off while the game runs (a click in the console would suspend the game at its next log
    line), and back as it was at exit;
  - `runtime.h`: `localtime_r`, `setenv`, `unsetenv` mapped to the MSVC runtime;
  - `voodoo/emu.h`: GCC rejects `inline` twice, so `ATTR_FORCE_INLINE` is MAME's own definition
    (`always_inline` alone) when the compiler is not Clang;
  - libnatpmp needs its `wingettimeofday.c` on Windows (added to `third_party/`).

### MAME oracle (development tool)

MAME (`brew install mame`) runs the same sets; `roms/` can be passed directly as its rompath,
and `MAME_SET=<set>` selects the game (default `thrild2`). Its debugger, driven by Lua scripts
(`-debug -debugger none -autoboot_script`), provides reference values:
- `tools/mame_bp.sh` + `tools/mame_bp.lua`: breakpoints that print r0, r3–r8, LR, r1 and one
  extra expression (`MAMEBP=addr,… MAMEBP_EXTRA='d@addr'` or a register, e.g. `r31`). The
  recompiled-side equivalent is `RT_BP=addr,…` (plus `RT_BP_MEM`, `RT_BP_STOP`). It fires at
  function entries; for other instructions, recompile with `RECOMP_PROBES=addr,…` and build with
  `EXTRA=-DRT_TRACE`;
- `tools/mame_dumpram.lua`: dumps RAM at a given time;
- watchpoints (`wpset`) and video snapshots via Lua, to compare memory accesses and screens.

Recompiled-side tools:
- `RT_INPUT="t:port=hex,…"`: scripted inputs. Ports 0–7 are digital; 10–13 are signed analog;
- `RT_AN0..3`: force analog values;
- `RT_FPS_STATS=1`: counts distinct frames per emulated second; with the GPU renderer, each second
  the vsyncs and frames in between shown, and a second line: the swaps (average and longest, how
  far apart they return), the game's thread (time it waited for the lists, how far behind real
  time, resyncs, the frames in between's CPU time) and the audio frames missing;
- `RT_GL_FINISH=1`: `glFinish` after each swap (a hard GPU sync). The default with NVIDIA's
  driver on Windows (`GL_VENDOR`, read once; `RT_GL_FINISH=0` turns it off): at 60 Hz the swap
  returned at once and the loop's turns came 8–25 ms apart, so 90 of 2400 frames in between
  missed their vsync in a race; with it the turns are 16.4–17.0 ms apart and 7–10 miss. Not
  with AMD's: on an RX 9070 XT at 180 Hz the swap returns at each vsync already (5.1–6.0 ms
  apart) and 0.5% of the frames are off their vsync with or without it;
- `RT_PROFILE=seconds`: a virtual-time profiler;
- `RT_I2C_LOG=1`, `RT_SC_LOG=1`, `RT_BP=…`;
- `RT_MMIO_FROM=seconds` starts the `RT_MMIO_LOG` log at that emulated time;
- the link-play test switches of section 5e (`RT_NET_*`, `RT_INPUT_FIFO`);
- `tools/contact_sheet.py`: builds contact sheets from dumped frames.

Notes:
- In MAME the BIOS spends about 2.9 s more before starting the kernel; we skip that time.
- MAME's gdbstub does not support the MPC8240.

## 7. Next steps

1. Graphics: catalogue what is left after the multibase fix, against real
   references (gameplay videos or real hardware). MAME's core shares the same bugs, so it is not a
   reference for graphics.
2. GPU renderer (section 5f): the Switch port.
   Further software rasteriser optimisation (SIMD, less contention).
3. CMake builds for Windows and Linux, CI.
4. Distributable package: done for Windows x86-64, Linux x86-64 and macOS arm64 (`dist/`,
   `viper-setup` builds the games on the player's computer from their CHD).
   RecompLauncher: `dist/recomplauncher.json` goes at the top of each package (with
   `prepare.version` set to the release version, so an update rebuilds the games). Its setup
   step runs `viper-setup --prepare --roms <player's folder> thrild2 gticlub2 xtrial code1d`
   ("progress" lines, no prompt): one version of each game, a tile each. The schema has no
   field for art: the tiles' art and the listing's title are set on recomplauncher.com (its
   `name` is shown only for a build added from a folder). Play runs `viper-setup --play` (`start.args`, always passed) followed by the
   tile's set name (`games[].args`) and the Mode setting's args, in an order the spec leaves open:
   `--play` takes the first argument that is a set name, wherever it is (none: thrild2, else the
   first set built), passes the others on, and execs the built executable before importing the
   build modules, or exits with 66 if it is not built. (In 0.16.0 `--play <set>` was in the tile's
   args only, and a Play that did not pass them ran the setup.)

## 8. Usage

```sh
brew install sdl2               # SDL2 (Linux: libsdl2-dev)
pip3 install --user capstone    # only for tools/ppcdis.py
make games                      # list the game profiles
make check   GAME=thrild2       # verify roms/ against the expected SHA1s
make -j8 game GAME=thrild2      # extract + recomp + build in one step
make extract GAME=thrild2       # roms/thrild2/ -> work/thrild2/
make recomp  GAME=thrild2       # work/thrild2/ -> generated/thrild2/*.c + game_config.h
make -j      GAME=thrild2       # ./td2   (GAME defaults to thrild2)
make distclean GAME=thrild2     # removes work/, generated/, build/ of that game and its saved NVRAM
python3 recomp/coverage.py thrild2 [module]   # coverage report
./td2                           # play (SDL window), enhanced mode
./td2 --classic                 # play, classic mode
./td2 --headless --seconds 5    # headless run with log (testing)
RT_INPUT="12:3=fb,12.2:3=ff" ./td2 --headless ...   # scripted input (s:port=hex; 10-13 analog, 20-23 light guns)
make EXTRA=-DRT_TRACE           # ring buffer of the last executed blocks, included in dumps
RT_MMIO_LOG=10000 RT_MMIO_RANGE=fe000000-feffffff ./td2   # log MMIO accesses
./td2 --frames DIR --frame-every 60   # dump video frames (PPM)
RT_SC_LOG=1 ./td2                     # log kernel syscalls
RT_VOODOO_LOG=1 ./td2                 # messages from MAME's Voodoo core
RT_VOODOO_TEXLOG=1 ./td2              # log each new texture setup (format, LODs, base registers)
make EXTRA=-DRT_RASTER_STATS          # log the pixels drawn per rasterizer mode combination
RT_VOODOO_VRAMDUMP=vram.bin:1300 ./td2 --headless ...   # dump the whole VRAM at frame 1300
RT_CF_LOG=1 ./td2 --headless ...      # log each CF read command (LBA, sectors): which game files load
./gticlub2 --net-host                 # link play: host a session (the code is in the log and the lobby)
./gticlub2 --net-join "XXX XXXX"      # link play: join it with its code
./gticlub2 --classic --headless --realtime --net-id 2 --net-peer 127.0.0.1:24700   # a linked test node, ID 2
```
