/* net.c - the way to the phone without a cable: TCP over a Wi-Fi network that both are in.
 *
 * Android Auto on the phone can wait for a head unit: "Start head unit server" in its developer menu, port 5277. The protocol is the
 * same as on the cable, and the head unit speaks first there too. The car joins the phone's hotspot, so the phone is the network's
 * gateway; a connectivity module between the two hides the phone, and then the unit finds it two hops out. For any other network the
 * phone's address can be given in settings.txt (phone_address).
 *
 * The start that a phone does by itself needs a service of its own in the car's Bluetooth. This unit registers its Bluetooth services
 * in one go for the whole car, so that is left alone. */
#include "unit.h"

#define PORT 5277
#define FIONBIO 0x8004667Eu
#define NONE 0xFFFFFFFFu
typedef struct { u32 count, s[64]; } set;
typedef struct { WORD family, port; u32 ip; u32 zero[2]; } address;
typedef struct { u8 ttl, tos, flags, len; u8 *opts; } ip_opt;    /* IP_OPTION_INFORMATION for IcmpSendEcho; only the ttl is set */
static struct {
  int tried, ok;
  int (*startup)(WORD, void *), (*error)(void);
  u32 (*socket)(int, int, int);
  int (*connect)(u32, const void *, int), (*send)(u32, const void *, int, int), (*recv)(u32, void *, int, int), (*close)(u32);
  int (*select)(int, set *, set *, set *, const long *), (*ioctl)(u32, long, u32 *), (*option)(u32, int, int, const void *, int), (*get_option)(u32, int, int, void *, int *);
  DWORD (*adapters)(void *, DWORD *);
  HANDLE (*icmp_open)(void);
  DWORD (*icmp_echo)(HANDLE, u32, void *, WORD, void *, void *, DWORD, DWORD);
  int (*icmp_close)(HANDLE);
} n;
static volatile u32 sock = NONE;
static u32 disc_ip;                                    /* the phone found two hops out */

static void load(void)
{
  static u8 data[1024];
  if (n.tried) return;
  n.tried = 1;
  HANDLE w = dll_load("ws2.dll"), i = dll_load("iphlpapi.dll");
  n.startup = dll_function(w, "WSAStartup"); n.error = dll_function(w, "WSAGetLastError"); n.socket = dll_function(w, "socket"); n.connect = dll_function(w, "connect");
  n.send = dll_function(w, "send"); n.recv = dll_function(w, "recv"); n.close = dll_function(w, "closesocket"); n.select = dll_function(w, "select");
  n.ioctl = dll_function(w, "ioctlsocket"); n.option = dll_function(w, "setsockopt"); n.get_option = dll_function(w, "getsockopt");
  n.adapters = dll_function(i, "GetAdaptersInfo");
  n.icmp_open = dll_function(i, "IcmpCreateFile"); n.icmp_echo = dll_function(i, "IcmpSendEcho"); n.icmp_close = dll_function(i, "IcmpCloseHandle");
  if (!n.startup || !n.error || !n.socket || !n.connect || !n.send || !n.recv || !n.close || !n.select || !n.ioctl || !n.option || !n.get_option) return;
  int e = n.startup(0x0202, data);
  LOG("[net] the network is ready: %d (0 is good)", e);
  n.ok = !e;
}

static int parse(const char *t, u32 *ip)               /* "1.2.3.4", in the order of the network */
{
  u32 out = 0;
  for (int i = 0; i < 4; i++) {
    u32 v = 0; int d = 0;
    for (; *t >= '0' && *t <= '9'; t++, d++) v = v * 10 + (u32)(*t - '0');
    if (!d || d > 3 || v > 255 || *t != (i < 3 ? '.' : 0)) return 0;
    if (i < 3) t++;
    out |= v << 8 * i;
  }
  *ip = out;
  return out != 0;
}

/* the gateways of the networks the unit is in; what they are goes to the log whenever it changes */
static int gateways(u32 *ip, int most)
{
  static u8 b[16384];
  static u32 seen;
  DWORD size = sizeof b;
  int count = 0;
  u32 sum = 1;
  if (!n.adapters || n.adapters(b, &size)) return 0;
  for (int pass = 0; pass < 2; pass++) {
    int left = 24;
    for (const u8 *a = b; a && left--; a = *(u8 *const *)(const void *)a) {     /* IP_ADAPTER_INFO */
      const char *own = (const char *)a + 0x1B0, *gate = (const char *)a + 0x1D8;
      u32 g = 0, o = 0;
      parse(own, &o); parse(gate, &g);
      if (!pass) { sum = sum * 31 + o * 7 + g; if (g && o && count < most) ip[count++] = g; }
      else LOG("[net]   kind %u, address %s, gateway %s", *(const u32 *)(const void *)(a + 0x1A0), o ? "yes" : "none", g ? "yes" : "none");     /* no addresses and no names in the log */
    }
    if (sum == seen) break;
    seen = sum;
    if (!pass) LOG("[net] the unit's networks:");
  }
  return count;
}

static const char *meaning(int e)
{
  return e == 10061 ? "refused: the phone is there, but its head unit server is not started" : e == 10060 || e == -2 ? "no answer" : e == 10013 ? "this unit's firewall does not permit it"
       : e == 10050 || e == 10051 || e == 10065 ? "no way there" : "failed";
}

static int ready_to(u32 s, int write, u32 ms)          /* 1 ready, 0 not yet, -1 error */
{
  set a = { 1, { s } }, bad = { 1, { s } };
  long t[2] = { (long)(ms / 1000), (long)(ms % 1000 * 1000) };
  int r = n.select(0, write ? 0 : &a, write ? &a : 0, &bad, t);
  return r < 0 || (r && !a.count) ? -1 : r > 0;
}

static u32 try_to(u32 ip, u32 ms, int *why)
{
  address a = { 2, (WORD)(PORT >> 8 | (PORT & 255) << 8), ip, { 0, 0 } };
  u32 on = 1;
  u32 s = n.socket(2, 1, 6);
  *why = 0;
  if (s == NONE) { *why = n.error(); return NONE; }
  n.ioctl(s, (long)FIONBIO, &on);
  if (n.connect(s, &a, 16)) {
    *why = n.error();
    if (*why == 10035) {                               /* under way */
      int r = ready_to(s, 1, ms), e = 0, len = 4;
      *why = r > 0 ? 0 : -2;
      if (r) { if (!n.get_option(s, 0xFFFF, 0x1007, &e, &len) && e) *why = e; else if (r < 0) *why = -3; }
    }
  }
  if (*why) { n.close(s); return NONE; }
  int one = 1, room = 256 * 1024;
  n.option(s, 6, 1, &one, 4);                          /* TCP_NODELAY: a touch must not wait for more */
  n.option(s, 0xFFFF, 0x1002, &room, 4);               /* SO_RCVBUF */
  return s;                                            /* it stays non-blocking */
}

/* The unit's firewall stops an app's connections with 10013. The rule of firewall.c should do for one inside the Wi-Fi network.
 * If it does not, the address is registered with the unit's framework as well: first in the form that is known to work, then with
 * our own port. Not before it is needed: the framework may connect by itself, and the phone's server takes one visitor at a time. */
static u32 open_to(u32 ip, u32 ms, int *why)
{
  static int way;                                      /* what has worked: 0 the rule alone, 1 and 2 registered */
  static u32 way_ip;
  const u8 *p = (const u8 *)&ip;
  char host[40];
  firewall_permit(PORT);
  if (way_ip != ip) way = 0;
  u32 s = try_to(ip, ms, why);
  for (int i = 1; s == NONE && *why == 10013 && i <= 2; i++) {
    if (way) i = way;                                  /* it was given back meanwhile: the same once more */
    fmt(host, sizeof host, i == 1 ? "%d.%d.%d.%d" : "%d.%d.%d.%d:5277", p[0], p[1], p[2], p[3]);
    LOG("[net] the unit's firewall refuses: registering the phone's address, way %d", i);
    if (permit_ask(host)) s = try_to(ip, ms, why);
    if (s != NONE || *why != 10013) { way = i; way_ip = ip; LOG("[net] way %d has opened it", i); }
    else if (way) { way = 0; break; }
  }
  return s;
}

static int is_internal(u32 ip) { return (ip & 0xFFFF) == 0x12C6; }   /* 198.18.x.x in the network's order: the module's own bus */
static int is_private(u32 ip) { u32 a = ip & 255, b = ip >> 8 & 255; return a == 10 || (a == 192 && b == 168) || (a == 172 && (b & 0xF0) == 16); }      /* a hotspot's; not a router of the car's own mobile network */

/* When a connectivity module hides the phone, the unit's one gateway is the module and the phone's address is not to be seen. But the
 * phone is the unit's second hop to the internet: an echo whose time-to-live is two is dropped at the phone, which names itself in the
 * answer that comes back. One echo out, no address in the log. Returns the phone's address (in the network's order, ready for a
 * socket) when a hop past the module answers, or 0. */
static u32 discover_phone(void)
{
  static u8 request[32] __attribute__((aligned(8)));
  static u32 answer[128] __attribute__((aligned(8)));  /* ICMP_ECHO_REPLY: the hop that dropped the echo, then why */
  ip_opt opt = { 2, 0, 0, 0, 0 };                      /* time-to-live 2 */
  HANDLE h;
  u32 found = 0;
  if (!n.icmp_open || !n.icmp_echo || !n.icmp_close) return 0;
  h = n.icmp_open();
  if (!h || h == (HANDLE)NONE) return 0;
  if (n.icmp_echo(h, 0x08080808u, request, sizeof request, &opt, answer, sizeof answer, 1000) >= 1 && answer[1] == 11013 && is_private(answer[0])) found = answer[0];
  n.icmp_close(h);
  return found;
}

static int add_ip(u32 *ip, int count, int room, u32 c) /* append c if there is room and it is not there yet; the new count */
{
  if (!c || count >= room) return count;
  for (int i = 0; i < count; i++) if (ip[i] == c) return count;
  ip[count++] = c;
  return count;
}

/* A phone that makes its own hotspot answers at the network's gateway, which GetAdaptersInfo gives when the unit is on that network
 * itself. When a connectivity module sits between the two (seen in a car: the unit's one gateway is the module at 198.18.32.1, and the
 * phone's hotspot is on the far side of it), the phone is found two hops out (discover_phone above); failing that, its usual gateway
 * address is worth trying on its own. Android's hotspot hands out 192.168.43.1 and steps the third number up when that network is
 * taken; other phones want phone_address in the settings.
 * An address that does not answer takes 2.5 s, and a cable that is plugged in is not seen for as long. So of the guesses only one is
 * tried in a round, and for 1 s. The echo is sent anew in every round while it is answered, as the phone may have changed since, and every 15 s while it is not. */
static const char *const known_phone[] = { "192.168.43.1", "192.168.44.1", "192.168.45.1" };
enum { TRACE_MS = 15000, WAIT = 2500, WAIT_GUESS = 1000 };

/* looks for a phone that waits; 1: connected. Otherwise `text` says how it stands, "" with no network at all */
int net_find(char *text, int cap)
{
  u32 ip[12], gate[6], guess[10];
  int count = 0, sure, guesses = 0, internal = 0, gw, e, room = (int)(sizeof ip / sizeof *ip) - 1;
  static u32 told_ip[8], traced_at; static int told_e[8], told_at, turn, traced;
  text[0] = 0;
  load();
  if (!n.ok) return 0;
  if (g_set.phone_address[0]) {
    u32 a;
    if (parse(g_set.phone_address, &a)) count = add_ip(ip, count, room, a);
    else { fmt(text, cap, "phone_address in the settings is not an address."); return 0; }
  }
  gw = gateways(gate, (int)(sizeof gate / sizeof *gate));
  for (int i = 0; i < gw; i++) if (is_internal(gate[i])) internal = 1;
  if (internal && !count) {                            /* a module hides the phone: find it two hops out, and try it first */
    if (!traced || disc_ip || GetTickCount() - traced_at >= TRACE_MS) {
      u32 was = disc_ip;
      disc_ip = discover_phone();
      traced = 1; traced_at = GetTickCount();
      if (disc_ip && disc_ip != was) LOG("[net] the phone sits past the module; found it two hops out");
    }
    count = add_ip(ip, count, room, disc_ip);
    for (int k = 0; k < (int)(sizeof known_phone / sizeof *known_phone); k++) { u32 c; if (parse(known_phone[k], &c)) guesses = add_ip(guess, guesses, 10, c); }
  }
  for (int i = 0; i < gw; i++) if (!is_internal(gate[i])) count = add_ip(ip, count, room, gate[i]); else guesses = add_ip(guess, guesses, 10, gate[i]);     /* a phone that is the gateway; or the module */
  sure = count;
  if (guesses) count = add_ip(ip, count, room + 1, guess[turn++ % guesses]);
  for (int i = 0; i < count; i++) {
    u32 s = open_to(ip[i], i < sure ? WAIT : WAIT_GUESS, &e);
    if (s != NONE) {
      LOG("[net] connected to the phone's head unit server");
      sock = s; turn = 0; memset(told_ip, 0, sizeof told_ip);
      return 1;
    }
    int k = 0;
    while (k < 8 && told_ip[k] != ip[i]) k++;
    if (k == 8) { k = told_at++ % 8; told_ip[k] = ip[i]; told_e[k] = 0; }
    if (told_e[k] != e) { told_e[k] = e; LOG("[net] network %d, port %d: %s, error %d", i + 1, PORT, meaning(e), e); }
    if (!text[0] || e == 10061) {
      if (e == 10061) fmt(text, cap, "The phone is on the Wi-Fi. On it, open Android Auto's settings, menu: Start head unit server.");
      else fmt(text, cap, "Wi-Fi: %s (error %d).", meaning(e), e);
    }
  }
  return 0;
}

int net_open(void) { return sock != NONE; }
int net_read(u8 *p, int cap, u32 ms)                   /* bytes, 0 nothing yet, -1 it is over */
{
  int r = ready_to(sock, 0, ms), e;
  if (!r) return 0;
  int k = r < 0 ? -1 : n.recv(sock, p, cap, 0);
  if (k > 0) return k;
  e = k ? n.error() : 0;
  if (e == 10035) return 0;
  LOG("[net] the connection has ended: %s, error %d", k ? "broken" : "closed by the phone", e);
  return -1;
}
int net_write(const u8 *p, int len)                    /* bytes taken, -1 it is over */
{
  int r = ready_to(sock, 1, 500);
  if (r <= 0) return r;
  int k = n.send(sock, p, len, 0);
  if (k >= 0) return k;
  int e = n.error();
  if (e == 10035) return 0;
  LOG("[net] sending failed, error %d", e);
  return -1;
}
void net_close(void) { u32 s = sock; sock = NONE; if (s != NONE) n.close(s); }
