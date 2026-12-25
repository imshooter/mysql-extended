#include "mysql.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace mysqlcomponent {

namespace {

constexpr int MostDecimals = 30;
constexpr int WidestText = 4096;

void appendInteger(std::string& output, long long value) {
	char buffer[24];
	auto written = std::to_chars(buffer, buffer + sizeof buffer, value);
	output.append(buffer, written.ptr);
}

void appendHex(std::string& output, ucell value) {
	char buffer[16];
	auto written = std::to_chars(buffer, buffer + sizeof buffer, value, 16);
	output.append(buffer, written.ptr);
}

void appendFloat(std::string& output, float value, int precision) {
	if (!std::isfinite(value)) {
		output.append("NULL");
		return;
	}
	char buffer[80];
	auto written = precision < 0
		? std::to_chars(buffer, buffer + sizeof buffer, value)
		: std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed, std::min(precision, MostDecimals));
	output.append(buffer, written.ptr);
}

std::string lower(std::string_view text) {
	std::string result(text);
	std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return result;
}

std::string_view trim(std::string_view text) {
	while (!text.empty() && std::isspace((unsigned char)text.front())) {
		text.remove_prefix(1);
	}
	while (!text.empty() && std::isspace((unsigned char)text.back())) {
		text.remove_suffix(1);
	}
	return text;
}

bool truth(std::string_view value) {
	std::string text = lower(value);
	return text == "1" || text == "true" || text == "yes" || text == "on";
}

bool number(std::string_view value, double& result) {
	std::string text(value);
	char* end = nullptr;
	result = std::strtod(text.c_str(), &end);
	return end != text.c_str() && *end == '\0';
}

}

bool setSetting(Settings& settings, std::string_view name, std::string_view value, std::string& error) {
	std::string key = lower(trim(name));
	value = trim(value);
	double amount = 0.0;
	if (key == "hostname" || key == "host") {
		settings.host = std::string(value);
	} else if (key == "username" || key == "user") {
		settings.user = std::string(value);
	} else if (key == "password") {
		settings.password = std::string(value);
	} else if (key == "database") {
		settings.database = std::string(value);
	} else if (key == "server_port" || key == "port") {
		if (!number(value, amount) || amount < 1.0 || amount > 65535.0) {
			error = "the port is not a number from 1 to 65535";
			return false;
		}
		settings.port = unsigned(amount);
	} else if (key == "charset") {
		settings.charset = lower(value);
	} else if (key == "multi_statements") {
		settings.multiStatements = truth(value);
	} else if (key == "pool_size" || key == "pool") {
		if (!number(value, amount) || amount < 0.0 || amount > 32.0) {
			error = "the pool is not a number from 0 to 32";
			return false;
		}
		settings.pool = int(amount);
	} else if (key == "connect_timeout" || key == "timeout") {
		if (!number(value, amount) || amount < 1.0) {
			error = "the timeout is not a number of seconds";
			return false;
		}
		settings.timeout = unsigned(amount);
	} else if (key == "read_timeout") {
		if (!number(value, amount) || amount < 0.0) {
			error = "read_timeout is not a number of seconds";
			return false;
		}
		settings.readTimeout = unsigned(amount);
	} else if (key == "write_timeout") {
		if (!number(value, amount) || amount < 0.0) {
			error = "write_timeout is not a number of seconds";
			return false;
		}
		settings.writeTimeout = unsigned(amount);
	} else if (key == "slow_query") {
		if (!number(value, amount) || amount < 0.0) {
			error = "slow_query is not a number of milliseconds";
			return false;
		}
		settings.slowQuery = amount;
	} else if (key == "error_callback") {
		settings.errorCallback = truth(value);
	} else if (key == "max_query_length") {
		if (!number(value, amount) || amount < 0.0) {
			error = "max_query_length is not a number of bytes";
			return false;
		}
		settings.maxQueryLength = size_t(amount);
	} else if (key == "max_pending") {
		if (!number(value, amount) || amount < 0.0) {
			error = "max_pending is not a number of queries";
			return false;
		}
		settings.maxPending = size_t(amount);
	} else if (key == "max_queries_per_second") {
		if (!number(value, amount) || amount < 0.0) {
			error = "max_queries_per_second is not a number of queries";
			return false;
		}
		settings.maxPerSecond = size_t(amount);
	} else if (key == "ssl" || key == "ssl_enable") {
		settings.ssl = truth(value);
	} else if (key == "ssl_verify") {
		settings.sslVerify = truth(value);
	} else if (key == "ssl_ca" || key == "ssl_ca_file") {
		settings.sslCa = std::string(value);
	} else if (key == "ssl_capath" || key == "ssl_ca_path") {
		settings.sslCaPath = std::string(value);
	} else if (key == "ssl_cert" || key == "ssl_cert_file") {
		settings.sslCert = std::string(value);
	} else if (key == "ssl_key" || key == "ssl_key_file") {
		settings.sslKey = std::string(value);
	} else if (key == "ssl_crl" || key == "ssl_crl_file") {
		settings.sslCrl = std::string(value);
	} else if (key == "ssl_crlpath" || key == "ssl_crl_path") {
		settings.sslCrlPath = std::string(value);
	} else if (key == "ssl_cipher") {
		settings.sslCipher = std::string(value);
	} else if (key == "tls_version") {
		settings.tlsVersion = std::string(value);
	} else if (key == "ssl_fingerprint") {
		settings.sslFingerprint = std::string(value);
	} else if (key == "auto_reconnect") {
		settings.autoReconnect = truth(value);
	} else {
		error = "unknown setting " + std::string(trim(name));
		return false;
	}
	return true;
}

namespace {

bool expand(std::string_view value, std::string& output, std::string& error) {
	output.clear();
	size_t at = 0;
	while (at < value.size()) {
		size_t start = value.find("${", at);
		if (start == std::string_view::npos) {
			output.append(value.substr(at));
			break;
		}
		size_t end = value.find('}', start + 2);
		if (end == std::string_view::npos) {
			error = "a ${ has no closing }";
			return false;
		}
		output.append(value.substr(at, start - at));
		std::string name(value.substr(start + 2, end - start - 2));
		const char* found = std::getenv(name.c_str());
		if (found == nullptr) {
			error = "the environment variable " + name + " is not set";
			return false;
		}
		output.append(found);
		at = end + 1;
	}
	return true;
}

void appendSpec(std::string& output, const std::string& spec, long long value) {
	char buffer[96];
	int written = std::snprintf(buffer, sizeof buffer, spec.c_str(), value);
	if (written > 0) {
		output.append(buffer, std::min<size_t>(size_t(written), sizeof buffer - 1));
	}
}

void appendSpec(std::string& output, const std::string& spec, double value) {
	char buffer[352];
	int written = std::snprintf(buffer, sizeof buffer, spec.c_str(), value);
	if (written > 0) {
		output.append(buffer, std::min<size_t>(size_t(written), sizeof buffer - 1));
	}
}

void appendPadded(std::string& output, std::string_view text, size_t width, bool right) {
	size_t padding = width > text.size() ? width - text.size() : 0;
	output.append(right ? padding : 0, ' ');
	output.append(text);
	output.append(right ? 0 : padding, ' ');
}

int readNumber(const std::string& pattern, size_t& at) {
	int number = 0;
	while (at < pattern.size() && std::isdigit((unsigned char)pattern[at])) {
		number = std::min(number * 10 + (pattern[at++] - '0'), WidestText);
	}
	return number;
}

void appendBinary(std::string& output, ucell value) {
	char buffer[33];
	int at = 32;
	buffer[at] = '\0';
	do {
		buffer[--at] = char('0' + (value & 1));
		value >>= 1;
	} while (value != 0);
	output.append(buffer + at);
}

}

bool safeCharset(const std::string& charset) {
	return charset != "big5" && charset != "cp932" && charset != "gbk" && charset != "gb18030" && charset != "sjis";
}

size_t roomOf(AMX* amx, cell address) {
	if (address < amx->hea) {
		return size_t(amx->hea - address) / sizeof(cell);
	}
	return size_t(amx->stp - address) / sizeof(cell);
}

cell* addressOf(AMX* amx, cell address) {
	cell* target = nullptr;
	if (amx::GetAddr(amx, address, &target) != AMX_ERR_NONE) {
		return nullptr;
	}
	return target;
}

bool readString(AMX* amx, cell address, std::string& output) {
	output.clear();
	cell* text = addressOf(amx, address);
	if (text == nullptr) {
		return false;
	}
	size_t limit = roomOf(amx, address);
	if (limit == 0) {
		return true;
	}
	if (ucell(text[0]) > UNPACKEDMAX) {
		for (size_t index = 0; index != limit; ++index) {
			ucell value = ucell(text[index]);
			for (int shift = 24; shift >= 0; shift -= 8) {
				char character = char((value >> shift) & 0xFF);
				if (character == '\0') {
					return true;
				}
				output.push_back(character);
			}
		}
		return true;
	}
	size_t length = 0;
	while (length != limit && text[length] != 0) {
		++length;
	}
	output.resize(length);
	for (size_t index = 0; index != length; ++index) {
		output[index] = char(text[index]);
	}
	return true;
}

int writeString(AMX* amx, cell address, std::string_view text, cell size) {
	if (size <= 0) {
		return -1;
	}
	cell* target = addressOf(amx, address);
	if (target == nullptr) {
		return -1;
	}
	size_t limit = std::min(size_t(size), roomOf(amx, address));
	if (limit == 0) {
		return -1;
	}
	size_t count = std::min(text.size(), limit - 1);
	for (size_t index = 0; index != count; ++index) {
		target[index] = cell((unsigned char)text[index]);
	}
	target[count] = 0;
	return int(count);
}

void appendEscaped(std::string& output, std::string_view text, bool backslash) {
	output.reserve(output.size() + text.size() + 8);
	for (char character : text) {
		if (!backslash) {
			if (character == '\'') {
				output.push_back('\'');
			}
			output.push_back(character);
			continue;
		}
		switch (character) {
			case '\0':
				output.append("\\0");
				break;
			case '\n':
				output.append("\\n");
				break;
			case '\r':
				output.append("\\r");
				break;
			case '\\':
				output.append("\\\\");
				break;
			case '\'':
				output.append("\\'");
				break;
			case '"':
				output.append("\\\"");
				break;
			case '\032':
				output.append("\\Z");
				break;
			default:
				output.push_back(character);
				break;
		}
	}
}

void appendJson(std::string& output, std::string_view text) {
	static const char hex[] = "0123456789abcdef";
	output.reserve(output.size() + text.size() + 2);
	output.push_back('"');
	for (char character : text) {
		switch (character) {
			case '"':
				output.append("\\\"");
				break;
			case '\\':
				output.append("\\\\");
				break;
			case '\n':
				output.append("\\n");
				break;
			case '\r':
				output.append("\\r");
				break;
			case '\t':
				output.append("\\t");
				break;
			case '\b':
				output.append("\\b");
				break;
			case '\f':
				output.append("\\f");
				break;
			case '\'':
				output.append("\\u0027");
				break;
			default:
				if ((unsigned char)character < 0x20) {
					output.append("\\u00");
					output.push_back(hex[(unsigned char)character >> 4]);
					output.push_back(hex[(unsigned char)character & 15]);
				} else {
					output.push_back(character);
				}
				break;
		}
	}
	output.push_back('"');
}

bool Builder::quoted() {
	for (; read < text.size(); ++read) {
		char character = text[read];
		if (quote == 0) {
			quote = character == '\'' || character == '"' || character == '`' ? character : '\0';
		} else if (character == '\\' && quote != '`') {
			++read;
		} else if (character == quote) {
			quote = 0;
		}
	}
	return quote != 0;
}

void Builder::cut(size_t size) {
	text.resize(size);
	if (read > size) {
		read = 0;
		quote = 0;
	}
}

std::string_view withoutMark(std::string_view text) {
	constexpr std::string_view Mark = "\xEF\xBB\xBF";
	return text.substr(0, Mark.size()) == Mark ? text.substr(Mark.size()) : text;
}

bool parseStatement(std::string_view pattern, std::string& sql, std::string& types, std::string& error) {
	sql.clear();
	types.clear();
	sql.reserve(pattern.size());
	for (size_t at = 0; at < pattern.size(); ++at) {
		char character = pattern[at];
		if (character != '%') {
			sql.push_back(character);
			continue;
		}
		if (++at == pattern.size()) {
			error = "the statement ends with a lone %";
			return false;
		}
		if (pattern[at] == '.') {
			while (++at < pattern.size() && std::isdigit((unsigned char)pattern[at])) {
			}
			if (at == pattern.size()) {
				error = "the statement ends inside a specifier";
				return false;
			}
		}
		switch (pattern[at]) {
			case '%':
				sql.push_back('%');
				continue;
			case 'i':
			case 'd':
			case 'x':
				types.push_back('i');
				break;
			case 'u':
				types.push_back('u');
				break;
			case 'f':
				types.push_back('f');
				break;
			case 's':
			case 'e':
			case 'q':
			case 'j':
				types.push_back('s');
				break;
			case 'Q':
				types.push_back('Q');
				break;
			default:
				error = std::string("unknown specifier %") + pattern[at];
				return false;
		}
		sql.push_back('?');
	}
	return true;
}

bool formatQuery(AMX* amx, const cell* params, int format, int first, bool backslash, Builder& query, std::string& error, bool literal) {
	static std::string pattern;
	static std::string text;
	static std::string spec;
	std::string& output = query.text;
	if (!readString(amx, params[format], pattern)) {
		error = "the query is not a string";
		return false;
	}
	int count = int(params[0] / sizeof(cell));
	if (literal && first > count) {
		output += pattern;
		return true;
	}
	int argument = first;
	output.reserve(output.size() + pattern.size() + 32);
	for (size_t at = 0; at < pattern.size(); ++at) {
		char character = pattern[at];
		if (character != '%') {
			output.push_back(character);
			continue;
		}
		size_t begin = at;
		bool plain = true;
		int precision = -1;
		while (++at < pattern.size() && std::strchr("-+ #0", pattern[at]) != nullptr) {
			plain = false;
		}
		int width = readNumber(pattern, at);
		plain = plain && width == 0;
		if (at < pattern.size() && pattern[at] == '.') {
			++at;
			precision = readNumber(pattern, at);
		}
		if (at >= pattern.size()) {
			error = "the query ends inside a specifier";
			return false;
		}
		char specifier = pattern[at];
		if (specifier == '%') {
			output.push_back('%');
			continue;
		}
		if (argument > count) {
			error = "the query has more specifiers than values";
			return false;
		}
		spec.assign(pattern, begin, at - begin + 1);
		cell address = params[argument++];
		switch (specifier) {
			case 'i':
			case 'd':
			case 'u':
			case 'x':
			case 'X':
			case 'o':
			case 'b':
			case 'f':
			case 'F':
			case 'a':
			case 'A':
			case 'g':
			case 'G': {
				cell* value = addressOf(amx, address);
				if (value == nullptr) {
					error = "a value of the query cannot be read";
					return false;
				}
				if (specifier == 'b') {
					appendBinary(output, ucell(*value));
				} else if (std::strchr("fFaAgG", specifier) != nullptr) {
					float number = amx_ctof(*value);
					if (!std::isfinite(number)) {
						output.append("NULL");
					} else if (plain && specifier == 'f') {
						appendFloat(output, number, precision);
					} else {
						appendSpec(output, spec, double(number));
					}
				} else if (!plain || precision >= 0 || specifier == 'X' || specifier == 'o') {
					spec.insert(spec.size() - 1, "ll");
					appendSpec(output, spec, specifier == 'd' || specifier == 'i' ? (long long)*value : (long long)ucell(*value));
				} else if (specifier == 'u') {
					appendInteger(output, (long long)ucell(*value));
				} else if (specifier == 'x') {
					appendHex(output, ucell(*value));
				} else {
					appendInteger(output, (long long)*value);
				}
				break;
			}
			case 'Q': {
				cell* value = addressOf(amx, address);
				Script* script = scriptOf(amx);
				if (script == nullptr || value == nullptr) {
					error = "%Q is not given a query being built";
					return false;
				}
				auto found = script->builders.find(int(*value));
				if (found == script->builders.end()) {
					error = "%Q is not given a query being built";
					return false;
				}
				output.append(found->second.text);
				break;
			}
			case 's':
			case 'e':
			case 'j':
			case 'q': {
				if (!readString(amx, address, text)) {
					error = "a string of the query cannot be read";
					return false;
				}
				if (precision >= 0 && size_t(precision) < text.size()) {
					text.resize(size_t(precision));
				}
				if (specifier == 's') {
					appendPadded(output, text, size_t(width), spec.find('-') != std::string::npos);
				} else if (specifier == 'e') {
					appendEscaped(output, text, backslash);
				} else if (specifier == 'j' && backslash && query.quoted()) {
					std::string json;
					appendJson(json, text);
					appendEscaped(output, json, backslash);
				} else if (specifier == 'j') {
					appendJson(output, text);
				} else {
					output.push_back('\'');
					appendEscaped(output, text, backslash);
					output.push_back('\'');
				}
				break;
			}
			default:
				error = std::string("unknown specifier %") + specifier;
				return false;
		}
	}
	return true;
}

namespace {

constexpr std::string_view DelimiterWord = "delimiter";

bool delimiterLine(std::string_view text) {
	size_t length = DelimiterWord.size();
	return text.size() > length && lower(text.substr(0, length)) == DelimiterWord && (text[length] == ' ' || text[length] == '\t');
}

bool runsInside(std::string_view comment) {
	std::string_view start = comment.substr(2, 2);
	return start.substr(0, 1) == "!" || start.substr(0, 1) == "+" || start == "M!";
}

}

bool splitQueries(std::string_view text, std::vector<std::string>& queries) {
	std::string query;
	std::string delimiter = ";";
	char quote = 0;
	bool closed = true;
	auto separate = [&](char space) {
		if (!query.empty()) {
			query.push_back(space);
		}
	};
	auto finish = [&]() {
		if (!query.empty()) {
			queries.emplace_back(trim(query));
			query.clear();
		}
	};
	for (size_t at = 0; at < text.size(); ++at) {
		char character = text[at];
		char following = at + 1 < text.size() ? text[at + 1] : '\0';
		if (quote != 0) {
			query.push_back(character);
			if (character == '\\' && quote != '`' && following != '\0') {
				query.push_back(following);
				++at;
			} else if (character == quote) {
				quote = 0;
			}
			continue;
		}
		if (query.empty() && delimiterLine(text.substr(at))) {
			size_t end = std::min(text.find('\n', at), text.size());
			std::string_view chosen = trim(text.substr(at, end - at).substr(DelimiterWord.size()));
			delimiter = chosen.empty() ? delimiter : std::string(chosen);
			at = end;
		} else if (text.substr(at, delimiter.size()) == delimiter) {
			finish();
			at += delimiter.size() - 1;
		} else if (character == '\'' || character == '"' || character == '`') {
			quote = character;
			query.push_back(character);
		} else if (character == '/' && following == '*') {
			size_t end = text.find("*/", at + 2);
			closed = end != std::string_view::npos;
			end = closed ? end + 2 : text.size();
			if (runsInside(text.substr(at))) {
				query.append(text.substr(at, end - at));
			} else {
				separate(' ');
			}
			at = end - 1;
		} else if (character == '#' || (character == '-' && following == '-' && (at + 2 >= text.size() || std::isspace((unsigned char)text[at + 2])))) {
			while (at < text.size() && text[at] != '\n') {
				++at;
			}
			separate('\n');
		} else if (std::isspace((unsigned char)character)) {
			separate(character);
		} else {
			query.push_back(character);
		}
	}
	finish();
	return quote == 0 && closed;
}

bool readSettingsFile(const std::string& path, Settings& settings, std::string& error) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		error = "cannot open " + path;
		return false;
	}
	std::string line;
	std::string value;
	while (std::getline(file, line)) {
		std::string_view entry = trim(withoutMark(line));
		if (entry.empty() || entry.front() == '#' || entry.front() == ';' || entry.front() == '[') {
			continue;
		}
		size_t equals = entry.find('=');
		if (equals == std::string_view::npos) {
			error = "a line of " + path + " has no value: " + std::string(entry);
			return false;
		}
		if (!expand(entry.substr(equals + 1), value, error)) {
			error += " (" + path + ")";
			return false;
		}
		if (!setSetting(settings, entry.substr(0, equals), value, error)) {
			return false;
		}
	}
	if (!safeCharset(settings.charset)) {
		error = "the character set " + settings.charset + " cannot be escaped safely";
		return false;
	}
	return true;
}

}
