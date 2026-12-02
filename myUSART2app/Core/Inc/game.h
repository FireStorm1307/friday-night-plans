/**
 ******************************************************************************
 * @file    game.h
 * @brief   "Friday Night Plans" game engine - public interface
 *
 * The engine is hardware independent: it never touches the UART itself.
 * main.c gives it a function that sends text (Game_Init) and feeds it every
 * key the player presses (Game_Key). That keeps all the hardware code in
 * main.c and lets the same engine be tested on a PC.
 ******************************************************************************
 */
#ifndef GAME_H
#define GAME_H

#include <stdint.h>

/** Function the engine calls to print a NUL-terminated string to the terminal. */
typedef void (*game_out_fn)(const char *s);

/** Give the engine its output function. Call once before anything else. */
void Game_Init(game_out_fn out);

/** Draw the main menu. Call once after Game_Init (and again for a restart). */
void Game_Start(void);

/**
 * Feed one key press to the engine.
 * @param key    ASCII code of the key the player pressed
 * @param ticks  a free-running millisecond counter (HAL_GetTick) - used only to
 *               seed the random number generator from the player's timing
 * @retval 1 if the player chose to exit (main.c should say goodbye), else 0
 */
uint8_t Game_Key(uint8_t key, uint32_t ticks);

/* ---- assembly routines (game_asm.s) ---- */
uint32_t asm_xorshift32(uint32_t x);
void     asm_caesar(const char *src, char *dst, int32_t shift);
uint32_t asm_sum_u8(const uint8_t *arr, uint32_t n);

#endif /* GAME_H */
