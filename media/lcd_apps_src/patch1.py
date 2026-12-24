
s=open('screens.py').read()
R = [
('''    if sub:
        c.text((56 + tw + 26, 48), sub, font("mono", 24), GREY, anchor="lm")''','''    pass'''),
('font("bold", 48), WHITE, anchor="lm")\n    tw', 'font("bold", 54), WHITE, anchor="lm")\n    tw'),
('c.text((hx, 586), lab, font("mono", 18), GREY, anchor="mm")','c.text((hx, 588), lab, font("mono", 22), GREY, anchor="mm")'),
('''        c.text((x + 16, base + 20), str(i + 1) if i else "IN", font("mono", 16), DIM, anchor="mm")\n''',''),
('c.text((848, 450), "ECHO DECAY", font("mono", 24), GREY, anchor="lm")','c.text((848, 450), "ECHO DECAY", font("mono", 30), GREY, anchor="lm")'),
('c.text((1228, 450), "FDBK 45%", font("mono", 24), ORANGE, anchor="rm")','c.text((1228, 450), "FDBK 45%", font("mono", 30), ORANGE, anchor="rm")'),
('c.text((1038, 150), "TAP TEMPO", font("mono", 26), GREY, anchor="mm")','c.text((1038, 150), "TAP TEMPO", font("mono", 32), GREY, anchor="mm")'),
('c.text((1038, 384), "1/4 NOTE  =  500 ms", font("mono", 22), GREY, anchor="mm")','c.text((1038, 384), "1/4 NOTE = 500 ms", font("mono", 28), GREY, anchor="mm")'),
('c.text((x, 670), lab, font("mono", 22), GREY, anchor="lm")','c.text((x, 670), lab, font("mono", 26), GREY, anchor="lm")'),
('c.text((230, 150), "SUPPLY", font("mono", 22), GREY, anchor="mm")','c.text((230, 150), "SUPPLY", font("mono", 28), GREY, anchor="mm")'),
('c.text((600, 150), "TAKE-UP", font("mono", 22), GREY, anchor="mm")','c.text((600, 150), "TAKE-UP", font("mono", 28), GREY, anchor="mm")'),
('c.text((cx, 782), "PHASE  SWIRL", font("mono", 24), GREY, anchor="mm")','c.text((cx, 782), "PHASE  SWIRL", font("mono", 30), GREY, anchor="mm")'),
('c.text((690, 146), "LFO  /  LIVE", font("mono", 24), GREY, anchor="lm")','c.text((690, 146), "LFO  /  LIVE", font("mono", 30), GREY, anchor="lm")'),
('c.text((1226, 146), "4.2 Hz", font("mono", 26), CYAN, anchor="rm")','c.text((1226, 146), "4.2 Hz", font("mono", 32), CYAN, anchor="rm")'),
('''    c.text((690, 556), "MODE", font("mono", 24), GREY, anchor="lm")\n''',''),
('''    c.text((1000, 772), "LAMP DRIVE", font("mono", 22), GREY, anchor="lm")\n''',''),
('c.text((690, 724), "PHOTOCELLS", font("mono", 22), GREY, anchor="lm")','c.text((690, 724), "PHOTOCELLS", font("mono", 28), GREY, anchor="lm")'),
('c.text((54, 146), "OUTPUT  SCOPE", font("mono", 24), GREY, anchor="lm")','c.text((54, 146), "OUTPUT  SCOPE", font("mono", 30), GREY, anchor="lm")'),
('c.text((764, 146), "CLIPPED", font("mono", 24), ORANGE, anchor="rm")','c.text((764, 146), "CLIPPED", font("mono", 30), ORANGE, anchor="rm")'),
('c.text((838, 146), "DIODE CLIP", font("mono", 24), GREY, anchor="lm")','c.text((838, 146), "DIODE CLIP", font("mono", 30), GREY, anchor="lm")'),
('''    c.text((tx, 606), "12AX-STYLE", font("mono", 16), DIM, anchor="mm")\n''',''),
('''    c.text(((px0 + px1) / 2, 590), "ASYMMETRIC", font("mono", 18), DIM, anchor="mm")\n''',''),
('font("mono", 22), GREY, anchor="lm")\n        c.rrect((x, 734','font("mono", 28), GREY, anchor="lm")\n        c.rrect((x, 734'),
('c.text((x + 220, 704), f"{int(v*100)}%", font("mono", 22), WHITE, anchor="rm")','c.text((x + 220, 704), f"{int(v*100)}%", font("mono", 28), WHITE, anchor="rm")'),
('''        c.text((x + 18, y + 18), code, font("mono", 20), (80, 40, 16) if sel else DIM, anchor="la")\n''',''),
('c.text((1230, y + 42), "CHROMATIC  /  REF 440 Hz", font("mono", 24), GREY, anchor="rm")','c.text((1230, y + 42), "REF 440 Hz", font("mono", 30), GREY, anchor="rm")'),
('"A / TAP: PREV", font("mono", 26)','"A / TAP: PREV", font("mono", 32)'),
('"BYPASS: LOAD APP", font("mono", 26)','"BYPASS: LOAD APP", font("mono", 32)'),
('"B / HOLD: NEXT", font("mono", 26)','"B / HOLD: NEXT", font("mono", 32)'),
('''    c.text((cx, 760), "110.0 Hz", font("mono", 48), GREY, anchor="mm")''','''    c.text((cx - 120, 762), "110.0 Hz", font("mono", 50), GREY, anchor="mm")
    c.text((cx + 130, 762), "+0.0¢", font("bold", 56), GREEN, anchor="mm", glow=True)'''),
('font("mono", 24), (200, 70, 80)','font("mono", 30), (200, 70, 80)'),
('font("mono", 24), (70, 130, 230)','font("mono", 30), (70, 130, 230)'),
]
for a,b in R:
    if a not in s: print("MISSING:", repr(a[:70]))
    s=s.replace(a,b)
open('screens.py','w').write(s)

c=open('composite.py').read()
R2 = [
('''hero = Image.open(MEDIA + "esp_pedal_hero_render.png").convert("RGB")
HW, HH = hero.size''','''UP = 2
_hero0 = Image.open(MEDIA + "esp_pedal_hero_render.png").convert("RGB")
hero = _hero0.resize((_hero0.size[0] * UP, _hero0.size[1] * UP), Image.LANCZOS)
HW, HH = hero.size'''),
('''QUAD = [(361.7, 172.4), (911.4, 119.2), (932.6, 262.5), (387.5, 326.1)]''','''QUAD = [(x * UP, y * UP) for x, y in [(361.7, 172.4), (911.4, 119.2), (932.6, 262.5), (387.5, 326.1)]]'''),
('LEDS = [(411.1','LEDS = [(x * UP, y * UP) for x, y in [(411.1'),
('(936.2, 305.2)]','(936.2, 305.2)]]'),
('region = d < 24','region = d < 24 * UP'),
('core = (d < 6.5)','core = (d < 6.5 * UP)'),
]
for a,b in R2:
    if a not in c: print("MISSING C:", repr(a[:70]))
    c=c.replace(a,b)
open('composite.py','w').write(c)
