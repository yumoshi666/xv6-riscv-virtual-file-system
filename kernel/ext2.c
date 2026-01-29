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

// Forward declarations for internal static functions
static void ext2_write_inode(struct inode* ip);
static uint ext2_bmap(struct inode *ip, uint bn);

// Define min function if not already defined
#define min(a, b) ((a) < (b) ? (a) : (b))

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
 * Get the actual block size of an ext2 file system
 * @param dev device number
 * @return block size in bytes
 */
uint ext2_get_block_size(uint dev) {
  struct ext2_super_block* sb = ext2_get_superblock(dev);
  if (sb == 0) {
    return BSIZE; // default to xv6 block size if superblock not found
  }
  
  // ext2 block size is calculated as 1024 << s_log_block_size
  return 1024 << sb->s_log_block_size;
}

// Get on-disk inode size (ext2 rev >= 1 supports larger inodes like 256 bytes)
static inline uint ext2_get_inode_size(uint dev) {
  struct ext2_super_block* sb = ext2_get_superblock(dev);
  if (sb && sb->s_inode_size)
    return sb->s_inode_size;
  return EXT2_DISK_INODE_SIZE;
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

/**
 * Allocate a zeroed disk block for ext2 file system
 * @param dev device number
 * @return block number if successful, 0 if out of disk space
 */
uint ext2_balloc(uint dev) {
  struct mount* m = get_mount(dev);
  if (m == 0 || m->type != FS_EXT2 || m->ext2_sb == 0) {
    return 0;
  }
  
  // 先检查空闲块列表
  if (m->free_blocks.count > 0) {
    uint blockno = m->free_blocks.blocks[--m->free_blocks.count];
    
    // 清零块
    struct buf* zbp = bread(dev, blockno);
    if (zbp != 0) {
      memset(zbp->data, 0, BSIZE);
      log_write(zbp);
      brelse(zbp);
    }
    
    return blockno;
  }
  
  // 列表为空时，使用块位图扫描
  struct ext2_super_block* sb = m->ext2_sb;
  
  // 扫描所有块组
  for (uint group = 0; group < m->ext2_group_count; group++) {
    if (m->ext2_gds == 0) {
      break;
    }
    struct ext2_group_desc* current_gd = &m->ext2_gds[group];
    
    // 提示性检查 free count；即使为 0 也继续扫描位图，避免计数不一致导致漏扫
    
    // Get the block bitmap for current group
    uint32 bitmap_block = current_gd->bg_block_bitmap;
    struct buf* bp = bread(dev, bitmap_block);
    if (bp == 0) continue;
    
    // Scan the bitmap for a free block
    int found = -1;
    int start = 0;
    uint32 blocks_per_group = sb->s_blocks_per_group;
    
    for (uint i = start; i < blocks_per_group; i++) {
      uint byte = i / 8;
      uint bit = i % 8;
      if ((bp->data[byte] & (1 << bit)) == 0) {
        bp->data[byte] |= (1 << bit);
        found = i;
        break;
      }
    }
    
    if (found >= 0) {
      // Write the modified bitmap back to disk via log system
      log_write(bp);
      brelse(bp);
      
      // Calculate the absolute block number (account for first data block offset)
      uint32 blockno = sb->s_first_data_block + group * sb->s_blocks_per_group + found;
      
      // Zero the newly allocated block
      struct buf* zbp = bread(dev, blockno);
      if (zbp != 0) {
        memset(zbp->data, 0, BSIZE);
        log_write(zbp);
        brelse(zbp);
      }
      
      // Update free blocks count (best-effort, may be stale on disk)
      if (current_gd->bg_free_blocks_count > 0)
        current_gd->bg_free_blocks_count--;
      
      return blockno;
    }
    
    brelse(bp);
  }
  
  return 0; // No free blocks found
}

/**
 * Free a disk block for ext2 file system
 * @param dev device number
 * @param blockno block number to free
 */
void ext2_bfree(uint dev, uint blockno) {
  struct mount* m = get_mount(dev);
  if (m == 0 || m->type != FS_EXT2 || m->ext2_sb == 0) {
    return;
  }
  
  struct ext2_super_block* sb = m->ext2_sb;
  
  // 计算块组和组内偏移（考虑 first_data_block 偏移）
  if (blockno < sb->s_first_data_block)
    return;
  uint relative = blockno - sb->s_first_data_block;
  uint group = relative / sb->s_blocks_per_group;
  uint offset = relative % sb->s_blocks_per_group;
  
  // 检查块组是否有效
  if (group >= m->ext2_group_count || m->ext2_gds == 0) {
    return;
  }
  
  // 获取当前块组的描述符
  struct ext2_group_desc* current_gd = &m->ext2_gds[group];
  
  // 先将块添加到空闲块列表
  if (m->free_blocks.count < m->free_blocks.capacity) {
    m->free_blocks.blocks[m->free_blocks.count++] = blockno;
  }
  
  // 然后更新块位图
  uint32 bitmap_block = current_gd->bg_block_bitmap;
  struct buf* bp = bread(dev, bitmap_block);
  if (bp == 0) return;
  
  uint byte = offset / 8;
  uint bit = offset % 8;
  
  // Clear the bit in the bitmap
  if ((bp->data[byte] & (1 << bit)) != 0) {
    bp->data[byte] &= ~(1 << bit);
    // Write the modified bitmap back to disk
    log_write(bp);
    
    // Update free blocks count
    current_gd->bg_free_blocks_count++;
  }
  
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
void ext2_calc_inode_loc(uint dev, uint inum, struct ext2_super_block* sb, 
                          uint* group_no, uint* group_inum, uint* block_no, uint* block_off) {
  // Calculate which block group the inode belongs to
  *group_no = (inum - 1) / sb->s_inodes_per_group;
  
  // Calculate the inode number within the block group
  *group_inum = (inum - 1) % sb->s_inodes_per_group;

  // Determine inode table start from group descriptor
  struct mount* m = get_mount(dev);
  if (m == 0 || m->ext2_gds == 0 || *group_no >= m->ext2_group_count) {
    *block_no = 0;
    *block_off = 0;
    return; // cannot find mount or valid group descriptor
  }
  struct ext2_group_desc* gd = &m->ext2_gds[*group_no];
  uint inode_table = gd->bg_inode_table;
  // Get the actual block/inode size of the ext2 file system
  uint blk_size = ext2_get_block_size(dev);
  uint inode_size = ext2_get_inode_size(dev);
  // Compute byte offset within inode table
  uint32 rel = (*group_inum) * inode_size;
  *block_no = inode_table + (rel / blk_size);
  *block_off = (rel % blk_size);
  
  // Debug information
  // printf("ext2_calc_inode_loc: inum=%d, group_no=%d, group_inum=%d, inode_table=%d, blk_size=%d, rel=%d, block_no=%d, block_off=%d\n", 
  //        inum, *group_no, *group_inum, inode_table, blk_size, rel, *block_no, *block_off);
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
  ext2_calc_inode_loc(dev, inum, sb, &group_no, &group_inum, &block_no, &block_off);
  
  // Read the block containing the inode
  struct buf* bp = ext2_bread(dev, block_no);
  if (bp == 0) {
    return 0;
  }
  
  // Get the inode from the block
  uint inode_size = ext2_get_inode_size(dev);
  char* ei_raw = (char*)(bp->data + block_off);

  // Allocate memory for the in-memory inode and copy only the bytes we know
  struct ext2_inode* result = kalloc();
  if (result == 0) {
    ext2_brelse(bp);
    return 0;
  }

  // Zero the struct then copy the min(inode_size, sizeof(ext2_inode)) slice
  memset(result, 0, sizeof(struct ext2_inode));
  uint copy_bytes = inode_size < sizeof(struct ext2_inode) ? inode_size : sizeof(struct ext2_inode);
  memmove((void*)result, (void*)ei_raw, copy_bytes);
  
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
  // printf("ext2_to_xv6_inode: inum=%d, ei->i_mode=0x%x\n", ip->inum, ei->i_mode);
  
  // Special handling for root inode (inum=2)
  if (ip->inum == 2 && (ei->i_mode & 0xF000) == 0) {
    // This is likely the root directory, manually set it to directory type
    // printf("ext2_to_xv6_inode: special handling for root inode, setting type T_DIR (1)\n");
    ip->type = T_DIR;
  } else if (ei->i_mode & 0x4000) { // directory
    // printf("ext2_to_xv6_inode: setting type T_DIR (1)\n");
    ip->type = T_DIR;
  } else if (ei->i_mode & 0x8000) { // regular file
    // printf("ext2_to_xv6_inode: setting type T_FILE (2)\n");
    ip->type = T_FILE;
  } else {
    // printf("ext2_to_xv6_inode: setting type T_DEVICE (3)\n");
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
  if (ei->i_block_indirect != 0) {
    ip->addrs[NDIRECT] = ei->i_block_indirect;
  } else {
    ip->addrs[NDIRECT] = 0;
  }
  
  // Note: xv6 doesn't support double or triple indirect blocks,
  // so we ignore ei->i_block_dindirect and ei->i_block_tindirect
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
  
  // Copy direct block pointers
  for (int i = 0; i < NDIRECT; i++) {
    ei->i_block[i] = ip->addrs[i];
  }
  
  // Copy indirect block pointer
  ei->i_block_indirect = ip->addrs[NDIRECT];
  
  // Initialize remaining block pointers to 0
  ei->i_block_dindirect = 0;
  ei->i_block_tindirect = 0;
  
  // Set other fields to default values
  ei->i_uid = 0;
  ei->i_gid = 0;
  ei->i_blocks = (ip->size + BSIZE - 1) / BSIZE; // approximate block count
  ei->i_flags = 0;
  ei->i_generation = 0;
  ei->i_file_acl = 0;
  ei->i_dir_acl = 0;
  ei->i_faddr = 0;
  memset(ei->i_osd2, 0, sizeof(ei->i_osd2));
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
int ext2_find_inum(struct inode* dp, char* name, uint* out_inum, uint* out_off) {
  uint off = 0;
  uint name_len = strlen(name);
  // Get the actual block size of the ext2 file system
  uint blk_size = ext2_get_block_size(dp->dev);
  while (off < dp->size) {
    uint lbn = off / blk_size;
    uint bo = off % blk_size;
    if (lbn >= NDIRECT)
      return -1; // simple implementation: only direct blocks
    uint addr = dp->addrs[lbn];
    if (addr == 0)
      return -1;
    struct buf* bp = bread(dp->dev, addr);
    if (bp == 0) return -1;
    uint offset = bo;
    uint remaining = blk_size - bo;
    while (remaining >= 8) {
      struct ext2_dir_entry* de = (struct ext2_dir_entry*)(bp->data + offset);
      if (de->rec_len == 0 || de->rec_len > remaining) break;
      if (de->inode != 0 && de->name_len == name_len && strncmp(de->name, name, de->name_len) == 0) {
        *out_inum = de->inode;
        if (out_off)
          *out_off = off + offset;
        brelse(bp);
        return 0;
      }
      offset += de->rec_len;
      remaining -= de->rec_len;
    }
    brelse(bp);
    off += blk_size;
  }
  return -1;
}

/**
 * Add a directory entry
 * @param dp pointer to the directory inode
 * @param name name of the file or directory to add
 * @param inum inode number of the file or directory
 * @return 0 on success, -1 on error
 */
static inline uint ext2_ideal_rec_len(uint name_len) {
  uint len = 8 + name_len; // header(8) + name
  return (len + 3) & ~3;   // 4-byte alignment
}

int ext2_add_dir_entry(struct inode* dp, char* name, uint inum, uint parent_inum) {
  uint off = 0;
  uint name_len = strlen(name);
  uint need = ext2_ideal_rec_len(name_len);
  // Get the actual block size of the ext2 file system
  uint blk_size = ext2_get_block_size(dp->dev);
  
  // Debug information
  // printf("ext2_add_dir_entry: dp->inum=%d, name=%s, inum=%d, blk_size=%d\n", dp->inum, name, inum, blk_size);
  
  // Ensure directory inode is valid
  if (dp->type != T_DIR) {
    // printf("ext2_add_dir_entry: not a directory\n");
    return -1;
  }
  
  // Check if this directory is empty (size == 0) or has invalid size
  // printf("ext2_add_dir_entry: checking if directory is empty or invalid size\n");
  // printf("ext2_add_dir_entry: dp->size=%d, blk_size=%d, dp->size %% blk_size=%d\n", dp->size, blk_size, dp->size % blk_size);
  if (dp->size == 0 || dp->size % blk_size != 0) {
    // printf("ext2_add_dir_entry: initializing empty directory\n");
    // This is an empty directory or has invalid size, we need to initialize it
    // Allocate a new block for the directory
    struct buf* bp = 0;
    uint addr = 0;
    
    // Use ext2_balloc to allocate a free block
    addr = ext2_balloc(dp->dev);
    // printf("ext2_add_dir_entry: allocated block addr=%d\n", addr);
    if (addr == 0) return -1;
    
    bp = bread(dp->dev, addr);
    if (bp == 0) return -1;
    
    // Clear the block
    memset(bp->data, 0, blk_size);
    
    // Add the '.' entry (current directory)
    struct ext2_dir_entry* de = (struct ext2_dir_entry*)bp->data;
    de->inode = dp->inum; // current directory inode number
    de->rec_len = ext2_ideal_rec_len(1); // '.' name length is 1
    de->name_len = 1;
    de->file_type = 2; // directory type
    de->name[0] = '.';
    // printf("ext2_add_dir_entry: added '.' entry, rec_len=%d\n", de->rec_len);
    
    // Add the '..' entry (parent directory)
    uint dotdot_off = de->rec_len;
    de = (struct ext2_dir_entry*)(bp->data + dotdot_off);
    // For root directory, parent is itself; for others, we need to get parent inode
    uint dotdot_inum = parent_inum ? parent_inum : dp->inum;
    de->inode = dotdot_inum;
    de->rec_len = blk_size - dotdot_off; // remaining space in the block
    de->name_len = 2;
    de->file_type = 2; // directory type
    de->name[0] = '.';
    de->name[1] = '.';
    // printf("ext2_add_dir_entry: added '..' entry, rec_len=%d\n", de->rec_len);
    
    // Write the block back to disk
    // printf("ext2_add_dir_entry: writing directory block to disk\n");
    log_write(bp);
    brelse(bp);
    
    // Update the directory inode (dp is already locked by the caller)
    // printf("ext2_add_dir_entry: updating directory inode\n");
    dp->size = blk_size;
    dp->addrs[0] = addr;
    
    // Write the inode back to disk via log system
    // printf("ext2_add_dir_entry: writing inode back to disk\n");
    ext2_write_inode(dp);
    
    // Now we can add the new entry
    // printf("ext2_add_dir_entry: initializing done, starting to add new entry\n");
    off = 0;
  }
  
  // printf("ext2_add_dir_entry: entering main loop, off=%d, dp->size=%d\n", off, dp->size);
  while (off < dp->size) {
    // printf("ext2_add_dir_entry: loop iteration, off=%d\n", off);
    uint lbn = off / blk_size;
    uint bo = off % blk_size;
    if (lbn >= NDIRECT) {
      // printf("ext2_add_dir_entry: too many direct blocks\n");
      return -1; // simple implementation: only direct blocks
    }
    uint addr = dp->addrs[lbn];
    if (addr == 0) {
      // printf("ext2_add_dir_entry: invalid block address\n");
      return -1;
    }
    // printf("ext2_add_dir_entry: reading block addr=%d\n", addr);
    struct buf* bp = bread(dp->dev, addr);
    if (bp == 0) return -1;

    uint offset = bo;
    uint remaining = blk_size - bo;
    int valid_entries = 0;
    
    // Traverse all directory entries in this block
    // printf("ext2_add_dir_entry: traversing directory entries, offset=%d, remaining=%d\n", offset, remaining);
    while (offset < blk_size && remaining >= 8) {
      // printf("ext2_add_dir_entry: entry iteration, offset=%d, remaining=%d\n", offset, remaining);
      struct ext2_dir_entry* de = (struct ext2_dir_entry*)(bp->data + offset);
      
      // Check if this is a valid directory entry
      // printf("ext2_add_dir_entry: de->rec_len=%d\n", de->rec_len);
      if (de->rec_len == 0 || de->rec_len > remaining || de->rec_len < 8) {
        // Invalid directory entry, break out of loop
        // printf("ext2_add_dir_entry: invalid directory entry, breaking loop\n");
        break;
      }
      
      // Check if this entry is free (inode == 0)
      if (de->inode == 0) {
        // Found a free entry, use it if it's large enough
        if (de->rec_len >= need) {
          de->inode = inum;
          de->name_len = name_len;
          de->file_type = 1;
          // Keep the original rec_len to avoid breaking directory structure
          memmove(de->name, name, name_len);
          log_write(bp);
          brelse(bp);
          return 0;
        }
      } else {
        valid_entries++;
        // Check if this entry has extra space that can be split
        uint curr_ideal = ext2_ideal_rec_len(de->name_len);
        if (de->rec_len >= curr_ideal + need) {
          // Split the entry
          uint new_off = offset + curr_ideal;
          struct ext2_dir_entry* nde = (struct ext2_dir_entry*)(bp->data + new_off);
          uint new_rec_len = de->rec_len - curr_ideal;
          de->rec_len = curr_ideal;
          nde->inode = inum;
          nde->rec_len = new_rec_len;
          nde->name_len = name_len;
          nde->file_type = 1;
          memmove(nde->name, name, name_len);
          log_write(bp);
          brelse(bp);
          return 0;
        }
      }
      
      // Move to next entry
      offset += de->rec_len;
      remaining -= de->rec_len;
    }
    
    // If we're at the end of the block and there's enough space, add new entry
    if (offset + need <= blk_size) {
      struct ext2_dir_entry* de = (struct ext2_dir_entry*)(bp->data + offset);
      de->inode = inum;
      de->rec_len = blk_size - offset;
      de->name_len = name_len;
      de->file_type = 1;
      memmove(de->name, name, name_len);
      log_write(bp);
      brelse(bp);
      return 0;
    }
    
    // If this block has no valid entries, reinitialize it with '.' and '..'
    if (valid_entries == 0) {
      memset(bp->data, 0, blk_size);

      struct ext2_dir_entry* de = (struct ext2_dir_entry*)bp->data;
      de->inode = dp->inum;
      de->rec_len = ext2_ideal_rec_len(1);
      de->name_len = 1;
      de->file_type = 2;
      de->name[0] = '.';

      uint dotdot_off = de->rec_len;
      de = (struct ext2_dir_entry*)(bp->data + dotdot_off);
      de->inode = parent_inum ? parent_inum : dp->inum;
      de->rec_len = ext2_ideal_rec_len(2);
      de->name_len = 2;
      de->file_type = 2;
      de->name[0] = '.';
      de->name[1] = '.';

      uint new_off = dotdot_off + de->rec_len;
      de = (struct ext2_dir_entry*)(bp->data + new_off);
      de->inode = inum;
      de->rec_len = blk_size - new_off;
      de->name_len = name_len;
      de->file_type = 1;
      memmove(de->name, name, name_len);

      log_write(bp);
      brelse(bp);
      return 0;
    }
    
    brelse(bp);
    off += blk_size;
  }
  
  // If we get here, we've reached the end of the directory but couldn't add the entry
  // Check if we can add a new block (simple implementation: only if we have a free direct block slot)
  if (dp->size < NDIRECT * blk_size) {
    uint lbn = dp->size / blk_size;
    if (lbn < NDIRECT && dp->addrs[lbn] == 0) {
      // Allocate a new block for the directory
      uint addr = ext2_balloc(dp->dev);
      if (addr == 0) return -1;
      
      struct buf* bp = bread(dp->dev, addr);
      if (bp == 0) return -1;
      
      // Clear the block
      memset(bp->data, 0, blk_size);
      
      // Add the new entry
      struct ext2_dir_entry* de = (struct ext2_dir_entry*)bp->data;
      de->inode = inum;
      de->rec_len = blk_size;
      de->name_len = name_len;
      de->file_type = 1;
      memmove(de->name, name, name_len);
      
      // Write the block back to disk via log system
      log_write(bp);
      brelse(bp);
      
      // Update the directory inode (dp is already locked by the caller)
      dp->addrs[lbn] = addr;
      dp->size += blk_size;
      
      // Write the inode back to disk via log system
      ext2_write_inode(dp);
      
      return 0;
    }
  }
  
  return -1;
}

// Initialize an empty directory with '.' and '..'
int ext2_init_dir(struct inode* dp, uint parent_inum) {
  uint blk_size = ext2_get_block_size(dp->dev);
  if (dp->size != 0) {
    return -1;
  }

  uint addr = ext2_balloc(dp->dev);
  if (addr == 0) return -1;

  struct buf* bp = bread(dp->dev, addr);
  if (bp == 0) return -1;

  memset(bp->data, 0, blk_size);

  struct ext2_dir_entry* dot = (struct ext2_dir_entry*)bp->data;
  dot->inode = dp->inum;
  dot->rec_len = ext2_ideal_rec_len(1);
  dot->name_len = 1;
  dot->file_type = 2;
  dot->name[0] = '.';

  struct ext2_dir_entry* dotdot = (struct ext2_dir_entry*)(bp->data + dot->rec_len);
  dotdot->inode = parent_inum ? parent_inum : dp->inum;
  dotdot->rec_len = blk_size - dot->rec_len;
  dotdot->name_len = 2;
  dotdot->file_type = 2;
  dotdot->name[0] = '.';
  dotdot->name[1] = '.';

  log_write(bp);
  brelse(bp);

  dp->addrs[0] = addr;
  dp->size = blk_size;
  ext2_write_inode(dp);
  return 0;
}

// -------------------------- File System Operations -------------------------- //

/**
 * Allocate a new inode for ext2 file system
 * @param dev device number
 * @param type inode type (T_FILE, T_DIR, T_DEVICE)
 * @return pointer to the new inode, or 0 on error
 */
static struct inode* ext2_alloc_inode(uint dev, short type) {
  // Minimal inode allocation on ext2: scan inode bitmap of group 0
  struct mount* m = get_mount(dev);
  if (m == 0 || m->type != FS_EXT2 || m->ext2_sb == 0 || m->ext2_gds == 0) {
    return 0;
  }

  uint32 inodes_per_group = m->ext2_sb->s_inodes_per_group;
  for (uint group = 0; group < m->ext2_group_count; group++) {
    struct ext2_group_desc* gd = &m->ext2_gds[group];
    // 即使计数为 0 也尝试扫描位图，避免计数不一致导致错判

    uint32 bitmap_block = gd->bg_inode_bitmap;
    struct buf* bp = bread(dev, bitmap_block);
    if (bp == 0)
      continue;

    int found = -1;
    // Skip reserved inodes only in group 0 (first ~11 are reserved)
    uint start = (group == 0) ? 12 : 0;
    for (uint i = start; i < inodes_per_group; i++) {
      uint byte = i / 8;
      uint bit = i % 8;
      if ((bp->data[byte] & (1 << bit)) == 0) {
        bp->data[byte] |= (1 << bit);
        found = i;
        break;
      }
    }

    if (found < 0) {
      brelse(bp);
      continue;
    }

    // Persist bitmap change
    log_write(bp);
    brelse(bp);

    // Compute global inode number (1-based)
    uint inum = group * inodes_per_group + found + 1;

    // Update in-memory group descriptor counters
    if (gd->bg_free_inodes_count > 0)
      gd->bg_free_inodes_count--;

    struct inode* ip = iget(dev, inum);
    if (ip == 0) {
      return 0;
    }
    ilock(ip);
    ip->type = type;
    ip->nlink = 1;
    ip->size = 0;
    memset(ip->addrs, 0, sizeof(ip->addrs));
    ip->valid = 1;
    iunlock(ip);
    ext2_write_inode(ip);
    return ip;
  }

  return 0;
}

/**
 * Free an inode for ext2 file system
 * @param ip pointer to the inode to free
 */
static void ext2_free_inode(struct inode* ip) {
  struct mount* m = get_mount(ip->dev);
  if (m == 0 || m->type != FS_EXT2 || m->ext2_sb == 0 || m->ext2_gds == 0) {
    return;
  }

  uint32 inodes_per_group = m->ext2_sb->s_inodes_per_group;
  if (inodes_per_group == 0)
    return;

  if (ip->inum == 0)
    return;

  // Reserved inodes in group 0 should not be freed
  if (ip->inum <= 11)
    return;

  uint group = (ip->inum - 1) / inodes_per_group;
  uint idx_in_group = (ip->inum - 1) % inodes_per_group;
  if (group >= m->ext2_group_count)
    return;

  struct ext2_group_desc* gd = &m->ext2_gds[group];
  uint32 bitmap_block = gd->bg_inode_bitmap;
  struct buf* bp = bread(ip->dev, bitmap_block);
  if (bp == 0)
    return;

  uint byte = idx_in_group / 8;
  uint bit = idx_in_group % 8;

  if (bp->data[byte] & (1 << bit)) {
    bp->data[byte] &= ~(1 << bit);
    log_write(bp);

    if (gd->bg_free_inodes_count < 0xFFFF)
      gd->bg_free_inodes_count++;
    if (m->ext2_sb->s_free_inodes_count < 0xFFFFFFFF)
      m->ext2_sb->s_free_inodes_count++;
  }
  brelse(bp);

  // Clear on-disk inode bytes for hygiene
  struct ext2_super_block* sb = m->ext2_sb;
  uint group_no, group_inum, block_no, block_off;
  ext2_calc_inode_loc(ip->dev, ip->inum, sb, &group_no, &group_inum, &block_no, &block_off);
  struct buf* ibp = ext2_bread(ip->dev, block_no);
  if (ibp) {
    uint inode_size = ext2_get_inode_size(ip->dev);
    memset(ibp->data + block_off, 0, inode_size);
    log_write(ibp);
    ext2_brelse(ibp);
  }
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
    // Not an ext2 file system or file system is being unmounted, do nothing
    return;
  }
  
  // Calculate the inode location
  uint group_no, group_inum, block_no, block_off;
  ext2_calc_inode_loc(ip->dev, ip->inum, sb, &group_no, &group_inum, &block_no, &block_off);
  
  // Read the block containing the inode
  struct buf* bp = ext2_bread(ip->dev, block_no);
  if (bp == 0) {
    return;
  }
  
  // Get the ext2 inode from the block
  uint inode_size = ext2_get_inode_size(ip->dev);
  char* ei_raw = (char*)(bp->data + block_off);

  // Clear the on-disk inode region we are about to write
  memset(ei_raw, 0, inode_size);

  // Convert xv6 inode to ext2 inode format (write into a temp struct then copy)
  struct ext2_inode tmp;
  memset(&tmp, 0, sizeof(struct ext2_inode));
  xv6_to_ext2_inode(ip, &tmp);

  uint copy_bytes = inode_size < sizeof(struct ext2_inode) ? inode_size : sizeof(struct ext2_inode);
  memmove(ei_raw, &tmp, copy_bytes);
  
  // Write the block back to disk via log system
  log_write(bp);
  
  // Release the buffer
  ext2_brelse(bp);
}

/**
 * Truncate an inode in ext2 file system
 * @param ip pointer to the inode to truncate
 */
static void ext2_truncate_inode(struct inode* ip) {
  // Real ext2 truncate implementation
  int i, j;
  uint blockno;
  
  // Only proceed if this is a valid ext2 inode
  struct mount* m = get_mount(ip->dev);
  if (m == 0 || m->type != FS_EXT2) {
    return;
  }
  
  // Release all direct blocks
  for (i = 0; i < NDIRECT; i++) {
    if (ip->addrs[i]) {
      blockno = ip->addrs[i];
      ext2_bfree(ip->dev, blockno);
      ip->addrs[i] = 0;
    }
  }
  
  // Release all indirect blocks
  if (ip->addrs[NDIRECT]) {
    struct buf* bp = bread(ip->dev, ip->addrs[NDIRECT]);
    if (bp) {
      uint* a = (uint*)bp->data;
      for (j = 0; j < NINDIRECT; j++) {
        if (a[j]) {
          ext2_bfree(ip->dev, a[j]);
        }
      }
      brelse(bp);
    }
    ext2_bfree(ip->dev, ip->addrs[NDIRECT]);
    ip->addrs[NDIRECT] = 0;
  }
  
  // Update inode size and write back to disk
  ip->size = 0;
  ext2_write_inode(ip);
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

  // For directories, translate ext2 variable-length entries to xv6 dirent[]
  if (ip->type == T_DIR) {
    uint start_idx = off / sizeof(struct dirent);
    uint want = n / sizeof(struct dirent);
    if (want == 0)
      return 0;

    uint produced = 0;
    uint seen = 0;

    // Get the actual block size of the ext2 file system
    uint blk_size = ext2_get_block_size(ip->dev);
    uint total = ip->size;
    uint pos = 0;
    while (pos < total && produced < want) {
      uint lbn = pos / blk_size;
      uint bo = pos % blk_size;
      if (lbn >= NDIRECT)
        break; // minimal support: direct blocks only
      uint addr = ip->addrs[lbn];
      if (addr == 0)
        break;
      struct buf* bp = bread(ip->dev, addr);
      if (bp == 0)
        break;
      uint offset = bo;
      uint remaining = blk_size - bo;
      while (remaining >= 8 && produced < want) {
        if (offset >= blk_size) break;
        struct ext2_dir_entry* de = (struct ext2_dir_entry*)(bp->data + offset);
        if (de->rec_len == 0 || de->rec_len > remaining)
          break;
        if (de->inode != 0 && de->name_len > 0) {
          if (seen >= start_idx) {
            struct dirent xde;
            memset(&xde, 0, sizeof(xde));
            xde.inum = (uint16)de->inode;
            int cpy = de->name_len < DIRSIZ ? de->name_len : DIRSIZ;
            memmove(xde.name, de->name, cpy);
            if (either_copyout(user_dst, dst + produced*sizeof(struct dirent), &xde, sizeof(xde)) < 0) {
              brelse(bp);
              return -1;
            }
            produced++;
          }
          seen++;
        }
        offset += de->rec_len;
        remaining -= de->rec_len;
      }
      brelse(bp);
      pos += (blk_size - bo);
    }
    return produced * sizeof(struct dirent);
  }

  // For files, use ext2_bmap to get correct block addresses
  uint tot, m;
  struct buf *bp;

  if(off > ip->size || off + n < off)
    return 0;
  if(off + n > ip->size)
    n = ip->size - off;

  for(tot=0; tot<n; tot+=m, off+=m, dst+=m){
    uint addr = ext2_bmap(ip, off/BSIZE);
    if(addr == 0)
      break;
    bp = bread(ip->dev, addr);
    m = min(n - tot, BSIZE - off%BSIZE);
    if(either_copyout(user_dst, dst, bp->data + (off % BSIZE), m) == -1) {
      brelse(bp);
      tot = -1;
      break;
    }
    brelse(bp);
  }
  return tot;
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
/**
 * ext2专用的块映射函数
 * @param ip inode指针
 * @param bn 块号
 * @return 物理块号，0表示分配失败
 */
static uint ext2_bmap(struct inode *ip, uint bn) {
  uint addr, *a;
  struct buf *bp;

  if(bn < NDIRECT){
    if((addr = ip->addrs[bn]) == 0){
      addr = ext2_balloc(ip->dev);
      if(addr == 0)
        return 0;
      ip->addrs[bn] = addr;
    }
    return addr;
  }
  bn -= NDIRECT;

  if(bn < NINDIRECT){
    // Load indirect block, allocating if necessary.
    if((addr = ip->addrs[NDIRECT]) == 0){
      addr = ext2_balloc(ip->dev);
      if(addr == 0)
        return 0;
      ip->addrs[NDIRECT] = addr;
    }
    bp = bread(ip->dev, addr);
    a = (uint*)bp->data;
    if((addr = a[bn]) == 0){
      addr = ext2_balloc(ip->dev);
      if(addr){
        a[bn] = addr;
        log_write(bp);
      }
    }
    brelse(bp);
    return addr;
  }

  panic("ext2_bmap: out of range");
}

static int ext2_writei(struct inode* ip, int user_src, uint64 src, uint off, uint n) {
  // Check if this is an ext2 file system
  struct ext2_super_block* sb = ext2_get_superblock(ip->dev);
  if (sb == 0) {
    // Not a valid ext2 file system, fall back to xv6 implementation
    return writei(ip, user_src, src, off, n);
  }
  
  // 使用ext2专用的块映射和写入逻辑
  uint tot, m;
  struct buf *bp;

  if(off > ip->size || off + n < off)
    return -1;
  if(off + n > MAXFILE*BSIZE)
    return -1;

  for(tot=0; tot<n; tot+=m, off+=m, src+=m){
    uint addr = ext2_bmap(ip, off/BSIZE);
    if(addr == 0)
      break;
    bp = bread(ip->dev, addr);
    m = min(n - tot, BSIZE - off%BSIZE);
    if(either_copyin(bp->data + (off % BSIZE), user_src, src, m) == -1) {
      brelse(bp);
      break;
    }
    log_write(bp);
    brelse(bp);
  }

  if(off > ip->size)
    ip->size = off;

  // 写入inode回磁盘
  ext2_write_inode(ip);

  return tot;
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
  
  // Find the inode number by name
  uint inum;
  uint doff = 0;
  if (ext2_find_inum(dp, name, &inum, poff ? poff : &doff) < 0) {
    return -1; // entry not found
  }
  
  // Get the inode for the found entry
  struct inode* ip = iget(dp->dev, inum);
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
  
  // Try to discover real parent from existing '..' if present
  uint parent_inum = dp->inum;
  if (dp->size >= 8 && dp->addrs[0] != 0) {
    uint blk_size = ext2_get_block_size(dp->dev);
    struct buf* bp = bread(dp->dev, dp->addrs[0]);
    if (bp) {
      uint offset = 0;
      uint remaining = blk_size;
      while (remaining >= 8) {
        struct ext2_dir_entry* de = (struct ext2_dir_entry*)(bp->data + offset);
        if (de->rec_len == 0 || de->rec_len > remaining)
          break;
        if (de->inode != 0 && de->name_len == 2 && de->name[0] == '.' && de->name[1] == '.') {
          parent_inum = de->inode;
          break;
        }
        offset += de->rec_len;
        remaining -= de->rec_len;
      }
      brelse(bp);
    }
  }

  // Add the directory entry
  return ext2_add_dir_entry(dp, name, inum, parent_inum);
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
