#include <string>
#include <iostream>
#include <stdexcept>

#include "dbmanager.h"

DBManager::DBManager() {
    std::string dbPath = std::string(WHATSAPP_DB_FOLDER_DIR) + "/msgstore.db";
    if (sqlite3_open_v2(dbPath.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
         if (db != nullptr) {
             sqlite3_close(db);
             db = nullptr;
             std::string error = db ? sqlite3_errmsg(db) : "Unrecognized";
             throw std::runtime_error(
                     "Cannot establish database connection at path  " + error
             );
         }
    }
}

DBManager::~DBManager() {
    if (db != nullptr) {
        sqlite3_close(db);
        db = nullptr;
    }
}

void DBManager::initializeLastId() {
    const char* sql = "SELECT COALESCE(MAX(_id), 0) FROM message";

    sqlite3_stmt* statement = nullptr;

    if (sqlite3_prepare_v2(db, sql, -1, &statement, nullptr) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }

    if (sqlite3_step(statement) == SQLITE_ROW) {
        lastProcessedId = sqlite3_column_int64(statement, 0);
    }

    sqlite3_finalize(statement);
}

std::string getTextColumn(sqlite3_stmt* statement, int column) {
    const unsigned char* value =
            sqlite3_column_text(statement, column);

    if (value == nullptr) {
        return {};
    }

    return reinterpret_cast<const char*>(value);
}

std::vector<WhatsAppMessage> DBManager::findMessagesAfter() {
    const char* sql = R"(
        SELECT
            _id,
            text_data,
            timestamp,
            from_me,
            key_id
        FROM message
        WHERE _id > ?
        ORDER BY _id ASC
    )";

    sqlite3_stmt* statement = nullptr;

    int result = sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);

    if (result != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }

    sqlite3_bind_int64(statement, 1, lastProcessedId);

    std::vector<WhatsAppMessage> messages;

    while (sqlite3_step(statement) == SQLITE_ROW) {
        auto id = sqlite3_column_int64(statement, 0);

        WhatsAppMessage message{
                .id = id,
                .text = getTextColumn(statement, 1),
                .timestamp = sqlite3_column_int64(statement, 2),
                .fromMe = sqlite3_column_int(statement, 3) != 0,
                .remoteId = getTextColumn(statement, 4)
        };

        messages.push_back(std::move(message));



        lastProcessedId = id;
    }
    sqlite3_finalize(statement);
    return messages;
}