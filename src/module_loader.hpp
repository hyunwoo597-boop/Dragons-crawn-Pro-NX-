#pragma once
#include <string>
#include "ob_module.h"
struct ObImport { const char* name; void* addr; };
void* ob_find_import(const char* name);
