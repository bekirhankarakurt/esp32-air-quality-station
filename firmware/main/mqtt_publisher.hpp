// Optional MQTT publisher (CONFIG_AQ_MQTT): JSON readings over plain, unencrypted TCP.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "aq/mqtt.hpp"
#include "aq/telemetry.hpp"
#include "esp_err.h"
#include "esp_event.h"
#include "mqtt_client.h"

namespace fw {

class MqttPublisher {
public:
    MqttPublisher() = default;
    ~MqttPublisher();
    MqttPublisher(const MqttPublisher&) = delete;
    MqttPublisher& operator=(const MqttPublisher&) = delete;
    MqttPublisher(MqttPublisher&&) = delete;
    MqttPublisher& operator=(MqttPublisher&&) = delete;

    /// Validate @p settings and start the client task, which connects and reconnects on its own.
    [[nodiscard]] esp_err_t start(const aq::MqttSettings& settings, std::uint32_t device_id) noexcept;
    /// Queue @p r for the client task (QoS 0). While the broker is unreachable or the
    /// queue is full the reading is dropped and counted.
    void publish(const aq::Reading& r) noexcept;

    [[nodiscard]] bool connected() const noexcept { return connected_.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint32_t queued() const noexcept { return queued_; }
    [[nodiscard]] std::uint32_t dropped() const noexcept { return dropped_; }

private:
    static void on_event(void* arg, esp_event_base_t base, std::int32_t id, void* data) noexcept;

    esp_mqtt_client_handle_t client_{nullptr};
    std::atomic<bool> connected_{false};
    std::uint32_t queued_{0};
    std::uint32_t dropped_{0};
    std::array<char, aq::kMqttTopicBufferSize> topic_{};
    std::array<char, aq::kJsonBufferSize> payload_{};
};

}  // namespace fw
