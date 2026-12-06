// SPDX-License-Identifier: GPL-3.0-or-later
#include "video_out.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "atlas_ops.h"

namespace apd {

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }   // x86-64: little-endian

bool VideoOut::open(const std::string &path, unsigned nslot, std::string *err)
{
    close(false);
    if (nslot < 1 || nslot > 4) nslot = 3;
    struct stat st;
    if (lstat(path.c_str(), &st) == 0 && !S_ISREG(st.st_mode)) {
        *err = path + " is not a regular file";
        return false;
    }
    int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        *err = path + ": " + strerror(errno);
        return false;
    }
    fchmod(fd, 0644);
    fd_ = fd;
    path_ = path;
    nslot_ = nslot;
    w_ = h_ = 0;
    slot_ = 0;
    seq_ = 0;
    return true;
}

/* The file and its mapping big enough for nslot frames of w x h, the header
 * rewritten for that size. */
bool VideoOut::fit(uint32_t w, uint32_t h, std::string *err)
{
    if (fd_ < 0) {
        *err = "video file not open";
        return false;
    }
    if ((w & 1) || (h & 1) || w < 16 || h < 16 || w > 2048 || h > 2048) {
        *err = "bad video size " + std::to_string(w) + "x" + std::to_string(h);
        return false;
    }
    if (w == w_ && h == h_ && map_) return true;
    size_t need = kHead + size_t(nslot_) * w * h * 3 / 2;
    if (need > map_len_) {
        if (map_) munmap(map_, map_len_);
        map_ = nullptr;
        if (ftruncate(fd_, (off_t)need) != 0) {
            *err = std::string("ftruncate: ") + strerror(errno);
            return false;
        }
        void *m = mmap(nullptr, need, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
        if (m == MAP_FAILED) {
            *err = std::string("mmap: ") + strerror(errno);
            return false;
        }
        map_ = (uint8_t *)m;
        map_len_ = need;
    }
    w_ = w;
    h_ = h;
    uint8_t *hd = map_;
    memset(hd + 36, 0, kHead - 36);
    put32(hd + 0, kMagic);
    put32(hd + 4, 1);
    put32(hd + 8, w);
    put32(hd + 12, h);
    put32(hd + 24, nslot_);
    put32(hd + 28, 1);   // BT.709: what an iPhone's mirroring stream is
    put32(hd + 32, 0);   // limited range
    return true;
}

uint8_t *VideoOut::next_slot()
{
    uint32_t next = (slot_ + 1) % nslot_;
    return map_ + kHead + size_t(next) * w_ * h_ * 3 / 2;
}

void VideoOut::publish()
{
    slot_ = (slot_ + 1) % nslot_;
    __atomic_store_n((uint32_t *)(map_ + 20), slot_, __ATOMIC_RELEASE);
    seq_++;
    __atomic_store_n((uint32_t *)(map_ + 16), seq_, __ATOMIC_RELEASE);
}

bool VideoOut::write_atlas(const uint8_t *atlas, uint32_t w, uint32_t h, std::string *err)
{
    if (!fit(w, h, err)) return false;
    atlas_to_i420(atlas, w, h, next_slot());
    publish();
    return true;
}

bool VideoOut::write_i420(const uint8_t *i420, uint32_t w, uint32_t h, std::string *err)
{
    if (!fit(w, h, err)) return false;
    memcpy(next_slot(), i420, size_t(w) * h * 3 / 2);
    publish();
    return true;
}

void VideoOut::close(bool remove)
{
    if (map_) munmap(map_, map_len_);
    map_ = nullptr;
    map_len_ = 0;
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    if (remove && !path_.empty()) unlink(path_.c_str());
}

}  // namespace apd
