#include <dlfcn.h>
extern "C" void* ob_dlsym(void*, const char*);
#define dlsym ob_dlsym
