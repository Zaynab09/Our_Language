#ifndef ZYRON_CLI_LOADER_H
#define ZYRON_CLI_LOADER_H

#include "zyron/execution.h"

ZyBytecode *zy_load_program(const char *path, bool binary, ZyExecError *error);
bool zy_set_module_origin(ZyBytecode *module, const char *source, const char *output,
                          ZyExecError *error);
bool zy_run_program(ZyBytecode *module, const char *path, const char *const *dirs,
                    size_t count, ZyExecError *error);

#endif
