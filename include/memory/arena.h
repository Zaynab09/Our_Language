#ifndef ZY_MEMORY_ARENA_H
#define ZY_MEMORY_ARENA_H

#include "allocator.h"

typedef struct ZyAstArena ZyAstArena;

/* One owner per compilation. Zero selects the default block size. */
ZyAstArena *zy_arena_create(ZyAllocator allocator, size_t block_size);

/* Stable storage aligned for max_align_t. Zero, overflow or OOM returns NULL. */
void *zy_arena_alloc(ZyAstArena *arena, size_t bytes);
void *zy_arena_alloc_array(ZyAstArena *arena, size_t count, size_t item_size);

/* Both invalidate all allocations. Only reset permits reuse of the arena. */
void zy_arena_reset(ZyAstArena *arena);
void zy_arena_destroy(ZyAstArena *arena);

#endif
