/*
Copyright (©) 2026  Frosty515

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef _SYSCALL_FILE_HPP
#define _SYSCALL_FILE_HPP

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "Signal.hpp"

typedef long ssize_t;
typedef int gid_t;
typedef int uid_t;
typedef unsigned int mode_t;
typedef int64_t ino_t;
typedef long off_t;
typedef uint64_t dev_t;
typedef unsigned long nlink_t;
typedef long blksize_t;
typedef uint64_t blkcnt_t;

struct Stat {
    dev_t dev;
    ino_t ino;
    nlink_t nlink;
    mode_t mode;
    uid_t uid;
    gid_t gid;
    unsigned int _pad0;
    dev_t rdev;
    off_t size;
    blksize_t blksize;
    blkcnt_t blocks;
    timespec atime;
    timespec mtime;
    timespec ctime;
    long _unused[3];
};

#define O_PATH 010000000

#define O_ACCMODE  03
#define O_RDONLY   00
#define O_WRONLY   01
#define O_RDWR     02

#define O_CREAT         0100
#define O_EXCL          0200
#define O_NOCTTY        0400
#define O_TRUNC        01000
#define O_APPEND       02000
#define O_NONBLOCK     04000
#define O_DSYNC       010000
#define O_ASYNC       020000
#define O_DIRECT      040000
#define O_LARGEFILE  0100000
#define O_DIRECTORY  0200000
#define O_NOFOLLOW   0400000
#define O_NOATIME   01000000
#define O_CLOEXEC   02000000
#define O_SYNC      04010000
#define O_RSYNC     04010000

#define S_IRWXU 00700
#define S_IRUSR 00400
#define S_IWUSR 00200
#define S_IXUSR 00100
#define S_IRWXG 00070
#define S_IRGRP 00040
#define S_IWGRP 00020
#define S_IXGRP 00010
#define S_IRWXO 00007
#define S_IROTH 00004
#define S_IWOTH 00002
#define S_IXOTH 00001
#define S_ISUID 04000
#define S_ISGID 02000
#define S_ISVTX 01000

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

#define AT_SYMLINK_NOFOLLOW 0x100
#define AT_SYMLINK_FOLLOW 0x400
#define AT_EMPTY_PATH 0x1000
#define AT_FDCWD -100
#define AT_REMOVEDIR 0x200
#define AT_EACCESS 0x200

#define F_DUPFD            0
#define F_GETFD            1
#define F_SETFD            2
#define F_GETFL            3
#define F_SETFL            4
#define F_DUPFD_CLOEXEC 1030

#define FD_CLOEXEC 1

#define O_OPEN_ONLY_FLAGS (O_CREAT | O_EXCL | O_NOCTTY | O_TRUNC | O_CLOEXEC)
#define O_SETFL_MASK (O_APPEND | O_NONBLOCK | O_ASYNC | O_DIRECT | O_NOATIME)

#define UTIME_NOW ((1l << 30) - 1l)
#define UTIME_OMIT ((1l << 30) - 2l)

struct PollFD {
    int fd;
    short events;
    short revents;
};

struct UGIDs {
    uid_t owner;
    gid_t group;
};

struct LinkPaths {
    const char* oldPath;
    size_t oldSize;
    const char* newPath;
    size_t newSize;
};

typedef unsigned long nfds_t;

// pathLen does NOT include null-termination
int sys_openat(int dirFD, const char* path, size_t pathLen, int flags, mode_t mode);
int sys_close(int fd);

ssize_t sys_read(int fd, void* buf, size_t count);
ssize_t sys_write(int fd, const void* buf, size_t count);

ssize_t sys_pread(int fd, void* buf, size_t count, off_t offset);
ssize_t sys_pwrite(int fd, const void* buf, size_t count, off_t offset);

off_t sys_seek(int fd, off_t offset, int whence);

int sys_isatty(int fd);

int sys_getdents(int fd, void* buf, size_t maxRead, size_t* bytesRead);

int sys_getcwd(char* buf, size_t size);

int sys_symlinkat(int dirFD, const char* target, size_t targetLen, const char* linkPath, size_t linkLen);

int sys_chdir(const char* path, size_t pathLen);
int sys_fchdir(int fd);

// Return value != 0 indicates error, actual result is stored in result
int sys_ioctl(int fd, size_t op, void* arg, int* result);

int sys_fstatat(int fd, const char* path, size_t pathLen, Stat* stat, int flags);

int sys_mkdirat(int dirFD, const char* path, size_t pathLen, mode_t mode);

int sys_poll(PollFD* fds, nfds_t nfds, int timeout);
int sys_ppoll(PollFD* fds, nfds_t nfds, const timespec* ts, const sigset_t* mask);

int sys_fchmodat(int fd, const char* path, size_t pathLen, mode_t mode, int flags);
int sys_fchownat(int fd, const char* path, size_t pathLen, UGIDs ids, int flags);

int sys_unlinkat(int dirFD, const char* path, size_t pathLen, int flags);

int sys_fcntl(int fd, int op, uint64_t arg);

int sys_dup(int fd, int flags);
int sys_dup2(int fd, int newFD, int flags);

int sys_truncate(const char* path, size_t pathLen, off_t size);
int sys_ftruncate(int fd, off_t size);

int sys_pipe(int* fds, int flags);

int sys_faccessat(int dirfd, const char* path, size_t pathLen, int mode, int flags);

mode_t sys_umask(mode_t mode);

int sys_renameat(uint64_t fds, const char* oldPath, size_t oldPathLen, const char* newPath, size_t newPathLen);

ssize_t sys_readlinkat(int dirfd, const char* path, size_t pathLen, void* buffer, size_t maxSize);

int sys_utimensat(int dirfd, const char* path, size_t pathLen, const timespec* times, int flags);

int sys_linkat(int oldDirFD, int newDirFD, const LinkPaths* paths, int flags);

#endif /* _SYSCALL_FILE_HPP */