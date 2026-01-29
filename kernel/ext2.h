// ext2 file system header file
// This file contains ext2 specific definitions, structures and function declarations
// for the ext2 file system implementation in xv6 VFS

#ifndef EXT2_H
#define EXT2_H

#include "types.h"

// Forward declarations for interdependent structures
struct inode;    // xv6 inode structure
struct buf;      // buffer cache block structure
struct fs_ops;   // file system operations interface
struct mount;    // mount point structure

// -------------------------- ext2 Constants -------------------------- //
#define EXT2_SUPER_MAGIC       0xEF53          // ext2 file system magic number
#define EXT2_MIN_BLOCK_SIZE    1024            // minimum block size in bytes
#define EXT2_SUPER_BLOCK_OFFSET 1024           // offset of super block in bytes
// Default on-disk ext2 inode size (will be overridden by superblock if present)
#define EXT2_DISK_INODE_SIZE   128
#define EXT2_INODES_PER_BLOCK  (EXT2_MIN_BLOCK_SIZE / EXT2_DISK_INODE_SIZE)  // number of inodes per block

// -------------------------- ext2 Structures -------------------------- //

// ext2 super block structure
// Contains metadata about the entire file system
struct ext2_super_block {
  uint32 s_inodes_count;         // total number of inodes in the file system
  uint32 s_blocks_count;         // total number of blocks in the file system
  uint32 s_r_blocks_count;       // number of reserved blocks for superuser
  uint32 s_free_blocks_count;    // number of free blocks in the file system
  uint32 s_free_inodes_count;    // number of free inodes in the file system
  uint32 s_first_data_block;     // block number of the first data block
  uint32 s_log_block_size;       // block size (log2 of block size in bytes)
  uint32 s_log_frag_size;        // fragment size (log2 of fragment size in bytes)
  uint32 s_blocks_per_group;     // number of blocks per block group
  uint32 s_frags_per_group;      // number of fragments per block group
  uint32 s_inodes_per_group;     // number of inodes per block group
  uint32 s_mtime;                // last mount time (UNIX timestamp)
  uint32 s_wtime;                // last write time (UNIX timestamp)
  uint16 s_mnt_count;            // number of times the file system has been mounted
  uint16 s_max_mnt_count;        // maximum number of mounts before checking
  uint16 s_magic;                // magic number (EXT2_SUPER_MAGIC)
  // The following fields are needed to know on-disk inode size (rev 1+)
  uint16 s_state;                // file system state
  uint16 s_errors;               // behaviour when detecting errors
  uint16 s_minor_rev_level;      // minor revision level
  uint32 s_lastcheck;            // time of last check
  uint32 s_checkinterval;        // max time between checks
  uint32 s_creator_os;           // OS
  uint32 s_rev_level;            // Revision level
  uint16 s_def_resuid;           // Default uid for reserved blocks
  uint16 s_def_resgid;           // Default gid for reserved blocks
  uint32 s_first_ino;            // First non-reserved inode
  uint16 s_inode_size;           // Size of inode structure
  uint16 s_block_group_nr;       // Block group # of this superblock
  uint32 s_feature_compat;       // Compatible feature set
  uint32 s_feature_incompat;     // Incompatible feature set
  uint32 s_feature_ro_compat;    // Readonly-compatible feature set
} __attribute__((packed));        // ensure no padding

// ext2 block group descriptor
// Contains metadata about a block group
struct ext2_group_desc {
  uint32 bg_block_bitmap;        // block number of the block bitmap for this group
  uint32 bg_inode_bitmap;        // block number of the inode bitmap for this group
  uint32 bg_inode_table;         // block number of the inode table for this group
  uint16 bg_free_blocks_count;   // number of free blocks in this group
  uint16 bg_free_inodes_count;   // number of free inodes in this group
  uint16 bg_used_dirs_count;     // number of directories in this group
  uint16 bg_pad;                 // padding to make the structure size a multiple of 4
  uint32 bg_reserved[3];         // reserved fields
} __attribute__((packed));        // ensure no padding

// ext2 inode structure (on-disk format, 128 bytes)
// Contains metadata about a file or directory
struct ext2_inode {
  uint16 i_mode;                 // file type and permissions
  uint16 i_uid;                  // user ID of the owner
  uint32 i_size;                 // file size in bytes
  uint32 i_atime;                // last access time (UNIX timestamp)
  uint32 i_ctime;                // creation time (UNIX timestamp)
  uint32 i_mtime;                // last modification time (UNIX timestamp)
  uint32 i_dtime;                // deletion time (UNIX timestamp)
  uint16 i_gid;                  // group ID of the owner
  uint16 i_links_count;          // number of hard links to this inode
  uint32 i_blocks;               // number of blocks allocated to this inode
  uint32 i_flags;                // file flags
  uint32 i_osd1;                 // OS specific data 1
  uint32 i_block[12];            // direct block pointers
  uint32 i_block_indirect;       // single indirect block pointer
  uint32 i_block_dindirect;      // double indirect block pointer
  uint32 i_block_tindirect;      // triple indirect block pointer
  uint32 i_generation;           // file generation number
  uint32 i_file_acl;             // file ACL
  uint32 i_dir_acl;              // directory ACL
  uint32 i_faddr;                // fragment address
  uint8  i_osd2[12];             // OS specific data 2
} __attribute__((packed));        // ensure no padding

// The ext2_inode structure must be exactly 128 bytes
// This is ensured by the __attribute__((packed)) and careful field layout
// sizeof(struct ext2_inode) should be exactly EXT2_DISK_INODE_SIZE (128 bytes)

// ext2 directory entry structure
// Represents an entry in a directory
struct ext2_dir_entry {
  uint32 inode;                  // inode number of the file or directory
  uint16 rec_len;                // length of this directory entry in bytes
  uint8 name_len;                // length of the file name in bytes
  uint8 file_type;               // type of file (1=regular, 2=directory, etc.)
  char name[255];                // file name (variable length, up to 255 bytes)
};

// -------------------------- ext2 Helper Functions -------------------------- //

/**
 * Read a block from the ext2 file system
 * @param dev device number
 * @param blockno block number to read
 * @return pointer to the buffer containing the block, or 0 on error
 */
struct buf* ext2_bread(uint dev, uint blockno);

/**
 * Write a block to the ext2 file system
 * @param bp buffer containing the block to write
 */
void ext2_bwrite(struct buf* bp);

/**
 * Release a block buffer
 * @param bp buffer to release
 */
void ext2_brelse(struct buf* bp);

/**
 * Get the super block of an ext2 file system
 * @param dev device number
 * @return pointer to the ext2 super block, or 0 if not found
 */
struct ext2_super_block* ext2_get_superblock(uint dev);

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
                          uint* group_no, uint* group_inum, uint* block_no, uint* block_off);

/**
 * Read an ext2 inode from disk
 * @param dev device number
 * @param inum inode number to read
 * @return pointer to the ext2 inode, or 0 on error
 */
struct ext2_inode* ext2_read_ext2_inode(uint dev, uint inum);

/**
 * Convert an ext2 inode to an xv6 inode
 * @param ei pointer to the ext2 inode
 * @param ip pointer to the xv6 inode to populate
 */
void ext2_to_xv6_inode(struct ext2_inode* ei, struct inode* ip);

/**
 * Convert an xv6 inode to an ext2 inode
 * @param ip pointer to the xv6 inode
 * @param ei pointer to the ext2 inode to populate
 */
void xv6_to_ext2_inode(struct inode* ip, struct ext2_inode* ei);

/**
 * Read a directory entry from a directory block
 * @param bp buffer containing the directory block
 * @param offset pointer to the current offset within the block
 * @param remaining pointer to the remaining bytes in the block
 * @return pointer to the directory entry, or 0 if no more entries
 */
struct ext2_dir_entry* ext2_read_dir_entry(struct buf* bp, uint* offset, uint* remaining);

/**
 * Find a directory entry by name
 * @param dp pointer to the directory inode
 * @param name name of the file or directory to find
 * @return pointer to the directory entry, or 0 if not found
 */
int ext2_find_inum(struct inode* dp, char* name, uint* inum, uint* out_off);

/**
 * Add a directory entry
 * @param dp pointer to the directory inode
 * @param name name of the file or directory to add
 * @param inum inode number of the file or directory
 * @return 0 on success, -1 on error
 */
int ext2_add_dir_entry(struct inode* dp, char* name, uint inum, uint parent_inum);

// Initialize a freshly created directory with '.' and '..'
int ext2_init_dir(struct inode* dp, uint parent_inum);

// -------------------------- ext2 File System Operations -------------------------- //

/**
 * Initialize the ext2 file system operations
 * Registers the ext2 file system with the VFS
 */
void ext2_fs_init(void);

/**
 * Get the ext2 file system operations
 * @return pointer to the ext2 file system operations structure
 */
struct fs_ops* get_ext2_fs_ops(void);

#endif // EXT2_H
