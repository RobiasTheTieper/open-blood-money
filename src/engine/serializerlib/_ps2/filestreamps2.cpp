#include "engine/serializerlib/_ps2/filestreamps2.h"

extern "C" int sceMcSync(int mode, int *cmd, int *result);
extern "C" int sceMcOpen(int port, int slot, const char *name, int mode);
extern "C" int sceMcClose(int fd);
extern "C" int sceMcWrite(int fd, const void *buffer, int size);
extern "C" int sceMcRead(int fd, void *buffer, int size);

enum { MC_OPEN_WRITE = 0x200,
    MC_OPEN_READ = 1 };

int ZMCOutputStream::m_lTotalWritten = 0;
int ZMCInputStream::m_lTotalRead = 0;

// 0x0016aff4: ZMCOutputStream::ZMCOutputStream (164 bytes)
ZMCOutputStream::ZMCOutputStream(int iPort, int iSlot, const char *pszFileName) {
    m_iBytesWritten = 0;
    sceMcSync(0, 0, 0);
    m_bErrors = sceMcOpen(iPort, iSlot, pszFileName, MC_OPEN_WRITE) < 0;
    if (!m_bErrors) {
        sceMcSync(0, 0, &m_iFileDescriptor);
        m_bErrors = m_iFileDescriptor < 0;
    }
}

// 0x0016b098: ZMCOutputStream::Write (220 bytes)
void ZMCOutputStream::Write(const void *address, const size_t size) {
    if (m_bErrors)
        return;
    int iSizeOfData = size;
    const unsigned char *pData = static_cast<const unsigned char *>(address);
    while (iSizeOfData > 0 && !m_bErrors) {
        int iCurrentBlockSize = iSizeOfData < 0x4001 ? iSizeOfData : 0x4000;
        sceMcSync(0, 0, 0);
        m_bErrors = sceMcWrite(m_iFileDescriptor, pData, iCurrentBlockSize) != 0;
        int iBytesWritten;
        sceMcSync(0, 0, &iBytesWritten);
        m_bErrors = iBytesWritten != iCurrentBlockSize;
        if (!m_bErrors) {
            m_iBytesWritten += iBytesWritten;
            pData += iCurrentBlockSize;
            iSizeOfData -= iCurrentBlockSize;
            m_lTotalWritten += iBytesWritten;
        }
    }
}

// 0x0016b174: ZMCOutputStream::~ZMCOutputStream (96 bytes)
ZMCOutputStream::~ZMCOutputStream() {
    sceMcSync(0, 0, 0);
    sceMcClose(m_iFileDescriptor);
    sceMcSync(0, 0, 0);
}

// 0x0016b298: ZMCInputStream::ZMCInputStream (164 bytes)
ZMCInputStream::ZMCInputStream(int iPort, int iSlot, const char *pszFileName) {
    sceMcSync(0, 0, 0);
    m_bErrors = sceMcOpen(iPort, iSlot, pszFileName, MC_OPEN_READ) < 0;
    if (!m_bErrors) {
        sceMcSync(0, 0, &m_iFileDescriptor);
        m_bErrors = m_iFileDescriptor < 0;
    }
    m_iReadErrorCode = 0;
}

// 0x0016b3e0: ZMCInputStream::Read (200 bytes)
size_t ZMCInputStream::Read(void *address, const size_t size) {
    if (m_bErrors)
        return 0;
    sceMcSync(0, 0, 0);
    m_bErrors = sceMcRead(m_iFileDescriptor, address, size) < 0;
    if (!m_bErrors) {
        int iSizeOfBytesRead;
        sceMcSync(0, 0, &iSizeOfBytesRead);
        if (iSizeOfBytesRead < 0)
            m_iReadErrorCode = iSizeOfBytesRead;
        m_bErrors = size != static_cast<size_t>(iSizeOfBytesRead);
        if (m_bErrors)
            return 0;
        m_lTotalRead += iSizeOfBytesRead;
        return iSizeOfBytesRead;
    }
    return 0;
}

// 0x0016b4a8: ZMCInputStream::~ZMCInputStream (96 bytes)
ZMCInputStream::~ZMCInputStream() {
    sceMcSync(0, 0, 0);
    sceMcClose(m_iFileDescriptor);
    sceMcSync(0, 0, 0);
}
