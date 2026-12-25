#include "number.h"

#include <math.h>

#define ZY_TWO_63 9223372036854775808.0

bool zy_is_number(ZyValue value)
{
    return value.tag == ZY_VALUE_WHOLE || value.tag == ZY_VALUE_REAL ||
           value.tag == ZY_VALUE_OCTET;
}

bool zy_real_to_whole(double real, int64_t *out)
{
    /* The range check also rejects NaN and makes the cast defined. */
    if (!(real >= -ZY_TWO_63 && real < ZY_TWO_63) || trunc(real) != real) {
        return false;
    }
    *out = (int64_t)real;
    return true;
}

static ZyOrder order_whole(int64_t a, int64_t b)
{
    return a < b ? ZY_ORDER_LESS : a > b ? ZY_ORDER_GREATER : ZY_ORDER_EQUAL;
}

static ZyOrder order_real(double a, double b)
{
    if (isnan(a) || isnan(b)) {
        return ZY_ORDER_NONE;
    }
    return a < b ? ZY_ORDER_LESS : a > b ? ZY_ORDER_GREATER : ZY_ORDER_EQUAL;
}

/* Converting the whole to double could round it, so compare as integers. */
static ZyOrder order_mixed(int64_t whole, double real)
{
    if (isnan(real)) {
        return ZY_ORDER_NONE;
    }
    if (real >= ZY_TWO_63) {
        return ZY_ORDER_LESS;
    }
    if (real < -ZY_TWO_63) {
        return ZY_ORDER_GREATER;
    }
    double integral = trunc(real);
    ZyOrder order = order_whole(whole, (int64_t)integral);
    return order != ZY_ORDER_EQUAL ? order : order_real(integral, real);
}

static int64_t to_whole(ZyValue value)
{
    return value.tag == ZY_VALUE_OCTET ? value.as.octet : value.as.whole;
}

ZyOrder zy_number_compare(ZyValue a, ZyValue b)
{
    if (a.tag == ZY_VALUE_REAL && b.tag == ZY_VALUE_REAL) {
        return order_real(a.as.real, b.as.real);
    }
    if (b.tag == ZY_VALUE_REAL) {
        return order_mixed(to_whole(a), b.as.real);
    }
    if (a.tag == ZY_VALUE_REAL) {
        ZyOrder order = order_mixed(to_whole(b), a.as.real);
        return order == ZY_ORDER_LESS ? ZY_ORDER_GREATER
               : order == ZY_ORDER_GREATER ? ZY_ORDER_LESS : order;
    }
    return order_whole(to_whole(a), to_whole(b));
}
