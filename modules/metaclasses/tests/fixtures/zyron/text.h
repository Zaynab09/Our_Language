#ifndef ZYRON_TEXT_TEST_FIXTURE_H
#define ZYRON_TEXT_TEST_FIXTURE_H

#include "zyron/value.h"
typedef struct {
    ZyObject header;
    size_t length;
    char bytes[];
} ZyText;
bool zy_is_text(ZyValue value);
const ZyText *zy_text_view(ZyValue value);

#endif
