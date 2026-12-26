#pragma once

#include <string>

#include "settings.h"

enum class FetchStatus {
    FOUND,
    ABSENT,
    UNAUTHORIZED,
    FAILED,
};

struct FetchResult {
    FetchStatus status = FetchStatus::FAILED;
    std::string code = {};
    int retry_after = 0;
};

FetchResult fetch_pattern(const Settings &settings);
