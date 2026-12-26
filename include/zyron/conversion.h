#ifndef ZYRON_CONVERSION_H
#define ZYRON_CONVERSION_H

#include "zyron/value.h"

/* The built-ins whole(value) and real(value). For text(value) use
 * zy_value_to_text. Text must hold exactly one number: an optional sign and
 * a literal of the language, without spaces.
 *
 * BAD_VALUE: the text is not such a number, or whole(NaN).
 * OVERFLOW:  the number does not fit the type.
 * BAD_TYPE:  the value is neither a number nor a text. */

/* A real loses its fraction: 3.7 gives 3, -3.7 gives -3. "3.7" is BAD_VALUE. */
ZyValueStatus zy_to_whole(ZyValue value, ZyValue *out);
/* Rounds to the nearest real. Expects the "C" locale. */
ZyValueStatus zy_to_real(ZyValue value, ZyValue *out);

#endif
