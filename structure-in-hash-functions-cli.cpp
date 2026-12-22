#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/time.h>
#include <inttypes.h>
#include <getopt.h>
#include <limits>
#include <vector>
#include <string>

#include "structure-in-hash-functions.h"

#if defined(USE_MPI)
#include <mpi.h>
#endif

#include "random.h"
#include "hash2rgb.h"

#define BITS 32

static struct option long_options[] = {
    {"width",    optional_argument, 0, 'w'},
    {"height",   optional_argument, 0, 'h'},
    {"depth",    optional_argument, 0, 'd'},
    {"trength",  optional_argument, 0, 't'},
    {"nwidth",   optional_argument, 0, 'i'},
    {"nheight",  optional_argument, 0, 'j'},
    {"ndepth",   optional_argument, 0, 'k'},
    {"ntrength", optional_argument, 0, 'l'},
    {"bit",      optional_argument, 0, 'b'},
    {"verbose",  no_argument,       0, 'v'}
};

int usage(char* name);

int main(int argc, char** argv)
{
    if (argc < 2)
        return usage(argv[0]);

    int bheight = 128, bwidth = 128, bdepth = 1, btrength = 1;
    uint32_t xi = 0, yi = 0, zi = 0, wi = 0;
    int nheight = 5, nwidth = 5, ndepth = 1, ntrength = 1;
    int bit = 0;

    bool verbose = false;

    struct timeval current_time;
    gettimeofday(&current_time, NULL);
    uint time = current_time.tv_sec * 1000000 + current_time.tv_usec;

    char* hashname = NULL;
    char* filename = NULL;

    int c, fflag = 0, option_index = 0, bflag = 0;
    while ((c = getopt_long(argc, argv, "x:y:z:u:rw:h:d:t:i:j:k:l:f:b:v", long_options, &option_index)) != -1)
    {
        switch (c)
        {
        case 'x': // initial x position
            xi = std::stoul(optarg);
            break;
        case 'y': // initial y position
            yi = std::stoul(optarg);
            break;
        case 'z': // initial z position
            zi = std::stoul(optarg);
            break;
        case 'u': // initial w position
            wi = std::stoul(optarg);
            break;
        case 'r': // use random x/y positions
            xi = pcg(time);
            yi = pcg(xi);
            zi = pcg(yi);
            wi = pcg(zi);
            break;
        case 'w': // width
            bwidth = atoi(optarg);
            break;
        case 'h': // height
            bheight = atoi(optarg);
            break;
        case 'd': // depth
            bdepth = atoi(optarg);
            break;
        case 't': // trength
            btrength = atoi(optarg);
            break;
        case 'i': // Kernel size
            nwidth = atoi(optarg);
            break;
        case 'j':
            nheight = atoi(optarg);
            break;
        case 'k':
            ndepth = atoi(optarg);
            break;
        case 'l':
            ntrength = atoi(optarg);
            break;
        case 'f':
            fflag = 1;
            filename = optarg;
            break;
        case 'b':
            bit = atoi(optarg);
            bflag = 1;
            break;
        case 'v':
            verbose = true;
            break;
        }
    }

    if (bflag && (bit < 0 || bit >= BITS))
    {
        fprintf(stderr, "Bit must be between 0 and 31.\n");
        return 1;
    }

    std::vector<uint32_t> buffer;

    if (fflag)
    {
        size_t bsize = 1;
        for (int dimension : {bwidth, bheight, bdepth, btrength})
        {
            if (dimension <= 0 || bsize > std::numeric_limits<size_t>::max() / static_cast<size_t>(dimension))
            {
                fprintf(stderr, "Invalid window dimensions.\n");
                return 1;
            }
            bsize *= static_cast<size_t>(dimension);
        }
        FILE* f = fopen(filename, "rb");
        if (!f)
        {
            perror(filename);
            return 1;
        }
        buffer.resize(bsize);
        size_t read_count = fread(buffer.data(), sizeof(uint32_t), buffer.size(), f);
        if (read_count != buffer.size())
        {
            fprintf(stderr, "Could not read the complete input window from %s.\n", filename);
            fclose(f);
            return 1;
        }
        hashname = filename;
        fclose(f);
    }
    else
    {
        hashname = argv[argc - 1];
    }


    int world_size = 1, world_rank = 0;

#if defined(USE_MPI)
    MPI_Init(NULL, NULL);

    MPI_Comm_size(MPI_COMM_WORLD, &world_size);
    MPI_Comm_rank(MPI_COMM_WORLD, &world_rank);
#endif

    if (world_rank == 0)
    {
        // print input arguments such that test can be reexecuted with the same parameters

        printf("-x %u -y %u -z %u -u %u ", xi, yi, zi, wi);
        printf("-w %d -h %d -d %d -t %d ", bwidth, bheight, bdepth, btrength);
        printf("-i %d -j %d -k %d -l %d ", nwidth, nheight, ndepth, ntrength);
        if (bflag)
            printf("-b %d ", bit);
        if (verbose)
            printf("-v ");
        if (fflag)
            printf("-f %s\n", filename);
        else
            printf("%s\n", hashname);

        if (verbose)
        {
            printf("World size: %d, rank: %d\n", world_size, world_rank);
        }
    }

    structure_in_hash_functions::Options options;
    options.width = bwidth; options.height = bheight;
    options.depth = bdepth; options.trength = btrength;
    options.neighborhood_width = nwidth; options.neighborhood_height = nheight;
    options.neighborhood_depth = ndepth; options.neighborhood_trength = ntrength;
    options.x = xi; options.y = yi; options.z = zi; options.w = wi;
    options.bit = bflag ? bit : -1;
    options.verbose = verbose;
    if (fflag)
    {
        options.data = buffer.data();
        options.data_size = buffer.size();
    }
    else
    {
        options.sample = [hashname](uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
            return hash2rgb(hashname, x, y, z, w);
        };
    }

    std::array<uint64_t, BITS> bit_matches;
    try
    {
        bit_matches = structure_in_hash_functions::analyze(options);
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "Analysis failed: %s\n", error.what());
#if defined(USE_MPI)
        MPI_Finalize();
#endif
        return 1;
    }

    if (world_rank == 0)
    {
        printf("%s", hashname);

        for (int b = 0; b < BITS; b++)
        {
            printf(",%" PRIu64, bit_matches[b]);
        }

        printf("\n");
    }

#if defined(USE_MPI)
    MPI_Finalize();
#endif

    return 0;
}

int usage(char* name)
{
    printf("Usage: %s [OPTIONS] <hashname>\n\n", name);
    printf("Analyzes patterns in hash functions by extracting neighborhoods and counting matches.\n\n");
    printf("POSITIONAL ARGUMENTS:\n");
    printf("  <hashname>              Name of the hash function to analyze (e.g., 'pcg3d', 'xxhash_3', etc.)\n");
    printf("                          Ignored if -f/--file is used.\n\n");
    
    printf("POSITION & SAMPLING OPTIONS:\n");
    printf("  -x <value>              Initial X coordinate to start sampling (default: 0)\n");
    printf("  -y <value>              Initial Y coordinate to start sampling (default: 0)\n");
    printf("  -z <value>              Initial Z coordinate to start sampling (default: 0)\n");
    printf("  -u <value>              Initial W coordinate to start sampling (default: 0)\n");
    printf("  -r                      Use random starting positions for X, Y, Z, W (overrides -x, -y, -z, -u)\n\n");
    
    printf("SEARCH WINDOW DIMENSIONS (size of data to analyze):\n");
    printf("  -w, --width <value>     Width of the search window (default: 128)\n");
    printf("  -h, --height <value>    Height of the search window (default: 128)\n");
    printf("  -d, --depth <value>     Depth of the search window (default: 1)\n");
    printf("  -t, --trength <value>   Trength of the search window (default: 1)\n\n");
    
    printf("NEIGHBORHOOD DIMENSIONS (kernel size for pattern extraction):\n");
    printf("  -i, --nwidth <value>    Neighborhood width (default: 5)\n");
    printf("  -j, --nheight <value>   Neighborhood height (default: 5)\n");
    printf("  -k, --ndepth <value>    Neighborhood depth (default: 1)\n");
    printf("  -l, --ntrength <value>  Neighborhood trength (default: 1)\n\n");
    
    printf("INPUT/OUTPUT OPTIONS:\n");
    printf("  -f <filename>           Read search window data from binary file instead of generating from hash\n");
    printf("  -b <bit>                Analyze only a specific bit (0-31) instead of all bits\n");
    printf("  -v, --verbose           Enable verbose output (prints progress and detailed statistics)\n\n");

    printf("MULTI-DIMENSIONAL OUTPUT HASH FUNCTIONS:\n");
    printf("  hash                    Analyze the x component of hash (no component specified)\n");
    printf("  hash.x                  Analyze the x component of hash\n");
    printf("  hash.y                  Analyze the y component of hash\n");
    printf("  hash.z                  Analyze the z component of hash\n");
    printf("  hash.w                  Analyze the w component of hash\n");
    
    printf("EXAMPLES:\n");
    printf("  %s lcg                                           # Analyze the 'lcg' hash\n", name);
    printf("  %s pcg3d.z                                       # Analyze the z component of the 'pcg3d' hash\n", name);
    printf("  %s -w 256 -h 256 -i 7 -j 7 xxhash32_2            # 256x256 buffer with 7x7 neighborhoods\n", name);
    printf("  %s -b 15 -v murmur3_2                            # Analyze only bit 15 with verbose output\n", name);
    printf("  %s -f data.bin -w 512 -h 512 hash                # Read data from file\n", name);
    printf("  %s -r -w 256 -h 256 -d 256 -i 5 -j 5 -k 5 pcg3d  # 3D analysis with random starting position\n", name);
    return 0;
}
