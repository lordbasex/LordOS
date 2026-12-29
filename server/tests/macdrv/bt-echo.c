/* bt-echo.c: for the VM (bluetooth.sh). "up": brings hci0 up and prints its address. "echo": sends ACL packets of many sizes over a user channel of hci0 and compares what bt-chip.py sends back */
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
struct sa { unsigned short f, dev, ch; };
int main(int argc, char **argv)
{
	int s = socket(31, SOCK_RAW, 1), u = socket(31, SOCK_RAW, 1), n, ok = 0, bad = 0, i, got;
	struct sa a = { 31, 0, 1 };
	unsigned char d[1200], r[4200];
	struct pollfd p = { .fd = u, .events = POLLIN };

	if (argc < 2 || strcmp(argv[1], "echo")) {
		unsigned char b[92] = { 0 };

		if (ioctl(s, 0x400448C9, 0) && errno != EALREADY) { perror("up"); return 1; }	/* HCIDEVUP */
		if (ioctl(s, 0x800448D3, b)) { perror("info"); return 1; }			/* HCIGETDEVINFO */
		printf("%02X:%02X:%02X:%02X:%02X:%02X\n", b[15], b[14], b[13], b[12], b[11], b[10]);
		return !(b[16] & 1);
	}
	ioctl(s, 0x400448CA, 0);	/* HCIDEVDOWN */
	if (bind(u, (void *)&a, sizeof a)) { perror("user channel"); return 1; }
	for (n = 0; n <= 1021; n += n < 300 ? 1 : 103) {
		d[0] = 2; d[1] = 1; d[2] = 0x20; d[3] = n; d[4] = n >> 8;
		for (i = 0; i < n; i++) d[5 + i] = rand();
		if (write(u, d, n + 5) != n + 5) { perror("write"); return 1; }
		got = poll(&p, 1, 3000) == 1 ? read(u, r, sizeof r) : -1;
		if (got == n + 5 && !memcmp(d, r, got)) ok++; else { bad++; printf("size %d got %d\n", n, got); }
	}
	printf("echo: %d equal, %d different\n", ok, bad);
	return bad != 0;
}
