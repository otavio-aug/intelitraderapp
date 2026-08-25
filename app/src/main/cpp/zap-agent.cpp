#include <sys/inotify.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <stdexcept>
#include <thread>

#include "androidcontroller.h"
#include "dbmanager.h"
#include "redisclient.h"

int main() {
    DBManager db;
    // pega o id da ultima mensagem no banco atualmente e
    // define como lastId, em checagens futuras mensagens
    // abaixo do lastId serão ignoradas
    db.initializeLastId();

    RedisClient messagePublisher;
    RedisClient contactConsumer;

    AndroidController androidController;

    std::thread contactThread([&contactConsumer, &androidController] {
        contactConsumer.listenForContactCommands([&androidController](const ContactCommand& command) {
            androidController.insertContact(command.name, command.number);
        });
    });

    contactThread.detach();

    std::cout << "Starting inotify..." << std::endl;
    int inotifyFd = inotify_init1(IN_CLOEXEC);
    if (inotifyFd == -1) {
        throw std::runtime_error("Error while starting inotify: " + std::string(std::strerror(errno)));
    }

    int watchFd = inotify_add_watch(inotifyFd, WHATSAPP_DB_FOLDER_DIR, IN_MODIFY);

    if (watchFd == -1) {
        std::string err = std::strerror(errno);
        close(inotifyFd);

        throw std::runtime_error("Error while trying to watch directory: " + err);
    }
    alignas(inotify_event) char buffer[4096];

    std::cout << "Adding watch to: " << WHATSAPP_DB_FOLDER_DIR << std::endl;

    while (true) {
        ssize_t bytesRead = read(inotifyFd, buffer, sizeof(buffer));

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
                    // a provavel causa será que a inserção da nova mensagem ainda não foi
                    // commitada e ainda está somente no WAL uma vez que monitoramos este
                    // arquivo quando a mudança for commitada outro evento será disparado
                    // e a função chamada novamente, neste deverá seguir o fluxo conforme
                    // o esperado, apontando a nova coluna na tabela (database
                    // msgstore.db) e registrando uma nova mensagem
                    androidController.processNewMessages(db, messagePublisher);
                }
            }

            position += sizeof(inotify_event) + event->len;
        }
    }
    inotify_rm_watch(inotifyFd, watchFd);
    close(inotifyFd);
    return 0;
}
