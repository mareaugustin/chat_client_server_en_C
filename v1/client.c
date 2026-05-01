/*
 * client.c - Version 1 : Client simple
 * Se connecte au serveur, envoie des messages, reçoit l'écho
 * Se déconnecte avec '/quit'
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUFFER_SIZE 1024

int main(int argc, char *argv[]) {
    int sock_fd;
    struct sockaddr_in server_addr;
    char buffer[BUFFER_SIZE];
    char input[BUFFER_SIZE];
    int port;

    /* Vérification des arguments */
    if (argc != 3) {
        printf("Usage: %s <port> <adresse_IP>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    port = atoi(argv[1]);

    /* Création de la socket client */
    sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("Erreur création socket");
        exit(EXIT_FAILURE);
    }

    /* Configuration de l'adresse du serveur */
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(port);

    /* Conversion de l'adresse IP */
    if (inet_pton(AF_INET, argv[2], &server_addr.sin_addr) <= 0) {
        perror("Adresse IP invalide");
        close(sock_fd);
        exit(EXIT_FAILURE);
    }

    /* Connexion au serveur */
    if (connect(sock_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("Erreur connexion");
        close(sock_fd);
        exit(EXIT_FAILURE);
    }

    printf("[Client] Connecté au serveur %s:%d\n", argv[2], port);
    printf("[Client] Tapez vos messages (ou '/quit' pour quitter) :\n");

    /* Boucle de saisie et envoi */
    while (1) {
        printf("> ");
        fflush(stdout);

        /* Lecture de l'entrée utilisateur */
        if (fgets(input, BUFFER_SIZE, stdin) == NULL) break;

        /* Suppression du retour à la ligne */
        input[strcspn(input, "\n")] = '\0';

        /* Envoi du message au serveur */
        send(sock_fd, input, strlen(input), 0);

        /* Réception de la réponse */
        memset(buffer, 0, BUFFER_SIZE);
        int bytes_received = recv(sock_fd, buffer, BUFFER_SIZE - 1, 0);
        if (bytes_received <= 0) {
            printf("[Client] Connexion perdue.\n");
            break;
        }

        /* Si le serveur confirme /quit */
        if (strcmp(buffer, "/quit") == 0) {
            printf("[Client] Connexion terminée.\n");
            break;
        }

        printf("[Serveur] : %s\n", buffer);
    }

    /* Fermeture propre de la socket */
    close(sock_fd);
    printf("[Client] Socket fermée. Au revoir.\n");

    return 0;
}
