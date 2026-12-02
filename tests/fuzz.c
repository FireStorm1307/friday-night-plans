#include <stdio.h>
#include <stdlib.h>
#include "game.h"
static unsigned long total;
static void nullout(const char *s){ total += (unsigned long)__builtin_strlen(s); }
int main(void){
    srand(12345);
    for (int run = 0; run < 3000; run++){
        Game_Init(nullout); Game_Start();
        for (int i = 0; i < 4000; i++){
            int r = rand() % 100; uint8_t k;
            if (r < 55) k = (uint8_t)('1' + rand() % 9);
            else if (r < 70) k = "pPxXhHmMiIrRcCdDfFqQ"[rand()%20];
            else if (r < 80) k = "\r\n\b\x7f "[rand()%5];
            else if (r < 95) k = (uint8_t)('a' + rand()%26);
            else k = (uint8_t)rand();
            if (Game_Key(k, (uint32_t)rand())) { Game_Init(nullout); Game_Start(); }
        }
    }
    printf("fuzz ok, %lu bytes printed\n", total);
    return 0;
}
