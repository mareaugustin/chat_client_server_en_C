/*
 * server.c - Version 1 : Serveur simple echo
 * Accepte une connexion client, reçoit des messages et les renvoie (echo)
 * Se termine quand le client envoie '/quit'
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
    int server_fd, client_fd;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);
    char buffer[BUFFER_SIZE];
    int port;

    /* Vérification des arguments */
    if (argc != 2) {
        printf("Usage: %s <port>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    port = atoi(argv[1]);

    /* Création de la socket serveur (TCP) */
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("Erreur création socket");
        exit(EXIT_FAILURE);
    }

    /* Option pour réutiliser l'adresse immédiatement */
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    /* Configuration de l'adresse serveur */
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family      = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;  /* Écoute sur toutes les interfaces */
    server_addr.sin_port        = htons(port);

    /* Liaison de la socket à l'adresse */
    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("Erreur bind");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    /* Mise en écoute (max 1 connexion en attente) */
    if (listen(server_fd, 1) < 0) {
        perror("Erreur listen");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    printf("[Serveur] En écoute sur le port %d...\n", port);

    /* Acceptation de la connexion client */
    client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
    if (client_fd < 0) {
        perror("Erreur accept");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    printf("[Serveur] Client connecté depuis %s\n",
           inet_ntoa(client_addr.sin_addr));

    /* Boucle de réception/envoi (echo) */
    while (1) {
        memset(buffer, 0, BUFFER_SIZE);

        /* Réception du message client */
        int bytes_received = recv(client_fd, buffer, BUFFER_SIZE - 1, 0);
        if (bytes_received <= 0) {
            printf("[Serveur] Client déconnecté.\n");
            break;
        }

        /* Suppression du retour à la ligne éventuel */
        buffer[strcspn(buffer, "\n")] = '\0';

        printf("[Serveur] Reçu : %s\n", buffer);

        /* Vérification si le client veut quitter */
        if (strcmp(buffer, "/quit") == 0) {
            printf("[Serveur] Le client a demandé la déconnexion.\n");
            send(client_fd, "/quit", 5, 0);
            break;
        }

        /* Renvoi du message au client (echo) */
        send(client_fd, buffer, strlen(buffer), 0);
    }

    /* Fermeture propre des sockets */
    close(client_fd);
    close(server_fd);
    printf("[Serveur] Sockets fermées. Au revoir.\n");

    return 0;
}
