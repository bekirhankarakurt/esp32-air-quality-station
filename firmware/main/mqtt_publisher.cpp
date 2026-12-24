#include "mqtt_publisher.hpp"

#include "esp_log.h"

namespace fw {
namespace {

constexpr const char* kTag = "mqtt";
constexpr int kReconnectMs = 10'000;
constexpr int kNetworkTimeoutMs = 3'000;
constexpr std::uint64_t kOutboxLimitBytes = 2048;

const char* null_if_empty(const char* s) noexcept { return s == nullptr || *s == '\0' ? nullptr : s; }

}  // namespace

MqttPublisher::~MqttPublisher() {
    if (client_ != nullptr) {
        esp_mqtt_client_destroy(client_);
    }
}

esp_err_t MqttPublisher::start(const aq::MqttSettings& settings, std::uint32_t device_id) noexcept {
    if (const auto err = aq::validate(settings); err != aq::MqttError::None) {
        ESP_LOGE(kTag, "%s", aq::to_string(err));
        return ESP_ERR_INVALID_ARG;
    }
    if (aq::build_mqtt_topic(settings.topic_prefix, device_id, topic_.data(), topic_.size()) == 0) {
        return ESP_ERR_INVALID_SIZE;
    }

    esp_mqtt_client_config_t cfg{};
    cfg.broker.address.hostname = settings.host;
    cfg.broker.address.port = settings.port;
    cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
    cfg.credentials.username = null_if_empty(settings.username);
    cfg.credentials.authentication.password = null_if_empty(settings.password);
    cfg.network.reconnect_timeout_ms = kReconnectMs;
    cfg.network.timeout_ms = kNetworkTimeoutMs;
    cfg.outbox.limit = kOutboxLimitBytes;

    client_ = esp_mqtt_client_init(&cfg);
    if (client_ == nullptr) {
        return ESP_FAIL;
    }
    esp_err_t err = esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY, &MqttPublisher::on_event, this);
    if (err == ESP_OK) {
        err = esp_mqtt_client_start(client_);
    }
    if (err != ESP_OK) {
        esp_mqtt_client_destroy(client_);
        client_ = nullptr;
        return err;
    }
    ESP_LOGI(kTag, "publishing to %s (connection is not encrypted)", topic_.data());
    return ESP_OK;
}

void MqttPublisher::publish(const aq::Reading& r) noexcept {
    if (client_ == nullptr) {
        return;
    }
    // The client task holds its lock while it connects, so only call into it when connected.
    if (!connected()) {
        ++dropped_;
        return;
    }
    const std::size_t n = aq::build_mqtt_payload(r, payload_.data(), payload_.size());
    const bool ok = n != 0 && esp_mqtt_client_enqueue(client_, topic_.data(), payload_.data(), static_cast<int>(n),
                                                      0, 0, true) >= 0;
    ++(ok ? queued_ : dropped_);
}

void MqttPublisher::on_event(void* arg, esp_event_base_t /*base*/, std::int32_t id, void* /*data*/) noexcept {
    auto* self = static_cast<MqttPublisher*>(arg);
    if (id == MQTT_EVENT_CONNECTED) {
        self->connected_.store(true, std::memory_order_release);
        ESP_LOGI(kTag, "connected to broker");
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        if (self->connected_.exchange(false, std::memory_order_acq_rel)) {
            ESP_LOGW(kTag, "disconnected from broker, retrying every %d s", kReconnectMs / 1000);
        }
    }
}

}  // namespace fw
