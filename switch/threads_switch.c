// libnx의 기본 스레드는 스택이 128KB이고 모두 0번 코어에서 돈다. 에뮬레이션 스레드는 큰 스택과 다른 코어가 필요하다.
#include <pthread.h>
#include <stdlib.h>
#include <switch.h>
int __real_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* arg);
struct go { void* (*f)(void*); void* arg; };
static void* begin(void* p) { struct go g = *(struct go*)p; free(p); svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1); return g.f(g.arg); }
int __wrap_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* arg) {
    struct go* g = malloc(sizeof *g); if (!g) return 12; g->f = f; g->arg = arg; if (a) return __real_pthread_create(t, a, begin, g);
    pthread_attr_t s; pthread_attr_init(&s); pthread_attr_setstacksize(&s, 2 * 1024 * 1024); const int r = __real_pthread_create(t, &s, begin, g); pthread_attr_destroy(&s); return r;
}
int __wrap_pthread_detach(pthread_t t) { (void)t; return 0; }   // libnx에는 없어서 오류가 난다. 스레드는 프로그램이 끝날 때까지 남는다
