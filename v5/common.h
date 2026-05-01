/*
 * common.h - Version 5 : Avec transfert de fichier
 */

#ifndef COMMON_H
#define COMMON_H

#define MAX_CLIENTS      20
#define MAX_ROOMS        10
#define MAX_ROOM_MEMBERS 20
#define BUFFER_SIZE      4096
#define PSEUDO_SIZE      32
#define ROOM_NAME_SIZE   64
#define FILE_CHUNK_SIZE  8192

/* Protocole de transfert de fichier */
#define CMD_FILE_OFFER   "FILE_OFFER"   /* Émetteur → Serveur → Récepteur */
#define CMD_FILE_ACCEPT  "FILE_ACCEPT"  /* Récepteur → Serveur → Émetteur */
#define CMD_FILE_REJECT  "FILE_REJECT"  /* Récepteur → Serveur → Émetteur */
#define CMD_FILE_DATA    "FILE_DATA"    /* Données binaires */
#define CMD_FILE_END     "FILE_END"     /* Fin du transfert */

/* Structure client */
typedef struct {
    int  fd;
    char pseudo[PSEUDO_SIZE];
    int  socket_num;
    int  active;
    int  room_id;

    /* Transfert de fichier en attente */
    int  pending_file_from;  /* slot de l'émetteur (-1 = aucun) */
    char pending_file_name[256];
    long pending_file_size;
} Client;

/* Structure salon */
typedef struct {
    char name[ROOM_NAME_SIZE];
    int  active;
    int  members[MAX_ROOM_MEMBERS];
    int  member_count;
} Room;

#endif /* COMMON_H */
