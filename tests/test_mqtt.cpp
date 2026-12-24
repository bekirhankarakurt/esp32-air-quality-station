#include "aq/mqtt.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "test_framework.hpp"

namespace {

aq::MqttSettings valid_settings() {
    aq::MqttSettings s{};
    s.host = "broker.example.org";
    s.topic_prefix = "home/air";
    return s;
}

aq::MqttError host_error(const char* host) {
    aq::MqttSettings s = valid_settings();
    s.host = host;
    return aq::validate(s);
}

aq::MqttError prefix_error(const char* prefix) {
    aq::MqttSettings s = valid_settings();
    s.topic_prefix = prefix;
    return aq::validate(s);
}

std::string topic_of(std::string_view prefix, std::uint32_t id) {
    std::array<char, aq::kMqttTopicBufferSize> buf{};
    const std::size_t n = aq::build_mqtt_topic(prefix, id, buf.data(), buf.size());
    CHECK_EQ(std::strlen(buf.data()), n);
    return std::string(buf.data(), n);
}

}  // namespace

TEST(default_settings_are_not_publishable) {
    CHECK(aq::validate(aq::MqttSettings{}) == aq::MqttError::BadHost);
    CHECK(aq::validate(valid_settings()) == aq::MqttError::None);
}

TEST(host_accepts_names_and_ipv4) {
    const std::string label63(63, 'a');
    for (const char* h : {"mqtt", "192.168.1.10", "my-broker.local", "3com.example", "10.example", label63.c_str()}) {
        CHECK(host_error(h) == aq::MqttError::None);
    }
}

TEST(host_rejects_malformed_values) {
    const std::string label64(64, 'a');
    std::string long_name = "a";
    while (long_name.size() <= 253) {
        long_name += ".a";
    }
    for (const char* h :
         {"", ".", "a..b", ".a", "a.", "-a", "a-", "a b", "a_b", "mqtt://host", "host:1883", "user@host", "h\n",
          "192.168.1.300", "192.168.1", "1", "0.0.0.0", "1.2.3.4.5", "::1", "br\xC3\xB6ker", label64.c_str(),
          long_name.c_str()}) {
        CHECK(host_error(h) == aq::MqttError::BadHost);
    }
    CHECK(host_error(nullptr) == aq::MqttError::BadHost);
}

TEST(port_zero_is_rejected) {
    aq::MqttSettings s = valid_settings();
    s.port = 0;
    CHECK(aq::validate(s) == aq::MqttError::BadPort);
    s.port = 65535;
    CHECK(aq::validate(s) == aq::MqttError::None);
}

TEST(credentials_are_checked) {
    const std::string max_len(aq::kMqttMaxCredentialLen, 'x');
    const std::string too_long(aq::kMqttMaxCredentialLen + 1, 'x');
    aq::MqttSettings s = valid_settings();
    s.password = "secret";
    CHECK(aq::validate(s) == aq::MqttError::PasswordWithoutUsername);
    s.username = nullptr;
    CHECK(aq::validate(s) == aq::MqttError::PasswordWithoutUsername);
    s.username = "station";
    CHECK(aq::validate(s) == aq::MqttError::None);
    s.password = "";
    CHECK(aq::validate(s) == aq::MqttError::None);
    s.password = nullptr;
    CHECK(aq::validate(s) == aq::MqttError::None);
    s.password = max_len.c_str();
    CHECK(aq::validate(s) == aq::MqttError::None);
    s.password = too_long.c_str();
    CHECK(aq::validate(s) == aq::MqttError::BadPassword);
    s.password = "a\tb";
    CHECK(aq::validate(s) == aq::MqttError::BadPassword);
    s.password = "";
    s.username = too_long.c_str();
    CHECK(aq::validate(s) == aq::MqttError::BadUsername);
    s.username = "a\x7F";
    CHECK(aq::validate(s) == aq::MqttError::BadUsername);
}

TEST(topic_prefix_is_checked) {
    const std::string max_len(aq::kMqttMaxPrefixLen, 'p');
    const std::string too_long(aq::kMqttMaxPrefixLen + 1, 'p');
    for (const char* p : {"aq", "home/living-room/air", "a$b", max_len.c_str()}) {
        CHECK(prefix_error(p) == aq::MqttError::None);
    }
    for (const char* p : {"", "/", "/aq", "aq/", "a//b", "a/+/b", "a/#", "$SYS", "a b", "a\n", "caf\xC3\xA9",
                          too_long.c_str()}) {
        CHECK(prefix_error(p) == aq::MqttError::BadTopicPrefix);
    }
    CHECK(prefix_error(nullptr) == aq::MqttError::BadTopicPrefix);
}

TEST(topic_contains_prefix_and_device) {
    CHECK_EQ(topic_of("aq", 0x0051A001U), "aq/0051A001/reading");
    CHECK_EQ(topic_of("home/air", 0xFFFFFFFFU), "home/air/FFFFFFFF/reading");
    const std::string longest(aq::kMqttMaxPrefixLen, 'p');
    CHECK_EQ(topic_of(longest, 0), longest + "/00000000/reading");
}

TEST(topic_rejects_bad_prefix_and_small_buffer) {
    CHECK_EQ(topic_of("a/#", 1), "");
    CHECK_EQ(topic_of(std::string_view("a\0b", 3), 1), "");
    std::array<char, 20> buf{};
    CHECK_EQ(aq::build_mqtt_topic("aq", 1, buf.data(), 20), 19U);
    CHECK_EQ(aq::build_mqtt_topic("aq", 1, buf.data(), 19), 0U);
    CHECK_EQ(buf[0], '\0');
    CHECK_EQ(aq::build_mqtt_topic("aq", 1, buf.data(), 0), 0U);
    CHECK_EQ(aq::build_mqtt_topic("aq", 1, nullptr, 20), 0U);
}

TEST(payload_is_the_json_object_without_newline) {
    aq::Reading r{};
    r.seq = 7;
    r.device_id = 0x0051A001U;
    r.co2_ppm = 845;
    r.flags = aq::flags::kCo2Valid;
    std::array<char, aq::kJsonBufferSize> line{};
    std::array<char, aq::kJsonBufferSize> buf{};
    const std::size_t line_len = aq::encode_json(r, line.data(), line.size());
    const std::size_t n = aq::build_mqtt_payload(r, buf.data(), buf.size());
    CHECK(n > 0);
    CHECK_EQ(n + 1, line_len);
    const std::string_view payload(buf.data(), n);
    CHECK_EQ(payload, std::string_view(line.data(), n));
    CHECK_EQ(payload.back(), '}');
    CHECK_EQ(buf[n], '\0');
    const auto parsed = aq::parse_json(payload);
    CHECK(parsed && parsed->seq == 7 && parsed->co2_ppm == 845);
}

TEST(payload_rejects_small_buffer) {
    std::array<char, 32> buf{};
    CHECK_EQ(aq::build_mqtt_payload(aq::Reading{}, buf.data(), buf.size()), 0U);
    CHECK_EQ(aq::build_mqtt_payload(aq::Reading{}, nullptr, 0), 0U);
}

TEST(errors_have_distinct_text) {
    for (int a = 0; a <= static_cast<int>(aq::MqttError::BadTopicPrefix); ++a) {
        for (int b = 0; b < a; ++b) {
            CHECK(std::strcmp(aq::to_string(static_cast<aq::MqttError>(a)),
                              aq::to_string(static_cast<aq::MqttError>(b))) != 0);
        }
    }
    CHECK_EQ(std::string_view(aq::to_string(static_cast<aq::MqttError>(200))), "unknown");
}

TEST_MAIN()
