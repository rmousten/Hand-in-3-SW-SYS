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
    if (write(fd, "1", 1) < 0)
        perror("Led: write failed");
}

void Led::off()
{
    if (write(fd, "0", 1) < 0)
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
