import os
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
import ctypes, re, sys
lib = ctypes.CDLL(os.path.join(HERE, 'libgame.so'))
OUT = ctypes.CFUNCTYPE(None, ctypes.c_char_p)
buf = []
def _out(s): buf.append(s.decode('latin1'))
_cb = OUT(_out)
lib.Game_Key.argtypes = [ctypes.c_uint8, ctypes.c_uint32]
lib.Game_Key.restype = ctypes.c_uint8

# ---- trivia table parsed from the C source ----
src = open(os.path.join(ROOT, 'myUSART2app/Core/Src/game.c')).read()
TR = {}
for m in re.finditer(r'\{"([^"]+)", \{"([^"]+)", "([^"]+)", "([^"]+)", "([^"]+)"\}, (\d)\}', src):
    TR[m.group(1)] = int(m.group(6)) + 1
assert len(TR) == 8, len(TR)

class G:
    def __init__(self, seed_ticks=0):
        global buf
        buf = []
        lib.Game_Init(_cb); lib.Game_Start()
        self.keys = 0; self.t = seed_ticks
    def key(self, ch):
        self.keys += 1; self.t += 137
        return lib.Game_Key(ord(ch) if isinstance(ch, str) else ch, self.t)
    def press(self, s):
        for c in s: self.key(c)
    def screen(self):
        txt = ''.join(buf)
        i = txt.rfind('\x1b[2J')
        return txt[i:] if i >= 0 else txt
    def actions(self):
        d = {}
        for ln in self.screen().split('\r\n'):
            m = re.match(r'^\s*\[(\d)\] (.*?)(\s+\(locked\))?$', ln)
            if m and not re.search(r'\[\d\].*\[\d\]', ln): d[m.group(2)] = int(m.group(1))
        return d
    def act(self, label):
        a = self.actions()
        for k, v in a.items():
            if label.lower() in k.lower():
                self.key(str(v)); return
        raise AssertionError(f"no action {label!r} in {a}\n{self.screen()}")
    def has(self, text): return text in self.screen()
    def need(self, text):
        assert text in self.screen(), f"expected {text!r} on screen:\n{self.screen()}"
    def any(self): self.key(' ')

def start(cls, diff, ticks=0):
    g = G(ticks)
    g.key('p'); g.key(str(cls)); g.key(str(diff)); g.need("TONIGHT'S PLAN"); g.any(); g.need('LIVING ROOM')
    return g

def answer_trivia(g):
    for _ in range(10):
        s = g.screen()
        m = re.search(r'Question \d+ of \d+:\s+(.*?)\r\n', s)
        if not m or 'You got' in s: break
        g.key(str(TR[m.group(1)]))
    g.need('You got')

def play_game_night(cls, diff, ticks=0):
    g = start(cls, diff, ticks)
    g.act('Game Closet')
    g.act('Talk to Theo'); g.any()          # dialogue -> trivia
    answer_trivia(g)
    if not g.has('unlocked'):               # rematch if needed (random luck on Hard)
        g.any(); g.act('Talk to Theo'); g.any(); answer_trivia(g)
    g.need('unlocked'); g.any()
    g.act('Kitchen'); g.need('KITCHEN')
    g.act('cash jar'); g.any()
    g.act('pizza menu')
    if diff == 1: g.press('1'); g.press('2')            # large + medium
    else:        g.press('1'); g.press('2')
    if diff == 2: g.press('4'); g.press('4')
    g.press('d')
    if g.has('still hungry') or g.has('Card declined'):
        raise AssertionError('food order rejected')
    g.need('Under budget'); g.any()
    g.act('game-night nook'); g.any()
    g.need('LEGENDARY GAME NIGHT')
    return g

def play_food(g, diff):
    # Easy: large+medium ($20, 7 serv). Hard: large + 2 fries ($20, 8 serv)
    g.act('pizza menu')
    g.press('1'); g.press('4' if diff == 2 else '2'); 
    if diff == 2: g.press('4')
    g.press('d')

def caesar(w, n): return ''.join(chr((ord(c)-65+n)%26+65) for c in w)

def play_night_out(cls, diff, ticks=0):
    g = start(cls, diff, ticks)
    g.act('Search the couch'); g.any()
    g.act('Check your phone'); g.any()
    g.act('Talk to Jake'); g.any()
    g.act('front door'); g.need('DRIVEWAY')
    g.act('Get in the car'); g.need('WHO DRIVES')
    g.act('Theo'); g.need('DOWNTOWN')
    # arcade
    g.act('Arcade'); g.need('ARCADE')
    g.act('Talk to Mia'); g.need('Tokens are')
    g.press('1'); g.press('2')               # buy a token, leave
    for _ in range(3):
        g.act('skee-ball')
        if g.has('needs a token'): break
        for r in range(3):
            clue = re.findall(r'power = (.*?)\r\n', g.screen())[-1].replace('x', '*')
            g.key(str(eval(clue)))
        if g.has('JACKPOT'): break
        g.any(); g.act('Talk to Mia'); g.press('1'); g.press('2')
    g.need('JACKPOT'); g.any()
    g.act('Downtown'); g.need('DOWNTOWN')
    # party: code word puzzle
    g.act('House Party'); g.need('THE BOUNCER')
    word = 'GOLDFISH' if diff == 1 else 'FLAMINGO'
    m = re.search(r'scrambled text says:\s+(\w+)', g.screen())
    shift = 1 if diff == 1 else 3
    assert m.group(1) == caesar(word, shift), (m.group(1), caesar(word, shift))
    g.press(caesar(m.group(1), -shift).lower() + '\r')
    g.need('Welcome in'); g.any(); g.need('HOUSE PARTY')
    g.act('Leave for the Diner'); g.need('DINER')
    g.act('Talk to Rosa'); g.need('free dessert'); g.any()
    g.act('pancake tower'); g.act_key = None
    g.press('2')
    g.need('LEGENDARY NIGHT OUT'); g.need('Bonus stars: 3 of 4')
    return g

results = []
def check(name, fn, *a):
    try:
        g = fn(*a); results.append((name, True, g.keys)); print(f'PASS {name}  ({g.keys} key presses)')
    except AssertionError as e:
        results.append((name, False, 0)); print(f'FAIL {name}\n{e}')
    except Exception as e:
        results.append((name, False, 0)); print(f'ERROR {name}: {type(e).__name__}: {e}')

# Easy game night: 1 = Easy; Hard = 2.  play_game_night(cls, diff) uses diff 1/2 as menu keys
def gn(cls, diff):
    g = start(cls, diff)
    g.act('Game Closet')
    for attempt in range(6):
        g.act('Talk to Theo'); g.any(); answer_trivia(g)
        if g.has('unlocked'): break
        g.any()
    g.need('unlocked'); g.any()
    g.act('Kitchen'); g.act('cash jar'); g.any()
    play_food(g, diff)
    g.need('Under budget'); g.any()
    g.act('game-night nook'); g.any()
    g.need('LEGENDARY GAME NIGHT'); g.any(); g.need('[P] Play')
    return g

for cls in (1, 2, 3):
    for diff in (1, 2):
        check(f'Game Night  cls{cls} {"Easy" if diff==1 else "Hard"}', gn, cls, diff)
for cls in (1, 2, 3):
    for diff in (1, 2):
        check(f'Night Out   cls{cls} {"Easy" if diff==1 else "Hard"}', play_night_out, cls, diff)

def couch():
    g = start(1, 1); g.act('recliner'); g.key('1'); g.need('COUCH POTATO'); g.any(); g.need('[P] Play'); return g
check('Couch Potato ending', couch)

def over(name, setup, text):
    def f():
        g = setup(); g.need('GAME OVER'); g.need(text); return g
    check('Game over: ' + name, f)

def crash():
    g = start(1, 1); g.act('couch'); g.any(); g.act('front door'); g.act('Get in the car'); g.key('1'); return g
over('crash', crash, 'THE CRASH')
def fire(diff, steps):
    def f():
        g = start(1, diff); g.act('Game Closet')
        for _ in range(6):
            g.act('Talk to Theo'); g.any(); answer_trivia(g)
            if g.has('unlocked'): break
            g.any()
        g.any(); g.act('Kitchen'); g.act('Fry'); g.need('GREASE FIRE'); g.press(steps); return g
    return f
over('fire (water)', fire(1, '1'), 'THE KITCHEN FIRE')
over('fire (towel x3 Easy)', fire(1, '444'), 'THE KITCHEN FIRE')
over('fire (towel x1 Hard)', fire(2, '4'), 'THE KITCHEN FIRE')
def fire_ok():
    g = fire(1, '23')()
    g.need('Fire out'); g.any(); g.need('KITCHEN'); return g
check('Fire survived (lid + soda)', fire_ok)

def to_party(cls=1, diff=1):
    g = start(cls, diff)
    g.act('couch'); g.any(); g.act('phone'); g.any(); g.act('Jake'); g.any()
    g.act('front door'); g.act('car'); g.act('Theo'); g.act('House Party'); g.need('BOUNCER')
    word = 'GOLDFISH' if diff == 1 else 'FLAMINGO'
    g.press(word + '\r'); g.any(); g.need('HOUSE PARTY'); return g
def drink():
    g = to_party(); g.act('drink table'); g.key('1'); return g
over('drink', drink, 'THE DRINK')
def roof():
    g = to_party()
    for _ in range(12):
        if g.has('ROOFTOP'): break
        g.act('Dance')
        if g.has('[press any key]'): g.any()
    g.need('ROOFTOP DARE'); g.key('1'); return g
over('rooftop (clock runs out)', roof, 'THE ROOFTOP DARE')
def wings():
    g = start(1, 1); g.act('couch'); g.any(); g.act('front door'); g.act('car'); g.act('Theo')
    g.act('Diner'); g.act('Talk to Jake'); g.any(); g.need('JAKE'); g.key('1'); return g
over('wings', wings, 'THE WING DARE')

def retry():
    g = crash(); g.need('GAME OVER'); g.key('r'); g.need('DRIVEWAY'); g.need('Back at your last checkpoint'); return g
check('Retry after crash -> checkpoint', retry)

def party_clock(diff):
    def f():
        g = to_party(1, diff); n = 0
        while not g.has('ROOFTOP'):
            g.act('Dance');  n += 1
            if g.has('[press any key]'): g.any()
            assert n < 30
        print(f'     party clock actions before the dare (diff {diff}): {n}')
        return g
    return f
check('Party clock Easy', party_clock(1)); check('Party clock Hard', party_clock(2))

def locked_doors():
    g = start(1, 1); g.act('front door'); g.need('No keys'); g.need('LIVING ROOM'); return g
check('Front door locked without keys', locked_doors)

def exit_ok():
    g = G(); r = g.key('x'); assert r == 1; return g
check('Exit returns 1', exit_ok)

def help_ok():
    g = G(); g.key('h'); g.need('HOW TO PLAY'); g.key(' '); g.need('[P] Play'); return g
check('Help screen', help_ok)

def map_ok():
    g = start(1, 1); g.key('m'); g.need('MAP OF THE NIGHT'); g.need('@'); g.need('*'); g.any(); g.need('LIVING ROOM'); return g
check('Map screen', map_ok)

def inv_ok():
    g = start(1, 1); g.act('couch'); g.any(); g.act('phone'); g.any(); g.key('i'); g.need('Car Keys'); g.need('Party Code Word')
    g.key('3'); g.need('HPMEGJTI'); g.any(); g.need('INVENTORY'); g.key('x'); g.need('LIVING ROOM'); return g
check('Inventory + scrambled word', inv_ok)

bad = [r for r in results if not r[1]]
print(f'\n{len(results)-len(bad)}/{len(results)} passed')
sys.exit(1 if bad else 0)
