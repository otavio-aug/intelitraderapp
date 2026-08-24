#include <stdexcept>
#include <string>

#include "libs/hiredis/read.h"

#include "redisclient.h"

RedisClient::RedisClient() {
    context = redisConnect(REDIS_HOST, REDIS_PORT);

    if (context == nullptr) {
        throw std::runtime_error(
                "Error while creating redis context."
        );
    }

    if (context->err) {
        std::string error = context->errstr;

        redisFree(context);
        context = nullptr;

        throw std::runtime_error(
                "Error connecting to redis: " + error
        );
    }
}

RedisClient::~RedisClient() {
    if (context != nullptr) {
        redisFree(context);
        context = nullptr;
    }
}

void RedisClient::publishMessage(const WhatsAppMessage& message) {
    auto* reply = static_cast<redisReply*>(
            redisCommand(
                    context,
                    "XADD whatsapp:messages * "
                    "id %lld "
                    "text %b "
                    "chatId %b "
                    "timestamp %lld",
                    static_cast<long long>(message.id),
                    message.text.data(),
                    message.text.size(),
                    message.remoteId.data(),
                    message.remoteId.size(),
                    static_cast<long long>(message.timestamp)
            )
    );

    if (reply == nullptr) {
        throw std::runtime_error(
                "Error with Redis: " +
                std::string(context->errstr)
        );
    }

    if (reply->type == REDIS_REPLY_ERROR) {
        std::string error(
                reply->str,
                reply->len
        );

        freeReplyObject(reply);

        throw std::runtime_error(
                "Cannot execute XADD: " + error
        );
    }

    freeReplyObject(reply);
}