#include "kernel/types.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  if (argc != 4) {
    fprintf(2, "usage: mount device mountpoint fstype\n");
    exit(1);
  }

  if (mount(argv[1], argv[2], argv[3]) < 0) {
    fprintf(2, "mount failed\n");
    exit(1);
  }

  exit(0);
}