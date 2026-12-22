#include "structure-in-hash-functions.h"

#include <cstdio>
#include <inttypes.h>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#if defined(USE_MPI)
#include <mpi.h>
#endif

namespace structure_in_hash_functions
{
namespace
{
constexpr int bits = 32;

std::size_t checked_product(std::size_t product, int dimension)
{
    if (dimension <= 0 ||
        product > std::numeric_limits<std::size_t>::max() / static_cast<std::size_t>(dimension))
        throw std::invalid_argument("dimensions must be positive and their product must fit in size_t");
    return product * static_cast<std::size_t>(dimension);
}

std::size_t neighborhood_hash(const std::vector<std::uint8_t>& neighborhood)
{
    std::size_t hash = 0;
    for (std::uint8_t value : neighborhood)
        hash ^= std::hash<std::uint8_t>{}(value) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
    return hash;
}
}

std::array<std::uint64_t, bits> analyze(const Options& options)
{
    const int dimensions[] = {options.width, options.height, options.depth, options.trength};
    const int neighborhood_dimensions[] = {options.neighborhood_width, options.neighborhood_height,
                                           options.neighborhood_depth, options.neighborhood_trength};
    std::size_t data_size = 1, neighborhood_size = 1;
    for (int i = 0; i < 4; ++i)
    {
        data_size = checked_product(data_size, dimensions[i]);
        neighborhood_size = checked_product(neighborhood_size, neighborhood_dimensions[i]);
        if (neighborhood_dimensions[i] > dimensions[i])
            throw std::invalid_argument("neighborhood dimensions must not exceed the window dimensions");
    }
    if (options.bit < -1 || options.bit >= bits)
        throw std::invalid_argument("bit must be -1 or between 0 and 31");
    if (options.data)
    {
        if (options.data_size < data_size)
            throw std::invalid_argument("input buffer is smaller than the window");
    }
    else if (!options.sample)
        throw std::invalid_argument("a sampler or input buffer is required");

    int world_size = 1, world_rank = 0;
#if defined(USE_MPI)
    int initialized = 0;
    MPI_Initialized(&initialized);
    if (!initialized)
        throw std::runtime_error("MPI must be initialized before analysis");
    MPI_Comm_size(MPI_COMM_WORLD, &world_size);
    MPI_Comm_rank(MPI_COMM_WORLD, &world_rank);
#endif
    if (!(world_size > 0 && !(world_size & (world_size - 1))))
        throw std::invalid_argument("MPI world size must be a power of 2");

    int bstart = options.bit < 0 ? 0 : options.bit;
    int bend = options.bit < 0 ? bits : options.bit + 1;
    int ystart = 0, yend = options.height - options.neighborhood_height + 1;
    if (world_size > 1)
    {
        if (options.bit >= 0)
        {
            ystart = static_cast<int>(static_cast<std::int64_t>(world_rank) * yend / world_size);
            yend = static_cast<int>((static_cast<std::int64_t>(world_rank) + 1) * yend / world_size);
        }
        else
        {
            bstart = static_cast<int>(static_cast<std::int64_t>(world_rank) * bits / world_size);
            bend = static_cast<int>((static_cast<std::int64_t>(world_rank) + 1) * bits / world_size);
        }
    }

    using BitMap = std::unordered_map<std::size_t, std::size_t>;
    std::array<BitMap, bits> bit_maps;
    std::vector<std::uint8_t> neighborhood(neighborhood_size);
    std::array<std::uint64_t, bits> matches{};

    for (int b = bstart; b < bend; ++b)
    {
        for (int ny = ystart; ny < yend; ++ny)
            for (int nx = 0; nx < options.width - options.neighborhood_width + 1; ++nx)
                for (int nz = 0; nz < options.depth - options.neighborhood_depth + 1; ++nz)
                    for (int nw = 0; nw < options.trength - options.neighborhood_trength + 1; ++nw)
                    {
                        for (int y = 0; y < options.neighborhood_height; ++y)
                            for (int x = 0; x < options.neighborhood_width; ++x)
                                for (int z = 0; z < options.neighborhood_depth; ++z)
                                    for (int w = 0; w < options.neighborhood_trength; ++w)
                                    {
                                        std::uint32_t value;
                                        if (options.data)
                                        {
                                            std::size_t index = static_cast<std::size_t>(ny + y);
                                            index = index * options.width + nx + x;
                                            index = index * options.depth + nz + z;
                                            index = index * options.trength + nw + w;
                                            value = options.data[index];
                                        }
                                        else
                                            value = options.sample(nx + options.x + x, ny + options.y + y,
                                                                   nz + options.z + z, nw + options.w + w);
                                        std::size_t index = static_cast<std::size_t>(y);
                                        index = index * options.neighborhood_width + x;
                                        index = index * options.neighborhood_depth + z;
                                        index = index * options.neighborhood_trength + w;
                                        neighborhood[index] = static_cast<std::uint8_t>((value >> b) & 1u);
                                    }
                        ++bit_maps[b][neighborhood_hash(neighborhood)];
                    }
        if (options.verbose)
            std::printf("rank %d done inserting into hash table for bit %d.\n", world_rank, b);
    }

#if defined(USE_MPI)
    if (options.bit >= 0)
    {
        struct KeyValue { std::uint64_t key, value; };
        std::vector<KeyValue> local;
        for (const auto& entry : bit_maps[bstart])
            local.push_back({entry.first, entry.second});

        int too_many = local.size() > static_cast<std::size_t>(std::numeric_limits<int>::max());
        int any_too_many = 0;
        MPI_Allreduce(&too_many, &any_too_many, 1, MPI_INT, MPI_MAX, MPI_COMM_WORLD);
        if (any_too_many)
            throw std::overflow_error("too many neighborhoods for MPI gathering");
        int local_size = static_cast<int>(local.size());
        std::vector<int> sizes(world_size), displacements(world_size);
        MPI_Gather(&local_size, 1, MPI_INT, sizes.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);
        std::vector<KeyValue> gathered;
        if (world_rank == 0)
        {
            int total = 0;
            for (int i = 0; i < world_size; ++i)
            {
                displacements[i] = total;
                if (sizes[i] > std::numeric_limits<int>::max() - total)
                {
                    too_many = 1;
                    break;
                }
                total += sizes[i];
            }
            if (!too_many)
                gathered.resize(total);
        }
        MPI_Bcast(&too_many, 1, MPI_INT, 0, MPI_COMM_WORLD);
        if (too_many)
            throw std::overflow_error("too many neighborhoods for MPI gathering");

        MPI_Datatype key_value_type;
        MPI_Type_contiguous(2, MPI_UINT64_T, &key_value_type);
        MPI_Type_commit(&key_value_type);
        MPI_Gatherv(local.data(), local_size, key_value_type, gathered.data(), sizes.data(),
                    displacements.data(), key_value_type, 0, MPI_COMM_WORLD);
        MPI_Type_free(&key_value_type);
        if (world_rank == 0)
        {
            for (std::size_t i = static_cast<std::size_t>(sizes[0]); i < gathered.size(); ++i)
                bit_maps[bstart][static_cast<std::size_t>(gathered[i].key)] += gathered[i].value;
            bstart = 0;
            bend = bits;
        }
        else
            bend = bstart;
    }
#endif

    for (int b = bstart; b < bend; ++b)
    {
        for (const auto& entry : bit_maps[b])
        {
            if (entry.second > 1)
                matches[b] += static_cast<std::uint64_t>(entry.second) * (entry.second - 1);
        }
        if (options.verbose)
            std::printf("bit: %d, matches: %" PRIu64 "\n", b, matches[b]);
    }

#if defined(USE_MPI)
    if (options.bit < 0)
    {
        std::vector<std::uint64_t> gathered;
        if (world_rank == 0)
            gathered.resize(static_cast<std::size_t>(world_size) * bits);
        MPI_Gather(matches.data(), bits, MPI_UINT64_T, gathered.data(), bits,
                   MPI_UINT64_T, 0, MPI_COMM_WORLD);
        if (world_rank == 0)
            for (int i = 1; i < world_size; ++i)
                for (int b = 0; b < bits; ++b)
                    matches[b] += gathered[static_cast<std::size_t>(i) * bits + b];
    }
#endif
    return matches;
}
}
