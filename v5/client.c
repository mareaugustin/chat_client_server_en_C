/*
 * client.c - Version 5 : Client Chat + Transfert de fichier
 *
 * Commande de transfert :
 *   /sendfile <pseudo> <chemin/vers/fichier>
 *
 * Le client lit le fichier et l'envoie par chunks via le serveur.
 * Le récepteur accepte avec /accept ou refuse avec /reject.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define BUFFER_SIZE     4096
#define FILE_CHUNK_SIZE 4096
#define PSEUDO_SIZE 50

int sock_fd;
volatile int running     = 1;
volatile int file_accepted = 0;  /* 1 = récepteur a accepté */
volatile int file_rejected = 0;  /* 1 = récepteur a refusé */

/* Nom et taille du fichier en cours de réception */
char incoming_file_name[256];
char incoming_file_sender[64];

/* Fichier en cours de réception */
FILE *recv_file = NULL;

/* ===== Thread de réception ===== */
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

        /* === Gestion réception fichier === */

        /* Le serveur nous envoie des données de fichier */
        if (strncmp(buffer, "FILE_DATA:", 10) == 0) {
            if (recv_file == NULL) {
                /* Ouvrir le fichier de destination */
                recv_file = fopen(incoming_file_name, "wb");
                if (!recv_file) {
                    perror("fopen réception");
                    continue;
                }
                printf("\n[Transfert] Réception en cours...\n");
            }
            /* Extraire les données après "FILE_DATA:<pseudo>:" */
            char *colon1 = strchr(buffer + 10, ':');
            if (colon1) {
                char *data_start = colon1 + 1;
                int data_len = bytes - (data_start - buffer);
                if (data_len > 0)
                    fwrite(data_start, 1, data_len, recv_file);
            }
            continue;
        }

        /* Fin du transfert */
        if (strncmp(buffer, "FILE_END:", 9) == 0) {
            if (recv_file) {
                fclose(recv_file);
                recv_file = NULL;
                printf("\n[Transfert] Fichier '%s' reçu avec succès !\n> ",
                       incoming_file_name);
                fflush(stdout);
                memset(incoming_file_name, 0, 256);
            }
            continue;
        }

        /* Récepteur a accepté → déclencher l'envoi */
        if (strncmp(buffer, "FILE_ACCEPT:", 12) == 0) {
            file_accepted = 1;
            printf("\n[Transfert] Accepté ! Envoi en cours...\n> ");
            fflush(stdout);
            continue;
        }

        /* Récepteur a refusé */
        if (strncmp(buffer, "FILE_REJECT:", 12) == 0) {
            file_rejected = 1;
            printf("\n[Transfert] Fichier refusé par le destinataire.\n> ");
            fflush(stdout);
            continue;
        }

        /* Message normal */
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

/* ===== Envoi de fichier ===== */
void send_file(const char *dest_pseudo, const char *filepath) {
    FILE *f;
    struct stat st;
    char buffer[BUFFER_SIZE];
    char chunk[FILE_CHUNK_SIZE];
    int bytes_read;
    long total_sent = 0;

    /* Vérification du fichier */
    if (stat(filepath, &st) != 0) {
        perror("Fichier introuvable");
        return;
    }
    long filesize = st.st_size;

    /* Extraire le nom du fichier depuis le chemin */
    const char *filename = strrchr(filepath, '/');
    filename = filename ? filename + 1 : filepath;

    /* Envoyer la commande d'offre au serveur */
    snprintf(buffer, sizeof(buffer),
        "/sendfile %s %s %ld",
        dest_pseudo, filename, filesize);
    send(sock_fd, buffer, strlen(buffer), 0);

    /* Attendre l'acceptation ou le refus (timeout 30s) */
    printf("[Transfert] Attente de l'approbation de '%s'...\n",
           dest_pseudo);

    int timeout = 60;  /* 60 secondes */
    while (!file_accepted && !file_rejected && timeout > 0) {
        sleep(1);
        timeout--;
    }

    if (file_rejected || (!file_accepted && timeout == 0)) {
        printf("[Transfert] Transfert annulé.\n");
        file_accepted = 0;
        file_rejected = 0;
        return;
    }

    file_accepted = 0;

    /* Ouverture du fichier */
    f = fopen(filepath, "rb");
    if (!f) {
        perror("Ouverture fichier");
        return;
    }

    printf("[Transfert] Envoi de '%s' (%ld octets)...\n",
           filename, filesize);

    /* Envoi par chunks */
    while ((bytes_read = fread(chunk, 1, FILE_CHUNK_SIZE, f)) > 0) {
        /* Header : FILE_DATA:<dest>: */
        char header[128];
        int header_len = snprintf(header, sizeof(header),
            "FILE_DATA:%s:", dest_pseudo);

        /* Combiner header + données */
        char packet[FILE_CHUNK_SIZE + 128];
        memcpy(packet, header, header_len);
        memcpy(packet + header_len, chunk, bytes_read);

        send(sock_fd, packet, header_len + bytes_read, 0);
        total_sent += bytes_read;

        /* Afficher la progression */
        printf("\r[Transfert] %ld / %ld octets (%.1f%%)",
               total_sent, filesize,
               (double)total_sent / filesize * 100.0);
        fflush(stdout);

        usleep(1000);  /* Petit délai pour ne pas saturer */
    }

    fclose(f);
    printf("\n[Transfert] Envoi terminé. Attente confirmation...\n");

    /* Signaler la fin du transfert */
    snprintf(buffer, sizeof(buffer), "FILE_END:%s", dest_pseudo);
    send(sock_fd, buffer, strlen(buffer), 0);
}

/* ===== Aide ===== */
void print_help(void) {
    printf("\n=== Commandes disponibles ===\n");
    printf("  /nick <pseudo>                - Changer de pseudo\n");
    printf("  /who                          - Liste des connectés\n");
    printf("  /whois <pseudo>               - Infos utilisateur\n");
    printf("  /msg <pseudo> <texte>         - Message privé\n");
    printf("  /create <salon>               - Créer un salon\n");
    printf("  /join <salon>                 - Rejoindre un salon\n");
    printf("  /leave                        - Quitter le salon\n");
    printf("  /sendfile <pseudo> <fichier>  - Envoyer un fichier\n");
    printf("  /accept                       - Accepter un fichier\n");
    printf("  /reject                       - Refuser un fichier\n");
    printf("  /quit                         - Se déconnecter\n");
    printf("  <texte>                       - Broadcast/Multicast\n");
    printf("=============================\n\n");
}

/* ===== Main ===== */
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
        perror("Connexion"); close(sock_fd); exit(EXIT_FAILURE);
    }

    printf("=== Client Chat V5 - %s:%s ===\n", argv[2], argv[1]);
    printf("Tapez /help pour l'aide.\n\n");

    pthread_create(&recv_tid, NULL, receive_thread, NULL);

    while (running) {
        printf("> ");
        fflush(stdout);

        if (fgets(input, BUFFER_SIZE, stdin) == NULL) break;
        input[strcspn(input, "\n")] = '\0';

        if (strlen(input) == 0) continue;

        /* Aide locale */
        if (strcmp(input, "/help") == 0) {
            print_help();
            continue;
        }

        /* Gestion /sendfile côté client */
        if (strncmp(input, "/sendfile ", 10) == 0) {
            char dest[PSEUDO_SIZE], filepath[512];
            if (sscanf(input + 10, "%31s %511s", dest, filepath) == 2) {
                /* Enregistrer le fichier attendu en réception */
                strncpy(incoming_file_sender, dest, 63);

                /* Lancer l'envoi dans un thread séparé pour
                   ne pas bloquer la réception */
                /* Pour simplifier, on fait l'envoi directement */
                send_file(dest, filepath);
            } else {
                printf("[Client] Usage: /sendfile <pseudo> <chemin_fichier>\n");
            }
            continue;
        }

        /* /accept et /reject : enregistrer le nom du fichier à recevoir */
        if (strcmp(input, "/accept") == 0) {
            /* Le nom de fichier est dans incoming_file_name
               (rempli lors de la réception de l'offre) */
            /* Si pas encore rempli, utiliser un nom par défaut */
            if (strlen(incoming_file_name) == 0) {
                strncpy(incoming_file_name,
                        "fichier_recu", 255);
            }
        }

        /* Envoi commande au serveur */
        send(sock_fd, input, strlen(input), 0);

        if (strcmp(input, "/quit") == 0) {
            sleep(1);
            running = 0;
            break;
        }
    }

    running = 0;
    pthread_join(recv_tid, NULL);
    if (recv_file) fclose(recv_file);
    close(sock_fd);
    printf("[Client] Déconnecté.\n");
    return 0;
}
