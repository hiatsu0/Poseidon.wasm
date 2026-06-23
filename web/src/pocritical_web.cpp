// Emscripten variant of engine/Poseidon/Foundation/Threads/PoCritical.cpp.
// Identical except line 9: musl/Emscripten has no PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP
// static initializer, so build the recursive-mutex template at runtime instead.
#include <Poseidon/Foundation/Threads/PoCritical.hpp>
#include <Poseidon/Foundation/Memory/CheckMem.hpp>
#include <pthread.h>

namespace Poseidon::Foundation
{

static pthread_mutex_t MakeRecursiveTemplate()
{
    pthread_mutex_t m;
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&m, &a);
    pthread_mutexattr_destroy(&a);
    return m;
}
pthread_mutex_t mutexInit = MakeRecursiveTemplate();

PoCriticalSection::PoCriticalSection(bool val)
{
    if ((valid = val))
        mutex = mutexInit;
    error = false;
#ifdef LOCK_TRACING
    id = -1;
#endif
}

PoCriticalSection::PoCriticalSection()
{
    valid = true;
    mutex = mutexInit;
    error = false;
#ifdef LOCK_TRACING
    id = -1;
#endif
}

void PoCriticalSection::enter() const
{
    if (!valid)
        return;
    error = (pthread_mutex_lock(&mutex) != 0);
}

bool PoCriticalSection::tryEnter() const
{
    if (!valid)
        return true;
    error = false;
    return (pthread_mutex_trylock(&mutex) == 0);
}

void PoCriticalSection::leave() const
{
    if (!valid)
        return;
    error = (pthread_mutex_unlock(&mutex) != 0);
}

PoCriticalSection::~PoCriticalSection()
{
    if (!valid)
        return;
    error = (pthread_mutex_destroy(&mutex) != 0);
}

void* PoCriticalSection::operator new(size_t size) { return safeNew(size); }
void* PoCriticalSection::operator new(size_t size, const char*, int) { return safeNew(size); }
void PoCriticalSection::operator delete(void* mem) { safeDelete(mem); }

} // namespace Poseidon::Foundation
