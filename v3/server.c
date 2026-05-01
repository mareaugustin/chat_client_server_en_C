/*
 * server.c - Version 3 : Gestion des utilisateurs
 * Commandes : /nick, /who, /whois
 * Le serveur garde son rôle d'écho en plus
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "common.h"

/* Tableau global des clients */
Client clients[MAX_CLIENTS];

/* Initialise tous les slots clients */
void init_clients(void) {
    int i;
    for (i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd         = -1;
        clients[i].active     = 0;
        clients[i].socket_num = i;
        snprintf(clients[i].pseudo, PSEUDO_SIZE, "User%d", i);
    }
}

/* Trouve un slot libre, retourne -1 si plein */
int find_free_slot(void) {
    int i;
    for (i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) return i;
    }
    return -1;
}

/* Envoie un message à un client donné */
void send_to_client(int slot, const char *msg) {
    if (clients[slot].active && clients[slot].fd != -1) {
        send(clients[slot].fd, msg, strlen(msg), 0);
    }
}

/* Vérifie si un pseudo est déjà utilisé */
int pseudo_exists(const char *pseudo, int exclude_slot) {
    int i;
    for (i = 0; i < MAX_CLIENTS; i++) {
        if (i == exclude_slot) continue;
        if (clients[i].active &&
            strcmp(clients[i].pseudo, pseudo) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Gestion commande /nick */
void cmd_nick(int slot, const char *args) {
    char response[BUFFER_SIZE];
    char new_pseudo[PSEUDO_SIZE];

    /* Extraction du pseudo depuis "/nick MonPseudo" */
    if (sscanf(args, "%31s", new_pseudo) != 1) {
        send_to_client(slot,
            "[Serveur] Usage : /nick <pseudo>\n");
        return;
    }

    if (pseudo_exists(new_pseudo, slot)) {
        snprintf(response, sizeof(response),
            "[Serveur] Le pseudo '%s' est déjà utilisé.\n",
            new_pseudo);
        send_to_client(slot, response);
        return;
    }

    snprintf(response, sizeof(response),
        "[Serveur] Votre pseudo est maintenant '%s'.\n",
        new_pseudo);
    printf("[Serveur] Client [slot %d] : '%s' -> '%s'\n",
           slot, clients[slot].pseudo, new_pseudo);

    strncpy(clients[slot].pseudo, new_pseudo, PSEUDO_SIZE - 1);
    send_to_client(slot, response);
}

/* Gestion commande /who */
void cmd_who(int slot) {
    char response[BUFFER_SIZE * 2];
    char line[128];
    int i;

    snprintf(response, sizeof(response),
             "[Serveur] Utilisateurs connectés :\n");

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) {
            snprintf(line, sizeof(line),
                "  [%d] %s\n", i, clients[i].pseudo);
            strncat(response, line,
                    sizeof(response) - strlen(response) - 1);
        }
    }

    send_to_client(slot, response);
}

/* Gestion commande /whois */
void cmd_whois(int slot, const char *args) {
    char target[PSEUDO_SIZE];
    char response[BUFFER_SIZE];
    int i, found = 0;

    if (sscanf(args, "%31s", target) != 1) {
        send_to_client(slot,
            "[Serveur] Usage : /whois <pseudo>\n");
        return;
    }

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active &&
            strcmp(clients[i].pseudo, target) == 0) {
            snprintf(response, sizeof(response),
                "[Serveur] Infos sur '%s' : socket fd=%d, slot=%d\n",
                clients[i].pseudo,
                clients[i].fd,
                clients[i].socket_num);
            send_to_client(slot, response);
            found = 1;
            break;
        }
    }

    if (!found) {
        snprintf(response, sizeof(response),
            "[Serveur] Utilisateur '%s' introuvable.\n", target);
        send_to_client(slot, response);
    }
}

/* Traite un message reçu d'un client */
void handle_message(int slot, char *buffer) {
    char response[BUFFER_SIZE];

    /* /nick <pseudo> */
    if (strncmp(buffer, "/nick ", 6) == 0) {
        cmd_nick(slot, buffer + 6);
    }
    /* /who */
    else if (strcmp(buffer, "/who") == 0) {
        cmd_who(slot);
    }
    /* /whois <pseudo> */
    else if (strncmp(buffer, "/whois ", 7) == 0) {
        cmd_whois(slot, buffer + 7);
    }
    /* /quit */
    else if (strcmp(buffer, "/quit") == 0) {
        char *msg =
            "[Server] : You will be terminated\nConnection terminated\n";
        send_to_client(slot, msg);
        close(clients[slot].fd);
        clients[slot].fd     = -1;
        clients[slot].active = 0;
        printf("[Serveur] Client [slot %d] '%s' a quitté.\n",
               slot, clients[slot].pseudo);
    }
    /* Message normal : écho */
    else {
        snprintf(response, sizeof(response),
            "[Server] : %s", buffer);
        send_to_client(slot, response);
    }
}

int main(int argc, char *argv[]) {
    int server_fd;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(client_addr);
    char buffer[BUFFER_SIZE];
    int port, i;

    if (argc != 2) {
        printf("Usage: %s <port>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    port = atoi(argv[1]);
    init_clients();

    /* Création socket serveur */
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) { perror("socket"); exit(EXIT_FAILURE); }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family      = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port        = htons(port);

    if (bind(server_fd, (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0) {
        perror("bind");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen");
        close(server_fd);
        exit(EXIT_FAILURE);
    }

    printf("[Serveur V3] En écoute sur le port %d...\n", port);
    printf("Commandes disponibles : /nick, /who, /whois, /quit\n");

    /* Boucle principale */
    while (1) {
        fd_set read_fds;
        int max_fd = server_fd;

        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);

        for (i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].active) {
                FD_SET(clients[i].fd, &read_fds);
                if (clients[i].fd > max_fd) max_fd = clients[i].fd;
            }
        }

        int activity = select(max_fd + 1, &read_fds, NULL, NULL, NULL);
        if (activity < 0) { perror("select"); break; }

        /* Nouvelle connexion */
        if (FD_ISSET(server_fd, &read_fds)) {
            int new_fd = accept(server_fd,
                                (struct sockaddr *)&client_addr,
                                &client_len);
            if (new_fd < 0) { perror("accept"); continue; }

            int slot = find_free_slot();
            if (slot == -1) {
                char *msg =
                    "Server cannot accept incoming connections anymore."
                    " Try again later.\n";
                send(new_fd, msg, strlen(msg), 0);
                close(new_fd);
            } else {
                clients[slot].fd     = new_fd;
                clients[slot].active = 1;
                printf("[Serveur] Nouveau client [slot %d]\n", slot);

                char welcome[BUFFER_SIZE];
                snprintf(welcome, sizeof(welcome),
                    "[Serveur] Bienvenue ! Identifiez-vous avec "
                    "/nick <votre_pseudo>\n");
                send_to_client(slot, welcome);
            }
        }

        /* Messages des clients */
        for (i = 0; i < MAX_CLIENTS; i++) {
            if (!clients[i].active) continue;

            if (FD_ISSET(clients[i].fd, &read_fds)) {
                memset(buffer, 0, BUFFER_SIZE);
                int bytes = recv(clients[i].fd, buffer,
                                 BUFFER_SIZE - 1, 0);

                if (bytes <= 0) {
                    printf("[Serveur] Client [slot %d] '%s' perdu.\n",
                           i, clients[i].pseudo);
                    close(clients[i].fd);
                    clients[i].fd     = -1;
                    clients[i].active = 0;
                    continue;
                }

                buffer[strcspn(buffer, "\n")] = '\0';
                printf("[Serveur] [%s] : %s\n",
                       clients[i].pseudo, buffer);
                handle_message(i, buffer);
            }
        }
    }

    /* Nettoyage */
    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) close(clients[i].fd);
    }
    close(server_fd);
    return 0;
}
