#include <new>
#include <cstdlib>
namespace std {const nothrow_t nothrow{};}
void *operator new(size_t n){void *p=malloc(n);if(!p)__builtin_trap();return p;}
void *operator new[](size_t n){return ::operator new(n);}
void *operator new[](size_t n,const std::nothrow_t&)noexcept{return malloc(n);}
void operator delete(void *p)noexcept{free(p);}
void operator delete(void *p,size_t)noexcept{free(p);}
void operator delete[](void *p)noexcept{free(p);}
