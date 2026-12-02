# Friday Night Plans: setup and demo sheet

A text-based RPG for the STM32L476RG (NUCLEO), written in **C and ARM assembly**, played over the
UART2 serial link in PuTTY. It sits on top of the CPE 2200 boilerplate (`myUSART2app`).

## 1. Open and build the project in System Workbench

1. **File > Import > General > Existing Projects into Workspace**, then **Next**.
2. **Select root directory**: browse to the `myUSART2app` folder inside this repo. Leave **Copy projects into workspace** unchecked. Click **Finish**.
   (If a project called `myUSART2app` is already in your workspace, right-click it, **Delete**, and leave "Delete project contents on disk" **unchecked** first.)
3. Click the project, then **Project > Clean**, then the hammer icon to build. The Console should end with "Build Finished".
4. Plug in the board with a **data** mini-USB cable (a charge-only cable leaves the LD1 light blinking red).
5. Right-click the project, **Run As > Ac6 STM32 C/C++ Application**. With **Debug As**, press **F8** (Resume) when it stops at `main`.

If the build says `undefined reference to asm_xorshift32` (or `asm_caesar`, `asm_sum_u8`), `game_asm.s` is not in `Core/Src` or the project was not refreshed (F5). Clean and build again.

## 2. PuTTY settings

* Connection type **Serial**. Serial line = the board's COM port (Device Manager, "STMicroelectronics STLink Virtual COM Port").
* Speed **115200**. Leave data bits 8, stop bits 1, parity None, flow control None.
* Terminal: **Local echo = Force off** (the game echoes letters itself when you type the code word).
* Window: at least **80 columns by 24 rows**. The game also asks PuTTY for 100 x 40 when it starts.
* Press the black **RESET** button on the board to start over at any time.

## 3. How to play

* One key per choice. **Do not press Enter** (the only exception is typing the party code word).
* `M` = map (`@` is you, `*` is an item still to be found). `I` = inventory (look at an item with its number).
* Pick the safe option. Five choices end the night (Game Over); `R` retries from the last room you entered.

## 4. Demo script (spoilers, for the live demo)

**Path A: Legendary Game Night (shortest, about 2 minutes on Easy, 22 key presses)**
Menu `P`, character `1`, difficulty `1`. Living Room: *Game Closet*, *Talk to Theo*, answer the trivia
(see answers below), *Kitchen*, *Grab the cash jar*, *Read the pizza menu*, press `1` (Large Pizza) and `2`
(Medium Pizza), `D`, then *Settle into the game-night nook*.

**Path B: Legendary Night Out (about 4 minutes on Easy, 39 key presses)**
*Search the couch*, *Check your phone*, *Talk to Jake*, *Go out the front door*, *Get in the car*, choose **Theo**
to drive. Downtown: *Arcade*, *Talk to Mia* and buy a token (`1`) and leave (`2`), *Play skee-ball* and
solve the three sums, back to Downtown, *House Party*, type the unscrambled code word and Enter
(Easy: every letter was pushed forward by 1), *Leave for the Diner*, *Talk to Rosa* (dessert), *Tackle the
pancake tower*, then choose **Split it as a team**.

**Path C: Couch Potato ending (7 key presses):** Living Room, *Sit in the recliner*, choose *Sink in*.

**Game Overs to show (any one is enough):** let **Jake** drive; throw **water** on the grease fire (Kitchen, *Fry
something*); **drink the mystery drink** at the party; **eat the ghost-pepper wing** at the diner; or let the
party clock run out and **take the rooftop dare**.

Trivia answers (the game picks from these): Bishop; $200; 8; 10; AND; 64; Wild Draw Four; Mars.
Code words: Easy `GOLDFISH` (scrambled `HPMEGJTI`), Hard `FLAMINGO` (scrambled `IODPLQJR`, shifted by 3).

## 5. Where each assignment requirement lives

| Requirement | Where |
|---|---|
| Runs on STM32L476RG, C + assembly | `main.c`, `game.c`, `game_art.c` (C); `game_asm.s` (3 ARM Thumb-2 routines) |
| At least 2 map areas | 8 rooms: Living Room, Game Closet, Kitchen, Driveway, Downtown, Arcade, House Party, Diner |
| Map marking player and items | `M` key (`draw_map` in `game.c`) |
| At least 3 ASCII art images | 20 pictures in `game_art.c` (banner, keys, car, pizza, trophy, tombstone, ...) |
| Main menu | `draw_menu` |
| Character selection | 3 characters with perks (`draw_setup_class`) |
| Easy / Hard | `DIFFS[]` table in `game.c` |
| At least 3 puzzles, difficulty-dependent | trivia, food budget, skee-ball arithmetic, code-word cipher |
| Win screen | `start_victory` (3 endings) |
| Easy playable by a novice in 3 to 5 minutes | Path A about 2 min, Path B about 4 min |

Assembly routines (`game_asm.s`): `asm_xorshift32` (random numbers), `asm_caesar` (cipher text and upper-casing the
typed guess), `asm_sum_u8` (adds up the food tray prices and servings).

## 6. Memory use (from the real build)

The whole program (game + HAL drivers + startup) uses **about 38 KB of Flash** (0x08000000 to 0x080097A7, 3.7% of the 1 MB) and **720 bytes of RAM** for variables (0x20000000 to 0x200002CF), plus 1.5 KB reserved for the heap and stack. The stack starts at the top of RAM (0x20018000) and grows down. These numbers come from `Debug\output.map`.

## 7. Testing

The game runs on the NUCLEO board. The same `game.c` was also tested on a PC (see `tests/`):

* 29 scripted playthroughs: all 3 endings, all 5 game overs, both difficulties, all 3 characters, retry, map, inventory
* 27 checks that each feature on the slides really exists (for example: Hard trivia is 4 questions needing 3,
  tokens cost $5 on Easy and $8 on Hard, the party clock is 10 actions on Easy and 5 on Hard)
* About 45 million random key presses with memory checking (AddressSanitizer and UBSan): no crashes, every screen ends
  with a prompt, and every screen fits in a 100 x 40 PuTTY window
