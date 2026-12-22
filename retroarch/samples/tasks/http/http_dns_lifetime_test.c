/* Exercise eviction during the production connect path, without network I/O. */
#include <assert.h>
#include "../../../libretro-common/net/net_http.c"

static retro_time_t now;
static unsigned freed_addresses, connect_calls;
static bool connect_success, init_success, handshake_success;
static struct addrinfo address;

retro_time_t cpu_features_get_time_usec(void) { return now; }
void freeaddrinfo_retro(struct addrinfo *addr)
{
   assert(addr == &address);
   freed_addresses++;
}
int socket_close(int fd) { (void)fd; return 0; }
int socket_next(void **addr) { *addr = NULL; return -1; }

/* No nested-connect case any more: it modelled a second transfer, on
 * another thread, running the expiry sweep while this connect held the
 * address, which a per-entry user count pinned.  Transfers are driven
 * from one thread now, so that interleaving cannot happen and the pin
 * is gone; what is left to check is that a connect, successful or not,
 * leaves the entry to expire normally afterwards. */
static bool attempt(void *addr)
{
   assert(addr == &address);
   connect_calls++;
   return connect_success;
}
int socket_connect_begin(int fd, void *addr)
{
   (void)fd;
   return attempt(addr) ? SOCKET_CONNECT_READY : SOCKET_CONNECT_ERROR;
}
int socket_connect_step(int fd, void *addr)
{
   (void)fd; (void)addr;
   assert(!"nothing is left pending here");
   return SOCKET_CONNECT_ERROR;
}
#ifdef HAVE_SSL
void *ssl_socket_init(int fd, const char *domain)
{
   (void)fd; (void)domain;
   return init_success ? &address : NULL;
}
static bool handshake_silent;
int ssl_socket_handshake_step(void *state, bool *read, bool *write)
{
   (void)state;
   *read  = handshake_silent;
   *write = false;
   if (handshake_silent)
      return 0;
   return handshake_success ? 1 : -1;
}
int ssl_socket_last_error(void *state) { (void)state; return -1; }
void ssl_socket_close(void *state) { (void)state; }
void ssl_socket_free(void *state) { (void)state; }
#endif

/* With @tls, what fails without @success is the handshake, or, without
 * @initialize, setting the TLS layer up. */
static void run_case(bool tls, bool success, bool initialize)
{
   struct http_t state;
   memset(&state, 0, sizeof(state));
   now = 1;
   freed_addresses = connect_calls = 0;
   connect_success = success || tls;
   handshake_success = success;
   init_success = initialize;
   state.request.domain = "example.invalid";
   state.request.port = 80;
   state.ssl = tls;
   assert(net_http_dns_cache_add(state.request.domain, 80, &address));
   state.conn = net_http_conn_alloc(state.request.domain, 80, 7, tls, false);
   assert(state.conn);
   assert(net_http_connect(&state) == success);
#ifdef HAVE_SSL
   assert(connect_calls == 1);
#else
   assert(connect_calls == (tls ? 0 : 1));
#endif
   if (state.conn)
      net_http_conn_pool_remove(state.conn);
   now += dns_cache_timeout + 1;
   net_http_dns_cache_remove_expired();
   assert(!dns_cache && freed_addresses == 1);
}

#ifdef HAVE_SSL
static void test_missing_connection(void)
{
   struct http_t state;
   memset(&state, 0, sizeof(state));
   now = 1;
   freed_addresses = 0;
   state.request.domain = "example.invalid";
   state.request.port = 80;
   state.ssl = true;
   assert(net_http_dns_cache_add(state.request.domain, 80, &address));
   assert(!net_http_connect(&state));
   now += dns_cache_timeout + 1;
   net_http_dns_cache_remove_expired();
   assert(!dns_cache && freed_addresses == 1);
}
#endif

#ifdef HAVE_SSL
/* A server that accepts and then says nothing: no call waits for it, and
 * the handshake as a whole has a limit. */
static void test_silent_handshake(void)
{
   struct http_t state;
   memset(&state, 0, sizeof(state));
   now = 1;
   freed_addresses = connect_calls = 0;
   connect_success = init_success = handshake_silent = true;
   state.request.domain = "example.invalid";
   state.request.port = 443;
   state.ssl = true;
   assert(net_http_dns_cache_add(state.request.domain, 443, &address));
   state.conn = net_http_conn_alloc(state.request.domain, 443, 7, true, false);
   assert(state.conn);
   assert(net_http_connect(&state) && !state.conn->connected);
   assert(state.conn->wait_read && !state.conn->wait_write);
   now += (retro_time_t)SSL_SOCKET_IO_TIMEOUT_MS * 1000;
   assert(net_http_connect(&state) && !state.conn->connected);
   now++;
   assert(!net_http_connect(&state) && state.err && !state.conn && !conn_pool);
   assert(connect_calls == 1);
   assert(!strcmp(state.fail_stage, "ssl_connect_timeout"));
   assert(state.fail_code == net_http_timeout_error());
   handshake_silent = false;
   now += dns_cache_timeout + 1;
   net_http_dns_cache_remove_expired();
   assert(!dns_cache && freed_addresses == 1);
}
#endif

/* A decoder may seek while the task thread has idle connections. Its
 * connection and resolved address never enter or retire the task caches. */
static void test_isolated_connection(void)
{
   struct http_t state = {0};
   struct conn_pool_entry *pooled = net_http_conn_alloc("task.example", 80, 8, false, false);
   assert(pooled);
   state.isolated = true;
   state.private_addr = &address;
   state.conn = net_http_conn_alloc("movie.example", 80, 7, false, true);
   connect_success = true;
   assert(state.conn && net_http_connect(&state));
   net_http_conn_pool_release(state.conn);
   assert(!dns_cache && conn_pool == pooled && !pooled->next);
   net_http_conn_pool_remove(pooled);
}

int main(void)
{
   test_isolated_connection();
   run_case(false, true, true);
   run_case(false, false, true);
#ifdef HAVE_SSL
   run_case(true, true, true);
   run_case(true, false, true);
   run_case(true, false, false);
   test_missing_connection();
   test_silent_handshake();
#else
   /* Unsupported TLS must also release the cache entry. */
   run_case(true, false, false);
#endif
   puts("HTTP DNS connect lifetime tests passed");
   return 0;
}
