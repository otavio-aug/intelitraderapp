#include <sys/inotify.h>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <cerrno>

#include "dbmanager.h"
#include "redisclient.h"

inline constexpr const char* WAL_FILENAME = "msgstore.db-wal";

void processNewMessages(
        DBManager& database,
        RedisClient& redis
);

int main() {
    DBManager db;
    db.initializeLastId(); // pega o id da ultima mensagem no banco atualmente e define como lastId, em checagens futuras mensagens abaixo do lastId serão ignoradas

    RedisClient redisClient;

    std::cout << "Trying to start inotify..." << std::endl;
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
                    processNewMessages(db, redisClient);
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
        std::cout << "publicando a mensagem " << message.text << std::endl;
    }
}