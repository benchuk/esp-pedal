from PIL import Image, ImageDraw, ImageFont
F = "/usr/share/fonts/truetype/sand-box/google/"
fb = ImageFont.truetype(F + "Chakra Petch/ChakraPetch-Bold.ttf", 46)
fm = ImageFont.truetype(F + "IBM Plex Mono/IBMPlexMono-Medium.ttf", 26)
fs = ImageFont.truetype(F + "IBM Plex Mono/IBMPlexMono-Bold.ttf", 30)
ft = ImageFont.truetype(F + "Chakra Petch/ChakraPetch-Bold.ttf", 70)
panels = [
    ("lcd_app_tape_echo.png", "01", "TAPE ECHO", "Reel-to-reel delay  /  tap tempo"),
    ("lcd_app_optical_vibe.png", "02", "OPTICAL VIBE", "Photocell modulation  /  chorus - vibrato"),
    ("lcd_app_octave_fuzz.png", "03", "OCTAVE FUZZ", "Clipped scope  /  octave up"),
    ("lcd_app_launcher.png", "04", "APP LAUNCHER", "ESP-PEDAL OS  /  6 starter apps"),
    ("lcd_app_tuner.png", "05", "CHROMATIC TUNER", "Strobe arc  /  LED tuner"),
]
PW, PH = 1152, 864
M, GAP, CAP, TOP = 40, 36, 110, 170
Wc = M * 2 + PW * 3 + GAP * 2
Hc = TOP + (PH + CAP) * 2 + GAP + M
sheet = Image.new("RGB", (Wc, Hc), (214, 212, 207))
d = ImageDraw.Draw(sheet)
d.text((M, 52), "ESP-PEDAL", font=ft, fill=(28, 28, 30), anchor="lm")
tw = d.textlength("ESP-PEDAL", font=ft)
d.rectangle((M + tw + 30, 34, M + tw + 42, 72), fill=(255, 102, 26))
d.text((M + tw + 64, 56), "LCD APP UI CONCEPTS  /  2.8in TOUCHSCREEN", font=fs, fill=(70, 70, 72), anchor="lm")
d.text((Wc - M, 56), "OPEN-SOURCE ESP32-S3 MULTI-EFFECT", font=fm, fill=(90, 90, 92), anchor="rm")
d.rectangle((M, 112, Wc - M, 116), fill=(28, 28, 30))
for i, (fn, num, title, sub) in enumerate(panels):
    row = 0 if i < 3 else 1
    if row == 0:
        x = M + i * (PW + GAP)
    else:
        x = (Wc - (PW * 2 + GAP)) // 2 + (i - 3) * (PW + GAP)
    y = TOP + row * (PH + CAP + GAP)
    im = Image.open(fn).convert("RGB").resize((PW, PH), Image.LANCZOS)
    sheet.paste(im, (x, y))
    d.rectangle((x, y, x + PW - 1, y + PH - 1), outline=(150, 148, 144), width=2)
    cy = y + PH + 22
    d.rectangle((x + 4, cy + 4, x + 62, cy + 58), fill=(255, 102, 26))
    d.text((x + 33, cy + 31), num, font=fb, fill=(20, 18, 16), anchor="mm")
    d.text((x + 82, cy + 6), title, font=fb, fill=(24, 24, 26), anchor="la")
    d.text((x + 84, cy + 62), sub, font=fm, fill=(80, 80, 82), anchor="la")
sheet.save("esp_pedal_lcd_apps_showcase.png")
print(sheet.size)
