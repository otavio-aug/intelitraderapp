#include <stdexcept>
#include <string>
#include <unistd.h>
#include <sys/wait.h>
#include <iostream>


#include "androidcontroller.h"
#include "dbmanager.h"
#include "redisclient.h"

std::string AndroidController::executeContentCommand(const std::vector<std::string>& arguments) {
    int outputPipe[2];

    if (pipe(outputPipe) == -1) {
        throw std::runtime_error(
                "Pipe error: " +
                std::string(std::strerror(errno))
        );
    }

    pid_t pid = fork();

    if (pid == -1) {
        close(outputPipe[0]);
        close(outputPipe[1]);

        throw std::runtime_error(
                "Cannot create process."
        );
    }

    if (pid == 0) {
        close(outputPipe[0]);

        dup2(outputPipe[1], STDOUT_FILENO);
        dup2(outputPipe[1], STDERR_FILENO);

        close(outputPipe[1]);

        std::vector<char*> argv;
        argv.reserve(arguments.size() + 2);

        argv.push_back(
                const_cast<char*>("/system/bin/content")
        );

        for (const auto& argument : arguments) {
            argv.push_back(
                    const_cast<char*>(argument.c_str())
            );
        }

        argv.push_back(nullptr);
        execv("/system/bin/content", argv.data());
        _exit(127);
    }

    close(outputPipe[1]);
    std::string output;
    char buffer[512];

    while (true) {
        ssize_t bytesRead = read(
                outputPipe[0],
                buffer,
                sizeof(buffer)
        );

        if (bytesRead > 0) {
            output.append(buffer, bytesRead);
            continue;
        }

        if (bytesRead == -1 && errno == EINTR) {
            continue;
        }

        break;
    }

    close(outputPipe[0]);

    int status = 0;
    waitpid(pid, &status, 0);

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        throw std::runtime_error(
                "Content failed: " + output
        );
    }

    return output;
}

std::string AndroidController::getLatestRawContactId() const {
    std::string output = executeContentCommand({"query",
                                                "--uri",
                                                "content://com.android.contacts/raw_contacts",
                                                "--projection",
                                                "_id",
                                                "--sort",
                                                "_id DESC"});

    constexpr const char* marker = "_id=";

    std::size_t start = output.find(marker);

    if (start == std::string::npos) {
        throw std::runtime_error(output);
    }

    start += std::strlen(marker);

    std::size_t end = output.find_first_not_of(
            "0123456789",
            start
    );

    std::string id = output.substr(
            start,
            end - start
    );

    if (id.empty()) {
        throw std::runtime_error(output);
    }

    return id;
}

void AndroidController::insertContact(const std::string& name, const std::string& number) {
    // os dados vindo do redis não são tratados, isso aqui pode gerar falhas de segurança extremamente graves
    if (name.empty() || number.empty()) {
        throw std::invalid_argument(
                "No number or name."
        );
    }
    executeContentCommand({"insert",
                           "--uri",
                           "content://com.android.contacts/raw_contacts",
                           "--bind",
                           "account_type:n:",
                           "--bind",
                           "account_name:n:"});

    std::string rawContactId = this->getLatestRawContactId();

    //insert name
    executeContentCommand({"insert",
                           "--uri",
                           "content://com.android.contacts/data",
                           "--bind",
                           "raw_contact_id:l:" + rawContactId,
                           "--bind",
                           "mimetype:s:vnd.android.cursor.item/name",
                           "--bind",
                           "data1:s:" + name});
    //insert number
    executeContentCommand({"insert",
                           "--uri",
                           "content://com.android.contacts/data",
                           "--bind",
                           "raw_contact_id:l:" + rawContactId,
                           "--bind",
                           "mimetype:s:vnd.android.cursor.item/phone_v2",
                           "--bind",
                           "data1:s:" + number,
                           "--bind",
                           "data2:i:2"});

    std::cout << "New contact: " << name << " - " << number << std::endl;
}

void AndroidController::processNewMessages(DBManager &database, RedisClient &redis) {
  auto messages = database.findMessagesAfter();

  for (const auto &message : messages) {
    redis.publishMessage(message);
  }
}