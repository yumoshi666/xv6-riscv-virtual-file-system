# xv6-riscv虚拟文件系统版

本项目为xv6-riscv操作系统扩展了虚拟文件系统（VFS）功能，支持挂载和卸载多种文件系统，实现了跨文件系统的文件操作。

## 修改的文件

### 1. 核心VFS实现
- **kernel/vfs.h** - VFS核心头文件，定义了文件系统类型、操作接口和挂载结构
- **kernel/vfs.c** - VFS核心实现，包含文件系统注册、挂载和卸载功能

### 2. 系统调用扩展
- **kernel/syscall.h** - 添加了SYS_mount和SYS_umount系统调用号
- **kernel/syscall.c** - 在syscalls[]数组中添加了mount和umount系统调用映射
- **kernel/sysfile.c** - 实现了sys_mount和sys_umount系统调用函数

### 3. 文件系统集成
- **kernel/fs.c** - 修改了namex函数，添加了VFS挂载点处理逻辑
- **kernel/defs.h** - 添加了iget和get_mount_by_path函数声明

### 4. 用户空间支持
- **user/usys.pl** - 添加了mount和umount系统调用的stub实现
- **user/user.h** - 添加了mount()和umount()函数声明

### 5. 测试程序
- **user/test1.c** - 跨文件系统文件复制测试程序
- **user/tests/test1.txt** - 测试用文本文件

### 6. 构建配置
- **Makefile** - 添加test1程序到UPROGS，配置测试文件集成

## VFS实现原理

### 1. VFS设计架构

VFS采用分层设计，将文件系统操作抽象为统一的接口，允许不同类型的文件系统共存和交互。核心组件包括：

- **文件系统类型(fs_type)** - 标识不同的文件系统类型（如xv6、ext2）
- **文件系统操作(fs_ops)** - 统一的文件系统操作接口
- **挂载结构(mount)** - 管理已挂载的文件系统实例

### 2. 文件系统注册机制

通过`register_fs()`函数将文件系统类型注册到VFS，每个文件系统需要实现一组标准操作，包括：
- 节点分配和释放
- 节点读写
- 目录操作
- 文件内容读写

### 3. 挂载和卸载流程

**挂载流程**：
1. 解析设备名、挂载点和文件系统类型
2. 查找或创建挂载点目录
3. 分配并初始化挂载结构
4. 获取目标文件系统的根inode
5. 将挂载结构添加到挂载列表

**卸载流程**：
1. 查找对应的挂载结构
2. 检查文件系统是否正在使用
3. 释放挂载点资源
4. 从挂载列表中移除

### 4. 路径解析和挂载点处理

修改了`namex()`函数，在路径解析过程中检查挂载点：
1. 遍历路径元素
2. 检查当前目录是否为挂载点
3. 若是，切换到挂载的文件系统根inode
4. 继续处理剩余路径元素

### 5. 跨文件系统文件操作

通过VFS层的统一接口，实现了跨文件系统的文件操作：
- 从源文件系统读取数据
- 通过VFS层转发到目标文件系统
- 写入目标文件系统

## 运行方法

### 1. 编译系统

```bash
make clean
make
```

### 2. 启动xv6

```bash
make qemu
```

### 3. 执行测试

在xv6 shell中执行以下命令：

```bash
# 创建挂载点
mkdir /mnt

# 挂载ext2文件系统（假设设备为/dev/vda1）
mount /dev/vda1 /mnt ext2

# 运行跨文件系统文件复制测试1
test1

# 检查test1复制结果
cat /mnt/test1.txt

# 运行跨文件系统文件复制测试2（更详细的测试）
test2

# 检查test2复制结果
cat /mnt/hello.c

# 卸载文件系统
umount /mnt
```

## 测试说明

### test1 - 基础跨文件系统复制测试

test1程序实现了从xv6文件系统复制文件到ext2文件系统的基础功能：
1. 从`/tests/test1.txt`读取内容
2. 将内容写入`/mnt/test1.txt`
3. 输出复制结果

成功运行后，`/mnt/test1.txt`将包含与`/tests/test1.txt`相同的内容。

### test2 - 详细跨文件系统复制测试

test2程序是一个更详细的跨文件系统复制测试，包含评分机制和完整的验证流程：
1. 从xv6文件系统读取`hello.c`文件
2. 将内容写入ext2文件系统的`/mnt/hello.c`
3. 验证复制结果的正确性
4. 输出详细的测试评分

**测试评分标准**：
- 1分：成功打开源文件
- 1分：成功创建目标文件
- 3分：成功复制数据
- 1分：成功打开复制后的文件
- 1分：成功读取复制后的文件
- **总分**：7分

**预期输出**：
```
--------- test2: begin... ---------------------{
将从 xv6 文件系统复制文件到 EXT2 文件系统

✓ 文件复制成功！

验证复制结果:
✓ 复制成功！文件内容: 
#include "kernel/types.h"
#include "user/user.h"
void main () {
  printf ("Hello, world!\n");
}

现在您可以用以下命令查看复制的文件:
cat /mnt/hello.c
test_cross_fs_copy(): succeed (score: 7)
--------- test2: finished (total score: 7)----}
```

## 技术细节

### 1. 系统调用接口

```c
int mount(const char* dev, const char* mountpoint, const char* fstype);
int umount(const char* mountpoint);
```

### 2. 挂载点管理

- 使用链表管理所有挂载点
- 支持通过路径查找挂载点
- 自动处理跨文件系统路径解析

### 3. 文件系统兼容性

当前实现支持：
- xv6原生文件系统
- ext2文件系统（stub实现）

可以通过扩展`fs_ops`接口支持更多文件系统类型。

## 项目结构

```
xv6-riscv-rev5虚拟文件系统版/
├── kernel/
│   ├── vfs.h          # VFS头文件
│   ├── vfs.c          # VFS实现
│   ├── syscall.h      # 系统调用定义
│   ├── syscall.c      # 系统调用映射
│   ├── sysfile.c      # 文件系统相关系统调用
│   ├── fs.c           # 文件系统实现
│   └── defs.h         # 函数声明
├── user/
│   ├── test1.c        # 基础跨文件系统复制测试
│   ├── test2.c        # 详细跨文件系统复制测试（带评分机制）
│   ├── hello.c        # 测试用源文件
│   ├── tests/
│   │   └── test1.txt  # 测试用文本文件
│   ├── usys.pl        # 系统调用stubs生成脚本
│   └── user.h         # 用户空间头文件
└── Makefile           # 构建配置
```

## 性能和限制

- 支持最多挂载10个文件系统
- 每个进程支持最多打开16个文件
- 最大路径长度为128字节
- 支持的文件系统类型：xv6、ext2

## Git仓库操作

### 1. 配置Git用户信息

```bash
git config --global user.name "小试牛刀队"
git config --global user.email "t202510486998162@eduxiji.net"
```

### 2. 克隆项目到本地

```bash
git clone https://gitlab.eduxiji.net/T202510486486998162/project3006612-358647.git
cd project3006612-358647
```

### 3. 推送到GitLab仓库（首次上传）

如果项目已经在本地，需要推送到新的GitLab仓库：

```bash
# 配置Git用户信息
git config --global user.name "小试牛刀队"
git config --global user.email "t202510486998162@eduxiji.net"

# 添加GitLab远程仓库
git remote add origin https://gitlab.eduxiji.net/T202510486998162/project3006612-358647.git

# 推送到GitLab
git push -u origin main
```

### 4. 常用Git命令

```bash
# 查看当前状态
git status

# 添加所有修改
git add .

# 提交修改
git commit -m "提交说明"

# 推送到远程仓库
git push origin main

# 拉取最新代码
git pull origin main

# 查看提交历史
git log --oneline

# 创建新分支
git branch feature-branch

# 切换分支
git checkout feature-branch

# 合并分支
git merge feature-branch
```

### 5. GitHub/Gitee备份

项目同时备份在Gitee：

```bash
# 添加Gitee远程仓库
git remote add gitee git@gitee.com:yu-moshi/xv6-virtual-file-system.git

# 推送到Gitee
git push gitee main
```

## 后续扩展

- 实现完整的ext2文件系统支持
- 添加更多文件系统类型支持
- 实现文件系统缓存机制
- 支持符号链接和硬链接
- 添加文件系统一致性检查

## 参考资料

- [xv6 official documentation](https://pdos.csail.mit.edu/6.1810/2021/xv6.html)
- [Unix Virtual File System Design](https://www.kernel.org/doc/html/latest/filesystems/vfs.html)
- [RISC-V Architecture](https://riscv.org/technical/specifications/)

## 作者

本项目基于MIT xv6-riscv修改，添加了虚拟文件系统功能。