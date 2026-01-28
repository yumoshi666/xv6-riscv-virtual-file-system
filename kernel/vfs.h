// Virtual File System (VFS) header file

#ifndef VFS_H
#define VFS_H

#include "types.h"
#include "ext2.h"

// Forward declarations
struct inode;
struct file;
struct spinlock;
struct sleeplock;
struct buf;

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

// Free block list structure
typedef struct free_block_list {
  uint* blocks;    // Array of free block numbers
  int count;       // Current number of free blocks
  int capacity;    // Array capacity
} free_block_list_t;

// Mount point structure
struct mount {
  struct spinlock lock;      // mount point lock
  struct inode* root;        // root inode of mounted file system
  uint dev;                  // device number
  enum fs_type type;         // file system type
  struct fs_ops* ops;        // file system operations
  char devname[32];          // device name
  char mountpoint[64];       // mount point path
  struct mount* next;        // next mount point
  // ext2 specific fields
  struct ext2_super_block* ext2_sb;  // ext2 super block
  struct ext2_group_desc* ext2_gd;    // ext2 group descriptors (for group 0)
  struct ext2_group_desc* ext2_gds;   // ext2 group descriptors (for all groups)
  uint ext2_group_count;              // number of block groups
  free_block_list_t free_blocks;      // free block list
};

// File system type registration
struct fs_type_desc {
  enum fs_type type;
  char* name;
  struct fs_ops* ops;
  struct fs_type_desc* next;
};

#endif // VFS_H