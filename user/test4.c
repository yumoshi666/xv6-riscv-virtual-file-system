#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "user.h"

// 简单的strcat实现
char* strcat(char* dest, const char* src) {
  char* ptr = dest + strlen(dest);
  while (*src != '\0') {
    *ptr++ = *src++;
  }
  *ptr = '\0';
  return dest;
}

// 测试路径检测和挂载点匹配
void test_path_detection() {
  printf("\n=== 测试路径检测 ===\n");
  
  // 创建挂载点
  if (mkdir("/mymount") < 0) {
    printf("mkdir /mymount failed\n");
  }
  
  // 挂载文件系统
  if (mount("/dev/vda1", "/mymount", "ext2") < 0) {
    printf("mount failed\n");
    return;
  }
  
  // 测试路径匹配
  printf("测试路径匹配...\n");
  
  // 创建测试文件
  int fd = open("/mymount/test.txt", O_WRONLY | O_CREATE);
  if (fd < 0) {
    printf("open /mymount/test.txt failed\n");
  } else {
    char* test_str = "test path detection";
    write(fd, test_str, strlen(test_str));
    close(fd);
    printf("创建文件 /mymount/test.txt 成功\n");
  }
  
  // 读取测试文件
  fd = open("/mymount/test.txt", O_RDONLY);
  if (fd < 0) {
    printf("open /mymount/test.txt for read failed\n");
  } else {
    char buf[100];
    int n = read(fd, buf, sizeof(buf));
    if (n > 0) {
      buf[n] = '\0';
      printf("读取文件内容: %s\n", buf);
    }
    close(fd);
  }
  
  // 测试嵌套路径
  if (mkdir("/mymount/subdir") < 0) {
    printf("mkdir /mymount/subdir failed\n");
  } else {
    printf("创建目录 /mymount/subdir 成功\n");
  }
  
  // 卸载文件系统
  if (umount("/mymount") < 0) {
    printf("umount failed\n");
  } else {
    printf("卸载文件系统成功\n");
  }
}

// 测试空闲块列表和多块组支持
void test_free_block_list() {
  printf("\n=== 测试空闲块列表和多块组支持 ===\n");
  
  // 创建挂载点
  if (mkdir("/testmount") < 0) {
    printf("mkdir /testmount failed\n");
  }
  
  // 挂载文件系统
  if (mount("/dev/vda1", "/testmount", "ext2") < 0) {
    printf("mount failed\n");
    return;
  }
  
  // 测试批量创建文件，触发多块分配
  printf("测试批量创建文件...\n");
  
  for (int i = 0; i < 10; i++) {
    char fname[32] = "/testmount/file";
    char num[4];
    int j = 0;
    int n = i;
    while (n > 0) {
      num[j++] = (n % 10) + '0';
      n /= 10;
    }
    if (i == 0) {
      num[j++] = '0';
    }
    // 反转数字字符串
    for (int k = 0; k < j / 2; k++) {
      char temp = num[k];
      num[k] = num[j - k - 1];
      num[j - k - 1] = temp;
    }
    num[j] = '\0';
    strcat(fname, num);
    strcat(fname, ".txt");
    
    int fd = open(fname, O_WRONLY | O_CREATE);
    if (fd < 0) {
      printf("open file failed\n");
      continue;
    }
    
    // 写入一些数据
    char buf[512] = "This is test file";
    write(fd, buf, strlen(buf));
    close(fd);
    
    printf("创建文件成功\n");
  }
  
  // 测试删除文件，触发块释放到空闲列表
  printf("测试删除文件...\n");
  
  for (int i = 0; i < 5; i++) {
    char fname[32] = "/testmount/file";
    char num[4];
    int j = 0;
    int n = i;
    while (n > 0) {
      num[j++] = (n % 10) + '0';
      n /= 10;
    }
    if (i == 0) {
      num[j++] = '0';
    }
    // 反转数字字符串
    for (int k = 0; k < j / 2; k++) {
      char temp = num[k];
      num[k] = num[j - k - 1];
      num[j - k - 1] = temp;
    }
    num[j] = '\0';
    strcat(fname, num);
    strcat(fname, ".txt");
    
    if (unlink(fname) < 0) {
      printf("unlink failed\n");
    } else {
      printf("删除文件成功\n");
    }
  }
  
  // 测试再次创建文件，应该使用空闲列表中的块
  printf("测试再次创建文件（使用空闲块）...\n");
  
  for (int i = 0; i < 3; i++) {
    char fname[32] = "/testmount/newfile";
    char num[4];
    int j = 0;
    int n = i;
    while (n > 0) {
      num[j++] = (n % 10) + '0';
      n /= 10;
    }
    if (i == 0) {
      num[j++] = '0';
    }
    // 反转数字字符串
    for (int k = 0; k < j / 2; k++) {
      char temp = num[k];
      num[k] = num[j - k - 1];
      num[j - k - 1] = temp;
    }
    num[j] = '\0';
    strcat(fname, num);
    strcat(fname, ".txt");
    
    int fd = open(fname, O_WRONLY | O_CREATE);
    if (fd < 0) {
      printf("open failed\n");
      continue;
    }
    
    char buf[512] = "This is new test file";
    write(fd, buf, strlen(buf));
    close(fd);
    
    printf("创建文件成功\n");
  }
  
  // 卸载文件系统
  if (umount("/testmount") < 0) {
    printf("umount failed\n");
  } else {
    printf("卸载文件系统成功\n");
  }
}

int main() {
  printf("开始运行 test4...\n");
  
  test_path_detection();
  test_free_block_list();
  
  printf("\ntest4 运行完成\n");
  return 0;
}
