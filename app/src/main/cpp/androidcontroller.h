#pragma once

#include <string>
#include <vector>

class AndroidController {
    
public:
    std::string getLatestRawContactId() const;
    void insertContact(const std::string& name, const std::string& phoneNumber);
    static std::string executeContentCommand(const std::vector<std::string>& arguments);
    void processNewMessages(DBManager &database, RedisClient &redis);
};
