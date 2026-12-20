#pragma once

#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace csvsift {

// Runs one command line (the arguments after the program name, in UTF-8) and returns the
// exit code: 0 done, 1 a problem with the data or a file, 2 a wrong command line.
// Taking the streams as arguments lets the tests run the whole tool in-process.
int run_cli(const std::vector<std::string>& args, std::istream& in, std::ostream& out, std::ostream& err);

}  // namespace csvsift
