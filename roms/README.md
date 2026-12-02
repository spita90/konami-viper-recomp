# roms/

Put your own dumps here. The layout is the same as a MAME rompath. Git ignores everything in
this folder except this file and the `README.txt` files.

Each subfolder has a `README.txt` listing the files it expects, with their SHA1s. These text
files are generated from the game profiles (`python3 tools/game.py roms-readme`).

| Folder | Game | MAME set |
|---|---|---|
| `kviper/` | Viper BIOS, shared by every game | `kviper` |
| `thrild2/` | Thrill Drive 2 (ver EBB, Europe) | `thrild2` |
| `thrild2j/` | Thrill Drive 2 (ver JAA, Japan) | `thrild2j` |
| `thrild2a/` | Thrill Drive 2 (ver AAA, Asia) | `thrild2a` |
| `gticlub2/` | GTI Club: Corso Italiano / GTI Club 2 / Driving Party (ver JAB, Japan) | `gticlub2` |
| `gticlub2ea/` | Driving Party: Racing in Italy / GTI Club 2 / GTI Club: Corso Italiano (ver EAA, Europe) | `gticlub2ea` |
| `xtrial/` | Xtrial Racing (ver JAB, Japan) | `xtrial` |
| `code1d/` | Code One Dispatch (Ver 1.21, ver UAD, USA) | `code1d` |
| `code1db/` | Code One Dispatch (Ver 1.16, ver UAB, USA) | `code1db` |
| `jpark3/` | Jurassic Park III (ver EBC, Europe) | `jpark3` |
| `jpark3u/` | Jurassic Park III (ver UBC, USA) | `jpark3u` |

You only need `kviper/` plus the folders of the games you want to build (Code One Dispatch has
its own DS2430 in its folders: from `kviper/` it needs only the BIOS). `thrild2j` and
`thrild2a` share the same CF card (`a41a02.chd`): one copy in either folder is enough, and so do
`jpark3` and `jpark3u` (`b41c02.chd`).
