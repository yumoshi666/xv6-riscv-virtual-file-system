#include "kernel/types.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  if (argc != 2) {
    fprintf(2, "usage: umount mountpoint\n");
    exit(1);
  }

  if (umount(argv[1]) < 0) {
    fprintf(2, "umount failed\n");
    exit(1);
  }

  exit(0);
}