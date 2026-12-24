#include "aq/mqtt.hpp"

#include <algorithm>
#include <cinttypes>
#include <cstdio>

#include "aq/config.hpp"

namespace aq {
namespace {

constexpr std::size_t kMaxHostLen = 253;
constexpr std::size_t kMaxLabelLen = 63;

std::string_view view(const char* s) noexcept { return s == nullptr ? std::string_view{} : std::string_view(s); }

bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }

bool is_alnum(char c) noexcept { return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

bool is_control(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return u < 0x20U || u == 0x7FU;
}

bool valid_label(std::string_view label) noexcept {
    return !label.empty() && label.size() <= kMaxLabelLen && label.front() != '-' && label.back() != '-' &&
           std::all_of(label.begin(), label.end(), [](char c) { return is_alnum(c) || c == '-'; });
}

bool valid_host(std::string_view host) noexcept {
    if (host.size() > kMaxHostLen) {
        return false;
    }
    std::string_view label;
    for (std::string_view rest = host;;) {
        const std::size_t dot = rest.find('.');
        label = rest.substr(0, dot);
        if (!valid_label(label)) {
            return false;
        }
        if (dot == std::string_view::npos) {
            break;
        }
        rest = rest.substr(dot + 1);
    }
    // A numeric last label means an address was intended, so "192.168.1.300" is an error.
    if (std::all_of(label.begin(), label.end(), is_digit)) {
        const auto ip = parse_ipv4(host);
        return ip && *ip != Ipv4{0, 0, 0, 0};
    }
    return true;
}

bool valid_credential(std::string_view s) noexcept {
    return s.size() <= kMqttMaxCredentialLen && std::none_of(s.begin(), s.end(), is_control);
}

/// Printable ASCII without spaces or wildcards, no empty levels, not in the broker's "$" space.
bool valid_prefix(std::string_view p) noexcept {
    return !p.empty() && p.size() <= kMqttMaxPrefixLen && p.front() != '$' && p.front() != '/' && p.back() != '/' &&
           p.find("//") == std::string_view::npos &&
           std::all_of(p.begin(), p.end(), [](char c) { return c > ' ' && c <= '~' && c != '+' && c != '#'; });
}

}  // namespace

const char* to_string(MqttError e) noexcept {
    switch (e) {
        case MqttError::None: return "ok";
        case MqttError::BadHost: return "broker must be an IPv4 address or host name";
        case MqttError::BadPort: return "broker port must be 1-65535";
        case MqttError::BadUsername: return "invalid user name";
        case MqttError::BadPassword: return "invalid password";
        case MqttError::PasswordWithoutUsername: return "a password requires a user name";
        case MqttError::BadTopicPrefix: return "invalid topic prefix";
    }
    return "unknown";
}

MqttError validate(const MqttSettings& s) noexcept {
    if (!valid_host(view(s.host))) {
        return MqttError::BadHost;
    }
    if (s.port == 0) {
        return MqttError::BadPort;
    }
    if (!valid_credential(view(s.username))) {
        return MqttError::BadUsername;
    }
    if (!valid_credential(view(s.password))) {
        return MqttError::BadPassword;
    }
    if (view(s.username).empty() && !view(s.password).empty()) {
        return MqttError::PasswordWithoutUsername;
    }
    if (!valid_prefix(view(s.topic_prefix))) {
        return MqttError::BadTopicPrefix;
    }
    return MqttError::None;
}

std::size_t build_mqtt_topic(std::string_view prefix, std::uint32_t device_id, char* out,
                             std::size_t capacity) noexcept {
    if (out == nullptr || capacity == 0) {
        return 0;
    }
    out[0] = '\0';
    if (!valid_prefix(prefix)) {
        return 0;
    }
    const int n = std::snprintf(out, capacity, "%.*s/%08" PRIX32 "/reading", static_cast<int>(prefix.size()),
                                prefix.data(), device_id);
    if (n < 0 || static_cast<std::size_t>(n) >= capacity) {
        out[0] = '\0';
        return 0;
    }
    return static_cast<std::size_t>(n);
}

std::size_t build_mqtt_payload(const Reading& r, char* out, std::size_t capacity) noexcept {
    std::size_t n = encode_json(r, out, capacity);
    if (n == 0) {
        return 0;
    }
    out[--n] = '\0';  // drop the line terminator
    return n;
}

}  // namespace aq
