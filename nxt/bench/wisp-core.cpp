// SPDX-License-Identifier: CC0-1.0
// A whole-program build for comparing FTLC with Clang without requiring
// either compiler to link the host, tape codec or platform libraries.
#include "wisp/heap.cpp"
#include "wisp/eval.cpp"
#include "wisp/reader.cpp"
#include "wisp/printer.cpp"
#include "wisp/load.cpp"

#include <cstdio>

int main(int argc, char ** argv)
{
    using namespace wisp;
    heap h;
    evaluator vm{h};
    for (int i = 0; i < argc; ++i) {
        loader input{h, vm, i ? std::string_view{argv[i]} : base_library()};
        auto state = evaluation::runnable;
        while (state == evaluation::runnable) {
            state = input.advance(100000);
            h.collect_young();
        }
        if (state == evaluation::failed) {
            const auto error = h.get<tag::run, field::err>(input.run());
            std::fprintf(
                stderr,
                "%s: %s\n",
                input.location().c_str(),
                print(h, error).c_str());
            return 1;
        }
        if (i && input.run() != nil)
            std::puts(
                print(h, h.get<tag::run, field::val>(input.run())).c_str());
    }
}
