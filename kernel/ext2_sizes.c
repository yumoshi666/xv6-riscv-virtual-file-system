#include "ext2.h"
#include "types.h"
#include "printf.h"

// This program is used to check the sizes of ext2 structures
int main() {
  printf("Size of struct ext2_super_block: %d bytes\n", sizeof(struct ext2_super_block));
  printf("Size of struct ext2_group_desc: %d bytes\n", sizeof(struct ext2_group_desc));
  printf("Size of struct ext2_inode: %d bytes\n", sizeof(struct ext2_inode));
  printf("EXT2_DISK_INODE_SIZE: %d bytes\n", EXT2_DISK_INODE_SIZE);
  return 0;
}