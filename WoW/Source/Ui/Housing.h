#ifndef WOW_SOURCE_UI_HOUSING_H
#define WOW_SOURCE_UI_HOUSING_H

// Custom: Kalibros's Esteria player housing (WHE F-181), the client side of mod-esteria-housing's messages
// (Net/Types.h 0x537-0x543, layouts in HousingWire.h) and the EsteriaHousing_* Lua API that WHE-common's
// EsteriaHousing addon uses. docs/housing-port-plan.md.

class CGHousing {
    public:
    static void InitializeGame();
    static void ShutdownGame();
    static void LeaveWorld();
    // After the world draws, with the world camera still set: the placement handles
    static void RenderWorld();
};

void HousingRegisterScriptFunctions();
void HousingUnregisterScriptFunctions();

#endif
