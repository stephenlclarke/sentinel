#pragma once

namespace watch {

// Below the MakerFocus 3000 mAh cell's 0.2 C and 4.2 V targets.
template <class Charger>
bool configureCharging(Charger &chip) {
    constexpr unsigned targetMv = 4176, prechargeMa = 64, chargeMa = 512, terminationMa = 128;
    // beginAMOLED_191_SPI disables charging. Do not enable after a failed write/read.
    if (!chip.enableMeasure() || !chip.setChargeTargetVoltage(targetMv) ||
        !chip.setPrechargeCurr(prechargeMa) || !chip.setChargerConstantCurr(chargeMa) ||
        !chip.setTerminationCurr(terminationMa) || chip.getTerminationCurr() != terminationMa ||
        chip.getChargeTargetVoltage() != targetMv || chip.getPrechargeCurr() != prechargeMa ||
        chip.getChargerConstantCurr() != chargeMa) return false;
    chip.enableChargingTermination();
    if (!chip.isEnableChargingTermination()) return false;
    chip.enableCharge();
    return chip.isEnableCharge();
}

template <class Charger>
const char *powerState(Charger &chip) {
    if (!chip.isEnableCharge()) return "Check charger";
    switch (chip.chargeStatus()) {
        case Charger::CHARGE_STATE_FAST_CHARGE:
        case Charger::CHARGE_STATE_PRE_CHARGE: return "Charging";
        case Charger::CHARGE_STATE_DONE: return "Charge complete";
        case Charger::CHARGE_STATE_NO_CHARGE: return chip.isVbusIn() ? "USB power" : "Battery";
        default: return "Check charger";
    }
}

}  // namespace watch
