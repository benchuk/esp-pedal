# ======================= 05_ui =======================
W = new_sheet('05_ui_controls_leds', 'esp-pedal — 05 UI: 3.49in panoramic QSPI touch LCD, 3 pots, 3 footswitches, LED-mode button, 24x WS2812B-2020', 6)
W.text('05  UI  —  3.49in IPS 640x172 AXS15231B QSPI touch LCD, 3 pots, 3 stompbox footswitches, SW_LED_MODE, 24x WS2812B-2020 LED bar', 20, 18, 3.0, True)

# 3.49" panoramic bar display header: 14-pin QSPI + I2C capacitive touch
W.text('J7 3.49in IPS 640x172 AXS15231B QSPI + I2C touch (off-board module / FPC breakout)', 20, 30, 1.8, True)
lcd = {
    '1':'3V3_D', '2':'GND', '3':'LCD_CS', '4':'LCD_RST', '5':'LCD_SCLK',
    '6':'LCD_D0', '7':'LCD_D1', '8':'LCD_D2', '9':'LCD_D3', '10':'LCD_LED_K',
    '11':'I2C_SDA', '12':'I2C_SCL', '13':'TOUCH_INT', '14':'3V3_D'
}
W.place(L['J14'], 'J7', 'LCD/Touch 3.49in QSPI', 40, 65, lcd, footprint='Connector_PinHeader_2.54mm:PinHeader_1x14_P2.54mm_Vertical', ref_at=(34, 42, 0), val_at=(34, 90, 0), populate='DNP (off-board module)')
W.text('Backlight low-side PWM switch (GPIO21)', 70, 30, 1.8, True)
R(W, 'R70', '100R', 75, 45, 'LCD_BL', 'BL_G', LCSC['100R'])
W.place(L['NMOS'], 'Q27', 'AO3400A', 90, 52, {'1':'BL_G', '3':'LCD_LED_K', '2':'GND'}, footprint=FP['SOT23'], lcsc='C20917', ref_at=(95, 48, 0), val_at=(95, 51, 0))
R(W, 'R71', '100k', 75, 60, 'BL_G', 'GND', LCSC['100k'])

# pots
W.text('3x 10k linear 9 mm PCB pots (RV09) -> ADC1', 120, 30, 1.8, True)
for i, (pot, net) in enumerate([('RV1','POT1'), ('RV2','POT2'), ('RV3','POT3')]):
    x = 130 + i*30
    W.place(L['POT'], pot, '10k lin 9mm', x, 50, {'1':'3V3_D', '3':'GND', '2':net}, footprint='Potentiometer_THT:Potentiometer_Alpha_RD901F-40-00D_Single_Vertical', ref_at=(x+5, 45, 0), val_at=(x+5, 56, 0), populate='Yes (THT, off-board/PCB)', lcsc='')
    C(W, f'C{51+i}', '100n', x+12, 58, net, 'GND', LCSC['100n'])

# footswitches + LED mode button
W.text('Footswitches FS_BYPASS / FS_LEFT / FS_RIGHT and SW_LED_MODE (GPIO48): 10k pull-up, 1k + 100n RC debounce, ESD', 20, 105, 1.8, True)
def button(jref, jval, swref, swval, net_conn, net_gpio, x, y, refs, esd, offboard=True):
    rj_pu, rj_s, cj, dj = refs
    if swref:
        W.place(L['SW'], swref, swval, x, y, {'1':net_conn, '2':'GND'}, footprint='Button_Switch_SMD:SW_SPST_TL3342', lcsc='C318884', ref_at=(x, y-6, 0), val_at=(x, y+6, 0))
    else:
        W.place(L['J2'], jref, jval, x, y, {'1':net_conn, '2':'GND'}, footprint='Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical', ref_at=(x-5, y-7, 0), val_at=(x-5, y+8, 0), populate='DNP (off-board)')
    R(W, rj_pu, '10k', x+15, y-6, '3V3_D', net_conn, LCSC['10k'])
    R(W, rj_s, '1k', x+25, y, net_conn, net_gpio, LCSC['1k'], rot=90)
    C(W, cj, '100n', x+35, y+6, net_gpio, 'GND', LCSC['100n'])
    W.place(L['DZ'], dj, 'PESD3V3S1BA', x+8, y+10, {'1':net_conn, '2':'GND'}, rot=90, footprint='Diode_SMD:D_SOD-323', lcsc='C7472904', ref_at=(x+11, y+8, 0), val_at=(x+11, y+12, 0))
button('J8', 'FS_BYPASS hdr', None, None, 'FS_BYP_SW', 'FS_BYPASS', 30, 125, ('R72','R73','C54','D5'), None)
button('J9', 'FS_LEFT hdr', None, None, 'FS_LEFT_SW', 'FS_LEFT', 80, 125, ('R74','R75','C55','D6'), None)
button('J10', 'FS_RIGHT hdr', None, None, 'FS_RIGHT_SW', 'FS_RIGHT', 130, 125, ('R76','R77','C56','D7'), None)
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
    W.place(L['MH'], f'H{i+1}', 'MountingHole_M3', 250 + i*15, 60, {}, footprint='MountingHole:MountingHole_3.2mm_M3', ref_at=(250+i*15, 55, 0), val_at=(250+i*15, 64, 0), populate='Mechanical')
