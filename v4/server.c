/*
 * server.c - Version 4 : Application de Chat complète
 * Fonctionnalités :
 *   /nick <pseudo>    - Changer de pseudo
 *   /who              - Liste des connectés
 *   /whois <pseudo>   - Info sur un utilisateur
 *   /msg <pseudo> <message> - Message privé (unicast)
 *   /broadcast <msg>  - Message à tous (ou message simple)
 *   /create <salon>   - Créer un salon
 *   /join <salon>     - Rejoindre un salon
 *   /leave            - Quitter le salon actuel
 *   /quit             - Se déconnecter
 *   Message sans commande = broadcast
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

Client clients[MAX_CLIENTS];
Room   rooms[MAX_ROOMS];

/* ===== Utilitaires ===== */

void init_all(void) {
    int i, j;
    for (i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd         = -1;
        clients[i].active     = 0;
        clients[i].socket_num = i;
        clients[i].room_id    = -1;
        snprintf(clients[i].pseudo, PSEUDO_SIZE, "User%d", i);
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        rooms[i].active       = 0;
        rooms[i].member_count = 0;
        for (j = 0; j < MAX_ROOM_MEMBERS; j++) {
            rooms[i].members[j] = -1;
        }
    }
}

void send_to_client(int slot, const char *msg) {
    if (slot >= 0 && clients[slot].active)
        send(clients[slot].fd, msg, strlen(msg), 0);
}

int find_free_slot(void) {
    int i;
    for (i = 0; i < MAX_CLIENTS; i++)
        if (!clients[i].active) return i;
    return -1;
}

int find_client_by_pseudo(const char *pseudo) {
    int i;
    for (i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].active &&
            strcmp(clients[i].pseudo, pseudo) == 0)
            return i;
    return -1;
}

int pseudo_exists(const char *pseudo, int exclude) {
    return find_client_by_pseudo(pseudo) != -1 &&
           find_client_by_pseudo(pseudo) != exclude;
}

int find_room_by_name(const char *name) {
    int i;
    for (i = 0; i < MAX_ROOMS; i++)
        if (rooms[i].active &&
            strcmp(rooms[i].name, name) == 0)
            return i;
    return -1;
}

int find_free_room(void) {
    int i;
    for (i = 0; i < MAX_ROOMS; i++)
        if (!rooms[i].active) return i;
    return -1;
}

/* ===== Commandes ===== */

void cmd_nick(int slot, const char *args) {
    char new_pseudo[PSEUDO_SIZE];
    char response[BUFFER_SIZE];

    if (sscanf(args, "%31s", new_pseudo) != 1) {
        send_to_client(slot, "[Serveur] Usage: /nick <pseudo>\n");
        return;
    }

    /* Vérification si pseudo déjà pris */
    int other = find_client_by_pseudo(new_pseudo);
    if (other != -1 && other != slot) {
        snprintf(response, sizeof(response),
            "[Serveur] Le pseudo '%s' est déjà utilisé.\n",
            new_pseudo);
        send_to_client(slot, response);
        return;
    }

    printf("[Serveur] '%s' -> '%s'\n",
           clients[slot].pseudo, new_pseudo);
    strncpy(clients[slot].pseudo, new_pseudo, PSEUDO_SIZE - 1);

    snprintf(response, sizeof(response),
        "[Serveur] Votre pseudo est maintenant '%s'.\n",
        new_pseudo);
    send_to_client(slot, response);
}

void cmd_who(int slot) {
    char response[BUFFER_SIZE * 2] =
        "[Serveur] Utilisateurs connectés :\n";
    char line[128];
    int i;

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) {
            if (clients[i].room_id != -1) {
                snprintf(line, sizeof(line),
                    "  %s (dans salon '%s')\n",
                    clients[i].pseudo,
                    rooms[clients[i].room_id].name);
            } else {
                snprintf(line, sizeof(line),
                    "  %s\n", clients[i].pseudo);
            }
            strncat(response, line,
                    sizeof(response) - strlen(response) - 1);
        }
    }
    send_to_client(slot, response);
}

void cmd_whois(int slot, const char *args) {
    char target[PSEUDO_SIZE];
    char response[BUFFER_SIZE];

    if (sscanf(args, "%31s", target) != 1) {
        send_to_client(slot, "[Serveur] Usage: /whois <pseudo>\n");
        return;
    }

    int t = find_client_by_pseudo(target);
    if (t == -1) {
        snprintf(response, sizeof(response),
            "[Serveur] Utilisateur '%s' introuvable.\n", target);
    } else {
        snprintf(response, sizeof(response),
            "[Serveur] Infos sur '%s':\n"
            "  Socket fd : %d\n"
            "  Slot      : %d\n"
            "  Salon     : %s\n",
            clients[t].pseudo,
            clients[t].fd,
            clients[t].socket_num,
            (clients[t].room_id != -1)
                ? rooms[clients[t].room_id].name
                : "aucun");
    }
    send_to_client(slot, response);
}

/* Message privé (unicast) */
void cmd_msg(int slot, const char *args) {
    char target[PSEUDO_SIZE];
    char message[BUFFER_SIZE];
    char response[BUFFER_SIZE];

    /* Parse "/msg <pseudo> <message>" */
    if (sscanf(args, "%31s %[^\n]", target, message) < 2) {
        send_to_client(slot,
            "[Serveur] Usage: /msg <pseudo> <message>\n");
        return;
    }

    int t = find_client_by_pseudo(target);
    if (t == -1) {
        snprintf(response, sizeof(response),
            "[Serveur] Utilisateur '%s' introuvable.\n", target);
        send_to_client(slot, response);
        return;
    }

    if (t == slot) {
        send_to_client(slot,
            "[Serveur] Vous ne pouvez pas vous écrire à vous-même.\n");
        return;
    }

    /* Envoi au destinataire */
    snprintf(response, sizeof(response),
        "[Privé de %s] : %s\n", clients[slot].pseudo, message);
    send_to_client(t, response);

    /* Confirmation à l'expéditeur */
    snprintf(response, sizeof(response),
        "[Privé à %s] : %s\n", target, message);
    send_to_client(slot, response);
}

/* Broadcast : message à tous sauf l'expéditeur */
void do_broadcast(int slot, const char *message) {
    char response[BUFFER_SIZE];
    int i;

    snprintf(response, sizeof(response),
        "[%s] : %s\n", clients[slot].pseudo, message);

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && i != slot) {
            send_to_client(i, response);
        }
    }
}

/* Créer un salon */
void cmd_create(int slot, const char *args) {
    char room_name[ROOM_NAME_SIZE];
    char response[BUFFER_SIZE];

    if (sscanf(args, "%63s", room_name) != 1) {
        send_to_client(slot,
            "[Serveur] Usage: /create <nom_salon>\n");
        return;
    }

    if (find_room_by_name(room_name) != -1) {
        snprintf(response, sizeof(response),
            "[Serveur] Le salon '%s' existe déjà.\n", room_name);
        send_to_client(slot, response);
        return;
    }

    int rid = find_free_room();
    if (rid == -1) {
        send_to_client(slot,
            "[Serveur] Nombre maximum de salons atteint.\n");
        return;
    }

    /* Création du salon */
    rooms[rid].active       = 1;
    rooms[rid].member_count = 0;
    strncpy(rooms[rid].name, room_name, ROOM_NAME_SIZE - 1);

    snprintf(response, sizeof(response),
        "[Serveur] Salon '%s' créé. Rejoignez-le avec /join %s\n",
        room_name, room_name);
    send_to_client(slot, response);
    printf("[Serveur] Salon '%s' créé par '%s'\n",
           room_name, clients[slot].pseudo);
}

/* Rejoindre un salon */
void cmd_join(int slot, const char *args) {
    char room_name[ROOM_NAME_SIZE];
    char response[BUFFER_SIZE];

    if (sscanf(args, "%63s", room_name) != 1) {
        send_to_client(slot,
            "[Serveur] Usage: /join <nom_salon>\n");
        return;
    }

    int rid = find_room_by_name(room_name);
    if (rid == -1) {
        snprintf(response, sizeof(response),
            "[Serveur] Le salon '%s' n'existe pas. "
            "Créez-le avec /create %s\n",
            room_name, room_name);
        send_to_client(slot, response);
        return;
    }

    /* Quitter le salon actuel si nécessaire */
    if (clients[slot].room_id != -1) {
        send_to_client(slot,
            "[Serveur] Vous quittez votre salon actuel.\n");
        /* On appellera cmd_leave implicitement */
    }

    /* Ajouter au salon */
    if (rooms[rid].member_count < MAX_ROOM_MEMBERS) {
        rooms[rid].members[rooms[rid].member_count++] = slot;
        clients[slot].room_id = rid;

        snprintf(response, sizeof(response),
            "[Serveur] Vous avez rejoint le salon '%s'.\n",
            room_name);
        send_to_client(slot, response);

        /* Notifier les autres membres */
        snprintf(response, sizeof(response),
            "[Salon %s] %s a rejoint le salon.\n",
            room_name, clients[slot].pseudo);
        int j;
        for (j = 0; j < rooms[rid].member_count - 1; j++) {
            send_to_client(rooms[rid].members[j], response);
        }

        printf("[Serveur] '%s' a rejoint salon '%s'\n",
               clients[slot].pseudo, room_name);
    } else {
        send_to_client(slot,
            "[Serveur] Le salon est plein.\n");
    }
}

/* Quitter le salon */
void cmd_leave(int slot) {
    char response[BUFFER_SIZE];
    int rid = clients[slot].room_id;
    int i, j;

    if (rid == -1) {
        send_to_client(slot,
            "[Serveur] Vous n'êtes dans aucun salon.\n");
        return;
    }

    char room_name[ROOM_NAME_SIZE];
    strncpy(room_name, rooms[rid].name, ROOM_NAME_SIZE - 1);

    /* Notifier les autres membres */
    snprintf(response, sizeof(response),
        "[Salon %s] %s a quitté le salon.\n",
        room_name, clients[slot].pseudo);

    /* Retirer le membre du salon */
    for (i = 0; i < rooms[rid].member_count; i++) {
        if (rooms[rid].members[i] == slot) {
            /* Décaler les membres */
            for (j = i; j < rooms[rid].member_count - 1; j++) {
                rooms[rid].members[j] = rooms[rid].members[j + 1];
            }
            rooms[rid].member_count--;
            break;
        }
    }
    clients[slot].room_id = -1;

    /* Notifier les membres restants */
    for (i = 0; i < rooms[rid].member_count; i++) {
        send_to_client(rooms[rid].members[i], response);
    }

    snprintf(response, sizeof(response),
        "[Serveur] Vous avez quitté le salon '%s'.\n", room_name);
    send_to_client(slot, response);

    /* Détruire le salon si vide */
    if (rooms[rid].member_count == 0) {
        rooms[rid].active = 0;
        printf("[Serveur] Salon '%s' détruit (vide).\n", room_name);
    }
}

/* Message dans un salon (multicast) */
void send_to_room(int slot, const char *message) {
    char response[BUFFER_SIZE];
    int rid = clients[slot].room_id;
    int i;

    if (rid == -1) {
        /* Pas dans un salon → broadcast */
        do_broadcast(slot, message);
        return;
    }

    snprintf(response, sizeof(response),
        "[Salon %s][%s] : %s\n",
        rooms[rid].name, clients[slot].pseudo, message);

    /* Envoyer à tous les membres du salon sauf l'expéditeur */
    for (i = 0; i < rooms[rid].member_count; i++) {
        int m = rooms[rid].members[i];
        if (m != slot) {
            send_to_client(m, response);
        }
    }

    /* Confirmation à l'expéditeur */
    snprintf(response, sizeof(response),
        "[Salon %s][Vous] : %s\n", rooms[rid].name, message);
    send_to_client(slot, response);
}

/* Déconnexion propre d'un client */
void disconnect_client(int slot) {
    if (clients[slot].room_id != -1)
        cmd_leave(slot);

    close(clients[slot].fd);
    clients[slot].fd     = -1;
    clients[slot].active = 0;
    printf("[Serveur] Client '%s' [slot %d] déconnecté.\n",
           clients[slot].pseudo, slot);
}

/* Traitement des messages */
void handle_message(int slot, char *buffer) {

    if (strncmp(buffer, "/nick ", 6) == 0) {
        cmd_nick(slot, buffer + 6);
    }
    else if (strcmp(buffer, "/who") == 0) {
        cmd_who(slot);
    }
    else if (strncmp(buffer, "/whois ", 7) == 0) {
        cmd_whois(slot, buffer + 7);
    }
    else if (strncmp(buffer, "/msg ", 5) == 0) {
        cmd_msg(slot, buffer + 5);
    }
    else if (strncmp(buffer, "/create ", 8) == 0) {
        cmd_create(slot, buffer + 8);
    }
    else if (strncmp(buffer, "/join ", 6) == 0) {
        cmd_join(slot, buffer + 6);
    }
    else if (strcmp(buffer, "/leave") == 0) {
        cmd_leave(slot);
    }
    else if (strcmp(buffer, "/quit") == 0) {
        char *msg =
            "[Server] : You will be terminated\nConnection terminated\n";
        send_to_client(slot, msg);
        disconnect_client(slot);
    }
    else {
        /* Message normal */
        if (clients[slot].room_id != -1) {
            /* Dans un salon : multicast */
            send_to_room(slot, buffer);
        } else {
            /* Pas dans un salon : broadcast */
            do_broadcast(slot, buffer);
        }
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
    init_all();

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
        perror("bind"); close(server_fd); exit(EXIT_FAILURE);
    }

    if (listen(server_fd, 5) < 0) {
        perror("listen"); close(server_fd); exit(EXIT_FAILURE);
    }

    printf("=== Serveur Chat V4 - Port %d ===\n", port);
    printf("Commandes: /nick /who /whois /msg /create /join /leave /quit\n");
    printf("Message sans commande = broadcast (ou multicast si dans un salon)\n\n");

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
                clients[slot].fd      = new_fd;
                clients[slot].active  = 1;
                clients[slot].room_id = -1;

                char welcome[BUFFER_SIZE];
                snprintf(welcome, sizeof(welcome),
                    "=== Bienvenue sur le Chat Server ===\n"
                    "Identifiez-vous avec /nick <pseudo>\n"
                    "Commandes: /who /whois /msg /create /join /leave /quit\n"
                    "Message sans commande = envoi à tous\n");
                send_to_client(slot, welcome);

                printf("[Serveur] Nouveau client [slot %d] depuis %s\n",
                       slot, inet_ntoa(client_addr.sin_addr));
            }
        }

        /* Messages clients */
        for (i = 0; i < MAX_CLIENTS; i++) {
            if (!clients[i].active) continue;

            if (FD_ISSET(clients[i].fd, &read_fds)) {
                memset(buffer, 0, BUFFER_SIZE);
                int bytes = recv(clients[i].fd, buffer,
                                 BUFFER_SIZE - 1, 0);

                if (bytes <= 0) {
                    printf("[Serveur] Client '%s' perdu.\n",
                           clients[i].pseudo);
                    disconnect_client(i);
                    continue;
                }

                buffer[strcspn(buffer, "\n")] = '\0';
                if (strlen(buffer) == 0) continue;

                printf("[%s] : %s\n", clients[i].pseudo, buffer);
                handle_message(i, buffer);
            }
        }
    }

    for (i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].active) close(clients[i].fd);
    close(server_fd);
    return 0;
}
