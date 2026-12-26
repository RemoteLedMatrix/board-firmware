#include "api.h"

#include <cstdlib>
#include <memory>
#include <strings.h>
#include <utility>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "mbedtls/base64.h"

namespace {

constexpr const char *TAG = "api";

constexpr int TIMEOUT_MS = 10'000;

constexpr int NO_CONTENT = 204;

constexpr int BUFFER_SIZE = 4096;

constexpr size_t MAX_RESPONSE_SIZE = 8192;
constexpr size_t MAX_CODE_SIZE = 4096;

struct Response {
    int status = 0;
    std::string body = {};
    int retry_after = 0;
};

esp_err_t handle_event(esp_http_client_event_t *event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(event->header_key, "Retry-After") == 0) {
        static_cast<Response *>(event->user_data)->retry_after = std::atoi(event->header_value);
    }

    return ESP_OK;
}

Response get(const std::string &url, const std::string &authorization, size_t max_size) {
    Response response;

    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = TIMEOUT_MS;
    config.buffer_size = BUFFER_SIZE;
    config.buffer_size_tx = BUFFER_SIZE;
    config.disable_auto_redirect = true;
    config.event_handler = handle_event;
    config.user_data = &response;
    config.crt_bundle_attach = esp_crt_bundle_attach;

    const std::unique_ptr<esp_http_client, decltype(&esp_http_client_cleanup)> client(
        esp_http_client_init(&config), esp_http_client_cleanup);

    if (!client) {
        return {};
    }

    if (!authorization.empty()) {
        esp_http_client_set_header(client.get(), "Authorization", authorization.c_str());
    }

    if (esp_http_client_open(client.get(), 0) != ESP_OK || esp_http_client_fetch_headers(client.get()) < 0) {
        return {};
    }

    char chunk[512];

    while (true) {
        const int size = esp_http_client_read(client.get(), chunk, sizeof(chunk));

        if (size < 0) {
            return {};
        }

        if (size == 0) {
            break;
        }

        if (response.body.size() + size > max_size) {
            ESP_LOGE(TAG, "Response is larger than %u bytes", static_cast<unsigned>(max_size));
            return {};
        }

        response.body.append(chunk, size);
    }

    const int status = esp_http_client_get_status_code(client.get());

    if (status != NO_CONTENT && !esp_http_client_is_complete_data_received(client.get())) {
        return {};
    }

    response.status = status;
    return response;
}

std::string json_string(const std::string &json, const char *field) {
    const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
        cJSON_ParseWithLength(json.data(), json.size()), cJSON_Delete);
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root.get(), field));
    return value != nullptr ? value : "";
}

std::string basic_authorization(const std::string &username, const std::string &password) {
    const std::string credentials = username + ":" + password;
    const auto *input = reinterpret_cast<const unsigned char *>(credentials.data());

    size_t size = 0;
    mbedtls_base64_encode(nullptr, 0, &size, input, credentials.size());

    std::string encoded(size, '\0');
    mbedtls_base64_encode(reinterpret_cast<unsigned char *>(encoded.data()), encoded.size(), &size, input,
                          credentials.size());
    encoded.resize(size);

    return "Basic " + encoded;
}

}

FetchResult fetch_pattern(const Settings &settings) {
    const Response response = get(settings.api_url + "/api/v1/device/pattern",
                                  basic_authorization(settings.board_id, settings.token), MAX_RESPONSE_SIZE);

    if (response.status == NO_CONTENT) {
        return {.status = FetchStatus::ABSENT};
    }

    if (response.status == HttpStatus_Unauthorized
        && json_string(response.body, "detail") == "Invalid board credentials") {
        return {.status = FetchStatus::UNAUTHORIZED};
    }

    if (response.status != HttpStatus_Ok) {
        ESP_LOGW(TAG, "Failed to request the pattern, status %d", response.status);
        return {.retry_after = response.retry_after};
    }

    const std::string url = json_string(response.body, "url");

    if (url.empty()) {
        ESP_LOGE(TAG, "Response does not contain a URL");
        return {};
    }

    Response code = get(url, "", MAX_CODE_SIZE);

    if (code.status != HttpStatus_Ok) {
        ESP_LOGW(TAG, "Failed to download the pattern, status %d", code.status);
        return {};
    }

    return {.status = FetchStatus::FOUND, .code = std::move(code.body)};
}
