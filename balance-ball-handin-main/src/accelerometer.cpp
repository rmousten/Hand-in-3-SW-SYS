#include <cstdint>
#include <cstring>
#include <thread>
#include <iostream>
#include <algorithm>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include "broker.hpp"
#include "accelerometer.hpp"

// Initialiser SPI-bussen
void Accelerometer::initSPI(std::string path_name) {
    uint8_t mode = SPI_MODE_0;
    uint8_t bits = SPI_BITS_PER_WORD;
    uint32_t speed = SPI_SPEED;

    // Åbn spidev-noden (open() kræver en c-streng)
    fd = open(path_name.c_str(), O_RDWR);
    if (fd < 0) {
        perror("Accelerometer: kunne ikke åbne spidev");
        return;
    }
    // Sæt SPI-mode, bits pr. ord og hastighed
    if (ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0)
        perror("Accelerometer: kunne ikke sætte SPI-mode");
    if (ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0)
        perror("Accelerometer: kunne ikke sætte bits pr. ord");
    if (ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed) < 0)
        perror("Accelerometer: kunne ikke sætte SPI-hastighed");
}

// Læs fra register
int Accelerometer::readReg(uint8_t reg, uint8_t nbytes) {
    uint8_t txBuf[MAXBUFSIZE + 1] = {0};
    uint8_t rxBuf[MAXBUFSIZE + 1] = {0};

    txBuf[0] = reg | BMI160_READ_BIT;   // MSB = 1 betyder læsning

    memset(tx, 0, sizeof(tx));
    tx[0].tx_buf = (unsigned long)txBuf;
    tx[0].rx_buf = (unsigned long)rxBuf;
    tx[0].len = nbytes + 1;              // Adressebyte + databytes
    tx[0].speed_hz = SPI_SPEED;
    tx[0].bits_per_word = SPI_BITS_PER_WORD;

    int ret = ioctl(fd, SPI_IOC_MESSAGE(1), tx);
    if (ret < 0) {
        perror("Accelerometer: readReg fejlede");
        return ret;
    }

    // Første modtagne byte er en dummy-byte (sendt mens adressen blev sendt)
    for (int i = 0; i < nbytes; i++)
        buffer[i] = rxBuf[i + 1];

    return ret;
}

// Skriv til register
int Accelerometer::writeReg(uint8_t reg, uint8_t data) {
    uint8_t txBuf[2] = { (uint8_t)(reg & 0x7F), data };   // MSB = 0 betyder skrivning

    memset(tx, 0, sizeof(tx));
    tx[0].tx_buf = (unsigned long)txBuf;
    tx[0].rx_buf = 0;
    tx[0].len = 2;
    tx[0].speed_hz = SPI_SPEED;
    tx[0].bits_per_word = SPI_BITS_PER_WORD;

    int ret = ioctl(fd, SPI_IOC_MESSAGE(1), tx);
    if (ret < 0)
        perror("Accelerometer: writeReg fejlede");
    return ret;
}

// Tænd accelerometeret
void Accelerometer::startAccel(void) {
    // Dummy-læsning: en stigende flanke på CSB skifter BMI160 til SPI-mode
    readReg(0x7F, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));

    // Sæt accelerometeret i normal mode (0x11, datablad s. 86)
    writeReg(BMI160_CMD_REG, 0x11);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

// Tjek om der er nye accelerometerdata
bool Accelerometer::isAccelDataAvailable(void) {
    readReg(BMI160_STATUS_REG, 1);
    return (buffer[0] & 0x80) != 0;     // Bit 7: data klar (datablad s. 54)
}

// Læs accelerometerdata (6 bytes)
void Accelerometer::readAccel(void) {
    readReg(BMI160_ACCEL_REG, 6);       // x_lsb, x_msb, y_lsb, y_msb, z_lsb, z_msb
}

Accelerometer::Accelerometer(std::string path_name)
{
    // Initialiser SPI og start accelerometeret
    initSPI(path_name);
    startAccel();

    isActive = true;
}

Accelerometer::~Accelerometer()
{
    isActive = false;
    // Luk fildeskriptoren
    if (fd >= 0)
        close(fd);
}

void Accelerometer::accelerometerThread()
{
    while (isActive)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));

        // Vent på data - sov 100 us mellem hvert tjek for at undgå busy waiting
        while (!isAccelDataAvailable())
        {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }

        // Læs accelerationen
        readAccel();

        // Saml to bytes til int16_t og omregn til g
        double ax = (double)(((int16_t)(buffer[1] << 8 | buffer[0])) / BMI160_ACCEL_SENS);
        double ay = (double)(((int16_t)(buffer[3] << 8 | buffer[2])) / BMI160_ACCEL_SENS);
        double az = (double)(((int16_t)(buffer[5] << 8 | buffer[4])) / BMI160_ACCEL_SENS);

        // Kod data, opret besked med topic "accl" og publicér
        auto msg = std::make_unique<Message>("accl", Message::encodeAccelerometerData(ax, ay, az));
        Broker::getInstance().publish(std::move(msg));
    }
}
