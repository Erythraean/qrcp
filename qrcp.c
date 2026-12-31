#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define PORT 8080
#define N    25

static uint8_t qr[N][N];
static uint8_t res[N][N];

static void set_mod(int r, int c, int v)
{
	if (r >= 0 && r < N && c >= 0 && c < N) {
		qr[r][c] = (uint8_t)v;
		res[r][c] = 1;
	}
}

static void finder(int r, int c)
{
	static const uint8_t pat[7] = { 0x7f, 0x41, 0x5d, 0x5d, 0x5d, 0x41, 0x7f };

	for (int k = 0; k < 81; k++) {
		int i = k / 9 - 1;
		int j = k % 9 - 1;
		int v = (i >= 0 && i < 7 && j >= 0 && j < 7) ? ((pat[i] >> j) & 1) : 0;
		set_mod(r + i, c + j, v);
	}
}

static void align(int r, int c)
{
	for (int i = -2; i <= 2; i++) {
		for (int j = -2; j <= 2; j++) {
			int on = (abs(i) == 2 || abs(j) == 2 || (!i && !j));
			set_mod(r + i, c + j, on);
		}
	}
}

static uint8_t gf_mul(uint8_t a, uint8_t b)
{
	uint8_t p = 0;

	for (int i = 0; i < 8; i++) {
		if (b & 1)
			p ^= a;
		int hi = a & 0x80;
		a <<= 1;
		if (hi)
			a ^= 0x1d;
		b >>= 1;
	}
	return p;
}

static int next_bit(const uint8_t *cw, int *idx)
{
	int i = (*idx)++;
	if (i >= 352)
		return 0;
	return (cw[i >> 3] >> (7 - (i & 7))) & 1;
}

static void place_data(const uint8_t *cw)
{
	int idx = 0, dir = -1;

	for (int col = N - 1; col > 0; col -= 2) {
		if (col == 6)
			col--;
		for (int s = 0; s < 2 * N; s++) {
			int v = s >> 1;
			int r = (dir < 0) ? (N - 1 - v) : v;
			int c = col - (s & 1);

			if (res[r][c])
				continue;
			qr[r][c] = (uint8_t)(next_bit(cw, &idx) ^ (((r + c) & 1) == 0));
		}
		dir = -dir;
	}
}

static void encode_qr(const char *str)
{
	memset(qr, 0, sizeof(qr));
	memset(res, 0, sizeof(res));

	finder(0, 0);
	finder(0, N - 7);
	finder(N - 7, 0);
	align(18, 18);

	for (int i = 8; i < N - 8; i++) {
		set_mod(6, i, !(i & 1));
		set_mod(i, 6, !(i & 1));
	}
	set_mod(N - 8, 8, 1);

	for (int i = 0; i < 9; i++) {
		if (i != 6)
			res[8][i] = res[i][8] = 1;
		if (i < 8)
			res[8][N - 1 - i] = res[N - 1 - i][8] = 1;
	}

	uint8_t cw[44] = { 0 };
	int len = (int)strlen(str);
	int bit = 0;
	if (len > 32)
		len = 32;

#define PUT(val, n) do { \
	for (int k = (n) - 1; k >= 0; k--) { \
		if (((val) >> k) & 1) \
			cw[bit >> 3] |= (uint8_t)(1 << (7 - (bit & 7))); \
		bit++; \
	} \
} while (0)

	PUT(4, 4);
	PUT(len, 8);
	for (int i = 0; i < len; i++)
		PUT((uint8_t)str[i], 8);
	PUT(0, 4);
	while (bit & 7)
		bit++;
	for (int i = 0; (bit >> 3) < 34; i++)
		PUT((i & 1) ? 0x11 : 0xEC, 8);
#undef PUT

	static const uint8_t gen[10] = { 216, 194, 159, 111, 199, 94, 95, 113, 157, 193 };
	for (int i = 0; i < 34; i++) {
		uint8_t f = cw[i] ^ cw[34];
		memmove(&cw[34], &cw[35], 9);
		cw[43] = 0;
		for (int j = 0; j < 10; j++)
			cw[34 + j] ^= gf_mul(gen[j], f);
	}

	place_data(cw);

	static const int fc1[15] = { 0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8 };
	static const int fr1[15] = { 8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0 };
	uint16_t fmt = 0x77c4;

	for (int i = 0; i < 15; i++) {
		uint8_t b = (fmt >> (14 - i)) & 1;
		qr[fr1[i]][fc1[i]] = b;
		qr[(i < 8) ? (N - 1 - i) : 8][(i < 8) ? 8 : (N - 15 + i)] = b;
	}
}

static void print_qr(void)
{
	putchar('\n');
	for (int r = -2; r < N + 2; r += 2) {
		printf("  \x1b[47;30m");
		for (int c = -2; c < N + 2; c++) {
			int top = (r >= 0 && r < N && c >= 0 && c < N) ? qr[r][c] : 0;
			int bot = (r + 1 >= 0 && r + 1 < N && c >= 0 && c < N) ? qr[r + 1][c] : 0;
			if (top && bot)
				printf("\xE2\x96\x88");
			else if (top)
				printf("\xE2\x96\x80");
			else if (bot)
				printf("\xE2\x96\x84");
			else
				putchar(' ');
		}
		printf("\x1b[0m\n");
	}
	putchar('\n');
}

static uint32_t lan_ipv4(void)
{
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s < 0)
		return 0x7f000001u;

	struct sockaddr_in dst = {
		.sin_family = AF_INET,
		.sin_port = htons(53),
		.sin_addr.s_addr = htonl(0x01010101u),
	};
	socklen_t slen = sizeof(dst);
	uint32_t ip = 0x7f000001u;

	if (connect(s, (struct sockaddr *)&dst, slen) == 0 &&
	    getsockname(s, (struct sockaddr *)&dst, &slen) == 0)
		ip = ntohl(dst.sin_addr.s_addr);

	close(s);
	return ip;
}

static int serve_once(int fd, off_t size)
{
	int srv = socket(AF_INET, SOCK_STREAM, 0);
	if (srv < 0)
		return -1;

	int opt = 1;
	setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_addr.s_addr = INADDR_ANY,
		.sin_port = htons(PORT),
	};
	if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(srv, 4) < 0) {
		close(srv);
		return -1;
	}

	for (;;) {
		int cli = accept(srv, NULL, NULL);
		if (cli < 0)
			continue;

		char buf[4096];
		ssize_t n = read(cli, buf, sizeof(buf));
		int hlen = snprintf(buf, sizeof(buf),
			"HTTP/1.0 200 OK\r\nContent-Length: %lld\r\n\r\n",
			(long long)size);
		if (hlen > 0)
			write(cli, buf, (size_t)hlen);

		if (n >= 4) {
			while ((n = read(fd, buf, sizeof(buf))) > 0)
				write(cli, buf, (size_t)n);
			close(cli);
			break;
		}
		close(cli);
	}

	close(srv);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 2)
		return 1;

	int fd = open(argv[1], O_RDONLY);
	if (fd < 0)
		return 1;

	struct stat st;
	if (fstat(fd, &st) < 0) {
		close(fd);
		return 1;
	}

	uint32_t ip = lan_ipv4();
	char url[64];
	snprintf(url, sizeof(url), "http://%u.%u.%u.%u:%d/f",
		 (ip >> 24) & 0xff, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff, PORT);
	printf("%s -> %s\n", argv[1], url);

	encode_qr(url);
	print_qr();

	int rc = serve_once(fd, st.st_size);
	close(fd);
	return rc < 0 ? 1 : 0;
}

// user-sann 3: this took me weally weally alot of weseawch :(
// pwease give this a staw if this helped yous >w< thank youuu 
