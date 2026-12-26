#include "memory/arena.h"

#include <stdalign.h>
#include <stdint.h>

enum { ZY_ARENA_DEFAULT_SIZE = 4096 };

typedef struct ZyArenaBlock {
    alignas(max_align_t) struct ZyArenaBlock *next;
    size_t used;
    size_t capacity;
} ZyArenaBlock;

struct ZyAstArena {
    ZyAllocator allocator;
    size_t block_size;
    ZyArenaBlock *blocks;
};

ZyAstArena *zy_arena_create(ZyAllocator allocator, size_t block_size) {
    if (block_size > SIZE_MAX - sizeof(ZyArenaBlock)) {
        return NULL;
    }
    ZyAstArena *arena = zy_alloc(allocator, sizeof(*arena));
    if (arena) {
        arena->allocator = allocator;
        arena->block_size = block_size ? block_size : ZY_ARENA_DEFAULT_SIZE;
        arena->blocks = NULL;
    }
    return arena;
}

void *zy_arena_alloc(ZyAstArena *arena, size_t bytes) {
    const size_t alignment = alignof(max_align_t);
    if (!arena || !bytes || bytes > SIZE_MAX - (alignment - 1)) {
        return NULL;
    }
    size_t stride = (bytes + alignment - 1) / alignment * alignment;
    ZyArenaBlock *block = arena->blocks;
    if (!block || stride > block->capacity - block->used) {
        size_t capacity = stride > arena->block_size ? stride : arena->block_size;
        if (capacity > SIZE_MAX - sizeof(*block)) {
            return NULL;
        }
        block = zy_alloc(arena->allocator, sizeof(*block) + capacity);
        if (!block) {
            return NULL;
        }
        *block = (ZyArenaBlock){.next = arena->blocks, .capacity = capacity};
        arena->blocks = block;
    }

    /* Both the header and each stride are multiples of max_align_t alignment. */
    unsigned char *storage = (unsigned char *)block + sizeof(*block);
    void *result = storage + block->used;
    block->used += stride;
    return result;
}

void *zy_arena_alloc_array(ZyAstArena *arena, size_t count, size_t item_size) {
    if (!item_size || count > SIZE_MAX / item_size) {
        return NULL;
    }
    return zy_arena_alloc(arena, count * item_size);
}

void zy_arena_reset(ZyAstArena *arena) {
    while (arena && arena->blocks) {
        ZyArenaBlock *block = arena->blocks;
        arena->blocks = block->next;
        zy_free(arena->allocator, block);
    }
}

void zy_arena_destroy(ZyAstArena *arena) {
    if (arena) {
        zy_arena_reset(arena);
        zy_free(arena->allocator, arena);
    }
}
