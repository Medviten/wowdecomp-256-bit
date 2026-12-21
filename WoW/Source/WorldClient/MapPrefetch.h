#ifndef WOW_SOURCE_WORLDCLIENT_MAPPREFETCH_H
#define WOW_SOURCE_WORLDCLIENT_MAPPREFETCH_H

#include <cstdint>
#include "Engine/Source/Tempest/C3Vector.h"

// Custom: reads a map's files around a position ahead of a lift between stacked maps (the server's prefetch hint),
// so the blocking load at the switch finds them in the file cache instead of on disk. Reads go through the async
// readers a few at a time; nothing is parsed into the world.
void MapPrefetchStart(const char* mapDirectory, const C3Vector& position);

// Stops queuing new reads (the few in flight finish). Call before a load waits for all files. Writes a summary line.
void MapPrefetchStop(char* summary, uint32_t size);

#endif
