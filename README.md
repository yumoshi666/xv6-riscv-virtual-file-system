# xv6-riscv-rev5 虚拟文件系统版

xv6是Dennis Ritchie和Ken Thompson的Unix Version 6 (v6)的重新实现。xv6大致遵循v6的结构和风格，但使用ANSI C为现代RISC-V多处理器实现。

本版本为xv6添加了虚拟文件系统(VFS)功能，使其能够同时支持多种文件系统类型。

## 主要特性

- ✅ 支持多种文件系统类型
  - xv6文件系统（默认）
  - ext2文件系统（支持动态挂载）
- ✅ 虚拟文件系统(VFS)架构
- ✅ 动态挂载和卸载功能
- ✅ 保持与原有xv6系统的兼容性
- ✅ 模块化设计，易于扩展

## 项目背景

本项目是2025年全国大学生计算机系统能力大赛-操作系统设计赛-中西部区域赛-功能挑战赛道的参赛作品，旨在为xv6操作系统添加虚拟文件系统功能，使其能够同时支持多种文件系统类型。

## 导师信息

- 姓名：文艳军
- Github ID：https://github.com/yanjun-wen
- 邮箱：yjwen@nudt.edu.cn

## 构建和运行

### 环境要求

- RISC-V "newlib" 工具链（可从 https://github.com/riscv/riscv-gnu-toolchain 获取）
- 针对 riscv64-softmmu 编译的 qemu

### 构建命令

```bash
# 清理旧的构建文件
make clean

# 构建内核
make

# 运行xv6
make qemu
```

## VFS使用说明

### 启动流程

1. 系统启动时使用xv6文件系统作为根文件系统
2. 启动后可以手动挂载ext2文件系统到/mnt目录
3. 支持在/mnt目录下访问ext2文件系统的内容
4. 可以随时卸载/mnt目录的ext2文件系统

### 系统调用接口

#### mount系统调用

```c
// 挂载文件系统
// 参数：设备号, 设备名, 文件系统类型, 挂载点
mount(1, "disk1", "ext2", "/mnt");
```

#### umount系统调用

```c
// 卸载文件系统
// 参数：挂载点
umount("/mnt");
```

### 示例程序

```c
#include "types.h"
#include "stat.h"
#include "user.h"

int main(void) {
    // 挂载ext2文件系统到/mnt目录
    mount(1, "disk1", "ext2", "/mnt");
    
    // 可以在这里访问/mnt目录下的ext2文件系统内容
    
    // 卸载/mnt目录
    umount("/mnt");
    
    exit(0);
}
```

## 技术实现

### VFS核心架构

#### 数据结构

- **文件系统类型**：`enum fs_type`，定义了支持的文件系统类型
- **文件系统操作接口**：`struct fs_ops`，提供了统一的文件系统操作接口
- **挂载点结构**：`struct mount`，管理文件系统的挂载信息

#### 核心功能

- 文件系统注册和管理
- 挂载点管理
- mount和umount系统调用
- inode扩展，支持跨文件系统操作

### 新增文件

- `kernel/vfs.h`：VFS头文件，定义数据结构和接口
- `kernel/vfs.c`：VFS实现文件，核心功能实现

### 修改文件

- `kernel/fs.h`：移除原有的VFS相关定义
- `kernel/file.h`：为inode添加mount字段
- `kernel/sysfile.c`：添加mount和umount系统调用
- `kernel/syscall.h`：添加mount和umount系统调用号
- `kernel/syscall.c`：添加系统调用映射
- `kernel/defs.h`：添加VFS相关函数声明
- `kernel/main.c`：添加VFS初始化调用
- `Makefile`：添加vfs.o到编译列表

## 项目结构

```
.
├── kernel/           # 内核代码
│   ├── vfs.h        # VFS头文件
│   ├── vfs.c        # VFS实现文件
│   └── ...          # 其他内核文件
├── user/            # 用户程序
├── Makefile         # 构建脚本
├── README.md        # 项目说明文档
└── ...              # 其他项目文件
```

## 后续扩展建议

1. **实现完整的ext2文件系统驱动**
2. **添加更多文件系统支持（如FAT、NTFS等）**
3. **完善umount功能**
4. **添加文件系统类型自动检测**
5. **优化挂载点查找算法**
6. **添加更多VFS测试用例**

## 致谢

xv6的开发得到了以下人员的贡献：Russ Cox（上下文切换、锁）、Cliff Frey（MP）、Xiao Yu（MP）、Nickolai Zeldovich和Austin Clements。

我们也感谢Abhinavpatel00、Takahiro Aoyagi等多位贡献者提供的错误报告和补丁。

## 参考资料

- xv6-riscv-rev5：xv6-riscv第5版源码
- xv6-静春山-中山大学：参考项目：2025年操作系统全国赛内核赛道"静春山"团队的xv6项目
- xv6-RuOK-武汉大学：参考项目：2025年操作系统全国赛内核赛道"RuOK"团队的xv6项目

## 许可证

MIT许可证，详见LICENSE文件。

## 错误报告

如有错误或建议，请联系项目导师或提交GitHub Issue。