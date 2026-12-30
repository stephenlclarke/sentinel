#include "charger.h"
#include <cassert>
#include <cstring>

struct Charger {
    enum Status { CHARGE_STATE_NO_CHARGE, CHARGE_STATE_PRE_CHARGE, CHARGE_STATE_FAST_CHARGE,
                  CHARGE_STATE_DONE, Fault };
    Status state = CHARGE_STATE_NO_CHARGE;
    bool enabled = false;
    bool usb = false;
    int failedStep = 0;
    unsigned voltage = 0, precharge = 0, current = 0;

    bool enableMeasure() const { return failedStep != 1; }
    bool setChargeTargetVoltage(unsigned value) { voltage = value; return failedStep != 2; }
    bool setPrechargeCurr(unsigned value) { precharge = value; return failedStep != 3; }
    bool setChargerConstantCurr(unsigned value) { current = value; return failedStep != 4; }
    unsigned getChargeTargetVoltage() const { return failedStep == 5 ? 0 : voltage; }
    unsigned getPrechargeCurr() const { return failedStep == 6 ? 0 : precharge; }
    unsigned getChargerConstantCurr() const { return failedStep == 7 ? 0 : current; }
    void enableCharge() { enabled = failedStep != 8; }
    bool isEnableCharge() const { return enabled; }
    Status chargeStatus() const { return state; }
    bool isVbusIn() const { return usb; }
};

int main() {
    for (int step = 1; step <= 8; ++step) {
        Charger rejected;
        rejected.failedStep = step;
        assert(!watch::configureCharging(rejected));
        assert(!rejected.enabled);
        assert(std::strcmp(watch::powerState(rejected), "Check charger") == 0);
    }
    Charger chip;
    assert(watch::configureCharging(chip));
    assert(chip.enabled && chip.voltage == 4208 && chip.precharge == 64 && chip.current == 832);
    assert(std::strcmp(watch::powerState(chip), "Battery") == 0);
    chip.usb = true;
    assert(std::strcmp(watch::powerState(chip), "USB power") == 0);
    chip.state = Charger::CHARGE_STATE_PRE_CHARGE;
    assert(std::strcmp(watch::powerState(chip), "Charging") == 0);
    chip.state = Charger::CHARGE_STATE_FAST_CHARGE;
    assert(std::strcmp(watch::powerState(chip), "Charging") == 0);
    chip.state = Charger::CHARGE_STATE_DONE;
    assert(std::strcmp(watch::powerState(chip), "Charge complete") == 0);
    chip.state = Charger::Fault;
    assert(std::strcmp(watch::powerState(chip), "Check charger") == 0);
}
