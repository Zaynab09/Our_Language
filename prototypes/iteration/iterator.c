#include "iterator.h"

#include <stdint.h>

ZyIterator zy_iter(ZyIterable iterable)
{
    return (ZyIterator){
        .iterable = iterable,
        .state = iterable.read ? ZY_ITER_ACTIVE : ZY_ITER_FAILED
    };
}

ZyIterResult zy_next(ZyIterator *cursor)
{
    if (!cursor || cursor->state == ZY_ITER_FAILED) {
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }
    if (cursor->state == ZY_ITER_EXHAUSTED) {
        return (ZyIterResult){ZY_ITER_DONE, NULL};
    }

    if (cursor->state != ZY_ITER_ACTIVE || !cursor->iterable.read) {
        cursor->state = ZY_ITER_FAILED;
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }

    ZyIterResult result = cursor->iterable.read(cursor->iterable.source, cursor->index);
    if (result.status == ZY_ITER_DONE) {
        cursor->state = ZY_ITER_EXHAUSTED;
        return (ZyIterResult){ZY_ITER_DONE, NULL};
    }
    if (result.status != ZY_ITER_OK || cursor->index == SIZE_MAX) {
        cursor->state = ZY_ITER_FAILED;
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }

    cursor->index++;
    return result;
}
