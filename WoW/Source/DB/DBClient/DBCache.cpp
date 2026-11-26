#include "DBCache.h"
#include <cstring>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Os/OsFile.h"
#include "Engine/Source/Storm/H/storm.h"
#include "WoW/Source/Client.h"
#include "WoW/Source/Game/GameClient/WardenClient.h"

// INLINED
HASHKEY_INT::HASHKEY_INT() {
}

// INLINED
HASHKEY_INT::HASHKEY_INT(int32_t key) {
}

// INLINED
bool HASHKEY_INT::operator==(const HASHKEY_INT& key) {
    return true;
}

// INLINED
void DBCacheReadKey(CDataStore& msg, int32_t& key) {
    msg.Get(reinterpret_cast<uint32_t&>(key));
}

// INLINED
void DBCacheReadKey(CDataStore& msg, uint64_t& key) {
    msg.Get(key);
}

// INLINED
void DBCacheReadKey(CDataStore& msg, CWardenKey& key) {
    msg >> key;
}

// INLINED
void DBCacheWriteKey(CDataStore& msg, int32_t key) {
    msg.Put(static_cast<uint32_t>(key));
}

// INLINED
void DBCacheWriteKey(CDataStore& msg, uint64_t key) {
    msg.Put(key);
}

// INLINED
void DBCacheWriteKey(CDataStore& msg, const CWardenKey& key) {
    msg << key;
}

// INLINED
bool DBCacheIsNullKey(int32_t key) {
    return !key;
}

// INLINED
bool DBCacheIsNullKey(uint64_t key) {
    return !key;
}

// INLINED
bool DBCacheIsNullKey(const CWardenKey& key) {
    for (uint32_t i = 0; i < sizeof(key.m_key); i++) {
        if (key.m_key[i]) {
            return false;
        }
    }

    return true;
}

// INLINED
uint32_t DBCacheHashKey(const CWardenKey& key) {
    return key.Hash();
}

// VERIFY: 83de7174 auto
// OFFSET: 0x00668720
CWardenKey& CWardenKey::operator=(const CWardenKey& key) {
    memcpy(this->m_key, key.m_key, sizeof(this->m_key));
    return *this;
}

// VERIFY: e229b1b1 manual
// OFFSET: 0x00668750
bool CWardenKey::operator==(const CWardenKey& key) {
    return memcmp(this->m_key, key.m_key, sizeof(this->m_key)) == 0;
}

// VERIFY: 92f182cb auto
// OFFSET: 0x00668800
uint32_t CWardenKey::Hash() const {
    return (this->m_key[12] << 24 | this->m_key[13] << 16 | this->m_key[14] << 8 | this->m_key[15]) & 0x7FFFFFFF;
}

// Custom: the realm whose caches are loaded, as a folder name (see DBCacheSetRealm)
static char s_cacheRealm[64];

// Custom: realm names may hold characters a folder name can't, so anything but letters, digits, '-' and '_' becomes '_'
static void DBCacheRealmFolder(const char* realm, char* folder, uint32_t size) {
    uint32_t i = 0;

    for (; realm && realm[i] && i + 1 < size; i++) {
        char c = realm[i];
        bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        folder[i] = keep ? c : '_';
    }

    folder[i] = '\0';
}

// Custom: true when the realm's caches are the ones in use
bool DBCacheIsRealm(const char* realm) {
    char folder[sizeof(s_cacheRealm)];
    DBCacheRealmFolder(realm, folder, sizeof(folder));
    return !SStrCmp(folder, s_cacheRealm, sizeof(folder));
}

// Custom: picks the realm folder GetCacheDirectory returns
void DBCacheSetRealm(const char* realm) {
    DBCacheRealmFolder(realm, s_cacheRealm, sizeof(s_cacheRealm));
}

// VERIFY: 8655bf5d auto
// OFFSET: 0x00667EF0
void GetCacheDirectory(char* path) {
    if (CheckDataFilesExist()) {
        SStrPrintf(path, 260, "Cache/%s/%s", "WDB", s_localeCode);
        OsCreateDirectory(path, 1);
    } else {
        SStrCopy(path, "WDB", 260);
        OsCreateDirectory(path, 1);
    }

    // Custom: each realm keeps its caches in a folder of its own, as one realm's records (e.g. a transport's path id)
    // can be wrong on another
    if (s_cacheRealm[0]) {
        char base[260];
        SStrCopy(base, path, sizeof(base));
        SStrPrintf(path, 260, "%s/%s", base, s_cacheRealm);
        OsCreateDirectory(path, 1);
    }
}

// Custom: see the clearCacheOnExit CVar in Client.cpp
bool DBCacheClearOnExit() {
    CVar* var = CVar::Lookup("clearCacheOnExit");
    return var && var->m_intValue != 0;
}
