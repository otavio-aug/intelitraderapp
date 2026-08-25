#include <sys/inotify.h>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <cerrno>
#include <thread>
#include <sys/wait.h>

#include "dbmanager.h"
#include "redisclient.h"

inline constexpr const char* WAL_FILENAME = "msgstore.db-wal";

void processNewMessages(
        DBManager& database,
        RedisClient& redis
);

void insertAndroidContact(
        const std::string& name,
        const std::string& number
);

std::string executeContentCommand(
        const std::vector<std::string>& arguments
);

std::string getLatestRawContactId();

int main() {
    DBManager db;
    db.initializeLastId(); // pega o id da ultima mensagem no banco atualmente e define como lastId, em checagens futuras mensagens abaixo do lastId serão ignoradas

    RedisClient messagePublisher;
    RedisClient contactConsumer;

    std::thread contactThread([&contactConsumer] {
        contactConsumer.listenForContactCommands(
                [](const ContactCommand& command) {
                    insertAndroidContact(
                            command.name,
                            command.number
                    );

                }
                );
    });

    contactThread.detach();

    std::cout << "Starting inotify..." << std::endl;
    int inotifyFd = inotify_init1(IN_CLOEXEC);
    if (inotifyFd == -1) {
        throw std::runtime_error(
                "Error while starting inotify: " +
                std::string(std::strerror(errno))
        );
    }

    int watchFd = inotify_add_watch(inotifyFd, WHATSAPP_DB_FOLDER_DIR, IN_MODIFY);

    if (watchFd == -1) {
        std::string err = std::strerror(errno);
        close(inotifyFd);

        throw std::runtime_error(
                "Error while trying to watch directory: " + err
        );
    }
    alignas(inotify_event)
    char buffer[4096];

    std::cout << "Adding watch to: "
              << WHATSAPP_DB_FOLDER_DIR
              << std::endl;

    while (true) {
        ssize_t bytesRead = read(
                inotifyFd,
                buffer,
                sizeof(buffer)
        );

        if (bytesRead == -1) {
            if (errno == EINTR) {
                continue;
            }

            break;
        }

        char* position = buffer;
        char* end = buffer + bytesRead;

        while (position < end) {
            auto* event = reinterpret_cast<inotify_event*>(position);
            if (event->len > 0 && WAL_FILENAME == std::string(event->name)) {
                if (event->mask & IN_MODIFY) {
                    // algumas buscas podem não gerar retorno imediato
                    // a provavel causa será que a inserção da nova mensagem ainda não foi commitada e ainda está somente no WAL
                    // uma vez que monitoramos este arquivo
                    // quando a mudança for commitada outro evento será disparado e a função chamada novamente, neste deverá seguir o fluxo
                    // conforme o esperado, apontando a nova coluna na tabela (database msgstore.db) e registrando uma nova mensagem
                    processNewMessages(db, messagePublisher);
                }
            }

            position += sizeof(inotify_event) + event->len;
        }
    }
    inotify_rm_watch(inotifyFd, watchFd);
    close(inotifyFd);
    return 0;
}

void processNewMessages(DBManager& database, RedisClient& redis) {
    auto messages = database.findMessagesAfter();

    for (const auto& message : messages) {
        redis.publishMessage(message);
    }
}

void insertAndroidContact(const std::string& name, const std::string& number) {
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

    std::string rawContactId = getLatestRawContactId();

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

std::string executeContentCommand(const std::vector<std::string>& arguments) {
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

std::string getLatestRawContactId() {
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