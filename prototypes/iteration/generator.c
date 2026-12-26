#include "generator.h"

ZyGenerator zy_generator_create(ZyGeneratorStep step, void *frame)
{
    return (ZyGenerator){
        .state = step ? ZY_GEN_CREATED : ZY_GEN_CLOSED,
        .step = step,
        .frame = frame,
        .terminal = ZY_ITER_ERROR
    };
}

ZyIterResult zy_generator_emit(const void *item)
{
    return (ZyIterResult){ZY_ITER_OK, item};
}

ZyIterResult zy_generator_next(ZyGenerator *generator)
{
    if (!generator || generator->state == ZY_GEN_RUNNING) {
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }
    if (generator->state == ZY_GEN_CLOSED) {
        return (ZyIterResult){generator->terminal, NULL};
    }

    if (!generator->step ||
        (generator->state != ZY_GEN_CREATED && generator->state != ZY_GEN_SUSPENDED)) {
        generator->state = ZY_GEN_CLOSED;
        generator->terminal = ZY_ITER_ERROR;
        return (ZyIterResult){ZY_ITER_ERROR, NULL};
    }

    generator->state = ZY_GEN_RUNNING;
    ZyIterResult result = generator->step(generator->frame);
    if (result.status == ZY_ITER_OK) {
        generator->state = ZY_GEN_SUSPENDED;
        return result;
    }

    generator->state = ZY_GEN_CLOSED;
    generator->terminal = result.status == ZY_ITER_DONE ? ZY_ITER_DONE : ZY_ITER_ERROR;
    return (ZyIterResult){generator->terminal, NULL};
}
