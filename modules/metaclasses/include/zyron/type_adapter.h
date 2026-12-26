#ifndef ZYRON_META_TYPE_ADAPTER_H
#define ZYRON_META_TYPE_ADAPTER_H

#include "zyron/type_protocol.h"
#include "zyron/type.h"

/* Bridge local annotation IDs to the shared Value API by name, not ordinal.
 * Invalid kinds return false and leave out unchanged. */
bool zy_meta_type_to_shared(ZyTypeKind kind, ZyType *out);

/* Apply the shared annotation conversion. literal may only be true for
 * a compile-time literal (not a computed runtime value).
 * This checks built-in kinds, not a particular instance class.
 * No allocation; out changes only on ZY_VAL_OK. */
ZyValueStatus zy_meta_type_coerce(ZyTypeKind annotation, ZyValue value,
                                 bool literal, ZyValue *out);

#endif
