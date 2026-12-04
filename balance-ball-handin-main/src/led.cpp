#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include "led.hpp"

Led::Led(std::string path_name)
{
    fd = open(path_name.c_str(), O_WRONLY);
    if (fd < 0)
        perror("Led: open failed");
}

Led::~Led()
{
    if (fd >= 0)
        close(fd);
}

void Led::on()
{
    char val = '1';
    if (write(fd, &val, sizeof(val)) < 0)
        perror("Led: write failed");
}

void Led::off()
{
    char val = '0';
    if (write(fd, &val, sizeof(val)) < 0)
        perror("Led: write failed");
}

void Led::onMessage(const Message &msg)
{
    if (msg.topic.compare("boundary") == 0)
    {
        if (msg.data == "1")
            on();
        else if (msg.data == "0")
            off();
    }
}
