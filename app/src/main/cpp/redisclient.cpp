#include <stdexcept>
#include <string>
#include <thread>
#include <iostream>

#include "libs/hiredis/read.h"

#include "redisclient.h"

RedisClient::RedisClient() {
    timeval timeout{
            .tv_sec = 5,
            .tv_usec = 0
    };

    context = redisConnectWithTimeout(
            REDIS_HOST,
            REDIS_PORT,
            timeout
    );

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
                "Error connecting to redis1: " + error
        );
    }
    redisEnableKeepAlive(context);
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

namespace {
    constexpr const char* CONTACT_STREAM =
            "contacts:commands";

    constexpr const char* CONTACT_GROUP =
            "android-agent";

    constexpr const char* CONTACT_CONSUMER =
            "device-1";

    using ReplyPointer = std::unique_ptr<
            redisReply,
            decltype(&freeReplyObject)
    >;

    std::string getReplyString(const redisReply* reply) {
        if (reply == nullptr || reply->str == nullptr) {
            return {};
        }

        return {reply->str, reply->len};
    }
}

void RedisClient::ensureContactConsumerGroup() {
    ReplyPointer reply(
            static_cast<redisReply*>(
                    redisCommand(
                            context,
                            "XGROUP CREATE %s %s 0 MKSTREAM",
                            CONTACT_STREAM,
                            CONTACT_GROUP
                    )
            ),
            freeReplyObject
    );

    if (!reply) {
        throw std::runtime_error(
                "Error while creating consumer group: " +
                std::string(context->errstr)
        );
    }

    if (reply->type == REDIS_REPLY_ERROR) {
        std::string error = getReplyString(reply.get());

        if (error.find("BUSYGROUP") == std::string::npos) {
            throw std::runtime_error(
                    "Error while creating consumer group: " + error
            );
        }
    }
}

void RedisClient::listenForContactCommands(const std::function<void(const ContactCommand&)>& handler) {
    ensureContactConsumerGroup();

    std::cout << "Listening for commands" << std::endl;
    while (true) {
        ReplyPointer reply(
                static_cast<redisReply *>(
                        redisCommand(
                                context,
                                "XREADGROUP GROUP %s %s "
                                "COUNT 10 BLOCK 0 "
                                "STREAMS %s >",
                                CONTACT_GROUP,
                                CONTACT_CONSUMER,
                                CONTACT_STREAM
                        )
                ),
                freeReplyObject
        );

        if (!reply) {
            throw std::runtime_error(
                    "Lost Redis connection: " +
                    std::string(context->errstr)
            );
        }

        if (reply->type == REDIS_REPLY_NIL) {
            continue;
        }

        if (reply->type == REDIS_REPLY_ERROR) {
            throw std::runtime_error(
                    "XREADGROUP Error: " +
                    getReplyString(reply.get())
            );
        }

        if (reply->type != REDIS_REPLY_ARRAY) {
            continue;
        }

        for (std::size_t streamIndex = 0; streamIndex < reply->elements; ++streamIndex) {
            redisReply *stream = reply->element[streamIndex];

            if (stream->type != REDIS_REPLY_ARRAY || stream->elements < 2) {
                continue;
            }

            redisReply *entries = stream->element[1];

            if (entries->type != REDIS_REPLY_ARRAY) {
                continue;
            }

            for (std::size_t entryIndex = 0; entryIndex < entries->elements; ++entryIndex) {
                redisReply *entry =entries->element[entryIndex];

                if (entry->type != REDIS_REPLY_ARRAY ||entry->elements < 2) {
                    continue;
                }

                ContactCommand command;
                command.redisId = getReplyString(entry->element[0]);

                redisReply *fields = entry->element[1];

                if (fields->type != REDIS_REPLY_ARRAY) {
                    continue;
                }

                for (std::size_t fieldIndex = 0; fieldIndex + 1 < fields->elements; fieldIndex += 2) {
                    std::string key = getReplyString(fields->element[fieldIndex]);

                    std::string value = getReplyString(fields->element[fieldIndex + 1]);

                    if (key == "name") {
                        command.name = std::move(value);
                    } else if (key == "number") {
                        command.number = std::move(value);
                    }
                }

                if (command.name.empty() || command.number.empty()) {
                    ReplyPointer invalidAck(
                            static_cast<redisReply*>(redisCommand(context, "XACK %s %s %s", CONTACT_STREAM, CONTACT_GROUP, command.redisId.c_str())),
                            freeReplyObject
                    );

                    if (!invalidAck) {
                        throw std::runtime_error(
                                "XACK Error: " +
                                std::string(context->errstr)
                        );
                    }

                    if (invalidAck->type == REDIS_REPLY_ERROR) {
                        throw std::runtime_error(
                                "XACK Error: " +
                                getReplyString(invalidAck.get())
                        );
                    }

                    continue;
                }

                bool processed = false;

                while (!processed) {
                    try {
                        handler(command);
                        processed = true;
                    }
                    catch (const std::exception &error) {
                        std::cerr << "Fail inserting this contact " << command.name << ": " << error.what() << ". Trying again..." << std::endl;

                        std::this_thread::sleep_for(
                                std::chrono::seconds(2)
                        );
                    }
                }

                ReplyPointer ackReply(
                        static_cast<redisReply *>(redisCommand(context, "XACK %s %s %s", CONTACT_STREAM, CONTACT_GROUP, command.redisId.c_str())),
                        freeReplyObject
                );

                if (!ackReply) {
                    throw std::runtime_error(
                            "Fail in command: " +
                            std::string(context->errstr)
                    );
                }

                if (ackReply->type == REDIS_REPLY_ERROR) {
                    throw std::runtime_error(
                            "XACK Error: " +
                            getReplyString(ackReply.get())
                    );
                }

                if (ackReply->type != REDIS_REPLY_INTEGER || ackReply->integer != 1) {
                    std::cerr << "Unconfirmed command: " << command.redisId << std::endl;
                }

                std::cout << "Processed contact: " << command.name << std::endl;
            }
        }
    }
}