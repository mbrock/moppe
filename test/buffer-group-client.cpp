// Standalone client. Pulling in the test runtime here could mask a
// missing inline definition in the public buffer headers.
#include <nxtrt/buffer-group.hpp>

#include <array>
#include <utility>

int main()
{
    std::array<int, 16> data{};
    nxtrt::buffer_group<int, 2> group{data};
    auto writer = group.try_borrow();
    if (!writer)
        return 1;
    writer->writable()[0] = 87;
    auto read = std::move(*writer).seal(1);
    return read.view().front() == 87 ? 0 : 1;
}
