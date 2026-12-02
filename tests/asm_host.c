/* C reference versions of game_asm.s, used only for host-side testing */
#include <stdint.h>
uint32_t asm_xorshift32(uint32_t x){ x ^= x<<13; x ^= x>>17; x ^= x<<5; return x; }
void asm_caesar(const char *src, char *dst, int32_t shift){
    shift %= 26; if (shift < 0) shift += 26;
    for (; *src; src++, dst++){
        char c = *src;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c >= 'A' && c <= 'Z') c = (char)('A' + ((c - 'A') + shift) % 26);
        *dst = c;
    }
    *dst = 0;
}
uint32_t asm_sum_u8(const uint8_t *a, uint32_t n){ uint32_t s=0; while(n--) s+=*a++; return s; }
