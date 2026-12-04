#include <gtest/gtest.h>

TEST(build_configuration, enables_cpp20) {

#if defined(_MSVC_LANG)
    EXPECT_GE(_MSVC_LANG, 202002L);
#else
    EXPECT_GE(__cplusplus, 202002L);
#endif
}
