#define FUSE_USE_VERSION 31
#include <fuse3/fuse_lowlevel.h>
#include "os/fs.hpp"
#include <iostream>
#include <mutex>
#include <unordered_map>
#include <sys/statvfs.h>
#include <system_error>
#include <fcntl.h>

namespace {
using namespace os::fs;
using Req = fuse_req_t;
using Id = fuse_ino_t;
using File = fuse_file_info;
struct Mount {
    Image image;
    // Hold across a namespace mutation and acquisition of its lookup pin.
    // Image never calls back into Mount. Data I/O uses only the Image lock.
    std::mutex names, directories;
    std::unordered_map<Handle,std::shared_ptr<const DirectorySnapshot>> snapshots;
    Handle next = 1;
    explicit Mount(const char* path) : image(path) {}
};
Mount& mount(Req r) { return *static_cast<Mount*>(fuse_req_userdata(r)); }
template<class F> void guard(Req r, F fn) noexcept {
    try { fn(mount(r)); }
    catch (const std::system_error& e) { fuse_reply_err(r,e.code().value()); }
    catch (const std::bad_alloc&) { fuse_reply_err(r,ENOMEM); }
    catch (...) { fuse_reply_err(r,EIO); }
}
void fill_stat(const os::fs::Stat& value, struct stat& result) {
    result = {}; result.st_ino = value.inode; result.st_nlink = value.links;
    result.st_uid = value.uid; result.st_gid = value.gid;
    result.st_mode = (value.directory ? S_IFDIR : S_IFREG) | value.mode;
    result.st_size = value.size; result.st_blksize = os::fs::block_size;
    result.st_mtim = {static_cast<time_t>(value.mtime_ns / 1000000000),static_cast<long>(value.mtime_ns % 1000000000)};
    result.st_ctim = {static_cast<time_t>(value.ctime_ns / 1000000000),static_cast<long>(value.ctime_ns % 1000000000)};
    result.st_atim = result.st_mtim; // This format does not track access time.
}
void entry(Req r, Mount& m, const ImagePath& path, File* created = nullptr) {
    fuse_entry_param e{};
    auto st = m.image.lookup(path);
    e.ino = st.inode;
    e.generation = st.generation;
    fill_stat(st,e.attr);
    int rc = created ? fuse_reply_create(r,&e,created) : fuse_reply_entry(r,&e);
    if (rc < 0) {
        try {
            m.image.forget(e.ino,1);
            if (created) m.image.release(created->fh);
        } catch (...) { std::cerr << "failed to release interrupted lookup\n"; }
    }
}
void attributes(Req r, Mount& m, Id id) {
    struct stat st{};
    fill_stat(m.image.stat(ImagePath(id)),st);
    fuse_reply_attr(r,&st,0);
}
void lookup(Req r, Id parent, const char* name) {
    guard(r,[&](Mount& m) {
        std::lock_guard lock(m.names);
        entry(r,m,ImagePath(parent,name));
    });
}
void forget(Req r, Id id, std::uint64_t n) {
    try { mount(r).image.forget(id,n); }
    catch (...) { std::cerr << "failed to forget inode " << id << '\n'; }
    fuse_reply_none(r);
}
void getattr(Req r, Id id, File*) {
    guard(r,[&](Mount& m) { attributes(r,m,id); });
}
void setattr(Req r, Id id, struct stat* st, int mask, File* f) {
    guard(r,[&](Mount& m) {
        auto path = ImagePath(id);
        if (mask & (FUSE_SET_ATTR_UID | FUSE_SET_ATTR_GID)) return (void)fuse_reply_err(r,EOPNOTSUPP);
        if (mask & FUSE_SET_ATTR_SIZE) {
            if (st->st_size < 0) return (void)fuse_reply_err(r,EINVAL);
            if (f) m.image.ftruncate(f->fh,st->st_size);
            else m.image.truncate(path,st->st_size);
        }
        if (mask & FUSE_SET_ATTR_MODE) m.image.chmod(path,st->st_mode);
        if (mask & (FUSE_SET_ATTR_MTIME | FUSE_SET_ATTR_MTIME_NOW)) {
            auto ts = st->st_mtim;
            if (mask & FUSE_SET_ATTR_MTIME_NOW) clock_gettime(CLOCK_REALTIME,&ts);
            if (ts.tv_sec < 0 || ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000)
                return (void)fuse_reply_err(r,EINVAL);
            m.image.set_mtime(path,std::uint64_t(ts.tv_sec)*1000000000 + ts.tv_nsec);
        }
        attributes(r,m,id);
    });
}
void create(Req r, Id parent, const char* name, mode_t mode, File* f) {
    guard(r,[&](Mount& m) {
        std::lock_guard lock(m.names);
        ImagePath path(parent,name);
        f->direct_io = 1;
        f->fh = m.image.create_open(path,mode,f->flags);
        try { entry(r,m,path,f); }
        catch (...) { m.image.release(f->fh); throw; }
    });
}
void open_file(Req r, Id id, File* f) {
    guard(r,[&](Mount& m) {
        f->direct_io = 1;
        f->fh = m.image.open(ImagePath(id),f->flags);
        if (fuse_reply_open(r,f) < 0) {
            try { m.image.release(f->fh); }
            catch (...) { std::cerr << "failed to release interrupted open\n"; }
        }
    });
}
void release(Req r, Id, File* f) {
    guard(r,[&](Mount& m) { m.image.release(f->fh); fuse_reply_err(r,0); });
}
void read_file(Req r, Id, std::size_t n, off_t off, File* f) {
    guard(r,[&](Mount& m) {
        if (off < 0) return (void)fuse_reply_err(r,EINVAL);
        auto data = m.image.read(f->fh,off,n);
        fuse_reply_buf(r,reinterpret_cast<const char*>(data.data()),data.size());
    });
}
void write_file(Req r, Id, const char* buf, std::size_t n, off_t off, File* f) {
    guard(r,[&](Mount& m) {
        if (off < 0 || n > 1024*1024) return (void)fuse_reply_err(r,EINVAL);
        fuse_reply_write(r,m.image.write(f->fh,off,{reinterpret_cast<const std::uint8_t*>(buf),n}));
    });
}
void make_dir(Req r, Id parent, const char* name, mode_t mode) {
    guard(r,[&](Mount& m) {
        std::lock_guard lock(m.names);
        ImagePath path(parent,name);
        m.image.mkdir(path,mode);
        entry(r,m,path);
    });
}
void remove_name(Req r, Id parent, const char* name, bool directory) {
    guard(r,[&](Mount& m) {
        std::lock_guard lock(m.names);
        ImagePath path(parent,name);
        if (directory) m.image.rmdir(path);
        else m.image.unlink(path);
        fuse_reply_err(r,0);
    });
}
void link_file(Req r, Id id, Id parent, const char* name) {
    guard(r,[&](Mount& m) {
        std::lock_guard lock(m.names);
        ImagePath path(parent,name);
        m.image.link(ImagePath(id),path);
        entry(r,m,path);
    });
}
void rename_file(Req r, Id p, const char* name, Id to, const char* dest, unsigned flags) {
    guard(r,[&](Mount& m) {
        if (flags) return (void)fuse_reply_err(r,EOPNOTSUPP);
        std::lock_guard lock(m.names);
        m.image.rename(ImagePath(p,name),ImagePath(to,dest));
        fuse_reply_err(r,0);
    });
}
void sync_file(Req r, Id, int, File*) {
    guard(r,[&](Mount& m) { m.image.sync(); fuse_reply_err(r,0); });
}
void statfs(Req r, Id) {
    guard(r,[&](Mount& m) {
        auto space = m.image.space();
        struct statvfs v{};
        v.f_bsize = v.f_frsize = block_size;
        v.f_blocks = space.blocks; v.f_bfree = v.f_bavail = space.free_blocks;
        v.f_files = space.inodes; v.f_ffree = v.f_favail = space.free_inodes; v.f_namemax = 56;
        fuse_reply_statfs(r,&v);
    });
}
void open_dir(Req r, Id id, File* f) {
    guard(r,[&](Mount& m) {
        auto snap = std::make_shared<const DirectorySnapshot>(m.image.snapshot(ImagePath(id)));
        std::lock_guard lock(m.directories);
        if (m.snapshots.size() >= 65536 || m.next == UINT64_MAX) return (void)fuse_reply_err(r,EMFILE);
        f->fh = m.next++;
        m.snapshots.emplace(f->fh,std::move(snap));
        if (fuse_reply_open(r,f) < 0) m.snapshots.erase(f->fh);
    });
}
void read_dir(Req r, Id, std::size_t n, off_t off, File* f) {
    guard(r,[&](Mount& m) {
        if (off < 0) return (void)fuse_reply_err(r,EINVAL);
        std::shared_ptr<const DirectorySnapshot> snap;
        {
            std::lock_guard lock(m.directories);
            snap = m.snapshots.at(f->fh);
        }
        std::vector<char> buf(n);
        std::size_t used = 0;
        for (std::size_t i=off; i<snap->entries.size(); ++i) {
            const auto& item = snap->entries[i];
            struct stat st{}; st.st_ino = item.inode;
            auto len = fuse_add_direntry(r,buf.data()+used,n-used,item.name.c_str(),&st,i+1);
            if (len > n-used) break;
            used += len;
        }
        fuse_reply_buf(r,buf.data(),used);
    });
}
void release_dir(Req r, Id, File* f) {
    guard(r,[&](Mount& m) {
        std::lock_guard lock(m.directories);
        m.snapshots.erase(f->fh);
        fuse_reply_err(r,0);
    });
}
}
int main(int argc, char** argv) {
    if (argc != 3) { std::cerr << "usage: fs_mount IMAGE MOUNTPOINT (foreground, owner-only mount)\n"; return 1; }
    try {
        Mount m(argv[1]);
        fuse_lowlevel_ops ops{};
        ops.lookup = lookup; ops.forget = forget; ops.getattr = getattr; ops.setattr = setattr;
        ops.create = create; ops.open = open_file; ops.release = release;
        ops.read = read_file; ops.write = write_file; ops.mkdir = make_dir;
        ops.unlink = [](Req r, Id p, const char* name){ remove_name(r,p,name,false); };
        ops.rmdir = [](Req r, Id p, const char* name){ remove_name(r,p,name,true); };
        ops.link = link_file; ops.rename = rename_file; ops.fsync = sync_file;
        ops.fsyncdir = sync_file; ops.statfs = statfs; ops.opendir = open_dir;
        ops.readdir = read_dir; ops.releasedir = release_dir;
        char option[] = "-o", permissions[] = "default_permissions";
        char* args[]{argv[0],option,permissions,nullptr};
        fuse_args options = FUSE_ARGS_INIT(3,args);
        auto session = fuse_session_new(&options,&ops,sizeof(ops),&m);
        fuse_opt_free_args(&options);
        if (!session) return 1;
        int result = 1;
        if (fuse_set_signal_handlers(session) == 0) {
            if (fuse_session_mount(session,argv[2]) == 0) {
                result = fuse_session_loop_mt(session,0);
                fuse_session_unmount(session);
            }
            fuse_remove_signal_handlers(session);
        }
        fuse_session_destroy(session);
        return result == 0 ? 0 : 1;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
