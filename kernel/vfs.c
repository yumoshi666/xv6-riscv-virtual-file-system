// Virtual File System (VFS) implementation

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "sleeplock.h"
#include "fs.h"
#include "buf.h"
#include "file.h"
#include "vfs.h"

// File system type list
static struct fs_type_desc* fs_types = 0;

// Mount point list
static struct mount* mounts = 0;
static struct spinlock mount_lock;

// xv6 file system operations
static struct fs_ops xv6_fs_ops;

// Initialize VFS
void
vfsinit(void)
{
  initlock(&mount_lock, "mounts");
  
  // Register xv6 file system
  register_fs(FS_XV6, "xv6", &xv6_fs_ops);
  
  // Initialize ext2 file system
  ext2_fs_init();
}

// Register a file system type
int
register_fs(enum fs_type type, char* name, struct fs_ops* ops)
{
  struct fs_type_desc* desc = kalloc();
  if (desc == 0) {
    return -1;
  }
  
  desc->type = type;
  desc->name = name;
  desc->ops = ops;
  desc->next = fs_types;
  fs_types = desc;
  
  return 0;
}

// Get file system operations by type
struct fs_ops*
get_fs_ops(enum fs_type type)
{
  struct fs_type_desc* desc;
  for (desc = fs_types; desc; desc = desc->next) {
    if (desc->type == type) {
      return desc->ops;
    }
  }
  return 0;
}

// Mount a file system
struct mount*
mount_fs(uint dev, char* devname, enum fs_type type, char* mountpoint)
{
  struct mount* m;
  struct fs_ops* ops;
  
  // Find mount point inode
  struct inode* mount_inode = namei(mountpoint);
  if (mount_inode == 0) {
    return 0;
  }
  
  ilock(mount_inode);
  if (mount_inode->type != T_DIR) {
    iunlockput(mount_inode);
    return 0;
  }
  iunlock(mount_inode);
  
  // Allocate mount structure
  m = kalloc();
  if (m == 0) {
    iput(mount_inode);
    return 0;
  }
  
  // Get file system operations
  ops = get_fs_ops(type);
  if (ops == 0) {
    kfree(m);
    iput(mount_inode);
    return 0;
  }
  
  // Initialize mount structure
  initlock(&m->lock, "mount");
  m->dev = dev;
  m->type = type;
  m->ops = ops;
  m->root = 0;
  m->next = 0;
  // Initialize ext2 specific fields to NULL
  m->ext2_sb = 0;
  m->ext2_gd = 0;
  m->ext2_gds = 0;
  m->ext2_group_count = 0;
  // Initialize free block list
  m->free_blocks.blocks = 0;
  m->free_blocks.count = 0;
  m->free_blocks.capacity = 0;
  strncpy(m->devname, devname, sizeof(m->devname));
  m->devname[sizeof(m->devname)-1] = '\0';
  strncpy(m->mountpoint, mountpoint, sizeof(m->mountpoint));
  m->mountpoint[sizeof(m->mountpoint)-1] = '\0';
  
  // ext2 specific initialization
  if (type == FS_EXT2) {
    struct buf* bp = 0;
    struct ext2_super_block* sb = 0;
    
    // Try reading superblock from block 0 first (for block size >= 2048 bytes)
    bp = bread(dev, 0);
    if (bp == 0) {
      kfree(m);
      iput(mount_inode);
      return 0;
    }
    
    sb = (struct ext2_super_block*)bp->data;
    
    // If not a valid superblock, try block 1 (for 1024-byte block size)
    if (sb->s_magic != EXT2_SUPER_MAGIC) {
      brelse(bp);
      bp = bread(dev, 1);
      if (bp == 0) {
        kfree(m);
        iput(mount_inode);
        return 0;
      }
      sb = (struct ext2_super_block*)bp->data;
      
      if (sb->s_magic != EXT2_SUPER_MAGIC) {
        brelse(bp);
        kfree(m);
        iput(mount_inode);
        return 0;
      }
    }
    
    // Print superblock information for debugging
    // printf("ext2: s_magic=0x%x\n", sb->s_magic);
    // printf("ext2: s_inodes_per_group=%d, s_blocks_per_group=%d\n", 
    //        sb->s_inodes_per_group, sb->s_blocks_per_group);
    // printf("ext2: s_first_data_block=%d, s_log_block_size=%d\n", 
    //        sb->s_first_data_block, sb->s_log_block_size);
    
    // Allocate memory for superblock and copy it
    m->ext2_sb = kalloc();
    if (m->ext2_sb == 0) {
      brelse(bp);
      kfree(m);
      iput(mount_inode);
      return 0;
    }
    // Only copy the first 128 bytes of the superblock (the critical part)
    memmove(m->ext2_sb, sb, sizeof(struct ext2_super_block));
    
    // Calculate the block size
    uint block_size = 1024 << sb->s_log_block_size;
    
    // Calculate the location of group descriptors
    // Group descriptors follow the superblock
    uint gdt_block;
    if (block_size == 1024) {
      // For 1024-byte block size, superblock is in block 1, so group descriptors start at block 2
      gdt_block = 2;
    } else {
      // For larger block sizes, superblock is in block 0, so group descriptors start at block 1
      gdt_block = 1;
    }
    
    // Calculate number of block groups
    m->ext2_group_count = (sb->s_blocks_count + sb->s_blocks_per_group - 1) / sb->s_blocks_per_group;

    // Calculate how many bytes/blocks the GDT occupies (using xv6 BSIZE blocks)
    uint gdt_bytes = m->ext2_group_count * sizeof(struct ext2_group_desc);
    uint gdt_blocks = (gdt_bytes + BSIZE - 1) / BSIZE;

    // ext2 metadata we cache must fit into one page from kalloc
    if (gdt_bytes > PGSIZE) {
      brelse(bp);
      kfree(m->ext2_sb);
      kfree(m);
      iput(mount_inode);
      return 0;
    }

    // Allocate space for all group descriptors
    m->ext2_gds = kalloc();
    if (m->ext2_gds == 0) {
      brelse(bp);
      kfree(m->ext2_sb);
      kfree(m);
      iput(mount_inode);
      return 0;
    }

    // Read and copy the entire GDT
    for (uint i = 0; i < gdt_blocks; i++) {
      struct buf* gd_bp = bread(dev, gdt_block + i);
      if (gd_bp == 0) {
        kfree(m->ext2_gds);
        kfree(m->ext2_sb);
        brelse(bp);
        kfree(m);
        iput(mount_inode);
        return 0;
      }
      uint copied = i * BSIZE;
      uint remaining = gdt_bytes - copied;
      uint chunk = remaining < BSIZE ? remaining : BSIZE;
      memmove(((char*)m->ext2_gds) + copied, gd_bp->data, chunk);
      brelse(gd_bp);
    }

    // Keep a convenience pointer to group 0 descriptor
    m->ext2_gd = &m->ext2_gds[0];

    // Initialize free block list
    m->free_blocks.capacity = 1024; // Initial capacity
    m->free_blocks.blocks = kalloc();
    if (m->free_blocks.blocks == 0) {
      kfree(m->ext2_gds);
      kfree(m->ext2_sb);
      brelse(bp);
      kfree(m);
      iput(mount_inode);
      return 0;
    }
    m->free_blocks.count = 0;
    
    brelse(bp);
  }
  
  // Get the root inode of the mounted file system, not the mount point
  // For ext2, the root inode number is 2; for xv6 it's ROOTINO (1).
  struct inode* fs_root = 0;
  if (type == FS_EXT2) {
    fs_root = iget(dev, 2);
  } else {
    fs_root = iget(dev, ROOTINO);
  }
  if (fs_root == 0) {
    // Release allocated resources
    if (type == FS_EXT2) {
      if (m->ext2_gd != 0) {
        kfree(m->ext2_gd);
      }
      if (m->ext2_sb != 0) {
        kfree(m->ext2_sb);
      }
    }
    kfree(m);
    iput(mount_inode);
    return 0;
  }
  m->root = fs_root;
  
  // Release the mount point inode
  iput(mount_inode);
  
  // Add to mount list
  acquire(&mount_lock);
  m->next = mounts;
  mounts = m;
  release(&mount_lock);
  
  return m;
}

// Unmount a file system
int
umount_fs(char* mountpoint)
{
  struct mount* m, *prev = 0;
  
  // Find mount point by path
  acquire(&mount_lock);
  for (m = mounts; m; prev = m, m = m->next) {
    if (m->root && strncmp(mountpoint, m->mountpoint, sizeof(m->mountpoint)) == 0) {
      // Found mount point
      break;
    }
  }
  
  if (m == 0) {
    release(&mount_lock);
    return -1;
  }
  
  // Save root inode pointer
  struct inode* root = m->root;
  
  release(&mount_lock);
  
  // Release root inode first (this calls truncate, which needs get_mount to work)
  // Must do this before removing from mount list so get_mount() can find it
  if (root) {
    iput(root);
  }
  
  // Now remove from mount list and cleanup
  acquire(&mount_lock);
  
  // Remove from list
  if (prev) {
    prev->next = m->next;
  } else {
    mounts = m->next;
  }
  
  release(&mount_lock);
  
  // ext2 specific cleanup
  if (m->type == FS_EXT2) {
    if (m->ext2_gds) {
      kfree(m->ext2_gds);
    } else if (m->ext2_gd) {
      // ext2_gd would only be non-null without ext2_gds in old code paths
      kfree(m->ext2_gd);
    }
    if (m->ext2_sb) {
      kfree(m->ext2_sb);
    }
    if (m->free_blocks.blocks) {
      kfree(m->free_blocks.blocks);
    }
  }
  
  kfree(m);
  
  return 0;
}

// Get mount point by device
struct mount*
get_mount(uint dev)
{
  struct mount* m;
  
  acquire(&mount_lock);
  for (m = mounts; m; m = m->next) {
    if (m->dev == dev) {
      release(&mount_lock);
      return m;
    }
  }
  release(&mount_lock);
  
  return 0;
}

// Get mount point by path
struct mount*
get_mount_by_path(char* path)
{
  struct mount* m;
  struct mount* best_match = 0;
  int best_match_len = 0;
  
  acquire(&mount_lock);
  
  // Traverse all mount points to find the best match
  for (m = mounts; m; m = m->next) {
    // 清理路径中的多余斜杠
    char clean_path[128];
    char* cp = clean_path;
    char* p = path;
    
    // 处理绝对路径
    if (*p == '/') {
      *cp++ = '/';
      p++;
    }
    
    // 复制路径，移除多余的斜杠
    while (*p) {
      if (*p != '/' || (cp > clean_path && *(cp-1) != '/')) {
        *cp++ = *p;
      }
      p++;
    }
    *cp = '\0';
    
    // 清理挂载点路径中的多余斜杠
    char clean_mountpoint[128];
    char* cmp = clean_mountpoint;
    char* mp = m->mountpoint;
    
    // 处理绝对路径
    if (*mp == '/') {
      *cmp++ = '/';
      mp++;
    }
    
    // 复制路径，移除多余的斜杠
    while (*mp) {
      if (*mp != '/' || (cmp > clean_mountpoint && *(cmp-1) != '/')) {
        *cmp++ = *mp;
      }
      mp++;
    }
    *cmp = '\0';
    
    int clean_mount_len = strlen(clean_mountpoint);
    
    // Check if the cleaned path starts with the cleaned mount point
    if (strncmp(clean_path, clean_mountpoint, clean_mount_len) == 0) {
      // Ensure the match is at a path boundary
      // Either the mount point is the entire path, or the next character is '/'
      if (clean_path[clean_mount_len] == '\0' || clean_path[clean_mount_len] == '/') {
        // Choose the longest matching mount point (for nested mounts)
        if (clean_mount_len > best_match_len) {
          best_match = m;
          best_match_len = clean_mount_len;
        }
      }
    }
  }
  
  // 添加文件系统类型提示
  if (best_match) {
    //char* fs_name = best_match->type == FS_XV6 ? "xv6" : "ext2";
    //printf("VFS: Path '%s' matches mount point '%s' (type: %s)\n", 
     ///      path, best_match->mountpoint, fs_name);
  } else {
    // 没有找到挂载点，默认为xv6文件系统
    // printf("VFS: Path '%s' accessing xv6 file system (no mount point)\n", path);
  }
  
  release(&mount_lock);
  
  return best_match;
}

// xv6 file system operations implementation

static struct inode*
xv6_alloc_inode(uint dev, short type)
{
  return ialloc(dev, type);
}

static void
xv6_free_inode(struct inode* ip)
{
  iput(ip);
}

static void
xv6_read_inode(struct inode* ip)
{
  // Already handled by ilock()
}

static void
xv6_write_inode(struct inode* ip)
{
  iupdate(ip);
}

static void
xv6_truncate_inode(struct inode* ip)
{
  itrunc(ip);
}

static int
xv6_readi(struct inode* ip, int user_dst, uint64 dst, uint off, uint n)
{
  return readi(ip, user_dst, dst, off, n);
}

static int
xv6_writei(struct inode* ip, int user_src, uint64 src, uint off, uint n)
{
  return writei(ip, user_src, src, off, n);
}

static int
xv6_dirlookup(struct inode* dp, char* name, uint* poff, struct inode** pip)
{
  struct inode* ip = dirlookup(dp, name, poff);
  if (ip == 0) {
    return -1;
  }
  *pip = ip;
  return 0;
}

static int
xv6_dirlink(struct inode* dp, char* name, uint inum)
{
  return dirlink(dp, name, inum);
}

// Initialize xv6 file system operations
static struct fs_ops xv6_fs_ops = {
  .alloc_inode = xv6_alloc_inode,
  .free_inode = xv6_free_inode,
  .read_inode = xv6_read_inode,
  .write_inode = xv6_write_inode,
  .truncate_inode = xv6_truncate_inode,
  .readi = xv6_readi,
  .writei = xv6_writei,
  .dirlookup = xv6_dirlookup,
  .dirlink = xv6_dirlink,
};