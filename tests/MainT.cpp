#include "sfizz/SIMDHelpers.h"

#define CATCH_CONFIG_RUNNER
#include "catch2/catch.hpp"
#include "TestHelpers.h"

#include <iostream>

int main(int argc, char* argv[])
{
    const fs::path dir = testDir();
    const fs::path files = testFilesDir();
    if (!fs::exists(dir) || !fs::exists(files)) {
        std::cerr << "Failed to locate test files (dir=" << dir << ", files=" << files << ")\n";
        return 1;
    }
    return Catch::Session().run(argc, argv);
}
