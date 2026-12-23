#pragma once
#include <string>
#include "ob_module.h"
struct ObImport { const char* name; void* addr; };
const ObModule* ob_load_module(const char* path, std::string& err);
