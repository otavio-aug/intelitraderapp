#pragma once

#include "libs/sqlite3.h"

struct WhatsAppMessage {
    sqlite3_int64 id;
    std::string text;
    sqlite3_int64 timestamp;
    bool fromMe;
    std::string remoteId;
};


inline constexpr const char* WHATSAPP_DB_FOLDER_DIR = "/data/data/com.whatsapp/databases/";
inline constexpr const char* REDIS_HOST = "127.0.0.1";
inline constexpr int REDIS_PORT = 6379;
