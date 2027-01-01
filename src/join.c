// SPDX-License-Identifier: BSD-3-Clause
#include "discovery.h"
#include "capwap.h"
#include "config.h"
#include "clients.h"
#include "txpower.h"
#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/timing.h>

struct channel {
	int fd;
	int64_t deadline;
};

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

enum { DTLS_MTU = 1200, HANDSHAKE_MS = 10000, REPLY_MS = 3000 };
enum { CLIENTS_MIN_MS = 1000 }; /* between two client reports */
enum { ECHO_DEFAULT_SECONDS = 15, RETRY_MAX_SECONDS = 32, FAILURES_BEFORE_BACKUP = 2 };

/* RFC 5415: one four-byte CAPWAP preamble per DTLS datagram. */
enum { PREAMBLE = 4 };
static int transmit(void *ctx, const unsigned char *data, size_t len)
{
	struct channel *ch = ctx;
	unsigned char packet[PACKET_MAX] = {1};
	if (len > sizeof packet - PREAMBLE)
		return MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL;
	memcpy(packet + PREAMBLE, data, len);
	return send(ch->fd, packet, len + PREAMBLE, 0) == (ssize_t)len + PREAMBLE ?
		(int)len : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int receive(void *ctx, unsigned char *data, size_t size, uint32_t timeout)
{
	struct channel *ch = ctx;
	struct pollfd fd = {.fd = ch->fd, .events = POLLIN};
	int64_t left = ch->deadline - now_ms();
	if (left <= 0)
		return MBEDTLS_ERR_SSL_TIMEOUT;
	if (timeout && timeout < left)
		left = timeout;
	if (poll(&fd, 1, (int)left) <= 0)
		return MBEDTLS_ERR_SSL_TIMEOUT;
	unsigned char packet[PACKET_MAX + 1];
	ssize_t n = recv(ch->fd, packet, sizeof packet, 0);
	if (n <= PREAMBLE || n > PACKET_MAX || (size_t)n - PREAMBLE > size ||
	    memcmp(packet, "\1\0\0\0", PREAMBLE))
		return MBEDTLS_ERR_SSL_INVALID_RECORD;
	memcpy(data, packet + PREAMBLE, n - PREAMBLE);
	return (int)n - PREAMBLE;
}

#define CHECK(call) do { if ((err = (call)) != 0) goto done; } while (0)

static volatile sig_atomic_t stopping;

static void stop(int sig)
{
	(void)sig;
	stopping = 1;
}

static void state(const char *value)
{
	fprintf(stderr, "state: %s\n", value);
	const char *helper = "/usr/sbin/jisr-led";
	if (access(helper, X_OK)) return;
	pid_t child = fork();
	if (!child) {
		execl(helper, helper, value, (char *)NULL);
		_exit(1);
	}
	int status;
	if (child < 0) return;
	while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
}

static int handshake(mbedtls_ssl_context *ssl, mbedtls_ssl_config *conf,
		     struct channel *ch, mbedtls_timing_delay_context *timer, const char *name)
{
	int err = mbedtls_ssl_setup(ssl, conf);
	if (err) return err;
	err = mbedtls_ssl_set_hostname(ssl, name);
	if (err) return err;
	mbedtls_ssl_set_mtu(ssl, DTLS_MTU);
	mbedtls_ssl_set_bio(ssl, ch, transmit, NULL, receive);
	mbedtls_ssl_set_timer_cb(ssl, timer, mbedtls_timing_set_delay, mbedtls_timing_get_delay);
	ch->deadline = now_ms() + HANDSHAKE_MS;
	return mbedtls_ssl_handshake(ssl);
}

/* Keep the Echo deadline independent of station churn. One outstanding
 * request on control at a time; reconcile again at every confirmed Echo. */
static int report_clients(mbedtls_ssl_context *control, struct channel *ch,
			  int *watch, struct clients *state, unsigned char *seq,
			  unsigned interval, const struct radio *initial)
{
	int64_t until = now_ms() + interval * 1000;
	struct radio phy[RADIOS];
	unsigned char buf[PACKET_MAX];
	int dirty = 1;
	int64_t next = 0;
	while (!stopping) {
		int64_t now = now_ms();
		if (now >= until) break;
		if (dirty && now >= next) {
			if (!initial) collect(phy);
			size_t n = clients_frame(buf, *seq + 1, state, initial ? initial : phy);
			initial = NULL;
			dirty = 0;
			next = now_ms() + CLIENTS_MIN_MS;
			if (!n) continue;
			++*seq;
			ch->deadline = now_ms() + REPLY_MS;
			if (mbedtls_ssl_write(control, buf, n) != (int)n ||
			    mbedtls_ssl_read(control, buf, sizeof buf) != MSG_ELEMENTS ||
			    !progress_response(buf, MSG_ELEMENTS, WTP_EVENT_REQUEST, *seq, NULL, NULL)) return -1;
			continue;
		}
		struct pollfd p = {.fd = dirty ? -1 : *watch, .events = POLLIN};
		int ready = poll(&p, 1, (dirty && next < until ? next : until) - now);
		if (ready < 0 && errno != EINTR) return -1;
		if (ready > 0) {
			int changed = station_changed(*watch);
			if (changed < 0) {
				close(*watch);
				*watch = -1;
			}
			dirty = changed != 0;
		}
	}
	return 0;
}

static int maintain(mbedtls_ssl_context *control, struct channel *ch,
		    mbedtls_ssl_config *conf, struct sockaddr_in ac, const char *name,
		    struct ac_name *controller, const unsigned char *id, unsigned *retry)
{
	mbedtls_ssl_context data;
	mbedtls_timing_delay_context timer = {0};
	struct channel peer = {.fd = -1};
	mbedtls_ssl_init(&data);
	unsigned char buf[PACKET_MAX], seq = id[0];
	/* Data channel keep-alive: header, length and one Session ID element. */
	unsigned char keep[14 + SESSION_ID_SIZE] = {0,16,0,8,0,0,0,0,0,22,0,SESSION_ID,0,SESSION_ID_SIZE};
	memcpy(keep + 14, id, SESSION_ID_SIZE);
	unsigned interval = ECHO_DEFAULT_SECONDS;
	int err = -1, operational = 0;
	struct transaction transaction = {0};
	const char *standard = getenv("JISR_STANDARD_POWER");
	struct power power = {.allowed = standard && !strcmp(standard, "1")};
	struct clients clients = {0};
	int watch = -1;
	/* Configuration Status, Change State, then recurring Echo. */
	for (unsigned type = CONFIG_STATUS_REQUEST; !stopping;
	     type = type == CONFIG_STATUS_REQUEST ? CHANGE_STATE_REQUEST : ECHO_REQUEST) {
		if (type == ECHO_REQUEST) {
			peer.deadline = now_ms() + REPLY_MS;
			err = mbedtls_ssl_write(&data, keep, sizeof keep);
			if (err != (int)sizeof keep) break;
			err = mbedtls_ssl_read(&data, buf, sizeof buf);
			if (err != (int)sizeof keep || memcmp(keep, buf, sizeof keep)) break;
		}
		size_t n = progress_request(buf, type, ++seq, controller);
		ch->deadline = now_ms() + REPLY_MS;
		err = mbedtls_ssl_write(control, buf, n);
		if (err != (int)n) break;
		for (unsigned count = 0;; count++) {
			err = mbedtls_ssl_read(control, buf, sizeof buf);
			if (!transaction.capabilities || type != ECHO_REQUEST ||
			    err < MSG_ELEMENTS || buf[MSG_TYPE] != CONFIG_UPDATE_REQUEST) break;
			if (count >= 1) { err = -1; goto done; }
			int reply = config_request(&transaction, buf, err, now_ms());
			if (reply) power.answered = 0;
			else reply = power_request(&power, &transaction, buf, err, now_ms());
			if (!reply) { err = -1; goto done; }
			ch->deadline = now_ms() + REPLY_MS;
			err = mbedtls_ssl_write(control, buf, reply);
			if (err != reply) goto done;
		}
		if (err <= 0 || !progress_response(buf, err, type, seq, &interval, &controller->metrics)) break;
		if (type == CONFIG_STATUS_REQUEST) {
			/* Do not advertise writes without a local transaction backend. */
			controller->config = transaction.capabilities =
				access("/usr/sbin/jisr-manage", X_OK) ? 0 : config_offer(buf, err);
			controller->clients = controller->metrics >= JSR_FULL &&
				clients_offer(buf, err, getenv("JISR_PRIVATE_CLIENTS"));
			if (controller->clients) watch = station_watch();
		}
		if (type == CHANGE_STATE_REQUEST) {
			ac.sin_port = htons(DATA_PORT);
			peer.fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
			if (peer.fd < 0 || connect(peer.fd, (void *)&ac, sizeof ac)) break;
			CHECK(handshake(&data, conf, &peer, &timer, name));
		} else if (type == ECHO_REQUEST) {
			if (!operational) {
				state("adopted");
				*retry = 1;
				operational = 1;
			}
			fprintf(stderr, "keepalive confirmed\n");
			if (getenv("JISR_STATUS")) {
				FILE *status = fopen("/var/run/jisr.status.new", "w");
				if (status) {
					fprintf(status, "%ld %lld %u %s\n", (long)getpid(),
					        (long long)(now_ms()/1000), interval, inet_ntoa(ac.sin_addr));
					if (!fclose(status))
						rename("/var/run/jisr.status.new", "/var/run/jisr.status");
				}
			}
			if (controller->clients) {
				if (report_clients(control, ch, &watch, &clients, &seq, interval,
						   controller->sampler.last.phy)) break;
			} else if (!stopping) sleep(interval);
		}
	}
done:
	if (watch >= 0) close(watch);
	if (operational) mbedtls_ssl_close_notify(&data);
	mbedtls_ssl_free(&data);
	if (peer.fd >= 0) close(peer.fd);
	return stopping ? 0 : (err < 0 ? err : -1);
}

static int attempt(const char *ip, const char *name, const char *serial,
		   const char *trust, const char *cert, const char *key, unsigned *retry)
{
	struct sockaddr_in ac = {.sin_family = AF_INET, .sin_port = htons(CONTROL_PORT)}, local;
	socklen_t len = sizeof local;
	if (!*name || !*serial || strlen(serial) > SERIAL_MAX ||
	    inet_pton(AF_INET, ip, &ac.sin_addr) != 1 || !ac.sin_addr.s_addr ||
	    ntohl(ac.sin_addr.s_addr) >= INADDR_UNSPEC_GROUP)
		return 2;
	struct channel ch = {.fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)};
	if (ch.fd < 0 || connect(ch.fd, (void *)&ac, sizeof ac) ||
	    getsockname(ch.fd, (void *)&local, &len)) {
		perror("Join socket");
		if (ch.fd >= 0) close(ch.fd);
		return 1;
	}
	mbedtls_entropy_context entropy;
	mbedtls_ctr_drbg_context rng;
	mbedtls_x509_crt ca, client;
	mbedtls_pk_context pk;
	mbedtls_ssl_config conf;
	mbedtls_ssl_context ssl;
	mbedtls_timing_delay_context timer = {0};
	mbedtls_entropy_init(&entropy);
	mbedtls_ctr_drbg_init(&rng);
	mbedtls_x509_crt_init(&ca);
	mbedtls_x509_crt_init(&client);
	mbedtls_pk_init(&pk);
	mbedtls_ssl_config_init(&conf);
	mbedtls_ssl_init(&ssl);
	int err, rc = 1;
	CHECK(mbedtls_ctr_drbg_seed(&rng, mbedtls_entropy_func, &entropy, NULL, 0));
	CHECK(mbedtls_x509_crt_parse_file(&ca, trust));
	CHECK(mbedtls_x509_crt_parse_file(&client, cert));
	CHECK(mbedtls_pk_parse_keyfile(&pk, key, NULL, mbedtls_ctr_drbg_random, &rng));
	CHECK(mbedtls_pk_check_pair(&client.pk, &pk, mbedtls_ctr_drbg_random, &rng));
	CHECK(mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
		MBEDTLS_SSL_TRANSPORT_DATAGRAM, MBEDTLS_SSL_PRESET_DEFAULT));
	mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
	mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
	mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &rng);
	mbedtls_ssl_conf_read_timeout(&conf, REPLY_MS);
	CHECK(mbedtls_ssl_conf_own_cert(&conf, &client, &pk));
	CHECK(handshake(&ssl, &conf, &ch, &timer, name));
	unsigned char id[SESSION_ID_SIZE], buf[PACKET_MAX];
	CHECK(mbedtls_ctr_drbg_random(&rng, id, sizeof id));
	size_t n = join_request(buf, serial, id, &local.sin_addr);
	err = mbedtls_ssl_write(&ssl, buf, n);
	if (err != (int)n) goto done;
	err = mbedtls_ssl_read(&ssl, buf, sizeof buf);
	struct ac_name controller = {0};
	if (err > 0 && response(buf, err, id[0], &controller)) {
		err = retry ? maintain(&ssl, &ch, &conf, ac, name, &controller, id, retry) : 0;
		rc = err != 0;
	}
	mbedtls_ssl_close_notify(&ssl);
done:
	if (rc) fprintf(stderr, "DTLS/Join failed (status %d)\n", err);
	mbedtls_ssl_free(&ssl);
	mbedtls_ssl_config_free(&conf);
	mbedtls_pk_free(&pk);
	mbedtls_x509_crt_free(&client);
	mbedtls_x509_crt_free(&ca);
	mbedtls_ctr_drbg_free(&rng);
	mbedtls_entropy_free(&entropy);
	close(ch.fd);
	return rc;
}

int join_ac(const char *ip, const char *name, const char *serial,
	    const char *trust, const char *cert, const char *key, int run)
{
	if (!run) return attempt(ip, name, serial, trust, cert, key, NULL);
	const char *backup = getenv("JISR_BACKUP");
	const char *endpoint = ip;
	if (backup && !*backup) backup = NULL;
	struct in_addr addr;
	if (backup && (inet_pton(AF_INET, backup, &addr) != 1 || !addr.s_addr ||
	               ntohl(addr.s_addr) >= INADDR_UNSPEC_GROUP || !strcmp(ip, backup))) {
		fprintf(stderr, "Ignoring invalid backup controller\n");
		backup = NULL;
	}
	unsigned failures = 0;
	signal(SIGINT, stop);
	signal(SIGTERM, stop);
	unsigned retry = 1;
	int rc = 0;
	while (!stopping) {
		state("authenticating");
		rc = attempt(endpoint, name, serial, trust, cert, key, &retry);
		if (getenv("JISR_STATUS")) unlink("/var/run/jisr.status");
		if (rc == 2 || stopping) break;
		state("lost");
		if (backup && ++failures >= FAILURES_BEFORE_BACKUP) {
			endpoint = endpoint == ip ? backup : ip;
			fprintf(stderr, "Switching controller to %s\n", endpoint);
			failures = 0;
		}
		if (!stopping) sleep(retry);
		if (retry < RETRY_MAX_SECONDS) retry *= 2;
	}
	state("unmanaged");
	return stopping ? 0 : rc;
}
