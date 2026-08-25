#pragma once

#include <cstdint>
#include <string>

#include "libs/hiredis/hiredis.h"

#include "definitions.h"

class RedisClient {
private:
    redisContext* context = nullptr;

    void ensureContactConsumerGroup();
public:
    RedisClient();
    ~RedisClient();

    void publishMessage(const WhatsAppMessage& message);
    void listenForContactCommands(
            const std::function<void(const ContactCommand&)>& handler
    );

    RedisClient(const RedisClient&) = delete;
    RedisClient& operator=(const RedisClient&) = delete;
};
