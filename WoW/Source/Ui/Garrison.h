#ifndef WOW_SOURCE_UI_GARRISON_H
#define WOW_SOURCE_UI_GARRISON_H

// Custom: Kalibros's Esteria Draenor garrison (WHE F-182), the client side of mod-esteria-garrison's messages
// (0x54A-0x54C) and the EsteriaGarrison_* Lua API that WHE-common's EsteriaGarrison addon uses. The server owns
// the rules and sends one text blob. docs/housing-port-plan.md.

class CGGarrison {
    public:
    static void InitializeGame();
    static void ShutdownGame();
};

void GarrisonRegisterScriptFunctions();
void GarrisonUnregisterScriptFunctions();

#endif
