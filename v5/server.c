/*
 * server.c - Version 5 : Chat + Transfert de fichier
 *
 * Nouvelle commande :
 *   /sendfile <pseudo> <chemin_fichier>
 *
 * Protocole interne :
 *   FILE_OFFER:<émetteur>:<fichier>:<taille>  → au récepteur
 *   FILE_ACCEPT:<récepteur>                   → à l'émetteur
 *   FILE_REJECT:<récepteur>                   → à l'émetteur
 *   FILE_DATA:<taille>:<données>              → transitées
 *   FILE_END                                  → fin transfert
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

/* ===== Utilitaires (identiques à v4) ===== */

void init_all(void) {
    int i, j;
    for (i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd               = -1;
        clients[i].active           = 0;
        clients[i].socket_num       = i;
        clients[i].room_id          = -1;
        clients[i].pending_file_from = -1;
        memset(clients[i].pending_file_name, 0, 256);
        clients[i].pending_file_size = 0;
        snprintf(clients[i].pseudo, PSEUDO_SIZE, "User%d", i);
    }
    for (i = 0; i < MAX_ROOMS; i++) {
        rooms[i].active       = 0;
        rooms[i].member_count = 0;
        for (j = 0; j < MAX_ROOM_MEMBERS; j++)
            rooms[i].members[j] = -1;
    }
}

void send_to_client(int slot, const char *msg) {
    if (slot >= 0 && clients[slot].active)
        send(clients[slot].fd, msg, strlen(msg), 0);
}

/* Envoi binaire (pour les données de fichier) */
void send_raw(int slot, const char *data, int len) {
    if (slot >= 0 && clients[slot].active)
        send(clients[slot].fd, data, len, 0);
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

/* ===== Commandes Chat (identiques à v4) ===== */

void cmd_nick(int slot, const char *args) {
    char new_pseudo[PSEUDO_SIZE], response[BUFFER_SIZE];
    if (sscanf(args, "%31s", new_pseudo) != 1) {
        send_to_client(slot, "[Serveur] Usage: /nick <pseudo>\n");
        return;
    }
    int other = find_client_by_pseudo(new_pseudo);
    if (other != -1 && other != slot) {
        snprintf(response, sizeof(response),
            "[Serveur] Le pseudo '%s' est déjà utilisé.\n", new_pseudo);
        send_to_client(slot, response);
        return;
    }
    strncpy(clients[slot].pseudo, new_pseudo, PSEUDO_SIZE - 1);
    snprintf(response, sizeof(response),
        "[Serveur] Votre pseudo est maintenant '%s'.\n", new_pseudo);
    send_to_client(slot, response);
    printf("[Serveur] Slot %d pseudo -> '%s'\n", slot, new_pseudo);
}

void cmd_who(int slot) {
    char response[BUFFER_SIZE * 2] =
        "[Serveur] Utilisateurs connectés :\n";
    char line[128];
    int i;
    for (i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) {
            if (clients[i].room_id != -1)
                snprintf(line, sizeof(line), "  %s (salon: %s)\n",
                    clients[i].pseudo,
                    rooms[clients[i].room_id].name);
            else
                snprintf(line, sizeof(line), "  %s\n",
                    clients[i].pseudo);
            strncat(response, line,
                    sizeof(response) - strlen(response) - 1);
        }
    }
    send_to_client(slot, response);
}

void cmd_whois(int slot, const char *args) {
    char target[PSEUDO_SIZE], response[BUFFER_SIZE];
    if (sscanf(args, "%31s", target) != 1) {
        send_to_client(slot, "[Serveur] Usage: /whois <pseudo>\n");
        return;
    }
    int t = find_client_by_pseudo(target);
    if (t == -1)
        snprintf(response, sizeof(response),
            "[Serveur] '%s' introuvable.\n", target);
    else
        snprintf(response, sizeof(response),
            "[Serveur] Infos '%s': fd=%d slot=%d salon=%s\n",
            clients[t].pseudo, clients[t].fd, t,
            (clients[t].room_id != -1)
                ? rooms[clients[t].room_id].name : "aucun");
    send_to_client(slot, response);
}

void cmd_msg(int slot, const char *args) {
    char target[PSEUDO_SIZE], message[BUFFER_SIZE], response[BUFFER_SIZE];
    if (sscanf(args, "%31s %[^\n]", target, message) < 2) {
        send_to_client(slot,
            "[Serveur] Usage: /msg <pseudo> <message>\n");
        return;
    }
    int t = find_client_by_pseudo(target);
    if (t == -1) {
        snprintf(response, sizeof(response),
            "[Serveur] '%s' introuvable.\n", target);
        send_to_client(slot, response);
        return;
    }
    if (t == slot) {
        send_to_client(slot,
            "[Serveur] Vous ne pouvez pas vous écrire à vous-même.\n");
        return;
    }
    snprintf(response, sizeof(response),
        "[Privé de %s] : %s\n", clients[slot].pseudo, message);
    send_to_client(t, response);
    snprintf(response, sizeof(response),
        "[Privé à %s] : %s\n", target, message);
    send_to_client(slot, response);
}

void do_broadcast(int slot, const char *message) {
    char response[BUFFER_SIZE];
    int i;
    snprintf(response, sizeof(response),
        "[%s] : %s\n", clients[slot].pseudo, message);
    for (i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].active && i != slot)
            send_to_client(i, response);
}

void cmd_create(int slot, const char *args) {
    char room_name[ROOM_NAME_SIZE], response[BUFFER_SIZE];
    if (sscanf(args, "%63s", room_name) != 1) {
        send_to_client(slot, "[Serveur] Usage: /create <salon>\n");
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
            "[Serveur] Nombre max de salons atteint.\n");
        return;
    }
    rooms[rid].active       = 1;
    rooms[rid].member_count = 0;
    strncpy(rooms[rid].name, room_name, ROOM_NAME_SIZE - 1);
    snprintf(response, sizeof(response),
        "[Serveur] Salon '%s' créé. Rejoignez avec /join %s\n",
        room_name, room_name);
    send_to_client(slot, response);
}

void cmd_leave(int slot);  /* Déclaration anticipée */

void cmd_join(int slot, const char *args) {
    char room_name[ROOM_NAME_SIZE], response[BUFFER_SIZE];
    if (sscanf(args, "%63s", room_name) != 1) {
        send_to_client(slot, "[Serveur] Usage: /join <salon>\n");
        return;
    }
    int rid = find_room_by_name(room_name);
    if (rid == -1) {
        snprintf(response, sizeof(response),
            "[Serveur] Salon '%s' inexistant.\n", room_name);
        send_to_client(slot, response);
        return;
    }
    if (clients[slot].room_id != -1) cmd_leave(slot);

    if (rooms[rid].member_count < MAX_ROOM_MEMBERS) {
        rooms[rid].members[rooms[rid].member_count++] = slot;
        clients[slot].room_id = rid;

        snprintf(response, sizeof(response),
            "[Serveur] Vous avez rejoint '%s'.\n", room_name);
        send_to_client(slot, response);

        snprintf(response, sizeof(response),
            "[Salon %s] %s a rejoint.\n",
            room_name, clients[slot].pseudo);
        int j;
        for (j = 0; j < rooms[rid].member_count - 1; j++)
            send_to_client(rooms[rid].members[j], response);
    } else {
        send_to_client(slot, "[Serveur] Salon plein.\n");
    }
}

void cmd_leave(int slot) {
    int rid = clients[slot].room_id;
    int i, j;
    char response[BUFFER_SIZE];
    char room_name[ROOM_NAME_SIZE];

    if (rid == -1) {
        send_to_client(slot,
            "[Serveur] Vous n'êtes dans aucun salon.\n");
        return;
    }

    strncpy(room_name, rooms[rid].name, ROOM_NAME_SIZE - 1);

    for (i = 0; i < rooms[rid].member_count; i++) {
        if (rooms[rid].members[i] == slot) {
            for (j = i; j < rooms[rid].member_count - 1; j++)
                rooms[rid].members[j] = rooms[rid].members[j + 1];
            rooms[rid].member_count--;
            break;
        }
    }
    clients[slot].room_id = -1;

    snprintf(response, sizeof(response),
        "[Salon %s] %s a quitté.\n", room_name, clients[slot].pseudo);
    for (i = 0; i < rooms[rid].member_count; i++)
        send_to_client(rooms[rid].members[i], response);

    snprintf(response, sizeof(response),
        "[Serveur] Vous avez quitté '%s'.\n", room_name);
    send_to_client(slot, response);

    if (rooms[rid].member_count == 0) {
        rooms[rid].active = 0;
        printf("[Serveur] Salon '%s' détruit.\n", room_name);
    }
}

void send_to_room(int slot, const char *message) {
    char response[BUFFER_SIZE];
    int rid = clients[slot].room_id;
    int i;

    if (rid == -1) { do_broadcast(slot, message); return; }

    snprintf(response, sizeof(response),
        "[Salon %s][%s] : %s\n",
        rooms[rid].name, clients[slot].pseudo, message);
    for (i = 0; i < rooms[rid].member_count; i++) {
        int m = rooms[rid].members[i];
        if (m != slot) send_to_client(m, response);
    }
    snprintf(response, sizeof(response),
        "[Salon %s][Vous] : %s\n", rooms[rid].name, message);
    send_to_client(slot, response);
}

/* ===== Transfert de fichier ===== */

/*
 * Commande : /sendfile <pseudo> <nom_fichier> <taille>
 * Le client envoie cette commande, le serveur la relaie au récepteur
 */
void cmd_sendfile(int slot, const char *args) {
    char target[PSEUDO_SIZE];
    char filename[256];
    long filesize;
    char response[BUFFER_SIZE];

    /* Format: /sendfile <pseudo> <nom_fichier> <taille> */
    if (sscanf(args, "%31s %255s %ld", target, filename, &filesize) < 3) {
        send_to_client(slot,
            "[Serveur] Usage: /sendfile <pseudo> <fichier>\n"
            "(Le client gère automatiquement la taille)\n");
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
            "[Serveur] Vous ne pouvez pas vous envoyer un fichier.\n");
        return;
    }

    /* Enregistrer l'offre en attente pour le récepteur */
    clients[t].pending_file_from = slot;
    strncpy(clients[t].pending_file_name, filename, 255);
    clients[t].pending_file_size = filesize;

    /* Notifier le récepteur */
    snprintf(response, sizeof(response),
        "[Serveur] %s souhaite vous envoyer '%s' (%ld octets).\n"
        "Tapez /accept pour accepter ou /reject pour refuser.\n",
        clients[slot].pseudo, filename, filesize);
    send_to_client(t, response);

    /* Informer l'émetteur */
    snprintf(response, sizeof(response),
        "[Serveur] Offre de fichier envoyée à '%s'. En attente...\n",
        target);
    send_to_client(slot, response);

    printf("[Serveur] Offre fichier: '%s' -> '%s' : %s (%ld o)\n",
           clients[slot].pseudo, target, filename, filesize);
}

/* Acceptation du fichier par le récepteur */
void cmd_accept_file(int slot) {
    char response[BUFFER_SIZE];

    if (clients[slot].pending_file_from == -1) {
        send_to_client(slot,
            "[Serveur] Aucun fichier en attente.\n");
        return;
    }

    int sender = clients[slot].pending_file_from;

    /* Signaler à l'émetteur que le récepteur accepte */
    snprintf(response, sizeof(response),
        "FILE_ACCEPT:%s\n", clients[slot].pseudo);
    send_to_client(sender, response);

    snprintf(response, sizeof(response),
        "[Serveur] Vous avez accepté le fichier de '%s'.\n"
        "Transfert en cours...\n",
        clients[sender].pseudo);
    send_to_client(slot, response);

    printf("[Serveur] Transfert accepté: '%s' -> '%s'\n",
           clients[sender].pseudo, clients[slot].pseudo);
}

/* Refus du fichier par le récepteur */
void cmd_reject_file(int slot) {
    char response[BUFFER_SIZE];

    if (clients[slot].pending_file_from == -1) {
        send_to_client(slot,
            "[Serveur] Aucun fichier en attente.\n");
        return;
    }

    int sender = clients[slot].pending_file_from;

    snprintf(response, sizeof(response),
        "FILE_REJECT:%s\n", clients[slot].pseudo);
    send_to_client(sender, response);

    snprintf(response, sizeof(response),
        "[Serveur] Vous avez refusé le fichier de '%s'.\n",
        clients[sender].pseudo);
    send_to_client(slot, response);

    clients[slot].pending_file_from = -1;
    memset(clients[slot].pending_file_name, 0, 256);
    clients[slot].pending_file_size = 0;

    printf("[Serveur] Transfert refusé par '%s'\n",
           clients[slot].pseudo);
}

/*
 * Relayage des données de fichier
 * L'émetteur envoie : FILE_DATA:<dest_pseudo>:<chunk_size>
 * Suivi des données brutes
 * Le serveur relaie au récepteur
 */
void relay_file_data(int sender_slot, char *buffer, int bytes) {
    char dest_pseudo[PSEUDO_SIZE];
    int header_len;
    char header[512];

    /* Extraire le pseudo destination du header */
    if (sscanf(buffer, "FILE_DATA:%31s", dest_pseudo) != 1) return;

    int dest = find_client_by_pseudo(dest_pseudo);
    if (dest == -1) return;

    /* Calculer la taille du header pour passer aux données brutes */
    snprintf(header, sizeof(header), "FILE_DATA:%s:", dest_pseudo);
    header_len = strlen(header);

    /* Relayer l'ensemble (header + données) au destinataire */
    send_raw(dest, buffer, bytes);
}

/* Relayage de FILE_END */
void relay_file_end(int sender_slot, char *buffer) {
    char dest_pseudo[PSEUDO_SIZE];
    char response[BUFFER_SIZE];

    if (sscanf(buffer, "FILE_END:%31s", dest_pseudo) != 1) return;

    int dest = find_client_by_pseudo(dest_pseudo);
    if (dest == -1) return;

    /* Notifier le récepteur */
    snprintf(response, sizeof(response),
        "FILE_END:%s\n", clients[sender_slot].pseudo);
    send_to_client(dest, response);

    /* Confirmation aux deux */
    snprintf(response, sizeof(response),
        "[Serveur] Transfert de fichier terminé avec succès !\n");
    send_to_client(sender_slot, response);
    send_to_client(dest, response);

    /* Réinitialiser le pending */
    clients[dest].pending_file_from = -1;

    printf("[Serveur] Transfert terminé: '%s' -> '%s'\n",
           clients[sender_slot].pseudo, dest_pseudo);
}

void disconnect_client(int slot) {
    if (clients[slot].room_id != -1) cmd_leave(slot);
    close(clients[slot].fd);
    clients[slot].fd     = -1;
    clients[slot].active = 0;
    printf("[Serveur] '%s' déconnecté.\n", clients[slot].pseudo);
}

/* ===== Traitement des messages ===== */

void handle_message(int slot, char *buffer, int bytes) {

    /* Commandes de fichier */
    if (strncmp(buffer, "FILE_DATA:", 10) == 0) {
        relay_file_data(slot, buffer, bytes);
        return;
    }
    if (strncmp(buffer, "FILE_END:", 9) == 0) {
        relay_file_end(slot, buffer);
        return;
    }

    /* Commandes texte */
    if (strncmp(buffer, "/nick ", 6) == 0) {
        cmd_nick(slot, buffer + 6);
    } else if (strcmp(buffer, "/who") == 0) {
        cmd_who(slot);
    } else if (strncmp(buffer, "/whois ", 7) == 0) {
        cmd_whois(slot, buffer + 7);
    } else if (strncmp(buffer, "/msg ", 5) == 0) {
        cmd_msg(slot, buffer + 5);
    } else if (strncmp(buffer, "/create ", 8) == 0) {
        cmd_create(slot, buffer + 8);
    } else if (strncmp(buffer, "/join ", 6) == 0) {
        cmd_join(slot, buffer + 6);
    } else if (strcmp(buffer, "/leave") == 0) {
        cmd_leave(slot);
    } else if (strncmp(buffer, "/sendfile ", 10) == 0) {
        cmd_sendfile(slot, buffer + 10);
    } else if (strcmp(buffer, "/accept") == 0) {
        cmd_accept_file(slot);
    } else if (strcmp(buffer, "/reject") == 0) {
        cmd_reject_file(slot);
    } else if (strcmp(buffer, "/quit") == 0) {
        char *msg =
            "[Server] : You will be terminated\nConnection terminated\n";
        send_to_client(slot, msg);
        disconnect_client(slot);
    } else {
        /* Message normal */
        if (clients[slot].room_id != -1)
            send_to_room(slot, buffer);
        else
            do_broadcast(slot, buffer);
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

    printf("=== Serveur Chat V5 - Port %d ===\n", port);
    printf("Commandes: /nick /who /whois /msg /create /join /leave\n");
    printf("           /sendfile /accept /reject /quit\n\n");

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
                clients[slot].fd               = new_fd;
                clients[slot].active           = 1;
                clients[slot].room_id          = -1;
                clients[slot].pending_file_from = -1;

                char welcome[BUFFER_SIZE];
                snprintf(welcome, sizeof(welcome),
                    "=== Serveur Chat V5 - Transfert de fichiers ===\n"
                    "Identifiez-vous avec /nick <pseudo>\n"
                    "Commandes: /who /whois /msg /create /join /leave\n"
                    "           /sendfile <pseudo> <fichier>\n"
                    "           /accept  /reject  /quit\n");
                send_to_client(slot, welcome);
                printf("[Serveur] Nouveau client [slot %d]\n", slot);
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
                    disconnect_client(i);
                    continue;
                }

                /* Ne pas afficher les données binaires */
                if (strncmp(buffer, "FILE_DATA:", 10) != 0) {
                    buffer[strcspn(buffer, "\n")] = '\0';
                    if (strlen(buffer) == 0) continue;
                    printf("[%s] : %s\n", clients[i].pseudo, buffer);
                }

                handle_message(i, buffer, bytes);
            }
        }
    }

    for (i = 0; i < MAX_CLIENTS; i++)
        if (clients[i].active) close(clients[i].fd);
    close(server_fd);
    return 0;
}
