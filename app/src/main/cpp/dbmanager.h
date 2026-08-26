#pragma once

#include "definitions.h"
#include "libs/sqlite3.h"

class DBManager {
   private:
    sqlite3* db = nullptr;
    sqlite3_int64 lastProcessedId = 0;

   public:
    DBManager();
    ~DBManager();

    void initializeLastId();
    [[nodiscard]]
    std::vector<WhatsAppMessage> findMessagesAfter();

    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;
};
