/* A deliberate data race. ThreadSanitizer must report it, which proves that
 * the clean results of the other tests mean something. */
#include "concurrency.h"

static long counter;

static void add_without_lock(void *argument)
{
    (void)argument;
    for (int i = 0; i < 1000; i++)
        counter++;
}

int main(void)
{
    ZyThread first, second;
    if (zy_thread_start(&first, add_without_lock, NULL) != ZY_SYNC_OK)
        return 2;
    if (zy_thread_start(&second, add_without_lock, NULL) != ZY_SYNC_OK)
        return 2;
    zy_thread_join(&first);
    zy_thread_join(&second);
    return 0;
}
