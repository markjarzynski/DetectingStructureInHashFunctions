#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace structure_in_hash_functions
{

struct Options
{
    int width = 128, height = 128, depth = 1, trength = 1;
    int neighborhood_width = 5, neighborhood_height = 5;
    int neighborhood_depth = 1, neighborhood_trength = 1;
    std::uint32_t x = 0, y = 0, z = 0, w = 0;
    int bit = -1;
    bool verbose = false;

    // Supply either a sampler or a buffer of width*height*depth*trength values.
    std::function<std::uint32_t(std::uint32_t, std::uint32_t,
                                std::uint32_t, std::uint32_t)> sample;
    const std::uint32_t* data = nullptr;
    std::size_t data_size = 0;
};

// With USE_MPI, MPI must already be initialized; rank 0 receives the full result.
std::array<std::uint64_t, 32> analyze(const Options& options);

}
