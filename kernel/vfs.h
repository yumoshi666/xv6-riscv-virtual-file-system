// Virtual File System (VFS) header file

#ifndef VFS_H
#define VFS_H

#include "types.h"

// Forward declarations
struct inode;
struct file;
struct spinlock;
struct sleeplock;

// File system types
enum fs_type {
  FS_XV6,    // xv6 file system
  FS_EXT2,   // ext2 file system
};

// File system operations interface
struct fs_ops {
  struct inode* (*alloc_inode)(uint dev, short type);
  void (*free_inode)(struct inode* ip);
  void (*read_inode)(struct inode* ip);
  void (*write_inode)(struct inode* ip);
  void (*truncate_inode)(struct inode* ip);
  int (*readi)(struct inode* ip, int user_dst, uint64 dst, uint off, uint n);
  int (*writei)(struct inode* ip, int user_src, uint64 src, uint off, uint n);
  int (*dirlookup)(struct inode* dp, char* name, uint* poff, struct inode** pip);
  int (*dirlink)(struct inode* dp, char* name, uint inum);
};

// Mount point structure
struct mount {
  struct spinlock lock;      // mount point lock
  struct inode* root;        // root inode of mounted file system
  uint dev;                  // device number
  enum fs_type type;         // file system type
  struct fs_ops* ops;        // file system operations
  char devname[32];          // device name
  struct mount* next;        // next mount point
};

// File system type registration
struct fs_type_desc {
  enum fs_type type;
  char* name;
  struct fs_ops* ops;
  struct fs_type_desc* next;
};

#endif // VFS_H