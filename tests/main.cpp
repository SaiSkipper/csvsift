#include <exception>
#include <iostream>

#include "check.hpp"

int main() {
    for (const check::Test& test : check::registry()) {
        const int before = check::failures;
        try {
            test.run();
        } catch (const std::exception& e) {
            check::fail(__FILE__, __LINE__, std::string("threw: ") + e.what());
        }
        if (check::failures != before) {
            std::cerr << "  in test " << test.name << "\n\n";
        }
    }
    std::cout << check::registry().size() << " tests, " << check::failures << " failed checks\n";
    return check::failures == 0 && !check::registry().empty() ? 0 : 1;
}
