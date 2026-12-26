#include "mqtt.h"

#include <memory>
#include <string_view>

#include "cJSON.h"
#include "esp_check.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "mqtt_client.h"

namespace {

constexpr const char *TAG = "mqtt";

const char *ALPN_PROTOCOLS[] = {"mqtt", nullptr};

esp_mqtt_client_handle_t client = nullptr;
std::string topic;
void (*event_callback)(MqttEvent) = nullptr;

void handle_message(const esp_mqtt_event_t &message) {
    if (message.data_len != message.total_data_len) {
        return;
    }

    const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
        cJSON_ParseWithLength(message.data, message.data_len), cJSON_Delete);
    const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root.get(), "event"));
    const std::string_view event = name != nullptr ? name : "";

    if (event == "pattern_changed") {
        event_callback(MqttEvent::PATTERN_CHANGED);
    } else if (event == "board_deleted") {
        event_callback(MqttEvent::BOARD_DELETED);
    }
}

void handle_event(void *, esp_event_base_t, int32_t id, void *data) {
    const auto &event = *static_cast<esp_mqtt_event_t *>(data);

    switch (id) {
        case MQTT_EVENT_CONNECTED:
            if (esp_mqtt_client_subscribe_single(event.client, topic.c_str(), 1) < 0) {
                esp_mqtt_client_disconnect(event.client);
            }
            break;
        case MQTT_EVENT_SUBSCRIBED:
            if (event.error_handle->error_type == MQTT_ERROR_TYPE_SUBSCRIBE_FAILED) {
                ESP_LOGE(TAG, "Subscription is rejected");
                esp_mqtt_client_disconnect(event.client);
            } else {
                ESP_LOGI(TAG, "Subscribed to %s", topic.c_str());
                event_callback(MqttEvent::SUBSCRIBED);
            }
            break;
        case MQTT_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "Disconnected");
            event_callback(MqttEvent::DISCONNECTED);
            break;
        case MQTT_EVENT_DATA:
            handle_message(event);
            break;
        default:
            break;
    }
}

}

void mqtt_start(const Settings &settings, void (*on_event)(MqttEvent event)) {
    event_callback = on_event;
    topic = "boards/" + settings.board_id + "/events";

    std::string username = settings.board_id;

    esp_mqtt_client_config_t config = {};
    config.broker.address.uri = settings.mqtt_uri.c_str();

    if (settings.mqtt_uri.starts_with("mqtts://")) {
        config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    }

    if (!settings.mqtt_authorizer.empty()) {
        config.broker.verification.alpn_protos = ALPN_PROTOCOLS;
        username += "?x-amz-customauthorizer-name=" + settings.mqtt_authorizer;
    }

    config.credentials.client_id = settings.board_id.c_str();
    config.credentials.username = username.c_str();
    config.credentials.authentication.password = settings.token.c_str();
    config.session.keepalive = 60;

    config.network.disable_auto_reconnect = true;

    client = esp_mqtt_client_init(&config);
    ESP_ERROR_CHECK(client != nullptr ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, handle_event, nullptr));
    ESP_ERROR_CHECK(esp_mqtt_client_start(client));
}

bool mqtt_reconnect() {
    return esp_mqtt_client_reconnect(client) == ESP_OK;
}
