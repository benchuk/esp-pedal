import sys, json, os
sys.path.insert(0, os.path.dirname(__file__))
from ksch import *

ROOT_UUID = U('sheet', 'root')
OUT = '/workspace/esp-pedal/hardware/kicad'

L = {}
def lib(key, f, n):
    L[key] = load_lib(f, n); return L[key]
lib('R','Device.kicad_sym','R'); lib('C','Device.kicad_sym','C'); lib('CP','Device.kicad_sym','C_Polarized')
lib('L','Device.kicad_sym','L'); lib('FB','Device.kicad_sym','FerriteBead')
lib('DZ','Device.kicad_sym','D_Zener'); lib('D','Device.kicad_sym','D'); lib('LED','Device.kicad_sym','LED')
lib('PMOS','Transistor_FET.kicad_sym','AO3401A'); lib('NMOS','Transistor_FET.kicad_sym','AO3400A')
lib('NPN','Transistor_BJT.kicad_sym','MMBT3904'); lib('PNP','Transistor_BJT.kicad_sym','MMBT3906')
lib('ESP','RF_Module.kicad_sym','ESP32-S3-WROOM-1'); lib('ES8388','Audio.kicad_sym','ES8388')
lib('BQ','Battery_Management.kicad_sym','BQ24074RGT'); lib('DW01','Battery_Management.kicad_sym','DW01A')
lib('BUCK','Regulator_Switching.kicad_sym','TPS562200'); lib('BST10','Regulator_Switching.kicad_sym','TLV61046ADB')
lib('AP','Regulator_Linear.kicad_sym','AP2112K-3.3'); lib('ME','Regulator_Linear.kicad_sym','ME6211C33M5')
lib('USB','Connector.kicad_sym','USB_C_Receptacle_USB2.0_16P'); lib('USBLC6','Power_Protection.kicad_sym','USBLC6-2SC6')
lib('TL074','Amplifier_Operational.kicad_sym','TL074'); lib('BAV99','Diode.kicad_sym','BAV99')
lib('AHCT','74xGxx.kicad_sym','74AHCT1G125'); lib('SK','LED.kicad_sym','SK6812MINI'); lib('WS2020','LED.kicad_sym','WS2812B-2020')
lib('ENC','Device.kicad_sym','RotaryEncoder_Switch_MP'); lib('SW','Switch.kicad_sym','SW_Push')
lib('TCA9555','Interface_Expansion.kicad_sym','PCA9555PW')
lib('QPNP','Transistor_BJT.kicad_sym','Q_PNP_BEC'); lib('QNPN','Transistor_BJT.kicad_sym','Q_NPN_BEC')
lib('FLAG','power.kicad_sym','PWR_FLAG'); lib('MH','Mechanical.kicad_sym','MountingHole')
for n in range(2, 17):
    try: lib(f'J{n}', 'Connector_Generic.kicad_sym', f'Conn_01x{n:02d}')
    except Exception as e: print('no conn', n)

# custom symbols
L['DCJ'] = custom_symbol('esp-pedal', 'DC-005-A200', [('4','CENTER','passive','L'), ('3','SLEEVE','passive','L'), ('2','SW','passive','L')], 12.7, 10.16, ref='J', value='DC-005-A200')
L['FS8205'] = custom_symbol('esp-pedal', 'FS8205A', [('4','G1','input','L'), ('2','S1','passive','L'), ('3','S1','passive','L'), ('5','G2','input','R'), ('6','S2','passive','R'), ('7','S2','passive','R'), ('1','D12','passive','T'), ('8','D12','passive','B')], 15.24, 10.16, ref='Q')
L['TPS61023'] = custom_symbol('esp-pedal', 'TPS61023', [('3','VIN','power_in','L'), ('2','EN','input','L'), ('6','VOUT','power_out','R'), ('5','SW','passive','R'), ('1','FB','input','R'), ('4','GND','power_in','B')], 15.24, 10.16, ref='U')
L['HFD4'] = custom_symbol('esp-pedal', 'HFD4-5-LSR', [('1','COIL+','passive','L'), ('8','COIL-','passive','L'), ('3','P1_COM','passive','R'), ('2','P1_RST','passive','R'), ('4','P1_SET','passive','R'), ('6','P2_COM','passive','R'), ('7','P2_RST','passive','R'), ('5','P2_SET','passive','R')], 20.32, 20.32, ref='K')

FP = dict(R='Resistor_SMD:R_0603_1608Metric', C='Capacitor_SMD:C_0603_1608Metric', C0805='Capacitor_SMD:C_0805_2012Metric',
          C1206='Capacitor_SMD:C_1206_3216Metric', SOT23='Package_TO_SOT_SMD:SOT-23', SOT23_5='Package_TO_SOT_SMD:SOT-23-5',
          SOT23_6='Package_TO_SOT_SMD:SOT-23-6', SOT563='Package_TO_SOT_SMD:SOT-563', TSSOP8='Package_SO:TSSOP-8_3x3mm_P0.65mm', TSSOP24='Package_SO:TSSOP-24_4.4x7.8mm_P0.65mm')

sheets = []
def new_sheet(name, title, page, paper='A2'):
    s = Sheet(name, paper=paper, title=title, root_uuid=None if name == 'root' else ROOT_UUID, page=str(page))
    if name == 'root': s.uuid = ROOT_UUID
    sheets.append(s); return s

# ---------- helpers ----------
def R(s, ref, val, x, y, a, b, lcsc='', rot=0, fp=FP['R']):
    s.place(L['R'], ref, val, x, y, {'1': a, '2': b}, rot=rot, footprint=fp, lcsc=lcsc, ref_at=(x+2.0, y-1.27, 0) if rot == 0 else (x-1.27, y-2.0, 0), val_at=(x+2.0, y+1.27, 0) if rot == 0 else (x+1.6, y+2.0, 0))
def C(s, ref, val, x, y, a, b, lcsc='', fp=FP['C'], key='C', rot=0):
    s.place(L[key], ref, val, x, y, {'1': a, '2': b}, rot=rot, footprint=fp, lcsc=lcsc, ref_at=(x+2.2, y-1.27, 0), val_at=(x+2.2, y+1.27, 0))
def flag(s, n, net, x, y):
    s.place(L['FLAG'], f'#FLG{n}', 'PWR_FLAG', x, y, {'1': net}, in_bom=False, on_board=False, ref_at=(x, y-3, 0), val_at=(x, y+3, 0))

ALL = {}
# ======================= 01_power =======================
P = new_sheet('01_power', 'esp-pedal — 01 Power: 9V DC center-negative, USB-C, LiPo, rails', 2)
P.text('01  POWER TREE  —  9 V DC center-negative (pedalboard) + USB-C + 1S LiPo', 20, 18, 3.0, True)
LC = {}
# LCSC map
LCSC = {
 '100n':'C14663','10u25':'C15850','1u':'C15849','22u25':'C45783','4u7':'C1779','47u10':'C22036','10uTant':'C7171','1nC0G':'C1588',
 '10k':'C25804','100k':'C25803','1k':'C21190','100R':'C22775','5k1':'C23186','4k7':'C23162','1k62':'C2933153',
 '56k2':'C2930117','1M2':'C2930140','750k':'C2907065','470k':'C114622','47k':'C25819','22k':'C22356459','2k2':'C4190',
 '3k3':'C22978','8k2':'C25981','330R':'C23138',
}
# ---- Block A: 9V input protection ----
P.text('A. 9V DC input (center-negative): reverse-polarity P-FET, TVS, ferrite + pi filter', 20, 30, 2.0, True)
P.place(L['DCJ'], 'J1', 'DC-005-A200 9V center-neg', 35, 50, {'4':'GND', '3':'V9_JACK', '2':'NC'}, footprint='Connector_BarrelJack:BarrelJack_Horizontal', lcsc='C720557', ref_at=(35, 40, 0), val_at=(35, 60, 0), populate='Yes (THT)')
# reverse protection: drain = V9_JACK (sleeve +), source = V9_RP, gate = GND
P.place(L['PMOS'], 'Q1', 'AO3401A', 65, 50, {'1':'GND', '3':'V9_JACK', '2':'V9_RP'}, footprint=FP['SOT23'], lcsc='C15127', ref_at=(70, 46, 0), val_at=(70, 49, 0))
P.place(L['DZ'], 'D1', 'SMBJ12A', 85, 55, {'1':'V9_RP', '2':'GND'}, rot=90, footprint='Diode_SMD:D_SMB', lcsc='C726821', ref_at=(88, 53, 0), val_at=(88, 57, 0))
C(P, 'C1', '10u/25V', 95, 55, 'V9_RP', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['FB'], 'FB1', 'MPZ2012S601A', 110, 46, {'1':'V9_RP', '2':'V9_FB'}, rot=90, footprint='Inductor_SMD:L_0805_2012Metric', lcsc='C21519', ref_at=(110, 41, 0), val_at=(110, 43.5, 0))
P.place(L['L'], 'L1', '10uH', 125, 46, {'1':'V9_FB', '2':'V9_PROT'}, rot=90, footprint='Inductor_SMD:L_0805_2012Metric', lcsc='C95978', ref_at=(125, 41, 0), val_at=(125, 43.5, 0))
C(P, 'C2', '10u/25V', 118, 57, 'V9_FB', 'GND', LCSC['10u25'], FP['C0805'])
C(P, 'C3', '10u/25V', 136, 57, 'V9_PROT', 'GND', LCSC['10u25'], FP['C0805'])

# ---- Block B: buck 9V -> 5V ----
P.text('B. TPS562201 buck 9V -> 5.0V (580 kHz)', 160, 30, 2.0, True)
C(P, 'C4', '10u/25V', 165, 50, 'V9_PROT', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['BUCK'], 'U1', 'TPS562201DDCR', 190, 50, {'3':'V9_PROT', '5':'BUCK_EN', '1':'GND', '2':'BUCK_SW', '6':'BUCK_BST', '4':'BUCK_FB'}, footprint=FP['SOT23_6'], lcsc='C90061', ref_at=(190, 38, 0), val_at=(190, 62, 0))
R(P, 'R1', '100k', 172, 60, 'V9_PROT', 'BUCK_EN', LCSC['100k'])
C(P, 'C5', '100n', 207, 40, 'BUCK_BST', 'BUCK_SW', LCSC['100n'])
P.place(L['L'], 'L2', '4.7uH', 215, 47, {'1':'BUCK_SW', '2':'V5_BUCK'}, rot=90, footprint='Inductor_SMD:L_Changjiang_FNR4030S', lcsc='C167874', ref_at=(215, 42, 0), val_at=(215, 44, 0))
R(P, 'R2', '56.2k', 228, 52, 'V5_BUCK', 'BUCK_FB', LCSC['56k2'])
R(P, 'R3', '10k', 228, 64, 'BUCK_FB', 'GND', LCSC['10k'])
C(P, 'C6', '22u/25V', 240, 52, 'V5_BUCK', 'GND', LCSC['22u25'], FP['C0805'])

# ---- Block C: USB-C ----
P.text('C. USB-C (charge + native USB flash/sideload)', 20, 80, 2.0, True)
P.place(L['USB'], 'J2', 'TYPE-C-16P', 40, 105, {'A4':'VBUS', 'A9':'VBUS', 'B4':'VBUS', 'B9':'VBUS', 'A5':'CC1', 'B5':'CC2', 'A7':'USB_CONN_DN', 'B7':'USB_CONN_DN', 'A6':'USB_CONN_DP', 'B6':'USB_CONN_DP', 'A8':'NC', 'B8':'NC', 'A1':'GND', 'A12':'GND', 'B1':'GND', 'B12':'GND', 'S1':'GND'}, footprint='Connector_USB:USB_C_Receptacle_HRO_TYPE-C-31-M-12', lcsc='C393939', ref_at=(40, 78+0, 0), val_at=(40, 133, 0))
R(P, 'R4', '5.1k', 65, 100, 'CC1', 'GND', LCSC['5k1'])
R(P, 'R5', '5.1k', 75, 100, 'CC2', 'GND', LCSC['5k1'])
C(P, 'C7', '10u/25V', 66, 115, 'VBUS', 'GND', LCSC['10u25'], FP['C0805'])

# ---- Block D: ideal-diode OR of V5_BUCK and VBUS -> CHG_IN ----
P.text('D. Ideal-diode OR #2 (back-to-back AO3401A + PNP/NPN gate drive): V5_BUCK / VBUS -> CHG_IN', 90, 80, 2.0, True)

def ideal_or(s, q_a, q_b, qp, qn, refs_r, x, y, vin, vout, mid, gate, tag):
    # Q_a: D=vin, S=mid ; Q_b: D=vout, S=mid ; gates = gate
    s.place(L['PMOS'], q_a, 'AO3401A', x, y, {'3': vin, '2': mid, '1': gate}, footprint=FP['SOT23'], lcsc='C15127', ref_at=(x+5, y-4, 0), val_at=(x+5, y-1.5, 0))
    s.place(L['PMOS'], q_b, 'AO3401A', x+18, y, {'3': vout, '2': mid, '1': gate}, footprint=FP['SOT23'], lcsc='C15127', ref_at=(x+23, y-4, 0), val_at=(x+23, y-1.5, 0))
    r1, r2, r3, r4 = refs_r
    R(s, r1, '100k', x+9, y+12, gate, mid, LCSC['100k'])
    # PNP comparator: E=vin, B=vout via 47k, C -> NPN base via 10k
    s.place(L['PNP'], qp, 'MMBT3906', x+34, y, {'2': vin, '1': f'{tag}_PB', '3': f'{tag}_PC'}, footprint=FP['SOT23'], lcsc='C2145', ref_at=(x+39, y-4, 0), val_at=(x+39, y-1.5, 0))
    R(s, r2, '47k', x+46, y+2, f'{tag}_PB', vout, LCSC['47k'])
    s.place(L['NPN'], qn, 'MMBT3904', x+34, y+22, {'1': f'{tag}_NB', '3': gate, '2': 'GND'}, footprint=FP['SOT23'], lcsc='C20526', ref_at=(x+39, y+12, 0), val_at=(x+39, y+14.5, 0))
    R(s, r3, '10k', x+48, y+12, f'{tag}_PC', f'{tag}_NB', LCSC['10k'])
    R(s, r4, '100k', x+48, y+28, f'{tag}_NB', 'GND', LCSC['100k'])

ideal_or(P, 'Q2', 'Q3', 'Q4', 'Q5', ('R6','R7','R8','R9'), 105, 100, 'V5_BUCK', 'CHG_IN', 'OR2A_MID', 'OR2A_G', 'OR2A')
ideal_or(P, 'Q6', 'Q7', 'Q8', 'Q9', ('R10','R11','R12','R13'), 185, 100, 'VBUS', 'CHG_IN', 'OR2B_MID', 'OR2B_G', 'OR2B')

# ---- Block E: BQ24074 power-path charger + battery protection ----
P.text('E. BQ24074 power-path charger (ICHG ~178 mA via R_ISET 4.99k, ILIM ~1 A) + DW01A/FS8205A battery protection + JST LiPo', 20, 150, 2.0, True)
C(P, 'C8', '10u/25V', 150, 170, 'CHG_IN', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['BQ'], 'U2', 'BQ24074RGTR', 175, 172, {'13':'CHG_IN', '10':'SYS', '11':'SYS', '2':'VBAT', '3':'VBAT', '8':'GND', '17':'GND',
    '4':'GND', '6':'GND', '5':'CHG_IN', '1':'BQ_TS', '12':'BQ_ILIM', '16':'BQ_ISET', '15':'NC', '14':'NC', '7':'NC', '9':'NC'},
    footprint='Package_DFN_QFN:VQFN-16-1EP_3x3mm_P0.5mm_EP1.6x1.6mm', lcsc='C54313', ref_at=(175, 153, 0), val_at=(175, 192, 0))
R(P, 'R14', '10k', 150, 185, 'BQ_TS', 'GND', LCSC['10k'])
R(P, 'R15', '1.62k', 158, 185, 'BQ_ILIM', 'GND', LCSC['1k62'])
R(P, 'R16', '4.7k', 196, 185, 'BQ_ISET', 'GND', LCSC['4k7'])
C(P, 'C9', '10u/25V', 204, 170, 'SYS', 'GND', LCSC['10u25'], FP['C0805'])
C(P, 'C10', '10u/25V', 212, 170, 'VBAT', 'GND', LCSC['10u25'], FP['C0805'])
# protection
R(P, 'R17', '470R', 225, 165, 'VBAT', 'DW_VCC', 'C25117')
C(P, 'C11', '100n', 233, 172, 'DW_VCC', 'BATT_NEG', LCSC['100n'])
P.place(L['DW01'], 'U3', 'DW01A', 250, 172, {'5':'DW_VCC', '6':'BATT_NEG', '1':'PROT_OD', '3':'PROT_OC', '2':'PROT_CS', '4':'NC'}, footprint=FP['SOT23_6'], lcsc='C2927799', ref_at=(250, 160, 0), val_at=(250, 184, 0))
R(P, 'R18', '1k', 268, 180, 'PROT_CS', 'GND', LCSC['1k'])
P.place(L['FS8205'], 'Q10', 'FS8205A', 285, 172, {'4':'PROT_OD', '2':'BATT_NEG', '3':'BATT_NEG', '5':'PROT_OC', '6':'GND', '7':'GND', '1':'PROT_D', '8':'PROT_D'}, footprint=FP['TSSOP8'], lcsc='C2830320', ref_at=(285, 158, 0), val_at=(285, 186, 0))
P.place(L['J2'], 'J3', 'JST-PH 2P LiPo', 310, 170, {'1':'VBAT', '2':'BATT_NEG'}, footprint='Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical', lcsc='C131337', ref_at=(305, 163, 0), val_at=(305, 178, 0), populate='Yes (THT)')
# battery sense divider
R(P, 'R19', '100k', 325, 165, 'VBAT', 'BAT_SENSE', LCSC['100k'])
R(P, 'R20', '100k', 325, 178, 'BAT_SENSE', 'GND', LCSC['100k'])
C(P, 'C12', '100n', 334, 178, 'BAT_SENSE', 'GND', LCSC['100n'])

# ---- Block F: 3V3_D LDO ----
P.text('F. AP2112K-3.3 -> 3V3_D (ESP32-S3, LCD, touch, codec digital)', 350, 150, 2.0, True)
C(P, 'C13', '1u', 352, 170, 'SYS', 'GND', LCSC['1u'])
P.place(L['AP'], 'U4', 'AP2112K-3.3', 368, 170, {'1':'SYS', '3':'SYS', '2':'GND', '5':'3V3_D', '4':'NC'}, footprint=FP['SOT23_5'], lcsc='C51118', ref_at=(368, 158, 0), val_at=(368, 182, 0))
C(P, 'C14', '10u/25V', 384, 170, '3V3_D', 'GND', LCSC['10u25'], FP['C0805'])

# ---- Block G: TLV61046A boost SYS -> ~10.3V, auto-disabled when 9V present ----
P.text('G. TLV61046A boost SYS -> ~10.3 V (analog, battery/USB mode); EN pulled low by Q11 when 9V DC present', 20, 205, 2.0, True)
C(P, 'C15', '10u/25V', 25, 225, 'SYS', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['L'], 'L3', '4.7uH', 40, 218, {'1':'SYS', '2':'BST_SW'}, rot=90, footprint='Inductor_SMD:L_Changjiang_FNR4030S', lcsc='C167874', ref_at=(40, 213, 0), val_at=(40, 215.5, 0))
P.place(L['BST10'], 'U5', 'TLV61046ADBVR', 62, 225, {'6':'SYS', '4':'BST_EN', '2':'GND', '1':'BST_SW', '5':'VBOOST_10V', '3':'BST_FB'}, footprint=FP['SOT23_6'], lcsc='C464815', ref_at=(62, 214, 0), val_at=(62, 236, 0))
R(P, 'R21', '1.2M', 80, 222, 'VBOOST_10V', 'BST_FB', LCSC['1M2'])
R(P, 'R22', '100k', 80, 234, 'BST_FB', 'GND', LCSC['100k'])
C(P, 'C16', '10u/25V', 90, 225, 'VBOOST_10V', 'GND', LCSC['10u25'], FP['C0805'])
R(P, 'R23', '100k', 40, 240, 'SYS', 'BST_EN', LCSC['100k'])
P.place(L['NMOS'], 'Q11', 'AO3400A', 55, 248, {'1':'Q11_G', '3':'BST_EN', '2':'GND'}, footprint=FP['SOT23'], lcsc='C20917', ref_at=(60, 244, 0), val_at=(60, 247, 0))
R(P, 'R24', '100k', 30, 252, 'V9_PROT', 'Q11_G', LCSC['100k'])
R(P, 'R25', '47k', 40, 258, 'Q11_G', 'GND', LCSC['47k'])

# ---- Block H: ideal OR #1 ----
P.text('H. Ideal-diode OR #1: V9_PROT / VBOOST_10V -> V9_OR', 105, 205, 2.0, True)
ideal_or(P, 'Q12', 'Q13', 'Q14', 'Q15', ('R26','R27','R28','R29'), 115, 228, 'V9_PROT', 'V9_OR', 'OR1A_MID', 'OR1A_G', 'OR1A')
ideal_or(P, 'Q16', 'Q17', 'Q18', 'Q19', ('R30','R31','R32','R33'), 195, 228, 'VBOOST_10V', 'V9_OR', 'OR1B_MID', 'OR1B_G', 'OR1B')

# ---- Block I: analog filter + capacitance multiplier -> 9V_A ----
P.text('I. Analog filter + NPN capacitance multiplier -> 9V_A (~8.7-9.0 V)', 275, 205, 2.0, True)
C(P, 'C17', '10u/25V', 280, 225, 'V9_OR', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['FB'], 'FB2', 'MPZ2012S601A', 292, 218, {'1':'V9_OR', '2':'V9_FB2'}, rot=90, footprint='Inductor_SMD:L_0805_2012Metric', lcsc='C21519', ref_at=(292, 213, 0), val_at=(292, 215.5, 0))
C(P, 'C18', '10u/25V', 303, 225, 'V9_FB2', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['NPN'], 'Q20', 'MMBT3904', 318, 218, {'3':'V9_FB2', '1':'CM_B', '2':'9V_A'}, footprint=FP['SOT23'], lcsc='C20526', ref_at=(323, 214, 0), val_at=(323, 217, 0))
R(P, 'R34', '470R', 306, 212, 'V9_FB2', 'CM_B', 'C25117')
C(P, 'C19', '47u/10V', 306, 232, 'CM_B', 'GND', LCSC['47u10'], 'Capacitor_Tantalum_SMD:CP_EIA-3528-21_Kemet-B', key='CP')
C(P, 'C20', '22u/25V', 332, 228, '9V_A', 'GND', LCSC['22u25'], FP['C0805'])

# ---- Block J: 3V3_A ----
P.text('J. ME6211C33 low-noise LDO -> 3V3_A (codec analog)', 350, 205, 2.0, True)
C(P, 'C21', '1u', 352, 225, '9V_A', 'GND', LCSC['1u'])
P.place(L['ME'], 'U6', 'ME6211C33M5G', 368, 225, {'1':'9V_A', '3':'9V_A', '2':'GND', '5':'3V3_A', '4':'NC'}, footprint=FP['SOT23_5'], lcsc='C82942', ref_at=(368, 214, 0), val_at=(368, 236, 0))
C(P, 'C22', '10u/25V', 384, 225, '3V3_A', 'GND', LCSC['10u25'], FP['C0805'])

# ---- Block K: LED boost ----
P.text('K. TPS61023 boost SYS -> 5V_LED (RGB LEDs + relay coil)', 20, 275, 2.0, True)
C(P, 'C23', '10u/25V', 25, 295, 'SYS', 'GND', LCSC['10u25'], FP['C0805'])
P.place(L['L'], 'L4', '2.2uH', 40, 288, {'1':'SYS', '2':'LED_SW'}, rot=90, footprint='Inductor_SMD:L_1008_2520Metric', lcsc='C5832372', ref_at=(40, 283, 0), val_at=(40, 285.5, 0))
P.place(L['TPS61023'], 'U7', 'TPS61023DRLR', 62, 295, {'3':'SYS', '2':'SYS', '6':'5V_LED', '5':'LED_SW', '1':'LED_FB', '4':'GND'}, footprint=FP['SOT563'], lcsc='C919459', ref_at=(62, 283, 0), val_at=(62, 307, 0))
R(P, 'R35', '750k', 82, 292, '5V_LED', 'LED_FB', LCSC['750k'])
R(P, 'R36', '100k', 82, 304, 'LED_FB', 'GND', LCSC['100k'])
C(P, 'C24', '22u/25V', 92, 295, '5V_LED', 'GND', LCSC['22u25'], FP['C0805'])

# power flags
P.text('Power flags', 120, 275, 2.0, True)
for i, net in enumerate(['GND', 'V9_JACK', 'VBUS', 'BATT_NEG', 'V9_PROT', 'CHG_IN', 'DW_VCC', '9V_A', 'BST_SW', 'LED_SW']):
    flag(P, i+1, net, 125 + i*15, 290)

# ======================= 02_mcu =======================
M = new_sheet('02_mcu_esp32s3', 'esp-pedal — 02 MCU ESP32-S3-WROOM-1-N16R8, USB, boot/reset', 3)
M.text('02  MCU  —  ESP32-S3-WROOM-1-N16R8   (6x PCNT encoder A/B + GPIO48 = EXP_INT; GPIO35-37 PSRAM, GPIO3/45/46 strapping: unused)', 20, 18, 3.0, True)
mcu_nets = {
 '2':'3V3_D', '1':'GND', '40':'GND', '41':'GND', '3':'ESP_EN',
 '27':'BOOT_IO0', '39':'ENC1_A', '38':'ENC1_B', '15':'LCD_D2', '4':'ENC2_A', '5':'BAT_SENSE', '6':'I2C_SDA', '7':'I2C_SCL',
 '12':'TOUCH_INT', '17':'ENC2_B', '18':'LCD_CS', '19':'LCD_D0', '20':'LCD_SCLK', '21':'LCD_D1', '22':'LCD_RST',
 '8':'I2S_MCLK', '9':'I2S_BCLK',
 '37':'UART_TX', '36':'UART_RX', '10':'I2S_WS', '11':'I2S_DOUT', '13':'USB_DM', '14':'USB_DP', '23':'LCD_BL',
 '28':'NC', '29':'NC', '30':'NC', '31':'I2S_DIN', '32':'LED_DATA', '33':'RELAY_A', '34':'RELAY_B', '35':'ENC3_A',
 '26':'LCD_D3', '16':'NC', '24':'ENC3_B', '25':'EXP_INT'}
M.place(L['ESP'], 'U8', 'ESP32-S3-WROOM-1-N16R8', 120, 100, mcu_nets, footprint='RF_Module:ESP32-S3-WROOM-1', lcsc='C2913202', ref_at=(108, 68, 0), val_at=(120, 134, 0))
# decoupling
C(M, 'C25', '10u/25V', 165, 80, '3V3_D', 'GND', LCSC['10u25'], FP['C0805'])
C(M, 'C26', '100n', 175, 80, '3V3_D', 'GND', LCSC['100n'])
C(M, 'C27', '100n', 185, 80, '3V3_D', 'GND', LCSC['100n'])
# EN RC
M.text('EN reset RC (10k + 1uF) and RESET / BOOT buttons', 200, 60, 2.0, True)
R(M, 'R37', '10k', 210, 75, '3V3_D', 'ESP_EN', LCSC['10k'])
C(M, 'C28', '1u', 220, 75, 'ESP_EN', 'GND', LCSC['1u'])
M.place(L['SW'], 'SW1', 'RESET', 235, 80, {'1':'ESP_EN', '2':'GND'}, footprint='Button_Switch_SMD:SW_SPST_TL3342', lcsc='C318884', ref_at=(235, 74, 0), val_at=(235, 86, 0))
R(M, 'R38', '10k', 250, 75, '3V3_D', 'BOOT_IO0', LCSC['10k'])
R(M, 'R81', '10k', 250, 92, 'LCD_D3', 'GND', LCSC['10k'])
M.place(L['SW'], 'SW2', 'BOOT', 265, 80, {'1':'BOOT_IO0', '2':'GND'}, footprint='Button_Switch_SMD:SW_SPST_TL3342', lcsc='C318884', ref_at=(265, 74, 0), val_at=(265, 86, 0))
# USB ESD
M.text('USB-C D-/D+ ESD protection (USBLC6-2SC6)', 200, 100, 2.0, True)
M.place(L['USBLC6'], 'U9', 'USBLC6-2SC6', 225, 118, {'1':'USB_CONN_DP', '6':'USB_DP', '3':'USB_CONN_DN', '4':'USB_DM', '5':'VBUS', '2':'GND'}, footprint=FP['SOT23_6'], lcsc='C7519', ref_at=(225, 108, 0), val_at=(225, 130, 0))
# UART header
M.text('UART0 debug header', 260, 100, 2.0, True)
M.place(L['J4'], 'J4', 'UART0 1x4', 275, 115, {'1':'3V3_D', '2':'UART_TX', '3':'UART_RX', '4':'GND'}, footprint='Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical', ref_at=(270, 107, 0), val_at=(270, 126, 0), populate='DNP (optional)')
# (no PWR_FLAG on 3V3_D: it is driven by U4 VOUT, a power output)

# ======================= 03_codec =======================
K = new_sheet('03_codec_es8388', 'esp-pedal — 03 ES8388 audio codec (I2S + I2C)', 4)
K.text('03  AUDIO CODEC  —  ES8388 (24-bit / 48 kHz), slave mode, I2C address 0x10 (CE = GND)', 20, 18, 3.0, True)
cod = {'1':'CDC_MCLK', '5':'CDC_BCLK', '7':'CDC_WS', '6':'CDC_DSDIN', '8':'CDC_ASDOUT', '27':'I2C_SDA', '28':'I2C_SCL', '26':'GND',
 '10':'CDC_VREF', '19':'CDC_ADCVREF', '20':'CDC_VMID', '2':'3V3_D', '3':'3V3_D', '4':'GND', '17':'CDC_AVDD', '16':'CDC_AVDD', '18':'GND', '13':'GND', '29':'GND',
 '24':'CODEC_LIN1', '23':'NC', '22':'NC', '21':'NC', '12':'CODEC_LOUT1', '11':'NC', '15':'NC', '14':'NC', '9':'NC', '25':'NC'}
K.place(L['ES8388'], 'U10', 'ES8388', 150, 90, cod, footprint='Package_DFN_QFN:QFN-28-1EP_4x4mm_P0.4mm_EP2.4x2.4mm', lcsc='C365736', ref_at=(140, 62, 0), val_at=(150, 118, 0))
# series damping resistors 33R on I2S
K.text('I2S series damping 33R', 40, 55, 2.0, True)
for i, (a, b) in enumerate([('I2S_MCLK','CDC_MCLK'), ('I2S_BCLK','CDC_BCLK'), ('I2S_WS','CDC_WS'), ('I2S_DOUT','CDC_DSDIN'), ('CDC_ASDOUT','I2S_DIN')]):
    R(K, f'R{39+i}', '33R', 50 + i*14, 70, a, b, 'C23140')
K.text('I2C pull-ups 4.7k to 3V3_D', 40, 90, 2.0, True)
R(K, 'R44', '4.7k', 50, 102, '3V3_D', 'I2C_SDA', LCSC['4k7'] if '4k7' in LCSC else 'C23162')
R(K, 'R45', '4.7k', 62, 102, '3V3_D', 'I2C_SCL', 'C23162')
K.text('Analog supply via ferrite, decoupling', 200, 45, 2.0, True)
K.place(L['FB'], 'FB3', 'MPZ2012S601A', 210, 55, {'1':'3V3_A', '2':'CDC_AVDD'}, rot=90, footprint='Inductor_SMD:L_0805_2012Metric', lcsc='C21519', ref_at=(210, 50, 0), val_at=(210, 52.5, 0))
C(K, 'C29', '10u/25V', 225, 58, 'CDC_AVDD', 'GND', LCSC['10u25'], FP['C0805'])
C(K, 'C30', '100n', 235, 58, 'CDC_AVDD', 'GND', LCSC['100n'])
C(K, 'C31', '1u', 245, 58, '3V3_D', 'GND', LCSC['1u'])
C(K, 'C32', '100n', 255, 58, '3V3_D', 'GND', LCSC['100n'])
K.text('Reference decoupling: VREF, ADCVREF, VMID', 200, 80, 2.0, True)
for i, net in enumerate(['CDC_VREF', 'CDC_ADCVREF', 'CDC_VMID']):
    C(K, f'C{33+2*i}', '10u/25V', 210 + i*24, 95, net, 'GND', LCSC['10u25'], FP['C0805'])
    C(K, f'C{34+2*i}', '100n', 220 + i*24, 95, net, 'GND', LCSC['100n'])
flag(K, 12, 'CDC_AVDD', 270, 58)
# ======================= 04_analog =======================
A = new_sheet('04_analog_afe_bypass', 'esp-pedal — 04 Analog front-end, output conditioning, true bypass relay', 5)
A.text('04  ANALOG FRONT-END + TRUE BYPASS  —  TL074H on 9V_A, +4.5 V VREF, DPDT latching relay HFD4/5-LSR (reset = bypass)', 20, 18, 3.0, True)
A.place(L['J2'], 'J5', 'IN jack 1/4in TS (hdr)', 30, 50, {'1':'IN_TIP', '2':'GND'}, footprint='Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical', ref_at=(24, 42, 0), val_at=(24, 60, 0), populate='DNP (off-board)')
A.place(L['J2'], 'J6', 'OUT jack 1/4in TS (hdr)', 30, 80, {'1':'OUT_TIP', '2':'GND'}, footprint='Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical', ref_at=(24, 72, 0), val_at=(24, 90, 0), populate='DNP (off-board)')
A.text('True-bypass relay K1: reset (default/unpowered) = bypass: P1 3-2 OUT-IN, P2 6-7 AFE input to GND; set = effect: P1 3-4, P2 6-5', 50, 32, 1.8, True)
A.place(L['HFD4'], 'K1', 'HFD4/5-LSR', 80, 62, {'1':'RLY_COIL_A', '8':'RLY_COIL_B', '3':'OUT_TIP', '2':'IN_TIP', '4':'AFE_OUT', '6':'EFF_IN', '7':'GND', '5':'IN_TIP'}, footprint='Relay_SMD:Relay_DPDT_Omron_G6K-2F', lcsc='C5298146', ref_at=(80, 46, 0), val_at=(80, 78, 0))
A.text('Relay H-bridge (5V_LED): RELAY_A/B -> NPN inverter -> P+N half bridges', 115, 32, 1.8, True)
def halfbridge(side, qn, qp, qnm, rbase, rpull, rpd, gpio, out, x, y):
    tag = f'HB{side}'
    R(A, rbase, '10k', x, y+5, gpio, f'{tag}_NB', LCSC['10k'])
    A.place(L['NPN'], qn, 'MMBT3904', x+12, y+5, {'1':f'{tag}_NB', '3':f'{tag}_INV', '2':'GND'}, footprint=FP['SOT23'], lcsc='C20526', ref_at=(x+17, y+1, 0), val_at=(x+17, y+4, 0))
    R(A, rpull, '10k', x+24, y-3, '5V_LED', f'{tag}_INV', LCSC['10k'])
    A.place(L['PMOS'], qp, 'AO3401A', x+38, y, {'1':f'{tag}_INV', '2':'5V_LED', '3':out}, footprint=FP['SOT23'], lcsc='C15127', ref_at=(x+43, y-4, 0), val_at=(x+43, y-1.5, 0))
    A.place(L['NMOS'], qnm, 'AO3400A', x+38, y+16, {'1':f'{tag}_INV', '3':out, '2':'GND'}, footprint=FP['SOT23'], lcsc='C20917', ref_at=(x+43, y+12, 0), val_at=(x+43, y+14.5, 0))
    R(A, rpd, '100k', x+5, y+14, f'{tag}_NB', 'GND', LCSC['100k'])
halfbridge('A', 'Q21', 'Q22', 'Q23', 'R46', 'R47', 'R48', 'RELAY_A', 'RLY_COIL_A', 120, 50)
halfbridge('B', 'Q24', 'Q25', 'Q26', 'R49', 'R50', 'R51', 'RELAY_B', 'RLY_COIL_B', 215, 50)
A.place(L['DZ'], 'D2', '1N4148W', 300, 62, {'1':'RLY_COIL_A', '2':'RLY_COIL_B'}, rot=90, footprint='Diode_SMD:D_SOD-123', lcsc='C81598', ref_at=(198, 60, 0), val_at=(198, 64, 0))

A.text('U11 TL074HIDR: A = Hi-Z buffer, B = anti-alias SK LPF, C = reconstruction LPF + makeup gain, D = +4.5 V VREF buffer', 20, 115, 1.8, True)
A.place(L['TL074'], 'U11', 'TL074HIDR', 70, 150, {'3':'INP', '2':'BUF', '1':'BUF'}, unit=1, footprint='Package_SO:SOIC-14_3.9x8.7mm_P1.27mm', lcsc='C2878713', ref_at=(70, 140, 0), val_at=(70, 158, 0))
A.place(L['TL074'], 'U11', 'TL074HIDR', 150, 150, {'5':'SK_B', '6':'LPF_O', '7':'LPF_O'}, unit=2, ref_at=(150, 140, 0), val_at=(150, 158, 0))
A.place(L['TL074'], 'U11', 'TL074HIDR', 250, 150, {'10':'OC_B', '9':'OC_FB', '8':'REC_O'}, unit=3, ref_at=(250, 140, 0), val_at=(250, 158, 0))
A.place(L['TL074'], 'U11', 'TL074HIDR', 70, 215, {'12':'VDIV', '13':'VBUF', '14':'VBUF'}, unit=4, ref_at=(70, 205, 0), val_at=(70, 223, 0))
A.place(L['TL074'], 'U11', 'TL074HIDR', 110, 215, {'4':'9V_A', '11':'GND'}, unit=5, ref_at=(114, 205, 0), val_at=(114, 225, 0))
R(A, 'R52', '1M', 30, 140, 'EFF_IN', 'GND', 'C22935')
C(A, 'C39', '100n', 40, 132, 'EFF_IN', 'C_IN', LCSC['100n'])
R(A, 'R53', '10M', 48, 142, 'C_IN', 'VREF', 'C114606')
R(A, 'R54', '2.2k', 56, 132, 'C_IN', 'INP', LCSC['2k2'], rot=90)
C(A, 'C40', '22p C0G', 62, 150, 'INP', 'GND', 'C1653')
A.place(L['BAV99'], 'D3', 'BAV99', 50, 165, {'1':'GND', '3':'INP', '2':'9V_A'}, footprint=FP['SOT23'], lcsc='C2500', ref_at=(50, 157, 0), val_at=(50, 174, 0))
R(A, 'R55', '3.3k', 100, 147, 'BUF', 'SK_A', LCSC['3k3'], rot=90)
R(A, 'R56', '3.3k', 118, 147, 'SK_A', 'SK_B', LCSC['3k3'], rot=90)
C(A, 'C41', '2.2n C0G', 110, 136, 'SK_A', 'LPF_O', 'C107043')
C(A, 'C42', '1n C0G', 128, 158, 'SK_B', 'VREF', LCSC['1nC0G'])
R(A, 'R57', '4.7k', 175, 150, 'LPF_O', 'ATT', LCSC['4k7'], rot=90)
R(A, 'R58', '4.7k', 185, 160, 'ATT', 'VREF', 'C23162')
C(A, 'C43', '10uF tant', 195, 150, 'ATT', 'ADC_S', LCSC['10uTant'], 'Capacitor_Tantalum_SMD:CP_EIA-3216-18_Kemet-A', key='CP', rot=90)
R(A, 'R59', '100R', 208, 150, 'ADC_S', 'CODEC_LIN1', LCSC['100R'], rot=90)
A.place(L['BAV99'], 'D4', 'BAV99', 220, 165, {'1':'GND', '3':'CODEC_LIN1', '2':'3V3_A'}, footprint=FP['SOT23'], lcsc='C2500', ref_at=(220, 157, 0), val_at=(220, 174, 0))
C(A, 'C44', '10uF tant', 200, 130, 'CODEC_LOUT1', 'OC_IN', LCSC['10uTant'], 'Capacitor_Tantalum_SMD:CP_EIA-3216-18_Kemet-A', key='CP', rot=90)
R(A, 'R60', '100k', 212, 122, 'OC_IN', 'VREF', LCSC['100k'])
R(A, 'R61', '2.7k', 222, 130, 'OC_IN', 'OC_A', 'C13167', rot=90)
R(A, 'R62', '8.2k', 236, 130, 'OC_A', 'OC_B', LCSC['8k2'], rot=90)
C(A, 'C45', '1n C0G', 230, 120, 'OC_A', 'REC_O', LCSC['1nC0G'])
C(A, 'C46', '820p C0G', 244, 140, 'OC_B', 'VREF', 'C107057')
R(A, 'R63', '5.1k', 262, 140, 'REC_O', 'OC_FB', LCSC['5k1'])
R(A, 'R64', '4.7k', 262, 160, 'OC_FB', 'VREF', 'C23162')
C(A, 'C47', '10uF tant', 275, 150, 'REC_O', 'OB', LCSC['10uTant'], 'Capacitor_Tantalum_SMD:CP_EIA-3216-18_Kemet-A', key='CP', rot=90)
R(A, 'R65', '330R', 288, 150, 'OB', 'AFE_OUT', LCSC['330R'], rot=90)
R(A, 'R66', '100k', 298, 160, 'AFE_OUT', 'GND', LCSC['100k'])
R(A, 'R67', '10k', 40, 208, '9V_A', 'VDIV', LCSC['10k'])
R(A, 'R68', '10k', 40, 224, 'VDIV', 'GND', LCSC['10k'])
C(A, 'C48', '47u/10V', 50, 224, 'VDIV', 'GND', LCSC['47u10'], 'Capacitor_Tantalum_SMD:CP_EIA-3528-21_Kemet-B', key='CP')
R(A, 'R69', '100R', 88, 215, 'VBUF', 'VREF', LCSC['100R'], rot=90)
C(A, 'C49', '10u/25V', 98, 224, 'VREF', 'GND', LCSC['10u25'], FP['C0805'])
C(A, 'C50', '100n', 122, 215, '9V_A', 'GND', LCSC['100n'])
