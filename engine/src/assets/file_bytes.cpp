#include "assets/file_bytes.h"

#include <fstream>
#include <stdexcept>

namespace cwg2 {

std::vector<uint8_t> readFileBytes(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error(path.string() + ": cannot open");
    const std::streamsize size = f.tellg();
    if (size < 0) throw std::runtime_error(path.string() + ": cannot determine size");
    f.seekg(0);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (size > 0 && !f.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error(path.string() + ": read error");
    return bytes;
}

}  // namespace cwg2
