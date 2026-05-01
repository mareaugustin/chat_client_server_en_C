/*
 * server.c - Version 2 : Serveur multi-client
 * Gère jusqu'à 20 connexions simultanées avec select()
 * Renvoie l'écho à chaque client individuellement
 * Refuse la 21ème connexion
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUFFER_SIZE  1024
#define MAX_CLIENTS  20

int main(int argc, char *argv[]) {
    int server_fd;
    int client_fds[MAX_CLIENTS];  /* Tableau des sockets clients */
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);
    char buffer[BUFFER_SIZE];
    int port;
    int i;

    /* Vérification des arguments */
    if (argc != 2) {
        printf("Usage: %s <port>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    port = atoi(argv[1]);

    /* Initialisation du tableau de clients à -1 (vide) */
    for (i = 0; i < MAX_CLIENTS; i++) {
        client_fds[i] = -1;
    }

    /* Création de la socket serveur */
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("Erreur création socket");
        exit(EXIT_FAILURE);
    }

    /* Réutilisation de l'adresse */
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    /* Configuration de l'adresse */
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family      = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port        = htons(port);

    /* Bind */
    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("Erreur bind");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    /* Listen */
    if (listen(server_fd, 5) < 0) {
        perror("Erreur listen");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    printf("[Serveur] En écoute sur le port %d (max %d clients)...\n",
           port, MAX_CLIENTS);

    /* Boucle principale avec select() */
    while (1) {
        fd_set read_fds;
        int max_fd = server_fd;

        /* Réinitialisation du set de descripteurs */
        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);  /* Surveille le serveur */

        /* Ajout des clients actifs */
        for (i = 0; i < MAX_CLIENTS; i++) {
            if (client_fds[i] != -1) {
                FD_SET(client_fds[i], &read_fds);
                if (client_fds[i] > max_fd) {
                    max_fd = client_fds[i];
                }
            }
        }

        /* Attente d'activité */
        int activity = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
        if (activity < 0) {
            perror("Erreur select");
            break;
        }

        /* === Nouvelle connexion entrante === */
        if (FD_ISSET(server_fd, &read_fds)) {
            int new_fd = accept(server_fd,
                                (struct sockaddr *)&client_addr,
                                &client_len);
            if (new_fd < 0) {
                perror("Erreur accept");
                continue;
            }

            /* Cherche un slot libre */
            int slot = -1;
            for (i = 0; i < MAX_CLIENTS; i++) {
                if (client_fds[i] == -1) {
                    slot = i;
                    break;
                }
            }

            if (slot == -1) {
                /* Serveur plein : on refuse et on informe le client */
                printf("[Serveur] Connexion refusée (serveur plein)\n");
                char *msg = "Server cannot accept incoming connections anymore. "
                            "Try again later.\n";
                send(new_fd, msg, strlen(msg), 0);
                close(new_fd);
            } else {
                client_fds[slot] = new_fd;
                printf("[Serveur] Nouveau client [slot %d] depuis %s\n",
                       slot, inet_ntoa(client_addr.sin_addr));
            }
        }

        /* === Traitement des messages des clients === */
        for (i = 0; i < MAX_CLIENTS; i++) {
            if (client_fds[i] == -1) continue;

            if (FD_ISSET(client_fds[i], &read_fds)) {
                memset(buffer, 0, BUFFER_SIZE);
                int bytes = recv(client_fds[i], buffer, BUFFER_SIZE - 1, 0);

                if (bytes <= 0) {
                    /* Client déconnecté */
                    printf("[Serveur] Client [slot %d] déconnecté.\n", i);
                    close(client_fds[i]);
                    client_fds[i] = -1;
                    continue;
                }

                buffer[strcspn(buffer, "\n")] = '\0';
                printf("[Serveur] Client [slot %d] : %s\n", i, buffer);

                if (strcmp(buffer, "/quit") == 0) {
                    /* Client quitte proprement */
                    char *msg = "[Server] : You will be terminated\nConnection terminated\n";
                    send(client_fds[i], msg, strlen(msg), 0);
                    close(client_fds[i]);
                    client_fds[i] = -1;
                    printf("[Serveur] Client [slot %d] a quitté.\n", i);
                } else {
                    /* Echo au même client */
                    char response[BUFFER_SIZE + 20];
                    snprintf(response, sizeof(response), "[Server] : %s", buffer);
                    send(client_fds[i], response, strlen(response), 0);
                }
            }
        }
    }

    /* Fermeture propre */
    for (i = 0; i < MAX_CLIENTS; i++) {
        if (client_fds[i] != -1) close(client_fds[i]);
    }
    close(server_fd);

    return 0;
}
