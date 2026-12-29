/* nosync.c — for tests that kill programs thousands of times: a killed program loses nothing the kernel already has, so waiting for
 * the disk only makes them slow. (Cuts of power are tests/vplaces_test.c's and vkdbx_test.c's, over a pretend disk.) With
 * -Wl,--wrap=fsync,--wrap=fdatasync; never in what is installed */
int __wrap_fsync(int fd);
int __wrap_fdatasync(int fd);
int __wrap_fsync(int fd) { return fd < 0 ? -1 : 0; }
int __wrap_fdatasync(int fd) { return fd < 0 ? -1 : 0; }
