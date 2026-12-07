# Exploring the game for untested code

Verify mode (`docs/TRANSLATION.md`) only checks code that runs, and the usual
test runs (random input for a minute per level) never reach a large part of
the game: finished and lost levels, the ending, the password screen, bosses
beaten, rare unit behaviour. `kaw-explore` looks for that code automatically.

## How it works

`src/tools/explore.c` is a coverage-guided explorer (the idea behind fuzzers
like AFL, and "Go-Explore" in research):

1. It keeps an **archive of machine states**, starting from power-on or from
   a level's start (got into as `kaw-headless -l LEVEL -G` does).
2. It picks a state (favouring those chosen rarely and those that led to new
   code before), loads it, and plays 1 to 5 seconds of semi-random input
   (0 to 3 buttons held for 1 to 30 frames, Start rarely).
3. Every 30 frames it checks which instructions ran (the CPU profile, one
   count per instruction start) against everything run so far. A state is
   archived when **new instructions ran**, or when it's a **new situation**:
   a level, a screen (the VBlank handler), a level's outcome (`7F:6465`), a
   64-pixel square for the leader, or a different number of units out. A
   stretch that crashes (the BRK / COP vector `00:801D` runs, or code in a
   data bank) is dropped: nothing from it counts.
4. With `-c`, **cheats** now and then (sandbox commands, `docs/SANDBOX.md`):
   no enemies, troops refilled, or the level ended in each of the ways the
   game handles (`poke:7F6465:N`, N = 1 to 7: entries of `00:8572`; the game
   itself writes 1, 2, 3 and 6), which reaches the
   end-of-level code at once.

It runs the original code only (natives off): that's what coverage counts.
The machine is deterministic, so every state can be reached again from its
input. States are kept in memory only, compressed (zlib): they hold data
from the ROM.

## Output

In the output directory:

- `coverage.bin`: one byte per ROM offset, 1 where an instruction started
  (no ROM data);
- `report.txt`: totals, and each stretch of new code (bank:start-end, how
  many instructions, the state that first ran it);
- `finds/CELL.inp`: for each state that ran new code, its input from
  power-on. These files hold only button presses and sandbox commands, so
  they can be shared and committed;

- `verify.txt` (with `-v`): the translated code checked on the finds (below).

An input file:

```
# kaw-explore: cell 104, frame 2492 (kaw-headless ROM -I work/ex2/finds/00104.inp)
# wram a0bc3eced3b85520
level 5
frames 2492
polls 2324
p0:-
p520:S
p523:-
...
p1853!poke:7F6465:4
```

Inputs are keyed by **the game's joypad reads**, not by frames: `pN:BUTTONS`
is what joypad 1 holds at the latches from the game's Nth read on
(`snes_pad_polls`: the auto-joypad latches the game read at `$4218`/`$4219`),
`pN!COMMAND` a sandbox command once the reads get there. (`FRAME:BUTTONS` and
`FRAME!COMMAND` by frame, as `-i` / `-e`, work too.) `kaw-headless ROM -N off
-I FILE -S` replays it and prints the WRAM hash, which matches the `# wram`
line: the replay reached exactly the same state.

With natives on the replay doesn't stay in step for long: translated code
loads a level in fewer frames, the game reads the joypad during loading too,
and what follows (the random numbers among it) shifts. So the translated
code isn't checked by replaying from power-on but in the explorer itself:

## Checking the translated code on the finds

With `-v SECONDS`, after exploring, `kaw-explore` switches the same machine
to verify mode and, for each state that ran new code, loads the state it
started from and replays that stretch of input (1 to 10 seconds). Verify
mode checks every translated routine against the original from the same
state, so the run doesn't have to stay in step with the explorer's. The
profile (which counts the original code verify mode runs as well) shows
whether the new code was reached again. `verify.txt` lists each find: the
differences verify reported (the same lines as `kaw-headless -N verify`),
and how many of up to 8 samples of the new code ran.

A find file replayed from power-on (`kaw-headless -N verify -I FIND.inp`)
is no substitute: the find was played with the translated code off, and
with it on the game's timing differs (translated code takes less CPU
time), so a long replay can drift off the path the explorer took (the
level's random events, a lag frame) and not reach the new code at all.
Verify mode drifts too: it holds the NMI back while it checks a call, so
its timing never quite matches a plain run (WRAM differs from the first
frames on). `-N off` replays are exact. To check new translations on an old
find, give it to `kaw-explore -I FIND.inp -t 0 -a -v SECONDS` (below): it
replays the find exactly (natives off, its level and its cheats too) and
checks every 5-second stretch in verify mode from the states along it. Or
run a new round with `-v` (it rediscovers the same code), or force the path
(`kaw-headless -e force:...`, `docs/SANDBOX.md`).

## Recording a playthrough

Random input rarely gets far into the game: the later worlds, a boss
beaten, the ending. A person playing does, and a recording of it is a
starting point for the explorer.

- **Play in faithful mode**: desktop `kaw --faithful rom.sfc`; web: tick
  **Faithful mode** on the start screen before Play. Faithful mode records
  joypad 1 (keyboard or gamepad) from power-on, all the time, in memory.
- **Save it** whenever you like, as often as you like: **F10** (web: the
  toolbar's **Save recording** button, or F10). Each save holds everything
  from power-on to that moment. Desktop: `kaw-YYYYMMDD-HHMMSS.inp` in the
  preferences folder (where `settings.txt` is: `~/.local/share/kaw/King
  Arthur's World/` on Linux, `%APPDATA%\kaw\King Arthur's World\` on Windows,
  `~/Library/Application Support/kaw/King Arthur's World/` on macOS; the
  game prints the path). Web: a download.
- Speed (F4, Tab, the toolbar) is fine: recordings count the game's joypad
  reads, not time. Faithful mode keeps the sound processor in step when sped
  up, for that reason. The SNES Mouse isn't recorded (the file says so if it
  was used): play with the joypad.
- Starting another ROM or reloading the page starts a new recording.

The file is a `kaw-headless` input file (above), a few KB per hour of play:
only button presses, no game data, so it can be shared and committed.

```sh
build/kaw-headless rom/kaw.sfc -N off -I kaw-20261205-120000.inp -S       # replay: prints the file's "# wram" hash
build/kaw-headless rom/kaw.sfc -N off -I REC.inp -p prof.bin              # what the playthrough ran
build/kaw-explore rom/kaw.sfc -o work/explore/rec -I REC.inp -t 600 -c -v 300 -b work/explore/baseline.bin
```

`kaw-explore -I` replays the recording first (its new code counts as found,
and a find file works as a recording: its `level` line and its `pN!`
sandbox commands are replayed as `kaw-headless -I` does),
with a find file every 5 seconds of it that ran new code), keeps a state
every 5 seconds along it, then explores from all of them. Its finds replay
from power-on like any other. `tests/web/record.cjs` records in the browser
and checks that the replays reach the same state.

With `-a` (and `-v`), every 5-second stretch of the recording is checked in
verify mode, not only those that ran new code; `-t 0` skips exploring:
`kaw-explore ROM -o DIR -I REC.inp -t 0 -a -v 1500` checks the translated
code along a whole playthrough (exit code 3 on a difference, or when the
`-v` budget ran out first). `-s K/N` checks only every Nth stretch
(stretch number % N = K), so one recording's check can be split over CPUs.
Recordings in `tests/recordings/` are part of `tests/regress.sh`: each must
replay to its `# wram` hash, and its replay in verify mode (`kaw-headless
-N verify -I REC.inp -Q -P 1000`) must have no difference and be the same as
the `off` replay every 1000 joypad reads (verify mode keeps the original's
timing: `docs/TRANSLATION.md`, "Verification"); that checks every translated
call along the whole recording, frame for frame. `level1.inp`: level 1 played through by
hand, the "Well done" and password screens, the start of level 2 (11,503
frames; 387 instructions the busy runs don't reach, 147 the first
exploration rounds didn't either). `training2_6.inp`: the training levels 2 to 6
played through by hand, with their "Well done" screens (65,363 frames,
13,857 different instructions of the original code run along it). `training6_world1.inp`:
from training level 6 to the first level of the real world (132,633
frames). `realworld1_2.inp`: the first level of the real world played
through, then the second, lost (110,482 frames). `realworld2_cavern1.inp`:
from the second level of the real world to the first cavern level
(180,589 frames).

## Use

```sh
cmake --build build -j4                                 # builds kaw-explore when zlib is found
tools/explore/baseline.sh work/explore                  # what the usual test runs cover: work/explore/baseline.bin
build/kaw-explore rom/kaw.sfc -o work/explore/l5 -l 5 -t 600 -c -v 300 -b work/explore/baseline.bin
tools/explore/run_all.sh 180 work/explore -v 120        # every level (4 at a time) and from power-on, then merged
python3 tools/explore/covmerge.py -c work/explore/baseline.bin work/explore/explored.bin
build/kaw-headless rom/kaw.sfc -N off -I work/explore/l5/finds/00119.inp -S   # replay a find exactly
```

`kaw-explore` options: `-l LEVEL`, `-t SECONDS`, `-r SEED`, `-b
coverage.bin` (what counts as known), `-c` (cheats), `-v SECONDS` (check the
finds), `-I recording.inp` (start from a recording, above), `-a` (check
the whole recording), `-u` (what's left to translate, below). About 700 frames a second on one core; verify mode checks a find in
about 2 seconds. `kaw-headless -Q` stops a replay at the file's `polls`
rather than its `frames` (the same point in the game whatever the timing).

## What's left to translate

With `-u`, `kaw-explore` replays each find's stretch (and, with `-I`, the
recording's) with the translated code on and profiles it: what still runs as
original code there is left to translate (or stays original on purpose: the
frame waits, `docs/TRANSLATION.md`). `DIR/untranslated.bin` is a profile like
`kaw-headless -p` writes;
`python3 tools/explore/untranslated.py DIR*/untranslated.bin -b baseline.bin`
lists it by function (distinct instructions, how many aren't in the
baseline, executions). The profile counts the frame waits too (native resume
points charge their time to the wait's address); `DIR/untranslated.trace`
leaves them out: each instruction the interpreter stepped, once, with its
count and its first trace line. Empty means the translated code ran the
whole stretch. `tests/regress.sh` (section 9) wants it empty along every
recording (`kaw-explore ROM -o DIR -I REC.inp -t 0 -u`, a few minutes per
recording): a whole recording replayed with natives on (`kaw-headless -N on
-I`) loses the recording's timing within seconds, so it can't show this.

A stretch is counted only from the first frame its CPU is idle (at a frame
wait, `lda $AA` or `lda $4212`): states are saved with the translated code
off, so a state can be in the middle of a routine whose native would have
run it whole; counting from there showed the decompressor and the sprite
builder as untranslated. In the trace, the pass of a wait loop a stretch's
state was saved in is left out as well (instructions within 6 bytes after an
`lda $AA` / `lda $4212`).

Some finds are cheat artifacts: outcome 5 forced on level 21 makes the game
load level `$FFFF` (`0B:81BA` has no entry past 21), decompress garbage and
run off; verify mode shows differences there (in `00:8000`, the NMI entry),
original and translated alike.

`tools/explore/run_all.sh` also explores from each recording in
`tests/recordings/` (and the files in `$KAW_RECORDINGS`), as `rec_NAME`, and
merges them; `KAW_SEED` shifts the seeds so a second round explores
differently. While rounds run, rebuilding `build/` changes the binary under
them: run them from a copy (`KAW_EXPLORE=work/bin/kaw-explore`).

## First results (December 2026)

`tools/explore/run_all.sh 180 work/explore -v 120`: every level for 3
minutes with cheats and from power-on for 6, 4 at a time (about 35 minutes
on 4 cores).

- The baseline (the title and every level with a minute of random play, as
  the regression's busy runs) runs 17,337 instructions. The explorer ran
  **1,776 more** (19,113, about 10% more): 1,331 in bank `0E` (game logic),
  287 in `0D` (level setup), 92 in `04`, 45 in `0B`, 15 in `0F`, 6 in `00`.
  Each level found 150 to 850 on its own; they overlap.
- **718 finds checked in verify mode, no differences**; the new code was
  reached again in 711 (28 more weren't checked for lack of time).
- A first run without the crash check counted about 2,000 more, nearly all
  garbage: outcome values past the game's table (`7F:6465` = 0, 8 to 12)
  jump through data and run "code" in bank `06`.

The explorer covers in half an hour what random play per level misses, but
it's still far from the ~55-60 KB of code the game has (`docs/ROM_ANALYSIS.md`):
longer runs, recorded playthroughs as starting points (`-I`), and more targeted cheats
(bosses beaten, the password screen) are the next steps.

## Third round (December 2026)

With the recording and new seeds (`KAW_SEED`), cheats, 4 at a time: 1,504
instructions past the baseline (1,082 in bank `0E`, 268 in `0D`, 102 in `04`,
46 in `0B`); with the first round and the recording, 2,037. **765 finds
checked, no differences.** What it found translated next: the level won
path, outcome 3, the text screens and scroll scripts, the `0E:CC41` pair
handler (`docs/TRANSLATION.md`). Along `level1.inp`, the original code still
run (`-u`) fell from 351 instructions to about 50, the frame waits.

## Fourth round (December 2026)

`KAW_SEED=200`, with `-v` and `-u`: 1,654 instructions past the baseline,
only 70 that no earlier round had reached; the explorer is close to what
random input finds from these starting points. 719 finds checked; the only
differences were in the new password check, which didn't run kaw-headless's
level warp hook (`0E:ED66`, inside it): a native must run the exec hooks at
the addresses it passes (`nat_exec_hooks`). What `-u` still showed, beyond
the frame waits, is translated now: the `$05D0` scroll script, a spell's
shot, a pair handler's kill path, a script opcode, an `rts` in the action
tables. Re-running the levels where they were found (`-v`) checked them: 162
finds, no differences. In busy play (`kaw-headless -N on -R`), about 160
instructions still run as original code, nearly all of them frame waits.

## Fifth round (December 2026)

`KAW_SEED=500`, `-v 120 -u`, on the build with the attract demo
translated: **903 finds checked, no differences.** What `-u` showed as
original code, beyond the frame waits and natives' entries, is translated
now: the original Sounds screen's buttons (the tune and the effect up,
down and Play, Game Music, Surround; `0E:EFA2` to `F057`, with the sound
command `0E:BFDC` / `C09E`), spell 16's routine (`0E:9915`), and level 2's
pair handler `0E:A0F6` with the death it sets up (`0E:A128`, `A17E`). The
Sounds screen is tested by pressing each button (`verify_menus_6`, the
sandbox's `pointer` command), the others by their finds
(`tests/forced/spell_above_l2.inp`, `pair_a0f6_l2.inp`).

## Sixth round (December 2026)

`KAW_SEED=600`, `-v 120 -u`: **877 finds checked, 3 with differences**, all
on level 13 in the falling object's handler (`0E:890B`). An object in the
map's last rows reads its "special tile taken" flag at `7F:670B` + its
cell, which runs past bank `7F` into unmapped `80:6xxx`: open bus, the
operand's bank byte `$7F`, so the tile counts as taken and the object falls
on. The native read whatever the bus last held and stuck it to the tile
instead; it now reads through `long_get`, as other table reads past their
end do (`docs/TRANSLATION.md`). A replay from power-on drifts and misses
it, so the test is the find itself, replayed by the explorer
(`tests/forced/fall_bus_l13.inp`). `-u` also showed two blocks of level 11's
Steam Hammer still original, now translated: the pair handler `0E:CEDD` (a
part hit) and the spark it sets off once (`0E:FB20`), tested by their find
(`tests/forced/hammer_hit_l11.inp`).

## Limits

- Random input finds code; it doesn't judge whether the game behaves right.
  Verify mode does that, on the finds (`-v`).
- Long chains of deliberate actions (build a ladder, then send a particular
  unit up it) are unlikely by chance. Recorded playthroughs (`-I`) get past
  those.
- Cheated states can be ones the game never makes. Code reached only through
  a cheat is still worth translating, but a difference found there may be
  the cheat's doing (as with the open-bus reads in `docs/TRANSLATION.md`).
