/*
 * client.c - Version 4 : Client Chat
 * Thread réception + boucle d'envoi
 * Affiche l'aide avec /help
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUFFER_SIZE 4096

int sock_fd;
volatile int running = 1;

void *receive_thread(void *arg) {
    (void)arg;
    char buffer[BUFFER_SIZE];

    while (running) {
        memset(buffer, 0, BUFFER_SIZE);
        int bytes = recv(sock_fd, buffer, BUFFER_SIZE - 1, 0);

        if (bytes <= 0) {
            if (running) printf("\n[Client] Connexion fermée par le serveur.\n");
            running = 0;
            break;
        }

        printf("\r%s\n> ", buffer);
        fflush(stdout);

        if (strstr(buffer, "Connection terminated") != NULL) {
            running = 0;
            break;
        }
        if (strstr(buffer, "Server cannot accept") != NULL) {
            running = 0;
            break;
        }
    }

    return NULL;
}

void print_help(void) {
    printf("\n=== Commandes disponibles ===\n");
    printf("  /nick <pseudo>         - Changer de pseudo\n");
    printf("  /who                   - Liste des connectés\n");
    printf("  /whois <pseudo>        - Infos sur un utilisateur\n");
    printf("  /msg <pseudo> <texte>  - Message privé\n");
    printf("  /create <salon>        - Créer un salon\n");
    printf("  /join <salon>          - Rejoindre un salon\n");
    printf("  /leave                 - Quitter le salon actuel\n");
    printf("  /quit                  - Se déconnecter\n");
    printf("  <texte>                - Message à tous (broadcast)\n");
    printf("=============================\n\n");
}

int main(int argc, char *argv[]) {
    struct sockaddr_in server_addr;
    char input[BUFFER_SIZE];
    pthread_t recv_tid;

    if (argc != 3) {
        printf("Usage: %s <port> <adresse_IP>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    sock_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd < 0) { perror("socket"); exit(EXIT_FAILURE); }

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(atoi(argv[1]));

    if (inet_pton(AF_INET, argv[2], &server_addr.sin_addr) <= 0) {
        perror("IP invalide"); close(sock_fd); exit(EXIT_FAILURE);
    }

    if (connect(sock_fd, (struct sockaddr *)&server_addr,
                sizeof(server_addr)) < 0) {
        perror("Connexion échouée"); close(sock_fd); exit(EXIT_FAILURE);
    }

    printf("=== Client Chat - Connecté à %s:%s ===\n",
           argv[2], argv[1]);
    printf("Tapez /help pour la liste des commandes.\n\n");

    pthread_create(&recv_tid, NULL, receive_thread, NULL);

    while (running) {
        printf("> ");
        fflush(stdout);

        if (fgets(input, BUFFER_SIZE, stdin) == NULL) break;
        input[strcspn(input, "\n")] = '\0';

        if (strlen(input) == 0) continue;

        /* Commande locale */
        if (strcmp(input, "/help") == 0) {
            print_help();
            continue;
        }

        send(sock_fd, input, strlen(input), 0);

        if (strcmp(input, "/quit") == 0) {
            sleep(1);
            running = 0;
            break;
        }
    }

    running = 0;
    pthread_join(recv_tid, NULL);
    close(sock_fd);
    printf("[Client] Déconnecté. Au revoir !\n");
    return 0;
}
