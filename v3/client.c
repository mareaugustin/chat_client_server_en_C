/*
 * client.c - Version 2 : Client multi-thread
 * Utilise des threads pour envoyer et recevoir simultanément
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUFFER_SIZE 1024

int sock_fd;           /* Socket globale (partagée entre threads) */
int running = 1;       /* Flag pour arrêter les threads */

/* Thread de réception : lit les messages du serveur */
void *receive_thread(void *arg) {
    (void)arg;
    char buffer[BUFFER_SIZE];

    while (running) {
        memset(buffer, 0, BUFFER_SIZE);
        int bytes = recv(sock_fd, buffer, BUFFER_SIZE - 1, 0);

        if (bytes <= 0) {
            if (running) printf("\n[Client] Connexion perdue.\n");
            running = 0;
            break;
        }

        printf("\n%s\n> ", buffer);
        fflush(stdout);

        /* Détection déconnexion forcée */
        if (strstr(buffer, "Connection terminated") != NULL) {
            running = 0;
            break;
        }
        /* Serveur plein */
        if (strstr(buffer, "Server cannot accept") != NULL) {
            running = 0;
            break;
        }
    }

    return NULL;
}

int main(int argc, char *argv[]) {
    struct sockaddr_in server_addr;
    char input[BUFFER_SIZE];
    pthread_t recv_tid;
    int port;

    if (argc != 3) {
        printf("Usage: %s <port> <adresse_IP>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    port = atoi(argv[1]);

    /* Création socket */
    sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("Erreur socket");
        exit(EXIT_FAILURE);
    }

    /* Configuration serveur */
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(port);

    if (inet_pton(AF_INET, argv[2], &server_addr.sin_addr) <= 0) {
        perror("IP invalide");
        close(sock_fd);
        exit(EXIT_FAILURE);
    }

    /* Connexion */
    if (connect(sock_fd, (struct sockaddr *)&server_addr,
                sizeof(server_addr)) < 0) {
        perror("Erreur connexion");
        close(sock_fd);
        exit(EXIT_FAILURE);
    }

    printf("[Client] Connecté au serveur %s:%d\n", argv[2], port);

    /* Démarrage thread réception */
    pthread_create(&recv_tid, NULL, receive_thread, NULL);

    /* Boucle d'envoi */
    while (running) {
        printf("> ");
        fflush(stdout);

        if (fgets(input, BUFFER_SIZE, stdin) == NULL) break;
        input[strcspn(input, "\n")] = '\0';

        if (strlen(input) == 0) continue;

        send(sock_fd, input, strlen(input), 0);

        if (strcmp(input, "/quit") == 0) {
            /* Attendre la réponse du serveur */
            sleep(1);
            running = 0;
            break;
        }
    }

    running = 0;
    pthread_join(recv_tid, NULL);
    close(sock_fd);
    printf("[Client] Déconnecté.\n");

    return 0;
}
