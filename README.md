# Friday Night Plans

A text-based adventure RPG for the **STM32L476RG (NUCLEO-L476RG)** board, written in **C and ARM assembly** and played
in a serial terminal (PuTTY). Term project for CPE 2200 Hardware Programming at Kennesaw State University.

![Map screen in PuTTY](docs/screenshots/map.png)

## The game

It's Friday night and you're in charge. Stay in for a game night with the boys, or grab the car keys and head out to the
arcade, a house party and a late-night diner. Every choice sends the night down a different path. Three endings are safe,
and five choices end the night early. Pick the safe option.

| Feature | Details |
|---|---|
| Map | 8 rooms. Press `M` for a map that marks you (`@`) and items still to find (`*`) |
| Characters | Alex the Brainiac, Jordan the Charmer, Riley the Foodie, each with a perk |
| Difficulty | Easy or Hard: changes every puzzle, the token price and the party clock |
| Puzzles | Trivia showdown, a $20 food order, skee-ball math, and a cipher password at the party door |
| ASCII art | 20 pictures: items, rooms, puzzles, endings |
| Endings | 3 safe endings and 5 Game Overs, with retry from the last room you entered |
| Length | An Easy win takes about 2 to 4 minutes |

| | |
|---|---|
| ![Car Keys item](docs/screenshots/car-keys.png) | ![Skee-ball puzzle](docs/screenshots/skee-ball.png) |

## What you need

* NUCLEO-L476RG board and a **data** mini-USB cable (a charge-only cable leaves the LD1 light blinking red)
* [System Workbench for STM32](https://www.openstm32.org/System%2BWorkbench%2Bfor%2BSTM32)
* [PuTTY](https://www.putty.org/) or any serial terminal

## Build and run

1. In System Workbench: **File > Import > General > Existing Projects into Workspace**, select the `myUSART2app` folder
   in this repo (leave "Copy projects into workspace" unchecked), then **Finish**.
2. Select the project, **Project > Clean**, then **Build** (hammer icon).
3. Plug in the board and **Run As > Ac6 STM32 C/C++ Application**.
4. Find the board's COM port in Device Manager under **Ports (COM & LPT)** ("STMicroelectronics STLink Virtual COM Port").
5. Open PuTTY: connection type **Serial**, that COM port, speed **115200**. Under Terminal set **Local echo** and
   **Local line editing** to **Force off**. A window of 100 x 40 fits every screen.
6. Press the black **RESET** button on the board. The title screen appears.

Full steps, troubleshooting and a demo walkthrough (spoilers) are in [docs/SETUP_AND_DEMO.md](docs/SETUP_AND_DEMO.md).

## Controls

| Key | Action |
|---|---|
| `1`-`9` | Pick the numbered action on screen (no Enter needed) |
| `M` | Map |
| `I` | Inventory (press an item's number to see it) |
| `R` | Retry after a Game Over |
| Letters + `Enter` | Only for typing the party password |

## How it works

All hardware code is in `main.c`. The game engine never touches the UART: `main.c` gives it a print function and feeds
it one key at a time.

| File | Language | Job |
|---|---|---|
| [`Core/Src/main.c`](myUSART2app/Core/Src/main.c) | C | Clock and UART2 setup (115200 8N1), receive interrupt, 64-key queue, main loop |
| [`Core/Src/game.c`](myUSART2app/Core/Src/game.c) | C | The game: a state machine with 12 states, rooms, map, inventory, puzzles, endings |
| [`Core/Src/game_art.c`](myUSART2app/Core/Src/game_art.c) | C | The ASCII art, stored as `const` strings in Flash |
| [`Core/Src/game_asm.s`](myUSART2app/Core/Src/game_asm.s) | ARM Thumb-2 | Three helper routines called from C |
| [`Core/Inc/game.h`](myUSART2app/Core/Inc/game.h) | C | The engine's interface and the assembly prototypes |

**One key press:** PuTTY sends the key over USB to the board's ST-LINK, which passes it to USART2. The receive interrupt
(`HAL_UART_RxCpltCallback`) puts it in a ring buffer and re-arms the UART. The main loop takes it out and calls
`Game_Key()`, which runs the handler for the current state and prints the next screen with `HAL_UART_Transmit`. Each screen
starts with the ANSI codes `ESC[2J ESC[H` to clear the terminal.

**State machine:** Main Menu, New Game Setup, then Exploration as the hub. From Exploration you can open the Inventory,
talk (Dialogue), Examine something, start a Puzzle or face a Risk Choice, and each returns to Exploration. Risk choices can
lead to Game Over; Examine and Risk choices can lead to Victory.

![State diagram](docs/statediagram.png)

**Assembly routines** (ARM calling convention: arguments in r0-r3, result in r0):

| Routine | What it does | Used for |
|---|---|---|
| `asm_xorshift32(x)` | xorshift32 random number generator | Trivia question picks, skee-ball clues, dice roll |
| `asm_caesar(src, dst, shift)` | Caesar shift and upper-case | Scrambling the party password; normalizing what you type |
| `asm_sum_u8(arr, n)` | Adds up n bytes | Totaling the food tray's prices and servings |

## Memory use

From the linker map of the real build:

| Region | Used | Of |
|---|---|---|
| Flash (code, text, art) | 38,824 bytes (0x08000000 to 0x080097A7) | 1 MB (3.7%) |
| RAM (variables) | 720 bytes (0x20000000 to 0x200002CF) | 96 KB |
| RAM (heap + stack reserve) | 1,536 bytes | |

All text and art are `const`, so they stay in Flash. The game's state is one 160-byte struct plus a copy for the retry
checkpoint.

## Testing

The game logic in `game.c` doesn't depend on the hardware, so it was also compiled and tested on a PC
(see [tests/](tests/README.md)):

* 29 scripted playthroughs: every ending and Game Over, both difficulties, all three characters
* 27 checks that each advertised feature exists and behaves as described
* About 45 million random key presses with AddressSanitizer and UBSan: no crashes, and every screen ends with a prompt and
  fits in 100 x 40

## Repository layout

```
myUSART2app/          System Workbench project (import this folder)
  Core/Src/           main.c, game.c, game_art.c, game_asm.s, boilerplate sources
  Core/Inc/           headers
  Drivers/            STM32L4 HAL and CMSIS (from ST)
  startup/            startup_stm32l476xx.s
docs/                 Milestone 4 slides, flowchart, state diagram, setup and demo sheet, screenshots
tests/                PC tests for the game logic
```

## Credits

* Sai Akshat Chitta: game design and code
* Dr. Billy Kihei: CPE 2200 term project boilerplate (UART setup and interrupt structure in `main.c`)
* STMicroelectronics: STM32L4 HAL drivers and CMSIS files under `myUSART2app/Drivers` (license files included)
