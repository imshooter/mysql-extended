#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#else
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#endif

#include <mysql.h>

#include "mysql.hpp"

namespace mysqlcomponent {

namespace {

constexpr int IdleSeconds = 60;
constexpr int ProbeSeconds = 10;
constexpr int Probes = 3;

}

bool quiet(MYSQL* mysql) {
	pollfd waiting = {};
	waiting.fd = mysql_get_socket(mysql);
	waiting.events = POLLIN;
#ifdef _WIN32
	return WSAPoll(&waiting, 1, 0) <= 0;
#else
	return poll(&waiting, 1, 0) <= 0;
#endif
}

void keepAlive(MYSQL* mysql) {
	my_socket handle = mysql_get_socket(mysql);
#ifdef _WIN32
	tcp_keepalive values = { 1, IdleSeconds * 1000, ProbeSeconds * 1000 };
	DWORD ignored = 0;
	WSAIoctl(handle, SIO_KEEPALIVE_VALS, &values, sizeof values, nullptr, 0, &ignored, nullptr, nullptr);
#else
	auto set = [handle](int level, int option, int value) {
		setsockopt(handle, level, option, &value, sizeof value);
	};
	set(SOL_SOCKET, SO_KEEPALIVE, 1);
	set(IPPROTO_TCP, TCP_KEEPIDLE, IdleSeconds);
	set(IPPROTO_TCP, TCP_KEEPINTVL, ProbeSeconds);
	set(IPPROTO_TCP, TCP_KEEPCNT, Probes);
	set(IPPROTO_TCP, TCP_USER_TIMEOUT, (IdleSeconds + ProbeSeconds * Probes) * 1000);
#endif
}

}
