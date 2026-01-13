// ext2 file system implementation
// This file contains the implementation of ext2 file system operations
// for the xv6 Virtual File System (VFS)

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
#include "ext2.h"

// -------------------------- Global Variables -------------------------- //

// ext2 file system operations structure
// This structure contains pointers to all the ext2 file system operations
static struct fs_ops ext2_fs_ops;

// -------------------------- Block I/O Operations -------------------------- //

/**
 * Read a block from the ext2 file system
 * @param dev device number
 * @param blockno block number to read
 * @return pointer to the buffer containing the block, or 0 on error
 */
struct buf* ext2_bread(uint dev, uint blockno) {
  // Delegate to xv6's bread function for actual block reading
  return bread(dev, blockno);
}

/**
 * Write a block to the ext2 file system
 * @param bp buffer containing the block to write
 */
void ext2_bwrite(struct buf* bp) {
  // Delegate to xv6's bwrite function for actual block writing
  bwrite(bp);
}

/**
 * Release a block buffer
 * @param bp buffer to release
 */
void ext2_brelse(struct buf* bp) {
  // Delegate to xv6's brelse function for buffer release
  brelse(bp);
}

// -------------------------- Super Block Operations -------------------------- //

/**
 * Get the super block of an ext2 file system
 * @param dev device number
 * @return pointer to the ext2 super block, or 0 if not found
 */
struct ext2_super_block* ext2_get_superblock(uint dev) {
  // Get the mount point for the device
  struct mount* m = get_mount(dev);
  
  // Check if mount point exists and is an ext2 file system
  if (m == 0 || m->type != FS_EXT2) {
    return 0;
  }
  
  // Return the ext2 super block
  return m->ext2_sb;
}

// -------------------------- Inode Operations -------------------------- //

/**
 * Calculate the location of an inode in the ext2 file system
 * @param inum inode number
 * @param sb pointer to the ext2 super block
 * @param group_no pointer to store the block group number
 * @param group_inum pointer to store the inode number within the group
 * @param block_no pointer to store the block number containing the inode
 * @param block_off pointer to store the offset within the block
 */
void ext2_calc_inode_loc(uint inum, struct ext2_super_block* sb, 
                          uint* group_no, uint* group_inum, uint* block_no, uint* block_off) {
  // Calculate which block group the inode belongs to
  *group_no = (inum - 1) / sb->s_inodes_per_group;
  
  // Calculate the inode number within the block group
  *group_inum = (inum - 1) % sb->s_inodes_per_group;
  
  // Calculate the block number containing the inode
  // Formula: first_data_block + (group_no * (blocks_per_group + 3)) + 1 + (group_inum / inodes_per_block)
  // - 3: superblock, group descriptor, block bitmap
  // - 1: inode bitmap
  *block_no = sb->s_first_data_block + 
              (*group_no * (sb->s_blocks_per_group + 3)) + // 3: superblock, group desc, block bitmap
              1 + // inode bitmap
              (*group_inum / EXT2_INODES_PER_BLOCK);
  
  // Calculate the offset within the block where the inode starts
  *block_off = (*group_inum % EXT2_INODES_PER_BLOCK) * sizeof(struct ext2_inode);
}

/**
 * Read an ext2 inode from disk
 * @param dev device number
 * @param inum inode number to read
 * @return pointer to the ext2 inode, or 0 on error
 */
struct ext2_inode* ext2_read_ext2_inode(uint dev, uint inum) {
  // Get the super block
  struct ext2_super_block* sb = ext2_get_superblock(dev);
  if (sb == 0) {
    return 0;
  }
  
  // Calculate the inode location
  uint group_no, group_inum, block_no, block_off;
  ext2_calc_inode_loc(inum, sb, &group_no, &group_inum, &block_no, &block_off);
  
  // Read the block containing the inode
  struct buf* bp = ext2_bread(dev, block_no);
  if (bp == 0) {
    return 0;
  }
  
  // Get the inode from the block
  struct ext2_inode* ei = (struct ext2_inode*)(bp->data + block_off);
  
  // Allocate memory for the inode and copy it
  struct ext2_inode* result = kalloc();
  if (result == 0) {
    ext2_brelse(bp);
    return 0;
  }
  
  // Copy the inode data
  memmove(result, ei, sizeof(struct ext2_inode));
  
  // Release the buffer
  ext2_brelse(bp);
  
  return result;
}

/**
 * Convert an ext2 inode to an xv6 inode
 * @param ei pointer to the ext2 inode
 * @param ip pointer to the xv6 inode to populate
 */
void ext2_to_xv6_inode(struct ext2_inode* ei, struct inode* ip) {
  // Convert file type from ext2 to xv6 format
  if (ei->i_mode & 0x4000) { // directory
    ip->type = T_DIR;
  } else if (ei->i_mode & 0x8000) { // regular file
    ip->type = T_FILE;
  } else {
    ip->type = T_DEVICE;
  }
  
  // Convert other inode fields
  ip->size = ei->i_size;
  ip->nlink = ei->i_links_count;
  
  // Copy direct block pointers (xv6 supports NDIRECT direct blocks)
  for (int i = 0; i < NDIRECT; i++) {
    ip->addrs[i] = ei->i_block[i];
  }
  
  // Copy the indirect block pointer (xv6 supports 1 indirect block)
  if (ei->i_block[NDIRECT] != 0) {
    ip->addrs[NDIRECT] = ei->i_block[NDIRECT];
  }
  
  // Note: xv6 doesn't support double or triple indirect blocks,
  // so we ignore ei->i_block[13] and ei->i_block[14]
}

/**
 * Convert an xv6 inode to an ext2 inode
 * @param ip pointer to the xv6 inode
 * @param ei pointer to the ext2 inode to populate
 */
void xv6_to_ext2_inode(struct inode* ip, struct ext2_inode* ei) {
  // Convert file type from xv6 to ext2 format
  if (ip->type == T_DIR) {
    ei->i_mode = 0x4000; // directory
  } else if (ip->type == T_FILE) {
    ei->i_mode = 0x8000; // regular file
  } else {
    ei->i_mode = 0xA000; // device
  }
  
  // Convert other inode fields
  ei->i_size = ip->size;
  ei->i_links_count = ip->nlink;
  
  // Set default times (xv6 doesn't track these)
  ei->i_atime = 0;
  ei->i_mtime = 0;
  ei->i_ctime = 0;
  
  // Copy block pointers from xv6 inode to ext2 inode
  // xv6 supports NDIRECT direct blocks + 1 indirect block
  for (int i = 0; i < NDIRECT+1; i++) {
    ei->i_block[i] = ip->addrs[i];
  }
  
  // Initialize remaining block pointers to 0
  // ext2 supports 12 direct + 1 indirect + 1 double indirect + 1 triple indirect = 15 block pointers
  for (int i = NDIRECT+1; i < 15; i++) {
    ei->i_block[i] = 0;
  }
}

// -------------------------- Directory Operations -------------------------- //

/**
 * Read a directory entry from a directory block
 * @param bp buffer containing the directory block
 * @param offset pointer to the current offset within the block
 * @param remaining pointer to the remaining bytes in the block
 * @return pointer to the directory entry, or 0 if no more entries
 */
struct ext2_dir_entry* ext2_read_dir_entry(struct buf* bp, uint* offset, uint* remaining) {
  // Check if there's enough space for a directory entry
  if (*remaining < sizeof(struct ext2_dir_entry)) {
    return 0;
  }
  
  // Get the directory entry at the current offset
  struct ext2_dir_entry* de = (struct ext2_dir_entry*)(bp->data + *offset);
  
  // Check if this is a valid entry
  if (de->rec_len == 0) {
    return 0;
  }
  
  // Update the offset and remaining bytes
  *offset += de->rec_len;
  *remaining -= de->rec_len;
  
  return de;
}

/**
 * Find a directory entry by name
 * @param dp pointer to the directory inode
 * @param name name of the file or directory to find
 * @return pointer to the directory entry, or 0 if not found
 */
struct ext2_dir_entry* ext2_find_dir_entry(struct inode* dp, char* name) {
  uint off = 0;
  
  // Read each block of the directory
  while (off < dp->size) {
    // Calculate block number and offset within the block
    uint bn = off / BSIZE;
    uint bo = off % BSIZE;
    
    // Read the block
    struct buf* bp = bread(dp->dev, bn);
    if (bp == 0) {
      return 0;
    }
    
    // Search for the entry in this block
    uint offset = bo;
    uint remaining = BSIZE - bo;
    
    while (remaining > 0) {
      // Read the next directory entry
      struct ext2_dir_entry* de = ext2_read_dir_entry(bp, &offset, &remaining);
      if (de == 0) {
        break;
      }
      
      // Check if this is the entry we're looking for
      if (de->inode != 0 && de->name_len == strlen(name) && 
          strncmp(de->name, name, de->name_len) == 0) {
        brelse(bp);
        return de;
      }
    }
    
    // Release the buffer and move to the next block
    brelse(bp);
    off += BSIZE;
  }
  
  // Entry not found
  return 0;
}

/**
 * Add a directory entry
 * @param dp pointer to the directory inode
 * @param name name of the file or directory to add
 * @param inum inode number of the file or directory
 * @return 0 on success, -1 on error
 */
int ext2_add_dir_entry(struct inode* dp, char* name, uint inum) {
  uint off = 0;
  
  // Read each block of the directory
  while (off < dp->size) {
    // Calculate block number and offset within the block
    uint bn = off / BSIZE;
    uint bo = off % BSIZE;
    
    // Read the block
    struct buf* bp = bread(dp->dev, bn);
    if (bp == 0) {
      return -1;
    }
    
    // Search for a free entry in this block
    uint offset = bo;
    uint remaining = BSIZE - bo;
    
    while (remaining > 0) {
      // Read the next directory entry
      struct ext2_dir_entry* de = ext2_read_dir_entry(bp, &offset, &remaining);
      if (de == 0) {
        break;
      }
      
      // Check if this entry is free (inode number is 0)
      if (de->inode == 0) {
        // Use this entry for the new file/directory
        de->inode = inum;
        de->rec_len = sizeof(struct ext2_dir_entry) + strlen(name);
        de->name_len = strlen(name);
        de->file_type = 1; // regular file
        strncpy(de->name, name, de->name_len);
        
        // Write the block back to disk
        bwrite(bp);
        brelse(bp);
        return 0;
      }
    }
    
    // Release the buffer and move to the next block
    brelse(bp);
    off += BSIZE;
  }
  
  // No free entry found in any block
  return -1;
}

// -------------------------- File System Operations -------------------------- //

/**
 * Allocate a new inode for ext2 file system
 * @param dev device number
 * @param type inode type (T_FILE, T_DIR, T_DEVICE)
 * @return pointer to the new inode, or 0 on error
 */
static struct inode* ext2_alloc_inode(uint dev, short type) {
  // For now, use xv6's inode allocation implementation
  // TODO: Implement real ext2 inode allocation
  return ialloc(dev, type);
}

/**
 * Free an inode for ext2 file system
 * @param ip pointer to the inode to free
 */
static void ext2_free_inode(struct inode* ip) {
  // For now, use xv6's inode freeing implementation
  // TODO: Implement real ext2 inode freeing
  iput(ip);
}

/**
 * Read an inode from ext2 file system and convert it to xv6 format
 * @param ip pointer to the xv6 inode to populate
 */
static void ext2_read_inode(struct inode* ip) {
  // Read the ext2 inode from disk
  struct ext2_inode* ei = ext2_read_ext2_inode(ip->dev, ip->inum);
  if (ei == 0) {
    // Not a valid ext2 inode or error reading
    return;
  }
  
  // Convert the ext2 inode to xv6 inode format
  ext2_to_xv6_inode(ei, ip);
  
  // Free the temporary ext2 inode
  kfree(ei);
}

/**
 * Write an xv6 inode to ext2 file system
 * @param ip pointer to the xv6 inode to write
 */
static void ext2_write_inode(struct inode* ip) {
  // Get the ext2 super block
  struct ext2_super_block* sb = ext2_get_superblock(ip->dev);
  if (sb == 0) {
    // Not an ext2 file system, use xv6's implementation
    iupdate(ip);
    return;
  }
  
  // Calculate the inode location
  uint group_no, group_inum, block_no, block_off;
  ext2_calc_inode_loc(ip->inum, sb, &group_no, &group_inum, &block_no, &block_off);
  
  // Read the block containing the inode
  struct buf* bp = ext2_bread(ip->dev, block_no);
  if (bp == 0) {
    return;
  }
  
  // Get the ext2 inode from the block
  struct ext2_inode* ei = (struct ext2_inode*)(bp->data + block_off);
  
  // Convert xv6 inode to ext2 inode format
  xv6_to_ext2_inode(ip, ei);
  
  // Write the block back to disk
  ext2_bwrite(bp);
  
  // Release the buffer
  ext2_brelse(bp);
}

/**
 * Truncate an inode in ext2 file system
 * @param ip pointer to the inode to truncate
 */
static void ext2_truncate_inode(struct inode* ip) {
  // For now, use xv6's truncate implementation
  // TODO: Implement real ext2 truncate
  itrunc(ip);
}

/**
 * Read data from an inode in ext2 file system
 * @param ip pointer to the inode
 * @param user_dst whether the destination is user space
 * @param dst destination address
 * @param off offset to read from
 * @param n number of bytes to read
 * @return number of bytes read, or -1 on error
 */
static int ext2_readi(struct inode* ip, int user_dst, uint64 dst, uint off, uint n) {
  // Check if this is an ext2 file system
  struct ext2_super_block* sb = ext2_get_superblock(ip->dev);
  if (sb == 0) {
    // Not a valid ext2 file system, fall back to xv6 implementation
    return readi(ip, user_dst, dst, off, n);
  }
  
  // For ext2 file system, we can use xv6's readi implementation directly
  // This works because we've already converted the ext2 inode to xv6 inode format
  // and the block pointers are correctly set in ip->addrs[]
  return readi(ip, user_dst, dst, off, n);
}

/**
 * Write data to an inode in ext2 file system
 * @param ip pointer to the inode
 * @param user_src whether the source is user space
 * @param src source address
 * @param off offset to write to
 * @param n number of bytes to write
 * @return number of bytes written, or -1 on error
 */
static int ext2_writei(struct inode* ip, int user_src, uint64 src, uint off, uint n) {
  // Check if this is an ext2 file system
  struct ext2_super_block* sb = ext2_get_superblock(ip->dev);
  if (sb == 0) {
    // Not a valid ext2 file system, fall back to xv6 implementation
    return writei(ip, user_src, src, off, n);
  }
  
  // For ext2 file system, we can use xv6's writei implementation directly
  // This works because we've already converted the ext2 inode to xv6 inode format
  // and the block pointers are correctly set in ip->addrs[]
  // After writing, ext2_write_inode() will be called to save changes back to ext2 format
  return writei(ip, user_src, src, off, n);
}

/**
 * Look up a directory entry in ext2 file system
 * @param dp pointer to the directory inode
 * @param name name of the file or directory to look up
 * @param poff pointer to store the offset of the entry (unused)
 * @param pip pointer to store the inode of the found entry
 * @return 0 on success, -1 on error
 */
static int ext2_dirlookup(struct inode* dp, char* name, uint* poff, struct inode** pip) {
  // Check if this is an ext2 file system
  struct ext2_super_block* sb = ext2_get_superblock(dp->dev);
  if (sb == 0) {
    // Not a valid ext2 file system, fall back to xv6 implementation
    struct inode* ip = dirlookup(dp, name, poff);
    if (ip == 0) {
      return -1;
    }
    *pip = ip;
    return 0;
  }
  
  // Find the directory entry by name
  struct ext2_dir_entry* de = ext2_find_dir_entry(dp, name);
  if (de == 0) {
    return -1; // entry not found
  }
  
  // Get the inode for the found entry
  struct inode* ip = iget(dp->dev, de->inode);
  if (ip == 0) {
    return -1; // failed to get inode
  }
  
  *pip = ip;
  return 0;
}

/**
 * Link a name to an inode in ext2 file system
 * @param dp pointer to the directory inode
 * @param name name to link
 * @param inum inode number to link to
 * @return 0 on success, -1 on error
 */
static int ext2_dirlink(struct inode* dp, char* name, uint inum) {
  // Check if this is an ext2 file system
  struct ext2_super_block* sb = ext2_get_superblock(dp->dev);
  if (sb == 0) {
    // Not a valid ext2 file system, fall back to xv6 implementation
    return dirlink(dp, name, inum);
  }
  
  // Add the directory entry
  return ext2_add_dir_entry(dp, name, inum);
}

// -------------------------- File System Operations Initialization -------------------------- //

// Initialize ext2 file system operations structure
// This structure contains pointers to all the ext2 file system operations
static struct fs_ops ext2_fs_ops = {
  .alloc_inode = ext2_alloc_inode,     // Allocate inode
  .free_inode = ext2_free_inode,       // Free inode
  .read_inode = ext2_read_inode,       // Read inode from disk
  .write_inode = ext2_write_inode,     // Write inode to disk
  .truncate_inode = ext2_truncate_inode, // Truncate inode
  .readi = ext2_readi,                 // Read from inode
  .writei = ext2_writei,               // Write to inode
  .dirlookup = ext2_dirlookup,         // Look up directory entry
  .dirlink = ext2_dirlink,             // Link name to inode
};

/**
 * Initialize the ext2 file system
 * This function registers the ext2 file system with the VFS
 */
void ext2_fs_init(void) {
  // Register the ext2 file system operations with the VFS
  register_fs(FS_EXT2, "ext2", &ext2_fs_ops);
}

/**
 * Get the ext2 file system operations structure
 * @return pointer to the ext2 file system operations structure
 */
struct fs_ops* get_ext2_fs_ops(void) {
  return &ext2_fs_ops;
}
