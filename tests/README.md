# PC tests (not part of the STM32 build)

These run the same `game.c` on a PC with a fake output function, so the game logic can be tested without the board.
`asm_host.c` has plain-C versions of the three assembly routines so it links on a PC.

Run from this folder (Linux, macOS or WSL with gcc and Python 3):

    gcc -shared -fPIC -O1 -std=c99 -I../myUSART2app/Core/Inc ../myUSART2app/Core/Src/game.c ../myUSART2app/Core/Src/game_art.c asm_host.c -o libgame.so
    python3 test_game.py      # 29 scripted playthroughs: every ending, every game over, both difficulties, all characters
    python3 claims_test.py    # 27 checks that every feature in the slides really exists

    gcc -O1 -fsanitize=address,undefined -std=c99 -I../myUSART2app/Core/Inc marathon.c ../myUSART2app/Core/Src/game.c ../myUSART2app/Core/Src/game_art.c asm_host.c -o marathon
    ./marathon 20000          # random key mashing with memory checking + screen checks (always a prompt, fits 100x40)
