#include "hitman3/gui/_sdl/saveinternal.h"
#include "hitman3/gui/_sdl/savestreamsdl.h"
#include "engine/mods/_sdl/modhooks.h"
#include "engine/serializerlib/crcstream.h"
#include <zlib.h>

namespace SaveStorage {

// --- In-memory input stream for ZEngineDataBase::LoadGame ---

class ZMemInputStream : public IInputStream {
public:
    ZMemInputStream(uint8 *pOwnedData, size_t lSize)
        : m_pData(pOwnedData), m_lSize(lSize), m_lPos(0)
    {
    }
    virtual ~ZMemInputStream()
    {
        SDL_free(m_pData);
    }
    virtual size_t Read(void *pDst, const size_t lSize)
    {
        if (!m_pData || m_lPos >= m_lSize || !lSize)
            return 0;
        const size_t lAvail = m_lSize - m_lPos;
        const size_t lCopy = lSize < lAvail ? lSize : lAvail;
        SDL_memcpy(pDst, m_pData + m_lPos, lCopy);
        m_lPos += lCopy;
        return lCopy;
    }

private:
    uint8 *m_pData;
    size_t m_lSize;
    size_t m_lPos;
};

// --- Base64 + zlib helpers for mid-mission save streams ---

static const char s_szBase64Table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *Base64Encode(const uint8 *pSrc, size_t lLen)
{
    const size_t lOutLen = ((lLen + 2) / 3) * 4;
    char *pOut = static_cast<char *>(SDL_malloc(lOutLen + 1));
    if (!pOut)
        return 0;
    size_t o = 0;
    for (size_t i = 0; i < lLen; i += 3) {
        const uint32 lA = pSrc[i];
        const uint32 lB = (i + 1 < lLen) ? pSrc[i + 1] : 0;
        const uint32 lC = (i + 2 < lLen) ? pSrc[i + 2] : 0;
        const uint32 lTriple = (lA << 16) | (lB << 8) | lC;
        pOut[o++] = s_szBase64Table[(lTriple >> 18) & 0x3f];
        pOut[o++] = s_szBase64Table[(lTriple >> 12) & 0x3f];
        pOut[o++] = (i + 1 < lLen) ? s_szBase64Table[(lTriple >> 6) & 0x3f] : '=';
        pOut[o++] = (i + 2 < lLen) ? s_szBase64Table[lTriple & 0x3f] : '=';
    }
    pOut[o] = 0;
    return pOut;
}

static int32 Base64Digit(unsigned char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return 26 + (c - 'a');
    if (c >= '0' && c <= '9')
        return 52 + (c - '0');
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

static uint8 *Base64Decode(const char *pszSrc, size_t *plOutLen)
{
    *plOutLen = 0;
    if (!pszSrc)
        return 0;
    const size_t lInLen = SDL_strlen(pszSrc);
    if (lInLen > static_cast<size_t>(OBM_PROFILE_MAX_FILE_SIZE))
        return 0;
    if (lInLen == 0)
        return static_cast<uint8 *>(SDL_malloc(1));
    const size_t lOutCap = (lInLen / 4) * 3 + 4;
    uint8 *pOut = static_cast<uint8 *>(SDL_malloc(lOutCap));
    if (!pOut)
        return 0;
    size_t o = 0;
    uint32 lBuf = 0;
    int32 lBits = 0;
    for (size_t i = 0; i < lInLen; i++) {
        const unsigned char c = static_cast<unsigned char>(pszSrc[i]);
        if (c == '=' || c == ' ' || c == '\r' || c == '\n' || c == '\t')
            continue;
        const int32 lVal = Base64Digit(c);
        if (lVal < 0) {
            SDL_free(pOut);
            return 0;
        }
        lBuf = (lBuf << 6) | static_cast<uint32>(lVal);
        lBits += 6;
        if (lBits >= 8) {
            lBits -= 8;
            if (o >= lOutCap) {
                SDL_free(pOut);
                return 0;
            }
            pOut[o++] = static_cast<uint8>((lBuf >> lBits) & 0xff);
        }
    }
    *plOutLen = o;
    return pOut;
}

static char *CompressToBase64(const void *pSrc, size_t lSrcSize)
{
    uLongf lBound = compressBound(static_cast<uLong>(lSrcSize));
    uint8 *pComp = static_cast<uint8 *>(SDL_malloc(lBound));
    if (!pComp)
        return 0;
    uLongf lCompLen = lBound;
    int lRes = compress2(pComp, &lCompLen, static_cast<const Bytef *>(pSrc), static_cast<uLong>(lSrcSize), Z_DEFAULT_COMPRESSION);
    if (lRes != Z_OK) {
        SDL_free(pComp);
        return 0;
    }
    char *pszB64 = Base64Encode(pComp, static_cast<size_t>(lCompLen));
    SDL_free(pComp);
    return pszB64;
}

// Whether DecompressFromBase64 will accept streams of these sizes: a save the
// reader would refuse must not be written in place of a good one.
bool SaveStreamSizesReadable(const char *pszWhat, size_t lControlSize, size_t lDataSize)
{
    if (lControlSize > 0 && lControlSize <= static_cast<size_t>(OBM_SAVE_MAX_STREAM_SIZE) && lDataSize > 0 &&
        lDataSize <= static_cast<size_t>(OBM_SAVE_MAX_STREAM_SIZE))
        return true;
    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s: refusing to write %llu control and %llu data bytes (each stream holds 1 to %d bytes)",
        pszWhat, static_cast<unsigned long long>(lControlSize), static_cast<unsigned long long>(lDataSize), OBM_SAVE_MAX_STREAM_SIZE);
    return false;
}

static uint8 *DecompressFromBase64(const char *pszB64, size_t lExpectedSize, size_t *plActualSize)
{
    *plActualSize = 0;
    if (!pszB64 || lExpectedSize == 0 || lExpectedSize > static_cast<size_t>(OBM_SAVE_MAX_STREAM_SIZE))
        return 0;
    size_t lCompLen = 0;
    uint8 *pComp = Base64Decode(pszB64, &lCompLen);
    if (!pComp || lCompLen == 0 || lCompLen > static_cast<size_t>(OBM_PROFILE_MAX_FILE_SIZE)) {
        SDL_free(pComp);
        return 0;
    }
    uint8 *pOut = static_cast<uint8 *>(SDL_malloc(lExpectedSize));
    if (!pOut) {
        SDL_free(pComp);
        return 0;
    }
    uLongf lOutLen = static_cast<uLongf>(lExpectedSize);
    int lRes = uncompress(pOut, &lOutLen, pComp, static_cast<uLong>(lCompLen));
    SDL_free(pComp);
    if (lRes != Z_OK || static_cast<size_t>(lOutLen) != lExpectedSize) {
        SDL_free(pOut);
        return 0;
    }
    *plActualSize = static_cast<size_t>(lOutLen);
    return pOut;
}

static void WriteModData(SModJson *pEntry)
{
    char *pszText = nullptr;
    if (!PortModSaveDataText(pszText)) {
        pEntry->bIncomplete = true;
        return;
    }
    char *pszB64 = pszText ? CompressToBase64(pszText, SDL_strlen(pszText)) : 0;
    if (pszText && !pszB64)
        pEntry->bIncomplete = true;
    if (pszB64) {
        SaveSet(pEntry, "mod_data_size", ModJsonNewNumber(static_cast<double>(SDL_strlen(pszText))));
        SaveSet(pEntry, "mod_data_zlib_b64", ModJsonNewString(pszB64));
    }
    SDL_free(pszB64);
    SDL_free(pszText);
}

SModJson *EncodeSaveStreams(const void *control, size_t controlSize, const void *data, size_t dataSize)
{
    char *ctrl = CompressToBase64(control, controlSize);
    char *body = CompressToBase64(data, dataSize);
    SModJson *entry = ctrl && body ? ModJsonNewObject() : nullptr;
    if (entry) {
        WriteModData(entry);
        SaveSet(entry, "control_size", ModJsonNewNumber(static_cast<double>(controlSize)));
        SaveSet(entry, "data_size", ModJsonNewNumber(static_cast<double>(dataSize)));
        SaveSet(entry, "control_zlib_b64", ModJsonNewString(ctrl));
        SaveSet(entry, "data_zlib_b64", ModJsonNewString(body));
    }
    SDL_free(ctrl);
    SDL_free(body);
    return entry;
}

// Own the decoded bytes outside the game heap across NukeAndRestart.
// The two streams must come from the same document even if the file changes.
struct PendingSave {
    uint8 *bytes[2];
    size_t sizes[2];
    SModJson *mods;
    int32 slot;
};
static PendingSave s_Pending;

void ClearSaveStreams()
{
    SDL_free(s_Pending.bytes[0]);
    SDL_free(s_Pending.bytes[1]);
    ModJsonFree(s_Pending.mods);
    SDL_zero(s_Pending);
}

static bool ValidBlocks(const uint8 *bytes, size_t size)
{
    const size_t payload = SCRCBlock::CRC_DATA_SIZE;
    const size_t block = payload + 2 * sizeof(uint32);
    if (!bytes || !size || size % block)
        return false;
    while (size) {
        uint32 expected, used;
        SDL_memcpy(&expected, bytes, sizeof(expected));
        SDL_memcpy(&used, bytes + block - sizeof(used), sizeof(used));
        if (used > payload || (used < payload) != (size == block) ||
            crc32(0, bytes + sizeof(expected), block - sizeof(expected)) != expected)
            return false;
        bytes += block;
        size -= block;
    }
    return true;
}

bool PrepareSaveStreams(const SModJson *entry, int32 slot)
{
    ClearSaveStreams();
    const size_t control = JsonReadU32(entry, "control_size", 0);
    const size_t data = JsonReadU32(entry, "data_size", 0);
    if (!SaveStreamsFitLoadBuffers(control, data))
        return false;
    s_Pending.slot = slot;
    for (int i = 0; i < 2; ++i) {
        const char *encoded = ModJsonString(entry, i ? "data_zlib_b64" : "control_zlib_b64", "");
        s_Pending.bytes[i] = DecompressFromBase64(encoded, i ? data : control, &s_Pending.sizes[i]);
        if (!ValidBlocks(s_Pending.bytes[i], s_Pending.sizes[i])) {
            ClearSaveStreams();
            return false;
        }
    }
    if (ModJsonGet(entry, "mod_data_size") || ModJsonGet(entry, "mod_data_zlib_b64")) {
        size_t size = 0;
        char *text = reinterpret_cast<char *>(DecompressFromBase64(ModJsonString(entry, "mod_data_zlib_b64", ""),
            JsonReadU32(entry, "mod_data_size", 0), &size));
        SModJson *mods = text ? ModJsonParse(text, size) : nullptr;
        SDL_free(text);
        s_Pending.mods = mods;
        bool valid = mods && mods->eType == MOD_JSON_OBJECT;
        for (uint32 i = 0; valid && i < mods->lCount; ++i)
            valid = mods->pMembers[i].pValue->eType == MOD_JSON_STRING;
        if (!valid) {
            ClearSaveStreams();
            return false;
        }
    }
    return true;
}

IInputStream *TakeSaveStream(int32 slot, bool data)
{
    uint8 *bytes = s_Pending.bytes[data];
    if (!bytes || slot != s_Pending.slot)
        return nullptr;
    s_Pending.bytes[data] = nullptr;
    if (!data) {
        PortModOnGameLoading(slot, s_Pending.mods);
        s_Pending.mods = nullptr;
    }
    return new ZMemInputStream(bytes, s_Pending.sizes[data]);
}

} // namespace SaveStorage
