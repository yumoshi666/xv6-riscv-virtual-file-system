#!/bin/bash

# 创建测试脚本，用于在xv6中自动执行VFS测试
echo '#!/bin/sh
# VFS测试脚本

# 创建挂载点
mkdir /mnt

# 挂载ext2文件系统到/mnt
mount /dev/vda1 /mnt ext2

# 查看原始文件内容
cat /tests/test1

# 运行测试程序，将文件从xv6 fs复制到ext2 fs
test1

# 查看复制后的文件内容
cat /mnt/test1

# 卸载ext2文件系统
umount /mnt

echo "VFS测试完成！"
exit 0' > init.sh

# 编译并运行xv6，使用自定义init脚本
make qemu INIT=init.sh