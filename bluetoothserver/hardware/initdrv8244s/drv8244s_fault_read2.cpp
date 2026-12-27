// drv8244s_fault_read.cpp
//
// Liest FAULT_SUMMARY (0x01), STATUS1 (0x02) und STATUS2 (0x03) des
// DRV8244S-Q1 (SPI-Variante) über SPI CE1 (wiringPi-Kanal 1) aus und
// dekodiert, warum nFAULT auf 0 liegt.
//
// Quelle für Protokoll & Register-Map: DRV8244-Q1 Datasheet SLVSG24C,
// Kap. 8.5 (SPI Interface) und Kap. 8.6 (Register Map).
//
// Frame-Format (16 Bit, MSB first):
//   Command-Byte: [0][W0][A5 A4 A3 A2 A1 A0]   W0: 0=write, 1=read
//   Daten-Byte:   [D7 D6 D5 D4 D3 D2 D1 D0]
//
// Antwort (SDO) im selben Transfer:
//   Status-Byte:  [1][1][FAULT VMOV VMUV OCP TSD SPI_ERR]
//   Report-Byte:  aktueller Registerinhalt (bei Read) bzw. alter Inhalt (bei Write)
//
// SPI-Timing lt. Datenblatt: SCLK min. Periode 100ns (bis zu 8-10MHz möglich),
// Daten werden auf fallender SCLK-Flanke vom Chip übernommen, SDO ändert sich
// auf steigender Flanke -> das entspricht SPI_MODE1 (CPOL=0, CPHA=1).
//
// Compile:  g++ -o drv8244s_fault_read drv8244s_fault_read.cpp -lwiringPi
// Aufruf:   sudo ./drv8244s_fault_read   (SPI muss in raspi-config aktiviert sein,
//                                         CE1 -> /dev/spidev0.1)

#include <cstdio>
#include <cstdint>
#include <wiringPi.h>
#include <wiringPiSPI.h>

static const int SPI_CHANNEL = 1;      // CE1 = wiringPi SPI-Kanal 1
static const int SPI_SPEED_HZ = 1000000; // 1 MHz, konservativ (max. lt. Datenblatt 8-10MHz)
static const int SPI_MODE = 1;         // CPOL=0, CPHA=1

// Registeradressen (DRV824x-Q1 SPI-Variante, Table 8-22)
enum Register : uint8_t {
    REG_DEVICE_ID     = 0x00,
    REG_FAULT_SUMMARY = 0x01,
    REG_STATUS1       = 0x02,
    REG_STATUS2       = 0x03,
    REG_COMMAND       = 0x08,
    REG_CONFIG1       = 0x0A,
    REG_CONFIG2       = 0x0B,
    REG_CONFIG3       = 0x0C,
    REG_CONFIG4       = 0x0D,
};

// Slew-Rate-Tabelle (S_SR[2:0] in CONFIG3), Werte aus Table 7-... (SRLSOFF/SRLSON)
static const char* SLEW_RATE_TABLE[8] = {
    "1.2 V/us  (langsamste Einstellung, Reset-Default)",
    "4 V/us",
    "6.7 V/us",
    "11.4 V/us",
    "17 V/us",
    "22 V/us",
    "32 V/us",
    "41 V/us  (schnellste Einstellung -> hoechste Schaltverluste)",
};

// ITRIP-Off-Time-Tabelle (TOFF[1:0] in CONFIG3)
static const char* TOFF_TABLE[4] = {
    "~20 us (16-25 us)",
    "~30 us (24-36 us, Reset-Default)",
    "~40 us (33-48 us)",
    "~50 us (41-61 us)",
};

// OCP-Schwellen-Tabelle (OCP_SEL[1:0] in CONFIG4)
static const char* OCP_SEL_TABLE[4] = {
    "21-40 A (Reset-Default, hoechste Schwelle)",
    "10.5-24 A",
    "15-31 A",
    "reserviert",
};

// OCP-Deglitch-Zeit-Tabelle (TOCP_SEL[1:0] in CONFIG4)
static const char* TOCP_SEL_TABLE[4] = {
    "4.5-7.3 us (Reset-Default)",
    "2.2-4.1 us",
    "1.1-2.3 us",
    "0.15-0.4 us",
};

static const char* VMOV_SEL_TABLE[4] = {
    "33.6-37 V (Reset-Default)",
    "28-31 V",
    "18-21 V",
    "reserviert",
};

static const char* S_MODE_TABLE[4] = {
    "PH/EN-Modus",
    "Independent-Modus (2 Halbbruecken)",
    "PWM-Modus",
    "PWM-Modus",
};

struct SpiReply {
    uint8_t statusByte; // Bits: 11 FAULT VMOV VMUV OCP TSD SPI_ERR
    uint8_t reportByte; // gelesene/alte Registerdaten
};

// Führt einen 16-Bit SPI-Transfer aus. write=true -> Datenbyte wird geschrieben,
// sonst wird "value" ignoriert (Dummy 0x00 wird gesendet) und der aktuelle
// Registerinhalt kommt im selben Transfer als reportByte zurück.
SpiReply spiTransfer(uint8_t addr, bool write, uint8_t value = 0x00) {
    uint8_t buf[2];
    uint16_t cmd = 0;
    cmd |= (write ? 0 : 1) << 14;      // W0: 0=write, 1=read
    cmd |= (addr & 0x3F) << 8;         // A5..A0
    cmd |= value;                       // D7..D0

    buf[0] = static_cast<uint8_t>((cmd >> 8) & 0xFF);
    buf[1] = static_cast<uint8_t>(cmd & 0xFF);

    wiringPiSPIDataRW(SPI_CHANNEL, buf, 2);

    SpiReply reply;
    reply.statusByte = buf[0];
    reply.reportByte = buf[1];
    return reply;
}

uint8_t readRegister(uint8_t addr) {
    return spiTransfer(addr, false).reportByte;
}

void printBit(const char* name, uint8_t reg, int bit, const char* meaning) {
    bool set = (reg >> bit) & 0x01;
    printf("  %-12s = %d  %s%s\n", name, set, set ? "-> " : "", set ? meaning : "");
}

int main() {
    if (wiringPiSPISetupMode(SPI_CHANNEL, SPI_SPEED_HZ, SPI_MODE) < 0) {
        fprintf(stderr, "wiringPiSPISetupMode fehlgeschlagen (CE1 aktiviert? Berechtigung?)\n");
        return 1;
    }

    uint8_t deviceId = readRegister(REG_DEVICE_ID);
    printf("DEVICE_ID (0x00) = 0x%02X  (0x42 erwartet fuer DRV8244S-Q1)\n\n", deviceId);

    uint8_t faultSummary = readRegister(REG_FAULT_SUMMARY);
    printf("FAULT_SUMMARY (0x01) = 0x%02X\n", faultSummary);
    printBit("SPI_ERR", faultSummary, 7, "SPI-Frame fehlerhaft (Timing/Anzahl Clocks pruefen)");
    printBit("POR",     faultSummary, 6, "Power-On-Reset erkannt (Chip war spannungslos / Reset)");
    printBit("FAULT",   faultSummary, 5, "Sammel-Flag (ODER aller anderen Fault-Bits)");
    printBit("VMOV",    faultSummary, 4, "VM Ueberspannung erkannt");
    printBit("VMUV",    faultSummary, 3, "VM Unterspannung erkannt");
    printBit("OCP",     faultSummary, 2, "Ueberstrom erkannt (Details in STATUS1)");
    printBit("TSD",     faultSummary, 1, "Uebertemperatur-Abschaltung");
    printBit("OLA",     faultSummary, 0, "Open Load im ACTIVE-State erkannt");
    printf("\n");

    uint8_t status1 = readRegister(REG_STATUS1);
    printf("STATUS1 (0x02) = 0x%02X\n", status1);
    printBit("OLA1",       status1, 7, "Open Load auf OUT1 (ACTIVE-State)");
    printBit("OLA2",       status1, 6, "Open Load auf OUT2 (ACTIVE-State)");
    printBit("ITRIP_CMP",  status1, 5, "Laststrom hat ITRIP-Regelschwelle erreicht");
    printBit("ACTIVE",     status1, 4, "Bruecke ist im ACTIVE-State");
    printBit("OCP_H1",     status1, 3, "Ueberstrom High-Side OUT1 (Kurzschluss nach GND)");
    printBit("OCP_L1",     status1, 2, "Ueberstrom Low-Side OUT1 (Kurzschluss nach VM)");
    printBit("OCP_H2",     status1, 1, "Ueberstrom High-Side OUT2 (Kurzschluss nach GND)");
    printBit("OCP_L2",     status1, 0, "Ueberstrom Low-Side OUT2 (Kurzschluss nach VM)");
    printf("\n");

    uint8_t status2 = readRegister(REG_STATUS2);
    printf("STATUS2 (0x03) = 0x%02X\n", status2);
    printBit("DRVOFF_STAT", status2, 7, "Bruecke aktuell per DRVOFF deaktiviert");
    printBit("ACTIVE",      status2, 4, "Bruecke ist im ACTIVE-State");
    printBit("OLP_CMP",     status2, 0, "Off-State-Diagnose (OLP) hat einen Fault erkannt (nur im STANDBY aussagekraeftig)");
    printf("\n");

    uint8_t config2 = readRegister(REG_CONFIG2);
    uint8_t S_DIAG  = (config2 >> 5) & 0x03;
    // NA 4:3
    uint8_t sITRIP = config2 & 0x07;
    printf("CONFIG2 (0x%02X) = 0x%02X\n", REG_CONFIG2, config2);
    printf("  S_DIAG   = %d  -> xxx\n", S_DIAG);
    //printf("  S_ITRIP = %d  -> %s\n", sITRIP, S_ITRIP_TABLE[sITRIP]);
    printf("  S_ITRIP = %d\n", sITRIP);
    printf("\n");

    uint8_t config3 = readRegister(REG_CONFIG3);
    uint8_t sSr   = (config3 >> 2) & 0x07;
    uint8_t toff  = (config3 >> 6) & 0x03;
    uint8_t sMode = config3 & 0x03;
    printf("CONFIG3 (0x0C) = 0x%02X\n", config3);
    printf("  S_SR   = %d  -> Slew Rate: %s\n", sSr, SLEW_RATE_TABLE[sSr]);
    printf("  TOFF   = %d  -> ITRIP Off-Zeit: %s\n", toff, TOFF_TABLE[toff]);
    printf("  S_MODE = %d  -> %s\n", sMode, S_MODE_TABLE[sMode]);
    printf("\n");

    uint8_t config4 = readRegister(REG_CONFIG4);
    uint8_t ocpSel  = (config4 >> 3) & 0x03;
    uint8_t tocpSel = (config4 >> 6) & 0x03;
    printf("CONFIG4 (0x0D) = 0x%02X\n", config4);
    printf("  OCP_SEL  = %d  -> Ueberstromschwelle: %s\n", ocpSel, OCP_SEL_TABLE[ocpSel]);
    printf("  TOCP_SEL = %d  -> Deglitch-Zeit: %s\n", tocpSel, TOCP_SEL_TABLE[tocpSel]);
    printBit("DRVOFF_SEL", config4, 2, "DRVOFF-Pin UND SPI-Bit muessen fuer Hi-Z beide aktiv sein (statt ODER)");
    printBit("EN_IN1_SEL", config4, 1, "EN/IN1-Pin UND SPI-Bit kombiniert per UND (statt ODER)");
    printBit("PH_IN2_SEL", config4, 0, "PH/IN2-Pin UND SPI-Bit kombiniert per UND (statt ODER)");
    printf("\n");

    uint8_t config1 = readRegister(REG_CONFIG1);
    uint8_t vmovSel = (config1 >> 5) & 0x03;
    printf("CONFIG1 (0x0A) = 0x%02X\n", config1);
    printBit("EN_OLA",       config1, 7, "Open-Load-Erkennung im ACTIVE-State aktiv");
    printf("  VMOV_SEL     = %d  -> VM-Ueberspannungsschwelle: %s\n", vmovSel, VMOV_SEL_TABLE[vmovSel]);
    printBit("SSC_DIS",      config1, 4, "Spread-Spectrum-Clocking deaktiviert");
    printBit("OCP_RETRY",    config1, 3, "OCP-Fault-Reaktion = RETRY (0 = LATCH)");
    printBit("TSD_RETRY",    config1, 2, "TSD-Fault-Reaktion = RETRY (0 = LATCH)");
    printBit("VMOV_RETRY",   config1, 1, "VMOV-Fault-Reaktion = RETRY (0 = LATCH)");
    printBit("OLA_RETRY",    config1, 0, "OLA-Fault-Reaktion = RETRY (0 = LATCH)");
    printf("\n");

    if ((faultSummary & 0x20) == 0) {
        printf("Kein aktiver Fault laut FAULT_SUMMARY (Bit FAULT=0).\n");
        printf("Falls nFAULT trotzdem auf 0 haengt: evtl. SPI_IN-Register\n");
        printf("gesperrt und OLP an nFAULT durchgeschleift (siehe DIAG-Doku),\n");
        printf("oder Register wurden vor dem CLR_FLT ausgelesen -> nochmal nach\n");
        printf("CLR_FLT-Kommando (Register 0x08, Bit7=1) pruefen.\n");
    } else {
        printf("Fault-Reaktion ist per Default RETRY (ausser explizit auf LATCH\n");
        printf("konfiguriert) - falls das Fault-Bit trotz Root-Cause-Behebung\n");
        printf("stehen bleibt, mit CLR_FLT (Register 0x08, Bit7=1) loeschen:\n");
        printf("  spiTransfer(REG_COMMAND, true, 0b10000000);\n");
    }

    return 0;
}
