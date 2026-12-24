/// @file mqtt.hpp
/// @brief Portable part of the MQTT publisher: settings validation, topic and payload building.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "aq/telemetry.hpp"

namespace aq {

/// Broker settings. All strings are NUL-terminated and must outlive the object;
/// a null pointer is treated as an empty string.
struct MqttSettings {
    const char* host{""};          ///< IPv4 literal or DNS name, without scheme or port.
    std::uint16_t port{1883};
    const char* username{""};      ///< Empty = anonymous.
    const char* password{""};      ///< Secret: never log it or return it over HTTP.
    const char* topic_prefix{""};  ///< Topic levels placed before the device id.
};

enum class MqttError : std::uint8_t {
    None,
    BadHost,
    BadPort,
    BadUsername,
    BadPassword,
    PasswordWithoutUsername,  ///< Not allowed by MQTT 3.1.1.
    BadTopicPrefix,
};

/// Fixed description of @p e; never contains a configured value.
[[nodiscard]] const char* to_string(MqttError e) noexcept;
/// First problem found in @p s, or MqttError::None.
[[nodiscard]] MqttError validate(const MqttSettings& s) noexcept;

inline constexpr std::size_t kMqttMaxCredentialLen = 128;
inline constexpr std::size_t kMqttMaxPrefixLen = 64;
/// Buffer size sufficient for any build_mqtt_topic() output including the terminator.
inline constexpr std::size_t kMqttTopicBufferSize = kMqttMaxPrefixLen + sizeof("/00000000/reading");

/// Write "<prefix>/<device id, 8 hex digits>/reading" into @p out. Returns the length
/// (excluding the NUL terminator), or 0 if the prefix is invalid or @p capacity is too small.
[[nodiscard]] std::size_t build_mqtt_topic(std::string_view prefix, std::uint32_t device_id, char* out,
                                           std::size_t capacity) noexcept;
/// Write the encode_json() object without its trailing newline. Returns the length
/// (excluding the NUL terminator), or 0 if @p capacity is too small; kJsonBufferSize always fits.
[[nodiscard]] std::size_t build_mqtt_payload(const Reading& r, char* out, std::size_t capacity) noexcept;

}  // namespace aq
