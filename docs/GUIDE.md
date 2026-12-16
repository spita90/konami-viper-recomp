# Guide

The details behind the [README](../README.md): the enhanced mode's options, saves, the notes on
each version, the files and their SHA1, and building from the sources step by step. The
technical design is in [ARCHITECTURE.md](ARCHITECTURE.md).

- [Enhanced and classic mode compared](#enhanced-and-classic-mode-compared)
- [Enhanced mode](#enhanced-mode)
- [Saves and command-line options](#saves-and-command-line-options)
- [Game notes](#game-notes)
- [Required files and their SHA1](#required-files-and-their-sha1)
- [Build in detail](#build-in-detail)
- [Repository layout](#repository-layout)

## Enhanced and classic mode compared

|                     | Enhanced                                                                                                           | Classic                   |
| ------------------- | ------------------------------------------------------------------------------------------------------------------ | ------------------------- |
| **Starting a game** | START GAME from the menu                                                                                           | Insert coins, press START |
| **Main screen**     | Menu: START GAME, MULTIPLAYER, OPTIONS, SUPPORT, QUIT over the attract mode                                        | Attract mode              |
| **Options**         | OPTIONS: course difficulty, language, sound, window or fullscreen, resolution, frame rate, aspect ratio, filtering, renderer, fps counter | None                      |
| **Pause**           | Esc, or Back on a gamepad: RESUME, CONTROLS or MAIN MENU (not in multiplayer)                                      | None                      |
| **Ranking name**    | Typed on the keyboard                                                                                              | Chosen with the wheel     |
| **Multiplayer**     | MULTIPLAYER: up to 4 players over the Internet, with a session code                                                | Linked cabinets only      |
| **Resolution**      | AUTO (the default, up to 3X) or 1X to 6X: 512×384 to 3072×2304 (with the software renderer, up to 2X)            | 512×384, as the original  |
| **Aspect ratio**    | 4:3, 16:10, 16:9 or 21:9 (the 3D scene widens; the HUD stays in the centre)                                        | 4:3, as the original      |
| **Graphics**        | Drawn by the GPU (OpenGL 3.3), or by the CPU as in classic                                                         | Drawn by the CPU          |
| **TEST MODE**       | None (TEST, SERVICE and COIN are ignored)                                                                          | F2                        |
| **Save file**       | `td2_enhanced_nvram.bin`, separate from the classic one                                                            | `td2_nvram.bin`           |

## Enhanced mode

- **Menus:** drawn with each game's own font, in English or Italian. They follow the language
  chosen in the game; with Japanese they are in English.
- **Options**, on four pages. Left and right change a value (held, they repeat).
  - **Game:** the difficulty of each course, the language (English or Italian; Thrill
    Drive 2 JAA and AAA also offer Japanese), and the speedometer, km/h or mph.
  - **Sound:** attract sound, music in game, music and effects volume; in Thrill Drive 2 also
    SCREAM, which turns off the scream in the attract mode and in the races.
  - **Display:** window or fullscreen (F11 also switches it), the rendering resolution, and an
    fps counter. RESOLUTION renders the 3D scenes and the HUD at N times 512×384: 2X is
    1024×768, 3X fits 1080p, 4X 1440p, 6X 4K (5X and 6X for fast GPUs). AUTO, the default, picks
    the smallest one that covers the picture's height in the window or on the screen, up to 3X,
    and follows the window when it changes (the menu shows which, e.g. AUTO 3X); 4X to 6X only
    when chosen. 3X and above need the HARDWARE renderer, and each step costs the GPU more (6X
    draws 36 times the pixels of 1X, more with 60 or 120 FPS); check the fps counter. With 60 or
    120 FPS on a screen faster than 120 Hz, 6X can drop frames even on a fast GPU: 5X then. With the SOFTWARE renderer AUTO stays at 1X, and 2X needs about twice the CPU time.
  - **Filtering:** ORIGINAL (the game's own smoothing) or DISABLED, which turns off the smoothing
    of enlarged textures, for hard texel edges, and scales the picture to the window without
    smoothing: sharp pixels, at 1X too. The filtering of distant textures stays the game's.
  - **Renderer:** HARDWARE (the default) draws the 3D graphics on the GPU, with OpenGL 3.3, on the
    dedicated GPU of a laptop that has two: much less CPU time, and 2X costs about the same as 1X.
    SOFTWARE draws them on the CPU, as the classic mode, pixel for pixel as the original
    hardware. The pictures are the same, except translucent surfaces, whose colours can differ
    slightly. Changing it restarts the game; a computer without OpenGL 3.3 stays on SOFTWARE.
  - **Frame rate**: ORIGINAL (the game's 29 fps), 60 or 120 FPS (120 only with a
    screen that fast). The pictures come every vsync, every other one or every third, so that
    they stay evenly spaced: on a 144 Hz screen 120 gives 72 and 60 gives 48; with the screen set
    to 120 or 60 Hz they are exact. The pictures between two of the game's are made from the same 3D scene
    with every object moved to where it is at that moment; the game itself, its speed and multiplayer do not change. It
    needs the HARDWARE renderer, and it shows the game about a frame and a vsync later (35 ms
    plus 17 ms at 60 Hz, plus 8 ms at 120 Hz). On a screen
    slower than the rate chosen it follows the screen; moved to another screen, it follows that
    one within a moment. Each frame in between costs the computer some work (about 1.6 ms of one
    core on an Apple M4 Pro, and a drawing of the scene on the GPU): at the highest rates and
    resolutions, check the fps counter.
  - **Draw distance** (GTI Club 2, not an option): the enhanced mode always draws the scenery
    twice as far as the original. Its detailed models are kept twice as far before switching to
    the simpler ones, and its farthest groups of buildings and objects are drawn twice as far.
    The game's speed does not change. The cars keep their original detail, and the classic
    mode keeps the original distances.
  - **Aspect ratio:** 4:3 (the original), 16:10, 16:9 or 21:9. A wider format shows more of the
    3D scene on the left and right, with the same vertical field of view; the window widens to
    match. The HUD and the 2D screens keep their 4:3 layout in the centre, and a few 2D effects
    (the noise on Thrill Drive 2's crash screen) cover only that part.
  - **Controls:** the stick response: LINEAR, SOFT (quadratic) or EXTRA SOFT (cubic, the
    default). With EXTRA SOFT, half of the stick's travel turns the wheel an eighth, for finer
    steering near the centre; full travel is still full lock. And the rumble strength, from
    OFF to 4.0X (1.0X by default; see [Rumble](#rumble)). Also in the pause menu, and they
    apply at once. On Windows also the wheel's force feedback and INPUT MAPPING, the bindings
    of every action (see [Steering wheels](#steering-wheels-and-force-feedback)).
- **Saving the options:** game and sound options are the game's own TEST MODE settings, stored
  in its NVRAM. The game reads them only at boot, so on leaving OPTIONS it restarts, which takes
  a few seconds. Display options are saved in `<executable>_enhanced_settings.ini`
  (`--settings FILE` to use another file).
- **Pause:** Esc, or the gamepad's Back (Select, View) or Guide button, pauses a game, with
  RESUME, CONTROLS and MAIN MENU. Back is there because Steam and the consoles often keep Guide
  for themselves; it never quits. MAIN MENU brings the game back to the attract mode in a few
  seconds, behind a loading screen. In the attract menu, Esc goes back from a submenu, and quits
  from the main menu.
- **Ranking name:** when a result enters the rankings, type the initials on the keyboard
  instead of turning the wheel. Backspace deletes, Enter ends the name early. Left and right
  still browse the letters, and the accelerator (or START) takes the one shown, so a gamepad
  works too (D-pad left and right, then R2 or A). In Code One Dispatch a steering wheel browses
  them too: turn it left or right and hold it there to keep going.
- **Multiplayer:** up to four players race together over the Internet, as linked cabinets did;
  the CPU cars fill the rest of the grid (Thrill Drive 2 races 4 cars, GTI Club 2 6).
  - **Hosting:** MULTIPLAYER → HOST A GAME. The game opens its port on your router by itself
    (NAT-PMP or UPnP, which most home routers have) and shows a **session code** of 7
    characters: send it to the other players. The lobby lists the four players; START GAME
    starts the race for everyone once at least one player has joined. CLOSE THE SESSION ends
    it.
  - **Joining:** MULTIPLAYER → JOIN A GAME, then type the code or paste it (Cmd+V or Ctrl+V)
    and press Enter. You become PLAYER 2, 3 or 4 and wait in the lobby; when the host starts,
    your game starts too. LEAVE THE SESSION takes you back to the main menu.
  - No server and nothing to install. If the router does not open the port (UPnP and NAT-PMP
    off, or a provider's CGNAT), the lobby says so: open UDP port 24700 by hand to host.
    Joining needs nothing on your side.
  - Everyone plays the same game version (the same executable, for example `td2` with `td2`):
    different versions do not link, and the lobby says so.
  - While a session is open, the lobby is the main menu, and there is no pause. A player whose
    connection drops stays on the track standing still (GTI Club 2) or leaves the race
    (Thrill Drive 2), and races on if the connection comes back.
- **Extra modes** (all versions): EXTRA in the main menu lists alternative rules for a race; choosing one
  starts a game with them, and they end with that game. The normal START GAME plays the game as
  it is.
  - **Gravity** (GTI Club 2): every 10 seconds the gravity changes, light (0.1 to 0.5 times the
    normal one) and heavy (2 to 4 times) in turn, and one change in three starts with 5 seconds
    at zero G. Light, the car grips less and bumps throw it far; heavy, it sticks to the
    road and lands hard; at zero G it drifts slowly upwards
    once a bump lifts it. The CPU cars fly by the same gravity. The time is 1.2 times longer
    (at the start and at every checkpoint).
  - **Speed** (both games): as in the film, a bomb arms itself once the car reaches 50 km/h
    (30 mph with the speedometer in mph); from then on 2 seconds below it set it off, and the
    race ends there. In Thrill Drive 2 you drive the bus: the car select shows it for 3 seconds,
    time to choose the transmission (shift up for manual), and the wheel does not change it.
  - **Pass the bomb** (GTI Club 2): 3 seconds after the start a car gets a bomb with a 25-second
    fuse; touching another car passes it on (not straight back for 5 seconds). The marker over
    the car with the bomb blinks, and the top of the screen says which car has it (by its marker:
    TOP, 2ND, ...), ahead or behind, and how far. The time is 1.2 times longer. When it explodes, that car goes up in
    flames and stands still for 4 seconds (yours: no accelerator, brake held), and soon another car gets a new
    bomb.
  - **Elimination** (GTI Club 2): every 45 seconds the last car is out and stops. If it is you,
    your race ends. The goal does not end the race: you race on round the course until one car
    is left (the line gives a third of its usual time). Win, and the game takes you to its next
    course, with all the cars again.
  - **Police** (Thrill Drive 2): you are the police, in the white and blue police car (the car
    select shows it for 3 seconds, time to choose the transmission), the CPU cars are on the run. After a 6-second head start, staying right on one (within about 2.5 m)
    for 3 seconds in a row arrests it (the percentage shows how far the arrest is; moving away starts it
    again), and it stops for the rest of the race. With all of them arrested the
    race ends. The course's own police car does not show up in this mode.
- **Deluxe cabinet:** in every version the enhanced mode declares the cabinet with the
  force-feedback steering wheel and the handbrake, as Thrill Drive 2 JAA and AAA and GTI Club 2
  JAB have. Thrill Drive 2 EBB and GTI Club 2 EAA then have the handbrake, and the game sends its
  force feedback, to a wheel's motor and as gamepad rumble. The classic mode
  keeps each version's own cabinet.
- **Separate saves:** the enhanced mode keeps its own NVRAM, `<executable>_enhanced_nvram.bin`,
  so it never changes the classic mode's settings. Delete that file to set it up again.
- **Fast boot:** the game boots at full speed, muted, behind a LOADING screen, until the
  attract mode starts.

## Saves and command-line options

**Saves:** the calibration and the game's settings (volume, difficulty and so on) are saved to
`<executable>_nvram.bin`, next to the executable, for example `td2_nvram.bin`. To redo the
calibration, delete that file.

**Command-line options:**

```
./td2 --classic          classic mode (the default is the enhanced mode)
./td2 --scale 3          window scale (default 2, or the size of the last run)
./td2 --volume 2         audio gain (default 1)
./td2 --headless --seconds 30        no window/audio, runs as fast as possible (testing)
./td2 --frames DIR --frame-every 60  dump video frames as PPM (with --headless)
./td2 --help             all options
```

**Gamepad:** the left stick steers, with a deadzone rescaled so the travel past it is all
used. The wheel follows the stick as fast as it follows the keys (a quarter of a second from the
centre to full lock), as a real wheel turns: a stick flicked to full lock in one frame flipped
GTI Club 2's car over. The right stick is a second pair of pedals, proportional (up accelerates, down brakes),
for controllers whose triggers are digital (Nintendo Switch Pro). Of the triggers, the right
stick and the buttons, the strongest pedal wins. Only one controller is read: unplugging it
releases its controls and takes the next one, and the window losing the focus releases
everything held. These variables tune it (classic mode too), for example
`RT_STICK_CURVE=1 RT_STICK_DEADZONE=0.08 ./td2`:

| Variable              | Default | Range | Effect                                                   |
| --------------------- | ------- | ----- | -------------------------------------------------------- |
| `RT_STICK_DEADZONE`   | `0.10`  | 0–0.5 | stick deadzone, rescaled to keep the full travel         |
| `RT_STICK_CURVE`      | `3.0`   | 1–3   | steering exponent: 3 cubic (EXTRA SOFT), 1 linear        |
| `RT_TRIGGER_DEADZONE` | `0.03`  | 0–0.5 | trigger deadzone                                         |
| `RT_STEER_SPEED`      | `4`     | 1–100 | steering travel per second, centre to full lock          |

F9 logs the raw stick and the steering sent to the game, ten times a second.

### Steering wheels and force feedback

The ports use every USB game device that is attached: a wheel base, pedals, a shifter, a
handbrake, a button box, an arcade encoder. On Windows through DirectInput; on macOS and Linux
through SDL. Gamepads keep the layout above (and their rumble).

- **A wheel works when it is plugged in**: its first axis steers, with full
  lock at 30% of its turn (about 270 degrees in all on a 900 degree wheel, as on a cabinet;
  STEERING RANGE changes it), its pedals are the accelerator, the brake and, the clutch, the
  handbrake; its D-pad moves through the menus and the selections; a Logitech wheel's paddles
  shift up (right) and down (left), and the Logitech H shifter's gears are GEAR 1 to 6; on a
  G920 or a G923 for Xbox, A is START and confirms in the menus, B goes back, the menu button
  pauses. Each of
  these is set only while the action has nothing but keys, so what you bind yourself stays.
- **Tested with a Logitech G920** on Windows, macOS and Linux: steering, pedals, paddles,
  buttons and force feedback.
  - Windows: the G920 and the G923 for Xbox start in Xbox mode, where Windows sees them as a
    gamepad (USB id `046D:C261` for the G920). Logitech G HUB switches them to wheel mode
    (`046D:C262`): install it, then plug the wheel in again. In `joy.cpl` the wheel then shows
    as "Logitech G HUB G920 Driving Force Racing Wheel USB".
  - Linux: the kernel's driver gives the force feedback; where it does not start (the G920 on
    kernel 7.3), `70-viper-wheels.rules` is needed (below, under force feedback).
- **An H shifter** (GEAR 1-6): the cabinets have a sequential lever, so the port shifts up or
  down for you until the game is in the gear you put the lever in (GTI Club 2 and Thrill Drive 2
  with the manual gearbox, five gears: sixth is fifth, there is no reverse). In neutral nothing
  happens. In Thrill Drive 2 the manual gearbox is chosen by holding SHIFT UP (a paddle) when
  you confirm the car. Xtrial's lever leans the truck, so the shifter does nothing there.

- **INPUT MAPPING** (OPTIONS → CONTROLS, or the pause menu's CONTROLS) lists the driving
  actions: the steering axis, steer left and right, accelerator, brake, handbrake, shift up and
  down, GEAR 1 to 6, START (in a race, the view), the pause, and MENU OK and MENU BACK (to
  confirm and go back in the menus from a wheel's buttons). COIN, TEST, SERVICE and the menus'
  moves keep the keys of the table above (and a wheel's D-pad; A and B on a G920 or G923 for
  Xbox are also MENU OK and MENU BACK). Enter on an action waits
  ten seconds for a key, a button, a hat direction or an axis and adds it; Left removes the last
  one; Esc cancels. Each action takes up to four bindings, from any devices: the keyboard and a
  wheel together, two shifters, and so on. RESET TO DEFAULTS brings back the keys of the table
  above.
  - An axis is learned as it is bound: which way it moves, and whether it rests at one end (a
    pedal) or in the middle. For the steering axis, turn the wheel to the right.
  - The menus keep their own keys (arrows, WASD, Enter, 1, Backspace, Esc), which cannot be
    taken away; the menu actions are for a wheel's buttons and hat.
  - The devices found are listed below the actions as J1, J2, ..., as the bindings name them.
- **The devices are remembered** by their USB ids and product name, not by the order the system
  lists them in, in `<executable>_controls.ini` next to the executable (`td2_controls.ini`),
  shared by the enhanced and the classic mode. The file can be edited by hand; its comments
  give the format.
- **A base that is two devices.** A Fanatec base shows up in Windows as two devices with the
  same name, and only one of them has the motor (not always the one that steers). Both are
  kept and told apart by their shape (`FANATEC Wheel [A8 B108]`), and the force feedback looks
  for the motor among the devices of the same name: the one on which the effect really starts
  is used.
- **Force feedback** is the game's own. The games drive the cabinet's steering motor (on or
  off, left or right, a torque of 0 to 15), and that command becomes a constant force on the
  wheel's motor: the centring, the kerbs and the crashes come from the game. It plays in a
  race and stops in the menus, in the pause and when the window loses the focus. The cabinet's
  spring is there too, always: the wheel comes back to the centre also when the game's motor is
  off (the car in the air), with the same strength setting.
  - WHEEL FORCE FEEDBACK is its strength in percent: 100 is the cabinet motor's torque as it
    is, 0 turns it off, up to 200. It starts at 60: the full torque felt too strong on a G920.
  - FFB DEVICE is AUTO (the steering device and those of the same name, else the first device
    with a motor) or one device.
  - FFB DIRECTION: if the wheel pulls away from the centre instead of towards it, switch it to
    INVERTED, or let DETECT FFB DIRECTION find it: it pushes the wheel briefly and watches which
    way it turns (let go of the wheel; nothing has to be bound for it).
  - TEST FFB shakes the wheel for a moment; its value says OK, or why no motor was found
    (another program holding the wheel is the usual reason).
  - On Linux the force feedback goes through the kernel's driver of the wheel. macOS has no
    force feedback driver for wheels, so the ports speak the wheel's own protocol: the Logitech
    wheels for now (G920 and G923 Xbox, checked on a G920; G25, G27, G29, Driving Force GT and
    older, not checked yet). Other makes steer and brake on macOS, without force feedback.
  - On Linux the ports speak that protocol too when the kernel's driver gives no force feedback.
    On kernel 7.3 the G920's and the G923 for Xbox's does not start (`Unable to initialize force
    feedback support, errno -110` in `dmesg`: a regression of 7.3, 7.2 is fine). The protocol
    goes through the wheel's `/dev/hidraw` node, which most distributions give to root only:
    TEST FFB then says NO HID PERMISSION. The Linux package holds `70-viper-wheels.rules`
    (`dist/` in the repository), which gives the node to the user at the computer:
    `sudo cp 70-viper-wheels.rules /etc/udev/rules.d/`, then
    `sudo udevadm control --reload && sudo udevadm trigger`, and plug the wheel in again.
- WHEEL RANGE is the part of the axis that is full lock, in percent (lower it on a 900 degree
  wheel, or set the rotation in the wheel's own software: the cabinets turn about 270
  degrees); WHEEL DEAD ZONE a dead zone around the centre.
- PEDAL CALIBRATION, for pedals that do not reach the end of their axis (a brake stopped by a
  rubber bumper). Feet off the pedals and OK; then press each pedal
  once, as far as in your hardest braking, and let it go: its bar shows where it went, and its
  name turns green when it is taken. OK saves, BACK cancels. A pedal not pressed keeps what it
  had; the brake is then full at 80% of the travel taken.
- A device with bindings is no longer used as a gamepad too. Linux and macOS have no device
  backend yet: there the keyboard bindings of the file work, wheels do not.

### Rumble

In the enhanced mode the gamepad vibrates with the force-feedback motor of the cabinet's
steering wheel: the game drives the motor (in every version, since the enhanced mode declares
the cabinet that has it), and its force becomes vibration.

- **Strength:** the motor's force, 0 to 15, is stretched where the games use it: forces 3 to
  11 span 25% to 100% of the pad's vibration at 1.0X, so the changes in a race can be felt.
  RUMBLE STRENGTH (OPTIONS → CONTROLS, or the pause menu) scales it: 0.5X halves it, 2.0X
  doubles it up to the pad's maximum, OFF turns it off. `RT_RUMBLE=0` to `2` sets the same
  value at launch (`0.5` is 1.0X).
- **Direction:** when the wheel pulls to the left the pad's left motor (the heavy one) leads,
  to the right its right motor (the light one); the other follows at 35%.
- **When:** in a race. It stops in the menus, in the pause, when the window loses the focus
  and on exit.
- **Test:** F8 (or Capture on a Switch Pro controller) vibrates for a second at full strength
  on both motors, with the chosen RUMBLE STRENGTH, and logs the motor and the output for
  30 seconds.
- **No vibration?** The pad must expose rumble to the system. On Linux some pads in their
  generic mode do not (the log says "Controller rumble failed … not supported"), while their
  Xbox (XInput) mode does: on a GameSir Nova Lite, for example, hold Menu + View for 2 seconds,
  on the USB receiver or the cable, until the system sees an Xbox 360 controller. Launched
  from Steam, Steam Input handles the rumble itself. Also check the pad's own vibration
  setting, which some pads keep.
- **macOS:** SDL drives the rumble, also on Switch Pro controllers. `RT_RUMBLE_BACKEND=apple`
  tries Apple's GameController/CoreHaptics instead, for one Switch Pro controller; it exists
  only in a build from the sources with `make`.

The environment variables for debugging are described in
[ARCHITECTURE.md](ARCHITECTURE.md).

## Game notes

**Thrill Drive 2 EBB** (`thrild2`)

- Boots like the original board; attract mode, coin-up, menus and TEST MODE work.
- Fully playable at the original 30 fps, with correct sound.
- Its cabinet has no handbrake and no force-feedback motor. The enhanced mode declares the JAA and
  AAA cabinet instead, so there the handbrake works and the game drives the motor (see
  [Enhanced mode](#enhanced-mode)).

**Thrill Drive 2 JAA and AAA** (`thrild2j`, `thrild2a`)

- JAA is in Japanese with prices in yen; AAA is in English with prices in Hong Kong dollars.
- They share the same CF card, and the region comes from the NVRAM. The game code is the same
  as EBB's.
- Their cabinet is the GTI Club 2 JAB one: a handbrake and a force-feedback steering wheel
  ("MOTOR TYPE: K-TYPE"). The automatic calibration uses the GTI Club 2 JAB script, handbrake
  included.
- The first-run calibration also sets JAA's currency to Japanese yen: its starting NVRAM has
  U.S. dollars, and its TEST MODE cannot change it.
- Ver EAA (MAME `thrild2c`) is not supported: MAME marks its only known CF dump as bad.

**GTI Club 2 JAB** (`gticlub2`)

- Playable, including the handbrake.
- Its cabinet has a force-feedback steering wheel ("MOTOR TYPE: K-TYPE"). The game calibrates
  the steering by turning the wheel with the motor, and the step fails if the wheel does not
  move. During the first-run calibration the runtime simulates a motorised wheel, so the step
  passes. In play the motor is ignored and the wheel follows your keyboard or gamepad.
- The first-run calibration takes a few seconds, because of the motor test.

**GTI Club 2 EAA** (`gticlub2ea`)

- Boots like the original board; attract mode, coin-up, car and course selection, races and
  TEST MODE work.
- MAME notes that this version needs DIP switch SW:3 on, otherwise it shows "GAME MODE LOCKED!
  PLEASE SET THE PASSWORD". The profile sets it.
- The EAA cabinet has no handbrake and no force-feedback motor: the version code in its NVRAM
  selects a cabinet configuration without them. The enhanced mode declares the JAB cabinet
  instead, so there the handbrake works and the game drives the motor.

**Xtrial Racing JAB** (`xtrial`)

- Boots like the original board; attract mode, truck and course selection and races work.
- The first-run calibration sets the steering, the motor, the pedals and the handbrake, and
  NETWORK ID 1 (the dumped cabinet was the second of a linked pair).
- Enhanced mode: no frames in between (the wheels jerked around the trucks at 60 and 120 FPS),
  so FRAME RATE is not offered. The H shifter does nothing: the cabinet's lever leans the truck.

**Code One Dispatch Ver 1.21 UAD and Ver 1.16 UAB** (`code1d`, `code1db`)

- Boot like the original board; attract mode and missions work.
- At every start the cabinet turns its wheel with the motor to check it (DEVICE CHECK). The
  port passes it in the background, with the screen black for a few seconds: your wheel does
  not move.
- The first run sets the sound options (volume, attract sound, sirens and music), and in UAB the
  book-keeping clock its NVRAM lacks.
- Each version has its own DS2430 in its folder: from `kviper/` they need only the BIOS.
- No link play yet, so the main menu has no MULTIPLAYER.

**Jurassic Park III EBC and UBC** (`jpark3`, `jpark3u`)

- Boot like the original board; attract mode, stages, TEST MODE and GUN CHECK work. The two
  versions share the CF card; the region comes from the NVRAM.
- The guns are aimed with the mouse (a crosshair pointer) or a gamepad's left stick, and fire
  with the left button, R2 or the accelerator's bindings; the right button, L2 or the brake's
  bindings reload (a shot off the picture). The ESCAPE buttons are on the steering's bindings.
  One player for now.
- The first run calibrates the guns (SCREEN CALIBRATE at the centre of the picture) and sets the
  sound options: the dumps have the attract mode silent and the volume at 4.
- Enhanced mode: LANGUAGE (English or Japanese: HOW TO PLAY, the subtitles and the HUD),
  widescreen (the guns cover the whole wider picture), frames in between (60 and 120 FPS). The
  attract mode's menu is at the upper left.
- OPTIONS → CONTROLS (and the pause menu's CONTROLS) has CROSSHAIR: the system's pointer
  (SYSTEM, the default), a crosshair in white, red, green, yellow, cyan or magenta with a black
  edge, and then CROSSHAIR SIZE (small, medium, large), or OFF, no pointer at all, for a real
  light gun that moves the mouse and has its own sight. Saved as `crosshair` and
  `crosshair_size` in the settings file. Classic mode has no menu: its sight is always the
  white crosshair, medium.
- OPTIONS → GAME has SHOT FLASH: ON (the default) flashes the screen at each shot, as the
  cabinet did for its optical guns; OFF leaves the picture as it is. The shots hit the same
  either way (the sight comes from the mouse or the stick). Saved as `shot_flash`. Classic mode
  keeps the flash.
- No link play (the cabinets were not linked), so the main menu has no MULTIPLAYER.
- The other versions are not supported yet.

## Required files and their SHA1

For a build from the sources, the layout of `roms/` is the same as a MAME rompath: you only need
`kviper/` plus the folders of the games you want to build. The release packages' `viper-setup`
finds the files in any layout, loose or in MAME's zips, by their name and SHA1.

```
roms/
├── kviper/        941b01.u25, ds2430.u3             Viper BIOS set, shared by every game
├── thrild2/       a41b02.chd, a41ebb_nvram.u39      Thrill Drive 2 (ver EBB)
├── thrild2j/      a41a02.chd, a41jaa_nvram.u39      Thrill Drive 2 (ver JAA)
├── thrild2a/      a41a02.chd, a41aaa_nvram.u39      Thrill Drive 2 (ver AAA)
├── gticlub2/      941b02.chd, 941jab_nvram.u39      GTI Club: Corso Italiano (ver JAB)
├── gticlub2ea/    941a02.chd, 941eaa_nvram.u39      Driving Party: Racing in Italy (ver EAA)
├── xtrial/        b4xb02.chd, b4xjab_nvram.u39      Xtrial Racing (ver JAB)
├── code1d/        922d02.chd, m48t58_uad.u39,       Code One Dispatch (Ver 1.21, ver UAD)
│                  ds2430_code1d2.u3
├── code1db/       922b02.chd, m48t58_uab.u39,       Code One Dispatch (Ver 1.16, ver UAB)
│                  ds2430_code1d.u3
├── jpark3/        b41c02.chd, b41ebc_nvram.u39      Jurassic Park III (ver EBC)
└── jpark3u/       b41c02.chd, "b41 ua rtc.u39"      Jurassic Park III (ver UBC)
```

| File                                    | What it is                                                   | SHA1                                       |
| --------------------------------------- | ------------------------------------------------------------ | ------------------------------------------ |
| `kviper/941b01.u25`                     | Viper board BIOS (GM941B01)                                  | `66ff268d5bf78fbfa48cdc3e1b08f8956cfd6cfb` |
| `kviper/ds2430.u3`                      | DS2430A 1-Wire EEPROM                                        | `ed7cd9b2763b3e377df9663943160f9871f65105` |
| `thrild2/a41b02.chd`                    | Thrill Drive 2 (EBB) CF card                                 | `0426f4bb9001cf457f44e2c22e3d7575b8049aa3` |
| `thrild2/a41ebb_nvram.u39`              | Thrill Drive 2 (EBB) NVRAM (M48T58)                          | `e14ea2ba95b72edf0a3331ab82c192760bfdbce3` |
| `thrild2j/` or `thrild2a/` `a41a02.chd` | Thrill Drive 2 (JAA/AAA) CF card, shared: one copy is enough | `bbb71e23bddfa07dfa30b6565a35befd82b055b8` |
| `thrild2j/a41jaa_nvram.u39`             | Thrill Drive 2 (JAA) NVRAM                                   | `085f40816befde993069f56fdd5f8bd6ccfcf301` |
| `thrild2a/a41aaa_nvram.u39`             | Thrill Drive 2 (AAA) NVRAM                                   | `768bcd46a6ad20948f60f5e0ecd2f7b9c2901061` |
| `gticlub2/941b02.chd`                   | GTI Club 2 (JAB) CF card                                     | `943bc9b1ea7273a8382b94c8a75010dfe296df14` |
| `gticlub2/941jab_nvram.u39`             | GTI Club 2 (JAB) NVRAM                                       | `2753dda42cdd81af22dc6780678f1ddeb3c62013` |
| `gticlub2ea/941a02.chd`                 | GTI Club 2 (EAA) CF card                                     | `dd180ad92dd344b38f160e31833077e342cee38d` |
| `gticlub2ea/941eaa_nvram.u39`           | GTI Club 2 (EAA) NVRAM                                       | `92e0ce01049308f459985d466fbfcfac82f34a47` |
| `xtrial/b4xb02.chd`                     | Xtrial Racing (JAB) CF card                                  | `d8d54f3f16b762bf0187fe29b2f8696015c0a940` |
| `xtrial/b4xjab_nvram.u39`               | Xtrial Racing (JAB) NVRAM                                    | `715968e3c9c15edf628fa6ac655dc0864e336c6c` |
| `code1d/922d02.chd`                     | Code One Dispatch (UAD) CF card                              | `01f35e324c9e8567da0f51b3e68fff1562c32116` |
| `code1d/m48t58_uad.u39`                 | Code One Dispatch (UAD) NVRAM                                | `10b1e68d409edeca5af70aff1146b7373eeb3864` |
| `code1d/ds2430_code1d2.u3`              | Code One Dispatch (UAD) DS2430A                              | `0c36ddf1e0c4dc6f6b46ec73d3e86eb58247fa42` |
| `code1db/922b02.chd`                    | Code One Dispatch (UAB) CF card                              | `4d288b5dcfab3678af662783e7083a358eee99ce` |
| `code1db/m48t58_uab.u39`                | Code One Dispatch (UAB) NVRAM                                | `67f9d9239c3e3ef8c967f26c45fa9201981ad848` |
| `code1db/ds2430_code1d.u3`              | Code One Dispatch (UAB) DS2430A                              | `49bd4e87d48f0404a091a79354bbc09cde739f5c` |
| `jpark3/` or `jpark3u/` `b41c02.chd`    | Jurassic Park III (EBC/UBC) CF card, shared: one copy is enough | `fb6b0b43a6f818041d644bcd711f6a727348d3aa` |
| `jpark3/b41ebc_nvram.u39`               | Jurassic Park III (EBC) NVRAM                                | `26868cf0d14f23f06b81f2df0b4186924439bb43` |
| `jpark3u/b41 ua rtc.u39`                | Jurassic Park III (UBC) NVRAM (0x1FF8 bytes, as in MAME)     | `6292ce0d32afdf6bde33ac7f1f07655fa17282f6` |

- **CHD hashes:** for a CHD, the hash is the CHD's internal SHA1, as shown by `chdman info`
  (or `build/tools/chdextract info`, which the build uses).
- **Checking your files:** `make check GAME=<id>` compares your files with this table. It also
  runs automatically before extraction.
- **Files you don't need:** `941a01.u25`, the other BIOS revision in `kviper`, is not used.
- **"Needs redump" is fine:** MAME flags `ds2430.u3` and the GTI Club 2 NVRAM dumps as "needs
  redump". This is expected.

## Build in detail

`make game` runs three steps, which you can also run one at a time:

```sh
make extract GAME=thrild2     # roms/thrild2/ -> work/thrild2/       (CF image, kernel, game modules)
make recomp  GAME=thrild2     # work/thrild2/ -> generated/thrild2/  (recompiled PowerPC code)
make -j8     GAME=thrild2     # generated/thrild2/ + runtime/ -> ./td2
```

- **After an update:** if `make -j8 GAME=<id>` stops with an error (for example a `GAME_...`
  constant that is not declared), run all three steps again with `make -j8 game GAME=<id>`.
  The files in `generated/<id>/` come from the profiles and the tools, so a new version can
  need them regenerated.
- **Several games:** each game builds into its own `work/<id>/`, `generated/<id>/` and
  `build/<id>/`, so you can build several side by side. `GAME` defaults to `thrild2`.
- **Sources and flags:** `tools/buildspec.py` lists them for the Makefile (it writes
  `build/make-vars.mk`) and for the release packages' launcher, so the two builds stay the same.
- **Profiles:** each version is described by `games/<id>/game.json`: the expected files, the
  modules to recompile, the input defaults and the calibration. Versions of the same game
  inherit the main profile. `make games` lists them.
- **Cleaning:** `make clean GAME=<id>` removes the build objects and the executable.
  `make distclean GAME=<id>` also removes `work/<id>/`, `generated/<id>/` and the saved NVRAM,
  which contain everything derived from that game's data.

## Repository layout

| Path              | Contents                                                                                                                                              |
| ----------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------- |
| `games/`          | One profile per game (`game.json`): required files and SHA1s, modules, hints for hand-written code, inputs, calibration, enhanced-mode data           |
| `roms/`           | Where you put your own dumps (ignored by git)                                                                                                         |
| `tools/`          | Asset pipeline (CHD → FAT16 → game files → Konami LZSS / internal filesystem), game profiles, development tools (MAME debugger scripts, disassembler) |
| `recomp/`         | Static recompiler: PowerPC 603e decoder, control-flow analysis (including jump tables), C emitter                                                     |
| `runtime/`        | Runtime shared by every game: CPU context and exceptions, kernel task switching, event scheduler, Viper hardware, SDL frontend, enhanced mode         |
| `runtime/voodoo/` | Voodoo3 core from MAME, with a small compatibility layer                                                                                              |
| `docs/`           | Architecture and reverse-engineering notes, README screenshots                                                                                        |
| `dist/`           | Release packages: the launcher that builds the games on the player's computer (`viper-setup`), the packaging script                                   |
| `ios/`            | The iOS app: its Xcode project (CMake), the script that stages the game data for it ([ios/README.md](../ios/README.md))                              |
| `android/`        | The Android app: its native build (CMake), activity and manifest, the script that builds the APK ([android/README.md](../android/README.md))        |
