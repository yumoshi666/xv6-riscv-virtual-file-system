#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"

void main() {
  // Check if second virtio device is present
  volatile uint32 *magic = (volatile uint32*)(VIRTIO1 + 0x000);
  printf("VIRTIO1 magic: 0x%x\n", *magic);
  if(*magic == 0x74726976) {
    printf("Second virtio device present!\n");
  } else {
    printf("Second virtio device NOT present!\n");
  }
}
