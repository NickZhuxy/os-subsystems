// Exercise the historical high-level adapter with a per-thread FUSE context. Pause only at
// context lookup, outside Image locks. No directory data is mocked.
#define main mount_entry
#include "legacy_fuse_adapter.cpp"
#undef main
#include <barrier>
#include <thread>
#include <filesystem>
#include <unistd.h>

namespace {
thread_local fuse_context context{};
thread_local int pause_at = 0;
std::barrier phase(2);
}
extern "C" fuse_context* __wrap_fuse_get_context() {
    if (pause_at && --pause_at == 0) {
        phase.arrive_and_wait();
        phase.arrive_and_wait();
    }
    return &context;
}
int main() {
    char dir[] = "/tmp/dir-race-XXXXXX";
    if (!mkdtemp(dir)) return 2;
    std::string path = std::string(dir) + "/image";
    os::fs::format(path);
    callbacks::Mount mount(path.c_str());
    std::filesystem::remove(path);
    std::filesystem::remove(dir);
    context.private_data = &mount;
    mount.image.mkdir("/d");
    fuse_file_info info{};
    int status = -1;
    std::thread reader([&] {
        context.private_data = &mount;
        pause_at = 2;
        status = callbacks::opendir("/d", &info);
    });
    phase.arrive_and_wait();
    fuse_file_info file{};
    file.flags = O_RDWR;
    if (callbacks::create("/d/x",0644,&file) || callbacks::release("/d/x",&file)) std::abort();
    phase.arrive_and_wait();
    reader.join();
    if (status) return 2;
    const auto& snapshot = mount.directories.at(info.fh);
    auto n = snapshot.entries.size();
    auto bytes = snapshot.attributes.size;
    std::cout << "snapshot entries=" << n << " bytes=" << bytes
              << " current bytes=" << mount.image.stat("/d").size << '\n';
    // Append-only directory: two dot records and optionally the new file.
    if ((n != 2 && n != 3) || bytes != 64*n) return 1;
    return callbacks::releasedir("/d",&info);
}
