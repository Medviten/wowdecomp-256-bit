#include "WoW/Source/Ui/Garrison.h"
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"
#include <cstring>
#include <string>
#include <vector>

// Custom: the whole file (WHE F-182), from Kalibros's Extensions/Garrison/src/Garrison.cpp without his Extension
// framework. One change: his client sent CMSG_HELLO first, which a server without the garrison (0x54A undefined)
// drops the connection for. Here nothing is sent until the server has sent SMSG_STATE (the module does at login).

namespace {
constexpr uint32_t CMSG_HELLO = 0x54A;
constexpr uint32_t SMSG_STATE = 0x54B;
constexpr uint32_t CMSG_ACTION = 0x54C;
constexpr uint32_t MaxState = 1u << 20;

CVar* s_enabled = nullptr;
bool s_serverSpoke = false;
std::string s_state;

bool Enabled() { return s_enabled && s_enabled->m_intValue != 0; }

class Writer {
public:
    template <typename T> Writer& Put(T value) {
        uint8_t raw[sizeof(T)];
        std::memcpy(raw, &value, sizeof(T)); // x86: already little-endian
        m_bytes.insert(m_bytes.end(), raw, raw + sizeof(T));
        return *this;
    }
    void Send(uint32_t opcode) {
        if (!Enabled() || !s_serverSpoke) return;
        CDataStore msg;
        msg.Put(opcode);
        if (!m_bytes.empty()) msg.PutData(m_bytes.data(), uint32_t(m_bytes.size()));
        msg.Finalize();
        ClientServices::Send2(&msg);
    }
private:
    std::vector<uint8_t> m_bytes;
};

int32_t ReceiveState(void*, NETMESSAGE, uint32_t, CDataStore* message) {
    if (!message || message->m_read > message->m_size) return 1;
    uint32_t size = message->m_size - message->m_read;
    if (size == 0 || size > MaxState || !message->FetchRead(message->m_read, size)) return 1;
    std::vector<char> bytes(size);
    message->GetData(bytes.data(), size);
    if (bytes.back() != '\0') return 1; // one NUL-terminated string
    s_serverSpoke = true;
    s_state.assign(bytes.data());
    if (Enabled()) FrameScript_SignalEvent(SCRIPT_EVENT_ESTERIA_GARRISON_STATE, nullptr);
    return 1;
}

int32_t Hello(lua_State*) {
    Writer().Send(CMSG_HELLO);
    return 0;
}

int32_t Action(lua_State* L) {
    uint8_t op = uint8_t(luaL_checknumber(L, 1));
    uint32_t a = uint32_t(luaL_optnumber(L, 2, 0));
    uint32_t b = uint32_t(luaL_optnumber(L, 3, 0));
    Writer().Put(op).Put(a).Put(b).Send(CMSG_ACTION);
    return 0;
}

int32_t GetState(lua_State* L) {
    lua_pushstring(L, Enabled() ? s_state.c_str() : "");
    return 1;
}

const FrameScript_Method s_ScriptFunctions[] = {
    { "EsteriaGarrison_Hello", &Hello },
    { "EsteriaGarrison_Action", &Action },
    { "EsteriaGarrison_GetState", &GetState },
};
}  // namespace

void CGGarrison::InitializeGame() {
    if (!s_enabled) {
        // 0x1: saved to Config.wtf. On by default: nothing is sent until a server with the garrison has spoken.
        s_enabled = CVar::Register("garrisonEnabled", "Draenor garrison window (needs a realm with the garrison on)", 0x1,
            "1", nullptr, CATEGORY_GAME, false, nullptr, false);
    }
    s_serverSpoke = false;
    s_state.clear();
    ClientServices::SetMessageHandler(static_cast<NETMESSAGE>(SMSG_STATE), ReceiveState, nullptr);
}

void CGGarrison::ShutdownGame() {
    ClientServices::ClearMessageHandler(static_cast<NETMESSAGE>(SMSG_STATE));
    s_serverSpoke = false;
    s_state.clear();
}

void GarrisonRegisterScriptFunctions() {
    for (const FrameScript_Method& method : s_ScriptFunctions) {
        FrameScript_RegisterFunction(method.m_name, method.m_method);
    }
}

void GarrisonUnregisterScriptFunctions() {
    for (const FrameScript_Method& method : s_ScriptFunctions) {
        FrameScript_UnregisterFunction(method.m_name);
    }
}
