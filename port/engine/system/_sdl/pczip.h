#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCZIP_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCZIP_H

#include "engine/system/_sdl/disc.h"
#include <stddef.h>

bool PcZipSource(const char *pszPath);
// Indexes the archive and returns its cache root, or "" for an invalid archive.
const char *PcZipRoot(const char *pszSource);
bool PcZipList(const char *pszFolder, DiscDirectoryCallback pCallback, void *pUserData);
// Finds a path (including virtual directories) under the active archive.
// File paths returned to a caller have been materialized and CRC-checked.
bool PcInstallFind(const char *pszFolder, const char *pszPattern, char *pszPath, size_t lPathSize);
void PcZipClose();

#endif
