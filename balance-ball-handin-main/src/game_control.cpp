#include <thread>
#include <iostream>
#include "display.hpp"
#include "bitmaps.hpp"
#include "message.hpp"
#include "broker.hpp"
#include "game_control.hpp"
#include "game_state.hpp"


static const int ballCenterPosX = 64;
static const int ballCenterPosY = 16;

// Skærm 128x32 og bold 8x8 giver de gyldige positioner for boldens øverste venstre hjørne
static const int minX = 0, maxX = 128 - 8;
static const int minY = 0, maxY = 32 - 8;
static const double hys = 0.25;   // Hysterese i g

GameControl::GameControl(Display& display) : display(&display) {
    gameState.ball_x = ballCenterPosX;
    gameState.ball_y = ballCenterPosY;
    gameState.score = 0;
    display.drawDisplay(gameState);
}

void GameControl::handleAccelerometer(const std::string& data) {
    const int speed = 4;
    double x, y, z;
    std::string value;



    // Afkod beskeden til x, y og z
    Message::decodeAccelerometerData(data, &x, &y, &z);

    // Flyt bolden efter tabellen i opgaven
    if (y > hys)  gameState.ball_x -= speed;   // Hældning til venstre
    if (y < -hys) gameState.ball_x += speed;   // Hældning til højre
    if (x > hys)  gameState.ball_y -= speed;   // Hældning fremad
    if (x < -hys) gameState.ball_y += speed;   // Hældning bagud

    // Hold bolden inden for skærmen
    gameState.ball_x = std::clamp(gameState.ball_x, minX, maxX);
    gameState.ball_y = std::clamp(gameState.ball_y, minY, maxY);

    // Opdater score - værdier under hysteresen tæller ikke, så vandret giver ingen point
    double ax = std::abs(x) < hys ? 0.0 : x;
    double ay = std::abs(y) < hys ? 0.0 : y;
    gameState.score += (std::abs(ax) + std::abs(ay)) * 100;


    // Check om bolden er indenfor skærmgrænsen og initialiser value
    if (gameState.ball_x >= maxX || gameState.ball_x <= minX || 
        gameState.ball_y <= minY || gameState.ball_y >= maxY) {
        value = "1"; 
    } else {
        value = "0";
    }

    // Publish en besked med "boundary" som topic og value
    auto msg = std::make_unique<Message>("boundary", value);
    Broker::getInstance().publish(std::move(msg));  
    

    // Opdater displayet
    display->drawDisplay(gameState);

}

void GameControl::handleButton(const std::string& data) {
    int gpio, value;

    Message::decodeButtonData(data, &gpio, &value);
    if (value == 0) 
    {
        std::cout << "RESET" << std::endl;
        // Centrér bolden og nulstil scoren
        gameState.ball_x = ballCenterPosX;
        gameState.ball_y = ballCenterPosY;
        gameState.score = 0;
        display->drawDisplay(gameState);
    }
}


void GameControl::handleBoundary(const std::string& data) {
    // hvis bolden er udenfor skærmgrænsen, træk 1000 fra gamescoren
    if (data == "1")
        gameState.score -= 1000;    
}



void GameControl::onMessage(const Message& msg){

    if (msg.topic.compare("btn") == 0)
        handleButton(msg.data);
    else if (msg.topic.compare("accl") == 0)
        handleAccelerometer(msg.data);
    else if (msg.topic.compare("boundary") == 0)
        handleBoundary(msg.data);
}