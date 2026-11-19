#include <exception>
#include <iostream>

namespace zenith {
int run_receiver(); // Provided by the configured display backend.
}

int main(int argc, char**) {
    if (argc != 1) {
        std::cerr << "Usage: ZenithTerminal (configure the connection on screen)\n";
        return 2;
    }
    try { return zenith::run_receiver(); }
    catch (const std::exception& error) {
        std::cerr << "ZenithTerminal: " << error.what() << '\n';
        return 1;
    }
}
