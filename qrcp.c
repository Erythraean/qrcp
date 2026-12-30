#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define PORT 8080
#define N 25 /* QR Version 2: 25x25 */

static uint8_t qr[N][N], res[N][N];

static void set_mod(int r, int c, int v) {
    if (r >= 0 && r < N && c >= 0 && c < N) {
        qr[r][c] = v;
        res[r][c] = 1;
    }
}

static void finder(int r, int c) {
    for (int i = -1; i <= 7; i++) {
        for (int j = -1; j <= 7; j++) {
            int v = (i >= 0 && i <= 6 && j >= 0 && j <= 6 &&
                    (i == 0 || i == 6 || j == 0 || j == 6 ||
                    (i >= 2 && i <= 4 && j >= 2 && j <= 4)));
            set_mod(r + i, c + j, v);
        }
    }
}

static void align(int r, int c) {
    for (int i = -2; i <= 2; i++) {
        for (int j = -2; j <= 2; j++) {
            set_mod(r + i, c + j, (abs(i) == 2 || abs(j) == 2 || (i == 0 && j == 0)));
        }
    }
}

static uint8_t gf_mul(uint8_t a, uint8_t b) {
    uint8_t p = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) p ^= a;
        int hi = a & 0x80;
        a <<= 1;
        if (hi) a ^= 0x1d;
        b >>= 1;
    }
    return p;
}

static void encode_qr(const char *str) {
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
        if (i != 6) {
            res[8][i] = res[i][8] = 1;
        }
        if (i < 8) {
            res[8][N - 1 - i] = res[N - 1 - i][8] = 1;
        }
    }

    uint8_t cw[44] = {0};
    int len = strlen(str), bit = 0;
    if (len > 32) len = 32;

    #define PUT(val, n) do { \
        for (int k = (n) - 1; k >= 0; k--) { \
            if (((val) >> k) & 1) cw[bit >> 3] |= (1 << (7 - (bit & 7))); \
            bit++; \
        } \
    } while (0)

    PUT(4, 4);
    PUT(len, 8);
    for (int i = 0; i < len; i++) PUT((uint8_t)str[i], 8);
    PUT(0, 4);
    while (bit & 7) bit++;
    for (int i = 0; (bit >> 3) < 34; i++) PUT((i & 1) ? 0x11 : 0xEC, 8);
    #undef PUT

    const uint8_t gen[10] = {216, 194, 159, 111, 199, 94, 95, 113, 157, 193};
    for (int i = 0; i < 34; i++) {
        uint8_t f = cw[i] ^ cw[34];
        memmove(&cw[34], &cw[35], 9);
        cw[43] = 0;
        for (int j = 0; j < 10; j++) {
            cw[34 + j] ^= gf_mul(gen[j], f);
        }
    }

    int idx = 0, dir = -1;
    for (int col = N - 1; col > 0; col -= 2) {
        if (col == 6) col--;
        for (int step = 0; step < N; step++) {
            int r = (dir == -1) ? (N - 1 - step) : step;
            for (int dc = 0; dc < 2; dc++) {
                int c = col - dc;
                if (!res[r][c]) {
                    int b = (idx < 352) ? ((cw[idx >> 3] >> (7 - (idx & 7))) & 1) : 0;
                    qr[r][c] = b ^ (((r + c) & 1) == 0);
                    idx++;
                }
            }
        }
        dir = -dir;
    }

    uint16_t fmt = 0x77c4;
    int fc1[15] = {0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8};
    int fr1[15] = {8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0};
    for (int i = 0; i < 15; i++) {
        int b = (fmt >> (14 - i)) & 1;
        qr[fr1[i]][fc1[i]] = b;
        qr[(i < 8) ? (N - 1 - i) : 8][(i < 8) ? 8 : (N - 15 + i)] = b;
    }
}

static void print_qr(void) {
    printf("\n");
    for (int r = -2; r < N + 2; r += 2) {
        printf("  \x1b[47;30m"); /* white background anda black foreground */
        for (int c = -2; c < N + 2; c++) {
            int top = (r >= 0 && r < N && c >= 0 && c < N) ? qr[r][c] : 0;
            int bot = (r + 1 >= 0 && r + 1 < N && c >= 0 && c < N) ? qr[r + 1][c] : 0;
            if (top && bot) printf("\xE2\x96\x88");      /* █ */
            else if (top)   printf("\xE2\x96\x80");      /* ▀ */
            else if (bot)   printf("\xE2\x96\x84");      /* ▄ */
            else            printf(" ");
        }
        printf("\x1b[0m\n");
    }
    printf("\n");
}

static void get_local_ip(char *buf, size_t len) {
    struct ifaddrs *ifaddr, *ifa;
    if (getifaddrs(&ifaddr) == -1) return;
    for (ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        if (strcmp(ifa->ifa_name, "lo") == 0) continue;
        struct sockaddr_in *sa = (struct sockaddr_in *)ifa->ifa_addr;
        inet_ntop(AF_INET, &sa->sin_addr, buf, len);
        break;
    }
    freeifaddrs(ifaddr);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <file>\n", argv[0]);
        return 1;
    }

    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        perror("open");
        return 1;
    }
    struct stat st;
    fstat(fd, &st);

    const char *base = strrchr(argv[1], '/');
    base = base ? base + 1 : argv[1];

    char ip[INET_ADDRSTRLEN] = "127.0.0.1";
    get_local_ip(ip, sizeof(ip));

    char url[64];
    snprintf(url, sizeof(url), "http://%s:%d/f", ip, PORT);
    printf("Serving %s -> %s\n", base, url);

    encode_qr(url);
    print_qr();

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(PORT)
    };
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    listen(srv, 4);

    while (1) {
        int client = accept(srv, NULL, NULL);
        if (client < 0) continue;

        char req[1024] = {0};
        read(client, req, sizeof(req) - 1);

        char hdr[512];
        int hlen = snprintf(hdr, sizeof(hdr),
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: application/octet-stream\r\n"
            "Content-Disposition: attachment; filename=\"%s\"\r\n"
            "Content-Length: %lld\r\n"
            "Connection: close\r\n\r\n",
            base, (long long)st.st_size);

        write(client, hdr, hlen);
        if (strncmp(req, "GET ", 4) == 0) {
            off_t offset = 0;
            sendfile(client, fd, &offset, st.st_size);
            close(client);
            break;
        }
        close(client);
    }

    close(srv);
    close(fd);
    return 0;
}

// user-sann 3: this took me weally weally alot of weseawch :(
// pwease give this a staw if this helped yous >w< thank youuu 
