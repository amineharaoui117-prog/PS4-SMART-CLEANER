#include "controller.h"
#include <string.h>
Controller::Controller() : pad(-1), userID(-1), previousButtons(0), currentButtons(0), candidateButtons(0), candidateSamples(0) {
    memset(&padData, 0, sizeof(padData));
}
Controller::~Controller() {
    if (pad >= 0) { scePadClose(pad); pad = -1; }
}
bool Controller::Init(int controllerUserID) {
    if (scePadInit() != 0) return false;
    if (controllerUserID < 0) {
        OrbisUserServiceInitializeParams params = {};
        params.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
        sceUserServiceInitialize(&params);
        if (sceUserServiceGetInitialUser(&userID) != 0 || userID < 0) return false;
    } else {
        userID = controllerUserID;
    }
    pad = scePadOpen(userID, 0, 0, NULL);
    if (pad < 0) return false;
    previousButtons = currentButtons = candidateButtons = 0;
    candidateSamples = 0;
    memset(&padData, 0, sizeof(padData));
    return true;
}
bool Controller::Poll() {
    if (pad < 0) return false;
    OrbisPadData next = {};
    const int result = scePadReadState(pad, &next);
    if (result != 0) {
        /* A transient read failure must not look like a release followed by
           a fresh press on the next frame. Keep the last stable button state. */
        candidateSamples = 0;
        memset(&padData, 0, sizeof(padData));
        return false;
    }
    padData = next;
    if (next.buttons == candidateButtons) {
        if (candidateSamples < 2) ++candidateSamples;
    } else {
        candidateButtons = next.buttons;
        candidateSamples = 1;
    }
    /* Require two matching reads before accepting a new state. This filters
       noisy transitions while preserving one event per physical press. */
    if (candidateSamples >= 2 && currentButtons != candidateButtons) {
        previousButtons = currentButtons;
        currentButtons = candidateButtons;
    }
    return true;
}
bool Controller::CheckButtonsPressed(uint32_t mask) const {
    return (currentButtons & mask) != 0 && (previousButtons & mask) == 0;
}
bool Controller::TrianglePressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_TRIANGLE); }
bool Controller::CirclePressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_CIRCLE); }
bool Controller::XPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_CROSS); }
bool Controller::SquarePressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_SQUARE); }
bool Controller::L1Pressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_L1); }
bool Controller::L2Pressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_L2); }
bool Controller::R1Pressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_R1); }
bool Controller::R2Pressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_R2); }
bool Controller::L3Pressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_L3); }
bool Controller::R3Pressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_R3); }
bool Controller::StartPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_OPTIONS); }
bool Controller::DpadUpPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_UP); }
bool Controller::DpadRightPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_RIGHT); }
bool Controller::DpadDownPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_DOWN); }
bool Controller::DpadLeftPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_LEFT); }
bool Controller::TouchpadPressed() const { return CheckButtonsPressed(ORBIS_PAD_BUTTON_TOUCH_PAD); }
