#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCDATA_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCDATA_H

// Running the port from a PC installation instead of the PS2 disc.
//
// The engine is the PS2 engine and reads PS2 layouts. Scene members whose PC
// layout differs (prims, textures, animations, ...) are converted to the PS2
// layout when they are read, one member at a time, by the converters under
// this directory (docs/development/port/pc-data.md): PRM, TEX, ANM, OCT, PRP
// and XML (s_aConverters in pcdata.cpp). Members whose layout is shared (GMS,
// BUF, SND, ...) pass through unchanged.

#include "openblood/engine_types.h"
#include <stddef.h>

class IOLegacyFilesystem_t;

// True when the opened data source is a PC installation (DiscIsPcInstall).
bool PcDataActive();

// Offline conversion of scene.* in the level builder's scratch directory.
bool PcDataConvertLevel(const char *pszDirectory);

// Called once after DiscOpen: in PC mode it serves the PS2 disc's small
// configuration files the PC installation lacks and points the PC movie,
// stream and reverb lookups at the installation.
void PcDataStart(const char *pszSource);

// Keep the cache entry alive through the caller's copy, even when another
// reader evicts a member. Null without Failed() means use the normal source.
class PcMember {
public:
    PcMember() = default;
    PcMember(const PcMember &) = delete;
    PcMember &operator=(const PcMember &) = delete;
    ~PcMember();
    const uint8 *Read(IOLegacyFilesystem_t *archive, const char *name, size_t *size);
    bool Failed() const { return failed; }

private:
    bool locked = false;
    bool failed = false;
};

// The memory card and save game folder prefix: games played on PC data are
// kept apart from games played on the PS2 disc, whose geom and animation
// numbering differs ("pc/" or "").
const char *PcDataSaveFolder();

// Drops one converted member once the engine has its own copy; asking for it
// again converts it again.
void PcDataReleaseMember(IOLegacyFilesystem_t *pFs, const char *pszName);

// Drops every converted member read from pFs (0: every member).
void PcDataReleaseArchive(IOLegacyFilesystem_t *pFs);

// Releases an archive's converted members when a local archive goes away.
struct SPcDataArchiveScope {
    IOLegacyFilesystem_t *m_pFs;
    explicit SPcDataArchiveScope(IOLegacyFilesystem_t *pFs) : m_pFs(pFs) {}
    ~SPcDataArchiveScope() { PcDataReleaseArchive(m_pFs); }
};

#endif
