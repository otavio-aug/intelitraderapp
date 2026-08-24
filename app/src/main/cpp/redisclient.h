#pragma once

#include <cstdint>
#include <string>

#include "libs/hiredis/hiredis.h"

#include "definitions.h"

class RedisClient {
private:
    redisContext* context = nullptr;

public:
    RedisClient();
    ~RedisClient();

    void publishMessage(const WhatsAppMessage& message);

    RedisClient(const RedisClient&) = delete;
    RedisClient& operator=(const RedisClient&) = delete;
};
