#include "hitman3/gui/savegamefilestreamsps2.h"
#include "engine/system/_ps2/sysfileps2.h"
#include "openblood/crt.h"

extern "C" int sceMcSync(int mode, int *cmd, int *result);
extern "C" int sceMcGetDir(int port, int slot, const char *name, unsigned int flags, unsigned int maxent,
    sceMcTblGetDir *table);
extern "C" unsigned long crc32(unsigned long crc, const unsigned char *buf, unsigned int len);

// The memory card library requires its directory table on a 64-byte boundary.
enum { MC_DIRECTORY_ALIGNMENT = 0x40 };

// 0x003bc58c: ZMCOutputStreamPadCRC::ZMCOutputStreamPadCRC (76 bytes)
ZMCOutputStreamPadCRC::ZMCOutputStreamPadCRC(int iPort, int iSlot, const char *pszFileName)
    : ZMCOutputStream(iPort, iSlot, pszFileName) {
    m_iFileCRC = crc32(0, 0, 0);
}

// 0x003bc5d8: ZMCOutputStreamPadCRC::Write (88 bytes)
void ZMCOutputStreamPadCRC::Write(const void *address, const size_t size) {
    ZMCOutputStream::Write(address, size);
    m_iFileCRC = crc32(m_iFileCRC, static_cast<const unsigned char *>(address), size);
}

// 0x003bc630: ZMCOutputStreamPadCRC::Pad (160 bytes)
void ZMCOutputStreamPadCRC::Pad(int iTotalSize) {
    char acPadBlock[4096];
    int iBytesToPad = iTotalSize - GetBytesWritten() - static_cast<int>(sizeof(m_iFileCRC));

    memset(acPadBlock, 0, sizeof(acPadBlock));
    while (iBytesToPad >= static_cast<int>(sizeof(acPadBlock))) {
        Write(acPadBlock, sizeof(acPadBlock));
        iBytesToPad -= sizeof(acPadBlock);
    }
    if (iBytesToPad > 0)
        Write(acPadBlock, iBytesToPad);
    ZMCOutputStream::Write(&m_iFileCRC, sizeof(m_iFileCRC));
}

// 0x003bc6d0: ZMCCheckFileCRC::ZMCCheckFileCRC (208 bytes)
ZMCCheckFileCRC::ZMCCheckFileCRC(int iPort, int iSlot, const char *pszFileName)
    : ZMCInputStream(iPort, iSlot, pszFileName) {
    m_iFileSize = -1;
    if (!ErrorsExist()) {
        char fileInfoBuffer[128];
        sceMcTblGetDir *fileInfo = reinterpret_cast<sceMcTblGetDir *>(
            (reinterpret_cast<uintptr>(fileInfoBuffer) & ~(MC_DIRECTORY_ALIGNMENT - 1)) + MC_DIRECTORY_ALIGNMENT);
        int result;

        sceMcGetDir(iPort, iSlot, pszFileName, 0, 1, fileInfo);
        sceMcSync(0, 0, &result);
        if (result > 0)
            m_iFileSize = fileInfo->FileSizeByte;
    }
    m_iFileCRC = crc32(0, 0, 0);
}

// 0x003bc7a0: ZMCCheckFileCRC::IsValid (260 bytes)
EStatus ZMCCheckFileCRC::IsValid() {
    int iCRCDataSize;
    char acBlock[4096];
    uint32 iFileCRC;

    if (ErrorsExist())
        goto ReadError;
    if (m_iFileSize == -1)
        goto ReadError;
    if (m_iFileSize == 0)
        return ECRC_MISSMATCH;
    iCRCDataSize = m_iFileSize - static_cast<int>(sizeof(m_iFileCRC));
    while (iCRCDataSize >= static_cast<int>(sizeof(acBlock)) && !ErrorsExist()) {
        Read(acBlock, sizeof(acBlock));
        iCRCDataSize -= sizeof(acBlock);
    }
    if (iCRCDataSize > 0 && !ErrorsExist())
        Read(acBlock, iCRCDataSize);
    if (ErrorsExist())
        goto ReadError;
    iFileCRC = 0;
    ZMCInputStream::Read(&iFileCRC, sizeof(iFileCRC));
    if (ErrorsExist())
        goto ReadError;
    return iFileCRC == m_iFileCRC ? ECRC_MATCH : ECRC_MISSMATCH;
ReadError:
    if (ErrorsExist() && GetReadErrorCode() == -3)
        return ECRC_MISSMATCH;
    return ELOAD_ERROR;
}

// 0x003bc8a4: ZMCCheckFileCRC::Read (112 bytes)
size_t ZMCCheckFileCRC::Read(void *address, const size_t size) {
    size_t BytesRead = ZMCInputStream::Read(address, size);

    if (!ErrorsExist())
        m_iFileCRC = crc32(m_iFileCRC, static_cast<const unsigned char *>(address), size);
    return BytesRead;
}

// 0x0046b560: ZMCOutputStreamPadCRC::~ZMCOutputStreamPadCRC (36 bytes)
// The deleting destructor at 0x0046b584 (52 bytes) comes from the same definition.
ZMCOutputStreamPadCRC::~ZMCOutputStreamPadCRC() {}

// 0x0046b5b8: ZMCCheckFileCRC::~ZMCCheckFileCRC (36 bytes)
// The deleting destructor at 0x0046b5dc (52 bytes) comes from the same definition.
ZMCCheckFileCRC::~ZMCCheckFileCRC() {}
