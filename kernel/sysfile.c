//
// File-system system calls.
// Mostly argument checking, since we don't trust
// user code, and calls into file.c and fs.c.
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "fcntl.h"
#include "vfs.h"
#include "ext2.h"

// Fetch the nth word-sized system call argument as a file descriptor
// and return both the descriptor and the corresponding struct file.
static int
argfd(int n, int *pfd, struct file **pf)
{
  int fd;
  struct file *f;

  argint(n, &fd);
  if(fd < 0 || fd >= NOFILE || (f=myproc()->ofile[fd]) == 0)
    return -1;
  if(pfd)
    *pfd = fd;
  if(pf)
    *pf = f;
  return 0;
}

// Allocate a file descriptor for the given file.
// Takes over file reference from caller on success.
static int
fdalloc(struct file *f)
{
  int fd;
  struct proc *p = myproc();

  for(fd = 0; fd < NOFILE; fd++){
    if(p->ofile[fd] == 0){
      p->ofile[fd] = f;
      return fd;
    }
  }
  return -1;
}

uint64
sys_dup(void)
{
  struct file *f;
  int fd;

  if(argfd(0, 0, &f) < 0)
    return -1;
  if((fd=fdalloc(f)) < 0)
    return -1;
  filedup(f);
  return fd;
}

uint64
sys_read(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if(argfd(0, 0, &f) < 0)
    return -1;
  return fileread(f, p, n);
}

uint64
sys_write(void)
{
  struct file *f;
  int n;
  uint64 p;
  
  argaddr(1, &p);
  argint(2, &n);
  if(argfd(0, 0, &f) < 0)
    return -1;

  return filewrite(f, p, n);
}

uint64
sys_close(void)
{
  int fd;
  struct file *f;

  if(argfd(0, &fd, &f) < 0)
    return -1;
  myproc()->ofile[fd] = 0;
  fileclose(f);
  return 0;
}

uint64
sys_fstat(void)
{
  struct file *f;
  uint64 st; // user pointer to struct stat

  argaddr(1, &st);
  if(argfd(0, 0, &f) < 0)
    return -1;
  return filestat(f, st);
}

// Create the path new as a link to the same inode as old.
uint64
sys_link(void)
{
  char name[DIRSIZ], new[MAXPATH], old[MAXPATH];
  struct inode *dp, *ip;

  if(argstr(0, old, MAXPATH) < 0 || argstr(1, new, MAXPATH) < 0)
    return -1;

  begin_op();
  if((ip = namei(old)) == 0){
    end_op();
    return -1;
  }

  ilock(ip);
  if(ip->type == T_DIR){
    iunlockput(ip);
    end_op();
    return -1;
  }

  ip->nlink++;
  iupdate(ip);
  iunlock(ip);

  if((dp = nameiparent(new, name)) == 0)
    goto bad;
  ilock(dp);
  if(dp->dev != ip->dev || dirlink(dp, name, ip->inum) < 0){
    iunlockput(dp);
    goto bad;
  }
  iunlockput(dp);
  iput(ip);

  end_op();

  return 0;

bad:
  ilock(ip);
  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);
  end_op();
  return -1;
}

// Is the directory dp empty except for "." and ".." ?
static int
isdirempty(struct inode *dp)
{
  int off;
  struct dirent de;

  for(off=2*sizeof(de); off<dp->size; off+=sizeof(de)){
    if(readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("isdirempty: readi");
    if(de.inum != 0)
      return 0;
  }
  return 1;
}

uint64
sys_unlink(void)
{
  struct inode *ip, *dp;
  struct dirent de;
  char name[DIRSIZ], path[MAXPATH];
  uint off;

  if(argstr(0, path, MAXPATH) < 0)
    return -1;

  begin_op();
  if((dp = nameiparent(path, name)) == 0){
    end_op();
    return -1;
  }

  ilock(dp);

  // Cannot unlink "." or "..".
  if(namecmp(name, ".") == 0 || namecmp(name, "..") == 0)
    goto bad;

  if((ip = dirlookup(dp, name, &off)) == 0)
    goto bad;
  ilock(ip);

  if(ip->nlink < 1)
    panic("unlink: nlink < 1");
  if(ip->type == T_DIR && !isdirempty(ip)){
    iunlockput(ip);
    goto bad;
  }

  struct mount* mdp = get_mount(dp->dev);
  if (mdp && mdp->type == FS_EXT2 && mdp->ops && mdp->ops->writei) {
    // ext2 目录项是可变长，不能清零 rec_len；只将 inode 置 0 保留 rec_len/name_len
    uint zero = 0;
    int wret = mdp->ops->writei(dp, 0, (uint64)&zero, off, sizeof(zero));
    if (wret != sizeof(zero))
      panic("unlink: writei ext2");
  } else {
    memset(&de, 0, sizeof(de));
    int wret = -1;
    if (mdp && mdp->ops && mdp->ops->writei)
      wret = mdp->ops->writei(dp, 0, (uint64)&de, off, sizeof(de));
    else
      wret = writei(dp, 0, (uint64)&de, off, sizeof(de));
    if(wret != sizeof(de))
      panic("unlink: writei");
  }
  if(ip->type == T_DIR){
    dp->nlink--;
    if (mdp && mdp->ops && mdp->ops->write_inode)
      mdp->ops->write_inode(dp);
    else
      iupdate(dp);
  }
  iunlockput(dp);

  ip->nlink--;
  // persist target inode change via filesystem ops
  if (mdp && mdp->ops && mdp->ops->write_inode)
    mdp->ops->write_inode(ip);
  else
    iupdate(ip);
  iunlockput(ip);

  end_op();

  return 0;

bad:
  iunlockput(dp);
  end_op();
  return -1;
}

static struct inode*
create(char *path, short type, short major, short minor)
{
  struct inode *ip, *dp;
  char name[DIRSIZ];

  if((dp = nameiparent(path, name)) == 0)
    return 0;

  ilock(dp);

  if((ip = dirlookup(dp, name, 0)) != 0){
    iunlockput(dp);
    ilock(ip);
    if(type == T_FILE && (ip->type == T_FILE || ip->type == T_DEVICE))
      return ip;
    iunlockput(ip);
    return 0;
  }

  // Allocate inode via filesystem ops if mounted
  struct mount* m = get_mount(dp->dev);
  if (m && m->ops && m->ops->alloc_inode) {
    ip = m->ops->alloc_inode(dp->dev, type);
  } else {
    ip = ialloc(dp->dev, type);
  }
  if(ip == 0){
    iunlockput(dp);
    return 0;
  }

  ilock(ip);
  ip->major = major;
  ip->minor = minor;
  ip->nlink = 1;
  // Persist inode via filesystem ops if any
  if (m && m->ops && m->ops->write_inode)
    m->ops->write_inode(ip);
  else
    iupdate(ip);

  if(type == T_DIR){
    if (m && m->type == FS_EXT2) {
      if (ext2_init_dir(ip, dp->inum) < 0)
        goto fail;
    } else {
      // No ip->nlink++ for ".": avoid cyclic ref count.
      if(dirlink(ip, ".", ip->inum) < 0 || dirlink(ip, "..", dp->inum) < 0)
        goto fail;
    }
  }

  int linkrc = -1;
  if (m && m->ops && m->ops->dirlink)
    linkrc = m->ops->dirlink(dp, name, ip->inum);
  else
    linkrc = dirlink(dp, name, ip->inum);
  if(linkrc < 0)
    goto fail;

  if(type == T_DIR){
    dp->nlink++;  // for ".."
  }

  // Write the directory inode back to disk
  if (m && m->ops && m->ops->write_inode) {
    m->ops->write_inode(dp);
  } else {
    iupdate(dp);
  }

  iunlockput(dp);

  return ip;

 fail:
  // something went wrong. de-allocate ip.
  ip->nlink = 0;
  if (m && m->ops && m->ops->write_inode)
    m->ops->write_inode(ip);
  else
    iupdate(ip);
  iunlockput(ip);
  iunlockput(dp);
  return 0;
}

uint64
sys_open(void)
{
  char path[MAXPATH];
  int fd, omode;
  struct file *f;
  struct inode *ip;
  int n;

  argint(1, &omode);
  if((n = argstr(0, path, MAXPATH)) < 0)
    return -1;

  begin_op();

  if(omode & O_CREATE){
    ip = create(path, T_FILE, 0, 0);
    if(ip == 0){
      end_op();
      return -1;
    }
  } else {
    if((ip = namei(path)) == 0){
      end_op();
      return -1;
    }
    ilock(ip);
    if(ip->type == T_DIR && omode != O_RDONLY){
      iunlockput(ip);
      end_op();
      return -1;
    }
  }

  if(ip->type == T_DEVICE && (ip->major < 0 || ip->major >= NDEV)){
    iunlockput(ip);
    end_op();
    return -1;
  }

  if((f = filealloc()) == 0 || (fd = fdalloc(f)) < 0){
    if(f)
      fileclose(f);
    iunlockput(ip);
    end_op();
    return -1;
  }

  if(ip->type == T_DEVICE){
    f->type = FD_DEVICE;
    f->major = ip->major;
  } else {
    f->type = FD_INODE;
    f->off = 0;
  }
  f->ip = ip;
  f->readable = !(omode & O_WRONLY);
  f->writable = (omode & O_WRONLY) || (omode & O_RDWR);

  if((omode & O_TRUNC) && ip->type == T_FILE){
    // Check if this inode belongs to a mounted non-xv6 filesystem (e.g., ext2)
    struct mount* m = get_mount(ip->dev);
    if (m && m->type == FS_EXT2 && m->ops && m->ops->truncate_inode) {
      // Use filesystem-specific truncate_inode function
      m->ops->truncate_inode(ip);
    } else {
      // Use xv6 native truncate function
      itrunc(ip);
    }
  }

  iunlock(ip);
  end_op();

  return fd;
}

uint64
sys_mkdir(void)
{
  char path[MAXPATH];
  struct inode *ip;

  begin_op();
  if(argstr(0, path, MAXPATH) < 0 || (ip = create(path, T_DIR, 0, 0)) == 0){
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_mknod(void)
{
  struct inode *ip;
  char path[MAXPATH];
  int major, minor;

  begin_op();
  argint(1, &major);
  argint(2, &minor);
  if((argstr(0, path, MAXPATH)) < 0 ||
     (ip = create(path, T_DEVICE, major, minor)) == 0){
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_chdir(void)
{
  char path[MAXPATH];
  struct inode *ip;
  struct proc *p = myproc();
  
  begin_op();
  if(argstr(0, path, MAXPATH) < 0 || (ip = namei(path)) == 0){
    end_op();
    return -1;
  }
  ilock(ip);
  if(ip->type != T_DIR){
    iunlockput(ip);
    end_op();
    return -1;
  }
  iunlock(ip);
  iput(p->cwd);
  end_op();
  p->cwd = ip;
  return 0;
}

uint64
sys_exec(void)
{
  char path[MAXPATH], *argv[MAXARG];
  int i;
  uint64 uargv, uarg;

  argaddr(1, &uargv);
  if(argstr(0, path, MAXPATH) < 0) {
    return -1;
  }
  memset(argv, 0, sizeof(argv));
  for(i=0;; i++){
    if(i >= NELEM(argv)){
      goto bad;
    }
    if(fetchaddr(uargv+sizeof(uint64)*i, (uint64*)&uarg) < 0){
      goto bad;
    }
    if(uarg == 0){
      argv[i] = 0;
      break;
    }
    argv[i] = kalloc();
    if(argv[i] == 0)
      goto bad;
    if(fetchstr(uarg, argv[i], PGSIZE) < 0)
      goto bad;
  }

  int ret = kexec(path, argv);

  for(i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);

  return ret;

 bad:
  for(i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);
  return -1;
}

uint64
sys_pipe(void)
{
  uint64 fdarray; // user pointer to array of two integers
  struct file *rf, *wf;
  int fd0, fd1;
  struct proc *p = myproc();

  argaddr(0, &fdarray);
  if(pipealloc(&rf, &wf) < 0)
    return -1;
  fd0 = -1;
  if((fd0 = fdalloc(rf)) < 0 || (fd1 = fdalloc(wf)) < 0){
    if(fd0 >= 0)
      p->ofile[fd0] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  if(copyout(p->pagetable, fdarray, (char*)&fd0, sizeof(fd0)) < 0 ||
     copyout(p->pagetable, fdarray+sizeof(fd0), (char *)&fd1, sizeof(fd1)) < 0){
    p->ofile[fd0] = 0;
    p->ofile[fd1] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  return 0;
}

// Mount a file system
uint64
sys_mount(void)
{
  char devpath[32], mountpoint[64], fstype[16];
  int dev;
  enum fs_type type;
  struct mount* m;
  
  // Get arguments: devpath, mountpoint, fstype
  if(argstr(0, devpath, sizeof(devpath)) < 0 ||
     argstr(1, mountpoint, sizeof(mountpoint)) < 0 ||
     argstr(2, fstype, sizeof(fstype)) < 0) {
    return -1;
  }
  
  // Determine file system type
  if (strncmp(fstype, "xv6", 3) == 0) {
    type = FS_XV6;
  } else if (strncmp(fstype, "ext2", 4) == 0) {
    type = FS_EXT2;
  } else {
    return -1;
  }
  
  // 简单设备路径解析：映射 /dev/vda, /dev/vdb 及其分区到设备号
  // 约定：vda -> 0 号设备；vdb -> 1 号设备。分区目前不解析偏移，仅识别设备号。
  // 示例：/dev/vda, /dev/vda1, /dev/vdb, /dev/vdb1
  if (strncmp(devpath, "/dev/vda1", 9) == 0) {
    dev = 1;  // Map /dev/vda1 to second virtio disk (ext2.img)
  } else if (strncmp(devpath, "/dev/vdb", 8) == 0) {
    dev = 1;
  } else {
    // 默认回落到 0 号设备
    dev = 0;
  }
  
  m = mount_fs(dev, devpath, type, mountpoint);
  if (m == 0) {
    return -1;
  }
  
  return 0;
}

// Unmount a file system
uint64
sys_umount(void)
{
  char mountpoint[64];
  
  if(argstr(0, mountpoint, sizeof(mountpoint)) < 0) {
    return -1;
  }
  begin_op();
  int r = umount_fs(mountpoint);
  end_op();
  if (r < 0)
    return -1;

  return 0;
}
