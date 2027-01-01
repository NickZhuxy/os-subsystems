// Single-thread callback cost, excluding mount setup and kernel transport.
#define main mount_entry
#include "legacy_fuse_adapter.cpp"
#undef main
#include <chrono>
#include <unistd.h>

fuse_context local{};
extern "C" fuse_context* __wrap_fuse_get_context() { return &local; }
int main() {
    char dir[] = "/tmp/cost-XXXXXX";
    if (!mkdtemp(dir)) return 2;
    std::string path = std::string(dir) + "/image";
    os::fs::format(path);
    callbacks::Mount mount(path.c_str());
    unlink(path.c_str());
    rmdir(dir);
    local.private_data = &mount;
    mount.image.mkdir("/d");
    mount.image.create("/d/x");
    for (int i=0; i<7; ++i) {
        auto start = std::chrono::steady_clock::now();
        for (int j=0; j<10000; ++j) {
            fuse_file_info info{};
            if (callbacks::opendir("/d",&info) || mount.directories.at(info.fh).entries.size()!=3 ||
                callbacks::releasedir("/d",&info)) return 1;
        }
        std::cout << std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count() << '\n';
    }
}
