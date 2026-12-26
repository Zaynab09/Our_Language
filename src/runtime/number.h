#ifndef ZYRON_NUMBER_H
#define ZYRON_NUMBER_H

/* Private to the value module. */

#include "zyron/value.h"

typedef enum {
    ZY_ORDER_LESS, ZY_ORDER_EQUAL, ZY_ORDER_GREATER, ZY_ORDER_NONE /* NaN */
} ZyOrder;

/* whole, real or octet */
bool zy_is_number(ZyValue value);
/* Both values must be numbers. Exact for any pair. */
ZyOrder zy_number_compare(ZyValue a, ZyValue b);
/* True only when real is integral and fits. */
bool zy_real_to_whole(double real, int64_t *out);

#endif
