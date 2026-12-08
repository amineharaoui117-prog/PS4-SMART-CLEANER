#ifndef PS4_SMART_CLEANER_CONTROLLER_H
#define PS4_SMART_CLEANER_CONTROLLER_H
#include <stdint.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
class Controller {
    int pad;
    int userID;
    uint32_t previousButtons;
    uint32_t currentButtons;
    uint32_t candidateButtons;
    unsigned int candidateSamples;
    OrbisPadData padData;
public:
    Controller();
    ~Controller();
    bool Init(int controllerUserID);
    bool Poll();
    bool CheckButtonsPressed(uint32_t stateToCheck) const;
    bool TrianglePressed() const;
    bool CirclePressed() const;
    bool XPressed() const;
    bool SquarePressed() const;
    bool L1Pressed() const;
    bool L2Pressed() const;
    bool R1Pressed() const;
    bool R2Pressed() const;
    bool L3Pressed() const;
    bool R3Pressed() const;
    bool StartPressed() const;
    bool DpadUpPressed() const;
    bool DpadRightPressed() const;
    bool DpadDownPressed() const;
    bool DpadLeftPressed() const;
    bool TouchpadPressed() const;
};
#endif
