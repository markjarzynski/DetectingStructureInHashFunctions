#include "../structure-in-hash-functions.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using structure_in_hash_functions::Options;
using structure_in_hash_functions::analyze;

int main()
{
    Options options;
    options.width = 3;
    options.height = 2;
    options.neighborhood_width = 2;
    options.neighborhood_height = 1;
    std::vector<std::uint32_t> data = {0, 0, 0, 1, 1, 1};
    options.data = data.data();
    options.data_size = data.size();

    const auto all_bits = analyze(options);
    if (all_bits[0] != 4 || all_bits[1] != 12 || all_bits[31] != 12)
    {
        std::cerr << "Unexpected all-bit matches\n";
        return 1;
    }

    options.bit = 0;
    const auto single_bit = analyze(options);
    if (single_bit[0] != 4 || single_bit[1] != 0)
    {
        std::cerr << "Unexpected single-bit matches\n";
        return 1;
    }

    options.width = 3;
    options.height = 2;
    options.depth = 2;
    options.trength = 2;
    options.neighborhood_depth = 2;
    options.neighborhood_trength = 2;
    options.x = 7;
    options.y = 11;
    options.z = 13;
    options.w = 17;
    data.resize(24);
    for (std::size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<std::uint32_t>((i * 13 + i / 3) ^ (i << 2));
    options.data = data.data();
    options.data_size = data.size();
    options.bit = -1;
    const auto from_buffer = analyze(options);
    options.data = nullptr;
    options.sample = [&data](std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t w) {
        return data[(((y - 11) * 3 + x - 7) * 2 + z - 13) * 2 + w - 17];
    };
    if (analyze(options) != from_buffer)
    {
        std::cerr << "Sampler and buffer results differ\n";
        return 1;
    }

    options.data = data.data();
    options.data_size = data.size() - 1;
    try
    {
        analyze(options);
        std::cerr << "Short input buffer was accepted\n";
        return 1;
    }
    catch (const std::invalid_argument&) {}

    options.data = nullptr;
    options.bit = 32;
    try
    {
        analyze(options);
        std::cerr << "Invalid bit was accepted\n";
        return 1;
    }
    catch (const std::invalid_argument&) {}

    options.bit = -1;
    options.neighborhood_width = options.width + 1;
    try
    {
        analyze(options);
        std::cerr << "Oversized neighborhood was accepted\n";
        return 1;
    }
    catch (const std::invalid_argument&) {}
}
