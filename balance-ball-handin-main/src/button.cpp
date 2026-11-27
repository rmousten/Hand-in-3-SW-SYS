#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <thread>
#include <iostream>
#include "broker.hpp"
#include "button.hpp"

Button::Button(std::string path_name, int gpio) : gpio(gpio)
{
    // Åbn device-noden for knappen (lukkes igen i destruktoren - RAII)
    fd = open(path_name.c_str(), O_RDONLY);
    if (fd < 0)
        perror("Button: kunne ikke åbne device");

    isActive = true;
}

Button::~Button()
{
    isActive = false;
    // Luk fildeskriptoren
    if (fd >= 0)
        close(fd);
}

void Button::ButtonThread()
{
    char buf[8];
    while (isActive)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        // Læs knappens værdi fra device-noden med Posix read()
        memset(buf, 0, sizeof(buf));
        lseek(fd, 0, SEEK_SET);
        if (read(fd, buf, sizeof(buf) - 1) <= 0)
            continue;
        int value = atoi(buf);   // Aktiv lav: 0 = trykket

        // Opret besked med topic "btn" og send ejerskabet videre til brokeren
        auto msg = std::make_unique<Message>("btn", Message::encodeButtonData(gpio, value));
        Broker::getInstance().publish(std::move(msg));
    }
}
