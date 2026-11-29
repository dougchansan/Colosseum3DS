/* The private gameplay-harness link (platform/3ds/agent_link.c, built only
 * with -DC3_AGENT_HARNESS) on the host: a fake clock, the host's UDP sockets
 * on 127.0.0.1 and a scene loop shaped like field_scene.c (poll, then
 * agent_field: claim the frame, fill the field section when due). Every
 * datagram sent while the field claims its frames must carry the field
 * section filled on the most recent claim, at any frame rate, including
 * frames whose GPU wait polls input again (render_recovery.c), and the link
 * must keep to its rate. Each case runs in its own process (fresh link). */
#define _POSIX_C_SOURCE 200809L
#include "agent_link.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static uint64_t clock_us = 1000000u;
uint64_t c3_n3ds_time_us(void) { return clock_us; }

typedef struct {
    const char *name;
    uint64_t frame_us;   /* one field iteration */
    unsigned inner_polls; /* extra polls after agent_field (a GPU wait) */
    int claim;           /* the loop claims its frames for the field */
} Case;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int receiver(unsigned *port)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    socklen_t n = sizeof a;
    int size = 1 << 20;
    if (s < 0) return -1;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
    if (bind(s, (struct sockaddr *)&a, sizeof a) || getsockname(s, (struct sockaddr *)&a, &n)) return -1;
    (void)setsockopt(s, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    *port = ntohs(a.sin_port);
    return s;
}

/* agent_link.c reads sdmc:/3ds/Colosseum3DS/agent.cfg: on the host a path
 * relative to a scratch directory. */
static int configure(char *dir, unsigned port)
{
    char path[160];
    FILE *file;
    if (!mkdtemp(dir) || chdir(dir)) return 0;
    if (mkdir("sdmc:", 0700) || mkdir("sdmc:/3ds", 0700) || mkdir("sdmc:/3ds/Colosseum3DS", 0700)) return 0;
    snprintf(path, sizeof path, "sdmc:/3ds/Colosseum3DS/agent.cfg");
    if (!(file = fopen(path, "w"))) return 0;
    fprintf(file, "host=127.0.0.1\nport=%u\nhz=10\n", port);
    fclose(file);
    return 1;
}

static void cleanup(const char *dir)
{
    if (chdir(dir)) return;
    (void)remove("sdmc:/3ds/Colosseum3DS/agent.cfg");
    (void)rmdir("sdmc:/3ds/Colosseum3DS"); (void)rmdir("sdmc:/3ds"); (void)rmdir("sdmc:");
    if (!chdir("/")) (void)rmdir(dir);
}

typedef struct {
    unsigned packets, field_packets, failures;
    uint32_t last_claim; /* feed frame of the latest claim that filled */
} Tally;

static void drain(int s, const Case *c, Tally *t)
{
    uint8_t p[2048];
    ssize_t n;
    while ((n = recv(s, p, sizeof p, 0)) > 0) {
        uint32_t frame = rd32(p + 12);
        uint8_t mode = p[20], sections = p[21];
        ++t->packets;
        if (n > (ssize_t)C3_AGENT_PACKET_MAX || rd16(p + 6) != (uint16_t)n) {
            if (t->failures++ < 5) printf("  %s: frame %u bad length %zd\n", c->name, frame, n);
            continue;
        }
        if (!c->claim) {
            if (mode != C3_AGENT_MODE_UNKNOWN && t->failures++ < 5)
                printf("  %s: frame %u unclaimed loop reported mode %u\n", c->name, frame, mode);
            continue;
        }
        if (!t->last_claim) continue; /* before the field's first claim */
        if (mode != C3_AGENT_MODE_FIELD) {
            if (t->failures++ < 5) printf("  %s: frame %u mode %u during field control\n", c->name, frame, mode);
            continue;
        }
        if (sections < 2 || p[40] != C3_AGENT_SECTION_FIELD) {
            if (t->failures++ < 5) printf("  %s: frame %u mode field without a field section\n", c->name, frame);
            continue;
        }
        /* The field payload's message_id carries the feed frame of the fill. */
        uint32_t stamp = rd32(p + 40 + 4 + 12);
        if (stamp != t->last_claim) {
            if (t->failures++ < 5) printf("  %s: frame %u field from frame %u, latest claim %u\n", c->name, frame, stamp, t->last_claim);
            continue;
        }
        ++t->field_packets;
    }
}

/* field_scene.c agent_field, reduced: claim, then fill only when due. A
 * busy floor: 48 people and a full line of dialogue text. */
static void agent_field(Tally *t)
{
    c3_agent_link_scene(C3_AGENT_MODE_FIELD);
    if (!c3_agent_link_due()) return;
    C3AgentFeed *feed = c3_agent_link_feed();
    memset(&feed->field, 0, sizeof feed->field);
    feed->field.floor = 0x0e2; feed->field.phase = 4; feed->field.message_id = feed->frame;
    snprintf(feed->field.prefix, sizeof feed->field.prefix, "D1_under");
    feed->actor_count = C3_AGENT_MAX_ACTORS;
    for (unsigned i = 0; i < C3_AGENT_MAX_ACTORS; ++i) feed->actors[i] = (C3AgentActor){(uint16_t)i, C3_AGENT_ACTOR_VISIBLE, {1, 2, 3}, 0};
    memset(feed->text, 'x', C3_AGENT_TEXT_MAX); feed->text[C3_AGENT_TEXT_MAX] = 0;
    feed->has_field = 1;
    t->last_claim = feed->frame;
}

static int run(const Case *c)
{
    const uint64_t seconds = 20, inner_us = 2000; /* render_recovery POLL_NS */
    char dir[] = "/tmp/c3_agent_linkXXXXXX";
    unsigned port;
    int s = receiver(&port);
    Tally t = {0};
    C3N3dsInput input = {0};
    if (s < 0 || !configure(dir, port)) { printf("  %s: host socket/config setup failed\n", c->name); return 1; }
    const uint64_t start = clock_us, end = start + seconds * 1000000u;
    while (clock_us < end) {
        clock_us += c->frame_us - c->inner_polls * inner_us - 300u;
        c3_agent_link_poll(&input);
        drain(s, c, &t);
        clock_us += 300u; /* poll to agent_field */
        if (c->claim) agent_field(&t);
        for (unsigned i = 0; i < c->inner_polls; ++i) {
            clock_us += inner_us;
            c3_agent_link_poll(&input);
            drain(s, c, &t);
        }
    }
    cleanup(dir);
    close(s);
    /* Rate: at most one datagram per 100 ms; at least ~5 Hz however slow. */
    const unsigned most = (unsigned)(seconds * 10u + 1u), least = (unsigned)(seconds * 5u);
    if (t.packets > most || t.packets < least) {
        printf("  %s: %u datagrams in %llu s (want %u..%u)\n", c->name, t.packets, (unsigned long long)seconds, least, most);
        ++t.failures;
    }
    if (c->claim && t.field_packets + 2u < t.packets) ++t.failures; /* the first may precede the first claim */
    printf("%s %s: %u datagrams, %u with the latest field section, %u failures\n",
           t.failures ? "FAIL" : "ok  ", c->name, t.packets, t.field_packets, t.failures);
    return t.failures != 0;
}

int main(void)
{
    static const Case cases[] = {
        {"field 30 fps", 33333u, 0, 1},
        {"field 18.7 fps (The Under)", 53476u, 0, 1},
        {"field 16.4 fps", 60976u, 0, 1},
        {"field 12 fps", 83333u, 0, 1},
        {"field 8 fps", 125000u, 0, 1},
        {"field 30 fps, GPU wait polls", 33333u, 3, 1},
        {"field 18.7 fps, GPU wait polls", 53476u, 6, 1},
        {"no scene claims (loading)", 33333u, 0, 0},
    };
    int failed = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        fflush(stdout);
        pid_t pid = fork();
        if (pid < 0) return 2;
        if (!pid) { int result = run(cases + i); fflush(stdout); _exit(result); }
        int status = 0;
        if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status)) failed = 1;
    }
    puts(failed ? "test_agent_link: FAILED" : "test_agent_link: all cases passed");
    return failed;
}
