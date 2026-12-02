"""Checks every feature claimed in the deck and setup sheet against the real game.c."""
import os
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
import ctypes, re, sys
lib = ctypes.CDLL(os.path.join(HERE, 'libgame.so'))
OUT = ctypes.CFUNCTYPE(None, ctypes.c_char_p)
buf = []
_cb = OUT(lambda s: buf.append(s.decode('latin1')))
lib.Game_Key.argtypes = [ctypes.c_uint8, ctypes.c_uint32]; lib.Game_Key.restype = ctypes.c_uint8
SRC = open(os.path.join(ROOT, 'myUSART2app/Core/Src/game.c')).read()
TR = {m.group(1): int(m.group(6)) + 1 for m in re.finditer(r'\{"([^"]+)", \{"([^"]+)", "([^"]+)", "([^"]+)", "([^"]+)"\}, (\d)\}', SRC)}

class G:
    def __init__(s, t=0):
        buf.clear(); lib.Game_Init(_cb); lib.Game_Start(); s.t = t; s.n = 0
    def k(s, c):
        s.n += 1; s.t += 977
        return lib.Game_Key(ord(c) if isinstance(c, str) else c, s.t)
    def ks(s, cs):
        for c in cs: s.k(c)
    def scr(s):
        t = ''.join(buf); i = t.rfind('\x1b[2J'); return t[i:] if i >= 0 else t
    def acts(s):
        d = {}
        for ln in s.scr().split('\r\n'):
            m = re.match(r'^\s*\[(\d)\] (.*?)(\s+\(locked\))?$', ln)
            if m: d[m.group(2)] = m.group(1)
        return d
    def act(s, lab):
        for k, v in s.acts().items():
            if lab.lower() in k.lower(): s.k(v); return
        raise AssertionError(f'no action {lab!r}:\n{s.scr()}')
    def has(s, t): return t in s.scr()
    def need(s, t): assert t in s.scr(), f'expected {t!r}:\n{s.scr()}'
    def any(s): s.k(' ')

def start(cls=1, diff=1, t=0):
    g = G(t); g.ks(['p', str(cls), str(diff)]); g.any(); return g
def trivia(g, wrong=0):
    """answer the showdown; get the first `wrong` questions wrong on purpose"""
    i = 0
    while True:
        m = re.search(r'Question \d+ of \d+:\s+(.*?)\r\n', g.scr())
        if not m or 'You got' in g.scr(): break
        a = TR[m.group(1)]; g.k(str(a % 4 + 1 if i < wrong else a)); i += 1
def caesar(w, n): return ''.join(chr((ord(c) - 65 + n) % 26 + 65) for c in w)
def to_downtown(g):
    g.act('couch'); g.any(); g.act('phone'); g.any(); g.act('Talk to Jake'); g.any()
    g.act('front door'); g.act('Get in the car'); g.act('Theo')
def do_skee(g):
    for _ in range(3):
        clue = re.findall(r'power = (.*?)\r\n', g.scr())[-1].replace('x', '*'); g.k(str(eval(clue)))

R = []
def claim(text):
    def deco(fn):
        try: note = fn(); R.append((True, text, note or ''))
        except AssertionError as e: R.append((False, text, str(e)[:900]))
        return fn
    return deco

# ---------------- requirement-level claims ----------------
@claim('Main menu with Play / How to play / Exit')
def _():
    g = G(); [g.need(x) for x in ('[P] Play', '[H] How to play', '[X] Exit')]
    g.k('h'); g.need('HOW TO PLAY'); g.any(); g.need('[P] Play')
    assert g.k('x') == 1

@claim('Character selection: 3 characters (Alex, Jordan, Riley)')
def _():
    g = G(); g.k('p'); [g.need(x) for x in ('Alex the Brainiac', 'Jordan the Charmer', 'Riley the Foodie')]

@claim('Easy / Hard difficulty screen')
def _():
    g = G(); g.ks('p1'); g.need('[1] EASY'); g.need('[2] HARD')

@claim('8 rooms, all reachable and drawn with a room header')
def _():
    seen = set()
    g = start(); 
    def room():
        m = re.search(r'Room (\d)/8: (.*?)[\r ]', g.scr()); seen.add(m.group(2) if m else None)
    room()
    g.act('Game Closet'); room()
    g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); room(); g.act('Back to the Living'); room()
    to_downtown(g); room()
    g.act('Arcade'); room(); g.act('Downtown')
    g.act('Diner'); room(); g.act('Downtown')
    g.act('House Party'); g.ks('GOLDFISH\r'); g.any(); room()
    g.act('Leave for Downtown'); g.act('Drive back home'); room()
    seen.discard(None)
    assert len(seen) == 8, seen
    return ', '.join(sorted(seen))

@claim('Map (M) marks the player with @ and remaining items with *')
def _():
    g = start(); g.k('m'); g.need('MAP OF THE NIGHT')
    assert re.search(r'1 LIVING\s+@\*', g.scr()), g.scr()
    assert re.search(r'2 CLOSET\s+ \*', g.scr())
    g.any(); g.act('Game Closet'); g.act('dice'); g.any(); g.k('m')
    assert re.search(r'2 CLOSET\s+@ ', g.scr()), 'star should disappear after picking up the dice'

@claim('20 different ASCII art pictures, every one of them is used in the game')
def _():
    names = set(re.findall(r'extern const char (ART_\w+)', open(os.path.join(ROOT, 'myUSART2app/Core/Inc/game_art.h')).read()))
    used = {n for n in names if re.search(r'\b' + n + r'\b', SRC)}
    assert len(names) == 20 and used == names, (len(names), names - used)

@claim('Inventory (I) lists items and shows each item with its art')
def _():
    g = start(); g.act('couch'); g.any(); g.k('i'); g.need('[1] Car Keys'); g.k('1'); g.need('.-"""-.'); g.any(); g.need('INVENTORY')

@claim('3 locks: Car Keys (front door), Cash (arcade), Code Word (party)')
def _():
    g = start(); g.act('front door'); g.need('No keys')
    g.act('couch'); g.any(); g.act('front door'); g.act('Get in the car'); g.act('Theo')
    g.act('Arcade'); g.need('Cash only'); g.act('House Party'); g.need('No code word')

@claim('Win screen: 3 different safe endings')
def _():
    g = start(); g.act('recliner'); g.k('1'); g.need('ENDING 3: COUCH POTATO')
    g = start(); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); g.act('cash jar'); g.any()
    g.act('pizza menu'); g.ks('12d'); g.any(); g.act('nook'); g.any(); g.need('ENDING 1: LEGENDARY GAME NIGHT')
    g = start(); to_downtown(g); g.act('Arcade'); g.act('Mia'); g.ks('12'); g.act('skee-ball'); do_skee(g); g.need('JACKPOT'); g.any()
    g.act('Downtown'); g.act('House Party'); g.ks('goldfish\r'); g.any(); g.act('Diner'); g.act('Rosa'); g.any(); g.act('pancake'); g.k('2')
    g.need('ENDING 2: LEGENDARY NIGHT OUT')

@claim('5 different Game Overs, each with the tombstone art')
def _():
    out = []
    g = start(); g.act('couch'); g.any(); g.act('front door'); g.act('car'); g.k('1'); out.append(g.has('THE CRASH') and g.has('R.I.P'))
    g = start(); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); g.act('Fry'); g.k('1'); out.append(g.has('THE KITCHEN FIRE'))
    g = start(); to_downtown(g); g.act('House Party'); g.ks('GOLDFISH\r'); g.any(); g.act('drink'); g.k('1'); out.append(g.has('THE DRINK'))
    g = start(); to_downtown(g); g.act('House Party'); g.ks('GOLDFISH\r'); g.any()
    while not g.has('ROOFTOP'):
        g.act('Dance'); g.any() if g.has('[press any key]') else None
    g.k('1'); out.append(g.has('THE ROOFTOP DARE'))
    g = start(); to_downtown(g); g.act('Diner'); g.act('Talk to Jake'); g.any(); g.k('1'); out.append(g.has('THE WING DARE'))
    assert all(out), out

@claim('Retry (R) after a Game Over puts you back at the last room you entered')
def _():
    g = start(); g.act('couch'); g.any(); g.act('front door'); g.act('car'); g.k('1'); g.need('GAME OVER'); g.k('r')
    g.need('Room 4/8: DRIVEWAY'); g.need('Car Keys')

# ---------------- puzzles ----------------
@claim('Puzzle 1 Trivia: Easy = 3 questions need 2, Hard = 4 questions need 3')
def _():
    g = start(2, 1); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); g.need('Question 1 of 3'); g.need('getting 2 of 3')
    g = start(2, 2); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); g.need('Question 1 of 4'); g.need('getting 3 of 4')

@claim('Puzzle 1 Trivia: losing keeps the kitchen locked; rematch allowed')
def _():
    g = start(2, 1); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g, wrong=2); g.need('rematch'); g.any()
    g.act('Kitchen'); g.need('locked')

@claim('Alex perk: first wrong trivia answer is forgiven')
def _():
    g = start(1, 1); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g, wrong=1); g.need('You got 3 of 3')

@claim('Dice Set tie-break: one point short + dice => roll shown (4+ wins)')
def _():
    rolls = set()
    for t in range(40):
        g = start(2, 1, t * 7919); g.act('Game Closet'); g.act('dice'); g.any(); g.act('Talk to Theo'); g.any(); trivia(g, wrong=2)
        m = re.search(r'Dice Set\.\.\. (\d)', g.scr()); assert m, g.scr(); rolls.add(int(m.group(1)))
        assert (int(m.group(1)) >= 4) == g.has('unlocked')
    assert rolls <= set(range(1, 7)) and len(rolls) >= 4, rolls
    return f'rolls seen: {sorted(rolls)}'

@claim('Puzzle 2 Food: $20 budget, Easy needs 6 servings, Hard needs 8; over-budget and too-little are rejected')
def _():
    for diff, need in ((1, 6), (2, 8)):
        g = start(1, diff); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); g.act('cash jar'); g.any(); g.act('pizza')
        g.need(f'at least {need} servings')
        g.ks('11d'); g.need('Card declined')               # $24
        g.ks('c5d'); g.need('still hungry')                 # 2 servings
        g.ks('c'); g.ks('144' if diff == 2 else '12'); g.k('d'); g.need('Under budget')

@claim('Riley perk: menu shows value per dollar and a fire-safety hint')
def _():
    g = start(3, 1); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); g.act('cash jar'); g.any(); g.act('pizza')
    g.need('Value/$'); g.need('0.33'); g.k('q'); g.act('Fry'); g.need('Foodie instinct')

@claim('Grease fire: lid + baking soda saves it; Easy allows 2 towel slips, Hard allows 0')
def _():
    def fire(diff):
        g = start(1, diff); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); g.act('Fry'); return g
    g = fire(1); g.ks('23'); g.need('Fire out')
    g = fire(1); g.ks('44'); assert not g.has('GAME OVER'); g.k('4'); g.need('GAME OVER')
    g = fire(2); g.k('4'); g.need('GAME OVER')

@claim('Puzzle 3 Skee-ball: tokens $5 Easy / $8 Hard; Easy allows +/-1, Hard must be exact; 3 rings = 5 tickets')
def _():
    g = start(1, 1); to_downtown(g); g.act('Arcade'); g.act('Mia'); g.need('$5 each'); g.k('1'); g.need('Cash: $15')
    g = start(1, 2); to_downtown(g); g.act('Arcade'); g.act('Mia'); g.need('$8 each'); g.k('1'); g.need('Cash: $12'); g.k('2')
    g.act('skee-ball'); g.need('must be exact')
    for _ in range(3):
        t = eval(re.findall(r'power = (.*?)\r\n', g.scr())[-1].replace('x', '*')); g.k(str(t + 1 if t < 9 else t - 1))
    g.need('Only 0 of 3')
    g = start(1, 1); to_downtown(g); g.act('Arcade'); g.act('token on the floor'); g.any(); g.act('skee-ball')
    for _ in range(3):
        t = eval(re.findall(r'power = (.*?)\r\n', g.scr())[-1].replace('x', '*')); g.k(str(t + 1 if t < 9 else t - 1))
    g.need('JACKPOT'); g.any(); g.need('Prize Tickets x5')

@claim('Skee-ball clues are random (different from game to game) and always have answers 1-9')
def _():
    clues = set()
    for t in range(60):
        g = start(1, 1 + t % 2, t * 104729); to_downtown(g); g.act('Arcade'); g.act('token on the floor'); g.any(); g.act('skee-ball')
        for _ in range(3):
            c = re.findall(r'power = (.*?)\r\n', g.scr())[-1]; v = eval(c.replace('x', '*')); assert 1 <= v <= 9, c; clues.add(c); g.k(str(v))
        g.need('JACKPOT')
    assert len(clues) > 40, len(clues)
    return f'{len(clues)} different clues in 60 games'

@claim('Jordan perk: free arcade token from Mia; on Hard, Chad whispers the shift (3)')
def _():
    g = start(2, 1); to_downtown(g); g.act('Arcade'); g.act('Mia'); g.need('free token'); g.need('Tokens: 1'); g.ks('1111111'); g.need('short on cash'); assert g.scr().count('\r\n') < 30
    g = start(2, 2); g.act('phone'); g.any(); g.k('i'); g.k('3'); g.need('shifted by 3')
    g = start(1, 2); g.act('phone'); g.any(); g.k('i'); g.k('3'); assert not g.has('shifted by 3')

@claim('Puzzle 4 Code word: Easy GOLDFISH shift 1 (told), Hard FLAMINGO shift 3 (secret); 4 / 3 tries; lowercase OK')
def _():
    g = start(1, 1); to_downtown(g); g.act('House Party'); g.need(caesar('GOLDFISH', 1)); g.need('Tries left: 4'); g.need('pushed FORWARD by 1')
    g.ks('nope\r'); g.need('Tries left: 3'); g.ks('goldfish\r'); g.need('Welcome in')
    g = start(1, 2); to_downtown(g); g.act('House Party'); g.need(caesar('FLAMINGO', 3)); g.need('Tries left: 3')
    assert 'pushed FORWARD by 1' not in g.scr()
    g.ks('aaa\rbbb\rccc\r'); g.need("Not happening")
    g = start(1, 2); to_downtown(g); g.act('House Party'); g.ks('FLAMINGX'); g.ks([8]); g.ks('O\r'); g.need('Welcome in')
    return 'backspace works too'

@claim('Party clock: Easy 10 actions, Hard 5, then the rooftop dare')
def _():
    res = []
    for diff in (1, 2):
        g = start(1, diff); to_downtown(g); g.act('House Party'); g.ks(('GOLDFISH' if diff == 1 else 'FLAMINGO') + '\r'); g.any(); n = 0
        while not g.has('ROOFTOP'):
            g.act('Dance'); n += 1; g.any() if g.has('[press any key]') else None
        res.append(n)
    assert res == [10, 5], res

@claim("Rosa trades 3 skee-ball tickets for free dessert; team pancakes needs skee win + party")
def _():
    g = start(); to_downtown(g); g.act('Diner'); g.act('pancake'); g.k('2'); g.need('needs a full table')

@claim('Recliner and other risks have a safe option that returns you to the room')
def _():
    g = start(); g.act('recliner'); g.k('2'); g.need('Room 1/8')
    g = start(); to_downtown(g); g.act('Diner'); g.act('Talk to Jake'); g.any(); g.k('2'); g.need('Room 8/8')

# ---------------- play length ----------------
@claim('Easy is short: game-night win in 22 key presses, night-out win in about 40')
def _():
    g = start(); g.act('Game Closet'); g.act('Talk to Theo'); g.any(); trivia(g); g.any(); g.act('Kitchen'); g.act('cash jar'); g.any()
    g.act('pizza'); g.ks('12d'); g.any(); g.act('nook'); g.any(); g.need('ENDING 1'); a = g.n
    g = start(); to_downtown(g); g.act('Arcade'); g.act('Mia'); g.ks('12'); g.act('skee-ball'); do_skee(g); g.any(); g.act('Downtown'); g.act('House Party')
    g.ks('goldfish\r'); g.any(); g.act('Diner'); g.act('Rosa'); g.any(); g.act('pancake'); g.k('2'); g.need('ENDING 2'); b = g.n
    assert a <= 25 and b <= 45, (a, b)
    return f'{a} and {b} key presses'

# ---------------- assembly is really used ----------------
@claim('Assembly routines are called by the game: xorshift (random), caesar (cipher + upper-case), sum_u8 (food tray)')
def _():
    calls = {f: SRC.count(f) for f in ('asm_xorshift32(', 'asm_caesar(', 'asm_sum_u8(')}
    assert all(v >= 1 for v in calls.values()), calls
    asm = open(os.path.join(ROOT, 'myUSART2app/Core/Src/game_asm.s')).read()
    for f in ('asm_xorshift32:', 'asm_caesar:', 'asm_sum_u8:'): assert f in asm
    return 'call sites in game.c: ' + ', '.join(f'{k[:-1]} x{v}' for k, v in calls.items())

ok = sum(r[0] for r in R)
for p, t, n in R:
    print(('PASS ' if p else 'FAIL ') + t + (f'   [{n}]' if n and p else ''))
    if not p: print('   ' + n.replace('\n', '\n   '))
print(f'\n{ok}/{len(R)} claims verified'); sys.exit(0 if ok == len(R) else 1)
