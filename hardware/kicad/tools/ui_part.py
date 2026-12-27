# ======================= 05_ui =======================
W = new_sheet('05_ui_controls_leds', 'esp-pedal — 05 UI: 3.49in panoramic QSPI touch LCD, 3x EC11 encoders, TCA9555 expander, 3 footswitches, SW_LED_MODE, 24x WS2812B-2020', 6)
W.text('05  UI  —  3.49in IPS 640x172 AXS15231B QSPI touch LCD, 3x EC11 encoders + TCA9555 I2C expander, 3 footswitches, SW_LED_MODE, 24x WS2812B-2020', 20, 18, 2.8, True)

# 3.49" panoramic bar display header: 14-pin QSPI + I2C capacitive touch
W.text('J7 3.49in IPS 640x172 AXS15231B QSPI + I2C touch (off-board module / FPC breakout)', 20, 30, 1.8, True)
lcd = {
    '1':'3V3_D', '2':'GND', '3':'LCD_CS', '4':'LCD_RST', '5':'LCD_SCLK',
    '6':'LCD_D0', '7':'LCD_D1', '8':'LCD_D2', '9':'LCD_D3', '10':'LCD_LED_K',
    '11':'I2C_SDA', '12':'I2C_SCL', '13':'TOUCH_INT', '14':'3V3_D'
}
W.place(L['J14'], 'J7', 'LCD/Touch 3.49in QSPI (1x14F)', 40, 65, lcd, footprint='Connector_PinSocket_2.54mm:PinSocket_1x14_P2.54mm_Vertical', lcsc='C2905420', ref_at=(34, 42, 0), val_at=(34, 90, 0), populate='Yes (THT)')
W.text('Backlight low-side PWM switch (GPIO21)', 70, 30, 1.8, True)
R(W, 'R70', '100R', 75, 45, 'LCD_BL', 'BL_G', LCSC['100R'])
W.place(L['NMOS'], 'Q27', 'AO3400A', 90, 52, {'1':'BL_G', '3':'LCD_LED_K', '2':'GND'}, footprint=FP['SOT23'], lcsc='C20917', ref_at=(95, 48, 0), val_at=(95, 51, 0))
R(W, 'R71', '100k', 75, 60, 'BL_G', 'GND', LCSC['100k'])

# 3x EC11E endless rotary encoders with push-button (A/B -> ESP32-S3 PCNT, SW -> U13 TCA9555)
W.text('3x EC11E endless rotary encoders w/ push switch (A/B -> ESP32-S3 PCNT, SW -> U13 TCA9555; 10k pull-up + 1k series + 10n debounce)', 115, 30, 1.8, True)
for i in range(3):
    idx = i + 1
    x = 125 + i * 52
    na, nb, nsw = f'ENC{idx}_A', f'ENC{idx}_B', f'ENC{idx}_SW'
    na_s, nb_s, nsw_s = f'ENC{idx}_A_SW', f'ENC{idx}_B_SW', f'ENC{idx}_SW_IN'
    W.place(
        L['ENC'], f'ENC{idx}', 'EC11E153440D', x, 54,
        {'A': na_s, 'B': nb_s, 'C': 'GND', 'S1': nsw_s, 'S2': 'GND', 'MP': 'GND'},
        footprint='Rotary_Encoder:RotaryEncoder_Alps_EC11E-Switch_Vertical_H20mm',
        ref_at=(x+6, 44, 0), val_at=(x+6, 65, 0),
        populate='Yes (THT)', lcsc='C370992'
    )
    # 10k pull-ups at contacts, 1k series current-limit resistors, 10nF debounce caps at MCU/U13
    R(W, f'R{83 + i*3}', '10k', x+16, 42, '3V3_D', na_s,  LCSC['10k'])
    R(W, f'R{84 + i*3}', '10k', x+26, 42, '3V3_D', nb_s,  LCSC['10k'])
    R(W, f'R{85 + i*3}', '10k', x+36, 42, '3V3_D', nsw_s, LCSC['10k'])
    R(W, f'R{93 + i*3}', '1k',  x+16, 54, na_s,  na,  LCSC['1k'])
    R(W, f'R{94 + i*3}', '1k',  x+26, 54, nb_s,  nb,  LCSC['1k'])
    R(W, f'R{95 + i*3}', '1k',  x+36, 54, nsw_s, nsw, LCSC['1k'])
    C(W, f'C{51 + i}',   '10n', x+16, 68, na,  'GND', LCSC['10n'])
    C(W, f'C{73 + i}',   '10n', x+26, 68, nb,  'GND', LCSC['10n'])
    C(W, f'C{76 + i}',   '10n', x+36, 68, nsw, 'GND', LCSC['10n'])

# U13: TCA9555PWR 16-bit I2C GPIO expander (addr 0x20, ~INT -> GPIO48 EXP_INT)
W.text('U13 TCA9555PWR 16-bit I2C GPIO expander (addr 0x20) for footswitches, SW_LED_MODE, and ENC1..3 push switches', 290, 30, 1.8, True)
exp_nets = {
    '1': 'EXP_INT', '2': 'GND', '3': 'GND', '21': 'GND',
    '4': 'FS_BYPASS', '5': 'FS_LEFT', '6': 'FS_RIGHT', '7': 'BTN_LED_MODE',
    '8': 'ENC1_SW', '9': 'ENC2_SW', '10': 'ENC3_SW', '11': 'NC',
    '12': 'GND', '24': '3V3_D', '22': 'I2C_SCL', '23': 'I2C_SDA',
    '13': 'NC', '14': 'NC', '15': 'NC', '16': 'NC',
    '17': 'NC', '18': 'NC', '19': 'NC', '20': 'NC',
}
W.place(L['TCA9555'], 'U13', 'TCA9555PWR', 325, 68, exp_nets, footprint=FP['TSSOP24'], lcsc='C465732', ref_at=(318, 42, 0), val_at=(318, 94, 0))
C(W, 'C72', '100n', 355, 55, '3V3_D', 'GND', LCSC['100n'])
R(W, 'R82', '10k',  355, 72, '3V3_D', 'EXP_INT', LCSC['10k'])

# footswitches + LED mode button
W.text('Footswitches FS_BYPASS / FS_LEFT / FS_RIGHT and SW_LED_MODE (-> U13 TCA9555): 10k pull-up, 1k + 100n RC debounce, ESD', 20, 105, 1.8, True)
def button(jref, jval, swref, swval, net_conn, net_gpio, x, y, refs, esd, offboard=True):
    rj_pu, rj_s, cj, dj = refs
    if swref:
        W.place(L['SW'], swref, swval, x, y, {'1':net_conn, '2':'GND'}, footprint='Button_Switch_SMD:SW_SPST_TL3342', lcsc='C318884', ref_at=(x, y-6, 0), val_at=(x, y+6, 0))
    else:
        W.place(L['J2'], jref, jval, x, y, {'1':net_conn, '2':'GND'}, footprint='Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical', lcsc='C158012', ref_at=(x-5, y-7, 0), val_at=(x-5, y+8, 0), populate='Yes (THT)')
    R(W, rj_pu, '10k', x+15, y-6, '3V3_D', net_conn, LCSC['10k'])
    R(W, rj_s, '1k', x+25, y, net_conn, net_gpio, LCSC['1k'], rot=90)
    C(W, cj, '100n', x+35, y+6, net_gpio, 'GND', LCSC['100n'])
    W.place(L['DZ'], dj, 'PESD3V3S1BA', x+8, y+10, {'1':net_conn, '2':'GND'}, rot=90, footprint='Diode_SMD:D_SOD-323', lcsc='C7472904', ref_at=(x+11, y+8, 0), val_at=(x+11, y+12, 0))
button('J8', 'JST-XH 2P FS_BYPASS', None, None, 'FS_BYP_SW', 'FS_BYPASS', 30, 125, ('R72','R73','C54','D5'), None)
button('J9', 'JST-XH 2P FS_LEFT', None, None, 'FS_LEFT_SW', 'FS_LEFT', 80, 125, ('R74','R75','C55','D6'), None)
button('J10', 'JST-XH 2P FS_RIGHT', None, None, 'FS_RIGHT_SW', 'FS_RIGHT', 130, 125, ('R76','R77','C56','D7'), None)
button(None, None, 'SW3', 'SW_LED_MODE', 'BTN_LED_SW', 'BTN_LED_MODE', 180, 125, ('R78','R79','C57','D8'), None)

# 24x WS2812B-2020 slim RGB LED meter bar (84.0 mm span, 3.50 mm pitch)
W.text('24-segment RGB LED bar: SN74AHCT1G125 level shifter (3.3 V -> 5 V) + 24x WS2812B-2020 (2.0x2.0 mm) + 12x 100n + 22u bulk', 20, 158, 1.8, True)
W.place(L['AHCT'], 'U12', 'SN74AHCT1G125', 40, 185, {'2':'LED_DATA', '1':'GND', '4':'LED_DIN1', '5':'5V_LED', '3':'GND'}, footprint='Package_TO_SOT_SMD:SOT-23-5', lcsc='C7484', ref_at=(37, 170, 0), val_at=(37, 200, 0))
C(W, 'C58', '100n', 25, 185, '5V_LED', 'GND', LCSC['100n'])
C(W, 'C71', '22u/25V', 25, 202, '5V_LED', 'GND', LCSC['22u25'], FP['C0805'])
R(W, 'R80', '330R', 60, 185, 'LED_DIN1', 'LED_D1', LCSC['330R'], rot=90)
for i in range(24):
    row = i // 12
    col = i % 12
    x = 80 + col * 24
    y = 185 + row * 48
    din = f'LED_D{i+1}'
    dout = f'LED_D{i+2}' if i < 23 else 'NC'
    W.place(L['WS2020'], f'D{9+i}', 'WS2812B-2020', x, y, {'3':din, '1':dout, '4':'5V_LED', '2':'GND'}, footprint='LED_SMD:LED_WS2812B-2020_PLCC4_2.0x2.0mm', lcsc='C2976072', ref_at=(x, y-12, 0), val_at=(x, y+12, 0))
    if i % 2 == 0:
        C(W, f'C{59 + i//2}', '100n', x+10, y+18, '5V_LED', 'GND', LCSC['100n'])

# mounting holes
for i in range(4):
    W.place(L['MH'], f'H{i+1}', 'MountingHole_M3', 250 + i*15, 130, {}, footprint='MountingHole:MountingHole_3.2mm_M3', ref_at=(250+i*15, 125, 0), val_at=(250+i*15, 134, 0), populate='Mechanical')
