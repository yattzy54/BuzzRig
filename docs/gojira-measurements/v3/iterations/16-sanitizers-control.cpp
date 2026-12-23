// Deliberate errors. Run each mode as a separate process, never link to the plugin.
#include <climits>
#include <thread>

volatile int shared;
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    switch (argv[1][0]) {
        case 'u': {
            volatile int n = INT_MAX;
            return n + 1;
        }
        case 'a': {
            auto* p = new int[1];
            volatile int index = argc - 1;
            *static_cast<volatile int*>(p + index) = 1;
            delete[] p;
            break;
        }
        case 't': {
            std::thread writer([] { shared = 1; });
            shared = 2;
            writer.join();
            break;
        }
        default: return 2;
    }
}
