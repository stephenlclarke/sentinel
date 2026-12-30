#include <Arduino.h>
#include <LilyGo_AMOLED.h>
#include <LV_Helper.h>
#include "charger.h"
#include "scanner.h"

namespace watch {
namespace radio {
bool init();
}
}

namespace {
LilyGo_Class board;
watch::Scanner scanner;
bool displayReady;
bool chargerReady;
const char *power = "Check charger";
}

void setup() {
    if (!board.beginAMOLED_191_SPI() || board.getBoardID() != LILYGO_AMOLED_191_SPI) return;
    chargerReady = board.BQ.getChipID() == BQ25896_DEV_REV && watch::configureCharging(board.BQ);
    board.setRotation(0);
    board.setBrightness(145);
    beginLvglHelper(board);
    watch::initDisplay(false);
    displayReady = true;
    if (!watch::radio::init()) scanner.offline();
}

void loop() {
    if (!displayReady) {
        delay(500);
        return;
    }
    static uint32_t lastDraw, lastPower;
    const auto ms = millis();
    const uint32_t now = esp_timer_get_time() / 1000000;
    lv_timer_handler();
    const auto phase = scanner.phase;
    const auto action = watch::takeAction();
    scanner.tick(now, action);
    if (!lastPower || ms - lastPower >= 3000) {
        if (chargerReady) power = watch::powerState(board.BQ);
        lastPower = ms;
    }
    if (!lastDraw || ms - lastDraw >= 150 || phase != scanner.phase || action != watch::Action::None) {
        scanner.render(now, power);
        lastDraw = ms;
    }
    delay(5);
}
