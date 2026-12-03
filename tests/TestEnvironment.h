#pragma once

#include <cstdlib>

namespace test_environment {

inline bool set(const char* name, const char* value) {
#if defined(_WIN32)
    return _putenv_s(name, value) == 0;
#else
    return (*value ? setenv(name, value, 1) : unsetenv(name)) == 0;
#endif
}

} // namespace test_environment
