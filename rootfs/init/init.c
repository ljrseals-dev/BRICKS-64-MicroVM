// PID 1 for the BRICK-64 guest. Static. Mounts minimal pseudo-filesystems
// read-only where possible, signals InitStart, seeds entropy from the
// cmdline seed (controlled entropy), runs the agent, powers off on exit.
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/random.h>

static void marker(unsigned char v) { outb(v, 0x0b64); }

static void seed_entropy(void) {
  char cl[512] = {0};
  int fd = open("/proc/cmdline", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  ssize_t n = read(fd, cl, sizeof(cl) - 1); close(fd);
  if (n <= 0) return;
  const char* s = strstr(cl, "brick64.seed=");
  if (!s) return;
  unsigned long long seed = strtoull(s + 13, NULL, 10);
  struct { struct rand_pool_info info; unsigned int buf[8]; } p;
  p.info.entropy_count = 256; p.info.buf_size = 32;
  for (int i = 0; i < 8; ++i) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; p.info.buf[i] = (unsigned int)(seed >> 32); }
  fd = open("/dev/urandom", O_WRONLY | O_CLOEXEC);
  if (fd >= 0) { ioctl(fd, RNDADDENTROPY, &p.info); close(fd); }
}

int main(void) {
  if (ioperm(0x0b64, 1, 1) == 0) marker(2);
  mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, "hidepid=2");
  mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC, NULL);
  mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=8m,mode=1777");
  mount(NULL, "/", NULL, MS_REMOUNT | MS_RDONLY, NULL);
  seed_entropy();
  pid_t pid = fork();
  if (pid == 0) {
    char* const argv[] = {"/sbin/b64-guest-agent", NULL};
    char* const envp[] = {NULL};
    execve(argv[0], argv, envp);
    _exit(127);
  }
  int st;
  while (waitpid(-1, &st, 0) > 0) {}
  marker(0xff);
  sync();
  reboot(RB_POWER_OFF);
  return 0;
}
