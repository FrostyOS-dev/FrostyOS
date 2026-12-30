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

#ifndef _VFS_HPP
#define _VFS_HPP

#include <stdint.h>
#include <time.h>

#include <Scheduling/Mutex.hpp>
#include <Scheduling/Process.hpp>

#define DEFAULT_DIR_MODE 0755
#define DEFAULT_FILE_MODE 0644
#define DEFAULT_SYMLINK_MODE 0777

#define NAME_MAX 255
#define PATH_MAX 511

#define DT_UNKNOWN 0
#define DT_FIFO 1
#define DT_CHR 2
#define DT_DIR 4
#define DT_BLK 6
#define DT_REG 8
#define DT_LNK 10
#define DT_SOCK 12
#define DT_WHT 14

#define ACCESS_X 1
#define ACCESS_W 2
#define ACCESS_R 4

#define S_PERMMASK 07777

typedef int gid_t;
typedef int uid_t;
typedef unsigned int mode_t;
typedef int64_t ino_t;
typedef long off_t;
typedef uint64_t dev_t;
typedef unsigned long nlink_t;
typedef long blksize_t;
typedef uint64_t blkcnt_t;

/* Based on the Sun VFS Design */

namespace Net {
    class Socket;
}

namespace FS {

    class VNode;

    enum class FSType {
        TempFS,
        DevTempFS,
        Invalid
    };

    enum class VType {
        NON,  // No type
        REG,  // Regular File
        DIR,  // Directory
        BLK,  // Block device
        CHR,  // Character device
        LNK,  // Symbolic link
        SOCK, // Socket
        FIFO, // Named pipe
        BAD   // Bad or dead file
    };

    struct VAttr {
        VType type;           // vnode type
        uint16_t mode;        // access mode
        uid_t uid;         // owner uid
        gid_t gid;         // owner gid
        FSType fsid;             // fs id
        ino_t inode;        // inode number
        int nlinks;           // number of links
        uint64_t size;        // file size
        uint64_t fsBlockSize; // block size
        timespec atime;       // last access time
        timespec mtime;       // last modification time
        timespec ctime;       // last change time
        uint64_t blocks;      // space used
    };

    struct Dentry {
        ino_t inode;
        off_t offset;
        uint16_t recordLen;
        uint8_t type;
        char name[NAME_MAX + 1];
    };

    struct RenameEnd {
        const char* parent;
        const char* name;
        VNode* cwd;
        bool trailingSlash;
    };

    class VFS {
    public:
        VFS();
        virtual ~VFS();

        virtual int Mount(VNode* nodeCovered, int flags, void* backing, const Credential& cred) = 0;
        virtual int Unmount() = 0;
        virtual int StatFS() = 0;
        virtual int Sync() = 0;

        virtual VFS* GetNext();
        virtual void SetNext(VFS* vfs);

        virtual VNode* GetCoveredVNode();
        virtual VNode* GetRoot();
        virtual FSType GetType() = 0;

        ino_t GetInodeNum();

        dev_t GetDevNum() const;
        void SetDevNum(dev_t dev);

        virtual void Lock();
        virtual void Unlock();

    protected:
        VFS* m_next;
        Mutex m_lock;
        VNode* m_nodeCovered;
        VNode* m_root;
        int m_flags;
        ino_t m_nextInodeNum;
        dev_t m_devNum;
    };

    class VNode {
    public:
        VNode(VFS* vfs);
        virtual ~VNode();

        virtual int Open(int flags, const Credential& cred) = 0;
        virtual int Close(int flags, const Credential& cred) = 0;
        virtual int Read(void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) = 0;
        virtual int Write(const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) = 0;
        virtual int Lookup(const char* name, size_t nameLen, VNode** out, const Credential& cred) = 0;
        virtual int Create(VNode* parent, const char* name, size_t nameLen, VAttr* attr, const Credential& cred) = 0;
        virtual int GetAttr(VAttr* out) = 0;
        virtual int SetAttr(const VAttr& attr) = 0;
        virtual int GetDents(Dentry* buffer, size_t count, uint64_t offset, size_t* readCount) = 0;
        virtual int Access(int mode, const Credential& cred, bool lock = true); // callers must not have the vnode lock held
        virtual int Link(VNode* target, const char* name, size_t nameLen, const Credential& cred) = 0;
        virtual int Unlink(VNode* child, const char* name, size_t nameLen, const Credential& cred) = 0;
        virtual int RemoveChild(VNode* child); // Kernel-only removal of a direct child
        virtual int Symlink(const char* path, size_t pathLen, const Credential& cred) = 0;
        virtual int ReadLink(char* buffer, size_t size, const Credential& cred) = 0;
        virtual int Mmap(uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred) = 0;
        virtual int Munmap() = 0;
        virtual int Resize(uint64_t newSize, const Credential& cred) = 0;
        virtual int Rename(VNode* child, const char* oldName, size_t oldNameLen, VNode* newParent, const char* newName, size_t newNameLen, VNode* replaced, const Credential& cred) = 0;
        virtual int GetName(char* buf, size_t size, size_t* realSize) = 0;
        virtual int Ioctl(size_t op, void* arg, int* result, Process* proc, const Credential& cred) = 0; // returns 0 on success, positive value on fail
        virtual int Isatty();
        virtual bool HasChildren() = 0;

        virtual bool IsUnlinked(); // true once no names are left
        virtual void SetUnlinked(bool unlinked);

        virtual VFS* GetVFS();
        virtual VFS* GetMountedVFS();
        virtual VType GetType();
        virtual uint64_t& GetRefCount();
        virtual VNode* GetParent();

        virtual void SetMountedVFS(VFS* vfs);

        virtual EventWaitQueue* GetPollQueue(uint32_t events);
        virtual uint32_t PollReady(uint32_t events);

        // Per-open-file-description versions for device nodes. FileDescriptor calls these for CHR vnodes, standard ones otherwise.
        virtual int OpenDescription(int flags, const Credential& cred, void** priv) {
            *priv = nullptr;
            return 0;
        }
        virtual int CloseDescription(void* priv, int flags, const Credential& cred) { return 0; }
        virtual int ReadDescription(void* priv, void* out, size_t size, int flags, uint64_t offset, size_t* bytesRead, const Credential& cred) { return Read(out, size, flags, offset, bytesRead, cred); }
        virtual int WriteDescription(void* priv, const void* in, size_t size, int flags, uint64_t offset, size_t* bytesWritten, const Credential& cred) { return Write(in, size, flags, offset, bytesWritten, cred); }
        virtual int MmapDescription(void* priv, uint64_t offset, size_t size, VMM::MemoryObject** obj, const Credential& cred);
        virtual int IoctlDescription(void* priv, size_t op, void* arg, int* result, Process* proc, const Credential& cred) { return Ioctl(op, arg, result, proc, cred); }
        virtual EventWaitQueue* GetPollQueueDescription(void* priv, uint32_t events) { return GetPollQueue(events); }
        virtual uint32_t PollReadyDescription(void* priv, uint32_t events) { return PollReady(events); }

        virtual void Lock();
        virtual void Unlock();

        virtual void SetBoundSocket(Net::Socket* sock);
        virtual Net::Socket* GetBoundSocket();

    protected:
        VAttr m_attr;
        Mutex m_lock;
        uint64_t m_refCount;
        VFS* m_vfs; // Parent VFS
        VFS* m_vfsMounted; // VFS that is mounted here
        VNode* m_parent;
        bool m_unlinked;
        Net::Socket* m_boundSocket;
    };

    void RefVNode(VNode* node); // Increment refCount of a VNode
    void UnrefVNode(VNode* node); // Decrement refCount of a VNode, and delete it if refCount is 0.

    int VFS_Init();
    int VFS_MountRoot(FSType type, int flags, void* backing, const Credential& cred); // flags and backing are currently unusued
    int VFS_Mount(FSType type, const char* path, int flags, void* backing, VNode* cwd, const Credential& cred);

    // followSymlink is only for the last path segment
    int VFS_LookupPath(const char* path, VNode** vnode, VFS** vfs, VNode* cwd, const Credential& cred, bool followSymlink = true);

    int VFS_Create(const char* path, const char* name, VType type, mode_t mode, VNode* cwd, const Credential& cred, VNode* vnode = nullptr, VNode** outVNode = nullptr, const char* dest = nullptr);
    int VFS_CreateSymlinkTo(const char* path, const char* name, VNode* target, bool relative, VNode* cwd, const Credential& cred, mode_t mode = DEFAULT_SYMLINK_MODE, VNode** outVNode = nullptr);

    int VFS_Open(const char* path, int flags, VNode** out, VNode* cwd, const Credential& cred);
    int VFS_OpenExec(const char* path, VNode** out, VAttr* outAttr, VNode* cwd, const Credential& cred);
    int VFS_Close(VNode* vnode, const Credential& cred);

    VMM::Protection VFS_MaxMapProtection(int openFlags, int mapFlags);

    // Map a vnode into memory. Flags are assumed to be pre-validated.
    int VFS_MapFile(void* hint, size_t length, VMM::Protection prot, VMM::Protection maxProt, int flags, bool user, VNode* vnode, uint64_t offset, void** addr, VMM::VMM* vmm, const Credential& cred);
    int VFS_MapObject(void* hint, size_t length, VMM::Protection prot, VMM::Protection maxProt, int flags, bool user, VMM::MemoryObject* obj, uint64_t offset, void** addr, VMM::VMM* vmm);

    int VFS_BuildPath(VNode* vnode, char* buf, size_t size, const Credential& cred);
    int VFS_BuildRelativePath(VNode* fromDir, VNode* to, char* buf, size_t size, const Credential& cred);

    int VFS_Chmod(VNode* vnode, mode_t mode, const Credential& cred);
    int VFS_Chown(VNode* vnode, uid_t uid, gid_t gid, const Credential& cred);

    void VFS_ClearSetID(VNode* vnode, const Credential& cred); // caller must hold vnode's lock

    int VFS_Link(VNode* target, const char* path, const char* name, VNode* cwd, const Credential& cred, bool trailingSlash);
    int VFS_Unlink(const char* path, const char* name, VNode* cwd, const Credential& cred, bool removeDir, bool trailingSlash);
    int VFS_KernelRemove(VNode* base, const char* path, const Credential& cred); // kernel only

    int VFS_Truncate(VNode* vnode, uint64_t size, const Credential& cred, bool clearSID = true); // clearSID: allow clearing of the set-id and set-gid bits

    uint8_t VFS_GetPosixType(VType type);

    int VFS_Rename(RenameEnd& from, RenameEnd& to, const Credential& cred);
};

#endif /* _VFS_HPP */