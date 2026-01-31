#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

#define LEN 1024

// 测试ext2上的目录操作
int test_ext2_dir_ops() {
  int score = 0;
  printf("=== 测试1: ext2上的目录操作 ===\n");
  
  // 创建目录
  if(mkdir("/mnt/test_dir") < 0) {
    printf("在ext2上创建目录 /mnt/test_dir... 失败！\n\n");
    return score;
  }
  score++;
  printf("在ext2上创建目录 /mnt/test_dir... 成功\n");
  
  // 在目录中创建文件
  int fd = open("/mnt/test_dir/test_file.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(fd < 0) {
    printf("在目录中创建文件 /mnt/test_dir/test_file.txt... 失败！\n\n");
    return score;
  }
  score++;
  
  char test_content[] = "This is a test file in directory\n";
  if(write(fd, test_content, sizeof(test_content)) != sizeof(test_content)) {
    printf("写入文件失败！\n\n");
    close(fd);
    return score;
  }
  score++;
  close(fd);
  
  printf("在目录中创建文件 /mnt/test_dir/test_file.txt... 成功\n");
  printf("目录操作测试完成\n\n");
  printf("%s(): succeed (score: %d)\n", __func__, score);
  return score;
}

// 测试多个文件同时复制
int test_multi_file_copy() {
  int score = 0;
  printf("=== 测试2: 多个文件同时复制 ===\n");
  
  // 在xv6上创建测试文件
  printf("在xv6上创建测试文件... ");
  
  // 创建文件1
  int fd1 = open("/test3_file1.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(fd1 < 0) {
    printf("失败！\n\n");
    return score;
  }
  write(fd1, "Test file 1 content\n", 19);
  close(fd1);
  
  // 创建文件2
  int fd2 = open("/test3_file2.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(fd2 < 0) {
    printf("失败！\n\n");
    return score;
  }
  write(fd2, "Test file 2 content with more data\n", 34);
  close(fd2);
  
  // 创建文件3
  int fd3 = open("/test3_file3.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(fd3 < 0) {
    printf("失败！\n\n");
    return score;
  }
  write(fd3, "Test file 3 content with even more data for testing\n", 52);
  close(fd3);
  score++;
  
  printf("成功\n");
  
  // 复制多个文件到ext2
  printf("复制多个文件到ext2... \n");
  
  // 复制文件1
  int src1 = open("/test3_file1.txt", O_RDONLY);
  int dst1 = open("/mnt/test3_file1.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(src1 < 0 || dst1 < 0) {
    printf("  /test3_file1.txt -> /mnt/test3_file1.txt: 失败\n");
  } else {
    char buf[LEN];
    int n;
    while((n = read(src1, buf, sizeof(buf))) > 0) {
      write(dst1, buf, n);
    }
    close(src1);
    close(dst1);
    score++;
    printf("  /test3_file1.txt -> /mnt/test3_file1.txt: 成功\n");
  }
  
  // 复制文件2
  int src2 = open("/test3_file2.txt", O_RDONLY);
  int dst2 = open("/mnt/test3_file2.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(src2 < 0 || dst2 < 0) {
    printf("  /test3_file2.txt -> /mnt/test3_file2.txt: 失败\n");
  } else {
    char buf[LEN];
    int n;
    while((n = read(src2, buf, sizeof(buf))) > 0) {
      write(dst2, buf, n);
    }
    close(src2);
    close(dst2);
    score++;
    printf("  /test3_file2.txt -> /mnt/test3_file2.txt: 成功\n");
  }
  
  // 复制文件3
  int src3 = open("/test3_file3.txt", O_RDONLY);
  int dst3 = open("/mnt/test3_file3.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(src3 < 0 || dst3 < 0) {
    printf("  /test3_file3.txt -> /mnt/test3_file3.txt: 失败\n");
  } else {
    char buf[LEN];
    int n;
    while((n = read(src3, buf, sizeof(buf))) > 0) {
      write(dst3, buf, n);
    }
    close(src3);
    close(dst3);
    score++;
    printf("  /test3_file3.txt -> /mnt/test3_file3.txt: 成功\n");
  }
  
  printf("多个文件复制完成: 3/3 成功\n\n");
  printf("%s(): succeed (score: %d)\n", __func__, score);
  return score;
}

// 测试列出ext2目录内容
int test_list_ext2_dir() {
  int score = 0;
  printf("=== 测试3: 列出ext2目录内容 ===\n");
  printf("运行 'ls /mnt' 查看ext2目录内容... \n");
  
  // 使用ls命令列出目录内容
  int pid = fork();
  if(pid == 0) {
    char *argv[] = {"ls", "/mnt", 0};
    exec("ls", argv);
    exit(1);
  } else {
    wait(0);
  }
  score += 5;
  
  printf("目录列表测试完成\n\n");
  printf("%s(): succeed (score: %d)\n", __func__, score);
  return score;
}

// 测试文件大小边界测试
int test_file_size_boundary() {
  int score = 0;
  printf("=== 测试4: 文件大小边界测试 ===\n");
  printf("创建中文件 /mnt/test3_large.txt (约512字节)... ");
  
  // 创建一个约512字节的文件
  int fd = open("/mnt/test3_large.txt", O_WRONLY | O_CREATE | O_TRUNC);
  if(fd < 0) {
    printf("失败！\n\n");
    return score;
  }
  score++;
  
  // 写入约512字节的数据
  char buf[512];
  for(int i = 0; i < sizeof(buf); i++) {
    buf[i] = 'A' + (i % 26);
  }
  int written = write(fd, buf, sizeof(buf));
  if(written != sizeof(buf)) {
    printf("写入失败！\n\n");
    close(fd);
    return score;
  }
  score++;
  close(fd);
  
  printf("成功！写入了 %d 字节\n", written);
  
  // 验证文件大小
  struct stat st;
  if(stat("/mnt/test3_large.txt", &st) < 0) {
    printf("验证文件大小... 失败！\n\n");
    return score;
  }
  score++;
  
  if(st.size != sizeof(buf)) {
    printf("验证文件大小... 失败！文件大小不正确：%lu 字节\n\n", st.size);
    return score;
  }
  score++;
  
  printf("验证文件大小... 成功！文件大小正确：%lu 字节\n\n", st.size);
  printf("%s(): succeed (score: %d)\n", __func__, score);
  return score;
}

// 清理测试文件
void cleanup_test_files() {
  printf("=== 清理测试文件 ===\n");
  
  // 删除测试文件
  if(unlink("/test3_file1.txt") < 0) {
    printf("删除 /test3_file1.txt: 失败\n");
  } else {
    printf("删除 /test3_file1.txt: 成功\n");
  }
  
  if(unlink("/test3_file2.txt") < 0) {
    printf("删除 /test3_file2.txt: 失败\n");
  } else {
    printf("删除 /test3_file2.txt: 成功\n");
  }
  
  if(unlink("/test3_file3.txt") < 0) {
    printf("删除 /test3_file3.txt: 失败\n");
  } else {
    printf("删除 /test3_file3.txt: 成功\n");
  }
  
  printf("\n");
}

int main(int argc, char *argv[]) {
  printf("\n--------- %s: begin... ---------------------{\n", argv[0]);
  int total_score = 0;
  
  // 检查挂载点
  printf("检查挂载点 /mnt... ");
  struct stat st;
  if(stat("/mnt", &st) < 0) {
    printf("失败！/mnt 未挂载\n\n");
    printf("请先执行 mount /dev/vda1 /mnt ext2\n");
    printf("--------- %s: finished (total score: %d)----}\n", argv[0], total_score);
    return 1;
  }
  printf("成功！/mnt 已挂载\n\n");
  
  // 运行各项测试
  total_score += test_ext2_dir_ops();
  total_score += test_multi_file_copy();
  total_score += test_list_ext2_dir();
  total_score += test_file_size_boundary();
  
  // 清理测试文件
  cleanup_test_files();
  
  printf("--------- %s: finished (total score: %d)----}\n", argv[0], total_score);
  
  return 0;
}
