#ifndef WOW_SOURCE_DB_REC_RESEARCHPROJECTREC_H
#define WOW_SOURCE_DB_REC_RESEARCHPROJECTREC_H

#include <cstddef>
#include <cstdint>

class SFileImpl;

// Custom: a Cataclysm (4.0.6a) table the 3.3.5a client lacks, for Archaeology (WHE F-150, see Ui/Archaeology.h).
// Loaded only when a patch has it (ClientDBInitialize); in the layout DBCTool-256-bit writes, single strings.
class ResearchProjectRec {
    public:
    static const int32_t s_numColumns = 9;
    static const int32_t s_rowSize = 36;
    static const bool s_generatedID = false;

    /* 0000 */ int32_t m_id;
    /* 0004 */ const char* m_name;
    /* 0008 */ const char* m_description;
    /* 000C */ int32_t m_rarity;
    /* 0010 */ int32_t m_researchBranchID;
    /* 0014 */ int32_t m_spellID;
    /* 0018 */ int32_t m_numSockets;
    /* 001C */ const char* m_texture;
    /* 0020 */ int32_t m_requiredWeight;

    ResearchProjectRec();
    ~ResearchProjectRec();
    static const char* GetFilename();
    bool Read(SFileImpl* file, const char* stringBuffer);
};

#endif
