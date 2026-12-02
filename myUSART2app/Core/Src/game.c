/**
 ******************************************************************************
 * @file    game.c
 * @brief   "Friday Night Plans" - a text-based ASCII adventure for the
 *          STM32L476RG (NUCLEO-L476RG), played over the UART2 serial link.
 *
 * THE STORY
 *   It is Friday night and you are in charge. Stay in and play games, or go out
 *   to the arcade, a house party and a late-night diner. Three endings are safe,
 *   five choices are deadly. Pick the safe option every time.
 *
 * HOW THE ENGINE WORKS  (matches the Milestone 3 state machine)
 *   The engine is a finite state machine. g.st always holds the current state:
 *
 *     ST_MENU -> ST_SETUP_CLASS -> ST_SETUP_DIFF -> ST_EXPLORE  (the hub)
 *     ST_EXPLORE <-> ST_INVENTORY | ST_DIALOGUE | ST_EXAMINE | ST_PUZZLE | ST_RISK
 *     ST_EXPLORE / ST_PUZZLE / ST_RISK -> ST_VICTORY | ST_GAMEOVER -> ST_MENU
 *
 *   main.c calls Game_Key() once for every key the player presses. Game_Key()
 *   looks at the current state and runs that state's key handler, which may
 *   print a new screen and change g.st. There is no printf/scanf anywhere: all
 *   output goes through one function pointer (out_fn) supplied by main.c, which
 *   sends the text out over the UART.
 *
 * MEMORY
 *   All text and ASCII art are const arrays => they live in Flash, not RAM.
 *   RAM use is just the Game struct (160 bytes) plus a second copy of it
 *   used as the "last checkpoint" for the retry option.
 *
 * ASSEMBLY
 *   game_asm.s provides asm_xorshift32 (random numbers), asm_caesar (cipher
 *   decode / upper-casing) and asm_sum_u8 (totalling the food tray).
 ******************************************************************************
 */
#include "game.h"
#include "game_art.h"
#include <string.h>

/* =========================================================================
 * 1. Output helpers (everything printed goes through out_fn)
 * ========================================================================= */
static game_out_fn out_fn;

/** Print a NUL-terminated string. */
static void out(const char *s) { out_fn(s); }

/** Print a new line (the terminal needs both CR and LF). */
static void nl(void) { out("\r\n"); }

/** Print an unsigned number in decimal (no printf on the microcontroller). */
static void out_num(uint32_t v)
{
    char b[11];
    int i = 10;
    b[i] = '\0';
    if (v == 0) { b[--i] = '0'; }
    while (v) { b[--i] = (char)('0' + (v % 10u)); v /= 10u; }
    out(&b[i]);
}

/** Print one character. */
static void out_ch(char c) { char b[2]; b[0] = c; b[1] = '\0'; out(b); }

/** Clear the terminal screen and move the cursor to the top-left (ANSI codes). */
static void cls(void) { out("\x1b[2J\x1b[H"); }

#define RULE "======================================================================\r\n"

/** Clear the screen and print a title between two rules. */
static void banner(const char *title)
{
    cls();
    out(RULE);
    out("  ");
    out(title);
    nl();
    out(RULE);
}

/* =========================================================================
 * 2. Game data
 * ========================================================================= */

/* ---- States (see state diagram) ---- */
typedef enum {
    ST_MENU, ST_HELP, ST_SETUP_CLASS, ST_SETUP_DIFF, ST_EXPLORE, ST_INVENTORY,
    ST_DIALOGUE, ST_EXAMINE, ST_PUZZLE, ST_RISK, ST_VICTORY, ST_GAMEOVER
} State;

/* ---- Rooms (index + 1 = the room number used in the flow diagram) ---- */
enum { R_LIVING, R_CLOSET, R_KITCHEN, R_DRIVEWAY, R_DOWNTOWN, R_ARCADE, R_PARTY, R_DINER, R_COUNT };

/* ---- Inventory items ---- */
enum { I_KEYS, I_CASH, I_CODE, I_DICE, I_JAR, I_TOKEN, I_TICKET, I_COUNT };

/* ---- Story flags (bits in g.flags) ---- */
#define F_KEYS_FOUND  (1u << 0)
#define F_PHONE_READ  (1u << 1)
#define F_JAKE_CASH   (1u << 2)
#define F_TRIVIA_WON  (1u << 3)
#define F_FOOD_OK     (1u << 4)
#define F_DRIVER      (1u << 5)   /* Theo is driving tonight */
#define F_PARTY_IN    (1u << 6)   /* got past the bouncer */
#define F_SKEE_WON    (1u << 7)
#define F_DESSERT     (1u << 8)
#define F_MIA_GIFT    (1u << 9)
#define F_TOKEN_TAKEN (1u << 10)
#define F_DICE_TAKEN  (1u << 11)
#define F_JAR_TAKEN   (1u << 12)

/* ---- Room actions ---- */
enum { A_GO, A_EXAM, A_TALK, A_PUZ, A_RISK, A_ITEM };           /* action types   */
enum { EX_COUCH, EX_PHONE, EX_NOOK, EX_CAR, EX_DANCE };         /* examine ids    */
enum { N_JAKE_L, N_THEO_C, N_MARCUS, N_THEO_D, N_MIA, N_CHAD, N_ROSA, N_JAKE_D }; /* NPC ids */
enum { P_TRIVIA, P_FOOD, P_SKEE, P_CODE };                      /* puzzle ids     */
enum { R_RECLINER, R_DRIVE, R_FIRE, R_DRINK, R_ROOF, R_WINGS, R_PANCAKE }; /* risk ids */
enum { G_CRASH, G_DRINK, G_ROOF, G_FIRE, G_WINGS };             /* game-over ids  */

typedef struct {
    const char *label;  /* text shown in the action list */
    uint8_t     type;   /* A_GO, A_EXAM ...              */
    uint8_t     arg;    /* room / object / npc / ...     */
} Action;

#define MAX_ACTIONS 6

/* Each room: up to 6 actions. A label of NULL ends the list early. */
static const Action ROOM_ACTIONS[R_COUNT][MAX_ACTIONS] = {
    /* LIVING   */ { {"Search the couch", A_EXAM, EX_COUCH}, {"Check your phone", A_EXAM, EX_PHONE},
                     {"Talk to Jake", A_TALK, N_JAKE_L}, {"Sit in the recliner (do nothing)", A_RISK, R_RECLINER},
                     {"Go to the Game Closet (stay in)", A_GO, R_CLOSET}, {"Go out the front door", A_GO, R_DRIVEWAY} },
    /* CLOSET   */ { {"Talk to Theo (trivia showdown)", A_TALK, N_THEO_C}, {"Grab the dice set", A_ITEM, I_DICE},
                     {"Go to the Kitchen", A_GO, R_KITCHEN}, {"Back to the Living Room", A_GO, R_LIVING},
                     {NULL, 0, 0}, {NULL, 0, 0} },
    /* KITCHEN  */ { {"Grab the cash jar", A_ITEM, I_JAR}, {"Talk to Marcus", A_TALK, N_MARCUS},
                     {"Read the pizza menu (order food)", A_PUZ, P_FOOD}, {"Fry something on the stove", A_RISK, R_FIRE},
                     {"Settle into the game-night nook (stay home)", A_EXAM, EX_NOOK}, {"Back to the Living Room", A_GO, R_LIVING} },
    /* DRIVEWAY */ { {"Talk to Theo", A_TALK, N_THEO_D}, {"Get in the car", A_EXAM, EX_CAR},
                     {"Back inside", A_GO, R_LIVING}, {NULL, 0, 0}, {NULL, 0, 0}, {NULL, 0, 0} },
    /* DOWNTOWN */ { {"Go to the Arcade", A_GO, R_ARCADE}, {"Go to the House Party", A_GO, R_PARTY},
                     {"Go to the Late-Night Diner", A_GO, R_DINER}, {"Drive back home", A_GO, R_DRIVEWAY},
                     {NULL, 0, 0}, {NULL, 0, 0} },
    /* ARCADE   */ { {"Talk to Mia (buy tokens)", A_TALK, N_MIA}, {"Play skee-ball", A_PUZ, P_SKEE},
                     {"Pick up the token on the floor", A_ITEM, I_TOKEN}, {"Back to Downtown", A_GO, R_DOWNTOWN},
                     {NULL, 0, 0}, {NULL, 0, 0} },
    /* PARTY    */ { {"Check out the drink table", A_RISK, R_DRINK}, {"Talk to Chad", A_TALK, N_CHAD},
                     {"Dance", A_EXAM, EX_DANCE}, {"Leave for the Diner", A_GO, R_DINER},
                     {"Leave for Downtown", A_GO, R_DOWNTOWN}, {NULL, 0, 0} },
    /* DINER    */ { {"Talk to Rosa", A_TALK, N_ROSA}, {"Tackle the pancake tower", A_RISK, R_PANCAKE},
                     {"Talk to Jake", A_TALK, N_JAKE_D}, {"Back to Downtown", A_GO, R_DOWNTOWN},
                     {NULL, 0, 0}, {NULL, 0, 0} },
};

static const char *const ROOM_NAME[R_COUNT] = {
    "LIVING ROOM", "GAME CLOSET", "KITCHEN", "DRIVEWAY", "DOWNTOWN STRIP", "ARCADE", "HOUSE PARTY", "LATE-NIGHT DINER"
};
static const char *const ROOM_SHORT[R_COUNT] = {   /* exactly 8 chars, for the map boxes */
    "LIVING  ", "CLOSET  ", "KITCHEN ", "DRIVEWAY", "DOWNTOWN", "ARCADE  ", "PARTY   ", "DINER   "
};
static const char *const ROOM_DESC[R_COUNT] = {
    "Jake is bouncing off the walls and your phone keeps buzzing. Plan the night!",
    "Shelves of board games. Theo knows every rule of every game ever printed.",
    "Four hungry guys. A pizza menu on the fridge, a cash jar, and a tempting stove.",
    "Your car sits in the driveway. Theo leans on the fence; Jake shouts for the keys.",
    "Neon everywhere. The Arcade, the House Party and the Diner are all on this strip.",
    "Flashing lights and clinking tokens. Mia runs the counter; skee-ball calls.",
    "Loud music, red cups, and the feeling something is about to go wrong. Watch the clock!",
    "Chrome, vinyl booths and syrup. Rosa runs the night shift. Everyone is starving.",
};
static const char *room_art(uint8_t r)
{
    switch (r) {
    case R_LIVING:   return ART_COUCH;
    case R_CLOSET:   return ART_DICE;
    case R_KITCHEN:  return ART_PIZZA;
    case R_DRIVEWAY: return ART_CAR;
    case R_DOWNTOWN: return ART_SKYLINE;
    case R_ARCADE:   return ART_SKEE;
    case R_PARTY:    return ART_DRINK;
    default:         return ART_PANCAKES;
    }
}

/* ---- Items ---- */
static const char *const ITEM_NAME[I_COUNT] = {
    "Car Keys", "Cash", "Party Code Word", "Dice Set", "Food Budget", "Game Tokens", "Prize Tickets"
};
static const char *const ITEM_DESC[I_COUNT] = {
    "Keys to the car in the driveway. Nobody goes out without them.",
    "Twenty bucks from Jake. Arcade money.",
    "A scrambled text from Chad. The bouncer wants the real word.",
    "Breaks a trivia tie: finish one point short and roll 4 or more to win.",
    "The house cash jar. $20 for food, not a dollar more.",
    "One token = one skee-ball run (3 balls).",
    "Skee-ball winnings. Rosa trades 3 of them for free dessert.",
};
static const char *item_art(uint8_t i)
{
    switch (i) {
    case I_KEYS:   return ART_KEYS;
    case I_CASH:   return ART_CASH;
    case I_CODE:   return ART_PHONE;
    case I_DICE:   return ART_DICE;
    case I_JAR:    return ART_JAR;
    case I_TOKEN:  return ART_TOKEN;
    default:       return ART_TICKETS;
    }
}

/* ---- Characters (predefined: pick one) ---- */
static const char *const CLASS_NAME[3] = { "Alex the Brainiac", "Jordan the Charmer", "Riley the Foodie" };
static const char *const CLASS_PERK[3] = {
    "Perk: the first wrong trivia answer is forgiven",
    "Perk: Mia gives a free arcade token; Chad whispers the cipher shift",
    "Perk: the pizza menu shows value per dollar; you know fire safety",
};

/* ---- Difficulty (index 0 = Easy, 1 = Hard) ---- */
typedef struct {
    uint8_t trivia_q;     /* number of trivia questions            */
    uint8_t trivia_need;  /* correct answers needed to win          */
    uint8_t food_need;    /* servings needed to feed 4 guys         */
    uint8_t token_cost;   /* dollars per arcade token               */
    uint8_t skee_tol;     /* skee-ball: how far off a throw can be  */
    uint8_t code_tries;   /* tries at the bouncer's code word       */
    uint8_t fire_slack;   /* towel mistakes allowed in a grease fire*/
    uint8_t party_clock;  /* actions allowed at the party           */
} Diff;
static const Diff DIFFS[2] = {
    /* Easy */ { 3, 2, 6, 5, 1, 4, 2, 10 },
    /* Hard */ { 4, 3, 8, 8, 0, 3, 0, 5 },
};
static const char *const DIFF_NAME[2] = { "EASY", "HARD" };

/* ---- Trivia ---- */
typedef struct { const char *q; const char *opt[4]; uint8_t ans; } Trivia;
#define TRIVIA_COUNT 8
static const Trivia TRIVIA[TRIVIA_COUNT] = {
    {"In chess, which piece moves only diagonally?", {"Rook", "Bishop", "Knight", "Pawn"}, 1},
    {"What do you collect passing GO in Monopoly?", {"$100", "$150", "$200", "$500"}, 2},
    {"How many bits are in one byte?", {"4", "8", "16", "32"}, 1},
    {"What is binary 1010 in decimal?", {"8", "10", "12", "14"}, 1},
    {"Which gate outputs 1 only when BOTH inputs are 1?", {"OR", "XOR", "AND", "NOR"}, 2},
    {"How many squares are on a chessboard?", {"32", "48", "64", "81"}, 2},
    {"Which Uno card makes the next player draw four?", {"Skip", "Reverse", "Wild Draw Four", "Draw Two"}, 2},
    {"Which planet is known as the Red Planet?", {"Venus", "Mars", "Jupiter", "Mercury"}, 1},
};

/* ---- Pizza menu (index matches key 1..7) ---- */
#define MENU_COUNT 7
static const char *const MENU_NAME[MENU_COUNT] = {
    "Large Pizza", "Medium Pizza", "Wings", "Fries", "Breadsticks", "Soda (2L)", "Garden Salad"
};
static const uint8_t MENU_PRICE[MENU_COUNT] = { 12, 8, 10, 4, 5, 3, 6 };
static const uint8_t MENU_SERV[MENU_COUNT]  = {  4, 3,  3, 2, 2, 0, 1 };
#define FOOD_BUDGET 20
#define TRAY_MAX    12

/* ---- Code word cipher (index 0 = Easy, 1 = Hard) ---- */
static const char *const CODE_WORD[2]  = { "GOLDFISH", "FLAMINGO" };
static const uint8_t     CODE_SHIFT[2] = { 1, 3 };

/* =========================================================================
 * 3. Game state
 * ========================================================================= */
typedef enum { AF_EXPLORE, AF_PUZZLE, AF_RISK, AF_VICTORY, AF_ENTER } After;

typedef struct {
    State    st;           /* current state of the state machine            */
    uint8_t  cls;          /* chosen character 0..2                         */
    uint8_t  diff;         /* 0 = Easy, 1 = Hard                            */
    uint8_t  room;         /* current room                                  */
    uint16_t flags;        /* story flags (F_...)                           */
    uint8_t  has[I_COUNT]; /* inventory counts (keys/code/dice/jar are 0/1) */
    uint8_t  party_clock;  /* actions left before the rooftop dare          */
    uint16_t steps;        /* number of actions taken (shown on win screen) */
    uint8_t  visited;      /* bit per room visited                          */
    uint32_t rng;          /* random number generator state (never 0)       */
    const char *msg;       /* one-line message shown on the room screen     */

    /* --- sub-state for the screen currently being shown --- */
    uint8_t  waiting;            /* 1 = a "press any key" prompt is showing    */
    uint8_t  after, after_arg;   /* what to do when "press any key" is pressed */
    uint8_t  dlg_mode;           /* 0 = any key, 1 = Mia's shop                */
    uint8_t  inv_view;           /* inventory: 0 = list, 1 = looking at an item*/
    uint8_t  pz, pz_i, pz_score; /* puzzle id, step counter, score             */
    uint8_t  pz_free;            /* trivia: forgiven wrong answers left        */
    uint8_t  pz_fb;              /* feedback code for the last answer/key       */
    uint8_t  pz_hits;            /* skee-ball: bit per ring that scored          */
    uint8_t  fb_a;               /* extra number for the feedback line           */
    uint8_t  picks[4];           /* trivia: chosen question numbers            */
    uint8_t  tray_n, tray_price[TRAY_MAX], tray_serv[TRAY_MAX]; /* food tray   */
    uint8_t  skee_target[3];     /* skee-ball: power needed for each ring      */
    char     skee_clue[3][20];   /* skee-ball: the clue text for each ring     */
    uint8_t  tries;              /* code word: tries left                      */
    char     inbuf[12];          /* code word: what the player has typed       */
    uint8_t  inlen;
    uint8_t  risk;               /* which risk screen is showing               */
    uint8_t  fire_done, fire_slack;  /* grease fire: bit0 lid, bit1 soda       */
    uint8_t  ending;             /* which ending the victory screen shows      */
    uint8_t  over;               /* which game-over screen                     */
    uint8_t  vis[MAX_ACTIONS];   /* room screen: index of action behind key N  */
    uint8_t  vis_n;
} Game;

static Game g;        /* the live game */
static Game saved;    /* checkpoint taken every time a room is entered */

/* ---- tiny helpers ---- */
#define HAS_FLAG(f)   ((g.flags & (f)) != 0u)
#define SET_FLAG(f)   (g.flags |= (f))

/** Next random number in 0..n-1 (uses the assembly xorshift routine). */
static uint32_t rnd(uint32_t n)
{
    g.rng = asm_xorshift32(g.rng);
    return (g.rng >> 8) % n;
}

/** Number of servings a Foodie sees as "value": servings per dollar x100 */
static void out_value(uint8_t serv, uint8_t price)
{
    uint32_t v = ((uint32_t)serv * 100u) / price;   /* e.g. 33 for 0.33 */
    out_num(v / 100u); out_ch('.');
    out_ch((char)('0' + (v % 100u) / 10u)); out_ch((char)('0' + (v % 10u)));
}

/* forward declarations of the state machine pieces */
static void draw_menu(void);
static void draw_room(void);
static void enter_room(uint8_t r);
static void do_after(void);
static void start_puzzle(uint8_t p);
static void start_risk(uint8_t r);
static void start_victory(uint8_t e);
static void start_gameover(uint8_t why);
static void goto_explore(void);
static void mia_draw(void);

/** Show "press any key", remember what to do afterwards. */
static void wait_key(State st, After a, uint8_t arg)
{
    out("\r\n  [press any key]");
    g.st = st; g.after = (uint8_t)a; g.after_arg = arg; g.waiting = 1;
}

/* =========================================================================
 * 4. Menu, help, character setup
 * ========================================================================= */
static void draw_menu(void)
{
    g.st = ST_MENU;
    cls();
    nl();
    out(ART_BANNER);
    out("      ~ one risky Friday night ~\r\n\r\n");
    out("        [P] Play\r\n        [H] How to play\r\n        [X] Exit\r\n\r\n  > ");
}

static void draw_help(void)
{
    g.st = ST_HELP;
    banner("HOW TO PLAY");
    out("  GOAL   Get everyone through the night alive and having fun.\r\n"
        "         Three endings are safe. Five choices can kill you.\r\n\r\n"
        "  KEYS   Press the number shown next to an action. No Enter needed.\r\n"
        "         M = map (shows you @ and items *)    I = inventory\r\n\r\n"
        "  LOCKS  Car Keys (to go out), Cash (arcade), Code Word (party).\r\n"
        "         Look around the Living Room first!\r\n\r\n"
        "  [press any key]");
}

static void draw_setup_class(void)
{
    g.st = ST_SETUP_CLASS;
    banner("CHOOSE YOUR CHARACTER");
    out("  [1] Alex the Brainiac     Brains 5  Charm 2  Appetite 3\r\n"
        "      first wrong trivia answer is forgiven\r\n\r\n"
        "  [2] Jordan the Charmer    Brains 3  Charm 5  Appetite 2\r\n"
        "      free arcade token; Chad whispers the cipher shift\r\n\r\n"
        "  [3] Riley the Foodie      Brains 2  Charm 3  Appetite 5\r\n"
        "      pizza menu shows value; knows fire safety\r\n\r\n  > ");
}

static void draw_setup_diff(void)
{
    g.st = ST_SETUP_DIFF;
    banner("CHOOSE A DIFFICULTY");
    out("  [1] EASY   3 trivia questions (need 2), cipher shift is told to you,\r\n"
        "             2 fire slips allowed, skee-ball is forgiving (+/-1),\r\n"
        "             tokens $5, a long party clock.\r\n\r\n"
        "  [2] HARD   4 trivia questions (need 3), cipher shift is secret,\r\n"
        "             no fire slips, skee-ball must be exact,\r\n"
        "             tokens $8, a short party clock.\r\n\r\n  > ");
}

/** Reset everything for a brand new game and show the intro. */
static void new_game(void)
{
    uint32_t seed = g.rng;           /* keep the seed taken from the player's timing */
    uint8_t cls = g.cls, diff = g.diff;
    memset(&g, 0, sizeof g);
    g.rng = seed ? seed : 0x1234567u;
    g.cls = cls; g.diff = diff;
    g.pz_free = (cls == 0u) ? 1u : 0u;
    banner("TONIGHT'S PLAN");
    out("  It is Friday night and the boys are bored at home.\r\n"
        "  You are in charge of the night. Stay in and play games, or go\r\n"
        "  out to the arcade, a house party and a late-night diner.\r\n"
        "  Every choice sends the night down a different path.\r\n"
        "  Someone could die, so pick the safe option.\r\n\r\n  ");
    out(CLASS_NAME[g.cls]); out("   ["); out(DIFF_NAME[g.diff]); out("]\r\n  ");
    out(CLASS_PERK[g.cls]); nl();
    out("\r\n  Tip: look for the Car Keys and your phone in the Living Room.\r\n");
    g.room = R_LIVING; g.visited = 1u << R_LIVING;
    g.msg = "You are in the Living Room.";
    saved = g;                         /* first checkpoint */
    saved.st = ST_EXPLORE; saved.msg = NULL; saved.waiting = 0;
    wait_key(ST_EXAMINE, AF_EXPLORE, 0);
}

/* =========================================================================
 * 5. EXPLORATION (the hub state)
 * ========================================================================= */

/** Is there still something to pick up in this room? (used by the map) */
static uint8_t item_here(uint8_t r)
{
    switch (r) {
    case R_LIVING:  return (uint8_t)(!HAS_FLAG(F_KEYS_FOUND) || !HAS_FLAG(F_PHONE_READ));
    case R_CLOSET:  return (uint8_t)!HAS_FLAG(F_DICE_TAKEN);
    case R_KITCHEN: return (uint8_t)!HAS_FLAG(F_JAR_TAKEN);
    case R_ARCADE:  return (uint8_t)!HAS_FLAG(F_TOKEN_TAKEN);
    default:        return 0u;
    }
}

/** Is an action available right now? (picked-up items disappear) */
static uint8_t action_visible(uint8_t room, uint8_t idx)
{
    const Action *a = &ROOM_ACTIONS[room][idx];
    if (a->label == NULL) return 0u;
    if (a->type == A_ITEM) {
        if (a->arg == I_DICE  && HAS_FLAG(F_DICE_TAKEN))  return 0u;
        if (a->arg == I_JAR   && HAS_FLAG(F_JAR_TAKEN))   return 0u;
        if (a->arg == I_TOKEN && HAS_FLAG(F_TOKEN_TAKEN)) return 0u;
    }
    return 1u;
}

/** Why can't the player go through this door? NULL = they can. */
static const char *door_block(uint8_t from, uint8_t to)
{
    if (from == R_LIVING && to == R_DRIVEWAY && !g.has[I_KEYS])
        return "Jake blocks the door: 'No keys, no night out. Check the couch!'";
    if (from == R_CLOSET && to == R_KITCHEN && !HAS_FLAG(F_TRIVIA_WON))
        return "The kitchen door is locked. Theo: 'Beat me at trivia first.'";
    if (from == R_DOWNTOWN && to == R_ARCADE && g.has[I_CASH] == 0u && g.has[I_TOKEN] == 0u)
        return "The arcade guard says: 'Cash only, friend.' You have none.";
    if (from == R_DOWNTOWN && to == R_PARTY && !g.has[I_CODE])
        return "The party crowd says: 'No code word, no party.' Check your phone at home.";
    return NULL;
}

/** Draw the room screen: HUD, art, description, numbered action list. */
static void draw_room(void)
{
    uint8_t i, n = 0, any = 0, col;
    g.st = ST_EXPLORE;
    cls();
    out(RULE);
    out(" FRIDAY NIGHT PLANS  "); out(CLASS_NAME[g.cls]); out("  ["); out(DIFF_NAME[g.diff]); out("]\r\n");
    out(" Room "); out_num((uint32_t)g.room + 1u); out("/8: "); out(ROOM_NAME[g.room]);
    if (g.room == R_PARTY) { out("      Party clock: "); out_num(g.party_clock); }
    out("\r\n Carrying: ");
    col = 11;                                   /* characters on this line so far */
    for (i = 0; i < I_COUNT; i++) {
        if (g.has[i] == 0u) continue;
        if (any) out(", ");
        /* start a new line before the list gets wider than the 70-column banner */
        if (col + strlen(ITEM_NAME[i]) + 6u > 70u) { out("\r\n           "); col = 11; }
        col += (uint8_t)(strlen(ITEM_NAME[i]) + 6u);
        out(ITEM_NAME[i]);
        if (i == I_CASH || i == I_JAR) { out(" $"); out_num(g.has[i]); }
        else if (i == I_TOKEN || i == I_TICKET) { out(" x"); out_num(g.has[i]); }
        any = 1;
    }
    if (!any) out("(nothing yet)");
    out("\r\n"); out(RULE);
    out(room_art(g.room));
    out(ROOM_DESC[g.room]); nl();
    if (g.msg) { out("\r\n >> "); out(g.msg); nl(); g.msg = NULL; }
    nl();
    for (i = 0; i < MAX_ACTIONS; i++) {
        if (!action_visible(g.room, i)) continue;
        g.vis[n++] = i;
        out("  ["); out_num(n); out("] "); out(ROOM_ACTIONS[g.room][i].label);
        if (ROOM_ACTIONS[g.room][i].type == A_GO) {
            const char *why = door_block(g.room, ROOM_ACTIONS[g.room][i].arg);
            if (why) out("  (locked)");
        }
        nl();
    }
    g.vis_n = n;
    out("\r\n  [M] Map   [I] Inventory\r\n  > ");
}

/** Return to the room screen (or trigger the midnight rooftop dare). */
static void goto_explore(void)
{
    if (g.room == R_PARTY && g.party_clock == 0u) { start_risk(R_ROOF); return; }
    draw_room();
}

/** Move to another room, take a checkpoint, and draw it. */
static void enter_room(uint8_t r)
{
    g.room = r;
    g.visited |= (uint8_t)(1u << r);
    g.party_clock = DIFFS[g.diff].party_clock;
    saved = g;                         /* checkpoint for "retry" after a game over */
    saved.st = ST_EXPLORE;
    saved.msg = NULL; saved.waiting = 0;
    draw_room();
}

/* ---- The map: shows where you are (@) and where items remain (*) ---- */
static void map_box(uint8_t r)
{
    /* one line of a box: "| 1 LIVING   @* |" */
    out("| "); out_num((uint32_t)r + 1u); out(" "); out(ROOM_SHORT[r]); out(" ");
    out_ch(g.room == r ? '@' : ' ');
    out_ch(item_here(r) ? '*' : ' ');
    out(" |");
}
#define BOX_TOP "+---------------+"
#define NONE 255u

/** Print one row of up to three boxes. hlink: '-' joins box c to box c+1. */
static void map_row(uint8_t a, uint8_t b, uint8_t c, uint8_t link01, uint8_t link12)
{
    uint8_t rooms[3]; uint8_t k;
    rooms[0] = a; rooms[1] = b; rooms[2] = c;
    out("  ");
    for (k = 0; k < 3; k++) { out(rooms[k] == NONE ? "                 " : BOX_TOP); if (k < 2) out("   "); }
    out("\r\n  ");
    for (k = 0; k < 3; k++) {
        if (rooms[k] == NONE) out("                 "); else map_box(rooms[k]);
        if (k == 0) out(link01 ? "---" : "   ");
        if (k == 1) out(link12 ? "---" : "   ");
    }
    out("\r\n  ");
    for (k = 0; k < 3; k++) { out(rooms[k] == NONE ? "                 " : BOX_TOP); if (k < 2) out("   "); }
    out("\r\n");
}

/** Vertical connector line between two rows: bit k set => a '|' under box k. */
static void map_vlink(uint8_t mask)
{
    uint8_t k;
    out("  ");
    for (k = 0; k < 3; k++) {
        out("        ");
        out((mask & (1u << k)) ? "|" : " ");
        out("        ");
        if (k < 2) out("   ");
    }
    out("\r\n");
}

static void draw_map(void)
{
    banner("MAP OF THE NIGHT");
    map_row(R_CLOSET, R_KITCHEN, NONE, 1, 0);
    map_vlink(0x1);
    map_row(R_LIVING, R_DRIVEWAY, NONE, 1, 0);
    map_vlink(0x2);
    map_row(R_ARCADE, R_DOWNTOWN, R_DINER, 1, 1);
    map_vlink(0x2);
    map_row(NONE, R_PARTY, NONE, 0, 0);
    out("  @ = you are here    * = an item is still to be found\r\n"
        "  (the Kitchen also leads back to the Living Room, the Party to the Diner)\r\n"
        "  [press any key]");
    g.st = ST_EXAMINE; g.after = AF_EXPLORE; g.after_arg = 0; g.waiting = 1;
}

/* =========================================================================
 * 6. INVENTORY state
 * ========================================================================= */
static void scrambled_code(char *dst)   /* the cipher text Chad texted you */
{
    asm_caesar(CODE_WORD[g.diff], dst, (int32_t)CODE_SHIFT[g.diff]);
}

static void draw_inventory(void)
{
    uint8_t i, n = 0;
    g.st = ST_INVENTORY; g.inv_view = 0;
    banner("INVENTORY");
    for (i = 0; i < I_COUNT; i++) {
        if (g.has[i] == 0u) continue;
        n++;
        out("  ["); out_num(i + 1u); out("] "); out(ITEM_NAME[i]);
        if (i == I_CASH || i == I_JAR) { out("  ($"); out_num(g.has[i]); out(")"); }
        if (i == I_TOKEN || i == I_TICKET) { out("  x"); out_num(g.has[i]); }
        nl();
    }
    if (n == 0) out("  Your pockets are empty.\r\n");
    out("\r\n  Press an item's number to look at it, or any other key to close.\r\n  > ");
}

static void inventory_key(uint8_t k)
{
    char scr[12];
    if (g.inv_view) { draw_inventory(); return; }           /* back to the list */
    if (k >= '1' && k < '1' + I_COUNT && g.has[k - '1']) {
        uint8_t i = (uint8_t)(k - '1');
        banner(ITEM_NAME[i]);
        out(item_art(i)); nl();
        out("  "); out(ITEM_DESC[i]); nl();
        if (i == I_CODE) {
            scrambled_code(scr);
            out("\r\n  Chad's text: 'The password is scrambled, every letter pushed forward.");
            out(g.diff == 0u ? "\r\n  Push it BACK by 1.'" : (g.cls == 1u ? "\r\n  (Chad whispers: it's shifted by 3.)'" : "\r\n  It's the classic Caesar trick. Julius had a favorite shift.'"));
            out("\r\n  Scrambled word:  "); out(scr); nl();
        }
        out("\r\n  [press any key]");
        g.inv_view = 1;
        return;
    }
    goto_explore();
}

/* =========================================================================
 * 7. EXAMINE and DIALOGUE states
 * ========================================================================= */

/** Pickup screen: "YOU FOUND ..." with the item's ASCII art. */
static void found_screen(uint8_t item, After a)
{
    banner("YOU FOUND SOMETHING");
    out("  "); out(ITEM_NAME[item]); nl(); nl();
    out(item_art(item)); nl();
    out("  "); out(ITEM_DESC[item]); nl();
    wait_key(ST_EXAMINE, a, 0);
}

static void examine(uint8_t id)
{
    g.st = ST_EXAMINE;
    switch (id) {
    case EX_COUCH:
        if (HAS_FLAG(F_KEYS_FOUND)) {
            banner("THE COUCH"); out(ART_COUCH); out("  Just crumbs and one sad pretzel.\r\n");
            wait_key(ST_EXAMINE, AF_EXPLORE, 0);
        } else {
            SET_FLAG(F_KEYS_FOUND); g.has[I_KEYS] = 1;
            g.msg = "Car Keys found. The front door should open now.";
            found_screen(I_KEYS, AF_EXPLORE);
        }
        break;
    case EX_PHONE:
        if (HAS_FLAG(F_PHONE_READ)) {
            banner("YOUR PHONE"); out(ART_PHONE); out("\r\n  Chad's text is still there. Open your inventory (I) to reread it.\r\n");
            wait_key(ST_EXAMINE, AF_EXPLORE, 0);
        } else {
            SET_FLAG(F_PHONE_READ); g.has[I_CODE] = 1;
            g.msg = "Party Code Word saved. Read it in your inventory (I).";
            found_screen(I_CODE, AF_EXPLORE);
        }
        break;
    case EX_NOOK:
        banner("GAME-NIGHT NOOK");
        if (!HAS_FLAG(F_TRIVIA_WON) || !HAS_FLAG(F_FOOD_OK)) {
            out("  A cozy corner. You are not ready to settle in yet:\r\n"
                "  win the trivia showdown and get food on the way first.\r\n");
            wait_key(ST_EXAMINE, AF_EXPLORE, 0);
        } else {
            out("  Trivia won, food on the way. Stay home for game night!\r\n");
            wait_key(ST_EXAMINE, AF_VICTORY, 1);
        }
        break;
    case EX_CAR:
        if (!g.has[I_KEYS]) {
            banner("YOUR CAR"); out(ART_CAR); nl();
            out("  The car is locked. You need the Car Keys.\r\n");
            wait_key(ST_EXAMINE, AF_EXPLORE, 0);
        } else if (!HAS_FLAG(F_DRIVER)) {
            start_risk(R_DRIVE);
        } else {
            banner("YOUR CAR"); out(ART_CAR); nl();
            out("  Theo drives you downtown.\r\n");
            g.msg = "Theo drove you downtown safely.";
            wait_key(ST_EXAMINE, AF_ENTER, R_DOWNTOWN);
        }
        break;
    default: /* EX_DANCE */
        banner("DANCE FLOOR");
        out("  You bust a move. The party clock keeps ticking, though.\r\n");
        wait_key(ST_EXAMINE, AF_EXPLORE, 0);
        break;
    }
}

static void talk(uint8_t npc)
{
    g.st = ST_DIALOGUE; g.dlg_mode = 0;
    banner("TALKING");
    switch (npc) {
    case N_JAKE_L:
        out("  Jake: ");
        if (!HAS_FLAG(F_JAKE_CASH)) {
            SET_FLAG(F_JAKE_CASH); g.has[I_CASH] = 20;
            out("'Bro, finally! Here is twenty bucks for the arcade.\r\n        "
                "We are GOING OUT. The keys are in the couch, I think.'\r\n");
            g.msg = "Jake handed you $20.";
        } else {
            out("'Keys. Couch. Go. Also, let ME drive!'\r\n");
        }
        break;
    case N_THEO_C:
        if (HAS_FLAG(F_TRIVIA_WON)) {
            out("  Theo: 'You beat me fair and square. The kitchen is open.'\r\n");
        } else {
            out("  Theo: 'Trivia showdown! Win and I unlock the kitchen.\r\n"
                "         Lose and we rematch.'\r\n");
            wait_key(ST_DIALOGUE, AF_PUZZLE, P_TRIVIA);
            return;
        }
        break;
    case N_MARCUS:
        if (HAS_FLAG(F_FOOD_OK)) out("  Marcus: 'Food is ordered and under budget. Proud of us.'\r\n");
        else out("  Marcus: 'Grab the cash jar. Feed four guys for $20 or less.\r\n"
                 "           Do NOT fry anything. If grease burns, never use water.'\r\n");
        break;
    case N_THEO_D:
        out("  Theo: 'I'll be the sober driver tonight. Jake says he's fine.\r\n"
            "         He is not fine.'\r\n");
        break;
    case N_MIA:
        g.dlg_mode = 1;
        g.pz_fb = 0;
        if (g.cls == 1u && !HAS_FLAG(F_MIA_GIFT)) {
            SET_FLAG(F_MIA_GIFT); g.has[I_TOKEN]++;
            g.pz_fb = 3;                                   /* show the free-token line */
        }
        mia_draw();
        return;
    case N_CHAD:
        out("  Chad: 'Welcome! Watch the clock. After midnight things get stupid on the\r\n"
            "         roof. The drinks are special. Ask for water if you're not sure.'\r\n");
        break;
    case N_ROSA:
        if (g.has[I_TICKET] >= 3u && !HAS_FLAG(F_DESSERT)) {
            g.has[I_TICKET] -= 3u; SET_FLAG(F_DESSERT);
            out("  Rosa: 'Skee-ball tickets? That's a free dessert, hon.'\r\n  You get a slice of pie.\r\n");
            g.msg = "Free dessert! (3 tickets traded)";
        } else {
            out("  Rosa: 'Finish the pancake tower as a TEAM and it's on the house.\r\n"
                "         And don't let Jake talk you into the ghost-pepper wing dare.'\r\n");
        }
        break;
    default: /* N_JAKE_D */
        out("  Jake: 'I dare you to eat a ghost-pepper wing! Scaredy-cat!'\r\n");
        wait_key(ST_DIALOGUE, AF_RISK, R_WINGS);
        return;
    }
    wait_key(ST_DIALOGUE, AF_EXPLORE, 0);
}

/** Draw Mia's token counter. The whole screen is redrawn on every key so it never grows. */
static void mia_draw(void)
{
    banner("ARCADE COUNTER");
    out(ART_TOKEN); nl();
    if (g.pz_fb == 3u) out("  Mia: 'Aw, you're sweet. Here's a free token.'\r\n");
    out("  Mia: 'Tokens are $"); out_num(DIFFS[g.diff].token_cost); out(" each. One token = one skee-ball run.'\r\n\r\n");
    out("  Cash: $"); out_num(g.has[I_CASH]); out("    Tokens: "); out_num(g.has[I_TOKEN]); nl();
    if (g.pz_fb == 1u) out("  >> Clink! One token.\r\n");
    if (g.pz_fb == 2u) out("  >> Mia: 'You're short on cash.'\r\n");
    out("\r\n  [1] Buy a token    [2] Leave\r\n  > ");
    g.pz_fb = 0;
}

static void mia_key(uint8_t k)
{
    uint8_t cost = DIFFS[g.diff].token_cost;
    if (k == '1') {
        if (g.has[I_CASH] >= cost) {
            g.has[I_CASH] = (uint8_t)(g.has[I_CASH] - cost); g.has[I_TOKEN]++;
            g.pz_fb = 1;
        } else {
            g.pz_fb = 2;
        }
        mia_draw();
    } else if (k == '2') {
        goto_explore();
    }
}

/* =========================================================================
 * 8. PUZZLE state: trivia, food budget, skee-ball, code word
 * ========================================================================= */
/** One line telling the player how the previous question went. */
static void trivia_feedback(void)
{
    const Trivia *p = &TRIVIA[g.picks[g.pz_i - 1u]];
    out("\r\n  >> ");
    if (g.pz_fb == 1u) out("Correct!");
    else if (g.pz_fb == 3u) { out("Wrong, but the Brainiac perk forgives it. The answer was: "); out(p->opt[p->ans]); }
    else { out("Nope. The answer was: "); out(p->opt[p->ans]); }
    nl();
}

/** Draw one trivia question on a fresh screen (so the screen never grows past the window). */
static void trivia_ask(void)
{
    uint8_t i; const Trivia *t = &TRIVIA[g.picks[g.pz_i]];
    banner("TRIVIA SHOWDOWN vs THEO");
    out("  Win by getting "); out_num(DIFFS[g.diff].trivia_need); out(" of "); out_num(DIFFS[g.diff].trivia_q);
    out(" right.   Score so far: "); out_num(g.pz_score);
    if (g.pz_free) out("   (Brainiac perk ready: first miss is forgiven)");
    nl();
    if (g.pz_i > 0u) trivia_feedback();
    out("\r\n  Question "); out_num((uint32_t)g.pz_i + 1u); out(" of "); out_num(DIFFS[g.diff].trivia_q);
    out(":  "); out(t->q); nl();
    for (i = 0; i < 4; i++) { out("    ["); out_num((uint32_t)i + 1u); out("] "); out(t->opt[i]); nl(); }
    out("  > ");
}

/** Draw the whole order screen again (menu + the tray so far + one feedback line). */
static void food_draw(void)
{
    uint8_t i;
    uint32_t total = asm_sum_u8(g.tray_price, g.tray_n);    /* assembly: add up the price bytes   */
    uint32_t serv  = asm_sum_u8(g.tray_serv,  g.tray_n);    /* assembly: add up the serving bytes */
    banner("ORDER FOOD: feed 4 guys for $20 or less");
    out("   #  Item            Price  Servings");
    if (g.cls == 2u) out("  Value/$");
    nl();
    for (i = 0; i < MENU_COUNT; i++) {
        out("   "); out_num((uint32_t)i + 1u); out("  "); out(MENU_NAME[i]);
        { uint8_t pad = (uint8_t)(16u - strlen(MENU_NAME[i])); while (pad--) out(" "); }
        out("$"); out_num(MENU_PRICE[i]); out(MENU_PRICE[i] < 10u ? "     " : "    ");
        out_num(MENU_SERV[i]);
        if (g.cls == 2u) { out("         "); out_value(MENU_SERV[i], MENU_PRICE[i]); }
        nl();
    }
    out("   F  Fry something yourself on the stove (free!)\r\n");
    out("\r\n  Goal: at least "); out_num(DIFFS[g.diff].food_need); out(" servings for $20 or less.\r\n");
    out("  Your tray: "); out_num(g.tray_n); out(" items, $"); out_num(total);
    out(", "); out_num(serv); out(" servings\r\n");
    if (g.pz_fb == 1u) { out("  >> Added "); out(MENU_NAME[g.fb_a]); nl(); }
    else if (g.pz_fb == 2u) out("  >> Tray cleared.\r\n");
    else if (g.pz_fb == 3u) out("  >> The tray is full.\r\n");
    else if (g.pz_fb == 4u) { out("  >> Marcus: 'That's $"); out_num(total); out(". We only have $20. Card declined!'\r\n"); }
    else if (g.pz_fb == 5u) { out("  >> Marcus: '"); out_num(serv); out(" servings? They're still hungry.'\r\n"); }
    out("\r\n  [1-7] add   [D] done   [C] clear   [Q] back   > ");
    g.pz_fb = 0;
}


/** Build a skee-ball clue like "3 x 2" and return the power it equals. */
static char *put_str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static char *put_num(char *p, int v) { if (v >= 10) *p++ = (char)('0' + v / 10); *p++ = (char)('0' + v % 10); return p; }

static void skee_make(void)
{
    uint8_t r;
    for (r = 0; r < 3; r++) {
        for (;;) {
            int a, b, c, t; char *p = g.skee_clue[r];
            if (g.diff == 0u) {                       /* Easy: one simple sum */
                if (r == 0)      { a = 1 + (int)rnd(4); b = 1 + (int)rnd(4); t = a + b; p = put_num(p, a); p = put_str(p, " + "); p = put_num(p, b); }
                else if (r == 1) { a = 2 + (int)rnd(2); b = 2 + (int)rnd(2); t = a * b; p = put_num(p, a); p = put_str(p, " x "); p = put_num(p, b); }
                else             { a = 6 + (int)rnd(4); b = 1 + (int)rnd(4); t = a - b; p = put_num(p, a); p = put_str(p, " - "); p = put_num(p, b); }
            } else {                                  /* Hard: two-step arithmetic */
                a = 2 + (int)rnd(3); b = 2 + (int)rnd(2); c = (int)rnd(6);
                if (r == 0)      { t = a * b - c;       p = put_num(p, a); p = put_str(p, " x "); p = put_num(p, b); p = put_str(p, " - "); p = put_num(p, c); }
                else if (r == 1) { t = (a + b) * 2 - c; p = put_str(p, "("); p = put_num(p, a); p = put_str(p, " + "); p = put_num(p, b); p = put_str(p, ") x 2 - "); p = put_num(p, c); }
                else             { t = a * b + c - 4;   p = put_num(p, a); p = put_str(p, " x "); p = put_num(p, b); p = put_str(p, " + "); p = put_num(p, c); p = put_str(p, " - 4"); }
            }
            *p = '\0';
            if (t >= 1 && t <= 9) { g.skee_target[r] = (uint8_t)t; break; }
        }
    }
}

/** Draw the skee-ball lane, the rings already thrown, and the next clue. */
static void skee_draw(void)
{
    static const char *const ring[3] = { "10", "20", "30" };
    uint8_t i;
    banner("SKEE-BALL: hit all 3 rings");
    out(ART_SKEE);
    out("  Each ring needs a throw POWER from 1 to 9. The clue gives it as a sum.\r\n");
    out(DIFFS[g.diff].skee_tol ? "  Within 1 of the target still counts.\r\n" : "  On Hard you must be exact.\r\n");
    for (i = 0; i < g.pz_i; i++) {
        out("    Ring "); out(ring[i]); out(((g.pz_hits >> i) & 1u) ? ": THUNK! it scores\r\n" : ": gutter ball\r\n");
    }
    if (g.pz_i < 3u) {
        out("\r\n  Ring "); out(ring[g.pz_i]); out(" needs power = "); out(g.skee_clue[g.pz_i]);
        out("\r\n  Throw power (1-9) > ");
    }
}

static void code_draw(void)
{
    char scr[12];
    banner("THE BOUNCER");
    out("  Chad's friend at the door: 'Hold up. Whisper the code word.'\r\n\r\n");
    scrambled_code(scr);
    out("  Your phone's scrambled text says:  "); out(scr);
    out(g.diff == 0u ? "\r\n  (Every letter was pushed FORWARD by 1. Push it back.)\r\n"
                     : "\r\n  (Read Chad's text in your inventory for his hint.)\r\n");
    out("\r\n  Type the word and press Enter (Enter alone = walk away).\r\n");
    out("  Tries left: "); out_num(g.tries); out("\r\n  > ");
    g.inlen = 0; g.inbuf[0] = '\0';
}

static void start_puzzle(uint8_t p)
{
    uint8_t i, n;
    g.st = ST_PUZZLE; g.pz = p; g.pz_i = 0; g.pz_score = 0;
    switch (p) {
    case P_TRIVIA:
        g.pz_free = (g.cls == 0u) ? 1u : 0u;
        for (n = 0; n < DIFFS[g.diff].trivia_q; ) {      /* pick distinct questions */
            uint8_t q = (uint8_t)rnd(TRIVIA_COUNT), dup = 0;
            for (i = 0; i < n; i++) if (g.picks[i] == q) dup = 1;
            if (!dup) g.picks[n++] = q;
        }
        trivia_ask();
        break;
    case P_FOOD:
        if (HAS_FLAG(F_FOOD_OK)) { g.msg = "Food is already on the way."; goto_explore(); return; }
        if (!g.has[I_JAR]) { g.msg = "Marcus: 'Grab the house cash jar first.'"; goto_explore(); return; }
        g.tray_n = 0; g.pz_fb = 0;
        food_draw();
        break;
    case P_SKEE:
        if (!g.has[I_TOKEN]) { g.msg = "You need a token. Talk to Mia at the counter."; goto_explore(); return; }
        g.has[I_TOKEN]--;
        skee_make();
        g.pz_hits = 0;
        skee_draw();
        break;
    default: /* P_CODE */
        g.tries = DIFFS[g.diff].code_tries;
        code_draw();
        break;
    }
}

static void trivia_key(uint8_t k)
{
    const Trivia *t = &TRIVIA[g.picks[g.pz_i]];
    const Diff *d = &DIFFS[g.diff];
    if (k < '1' || k > '4') return;
    if ((uint8_t)(k - '1') == t->ans) {
        g.pz_score++; g.pz_fb = 1;
    } else if (g.pz_free) {
        g.pz_free = 0; g.pz_score++; g.pz_fb = 3;
    } else {
        g.pz_fb = 2;
    }
    g.pz_i++;
    if (g.pz_i < d->trivia_q) { trivia_ask(); return; }

    /* all questions asked: show the last answer and work out the result */
    banner("TRIVIA SHOWDOWN: RESULT");
    trivia_feedback();
    out("\r\n  You got "); out_num(g.pz_score); out(" of "); out_num(d->trivia_q); out(".\r\n");
    if (g.pz_score < d->trivia_need && g.pz_score + 1u == d->trivia_need && g.has[I_DICE]) {
        uint8_t roll = (uint8_t)(1u + rnd(6));                 /* dice tie-break */
        out("  One point short! You roll the Dice Set... "); out_num(roll); out(" (4+ wins)\r\n");
        if (roll >= 4u) g.pz_score++;
    }
    if (g.pz_score >= d->trivia_need) {
        SET_FLAG(F_TRIVIA_WON);
        out("  Theo: 'Fair and square. The kitchen is unlocked!'\r\n");
        g.msg = "You won trivia. The Kitchen door is open.";
    } else {
        out("  Theo: 'So close! Talk to me again for a rematch.'\r\n");
    }
    wait_key(ST_PUZZLE, AF_EXPLORE, 0);
}

static void food_key(uint8_t k)
{
    uint32_t total, serv;
    if (k >= '1' && k < '1' + MENU_COUNT) {
        uint8_t i = (uint8_t)(k - '1');
        if (g.tray_n >= TRAY_MAX) { g.pz_fb = 3; }
        else {
            g.tray_price[g.tray_n] = MENU_PRICE[i]; g.tray_serv[g.tray_n] = MENU_SERV[i]; g.tray_n++;
            g.pz_fb = 1; g.fb_a = i;
        }
        food_draw();
    } else if (k == 'c' || k == 'C') {
        g.tray_n = 0; g.pz_fb = 2; food_draw();
    } else if (k == 'q' || k == 'Q') {
        goto_explore();
    } else if (k == 'f' || k == 'F') {
        start_risk(R_FIRE);
    } else if (k == 'd' || k == 'D') {
        total = asm_sum_u8(g.tray_price, g.tray_n);
        serv  = asm_sum_u8(g.tray_serv,  g.tray_n);
        if (total > FOOD_BUDGET) { g.pz_fb = 4; food_draw(); }
        else if (serv < DIFFS[g.diff].food_need) { g.pz_fb = 5; food_draw(); }
        else {
            g.has[I_JAR] = 0;                          /* the money is spent */
            SET_FLAG(F_FOOD_OK);
            banner("ORDER PLACED");
            out(ART_PIZZA);
            out("  Total $"); out_num(total); out(" for "); out_num(serv); out(" servings.\r\n");
            out("  Marcus: 'Under budget AND everyone eats. Legendary.'\r\n");
            g.msg = "Food ordered. Settle into the game-night nook, or head out.";
            wait_key(ST_PUZZLE, AF_EXPLORE, 0);
        }
    }
}

static void skee_key(uint8_t k)
{
    int p, diff; const Diff *d = &DIFFS[g.diff];
    if (k < '1' || k > '9') return;
    p = k - '0';
    diff = p - (int)g.skee_target[g.pz_i];
    if (diff < 0) diff = -diff;
    if (diff <= (int)d->skee_tol) { g.pz_score++; g.pz_hits |= (uint8_t)(1u << g.pz_i); }
    g.pz_i++;
    if (g.pz_i < 3u) { skee_draw(); return; }
    skee_draw();                                   /* shows all three results */
    if (g.pz_score == 3u) {
        SET_FLAG(F_SKEE_WON); g.has[I_TICKET] += 5u;
        out("\r\n  ALL THREE RINGS! JACKPOT! You win 5 prize tickets.\r\n"); out(ART_TICKETS);
        g.msg = "5 Prize Tickets won. Rosa at the diner trades 3 for dessert.";
    } else {
        out("\r\n  Only "); out_num(g.pz_score); out(" of 3. Buy another token from Mia and try again.\r\n");
    }
    wait_key(ST_PUZZLE, AF_EXPLORE, 0);
}

static void code_key(uint8_t k)
{
    if (k == 8u || k == 127u) {                              /* backspace */
        if (g.inlen) { g.inlen--; g.inbuf[g.inlen] = '\0'; out("\b \b"); }
    } else if (k == '\r' || k == '\n') {                     /* Enter = submit */
        char typed[12], want[12];
        out("\r\n");
        if (g.inlen == 0u) { g.msg = "You step back from the door."; goto_explore(); return; }
        asm_caesar(g.inbuf, typed, 0);                                          /* upper-case the guess  */
        asm_caesar(CODE_WORD[g.diff], want, 0);                                 /* (already upper case)  */
        if (strcmp(typed, want) == 0) {
            SET_FLAG(F_PARTY_IN);
            out("  'Welcome in!'\r\n");
            g.msg = "You are in. Watch the party clock!";
            wait_key(ST_PUZZLE, AF_ENTER, R_PARTY);
            return;
        }
        g.tries--;
        if (g.tries == 0u) {
            out("  'Not happening. Come back when you've figured it out.'\r\n");
            g.msg = "The bouncer turned you away. Try again.";
            wait_key(ST_PUZZLE, AF_EXPLORE, 0);
            return;
        }
        out("  'Nope.'  Tries left: "); out_num(g.tries); out("\r\n  > ");
        g.inlen = 0; g.inbuf[0] = '\0';
    } else if (((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z')) && g.inlen < 10u) {
        g.inbuf[g.inlen++] = (char)k; g.inbuf[g.inlen] = '\0';
        out_ch((char)k);                                     /* echo the letter */
    }
}

/* =========================================================================
 * 9. RISK state: choices that can end the night
 * ========================================================================= */
static void risk_menu3(const char *a, const char *b, const char *c)
{
    out("\r\n  [1] "); out(a); out("\r\n  [2] "); out(b);
    if (c) { out("\r\n  [3] "); out(c); }
    out("\r\n  > ");
}

static void start_risk(uint8_t r)
{
    g.st = ST_RISK; g.risk = r;
    switch (r) {
    case R_RECLINER:
        banner("THE RECLINER"); out(ART_COUCH);
        out("  The recliner is SO comfortable. Doing nothing all night sounds amazing,\r\n  but it is Friday night.\r\n");
        risk_menu3("Sink in and do nothing all night", "Get back up and make a plan", NULL);
        break;
    case R_DRIVE:
        banner("WHO DRIVES?"); out(ART_CAR);
        out("  Jake wants to drive. Theo offers to be the sober driver. You hold the keys.\r\n");
        risk_menu3("Let Jake drive (he is 'fine')", "Let Theo drive (he's sober)", NULL);
        break;
    case R_FIRE:
        g.fire_done = 0; g.fire_slack = DIFFS[g.diff].fire_slack;
        banner("GREASE FIRE!"); out(ART_FIRE);
        out("  The pan erupts in flames! What do you do?\r\n");
        if (g.cls == 2u) out("  Foodie instinct: 'Never water on a grease fire. Smother it.'\r\n");
        out("\r\n  [1] Throw water on it\r\n  [2] Put the lid on the pan\r\n  [3] Dump baking soda on it\r\n  [4] Wave a towel at it\r\n  > ");
        break;
    case R_DRINK:
        banner("THE MYSTERY DRINK"); out(ART_DRINK);
        out("  A guy you've never met hands you a glowing drink. 'Trust me,' he says.\r\n");
        risk_menu3("Drink it", "Ask for water", "Skip it");
        break;
    case R_ROOF:
        banner("MIDNIGHT: THE ROOFTOP DARE"); out(ART_ROOF);
        out("  The party clock ran out. The dare crew drags you to the roof:\r\n  'Jump into the pool!'\r\n");
        risk_menu3("Take the dare", "No way. Leave the party", NULL);
        break;
    case R_WINGS:
        banner("JAKE'S WING DARE"); out(ART_WINGS);
        out("  Jake slides a plate of ghost-pepper wings across the table.\r\n");
        risk_menu3("Eat the wing", "Decline politely", NULL);
        break;
    default: /* R_PANCAKE */
        banner("THE PANCAKE TOWER"); out(ART_PANCAKES);
        out("  Rosa sets down a tower of pancakes taller than your head.\r\n  'Finish it and it's free!'\r\n");
        risk_menu3("Eat it solo", "Split it as a team", "Not hungry");
        break;
    }
}

static const uint8_t RISK_OPTS[7] = { 2, 2, 4, 3, 2, 2, 3 };   /* options per risk screen */

static void risk_key(uint8_t k)
{
    if (k < '1' || k > '4') return;
    k = (uint8_t)(k - '1');                       /* 0..3 */
    if (k >= RISK_OPTS[g.risk]) return;
    switch (g.risk) {
    case R_RECLINER:
        if (k == 0) start_victory(3); else if (k == 1) goto_explore();
        break;
    case R_DRIVE:
        if (k == 0) start_gameover(G_CRASH);
        else if (k == 1) { SET_FLAG(F_DRIVER); g.msg = "Theo drives you downtown safely."; enter_room(R_DOWNTOWN); }
        break;
    case R_FIRE:
        if (k == 0) { start_gameover(G_FIRE); return; }
        if (k == 1) { g.fire_done |= 1u; out("\r\n  The lid cuts off some air.\r\n"); }
        else if (k == 2) { g.fire_done |= 2u; out("\r\n  The baking soda smothers the flames.\r\n"); }
        else if (k == 3) {
            if (g.fire_slack == 0u) { start_gameover(G_FIRE); return; }
            g.fire_slack--; out("\r\n  The towel fans the flames! The fire grows. Slips left: "); out_num(g.fire_slack); nl();
        } else return;
        if (g.fire_done == 3u) {
            out("\r\n  Fire out! Nobody got hurt.  Marcus: 'Never. Fry. Anything. Again.'\r\n");
            g.msg = "Fire out. Order from the menu this time.";
            wait_key(ST_RISK, AF_EXPLORE, 0);
        } else out("  > ");
        break;
    case R_DRINK:
        if (k == 0) start_gameover(G_DRINK);
        else { g.msg = (k == 1) ? "Water. Boring, but you live." : "You wave the drink away. Smart."; goto_explore(); }
        break;
    case R_ROOF:
        if (k == 0) start_gameover(G_ROOF);
        else if (k == 1) { g.msg = "You left the party before things got worse. Smart."; enter_room(R_DOWNTOWN); }
        break;
    case R_WINGS:
        if (k == 0) start_gameover(G_WINGS);
        else if (k == 1) { g.msg = "You decline. Jake sulks and eats it himself."; goto_explore(); }
        break;
    default: /* R_PANCAKE */
        if (k == 0) { g.msg = "You tap out at pancake seven. The tower stands. Try it as a team."; goto_explore(); }
        else if (k == 1) {
            if (HAS_FLAG(F_SKEE_WON) && HAS_FLAG(F_PARTY_IN)) start_victory(2);
            else { g.msg = "Rosa: 'That tower needs a full table. Win big at the arcade and bring the party crew.'"; goto_explore(); }
        }
        else if (k == 2) goto_explore();
        break;
    }
}

/* =========================================================================
 * 10. VICTORY and GAME OVER
 * ========================================================================= */
static void start_victory(uint8_t e)
{
    uint8_t stars = 0;
    g.st = ST_VICTORY; g.ending = e;
    banner("*** YOU MADE IT THROUGH THE NIGHT ***");
    out(e == 3 ? ART_COUCH : ART_TROPHY);
    nl();
    if (e == 1) out("  ENDING 1: LEGENDARY GAME NIGHT\r\n  The group tears through board games, the pizza arrives hot and on budget,\r\n  and nobody is hurt.\r\n");
    if (e == 2) out("  ENDING 2: LEGENDARY NIGHT OUT\r\n  Theo drove safe, the pancake tower fell to teamwork, and everyone made it\r\n  home alive. The legends will talk about tonight for years.\r\n");
    if (e == 3) out("  ENDING 3: COUCH POTATO NIGHT\r\n  You did nothing. Everyone fell asleep on the couch, bored but safe.\r\n");
    out("\r\n  Host: "); out(CLASS_NAME[g.cls]); out("   Difficulty: "); out(DIFF_NAME[g.diff]);
    out("   Actions: "); out_num(g.steps); nl();
    if (e == 2) {
        if (HAS_FLAG(F_SKEE_WON)) stars++;
        if (HAS_FLAG(F_PARTY_IN)) stars++;
        if (HAS_FLAG(F_DESSERT)) stars++;
        if (HAS_FLAG(F_TRIVIA_WON)) stars++;
        out("  Bonus stars: "); out_num(stars); out(" of 4\r\n");
    }
    out("\r\n  [press any key for the main menu]");
}

static void start_gameover(uint8_t why)
{
    static const char *const TITLE[5] = { "THE CRASH", "THE DRINK", "THE ROOFTOP DARE", "THE KITCHEN FIRE", "THE WING DARE" };
    static const char *const TEXT[5] = {
        "Jake took a corner at 70 and the car met a tree. Nobody is making it home.",
        "The mystery drink was exactly as bad as it looked. The night ends in an ambulance.",
        "The pool was a lot farther down than it looked. The dare was not worth it.",
        "The kitchen is in flames. The fire department arrives too late.",
        "One bite and it is all over. Ghost peppers are not a joke.",
    };
    g.st = ST_GAMEOVER; g.over = why;
    banner("GAME OVER");
    out("  "); out(TITLE[why]); out("\r\n");
    out(ART_TOMB); nl();
    out("  "); out(TEXT[why]); out("\r\n\r\n  Remember: any death ends the night. Pick the safe option.\r\n\r\n");
    out("  [R] Retry from your last checkpoint    [M] Main menu\r\n  > ");
}

/* =========================================================================
 * 11. Key dispatch: runs the handler for the current state
 * ========================================================================= */

/** "Press any key" finished: carry out the stored follow-up. */
static void do_after(void)
{
    switch (g.after) {
    case AF_PUZZLE:  start_puzzle(g.after_arg); break;
    case AF_RISK:    start_risk(g.after_arg);   break;
    case AF_VICTORY: start_victory(g.after_arg); break;
    case AF_ENTER:   enter_room(g.after_arg);   break;
    default:         goto_explore();            break;
    }
}

/** The player pressed a number on the room screen. */
static void room_key(uint8_t k)
{
    uint8_t n, idx; const Action *a;
    if (k == 'm' || k == 'M') { draw_map(); return; }
    if (k == 'i' || k == 'I') { draw_inventory(); return; }
    if (k < '1' || k > '9') return;
    n = (uint8_t)(k - '1');
    if (n >= g.vis_n) return;
    idx = g.vis[n];
    a = &ROOM_ACTIONS[g.room][idx];
    g.steps++;
    if (g.room == R_PARTY && g.party_clock > 0u) g.party_clock--;   /* time passes at the party */

    switch (a->type) {
    case A_GO: {
        const char *why = door_block(g.room, a->arg);
        if (why) { g.msg = why; if (g.room == R_PARTY) g.party_clock++; draw_room(); return; }
        if (a->arg == R_PARTY && !HAS_FLAG(F_PARTY_IN)) { start_puzzle(P_CODE); return; }
        enter_room(a->arg);
        break; }
    case A_EXAM: examine(a->arg); break;
    case A_TALK: talk(a->arg); break;
    case A_PUZ:  start_puzzle(a->arg); break;
    case A_RISK: start_risk(a->arg); break;
    default: /* A_ITEM */
        if (a->arg == I_DICE)  { SET_FLAG(F_DICE_TAKEN);  g.has[I_DICE] = 1; g.msg = "Dice Set picked up."; }
        if (a->arg == I_JAR)   { SET_FLAG(F_JAR_TAKEN);   g.has[I_JAR] = FOOD_BUDGET; g.msg = "Food Budget picked up ($20)."; }
        if (a->arg == I_TOKEN) { SET_FLAG(F_TOKEN_TAKEN); g.has[I_TOKEN]++; g.msg = "Game Token picked up."; }
        found_screen(a->arg, AF_EXPLORE);
        break;
    }
}

void Game_Init(game_out_fn out_function)
{
    out_fn = out_function;
    memset(&g, 0, sizeof g);
    g.rng = 0x2545F491u;                   /* any non-zero value; re-seeded from key timing */
}

void Game_Start(void)
{
    out("\x1b[8;40;100t");                /* ask the terminal for a 100x40 window */
    draw_menu();
}

uint8_t Game_Key(uint8_t key, uint32_t ticks)
{
    /* Mix the key timing into the random seed: humans are never exactly regular. */
    g.rng ^= ticks * 2654435761u;
    if (g.rng == 0u) g.rng = 0x2545F491u;

    /* A "[press any key]" prompt is showing: any key carries on. */
    if (g.waiting) { g.waiting = 0; do_after(); return 0; }

    switch (g.st) {
    case ST_MENU:
        if (key == 'p' || key == 'P') draw_setup_class();
        else if (key == 'h' || key == 'H') draw_help();
        else if (key == 'x' || key == 'X') return 1;
        break;
    case ST_HELP:
        draw_menu();
        break;
    case ST_SETUP_CLASS:
        if (key >= '1' && key <= '3') { g.cls = (uint8_t)(key - '1'); draw_setup_diff(); }
        break;
    case ST_SETUP_DIFF:
        if (key == '1' || key == '2') { g.diff = (uint8_t)(key - '1'); new_game(); }
        break;
    case ST_EXPLORE:   room_key(key); break;
    case ST_INVENTORY: inventory_key(key); break;
    case ST_DIALOGUE:  mia_key(key); break;           /* only Mia's shop waits for a number */
    case ST_PUZZLE:
        switch (g.pz) {
        case P_TRIVIA: trivia_key(key); break;
        case P_FOOD:   food_key(key);   break;
        case P_SKEE:   skee_key(key);   break;
        default:       code_key(key);   break;
        }
        break;
    case ST_RISK:      risk_key(key); break;
    case ST_VICTORY:   draw_menu(); break;
    case ST_GAMEOVER:
        if (key == 'r' || key == 'R') {
            uint32_t keep = g.rng;                       /* new luck on the retry */
            g = saved; g.rng = keep;
            g.msg = "Back at your last checkpoint.";
            draw_room();
        } else if (key == 'm' || key == 'M') {
            uint32_t keep = g.rng;
            memset(&g, 0, sizeof g); g.rng = keep;
            draw_menu();
        }
        break;
    default: break;                                      /* ST_EXAMINE only ever waits */
    }
    return 0;
}
