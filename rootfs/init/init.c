// PID 1 for the BRICK-64 guest. Static. Mounts minimal pseudo-filesystems
// read-only where possible, signals InitStart, runs the bounded agent
// handshake, reaps it, and powers off. Workload seeds are not RNG entropy.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <unistd.h>

static void marker(unsigned char v) { outb(v, 0x0b64); }

int main(void) {
  if (ioperm(0x0b64, 1, 1) == 0) marker(2);
  mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, "hidepid=2");
  mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID | MS_NOEXEC, NULL);
  mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=8m,mode=1777");
  mount(NULL, "/", NULL, MS_REMOUNT | MS_RDONLY, NULL);
  pid_t pid = fork();
  if (pid == 0) {
    char* const argv[] = {"/sbin/b64-guest-agent", NULL};
    char* const envp[] = {NULL};
    execve(argv[0], argv, envp);
    _exit(127);
  }
  if (pid < 0) return 1;
  int st = 0;
  pid_t waited;
  do {
    waited = waitpid(pid, &st, 0);
  } while (waited < 0 && errno == EINTR);
  if (waited != pid) return 1;

  // The host only accepts this marker after receiving ShutdownAck from the
  // agent. PID 1 emits it after the agent has actually exited and been reaped.
  marker(0xff);
  sync();
  reboot(RB_POWER_OFF);
  return 0;
}
