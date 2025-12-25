#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user.h"

void main() {
  int inf, outf, i;
  char buf[512];  // Reduced buffer size to avoid stack overflow
  
  // 打开源文件
  inf = open("/tests/test1.txt", O_RDONLY);
  if (inf < 0) {
    fprintf(2, "test1: 无法打开源文件 /tests/test1.txt\n");
    exit(1);
  }
  
  // 打开目标文件
  outf = open("/mnt/test1.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if (outf < 0) {
    fprintf(2, "test1: 无法打开目标文件 /mnt/test1.txt\n");
    close(inf);
    exit(1);
  }
  
  // 复制文件内容
  do {
    i = read(inf, buf, 4096);
    if (i < 0) {
      fprintf(2, "test1: 读取文件错误\n");
      break;
    }
    if (i > 0) {
      if (write(outf, buf, i) != i) {
        fprintf(2, "test1: 写入文件错误\n");
        break;
      }
    }
  } while (i > 0);
  
  // 关闭文件
  close(outf);
  close(inf);
  
  fprintf(1, "test1: 文件复制成功\n");
  exit(0);
}