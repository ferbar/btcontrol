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
// Compile:  g++ -o drv8244s_init drv8244s_init.cpp -lwiringPi
// Aufruf:   sudo ./drv8244s_init   (SPI muss in raspi-config aktiviert sein,
//                                         CE1 -> /dev/spidev0.1)

#include <cstdio>
#include <cstdint>
#include <wiringPi.h>
#include <wiringPiSPI.h>
#include <stdlib.h>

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
    if(deviceId==0x42) {
        spiTransfer(REG_COMMAND, true, 0b10000000); // CLR_FLT
        uint8_t faultSummary = readRegister(REG_FAULT_SUMMARY);
        printf("FAULT_SUMMARY (0x01) = 0x%02X\n", faultSummary);
        if(faultSummary && (1 << 5)) {
            printf("Error: fault==true\n");
        } else {
            printf("ok: fault==false\n");
        }
        uint8_t status1 = readRegister(REG_STATUS1);
        printf("STATUS1 (0x02) = 0x%02X\n", status1);
        if(status1 && (1 << 4)) {
            printf("ok: active\n");
        } else {
            printf("error: not active\n");
        }
        // CONFIG3 (0x0C): TOFF[7:6] | N/A[5] | S_SR[4:2] | Spare[1:0]
// Aktuell bei euch: TOFF=01, S_SR=000, S_MODE-Bits sind hier NICHT mehr in CONFIG3 relevant fuer Spare
// -> S_SR auf 4 (100b) = 17 V/us setzen (liegt in eurem 10-20 V/us Zielfenster), TOFF bleibt 01

// 1) CONFIG-Register sicher entsperren (REG_LOCK = 00b = unlock, SPI_IN bleibt gesperrt)
spiTransfer(REG_COMMAND, true, 0b00001000);

// 2) S_SR = 100b (17 V/us) schreiben, TOFF (01) unveraendert mitschreiben
spiTransfer(REG_CONFIG3, true, 0b01010000);

// 3) Optional: CONFIG-Register wieder sperren (REG_LOCK = 10b = lock)
spiTransfer(REG_COMMAND, true, 0b00001010);

// 4) Kontrolle
uint8_t check = readRegister(REG_CONFIG3);
printf("CONFIG3 nach Schreiben = 0x%02X (S_SR == %03b erwartet: 100)\n", check, (check >> 2) & 0x07);

// CONFIG2 (0x0B): SPARE[7] | S_DIAG[6:5] | N/A[4:3] | S_ITRIP[2:0]
// Read-Modify-Write, damit S_DIAG nicht ueberschrieben wird
uint8_t config2 = readRegister(REG_CONFIG2);
uint8_t sItripNew = 0b110;  // ~3.8A bei RIPROPI=3.3kOhm, AIPROPI=4750 (VQFN-HR)
config2 = (config2 & 0b11111000) | sItripNew;

spiTransfer(REG_COMMAND, true, 0b00001000);  // CONFIG-Register entsperren (REG_LOCK=00b)
spiTransfer(REG_CONFIG2, true, config2);
spiTransfer(REG_COMMAND, true, 0b00001010);  // wieder sperren (REG_LOCK=10b)

check = readRegister(REG_CONFIG2);
printf("CONFIG2 nach Schreiben = 0x%02X (S_ITRIP == %03b erwartet: 110)\n", check, check & 0x07);

    } else {
        fprintf(stderr, "error DRV8244s nicht gefunden\n");
        exit(1);
    }

    return 0;
}
