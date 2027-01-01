// env.h - change this process's environment in a test.
#ifndef MM_TESTS_SUPPORT_ENV_H
#define MM_TESTS_SUPPORT_ENV_H

#include <cstdlib>

namespace mm::test {

inline void set_env(const char* name, const char* value) { // nullptr removes it
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    if (value) ::setenv(name, value, 1);
    else ::unsetenv(name);
#endif
}

} // namespace mm::test

#endif // MM_TESTS_SUPPORT_ENV_H
