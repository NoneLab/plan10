#include <new>
#include <cstddef>
#include <cstdlib>

#define UNUSED_PARAMETER(A) (void)(A)

namespace std
{
const std::nothrow_t nothrow;
}

void* operator new(std::size_t count, const std::nothrow_t& tag)
{
    UNUSED_PARAMETER(tag);

    void* ret = nullptr;
    ret = malloc(count);
    return ret;
}

void* operator new(std::size_t count)
{
    return operator new(count, std::nothrow);
}

void* operator new(std::size_t count, std::align_val_t al)
{
    UNUSED_PARAMETER(al);
    return operator new(count);
}

void* operator new[](std::size_t count, std::nothrow_t tag)
{
    return operator new(count, tag);
}

void* operator new[](std::size_t count)
{
    return operator new(count);
}

void operator delete(void* ptr) noexcept
{
    free(ptr);
}

void operator delete[](void* ptr) noexcept
{
    operator delete(ptr);
}

void operator delete(void* ptr, std::size_t size, std::align_val_t al)
{
    operator delete(ptr);
}

void operator delete(void* ptr, std::size_t size)
{
    operator delete(ptr);
}

void operator delete[](void* ptr, std::size_t size, std::align_val_t al)
{
    operator delete(ptr);
}

void operator delete[](void* ptr, std::size_t size)
{
    operator delete(ptr);
}

void operator delete(void* ptr, std::align_val_t) noexcept 
{
    operator delete(ptr);
}