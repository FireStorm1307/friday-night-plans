/**
 ******************************************************************************
 * @file    game_asm.s
 * @brief   ARM Cortex-M4 (Thumb-2) assembly helpers for "Friday Night Plans"
 *
 * Three small routines that the C game engine (game.c) calls. They follow the
 * ARM procedure-call standard (AAPCS):
 *      arguments  : r0, r1, r2, r3
 *      return     : r0
 *      preserved  : r4-r11 (these routines only use r0-r3, so nothing is saved)
 *
 *   uint32_t asm_xorshift32(uint32_t x);
 *       Pseudo-random number generator (xorshift32). Used to pick trivia
 *       questions and the skee-ball clues so every game plays differently.
 *
 *   void asm_caesar(const char *src, char *dst, int32_t shift);
 *       Copies src to dst, converting letters to UPPER CASE and shifting each
 *       letter forward by 'shift' places (wraps Z -> A). Non-letters are copied
 *       unchanged. Used for the party "Code Word" cipher puzzle: the scrambled
 *       text the player sees is made by shifting the real word forward by n
 *       (1 on Easy, 3 on Hard), and the player's typed answer is turned into
 *       upper case with shift = 0 so "goldfish" and "GOLDFISH" both match.
 *
 *   uint32_t asm_sum_u8(const uint8_t *arr, uint32_t n);
 *       Adds up n bytes. Used to total the prices and servings of the food
 *       tray in the kitchen "feed everyone for $20" puzzle.
 ******************************************************************************
 */
        .syntax unified
        .cpu    cortex-m4
        .thumb
        .text

/* ---------------------------------------------------------------------------
 * uint32_t asm_xorshift32(uint32_t x)        r0 = x  ->  r0 = next value
 *     x ^= x << 13;  x ^= x >> 17;  x ^= x << 5;
 * (x must never be 0, otherwise the generator stays at 0 forever.)
 * ------------------------------------------------------------------------- */
        .global asm_xorshift32
        .type   asm_xorshift32, %function
        .thumb_func
asm_xorshift32:
        eor     r0, r0, r0, lsl #13     @ x ^= x << 13
        eor     r0, r0, r0, lsr #17     @ x ^= x >> 17
        eor     r0, r0, r0, lsl #5      @ x ^= x << 5
        bx      lr                      @ return x in r0
        .size   asm_xorshift32, .-asm_xorshift32

/* ---------------------------------------------------------------------------
 * void asm_caesar(const char *src, char *dst, int32_t shift)
 *     r0 = src pointer, r1 = dst pointer, r2 = shift (any signed value)
 *     r3 = current character (working register)
 * ------------------------------------------------------------------------- */
        .global asm_caesar
        .type   asm_caesar, %function
        .thumb_func
asm_caesar:
        /* --- bring the shift into the range 0..25 --- */
.Lnorm_neg:
        cmp     r2, #0
        bge     .Lnorm_pos              @ shift >= 0 -> go reduce from above
        add     r2, r2, #26             @ negative: add 26 until >= 0
        b       .Lnorm_neg
.Lnorm_pos:
        cmp     r2, #26
        blt     .Lloop                  @ shift < 26 -> done normalising
        sub     r2, r2, #26             @ too big: subtract 26
        b       .Lnorm_pos

        /* --- main loop: one character per pass --- */
.Lloop:
        ldrb    r3, [r0], #1            @ r3 = *src++
        cbz     r3, .Ldone              @ end of string?
        cmp     r3, #97                 @ below 'a'?
        blt     .Lchk_upper
        cmp     r3, #122                @ above 'z'?
        bgt     .Lchk_upper
        sub     r3, r3, #32             @ lower case -> UPPER case
.Lchk_upper:
        cmp     r3, #65                 @ below 'A'? not a letter
        blt     .Lstore
        cmp     r3, #90                 @ above 'Z'? not a letter
        bgt     .Lstore
        sub     r3, r3, #65             @ letter index 0..25
        add     r3, r3, r2              @ add the shift
        cmp     r3, #26
        blt     .Lnowrap
        sub     r3, r3, #26             @ wrap past Z back to A
.Lnowrap:
        add     r3, r3, #65             @ back to ASCII
.Lstore:
        strb    r3, [r1], #1            @ *dst++ = r3
        b       .Lloop
.Ldone:
        strb    r3, [r1]                @ r3 is 0 here: write the terminator
        bx      lr
        .size   asm_caesar, .-asm_caesar

/* ---------------------------------------------------------------------------
 * uint32_t asm_sum_u8(const uint8_t *arr, uint32_t n)
 *     r0 = array pointer, r1 = count -> r0 = sum of the bytes
 *     r2 = running total, r3 = current byte
 * ------------------------------------------------------------------------- */
        .global asm_sum_u8
        .type   asm_sum_u8, %function
        .thumb_func
asm_sum_u8:
        mov     r2, #0                  @ total = 0
.Lsum_loop:
        cbz     r1, .Lsum_done          @ no bytes left?
        ldrb    r3, [r0], #1            @ r3 = *arr++
        add     r2, r2, r3              @ total += r3
        sub     r1, r1, #1              @ n--
        b       .Lsum_loop
.Lsum_done:
        mov     r0, r2                  @ return total
        bx      lr
        .size   asm_sum_u8, .-asm_sum_u8

        .end
